// 컴파일러의 공개 진입점과 모듈 컴파일 순서(CompileProgramWithFiles), main·함수·핸들러 컴파일, 레지스터·상수·점프 방출과 이름 찾기를 맡는다
#include "Loom/Compiler.h"
#include "Loom/CompilerDetail.h"
#include "Loom/CompilerInternal.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <format>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

#include "Loom/Lexer.h"
#include "Loom/Parser.h"

namespace loom::detail {

// 맨 바깥 문장들. 함수 선언은 따로 컴파일하므로 건너뛴다. 끝까지 오면 nil 을 돌려준다.
// track 블록 뒤에 다른 문장이 오면 그 앞에 JOIN 을 낸다(앞선 트랙이 모두 끝난 뒤에 돈다). 끝에도 낸다
std::unique_ptr<Proto> Compiler::CompileMain(const std::vector<StmtPtr>& program) {
    proto_ = std::make_unique<Proto>();
    proto_->name = "main";
    allowTrack_ = true;
    Token end{TokenKind::Eof, "", program.empty() ? 1 : program.back()->token.line, 1};
    CompileBody(program, end, true);
    EmitReturnNil(end);
    return std::move(proto_);
}

// 핸들러 하나(enter, exit, update). 본문은 맨 바깥 문장처럼 컴파일한다(track 블록과 합류). exit·update 는 멈출 수 없고, exit 는 go 할 수 없다
// state 가 nullptr 이면 스크립트 바로 아래(모든 상태에 붙는) 핸들러다. 이름은 "스크립트.상태.핸들러", 그것은 "스크립트.핸들러"
std::unique_ptr<Proto> Compiler::CompileHandler(const ScriptContext& script, const Stmt* state, const Stmt& handler) {
    proto_ = std::make_unique<Proto>();
    TokenKind kind = handler.token.kind;
    std::string owner = state ? std::format("{}.{}", script.name, state->name.text) : std::string(script.name);
    proto_->name = kind == TokenKind::KwOn ? std::format("{}.on {}", owner, handler.name.text)
                                           : std::format("{}.{}", owner, handler.token.text);
    proto_->kind = ProtoKind::Handler;
    proto_->script = script.index;
    script_ = &script;
    allowTrack_ = true;
    noGo_ = kind == TokenKind::KwExit ? "exit" : "";
    if (kind == TokenKind::KwExit || kind == TokenKind::KwUpdate) {
        noSuspend_ = handler.token.text;  // exit·update 는 멈출 수 없다
    }
    // on 핸들러의 인자는 함수 인자처럼 r0 부터 들어온다(스케줄러가 이벤트의 인자를 넣어 띄운다)
    proto_->numParams = static_cast<int>(handler.params.size());
    for (const Param& param : handler.params) {
        CheckNewName(param.name);
        failed_ = false;
        Type paramType = ResolveType(param.type, false, param.array);
        failed_ = false;
        if (paramType.Is(StaticType::Record)) {
            Fail(param.type, "이벤트 인자로 레코드를 쓸 수 없다");
            failed_ = false;
            paramType = StaticType::Int;
        } else if (paramType.Is(StaticType::Array)) {
            Fail(param.type, "이벤트 인자로 표를 쓸 수 없다");
            failed_ = false;
            paramType = StaticType::Int;
        }
        locals_.push_back({param.name.text, Allocate(param.name), paramType, depth_});
    }
    returnValueError_ = "핸들러는 값을 돌려줄 수 없다";
    CompileBody(handler.branch->body, handler.token);
    EmitReturnNil(handler.token);
    return std::move(proto_);
}

// 오류에 쓰는 타입 이름. enum·record 는 선언 이름, 표는 요소 이름 뒤에 [] 를 붙인다(int[], Wave[])
std::string Compiler::TypeName(Type type) const {
    if (type.Is(StaticType::Array)) {
        return TypeName(ElementOf(type)) + "[]";
    }
    if (type.Is(StaticType::Enum) && type.index >= 0 && type.index < static_cast<int>(module_.enums.size())) {
        return std::string(module_.enums[type.index].name);
    }
    if (type.Is(StaticType::Record) && type.index >= 0 && type.index < static_cast<int>(module_.records.size())) {
        return std::string(module_.records[type.index].name);
    }
    return StaticTypeName(type.kind);
}

// 적은 타입을 푼다. array 면 그 타입을 요소로 하는 표 참조(int[])다. 표는 상수 배열을 가리키므로
// 상수 배열이 될 수 없는 요소(object, enum. enum 값은 int[] 에 담는다)의 표는 없다
Type Compiler::ResolveType(const Token& token, bool allowVoid, bool array) {
    if (array) {
        Type element = ResolveType(token);
        if (element.Is(StaticType::Object) || element.Is(StaticType::Enum)) {
            Fail(token, std::format("{} 상수 배열은 만들 수 없다", TypeName(element)));
        }
        return ArrayOf(element);
    }
    if (token.kind == TokenKind::KwVoid) {
        if (!allowVoid) {
            Fail(token, "void 는 함수의 반환 타입에만 쓸 수 있다");
        }
        return StaticType::Nil;
    }
    if (token.kind == TokenKind::Identifier) {
        int recIdx = module_.FindRecordIndex(token.text);
        if (recIdx >= 0) {
            return {StaticType::Record, recIdx};
        }
        int enumIdx = module_.FindEnumIndex(token.text);
        if (enumIdx >= 0) {
            return {StaticType::Enum, enumIdx};
        }
        Fail(token, std::format("선언하지 않은 타입이다: {}", token.text));
        return StaticType::Int;
    }
    return DeclaredType(token.kind);
}

// 인자는 호출한 쪽이 r0 부터 차례로 넣어 둔다. 그 레지스터에 이름을 붙이는 것으로 인자 받기가 끝난다.
// 인자 타입은 호출한 쪽이 검사했으므로(EmitArgument) 여기서는 검사하지 않는다
std::unique_ptr<Proto> Compiler::CompileFunction() {
    proto_ = std::make_unique<Proto>();
    const Stmt& decl = *self_->decl;
    proto_->name = std::string(decl.name.text);
    if (self_->script >= 0) {
        // 스크립트 안의 함수는 필드를 읽고 쓰고 go 할 수 있다. 부른 트랙의 인스턴스에서 돈다
        script_ = &module_.scripts[self_->script];
        proto_->script = script_->index;
        proto_->name = std::format("{}.{}", script_->name, decl.name.text);
    }
    proto_->numParams = static_cast<int>(decl.params.size());
    for (const Param& param : decl.params) {
        CheckNewName(param.name);
        failed_ = false;  // 진단은 남겼다. 인자 자리는 그대로 잡아야 뒤 인자의 레지스터가 맞는다
        locals_.push_back({param.name.text, Allocate(param.name), ResolveType(param.type, false, param.array), depth_});
    }
    Statement(*decl.branch);
    if (!self_->isVoid && !AlwaysReturns(*decl.branch)) {
        module_.AddError(decl.name, std::format("모든 경로에서 값을 돌려줘야 한다: {}", decl.name.text));
    }
    EmitReturnNil(decl.name);
    return std::move(proto_);
}

void Compiler::Fail(const Token& at, std::string message) {
    if (failed_) {
        return;
    }
    module_.AddError(at, std::move(message));
    failed_ = true;
}

// ---- 레지스터 ----------------------------------------------------------------------------------------------

// 레지스터는 스택처럼 준다. 맨 위 하나를 주고, 다 쓰면 잡기 전 높이로 되돌린다(Release)
int Compiler::Allocate(const Token& at) {
    if (freeRegister_ >= kMaxRegisters) {
        // 이 컴파일은 실패로 끝나 모듈을 내지 않는다. 8비트 칸에 넘치는 번호를 담지 않게 마지막 레지스터를 준다
        Fail(at, "레지스터가 모자란다(256개를 넘는다)");
        return kMaxRegisters - 1;
    }
    int reg = freeRegister_++;
    proto_->maxRegisters = std::max(proto_->maxRegisters, freeRegister_);
    return reg;
}

// ---- 상수와 명령 -------------------------------------------------------------------------------------------

// 상수 풀에서 같은 상수인가. 실수 성분은 비트로 견준다(0.0 과 -0.0 은 == 로는 같지만 1 / x 의 부호가 다르다)
bool Compiler::SameConstant(const Value& a, const Value& b) {
    if (a.type != b.type) {
        return false;
    }
    switch (a.type) {
        case ValueType::Float: return std::bit_cast<uint64_t>(a.number) == std::bit_cast<uint64_t>(b.number);
        case ValueType::Vec2: return std::memcmp(&a.vec2, &b.vec2, sizeof(a.vec2)) == 0;
        case ValueType::Vec3: return std::memcmp(&a.vec3, &b.vec3, sizeof(a.vec3)) == 0;
        case ValueType::Vec4: return std::memcmp(&a.vec4, &b.vec4, sizeof(a.vec4)) == 0;
        case ValueType::Quat: return std::memcmp(&a.quat, &b.quat, sizeof(a.quat)) == 0;
        case ValueType::Color: return std::memcmp(&a.color, &b.color, sizeof(a.color)) == 0;
        default: return ValuesEqual(a, b);
    }
}

// 같은 상수는 한 번만 넣는다. 종류도 같아야 한다(정수 1 과 실수 1.0 은 다른 상수)
int Compiler::Constant(const Value& value, const Token& at) {
    std::vector<Value>& constants = proto_->constants;
    for (size_t i = 0; i < constants.size(); i++) {
        if (SameConstant(constants[i], value)) {
            return static_cast<int>(i);
        }
    }
    if (constants.size() >= kMaxConstants) {
        Fail(at, "상수가 너무 많다(65536개를 넘는다)");
    }
    constants.push_back(value);
    return static_cast<int>(constants.size() - 1);
}

void Compiler::Emit(Instruction instruction, const Token& at) {
    proto_->code.push_back(instruction);
    proto_->positions.push_back({at.line, at.column, at.file});
}

void Compiler::LoadConstant(const Value& value, int target, const Token& at) {
    Emit(EncodeABx(Op::LoadK, target, Constant(value, at)), at);
}

// 컴파일 타임에 아는 값을 레지스터에 싣는다. nil·bool 은 상수 표를 안 쓰는 명령이 있다
void Compiler::LoadValue(const Value& value, int target, const Token& at) {
    switch (value.type) {
        case ValueType::Nil: Emit(EncodeABC(Op::LoadNil, target, 0, 0), at); return;
        case ValueType::Bool: Emit(EncodeABC(Op::LoadBool, target, value.boolean ? 1 : 0, 0), at); return;
        default: LoadConstant(value, target, at); return;
    }
}

// ---- 점프 ---------------------------------------------------------------------------------------------------

// 도착할 곳을 아직 모르는 점프를 낸다(거리 0). 나중에 PatchJump 로 채운다
size_t Compiler::EmitJump(Op op, int reg, const Token& at) {
    Emit(EncodeAsBx(op, reg, 0), at);
    return Here() - 1;
}

// jump 번 점프가 target 번 명령으로 가게 거리를 채운다. 거리는 점프 다음 명령에서부터 잰다
void Compiler::PatchJump(size_t jump, size_t target) {
    int distance = static_cast<int>(target) - static_cast<int>(jump) - 1;
    if (distance < -kJumpBias || distance > 0xFFFF - kJumpBias) {
        SourcePos at = proto_->positions[jump];
        Fail(Token{TokenKind::Eof, "", at.line, at.column, at.file}, "점프가 너무 멀다(명령 32767개를 넘는다)");
    }
    Instruction& i = proto_->code[jump];
    i = EncodeAsBx(GetOp(i), GetA(i), distance);
}

// ---- 이름 ---------------------------------------------------------------------------------------------------

const Compiler::Local* Compiler::FindLocal(std::string_view name) const {
    for (auto it = locals_.rbegin(); it != locals_.rend(); ++it) {
        if (it->name == name) {
            return &*it;
        }
    }
    return nullptr;
}

// 핸들러 안이면 그 스크립트의 필드
const FieldContext* Compiler::FindField(std::string_view name) const {
    if (!script_) {
        return nullptr;
    }
    for (const FieldContext& field : script_->fields) {
        if (field.name == name) {
            return &field;
        }
    }
    return nullptr;
}

// 지역 상수 → 스크립트 상수 → 전역 상수 순서로 찾는다
const ConstInfo* Compiler::FindConst(std::string_view name) const {
    for (auto it = consts_.rbegin(); it != consts_.rend(); ++it) {
        if (it->name == name) {
            return &*it;
        }
    }
    if (script_) {
        for (const ConstInfo& c : script_->constants) {
            if (c.name == name) {
                return &c;
            }
        }
    }
    for (const ConstInfo& c : module_.constants) {
        if (c.name == name) {
            return &c;
        }
    }
    return nullptr;
}

const ConstArrayInfo* Compiler::FindConstArray(std::string_view name) const {
    for (auto it = localArrays_.rbegin(); it != localArrays_.rend(); ++it) {
        if (it->name == name) {
            return &*it;
        }
    }
    if (script_) {
        for (const ConstArrayInfo& a : script_->arrays) {
            if (a.name == name) {
                return &a;
            }
        }
    }
    for (const ConstArrayInfo& a : module_.arrays) {
        if (a.name == name) {
            return &a;
        }
    }
    return nullptr;
}

const EnumInfo* Compiler::FindEnumVisible(std::string_view name) const {
    if (FindLocal(name) || FindField(name) || FindConst(name) || FindConstArray(name)) {
        return nullptr;
    }
    return module_.FindEnum(name);
}

const Compiler::Local& Compiler::Resolve(const Token& name) {
    if (const Local* local = FindLocal(name.text)) {
        return *local;
    }
    Fail(name, std::format("선언하지 않은 이름이다: {}", name.text));
    static const Local kDummyLocal{"", 0, StaticType::Int, 0, false};
    return kDummyLocal;
}

Compiler::Place Compiler::Writable(const Token& name) {
    if (const Local* local = FindLocal(name.text)) {
        if (local->readOnly) {
            Fail(name, std::format("{} 밖의 변수는 읽기만 한다: {}", readOnlyOwner_, name.text));
        }
        return {local, nullptr, local->declared};
    }
    if (const FieldContext* field = FindField(name.text)) {
        return {nullptr, field, field->type};
    }
    if (FindConst(name.text) || FindConstArray(name.text)) {
        Fail(name, std::format("상수에는 넣을 수 없다: {}", name.text));
    }
    if (FindProperty(name.text) >= 0) {
        Fail(name, std::format("속성에는 넣을 수 없다: {}", name.text));
    }
    Fail(name, std::format("선언하지 않은 이름이다: {}", name.text));
    return {nullptr, nullptr, StaticType::Int};
}

// C# 처럼 바깥 블록에 같은 이름이 보이면 새로 선언할 수 없다(가리기 금지). 함수·호스트 함수 이름과도 겹칠 수 없다
void Compiler::CheckNewName(const Token& name) {
    for (const Local& local : locals_) {
        if (local.name == name.text) {
            Fail(name, std::format("이미 있는 이름이다: {}", name.text));
        }
    }
    if (IsBuiltinName(name.text) || FindCallee(name.text) || FindField(name.text) || FindSignal(name.text) >= 0 ||
        FindConst(name.text) || FindConstArray(name.text)) {
        Fail(name, std::format("이미 있는 이름이다: {}", name.text));
    }
}

// 이름으로 부를 것을 찾는다. 스크립트 함수가 먼저고, 없으면 호스트 함수다(둘이 겹치는 이름은 CompileProgram 이 막는다)
std::optional<Callee> Compiler::FindCallee(std::string_view name) const {
    if (const FunctionInfo* fn = FindFunction(name)) {
        return Callee{fn->name, false, fn->index, fn->params, false, fn->returns, fn->isVoid, false, false, false, fn};
    }
    int index = module_.host.IndexOf(name);
    if (index < 0) {
        return std::nullopt;
    }
    const HostFunction& fn = module_.host.At(index);
    Callee callee{fn.name, true, index, {}, fn.variadic, StaticType::Nil, !fn.returns, fn.waits, fn.property,
                  false, nullptr, fn.formatParam};
    for (HostType param : fn.params) {
        callee.params.push_back(FromHostType(param));
    }
    if (fn.returns) {
        callee.returns = FromHostType(*fn.returns);
    }
    return callee;
}

// 맨 바깥 함수, 또는 지금 스크립트 안의 함수
const FunctionInfo* Compiler::FindFunction(std::string_view name) const {
    return LookupFunction(module_, name, script_ ? script_->index : -1);
}

// 호스트 속성이면 그 호스트 함수 번호, 아니면 -1
int Compiler::FindProperty(std::string_view name) const {
    int index = module_.host.IndexOf(name);
    return index >= 0 && module_.host.At(index).property ? index : -1;
}

namespace {

CompileResult CompileProgramWithFiles(const std::vector<StmtPtr>& program, std::vector<std::string> files,
                                      StringPool& strings, const Host& host, const CompileOptions& options) {
    if (options.tickRate <= 0) {
        CompileResult result;
        Diagnostic d;
        d.file = files.empty() ? "" : files.front();
        d.message = "tickRate 는 1 이상이어야 한다";
        result.diagnostics.push_back(std::move(d));
        return result;
    }
    ModuleContext context{strings, host, options, {}, {}, {}, {}, {}, std::move(files)};

    // 호스트가 등록한 enum 을 전역 enum 목록에 미리 올려 스크립트에서 선언 없이 쓰게 한다
    for (const HostEnum& hostEnum : host.Enums()) {
        EnumInfo info;
        info.name = hostEnum.name;
        info.members.reserve(hostEnum.members.size());
        for (const auto& [memberName, memberValue] : hostEnum.members) {
            info.members.emplace_back(memberName, memberValue);
        }
        context.enums.push_back(std::move(info));
    }

    // 언어 내장 상수 TickRate. 초 리터럴과 같은 options.tickRate 를 쓴다. 선언과 겹치면 아래 중복 검사가 막는다
    context.constants.push_back({kTickRateName, StaticType::Int, Value::Int(options.tickRate), 0});

    // 1단계: 전역 enum, record 를 먼저 모은다 (함수의 인자·반환 타입에서 쓸 수 있다)
    for (const StmtPtr& stmt : program) {
        if (stmt->kind != StmtKind::Enum && stmt->kind != StmtKind::Record) {
            continue;
        }
        const Token& name = stmt->name;
        bool duplicate = IsBuiltinName(name.text) || host.Find(name.text) != nullptr;
        for (const EnumInfo& en : context.enums) {
            duplicate |= en.name == name.text;
        }
        for (const RecordInfo& rec : context.records) {
            duplicate |= rec.name == name.text;
        }
        if (duplicate) {
            context.AddError(name, std::format("이미 있는 이름이다: {}", name.text));
            continue;
        }
        if (stmt->kind == StmtKind::Enum) {
            context.enums.push_back(Compiler(context, nullptr).EvalEnum(*stmt));
        } else {
            context.records.push_back(Compiler(context, nullptr).EvalRecord(*stmt));
        }
    }

    // 2단계: 함수를 먼저 다 모은다. 그래야 선언보다 앞에서 부르거나 서로 부를(재귀) 수 있다
    for (const StmtPtr& stmt : program) {
        if (stmt->kind != StmtKind::Function) {
            continue;
        }
        const Token& name = stmt->name;
        bool duplicate = IsBuiltinName(name.text);
        for (const FunctionInfo& fn : context.functions) {
            duplicate |= fn.name == name.text;
        }
        for (const EnumInfo& en : context.enums) {
            duplicate |= en.name == name.text;
        }
        for (const RecordInfo& rec : context.records) {
            duplicate |= rec.name == name.text;
        }
        if (duplicate || host.Find(name.text) || host.FindEnum(name.text)) {
            context.AddError(name, std::format("이미 있는 이름이다: {}", name.text));
            continue;
        }
        Compiler tc(context, nullptr);
        std::vector<Type> params;
        for (const Param& param : stmt->params) {
            tc.ClearFailed();
            params.push_back(tc.ResolveType(param.type, false, param.array));
        }
        bool isVoid = stmt->token.kind == TokenKind::KwVoid && !stmt->arrayType;
        tc.ClearFailed();
        Type retType = tc.ResolveType(stmt->token, true, stmt->arrayType);
        context.functions.push_back({name.text, static_cast<int>(context.functions.size()) + 1, std::move(params),
                                     retType, isVoid, stmt.get()});
    }

    // 전역 상수, 상수 배열을 선언 순서대로 모은다. 스크립트와 함수에서 바로 쓸 수 있다
    for (const StmtPtr& stmt : program) {
        if (stmt->kind != StmtKind::Const && stmt->kind != StmtKind::ConstArray) {
            continue;
        }
        const Token& name = stmt->name;
        bool duplicate = IsBuiltinName(name.text) || host.Find(name.text) != nullptr;
        for (const FunctionInfo& fn : context.functions) {
            duplicate |= fn.name == name.text;
        }
        for (const ConstInfo& c : context.constants) {
            duplicate |= c.name == name.text;
        }
        for (const ConstArrayInfo& a : context.arrays) {
            duplicate |= a.name == name.text;
        }
        for (const EnumInfo& en : context.enums) {
            duplicate |= en.name == name.text;
        }
        for (const RecordInfo& rec : context.records) {
            duplicate |= rec.name == name.text;
        }
        if (duplicate) {
            context.AddError(name, std::format("이미 있는 이름이다: {}", name.text));
            continue;
        }
        if (stmt->kind == StmtKind::ConstArray) {
            context.arrays.push_back(Compiler(context, nullptr).EvalConstArray(*stmt, 0));
        } else {
            Type constType;
            Value val = Compiler(context, nullptr).EvalConst(*stmt, nullptr, &constType);
            context.constants.push_back({name.text, constType, val, 0});
        }
    }

    // 스크립트도 먼저 모은다. 이름, 필드, 상태 이름을 알아야 핸들러를 컴파일할 수 있다.
    // 상속할 스크립트는 선언 순서와 상관없이 찾는다
    std::vector<const Stmt*> scriptDecls;
    for (const StmtPtr& stmt : program) {
        if (stmt->kind == StmtKind::Script) {
            scriptDecls.push_back(stmt.get());
        }
    }
    for (const Stmt* decl : scriptDecls) {
        CollectScript(context, *decl, scriptDecls);
    }

    // 함수를 다 모았으니 어느 함수가 멈출 수 있는지 정한다(update·exit 에서 부르는 것을 막는 데 쓴다)
    InferEffects(context);

    // 2단계: main(0 번)과 함수들을 차례로 컴파일한다
    auto module = std::make_unique<Module>();
    module->files = context.files;
    for (size_t i = 0; i < host.Size(); i++) {
        module->hostNames.push_back(host.DisplayName(static_cast<int>(i)));
        module->hostSignatures.push_back(host.Signature(static_cast<int>(i)));
    }
    module->constants = ExportConstants(context.constants, context.arrays);
    module->functions.push_back(Compiler(context, nullptr).CompileMain(program));
    for (const FunctionInfo& fn : context.functions) {
        module->functions.push_back(Compiler(context, &fn).CompileFunction());
    }
    CompileScripts(context, *module);
    for (std::unique_ptr<Proto>& proto : context.extra) {
        module->functions.push_back(std::move(proto));
    }

    // 함수마다 따로 컴파일해 진단이 섞였다. 파일 순서 → 줄 → 열 순으로 정렬한다
    auto fileIndex = [&](std::string_view file) -> int {
        for (size_t i = 0; i < context.files.size(); i++) {
            if (context.files[i] == file) {
                return static_cast<int>(i);
            }
        }
        return -1;
    };
    std::stable_sort(context.diagnostics.begin(), context.diagnostics.end(),
                     [&](const Diagnostic& a, const Diagnostic& b) {
                         int fa = fileIndex(a.file);
                         int fb = fileIndex(b.file);
                         if (fa != fb) return fa < fb;
                         return a.line != b.line ? a.line < b.line : a.column < b.column;
                     });
    // 상속한 핸들러는 스크립트마다 따로 컴파일하므로 같은 자리의 같은 진단이 여러 번 나올 수 있다. 처음 것만 남긴다
    std::vector<Diagnostic> unique;
    for (Diagnostic& d : context.diagnostics) {
        bool seen = false;
        for (const Diagnostic& u : unique) {
            seen |= u.file == d.file && u.line == d.line && u.column == d.column && u.message == d.message;
        }
        if (!seen) {
            unique.push_back(std::move(d));
        }
    }
    context.diagnostics = std::move(unique);
    CompileResult result;
    if (context.diagnostics.empty()) {
        module->arrays = std::move(context.moduleArrays);
        result.module = std::move(module);
    }
    result.diagnostics = std::move(context.diagnostics);
    return result;
}

}  // namespace

}  // namespace loom::detail

