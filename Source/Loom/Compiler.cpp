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
    currentFile_ = handler.token.file;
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
        Type paramType = ResolveType(param.type, false, param.array, param.typeQualifier);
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

// 오류에 쓰는 타입 이름. enum·record 는 선언 이름(private 접두사는 뺀다), 표는 요소 이름 뒤에 [] 를 붙인다(int[], Wave[])
std::string Compiler::TypeName(Type type) const {
    if (type.Is(StaticType::Array)) {
        return TypeName(ElementOf(type)) + "[]";
    }
    if (type.Is(StaticType::Enum) && type.index >= 0 && type.index < static_cast<int>(module_.enums.size())) {
        return DisplaySymbolName(module_.enums[type.index].name);
    }
    if (type.Is(StaticType::Record) && type.index >= 0 && type.index < static_cast<int>(module_.records.size())) {
        return DisplaySymbolName(module_.records[type.index].name);
    }
    return StaticTypeName(type.kind);
}

// 적은 타입을 푼다. array 면 그 타입을 요소로 하는 표 참조(int[])다. 표는 상수 배열을 가리키므로
// 상수 배열이 될 수 없는 요소(object, enum. enum 값은 int[] 에 담는다)의 표는 없다
Type Compiler::ResolveType(const Token& token, bool allowVoid, bool array, const Token& qualifier) {
    if (array) {
        Type element = ResolveType(token, false, false, qualifier);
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
        if (!qualifier.text.empty() && !module_.HasNamespace(qualifier.text)) {
            Fail(qualifier, std::format("선언하지 않은 네임스페이스다: {}", qualifier.text));
            return StaticType::Int;
        }
        int recIdx = module_.FindRecordIndex(token.text, currentFile_, qualifier.text);
        if (recIdx >= 0) {
            return {StaticType::Record, recIdx};
        }
        int enumIdx = module_.FindEnumIndex(token.text, currentFile_, qualifier.text);
        if (enumIdx >= 0) {
            return {StaticType::Enum, enumIdx};
        }
        if (!qualifier.text.empty()) {
            Fail(token, std::format("선언하지 않은 타입이다: {}.{}", qualifier.text, token.text));
        } else {
            Fail(token, std::format("선언하지 않은 타입이다: {}", token.text));
        }
        return StaticType::Int;
    }
    return DeclaredType(token.kind);
}

// 인자는 호출한 쪽이 r0 부터 차례로 넣어 둔다. 그 레지스터에 이름을 붙이는 것으로 인자 받기가 끝난다.
// 인자 타입은 호출한 쪽이 검사했으므로(EmitArgument) 여기서는 검사하지 않는다
std::unique_ptr<Proto> Compiler::CompileFunction() {
    proto_ = std::make_unique<Proto>();
    const Stmt& decl = *self_->decl;
    currentFile_ = decl.name.file;
    proto_->name = std::string(self_->name);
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
        locals_.push_back(
            {param.name.text, Allocate(param.name), ResolveType(param.type, false, param.array, param.typeQualifier), depth_});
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

// 지역 상수 → 스크립트 상수 → 파일 private/네임스페이스/전역 상수 순서로 찾는다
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
    return module_.FindGlobalConst(name, currentFile_);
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
    return module_.FindGlobalConstArray(name, currentFile_);
}

const EnumInfo* Compiler::FindEnumVisible(std::string_view name) const {
    if (FindLocal(name) || FindField(name) || FindConst(name) || FindConstArray(name)) {
        return nullptr;
    }
    return module_.FindEnum(name, currentFile_);
}

// 멤버 접근·메서드 호출마다 불리므로 네임스페이스 이름인지부터 본다(네임스페이스가 없는 프로젝트는 바로 끝난다)
bool Compiler::IsVisibleNamespace(std::string_view name) const {
    if (!module_.HasNamespace(name)) {
        return false;
    }
    return !(FindLocal(name) || FindField(name) || FindConst(name) || FindConstArray(name) || FindEnumVisible(name));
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
    return LookupFunction(module_, name, script_ ? script_->index : -1, currentFile_);
}

