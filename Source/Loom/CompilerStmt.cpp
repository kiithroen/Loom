// 문장 컴파일을 맡는다. 문장 목록·블록 스코프, 제어문·switch, watch·defer·track, emit·go·wait, 선언·대입·증감·return
#include "Loom/CompilerDetail.h"
#include "Loom/Assert.h"

#include <algorithm>
#include <format>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>

namespace loom::detail {

// 문장 목록을 컴파일한다. track 블록 뒤에 다른 문장이 오면 그 앞에 JOIN 을 내고, 목록 끝에도 pendingJoin 이면 JOIN 을 낸다
// 목록에서 건 defer 는 목록 끝에서 UNDEFER 로 푼다(안쪽 것부터 돈다)
void Compiler::CompileStatements(const std::vector<StmtPtr>& statements, const Token& end, bool skipDecls, bool skipTopConst) {
    bool pendingJoin = false;
    int deferMark = deferDepth_;
    for (const StmtPtr& stmt : statements) {
        if (skipDecls && (stmt->kind == StmtKind::Function || stmt->kind == StmtKind::Script ||
                          stmt->kind == StmtKind::Enum || stmt->kind == StmtKind::Record ||
                          stmt->kind == StmtKind::Namespace ||
                          (skipTopConst && (stmt->kind == StmtKind::Const || stmt->kind == StmtKind::ConstArray)))) {
            continue;
        }
        if (skipTopConst) {
            currentFile_ = stmt->token.file;
        }
        if (stmt->kind != StmtKind::Track && pendingJoin) {
            Emit(EncodeABC(Op::Join, 0, 0, 0), stmt->token);
            pendingJoin = false;
        }
        inBlockList_ = true;
        Statement(*stmt);
        inBlockList_ = false;
        pendingJoin |= stmt->kind == StmtKind::Track;
    }
    if (pendingJoin) {
        Emit(EncodeABC(Op::Join, 0, 0, 0), end);
    }
    EmitUndefer(deferDepth_ - deferMark, end);
    deferDepth_ = deferMark;
}

void Compiler::EmitUndefer(int count, const Token& at) {
    while (count > 0) {
        int n = std::min(count, 255);
        Emit(EncodeABC(Op::Undefer, n, 0, 0), at);
        count -= n;
    }
}

// 본문 하나(main 의 맨 바깥 문장들, 핸들러의 문장들). 함수·스크립트 선언은 따로 컴파일하므로 건너뛴다
void Compiler::CompileBody(const std::vector<StmtPtr>& statements, const Token& end, bool isMain) {
    CompileStatements(statements, end, true, isMain);
}

// ---- 문장 ---------------------------------------------------------------------------------------------------

// 문장 하나. 오류가 나면 그 문장만 버리고 다음 문장으로 간다(오류를 한 번에 여러 개 알린다)
void Compiler::Statement(const Stmt& s) {
    StatementBody(s);
    if (failed_) {
        failed_ = false;
        Release(static_cast<int>(locals_.size()));
    }
    // 문장과 문장 사이에서는 임시 레지스터가 하나도 없어야 한다
    LOOM_ASSERT(freeRegister_ == static_cast<int>(locals_.size()), "문장이 끝났는데 임시 레지스터가 남았다");
}

void Compiler::StatementBody(const Stmt& s) {
    bool inBlockList = std::exchange(inBlockList_, false);
    switch (s.kind) {
        case StmtKind::Var: VarStatement(s); return;
        case StmtKind::Const: ConstStatement(s); return;
        case StmtKind::ConstArray: ConstArrayStatement(s); return;
        case StmtKind::Assign: AssignStatement(s); return;
        case StmtKind::Increment: IncrementStatement(s); return;
        case StmtKind::Block: BlockStatement(s); return;
        case StmtKind::Return: ReturnStatement(s); return;
        case StmtKind::Expr: ExprStatement(s); return;
        case StmtKind::If: IfStatement(s); return;
        case StmtKind::While: WhileStatement(s); return;
        case StmtKind::For: ForStatement(s); return;
        case StmtKind::Switch: SwitchStatement(s); return;
        case StmtKind::Break:
        case StmtKind::Continue: JumpStatement(s); return;
        case StmtKind::Wait: WaitStatement(s); return;
        case StmtKind::Track: TrackStatement(s); return;
        case StmtKind::Watch: WatchStatement(s); return;
        case StmtKind::Defer: DeferStatement(s, inBlockList); return;
        case StmtKind::Go: GoStatement(s); return;
        case StmtKind::Emit: EmitStatement(s); return;
        case StmtKind::Signal: LOOM_UNREACHABLE("파서가 여기에 두지 않는다");
        case StmtKind::Script:
        case StmtKind::Enum:
        case StmtKind::Record:
        case StmtKind::Namespace:
        case StmtKind::State:
        case StmtKind::Handler:
        case StmtKind::Ignore: LOOM_UNREACHABLE("파서가 여기에 두지 않는다");
        case StmtKind::Function: Fail(s.name, "함수는 맨 바깥에서만 선언할 수 있다");
    }
}

// 블록이 끝났다. 이 블록에서 선언한 지역 변수를 버리고 그 레지스터를 돌려준다
// 따로 컴파일하는 본문(watch 조건·defer·트랙 블록)에 바깥의 지역 상수·상수 배열을 넘긴다.
// 본문의 스코프는 0 부터 세므로 깊이를 0 으로 둔다. 그대로 두면 본문 안의 블록이 끝날 때 바깥 것까지 지운다
void Compiler::ShareConsts(Compiler& body) const {
    body.currentFile_ = currentFile_;
    body.memberOwner_ = memberOwner_;  // 트랙 블록·watch 조건·defer 본문은 건 코드와 같은 private 멤버를 본다
    body.consts_ = consts_;
    body.localArrays_ = localArrays_;
    for (auto& c : body.consts_) {
        c.depth = 0;
    }
    for (auto& a : body.localArrays_) {
        a.depth = 0;
    }
}

void Compiler::EndScope() {
    depth_--;
    while (!locals_.empty() && locals_.back().depth > depth_) {
        locals_.pop_back();
    }
    while (!consts_.empty() && consts_.back().depth > depth_) {
        consts_.pop_back();
    }
    while (!localArrays_.empty() && localArrays_.back().depth > depth_) {
        localArrays_.pop_back();
    }
    Release(static_cast<int>(locals_.size()));
}

void Compiler::ConstStatement(const Stmt& s) {
    CheckNewName(s.name);
    if (failed_) {
        return;
    }
    Type type;
    Value val = EvalConst(s, script_, &type);
    consts_.push_back({s.name.text, type, val, depth_});
}

void Compiler::ConstArrayStatement(const Stmt& s) {
    CheckNewName(s.name);
    if (failed_) {
        return;
    }
    localArrays_.push_back(EvalConstArray(s, depth_, script_));
}

void Compiler::BlockStatement(const Stmt& s) {
    Scope scope(*this);
    CompileStatements(s.body, s.token, false);
}

// if·while·for 의 몸통은 블록이 아니어도 제 스코프를 갖는다(if (c) int x = 1; 의 x 는 밖에서 안 보인다)
void Compiler::ScopedStatement(const Stmt& s) {
    Scope scope(*this);
    Statement(s);
    if (s.kind == StmtKind::Track) {
        Emit(EncodeABC(Op::Join, 0, 0, 0), s.token);
    }
}

// ---- 조건과 제어문 -------------------------------------------------------------------------------------------

// 조건은 bool 이어야 한다
void Compiler::CheckCondition(const Expr& condition, const Token& at) {
    Type type = TypeOf(condition);
    if (type != StaticType::Bool) {
        Fail(at, std::format("조건은 bool 이어야 한다(받은 값: {})", TypeName(type)));
    }
}

// 조건이 거짓이면 뛰는 점프를 내고 그 번호를 돌려준다.
// 상수 조건은 검사 명령을 안 낸다: 늘 참이면 점프가 없고(nullopt), 늘 거짓이면 무조건 점프다. while (true) 가 공짜다
std::optional<size_t> Compiler::JumpIfFalse(const Expr& condition) {
    CheckCondition(condition, condition.token);
    if (failed_) {
        return std::nullopt;
    }
    if (std::optional<Value> constant = ConstantValue(condition)) {
        if (constant->boolean) {
            return std::nullopt;
        }
        return EmitJump(Op::Jmp, 0, condition.token);
    }
    int mark = freeRegister_;
    int reg = Operand(condition);
    size_t jump = EmitJump(Op::JmpF, reg, condition.token);
    Release(mark);
    return jump;
}

void Compiler::PatchJump(const std::optional<size_t>& jump, size_t target) {
    if (jump) {
        PatchJump(*jump, target);
    }
}

//     조건 → JMPF ┐            조건 → JMPF ┐
//     참일 때      │            참일 때      │
//  ┌─ JMP          │  (else 없음)          ←┘
//  │  거짓일 때   ←┘
//  └→
void Compiler::IfStatement(const Stmt& s) {
    std::optional<size_t> skipThen = JumpIfFalse(*s.value);
    ScopedStatement(*s.branch);
    if (!s.elseBranch) {
        PatchJump(skipThen, Here());
        return;
    }
    size_t skipElse = EmitJump(Op::Jmp, 0, s.token);
    PatchJump(skipThen, Here());
    ScopedStatement(*s.elseBranch);
    PatchJump(skipElse, Here());
}

//  처음 → 조건 → JMPF ┐
//         몸통         │   continue 는 처음으로, break 는 끝으로
//         JMP 처음     │
//  끝  ←───────────────┘
void Compiler::WhileStatement(const Stmt& s) {
    size_t start = Here();
    std::optional<size_t> exit = JumpIfFalse(*s.value);
    LoopGuard loop(*this);
    ScopedStatement(*s.branch);
    EmitJumpBack(start, s.token);
    FinishLoop(exit, start);
}

//  처음(init)
//  조건 → JMPF ┐
//  몸통         │   continue 는 매번끝으로, break 는 끝으로
//  매번끝(step) │
//  JMP 조건     │
//  끝 ←─────────┘
void Compiler::ForStatement(const Stmt& s) {
    Scope scope(*this);  // init 에서 선언한 변수는 for 안에서만 보인다
    if (s.init) {
        Statement(*s.init);
    }
    size_t start = Here();
    std::optional<size_t> exit = s.value ? JumpIfFalse(*s.value) : std::nullopt;
    LoopGuard loop(*this);
    ScopedStatement(*s.branch);
    size_t continueTarget = Here();
    if (s.step) {
        Statement(*s.step);
    }
    EmitJumpBack(start, s.token);
    FinishLoop(exit, continueTarget);
}

// 고리의 끝에서 빠져나가는 점프(조건이 거짓, break)를 지금 자리로, continue 를 continueTarget 으로 채운다
void Compiler::FinishLoop(const std::optional<size_t>& exit, size_t continueTarget) {
    size_t end = Here();
    PatchJump(exit, end);
    for (size_t jump : loops_.back().breaks) {
        PatchJump(jump, end);
    }
    for (size_t jump : loops_.back().continues) {
        PatchJump(jump, continueTarget);
    }
}

// break·continue 가 고리 밖으로 나가며 그 사이에 건 것을 안쪽 것부터 푼다. watch 몸통마다 그 안에서 건 defer 를 먼저 풀고(UNDEFER)
// 그 watch 를 푼다(UNWATCH). 마지막으로 고리와 가장 바깥 watch 사이의 defer 를 푼다. 역직렬화 검증이 이 짝 순서를 요구한다
void Compiler::EmitLeave(const Loop& loop, const Token& at) {
    int defers = deferDepth_;
    for (int w = watchDepth_; w > loop.watchDepth; w--) {
        int mark = watchDeferMarks_[static_cast<size_t>(w - 1)];
        EmitUndefer(defers - mark, at);
        Emit(EncodeABC(Op::Unwatch, 0, 0, 0), at);
        defers = mark;
    }
    EmitUndefer(defers - loop.deferDepth, at);
}

void Compiler::JumpStatement(const Stmt& s) {
    bool isBreak = s.kind == StmtKind::Break;
    if (isBreak) {
        if (loops_.empty()) {
            Fail(s.token, "break 는 고리나 switch 안에서만 쓸 수 있다");
            return;
        }
        EmitLeave(loops_.back(), s.token);
        loops_.back().breaks.push_back(EmitJump(Op::Jmp, 0, s.token));
        return;
    }
    for (auto it = loops_.rbegin(); it != loops_.rend(); ++it) {
        if (!it->isSwitch) {
            EmitLeave(*it, s.token);
            it->continues.push_back(EmitJump(Op::Jmp, 0, s.token));
            return;
        }
    }
    Fail(s.token, "continue 는 고리 안에서만 쓸 수 있다");
}

void Compiler::SwitchStatement(const Stmt& s) {
    Type targetType = TypeOf(*s.value);
    if (failed_) {
        return;
    }
    if (!targetType.Is(StaticType::Int) && !targetType.Is(StaticType::String) &&
        !targetType.Is(StaticType::Bool) && !targetType.Is(StaticType::Enum)) {
        Fail(s.value->token,
             std::format("switch 에는 int, string, bool, enum 만 쓸 수 있다(받은 값: {})", TypeName(targetType)));
        return;
    }

    struct CaseEntry {
        size_t section;
        Value value;
        Token token;
    };
    std::vector<CaseEntry> entries;
    std::vector<Value> seenValues;
    int defaultSection = -1;

    for (size_t si = 0; si < s.body.size(); si++) {
        const Stmt& section = *s.body[si];
        for (const ExprPtr& label : section.cases) {
            if (!label) {
                if (defaultSection >= 0) {
                    Fail(section.token, "default 는 하나만 둘 수 있다");
                    return;
                }
                defaultSection = static_cast<int>(si);
                continue;
            }
            bool savedFold = forceFold_;
            forceFold_ = true;
            Type labelType = TypeOf(*label);
            if (failed_) {
                forceFold_ = savedFold;
                return;
            }
            bool labelMatch = targetType.Is(StaticType::Int) ? IsIntLike(labelType) : (labelType == targetType);
            if (!labelMatch) {
                forceFold_ = savedFold;
                Fail(label->token, std::format("case 타입이 맞지 않는다(기대: {}, 받은 값: {})",
                                               TypeName(targetType), TypeName(labelType)));
                return;
            }
            std::optional<Value> constant = ConstantValue(*label);
            forceFold_ = savedFold;
            if (failed_) {
                return;
            }
            if (!constant) {
                Fail(label->token, "case 값은 상수여야 한다");
                return;
            }
            for (const Value& seen : seenValues) {
                if (ValuesEqual(seen, *constant)) {
                    Fail(label->token, "중복된 case 값이다");
                    return;
                }
            }
            seenValues.push_back(*constant);
            entries.push_back({si, *constant, label->token});
        }
        bool exits = false;
        for (const StmtPtr& child : section.body) {
            if (AlwaysExitsSection(*child)) {
                exits = true;
                break;
            }
        }
        if (!exits) {
            Fail(section.token, "case 는 break, return, go 등으로 끝나야 한다");
            return;
        }
    }

    int mark = freeRegister_;
    int targetReg = Allocate(s.token);
    CompileInto(*s.value, targetReg);

    std::vector<std::vector<size_t>> sectionJumps(s.body.size());
    int cmpReg = Allocate(s.token);
    for (const CaseEntry& entry : entries) {
        LoadValue(entry.value, cmpReg, entry.token);
        Emit(EncodeABC(Op::Eq, cmpReg, targetReg, cmpReg), entry.token);
        sectionJumps[entry.section].push_back(EmitJump(Op::JmpT, cmpReg, entry.token));
    }
    size_t defaultJump = EmitJump(Op::Jmp, 0, s.token);
    Release(mark);

    LoopGuard swGuard(*this, true);
    for (size_t si = 0; si < s.body.size(); si++) {
        size_t sectionStart = Here();
        for (size_t jump : sectionJumps[si]) {
            PatchJump(jump, sectionStart);
        }
        if (static_cast<int>(si) == defaultSection) {
            PatchJump(defaultJump, sectionStart);
        }
        Scope scope(*this);
        CompileStatements(s.body[si]->body, s.body[si]->token, false);
    }
    size_t end = Here();
    if (defaultSection < 0) {
        PatchJump(defaultJump, end);
    }
    for (size_t jump : loops_.back().breaks) {
        PatchJump(jump, end);
    }
}

// watch (c) { 몸통 } else 끊김
//   WATCH n f      조건 함수 f 에 지역 변수 n 개를 넘겨 건다. 들어갈 때 바로 한 번 본다
//   JMP 끊김       끊겼을 때 갈 곳(VM 이 WATCH 와 함께 읽는다. 그냥 돌 때는 건너뛴다)
//   몸통
//   UNWATCH        끝까지 돌았으면 푼다
//   JMP 끝         (else 가 있을 때만)
//   끊김: else     끝:
// 조건은 따로 함수로 컴파일한다(트랙 블록처럼 지역 변수를 같은 번호로 복사해 받는다). 멈춰 있는 동안 스케줄러가 틱마다 그것을 부른다.
// 몸통 안에서 함수를 몇 단 불렀든 끊으면 VM 이 그 깊이까지 프레임을 버린다
void Compiler::WatchStatement(const Stmt& s) {
    int captured = static_cast<int>(locals_.size());
    if (captured > 255) {
        Fail(s.token, "watch 조건이 받을 변수가 너무 많다(255개를 넘는다)");
        return;
    }
    if (watchDepth_ >= kMaxWatchNesting) {
        Fail(s.token, std::format("watch 가 너무 깊게 겹쳤다({}단을 넘는다)", kMaxWatchNesting));
        return;
    }
    Compiler condition(module_, nullptr);
    condition.script_ = script_;
    ShareConsts(condition);
    int index = module_.AddProto(condition.CompileCondition(s, locals_));
    Emit(EncodeABx(Op::Watch, captured, index), s.token);
    size_t toCut = EmitJump(Op::Jmp, 0, s.token);
    {
        WatchGuard guard(*this);
        ScopedStatement(*s.branch);
    }
    Emit(EncodeABC(Op::Unwatch, 0, 0, 0), s.token);
    if (s.elseBranch) {
        size_t toEnd = EmitJump(Op::Jmp, 0, s.token);
        PatchJump(toCut, Here());
        ScopedStatement(*s.elseBranch);
        PatchJump(toEnd, Here());
    } else {
        PatchJump(toCut, Here());
    }
}

// watch 조건 하나를 Proto 로 컴파일한다. 건 쪽의 지역 변수를 같은 레지스터에 읽기 전용으로 받고 조건의 값을 돌려준다.
// 조건은 멈출 수도 go 할 수도 없다(함수를 거쳐도)
std::unique_ptr<Proto> Compiler::CompileCondition(const Stmt& s, const std::vector<Local>& outer) {
    proto_ = std::make_unique<Proto>();
    proto_->name = std::format("{}:{}", s.token.line, s.token.column);
    proto_->kind = ProtoKind::Condition;
    proto_->script = script_ ? script_->index : -1;
    proto_->numParams = static_cast<int>(outer.size());
    noSuspend_ = "watch";
    noGo_ = "watch";
    for (const Local& local : outer) {
        Local copy = local;
        copy.depth = 0;
        copy.readOnly = true;
        locals_.push_back(copy);
    }
    freeRegister_ = static_cast<int>(locals_.size());
    proto_->maxRegisters = freeRegister_;
    CheckCondition(*s.value, s.value->token);
    Emit(EncodeABC(Op::Return, Operand(*s.value), 0, 0), s.value->token);
    return std::move(proto_);
}

// defer 문장;  →  DEFER n f. 본문을 따로 함수로 컴파일하고(watch 조건·트랙 블록처럼 지금 보이는 지역 변수 n 개를 같은 번호로 복사해 받는다)
// 트랙에 건다. 둘러싼 블록이 끝나면(UNDEFER), 함수가 돌아가면(RETURN), watch 가 끊으면, 트랙이 끊기면 안쪽 것부터 돈다.
// 본문은 멈출 수도 go 할 수도 return 할 수도 없다. 바깥 변수는 돌 때의 값을 읽기만 한다
void Compiler::DeferStatement(const Stmt& s, bool inBlockList) {
    if (!inBlockList) {
        Fail(s.token, "defer 는 블록 안에 바로 둬야 한다");
        return;
    }
    int captured = static_cast<int>(locals_.size());
    if (captured > 255) {
        Fail(s.token, "defer 가 받을 변수가 너무 많다(255개를 넘는다)");
        return;
    }
    Compiler body(module_, nullptr);
    body.script_ = script_;
    ShareConsts(body);
    int index = module_.AddProto(body.CompileDefer(s, locals_));
    Emit(EncodeABx(Op::Defer, captured, index), s.token);
    deferDepth_++;
}

// defer 본문 하나를 Proto 로 컴파일한다. 바깥 변수는 같은 레지스터에 읽기 전용으로 둔다
std::unique_ptr<Proto> Compiler::CompileDefer(const Stmt& s, const std::vector<Local>& outer) {
    proto_ = std::make_unique<Proto>();
    proto_->name = std::format("{}:{}", s.token.line, s.token.column);
    proto_->kind = ProtoKind::Defer;
    proto_->script = script_ ? script_->index : -1;
    proto_->numParams = static_cast<int>(outer.size());
    noSuspend_ = "defer";
    noGo_ = "defer";
    noReturn_ = true;
    readOnlyOwner_ = "defer";
    for (const Local& local : outer) {
        Local copy = local;
        copy.depth = 0;
        copy.readOnly = true;
        locals_.push_back(copy);
    }
    freeRegister_ = static_cast<int>(locals_.size());
    proto_->maxRegisters = freeRegister_;
    Statement(*s.branch);
    EmitReturnNil(s.token);
    return std::move(proto_);
}

// track { … }  →  TRACK n f. 블록을 따로 함수(트랙 블록)로 컴파일하고, 지금 보이는 지역 변수 n 개를 넘겨 새 트랙으로 띄운다.
// 넘긴 변수는 트랙 블록의 r0.. 에 같은 번호로 복사된다. 띄운 쪽은 합류(JOIN)에서 멈춰 있으니 값이 바뀌지 않고, 그래서 읽기만 하면
// 복사본이 곧 같은 변수다. 쓰기는 막는다
void Compiler::TrackStatement(const Stmt& s) {
    if (!noSuspend_.empty()) {
        Fail(s.token, std::format("{} 에서는 track 블록을 쓸 수 없다", noSuspend_));
    }
    if (watchDepth_ > 0) {
        Fail(s.token, "watch 블록 안에서는 track 블록을 쓸 수 없다");
    }
    if (!allowTrack_) {
        Fail(s.token, "track 블록은 함수나 다른 track 블록 안에서 쓸 수 없다");
    }
    int captured = static_cast<int>(locals_.size());
    if (captured > 255) {
        Fail(s.token, "track 블록이 받을 변수가 너무 많다(255개를 넘는다)");
        return;
    }
    Compiler block(module_, nullptr);
    block.script_ = script_;  // 트랙 블록도 그 스크립트의 필드를 읽고 쓰고, go 할 수 있다
    ShareConsts(block);
    std::unique_ptr<Proto> proto = block.CompileTrack(s, locals_);
    int index = module_.AddProto(std::move(proto));
    Emit(EncodeABx(Op::Track, captured, index), s.token);
}

// 트랙 블록 하나를 Proto 로 컴파일한다. 바깥 변수는 같은 레지스터에 읽기 전용으로 둔다
std::unique_ptr<Proto> Compiler::CompileTrack(const Stmt& s, const std::vector<Local>& outer) {
    proto_ = std::make_unique<Proto>();
    proto_->name = std::format("{}:{}", s.token.line, s.token.column);  // 트랙 블록은 이름이 없어 자리로 부른다
    proto_->kind = ProtoKind::Track;
    proto_->script = script_ ? script_->index : -1;
    proto_->numParams = static_cast<int>(outer.size());
    returnValueError_ = "track 블록은 값을 돌려줄 수 없다";
    for (const Local& local : outer) {
        Local copy = local;
        copy.depth = 0;
        copy.readOnly = true;
        locals_.push_back(copy);
    }
    freeRegister_ = static_cast<int>(locals_.size());
    proto_->maxRegisters = freeRegister_;
    Statement(*s.branch);
    EmitReturnNil(s.token);
    return std::move(proto_);
}

// emit 시그널;  →  EMIT 시그널번호. 그 스크립트의 핸들러·트랙 블록·함수에서 쓴다
void Compiler::EmitStatement(const Stmt& s) {
    if (!script_) {
        Fail(s.token, "emit 은 스크립트 안에서만 쓸 수 있다");
    }
    int signal = FindSignal(s.name.text);
    if (signal < 0) {
        Fail(s.name, std::format("없는 시그널이다: {}", s.name.text));
    }
    Emit(EncodeABx(Op::Emit, 0, signal), s.token);
}

// 지금 스크립트의 시그널 번호. 없으면 -1. 이 코드를 선언한 스크립트의 private 시그널이 먼저다
int Compiler::FindSignal(std::string_view name) const {
    if (!script_) {
        return -1;
    }
    return VisibleMemberIndex(*script_, script_->signals, memberOwner_, name, [](std::string_view s) { return s; });
}

int Compiler::FindState(std::string_view name) const {
    if (!script_) {
        return -1;
    }
    for (size_t i = 0; i < script_->states.size(); i++) {
        if (script_->states[i]->name.text == name) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

// go 상태;  →  GO 상태번호. 그 스크립트의 핸들러(와 그 트랙 블록)에서만 쓴다
void Compiler::GoStatement(const Stmt& s) {
    if (!script_) {
        Fail(s.token, "go 는 스크립트의 핸들러 안에서만 쓸 수 있다");
    }
    if (!noGo_.empty()) {
        Fail(s.token, std::format("{} 에서는 go 할 수 없다", noGo_));
    }
    int index = FindState(s.name.text);
    if (index < 0) {
        Fail(s.name, std::format("없는 상태다: {}", s.name.text));
    }
    Emit(EncodeABx(Op::Go, 0, index), s.token);
}

// wait n;  →  WAIT rn. 틱 수는 int 다(0.5s 도 컴파일 타임에 틱 정수가 된다). 지역 변수면 그 레지스터를 바로 쓴다
// wait 시그널;  →  WAITS 시그널번호. 이름이 시그널이면 틱 수가 아니라 시그널을 기다린다(시그널은 필드·지역 변수와 이름이 겹칠 수 없다)
void Compiler::WaitStatement(const Stmt& s) {
    if (!noSuspend_.empty()) {
        Fail(s.token, std::format("{} 에서는 기다릴 수 없다", noSuspend_));
        return;
    }
    if (s.value->kind == ExprKind::Name) {
        if (int signal = FindSignal(s.value->token.text); signal >= 0) {
            Emit(EncodeABx(Op::WaitSignal, 0, signal), s.token);
            return;
        }
    }
    Type type = TypeOf(*s.value);
    if (failed_) {
        return;
    }
    if (type != StaticType::Int) {
        Fail(s.value->token, std::format("wait 의 틱 수는 int 여야 한다(받은 값: {})", TypeName(type)));
        return;
    }
    int mark = freeRegister_;
    Emit(EncodeABC(Op::Wait, Operand(*s.value), 0, 0), s.token);
    Release(mark);
}

// 레지스터를 먼저 잡고 초기값을 그 자리에 계산한 뒤 이름을 보이게 한다.
// 그래서 초기값 안에서는 자기 이름이 안 보인다(int x = x; 는 오류)
void Compiler::VarStatement(const Stmt& s) {
    CheckNewName(s.name);
    if (failed_) {
        return;
    }
    Type declared;
    // var 는 초기값의 타입으로 정한다(C# 의 타입 추론). 그 뒤로는 타입을 적은 변수와 같다. nil 로는 정할 수 없다
    if (s.token.kind == TokenKind::KwVar) {
        declared = TypeOf(*s.value);
        if (failed_) {
            return;
        }
        if (declared.Is(StaticType::Nil)) {
            Fail(s.value->token, "nil 로는 var 의 타입을 정할 수 없다");
            return;
        }
    } else {
        declared = ResolveType(s.token, false, s.arrayType, s.typeQualifier);
        if (failed_) {
            return;
        }
    }
    // 레코드 행·표 참조는 가리킬 상수가 있어야 한다. 기본값이 없다
    if ((declared.Is(StaticType::Record) || declared.Is(StaticType::Array)) && !s.value) {
        Fail(s.name, std::format("{} 변수는 초기값이 있어야 한다", TypeName(declared)));
        return;
    }
    int reg = Allocate(s.name);
    if (failed_) {
        return;
    }
    Local local{s.name.text, reg, declared, depth_};
    if (s.value) {
        Store(local, *s.value);
        if (failed_) {
            return;
        }
    } else {
        DefaultValue(local, s.name);
    }
    locals_.push_back(local);
}

// 초기값 없는 선언은 타입의 기본값으로 채운다
void Compiler::DefaultValue(const Local& local, const Token& at) {
    switch (local.declared.kind) {
        case StaticType::Int:
        case StaticType::Enum: LoadConstant(Value::Int(0), local.reg, at); return;
        case StaticType::Float: LoadConstant(Value::Float(0), local.reg, at); return;
        case StaticType::Bool: Emit(EncodeABC(Op::LoadBool, local.reg, 0, 0), at); return;
        case StaticType::String: LoadConstant(Value::String(strings_.Intern("")), local.reg, at); return;
        case StaticType::Object: LoadConstant(Value::Handle(ObjectHandle::Null()), local.reg, at); return;
        case StaticType::Vec2: LoadConstant(Value::Vec2(0.0f, 0.0f), local.reg, at); return;
        case StaticType::Vec3: LoadConstant(Value::Vec3(0.0f, 0.0f, 0.0f), local.reg, at); return;
        case StaticType::Vec4: LoadConstant(Value::Vec4(0.0f, 0.0f, 0.0f, 0.0f), local.reg, at); return;
        case StaticType::Quat: LoadConstant(Value::Quat(0.0f, 0.0f, 0.0f, 1.0f), local.reg, at); return;
        case StaticType::Color: LoadConstant(Value::Color(0.0f, 0.0f, 0.0f, 1.0f), local.reg, at); return;
        default: Emit(EncodeABC(Op::LoadNil, local.reg, 0, 0), at); return;
    }
}

// 필드는 임시에 계산하고 SETF 로 넣는다. 복합 대입·증감은 GETF 로 꺼내 계산한 뒤 넣는다
void Compiler::AssignStatement(const Stmt& s) {
    Place place = Writable(s.target->token);
    if (failed_) {
        return;
    }
    if (s.token.kind == TokenKind::Equal) {
        if (place.local) {
            Store(*place.local, *s.value);
            return;
        }
        CheckAssignable(place.type, TypeOf(*s.value), s.value->token);
        if (failed_) {
            return;
        }
        int mark = freeRegister_;
        int reg = Allocate(s.token);
        CompileAs(*s.value, place.type, reg);
        Emit(EncodeABC(Op::SetF, place.field->index, reg, 0), s.token);
        Release(mark);
        return;
    }
    // x += e  →  ADD x x e. 결과가 x 에 들어가야 한다(int 변수에 += 0.5 는 오류)
    Token opToken = s.token;
    opToken.kind = CompoundBase(s.token.kind);
    CheckAssignable(place.type, BinaryType(opToken, place.type, TypeOf(*s.value)), s.token);
    if (failed_) {
        return;
    }
    TypedBinary binary = SelectBinary(opToken.kind, place.type, TypeOf(*s.value));
    int mark = freeRegister_;
    int reg = place.local ? place.local->reg : LoadField(*place.field, s.token);
    int value = OperandAs(*s.value, binary.rightAs);
    Emit(EncodeABC(binary.op, reg, reg, value), s.token);
    if (place.field) {
        Emit(EncodeABC(Op::SetF, place.field->index, reg, 0), s.token);
    }
    Release(mark);
}

// 필드를 새 임시에 꺼낸다
int Compiler::LoadField(const FieldContext& field, const Token& at) {
    int reg = Allocate(at);
    Emit(EncodeABC(Op::GetF, reg, field.index, 0), at);
    return reg;
}

// x++  →  LOADK t 1; ADDI x x t   (float 변수면 LOADK t 1.0; ADDF x x t)
void Compiler::IncrementStatement(const Stmt& s) {
    Place place = Writable(s.target->token);
    if (failed_) {
        return;
    }
    if (!IsNumber(place.type)) {
        Fail(s.token, std::format("계산할 수 없다: {}{}", TypeName(place.type), s.token.text));
        return;
    }
    int mark = freeRegister_;
    bool isFloat = place.type == StaticType::Float;
    int reg = place.local ? place.local->reg : LoadField(*place.field, s.token);
    int one = Allocate(s.token);
    LoadConstant(isFloat ? Value::Float(1) : Value::Int(1), one, s.token);
    Op op = s.token.kind == TokenKind::PlusPlus ? (isFloat ? Op::AddF : Op::AddI) : (isFloat ? Op::SubF : Op::SubI);
    Emit(EncodeABC(op, reg, reg, one), s.token);
    if (place.field) {
        Emit(EncodeABC(Op::SetF, place.field->index, reg, 0), s.token);
    }
    Release(mark);
}

void Compiler::ReturnStatement(const Stmt& s) {
    if (noReturn_) {
        Fail(s.token, "defer 에서는 return 할 수 없다");
        return;
    }
    if (!returnValueError_.empty() && s.value) {
        Fail(s.token, std::string(returnValueError_));
    }
    if (self_ && self_->isVoid && s.value) {
        Fail(s.token, "void 함수는 값을 돌려줄 수 없다");
    }
    if (self_ && !self_->isVoid && !s.value) {
        Fail(s.token, "값을 돌려줘야 한다");
    }
    if (failed_) {
        return;
    }
    int mark = freeRegister_;
    if (s.value) {
        Emit(EncodeABC(Op::Return, ReturnValue(*s.value), 0, 0), s.token);
    } else {
        EmitReturnNil(s.token);
    }
    Release(mark);
}

void Compiler::EmitReturnNil(const Token& at) {
    int reg = Allocate(at);
    Emit(EncodeABC(Op::LoadNil, reg, 0, 0), at);
    Emit(EncodeABC(Op::Return, reg, 0, 0), at);
}

// 돌려줄 값이 든 레지스터. 반환 타입에 넣을 수 있어야 한다(타입을 적은 변수에 넣을 때와 같은 규칙). main 은 아무 값이나 돌려준다
int Compiler::ReturnValue(const Expr& value) {
    if (!self_) {
        return Operand(value);
    }
    Type want = self_->returns;
    Type actual = TypeOf(value);
    if (!Assignable(actual, want)) {
        Fail(value.token, std::format("돌려줄 수 없는 값이다(기대: {}, 받은 값: {})", TypeName(want),
                                      TypeName(actual)));
        return 0;
    }
    // int 를 float 로 돌려주면 임시에 바꿔 넣는다. 지역 변수는 그대로 둔다
    if (want != actual) {
        int reg = Allocate(value.token);
        CompileAs(value, want, reg);
        return reg;
    }
    return Operand(value);
}

// C# 처럼 값만 계산하고 버리는 문장은 쓸 수 없다. 식 문장은 호출이어야 하고, 돌려준 값은 버린다
void Compiler::ExprStatement(const Stmt& s) {
    const Expr& e = *s.value;
    // 값만 내는 내장 호출(Seconds)도 임시 레지스터에 계산하고 버린다
    if (e.kind == ExprKind::Wait || (e.kind == ExprKind::Call && IsSecondsCall(e))) {
        int mark = freeRegister_;
        CompileInto(e, Allocate(e.token));
        Release(mark);
        return;
    }
    if (e.kind != ExprKind::Call) {
        Fail(e.token, "문장으로 쓸 수 있는 식은 호출뿐이다");
        return;
    }
    int mark = freeRegister_;
    Callee callee = CheckedCall(e);
    if (failed_) {
        Release(mark);
        return;
    }
    EmitCall(e, callee, Allocate(e.token));
    Release(mark);
}

}  // namespace loom::detail