namespace loom {

CompileResult CompileSource(std::string_view source, StringPool& strings, const Host& host,
                            const CompileOptions& options) {
    std::vector<Token> tokens = Lex(source);
    Parser parser(std::move(tokens));
    std::vector<StmtPtr> program = parser.Program();
    if (!parser.Diagnostics().empty()) {
        return CompileResult{nullptr, parser.Diagnostics()};
    }
    return CompileProgram(program, strings, host, options);
}

CompileResult CompileProgram(const std::vector<StmtPtr>& program, StringPool& strings, const Host& host,
                             const CompileOptions& options) {
    return detail::CompileProgramWithFiles(program, {}, strings, host, options);
}

CompileResult CompileUnits(std::span<const SourceUnit> units, StringPool& strings, const Host& host,
                           const CompileOptions& options) {
    std::vector<StmtPtr> combined;
    std::vector<std::string> files;
    files.reserve(units.size());
    std::vector<Diagnostic> parseDiagnostics;

    for (size_t i = 0; i < units.size(); i++) {
        files.push_back(units[i].name);
        std::vector<Token> tokens = Lex(units[i].source, static_cast<int>(i));
        Parser parser(std::move(tokens), units[i].name);
        std::vector<StmtPtr> stmts = parser.Program();
        if (!parser.Diagnostics().empty()) {
            for (const Diagnostic& d : parser.Diagnostics()) {
                parseDiagnostics.push_back(d);
            }
        } else if (parseDiagnostics.empty()) {
            for (StmtPtr& s : stmts) {
                combined.push_back(std::move(s));
            }
        }
    }

    if (!parseDiagnostics.empty()) {
        return CompileResult{nullptr, std::move(parseDiagnostics)};
    }
    return detail::CompileProgramWithFiles(combined, std::move(files), strings, host, options);
}

}  // namespace loom