// 호스트 속성이면 그 호스트 함수 번호, 아니면 -1
int Compiler::FindProperty(std::string_view name) const {
    int index = module_.host.IndexOf(name);
    return index >= 0 && module_.host.At(index).property ? index : -1;
}

namespace {

CompileResult CompileProgramWithFiles(const std::vector<StmtPtr>& program, std::vector<std::string> files,
                                      std::vector<int> fileLayers, StringPool& strings, const Host& host,
                                      const CompileOptions& options) {
    if (options.tickRate <= 0) {
        CompileResult result;
        Diagnostic d;
        d.file = files.empty() ? "" : files.front();
        d.message = "tickRate 는 1 이상이어야 한다";
        result.diagnostics.push_back(std::move(d));
        return result;
    }
    ModuleContext context{strings, host, options, {}, {}, {}, {}, {}, std::move(files)};
    context.fileLayers = std::move(fileLayers);
    context.fileNamespaces.resize(context.files.size());

    // 0단계: 파일별 namespace 선언을 모은다
    for (const StmtPtr& stmt : program) {
        if (stmt->kind != StmtKind::Namespace) {
            continue;
        }
        const Token& name = stmt->name;
        if (IsBuiltinName(name.text) || host.Find(name.text) != nullptr || host.FindEnum(name.text) != nullptr) {
            context.AddError(name, std::format("이미 있는 이름이다: {}", name.text));
            continue;
        }
        if (name.file >= 0 && name.file < static_cast<int>(context.fileNamespaces.size())) {
            context.fileNamespaces[name.file] = std::string(name.text);
        } else {
            context.defaultNamespace = std::string(name.text);
        }
        if (!context.HasNamespace(name.text)) {
            context.namespaces.emplace_back(name.text);
        }
    }

    // 호스트가 등록한 enum 을 전역 enum 목록에 미리 올려 스크립트에서 선언 없이 쓰게 한다
    for (const HostEnum& hostEnum : host.Enums()) {
        EnumInfo info;
        info.name = hostEnum.name;
        info.shortName = hostEnum.name;
        info.members.reserve(hostEnum.members.size());
        for (const auto& [memberName, memberValue] : hostEnum.members) {
            info.members.emplace_back(memberName, memberValue);
        }
        context.enums.push_back(std::move(info));
    }

    // 언어 내장 상수 TickRate. 초 리터럴과 같은 options.tickRate 를 쓴다. 선언과 겹치면 아래 중복 검사가 막는다
    context.constants.push_back({kTickRateName, StaticType::Int, Value::Int(options.tickRate), 0, kTickRateName});

    // 선언 수집은 (레이어 오름차순, 원래 순서)로 수행해 상위 레이어 override 가 항상 베이스 뒤에 오게 한다
    std::vector<const Stmt*> orderedStmts;
    orderedStmts.reserve(program.size());
    for (const StmtPtr& stmt : program) {
        orderedStmts.push_back(stmt.get());
    }
    std::stable_sort(orderedStmts.begin(), orderedStmts.end(), [&](const Stmt* a, const Stmt* b) {
        const int fa = a->name.file >= 0 ? a->name.file : a->token.file;
        const int fb = b->name.file >= 0 ? b->name.file : b->token.file;
        return context.FileLayer(fa) < context.FileLayer(fb);
    });

    auto collidesWith = [&](bool isPrivate, std::string_view ns, int file, std::string_view shortName,
                            bool otherPrivate, std::string_view otherNs, int otherFile,
                            std::string_view otherShort) -> bool {
        if (shortName != otherShort) {
            return false;
        }
        if (isPrivate) {
            return otherFile == file;
        }
        if (otherPrivate) {
            return otherFile == file;
        }
        return ns == otherNs;
    };

    // 1단계: 전역 enum, record 를 먼저 모은다 (함수의 인자·반환 타입에서 쓸 수 있다).
    // record 필드 타입은 모을 때 바로 푼다. 모드가 바꾼 파일은 레이어 순서로 뒤에 오므로, enum 을 모두 모은 뒤 record 를 모아 파일 순서에 기대지 않는다
    std::vector<const Stmt*> typeDecls;
    for (const StmtKind kind : {StmtKind::Enum, StmtKind::Record}) {
        for (const Stmt* stmt : orderedStmts) {
            if (stmt->kind == kind) {
                typeDecls.push_back(stmt);
            }
        }
    }
    for (const Stmt* stmt : typeDecls) {
        const Token& name = stmt->name;
        const std::string_view ns = stmt->isPrivate ? std::string_view{} : context.FileNamespace(name.file);
        // 호스트 enum 이름은 private·네임스페이스 안에서도 쓸 수 없다(함수·상수와 같은 규칙)
        bool duplicate = IsBuiltinName(name.text) || host.Find(name.text) != nullptr || host.FindEnum(name.text) != nullptr ||
                         (!stmt->isPrivate && ns.empty() && context.HasNamespace(name.text));
        int prevFile = -1;
        int prevLine = 0;
        for (const EnumInfo& en : context.enums) {
            const std::string_view oShort = en.shortName.empty() ? en.name : en.shortName;
            if (collidesWith(stmt->isPrivate, ns, name.file, name.text, en.isPrivate, en.ns, en.declFile, oShort)) {
                duplicate = true;
                prevFile = en.declFile;
                prevLine = en.declLine;
                break;
            }
        }
        if (!duplicate) {
            for (const RecordInfo& rec : context.records) {
                const std::string_view oShort = rec.shortName.empty() ? rec.name : rec.shortName;
                if (collidesWith(stmt->isPrivate, ns, name.file, name.text, rec.isPrivate, rec.ns, rec.declFile, oShort)) {
                    duplicate = true;
                    prevFile = rec.declFile;
                    prevLine = rec.declLine;
                    break;
                }
            }
        }
        if (duplicate) {
            context.AddError(name, context.FormatDuplicateMessage(name.text, name, prevFile, prevLine));
            continue;
        }
        if (stmt->kind == StmtKind::Enum) {
            EnumInfo en = Compiler(context, nullptr).EvalEnum(*stmt);
            en.shortName = name.text;
            en.ns = ns;
            en.declFile = name.file;
            en.declLine = name.line;
            en.declLayer = context.FileLayer(name.file);
            en.isPrivate = stmt->isPrivate;
            en.name = context.MakeSymbolName(ns, name.text, stmt->isPrivate, name.file);
            context.enums.push_back(std::move(en));
        } else {
            RecordInfo rec = Compiler(context, nullptr).EvalRecord(*stmt);
            rec.shortName = name.text;
            rec.ns = ns;
            rec.declFile = name.file;
            rec.declLine = name.line;
            rec.declLayer = context.FileLayer(name.file);
            rec.isPrivate = stmt->isPrivate;
            rec.name = context.MakeSymbolName(ns, name.text, stmt->isPrivate, name.file);
            context.records.push_back(std::move(rec));
        }
    }

    // 2단계: 함수를 먼저 다 모은다. 그래야 선언보다 앞에서 부르거나 서로 부를(재귀) 수 있다
    for (const Stmt* stmt : orderedStmts) {
        if (stmt->kind != StmtKind::Function) {
            continue;
        }
        const Token& name = stmt->name;
        const std::string_view ns = stmt->isPrivate ? std::string_view{} : context.FileNamespace(name.file);
        const int curLayer = context.FileLayer(name.file);

        Compiler tc(context, nullptr);
        tc.SetCurrentFile(name.file);
        std::vector<Type> params;
        for (const Param& param : stmt->params) {
            tc.ClearFailed();
            params.push_back(tc.ResolveType(param.type, false, param.array, param.typeQualifier));
        }
        bool isVoid = stmt->token.kind == TokenKind::KwVoid && !stmt->arrayType;
        tc.ClearFailed();
        Type retType = tc.ResolveType(stmt->token, true, stmt->arrayType, stmt->typeQualifier);

        if (stmt->isOverride) {
            if (curLayer <= 0) {
                context.AddError(name, std::format("override 는 상위 레이어(모드)에서만 쓸 수 있다: {}", name.text));
                continue;
            }
            FunctionInfo* target = nullptr;
            for (FunctionInfo& fn : context.functions) {
                if (fn.script < 0 && !fn.isPrivate && fn.ns == ns &&
                    (fn.shortName.empty() ? fn.name : fn.shortName) == name.text) {
                    target = &fn;
                    break;
                }
            }
            if (!target) {
                context.AddError(name, std::format("덮어쓸 함수가 없다: {}", name.text));
                continue;
            }
            if (target->declLayer >= curLayer) {
                context.AddError(name, std::format("같은 레이어에서 중복 override 할 수 없다: {}", name.text));
                continue;
            }
            if (target->isVoid != isVoid || target->returns != retType || target->params != params) {
                context.AddError(name, std::format("함수 {} 의 인자·반환 타입이 덮어쓰는 대상과 다르다", name.text));
                continue;
            }
            target->decl = stmt;
            target->declFile = name.file;
            target->declLine = name.line;
            target->declLayer = curLayer;
            continue;
        }

        bool duplicate = IsBuiltinName(name.text) || host.Find(name.text) != nullptr || host.FindEnum(name.text) != nullptr ||
                         (!stmt->isPrivate && ns.empty() && context.HasNamespace(name.text));
        int prevFile = -1;
        int prevLine = 0;
        for (const FunctionInfo& fn : context.functions) {
            if (fn.script >= 0) continue;
            const std::string_view oShort = fn.shortName.empty() ? fn.name : fn.shortName;
            if (collidesWith(stmt->isPrivate, ns, name.file, name.text, fn.isPrivate, fn.ns, fn.declFile, oShort)) {
                duplicate = true;
                prevFile = fn.declFile;
                prevLine = fn.declLine;
                break;
            }
        }
        if (!duplicate) {
            for (const EnumInfo& en : context.enums) {
                const std::string_view oShort = en.shortName.empty() ? en.name : en.shortName;
                if (collidesWith(stmt->isPrivate, ns, name.file, name.text, en.isPrivate, en.ns, en.declFile, oShort)) {
                    duplicate = true;
                    prevFile = en.declFile;
                    prevLine = en.declLine;
                    break;
                }
            }
        }
        if (!duplicate) {
            for (const RecordInfo& rec : context.records) {
                const std::string_view oShort = rec.shortName.empty() ? rec.name : rec.shortName;
                if (collidesWith(stmt->isPrivate, ns, name.file, name.text, rec.isPrivate, rec.ns, rec.declFile, oShort)) {
                    duplicate = true;
                    prevFile = rec.declFile;
                    prevLine = rec.declLine;
                    break;
                }
            }
        }
        if (duplicate) {
            context.AddError(name, context.FormatDuplicateMessage(name.text, name, prevFile, prevLine));
            continue;
        }
        const std::string_view fullName = context.MakeSymbolName(ns, name.text, stmt->isPrivate, name.file);
        context.functions.push_back({fullName, static_cast<int>(context.functions.size()) + 1, std::move(params),
                                     retType, isVoid, stmt, -1, name.text, ns, name.file, name.line, curLayer,
                                     stmt->isPrivate});
    }

    // 전역 상수·상수 배열은 먼저 최종 선언(override 반영)을 확정한 뒤 평가해, override 된 상수를 참조하는 종속 상수도 새 값을 보게 한다
    struct GlobalConstEntry {
        const Stmt* decl = nullptr;
        std::string_view fullName{};
        std::string_view shortName{};
        std::string_view ns{};
        int baseFile = -1;
        int baseLine = 0;
        int declFile = -1;
        int declLine = 0;
        int declLayer = 0;
        bool isPrivate = false;
        bool isArray = false;
        Type declaredType{};
        int evalState = 0;  // 0: 미평가, 1: 평가 중(순환 방지), 2: 완료
    };
    auto resolveConstType = [&](const Stmt& s, int file) -> Type {
        if (s.token.kind == TokenKind::Identifier) {
            if (!s.typeQualifier.text.empty() && !context.HasNamespace(s.typeQualifier.text)) {
                return StaticType::Int;
            }
            if (int recIdx = context.FindRecordIndex(s.token.text, file, s.typeQualifier.text); recIdx >= 0) {
                return {StaticType::Record, recIdx};
            }
            if (int enumIdx = context.FindEnumIndex(s.token.text, file, s.typeQualifier.text); enumIdx >= 0) {
                return {StaticType::Enum, enumIdx};
            }
            return StaticType::Int;
        }
        return DeclaredType(s.token.kind);
    };

    std::vector<GlobalConstEntry> constEntries;
    for (const Stmt* stmt : orderedStmts) {
        if (stmt->kind != StmtKind::Const && stmt->kind != StmtKind::ConstArray) {
            continue;
        }
        const Token& name = stmt->name;
        const std::string_view ns = stmt->isPrivate ? std::string_view{} : context.FileNamespace(name.file);
        const int curLayer = context.FileLayer(name.file);
        const bool isArray = stmt->kind == StmtKind::ConstArray;

        if (stmt->isOverride) {
            if (curLayer <= 0) {
                context.AddError(name, std::format("override 는 상위 레이어(모드)에서만 쓸 수 있다: {}", name.text));
                continue;
            }
            GlobalConstEntry* target = nullptr;
            for (GlobalConstEntry& e : constEntries) {
                if (!e.isPrivate && e.isArray == isArray && e.ns == ns && e.shortName == name.text) {
                    target = &e;
                    break;
                }
            }
            if (!target) {
                context.AddError(name, isArray ? std::format("덮어쓸 상수 배열이 없다: {}", name.text)
                                               : std::format("덮어쓸 상수가 없다: {}", name.text));
                continue;
            }
            if (target->declLayer >= curLayer) {
                context.AddError(name, std::format("같은 레이어에서 중복 override 할 수 없다: {}", name.text));
                continue;
            }
            const Type nextType = resolveConstType(*stmt, name.file);
            if (nextType != target->declaredType) {
                context.AddError(name, isArray ? std::format("상수 배열 {} 의 타입이 덮어쓰는 대상과 다르다", name.text)
                                               : std::format("상수 {} 의 타입이 덮어쓰는 대상과 다르다", name.text));
                continue;
            }
            target->decl = stmt;
            target->declFile = name.file;
            target->declLine = name.line;
            target->declLayer = curLayer;
            continue;
        }

        bool duplicate = IsBuiltinName(name.text) || host.Find(name.text) != nullptr || host.FindEnum(name.text) != nullptr ||
                         (!stmt->isPrivate && ns.empty() && context.HasNamespace(name.text));
        int prevFile = -1;
        int prevLine = 0;
        for (const FunctionInfo& fn : context.functions) {
            if (fn.script >= 0) continue;
            const std::string_view oShort = fn.shortName.empty() ? fn.name : fn.shortName;
            if (collidesWith(stmt->isPrivate, ns, name.file, name.text, fn.isPrivate, fn.ns, fn.declFile, oShort)) {
                duplicate = true;
                prevFile = fn.declFile;
                prevLine = fn.declLine;
                break;
            }
        }
        if (!duplicate) {
            for (const ConstInfo& c : context.constants) {
                const std::string_view oShort = c.shortName.empty() ? c.name : c.shortName;
                if (collidesWith(stmt->isPrivate, ns, name.file, name.text, c.isPrivate, c.ns, c.declFile, oShort)) {
                    duplicate = true;
                    prevFile = c.declFile;
                    prevLine = c.declLine;
                    break;
                }
            }
        }
        if (!duplicate) {
            for (const GlobalConstEntry& e : constEntries) {
                if (collidesWith(stmt->isPrivate, ns, name.file, name.text, e.isPrivate, e.ns, e.baseFile, e.shortName)) {
                    duplicate = true;
                    prevFile = e.baseFile;
                    prevLine = e.baseLine;
                    break;
                }
            }
        }
        if (!duplicate) {
            for (const EnumInfo& en : context.enums) {
                const std::string_view oShort = en.shortName.empty() ? en.name : en.shortName;
                if (collidesWith(stmt->isPrivate, ns, name.file, name.text, en.isPrivate, en.ns, en.declFile, oShort)) {
                    duplicate = true;
                    prevFile = en.declFile;
                    prevLine = en.declLine;
                    break;
                }
            }
        }
        if (!duplicate) {
            for (const RecordInfo& rec : context.records) {
                const std::string_view oShort = rec.shortName.empty() ? rec.name : rec.shortName;
                if (collidesWith(stmt->isPrivate, ns, name.file, name.text, rec.isPrivate, rec.ns, rec.declFile, oShort)) {
                    duplicate = true;
                    prevFile = rec.declFile;
                    prevLine = rec.declLine;
                    break;
                }
            }
        }
        if (duplicate) {
            context.AddError(name, context.FormatDuplicateMessage(name.text, name, prevFile, prevLine));
            continue;
        }
        const std::string_view fullName = context.MakeSymbolName(ns, name.text, stmt->isPrivate, name.file);
        constEntries.push_back({stmt, fullName, name.text, ns, name.file, name.line, name.file, name.line, curLayer,
                                stmt->isPrivate, isArray, resolveConstType(*stmt, name.file), 0});
    }

    auto findConstEntry = [&](std::string_view symName, int fromFile, std::string_view qualifier) -> int {
        if (!qualifier.empty()) {
            for (size_t i = 0; i < constEntries.size(); i++) {
                if (!constEntries[i].isPrivate && constEntries[i].ns == qualifier && constEntries[i].shortName == symName) {
                    return static_cast<int>(i);
                }
            }
            return -1;
        }
        for (size_t i = 0; i < constEntries.size(); i++) {
            if (constEntries[i].isPrivate && constEntries[i].baseFile == fromFile && constEntries[i].shortName == symName) {
                return static_cast<int>(i);
            }
        }
        const std::string_view curNs = context.FileNamespace(fromFile);
        if (!curNs.empty()) {
            for (size_t i = 0; i < constEntries.size(); i++) {
                if (!constEntries[i].isPrivate && constEntries[i].ns == curNs && constEntries[i].shortName == symName) {
                    return static_cast<int>(i);
                }
            }
        }
        for (size_t i = 0; i < constEntries.size(); i++) {
            if (!constEntries[i].isPrivate && constEntries[i].ns.empty() && constEntries[i].shortName == symName) {
                return static_cast<int>(i);
            }
        }
        return -1;
    };

    // 전역 상수는 선언 순서와 상관없이 서로 참조할 수 있다. 식이 참조하는 상수를 먼저 평가한다(깊이 우선).
    // 모드가 바꾼 파일은 레이어 순서로 뒤에 오고, override 된 상수는 뒤에 선언된 상수를 참조할 수 있어서 선언 순서로는 평가할 수 없다.
    // 평가 중인 상수를 다시 만나면 순환이다. 그 상수는 평가하지 않고 자리만 채워 연쇄 오류를 막는다
    auto evalEntry = [&](auto&& self, size_t idx) -> void {
        GlobalConstEntry& e = constEntries[idx];
        if (e.evalState != 0) {
            return;
        }
        e.evalState = 1;
        bool cyclic = false;
        auto visitDep = [&](int dep, const Token& at) {
            if (dep < 0) {
                return;
            }
            if (constEntries[dep].evalState == 1) {
                if (!cyclic) {
                    context.AddError(at, std::format("상수 정의가 순환한다: {}", at.text));
                }
                cyclic = true;
                return;
            }
            self(self, static_cast<size_t>(dep));
        };
        auto preEvalExpr = [&](auto&& walk, const Expr* expr) -> void {
            if (!expr) return;
            if (expr->kind == ExprKind::Name) {
                visitDep(findConstEntry(expr->token.text, e.declFile, {}), expr->token);
            } else if (expr->kind == ExprKind::Member && expr->left && expr->left->kind == ExprKind::Name &&
                       context.HasNamespace(expr->left->token.text)) {
                visitDep(findConstEntry(expr->token.text, e.declFile, expr->left->token.text), expr->token);
            }
            walk(walk, expr->left.get());
            walk(walk, expr->right.get());
            walk(walk, expr->third.get());
            for (const ExprPtr& arg : expr->args) {
                walk(walk, arg.get());
            }
        };
        if (e.isArray) {
            for (const ExprPtr& item : e.decl->cases) {
                preEvalExpr(preEvalExpr, item.get());
            }
        } else {
            preEvalExpr(preEvalExpr, e.decl->value.get());
        }
        if (cyclic) {
            if (e.isArray) {
                ConstArrayInfo arr;
                arr.name = e.fullName;
                arr.elementType = e.declaredType;
                arr.invalid = true;
                arr.shortName = e.shortName;
                arr.ns = e.ns;
                arr.declFile = e.declFile;
                arr.declLine = e.declLine;
                arr.declLayer = e.declLayer;
                arr.isPrivate = e.isPrivate;
                context.arrays.push_back(std::move(arr));
            } else {
                const Value placeholder = e.declaredType.Is(StaticType::Float) ? Value::Float(0) : Value::Int(0);
                context.constants.push_back({e.fullName, e.declaredType, placeholder, 0, e.shortName, e.ns, e.declFile,
                                             e.declLine, e.declLayer, e.isPrivate});
            }
        } else if (e.isArray) {
            ConstArrayInfo arr = Compiler(context, nullptr).EvalConstArray(*e.decl, 0);
            arr.name = e.fullName;
            arr.shortName = e.shortName;
            arr.ns = e.ns;
            arr.declFile = e.declFile;
            arr.declLine = e.declLine;
            arr.declLayer = e.declLayer;
            arr.isPrivate = e.isPrivate;
            context.arrays.push_back(std::move(arr));
        } else {
            Type constType;
            Value val = Compiler(context, nullptr).EvalConst(*e.decl, nullptr, &constType);
            context.constants.push_back({e.fullName, constType, val, 0, e.shortName, e.ns, e.declFile, e.declLine,
                                         e.declLayer, e.isPrivate});
        }
        e.evalState = 2;
    };

    for (size_t i = 0; i < constEntries.size(); i++) {
        evalEntry(evalEntry, i);
    }

    // 스크립트도 먼저 모은다. 기본 선언 뒤에 상위 레이어 override script 패치를 붙여 둔다
    std::vector<ScriptEntry> scriptEntries;
    for (const Stmt* stmt : orderedStmts) {
        if (stmt->kind != StmtKind::Script) {
            continue;
        }
        const Token& name = stmt->name;
        const std::string_view ns = stmt->isPrivate ? std::string_view{} : context.FileNamespace(name.file);
        const int curLayer = context.FileLayer(name.file);
        if (stmt->isOverride) {
            if (curLayer <= 0) {
                context.AddError(name, std::format("override 는 상위 레이어(모드)에서만 쓸 수 있다: {}", name.text));
                continue;
            }
            if (!stmt->base.text.empty()) {
                context.AddError(stmt->base, "override script 에는 상속(: Base)을 적을 수 없다");
                continue;
            }
            ScriptEntry* target = nullptr;
            for (ScriptEntry& entry : scriptEntries) {
                if (!entry.isPrivate && entry.ns == ns && entry.shortName == name.text) {
                    target = &entry;
                    break;
                }
            }
            if (!target) {
                context.AddError(name, std::format("덮어쓸 스크립트가 없다: {}", name.text));
                continue;
            }
            if (target->lastLayer >= curLayer) {
                context.AddError(name, std::format("같은 레이어에서 중복 override 할 수 없다: {}", name.text));
                continue;
            }
            target->overrides.push_back(stmt);
            target->lastLayer = curLayer;
            continue;
        }
        scriptEntries.push_back({stmt, {}, name.text, ns, name.file, name.line, curLayer, stmt->isPrivate});
    }
    for (const ScriptEntry& entry : scriptEntries) {
        CollectScript(context, entry, scriptEntries);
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
    module->constants = ExportConstants(context.constants, context.arrays, options.exportPrivateConstants);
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
    return detail::CompileProgramWithFiles(program, {}, {}, strings, host, options);
}

CompileResult CompileUnits(std::span<const SourceUnit> units, StringPool& strings, const Host& host,
                           const CompileOptions& options) {
    std::vector<StmtPtr> combined;
    std::vector<std::string> files;
    std::vector<int> fileLayers;
    files.reserve(units.size());
    fileLayers.reserve(units.size());
    std::vector<Diagnostic> parseDiagnostics;

    for (size_t i = 0; i < units.size(); i++) {
        files.push_back(units[i].name);
        fileLayers.push_back(units[i].layer);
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
    return detail::CompileProgramWithFiles(combined, std::move(files), std::move(fileLayers), strings, host, options);
}

}  // namespace loom
