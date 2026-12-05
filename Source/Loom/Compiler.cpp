#include "Loom/Compiler.h"
#include "Loom/Assert.h"
#include "Loom/CompilerInternal.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <deque>
#include <format>
#include <optional>
#include <span>
#include <string_view>
#include <unordered_map>
#include <utility>

#include "Loom/Lexer.h"
#include "Loom/Operations.h"
#include "Loom/Parser.h"
#include "Loom/StdLib.h"

namespace loom {
namespace {

// 식의 컴파일 타임 타입. 모든 식은 컴파일 타임에 타입이 정해진다(정적 타입).
// Any 는 식의 타입이 아니라 호스트 함수의 인자 자리에만 있다. 아무 값이나 받는다는 뜻이다(print, Log)
enum class StaticType { Nil, Bool, Int, Float, String, Object, Vec2, Vec3, Vec4, Quat, Color, Enum, Record, Any };

struct Type {
    StaticType kind = StaticType::Nil;
    int index = -1;

    constexpr Type() = default;
    constexpr Type(StaticType k, int idx = -1) : kind(k), index(idx) {}

    bool operator==(const Type& o) const { return kind == o.kind && index == o.index; }
    bool operator!=(const Type& o) const { return !(*this == o); }
    bool Is(StaticType k) const { return kind == k; }
};

const char* StaticTypeName(StaticType type) {
    switch (type) {
        case StaticType::Nil: return "nil";
        case StaticType::Bool: return "bool";
        case StaticType::Int: return "int";
        case StaticType::Float: return "float";
        case StaticType::String: return "string";
        case StaticType::Object: return "object";
        case StaticType::Vec2: return "vec2";
        case StaticType::Vec3: return "vec3";
        case StaticType::Vec4: return "vec4";
        case StaticType::Quat: return "quat";
        case StaticType::Color: return "color";
        case StaticType::Enum: return "enum";
        case StaticType::Record: return "record";
        case StaticType::Any: return "아무 값";
    }
    return "?";
}

// 타입 키워드 → 선언한 타입. void 는 Nil(돌려주는 값이 없다)
Type DeclaredType(TokenKind keyword) {
    switch (keyword) {
        case TokenKind::KwInt: return StaticType::Int;
        case TokenKind::KwFloat: return StaticType::Float;
        case TokenKind::KwBool: return StaticType::Bool;
        case TokenKind::KwString: return StaticType::String;
        case TokenKind::KwObject: return StaticType::Object;
        case TokenKind::KwVec2: return StaticType::Vec2;
        case TokenKind::KwVec3: return StaticType::Vec3;
        case TokenKind::KwVec4: return StaticType::Vec4;
        case TokenKind::KwQuat: return StaticType::Quat;
        case TokenKind::KwColor: return StaticType::Color;
        default: return StaticType::Nil;
    }
}

// 호스트 함수의 인자·반환 타입 → 컴파일 타임 타입
Type FromHostType(HostType type) {
    switch (type) {
        case HostType::Bool: return StaticType::Bool;
        case HostType::Int: return StaticType::Int;
        case HostType::Float: return StaticType::Float;
        case HostType::String: return StaticType::String;
        case HostType::Object: return StaticType::Object;
        case HostType::Vec2: return StaticType::Vec2;
        case HostType::Vec3: return StaticType::Vec3;
        case HostType::Vec4: return StaticType::Vec4;
        case HostType::Quat: return StaticType::Quat;
        case HostType::Color: return StaticType::Color;
        case HostType::Any: return StaticType::Any;
    }
    return StaticType::Any;
}

bool IsNumber(Type type) {
    return type.kind == StaticType::Int || type.kind == StaticType::Float || type.kind == StaticType::Enum;
}

bool IsIntLike(Type type) { return type.kind == StaticType::Int || type.kind == StaticType::Enum; }

bool IsVectorLike(Type type) {
    return type.kind == StaticType::Vec2 || type.kind == StaticType::Vec3 || type.kind == StaticType::Vec4 ||
           type.kind == StaticType::Color;
}

ValueType ToValueType(Type type) {
    switch (type.kind) {
        case StaticType::Bool: return ValueType::Bool;
        case StaticType::Int:
        case StaticType::Enum:
        case StaticType::Record: return ValueType::Int;
        case StaticType::Float: return ValueType::Float;
        case StaticType::String: return ValueType::String;
        case StaticType::Object: return ValueType::Handle;
        case StaticType::Vec2: return ValueType::Vec2;
        case StaticType::Vec3: return ValueType::Vec3;
        case StaticType::Vec4: return ValueType::Vec4;
        case StaticType::Quat: return ValueType::Quat;
        case StaticType::Color: return ValueType::Color;
        default: return ValueType::Nil;
    }
}

// from 타입의 값을 to 타입 자리(변수, 인자, 반환값)에 넣을 수 있나.
// 같은 타입이거나, enum -> int, int/enum -> float, nil -> object, (레코드 제외) -> Any
bool Assignable(Type from, Type to) {
    if (from == to) return true;
    if (to.kind == StaticType::Any) return from.kind != StaticType::Record;
    if (to.kind == StaticType::Int && from.kind == StaticType::Enum) return true;
    if (to.kind == StaticType::Float && (from.kind == StaticType::Int || from.kind == StaticType::Enum)) return true;
    if (to.kind == StaticType::Object && from.kind == StaticType::Nil) return true;
    return false;
}

bool IsLogical(TokenKind kind) { return kind == TokenKind::AndAnd || kind == TokenKind::OrOr; }

bool IsComparison(TokenKind kind) {
    switch (kind) {
        case TokenKind::EqualEqual:
        case TokenKind::BangEqual:
        case TokenKind::Less:
        case TokenKind::LessEqual:
        case TokenKind::Greater:
        case TokenKind::GreaterEqual: return true;
        default: return false;
    }
}

// 복합 대입 연산자(+=) → 그 이항 연산자(+)
TokenKind CompoundBase(TokenKind kind) {
    switch (kind) {
        case TokenKind::PlusEqual: return TokenKind::Plus;
        case TokenKind::MinusEqual: return TokenKind::Minus;
        case TokenKind::StarEqual: return TokenKind::Star;
        default: return TokenKind::Slash;
    }
}

// 이항 연산자 하나의 명령 짝. 정수끼리면 intOp, 실수가 끼면 floatOp 다. == != 는 둘이 같다(EQ·NE 는 종류 표시를 보고 비교한다)
struct BinaryOp {
    Op intOp;
    Op floatOp;
    bool swap;  // a > b 는 b < a 로, a >= b 는 b <= a 로 낸다. 대소 비교 명령은 LT·LE 뿐이다
};

// 이항 연산자 토큰 → 명령 짝. && || 처럼 명령 하나가 아닌 연산자면 없다
std::optional<BinaryOp> BinaryOperator(TokenKind kind) {
    switch (kind) {
        case TokenKind::Plus: return BinaryOp{Op::AddI, Op::AddF, false};
        case TokenKind::Minus: return BinaryOp{Op::SubI, Op::SubF, false};
        case TokenKind::Star: return BinaryOp{Op::MulI, Op::MulF, false};
        case TokenKind::Slash: return BinaryOp{Op::DivI, Op::DivF, false};
        case TokenKind::Percent: return BinaryOp{Op::ModI, Op::ModF, false};
        case TokenKind::EqualEqual: return BinaryOp{Op::Eq, Op::Eq, false};
        case TokenKind::BangEqual: return BinaryOp{Op::Ne, Op::Ne, false};
        case TokenKind::Less: return BinaryOp{Op::LtI, Op::LtF, false};
        case TokenKind::LessEqual: return BinaryOp{Op::LeI, Op::LeF, false};
        case TokenKind::Greater: return BinaryOp{Op::LtI, Op::LtF, true};
        case TokenKind::GreaterEqual: return BinaryOp{Op::LeI, Op::LeF, true};
        default: return std::nullopt;
    }
}

// 피연산자 타입으로 고른 명령과, 각 피연산자를 어떤 타입으로 넣을지. 타입 검사(BinaryType)를 통과한 뒤에 부른다
struct TypedBinary {
    Op op;
    bool swap;
    Type leftAs;   // 이 타입으로 바꿔 넣는다(int 를 float 로)
    Type rightAs;
};

// 수끼리 섞이면(int + float) float 명령을 고르고 int 쪽을 float 로 바꿔 넣는다. 정수끼리면 int 명령이다.
// EQ·NE 는 종류 표시를 보고 비교하므로(1 == 1.0 도 된다) 바꾸지 않는다
TypedBinary SelectBinary(TokenKind kind, Type left, Type right) {
    if (IsVectorLike(left) && left == right && (kind == TokenKind::Plus || kind == TokenKind::Minus)) {
        return {kind == TokenKind::Plus ? Op::AddV : Op::SubV, false, left, right};
    }
    if (IsVectorLike(left) && IsNumber(right) && (kind == TokenKind::Star || kind == TokenKind::Slash)) {
        return {kind == TokenKind::Star ? Op::MulVS : Op::DivVS, false, left, StaticType::Float};
    }
    if (IsNumber(left) && IsVectorLike(right) && kind == TokenKind::Star) {
        return {Op::MulVS, true, StaticType::Float, right};
    }
    if (kind == TokenKind::Star &&
        ((left.Is(StaticType::Color) && right.Is(StaticType::Color)) ||
         (left.Is(StaticType::Quat) && (right.Is(StaticType::Quat) || right.Is(StaticType::Vec3))))) {
        return {Op::MulV, false, left, right};
    }
    if (left.Is(StaticType::String) && right.Is(StaticType::String) && kind == TokenKind::Plus) {
        return {Op::Concat, false, StaticType::String, StaticType::String};
    }
    BinaryOp binary = *BinaryOperator(kind);
    if (binary.intOp == binary.floatOp) {
        return {binary.intOp, binary.swap, left, right};
    }
    bool useFloat = left.Is(StaticType::Float) || right.Is(StaticType::Float);
    Type as = useFloat ? StaticType::Float : StaticType::Int;
    return {useFloat ? binary.floatOp : binary.intOp, binary.swap, as, as};
}

// 실수 자리에 쓸 정수 상수는 실수 상수로, 오브젝트 자리에 쓸 nil 은 빈 핸들로 바꾼다
Value ConvertConstant(const Value& value, Type as) {
    if (as.Is(StaticType::Float) && value.type == ValueType::Int) {
        return Value::Float(static_cast<double>(value.integer));
    }
    if (as.Is(StaticType::Object) && value.type == ValueType::Nil) {
        return Value::Handle(ObjectHandle::Null());
    }
    return value;
}

// 선언한 함수 하나. 모든 함수를 먼저 모아 두므로 선언보다 앞에서 부르거나 서로 부를 수 있다
struct FunctionInfo {
    std::string_view name;
    int index;                       // Module::functions 의 번호. CALL 이 가리킨다
    std::vector<Type> params;        // 인자 타입
    Type returns;                    // 반환 타입. void 면 Nil
    bool isVoid;
    const Stmt* decl;
    int script = -1;                 // 스크립트 안의 함수면 그 스크립트(ModuleContext::scripts 의 번호). 그 스크립트 안에서만 보인다

    // 멈출 수 있는가·go 할 수 있는가(InferEffects). 직접 그러거나(wait, 멈추는 호스트 함수, go), 그런 함수를 부르면 그렇다.
    // update 에서는 멈출 수 있는 함수를, exit 에서는 멈추거나 go 할 수 있는 함수를 부를 수 없다
    bool mayWait = false;
    bool mayGo = false;
    std::string_view waitCause;            // 직접 멈추는 까닭("wait" 또는 멈추는 호스트 함수 이름). 부른 함수 때문이면 비었다
    const FunctionInfo* waitVia = nullptr;  // 부른 함수 때문에 멈출 수 있으면 그 함수
    const FunctionInfo* goVia = nullptr;    // 부른 함수 때문에 go 할 수 있으면 그 함수
    std::vector<const FunctionInfo*> callees;  // 본문에서 부르는 스크립트 함수(소스 순서)
};

// 호출이 부르는 것. 스크립트 함수(CALL)와 호스트 함수(CALLHOST)를 같은 모양으로 다룬다
struct Callee {
    std::string_view name;
    bool host;                       // 호스트 함수인가
    int index;                       // 스크립트 함수면 Module::functions 의 번호, 호스트 함수면 Host 의 번호
    std::vector<Type> params;        // Any 는 아무 값이나 받는다(검사하지 않는다)
    bool variadic;                   // 마지막 인자 타입으로 몇 개든 더 받는다
    Type returns;                    // void 면 Nil
    bool isVoid;
    bool waits = false;              // 트랙을 멈출 수 있는 호스트 함수(exit·update 에서 부를 수 없다)
    bool property = false;           // 호스트 속성(괄호 없이 읽는다)
    bool hasReceiver = false;        // object.Method(...) 처럼 첫 인자가 수신자인 호스트 멤버 호출
    const FunctionInfo* function = nullptr;  // 스크립트 함수면 그 함수(멈출 수 있는지 본다)
    int formatParam = -1;            // 호스트 포맷 문자열 인자 위치

    // i 번 인자의 타입. 가변 인자면 마지막 타입이 되풀이된다
    Type ParamType(size_t i) const { return i < params.size() ? params[i] : params.back(); }
};

// 스크립트의 필드 하나(컴파일하는 동안)
struct FieldContext {
    std::string_view name;
    int index;
    Type type;
    const Stmt* decl;
};

// 컴파일 타임 상수 하나(전역·스크립트·지역)
struct ConstInfo {
    std::string_view name;
    Type type;
    Value value;
    int depth = 0;  // 지역 const 의 스코프 깊이
};

// 컴파일 타임 상수 배열 하나(전역·스크립트·지역). record 배열이면 recordIndex >= 0 이고 rowStart 가 통합 배열에서의 시작 행이다
struct ConstArrayInfo {
    std::string_view name;
    Type elementType;
    int arrayIndex = 0;
    size_t length = 0;
    int depth = 0;
    int recordIndex = -1;
    size_t rowStart = 0;
    bool invalid = false;
};

struct RecordFieldInfo {
    std::string_view name;
    Type type;
};

// 컴파일 타임 record 선언(전역)
struct RecordInfo {
    std::string_view name;
    std::vector<RecordFieldInfo> fields;
    std::vector<int> fieldArrayIndices;  // 통합 SoA 상수 배열 번호(필드당 하나)
    bool hasError = false;

    int FindField(std::string_view field) const {
        for (size_t i = 0; i < fields.size(); i++) {
            if (fields[i].name == field) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }
};

// 컴파일 타임 enum 하나(전역)
struct EnumInfo {
    std::string_view name;
    std::vector<std::pair<std::string_view, int64_t>> members;

    const int64_t* FindMember(std::string_view member) const {
        for (const auto& [k, v] : members) {
            if (k == member) {
                return &v;
            }
        }
        return nullptr;
    }
};

// 스크립트 하나(컴파일하는 동안). 핸들러를 컴파일할 때 필드와 상태 이름을 여기서 찾는다
struct ScriptContext {
    std::string_view name;
    int index;  // Module::scripts 의 번호
    const Stmt* decl;
    std::vector<FieldContext> fields;
    std::vector<ConstInfo> constants;
    std::vector<ConstArrayInfo> arrays;
    std::vector<const Stmt*> states;
    std::vector<char> stateInitial;  // states 와 짝. 상속을 펼친 뒤 처음 상태인가
    std::vector<std::string_view> signals;
    std::vector<const Stmt*> handlers;  // 스크립트 바로 아래의 update·on 핸들러(모든 상태에 붙는다)
};

// 함수들이 같이 쓰는 것. 진단도 한 곳에 모아 마지막에 소스 순서로 정렬한다
struct ModuleContext {
    StringPool& strings;
    const Host& host;
    const CompileOptions& options;
    std::deque<FunctionInfo> functions;
    std::vector<Diagnostic> diagnostics;
    std::vector<ScriptContext> scripts;
    std::vector<ConstInfo> constants;
    std::vector<std::unique_ptr<Proto>> extra;  // 트랙 블록과 핸들러. 함수들 뒤에 붙는다
    std::vector<std::string> files;
    std::vector<EnumInfo> enums;
    std::vector<RecordInfo> records;
    std::vector<ConstArrayInfo> arrays;
    std::vector<ConstArray> moduleArrays;

    int FindEnumIndex(std::string_view name) const {
        for (size_t i = 0; i < enums.size(); i++) {
            if (enums[i].name == name) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    const EnumInfo* FindEnum(std::string_view name) const {
        int idx = FindEnumIndex(name);
        return idx >= 0 ? &enums[idx] : nullptr;
    }

    int FindRecordIndex(std::string_view name) const {
        for (size_t i = 0; i < records.size(); i++) {
            if (records[i].name == name) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    void EnsureRecordArrays(int recIdx) {
        RecordInfo& rec = records[recIdx];
        if (!rec.fieldArrayIndices.empty()) {
            return;
        }
        rec.fieldArrayIndices.reserve(rec.fields.size());
        for (const RecordFieldInfo& field : rec.fields) {
            int idx = static_cast<int>(moduleArrays.size());
            moduleArrays.push_back({std::format("{}.{}", rec.name, field.name), ToValueType(field.type), {}});
            rec.fieldArrayIndices.push_back(idx);
        }
    }

    std::string FileName(int file) const {
        if (file >= 0 && file < static_cast<int>(files.size())) {
            return files[file];
        }
        return {};
    }

    void AddError(const Token& at, std::string message) {
        diagnostics.push_back({at.line, at.column, std::move(message), {}, {}, FileName(at.file)});
    }

    // 트랙 블록·핸들러 하나를 붙이고 그 함수 번호를 돌려준다(main 0, 함수 1..F, 그 뒤가 붙인 순서)
    int AddProto(std::unique_ptr<Proto> proto) {
        extra.push_back(std::move(proto));
        return static_cast<int>(functions.size() + extra.size());
    }
};

// name 이라는 함수. 맨 바깥 함수이거나, script 번 스크립트 안의 함수다(script 가 -1 이면 맨 바깥만)
const FunctionInfo* LookupFunction(const ModuleContext& context, std::string_view name, int script) {
    for (const FunctionInfo& fn : context.functions) {
        if (fn.name == name && (fn.script < 0 || fn.script == script)) {
            return &fn;
        }
    }
    return nullptr;
}

// "Deep → Sleep → wait" 처럼 멈추는(wait 가 거짓이면 go 하는) 까닭까지 가는 길. 부른 함수를 따라가 직접 까닭에서 끝난다
std::string EffectPath(const FunctionInfo& fn, bool wait) {
    std::string path(fn.name);
    const FunctionInfo* current = &fn;
    while (const FunctionInfo* via = wait ? current->waitVia : current->goVia) {
        path += " → ";
        path += via->name;
        current = via;
    }
    path += " → ";
    path += wait ? current->waitCause : "go";
    return path;
}

// 함수 본문을 훑어 직접 효과(wait, go, 멈추는 호스트 함수)와 부르는 스크립트 함수를 모은다
void CollectEffects(const ModuleContext& context, FunctionInfo& fn, const Expr* e) {
    if (!e) {
        return;
    }
    if (e->kind == ExprKind::Wait && !fn.mayWait) {
        fn.mayWait = true;
        fn.waitCause = "wait";
    }
    if (e->kind == ExprKind::Call && e->left->kind == ExprKind::Name) {
        std::string_view name = e->left->token.text;
        if (const FunctionInfo* callee = LookupFunction(context, name, fn.script)) {
            fn.callees.push_back(callee);
        } else if (const HostFunction* host = context.host.Find(name); host && host->waits && !fn.mayWait) {
            fn.mayWait = true;
            fn.waitCause = host->name;
        }
    } else if (e->kind == ExprKind::Call && e->left->kind == ExprKind::Member) {
        if (const HostFunction* host = context.host.FindObjectMember(e->left->token.text);
            host && host->waits && !fn.mayWait) {
            fn.mayWait = true;
            fn.waitCause = host->name;
        }
    }
    CollectEffects(context, fn, e->left.get());
    CollectEffects(context, fn, e->right.get());
    CollectEffects(context, fn, e->third.get());
    for (const ExprPtr& arg : e->args) {
        CollectEffects(context, fn, arg.get());
    }
}

void CollectEffects(const ModuleContext& context, FunctionInfo& fn, const Stmt* s) {
    if (!s) {
        return;
    }
    if (s->kind == StmtKind::Wait && !fn.mayWait) {
        fn.mayWait = true;
        fn.waitCause = "wait";
    }
    if (s->kind == StmtKind::Go) {
        fn.mayGo = true;
    }
    CollectEffects(context, fn, s->target.get());
    CollectEffects(context, fn, s->value.get());
    for (const StmtPtr& child : s->body) {
        CollectEffects(context, fn, child.get());
    }
    CollectEffects(context, fn, s->branch.get());
    CollectEffects(context, fn, s->elseBranch.get());
    CollectEffects(context, fn, s->init.get());
    CollectEffects(context, fn, s->step.get());
}

// 함수마다 멈출 수 있는지·go 할 수 있는지 정한다. 직접 효과를 모은 뒤, 그런 함수를 부르는 함수로 더 바뀌지 않을 때까지 퍼뜨린다(고정점).
// 재귀가 있어도 끝난다: 성질은 거짓에서 참으로만 바뀌고 함수 수가 유한하다. 함수 순서대로 돌므로 결과와 까닭의 길이 결정적이다
void InferEffects(ModuleContext& context) {
    for (FunctionInfo& fn : context.functions) {
        CollectEffects(context, fn, fn.decl->branch.get());
    }
    bool changed = true;
    while (changed) {
        changed = false;
        for (FunctionInfo& fn : context.functions) {
            for (const FunctionInfo* callee : fn.callees) {
                if (callee->mayWait && !fn.mayWait) {
                    fn.mayWait = true;
                    fn.waitVia = callee;
                    changed = true;
                }
                if (callee->mayGo && !fn.mayGo) {
                    fn.mayGo = true;
                    fn.goVia = callee;
                    changed = true;
                }
            }
        }
    }
}

// s 안에서 이 고리를 빠져나가는 break 가 있나. 안쪽 고리의 break 는 그 고리 것이라 세지 않는다
bool BreaksOut(const Stmt& s) {
    switch (s.kind) {
        case StmtKind::Break: return true;
        case StmtKind::Block:
            for (const StmtPtr& child : s.body) {
                if (BreaksOut(*child)) {
                    return true;
                }
            }
            return false;
        case StmtKind::If:
        case StmtKind::Watch: return BreaksOut(*s.branch) || (s.elseBranch && BreaksOut(*s.elseBranch));
        default: return false;
    }
}

// s 를 끝까지 지나가는 길이 없나(모든 길이 return 으로 끝나거나 영영 안 끝나나). 값을 돌려주는 함수의 몸통이 이래야 한다.
// 구조만 본다: return, 그런 문장을 품은 블록, 두 갈래가 다 그런 if-else, break 없는 while (true)·for (;;)
bool AlwaysReturns(const Stmt& s) {
    switch (s.kind) {
        case StmtKind::Return:
        case StmtKind::Go: return true;
        case StmtKind::Block:
            for (const StmtPtr& child : s.body) {
                if (AlwaysReturns(*child)) {
                    return true;
                }
            }
            return false;
        // watch 의 몸통은 끊길 수 있으니 else 도 돌려줘야 한다. 그래서 if 와 같다
        case StmtKind::If:
        case StmtKind::Watch: return s.elseBranch && AlwaysReturns(*s.branch) && AlwaysReturns(*s.elseBranch);
        case StmtKind::While: return s.value->kind == ExprKind::True && !BreaksOut(*s.branch);
        case StmtKind::For: return (!s.value || s.value->kind == ExprKind::True) && !BreaksOut(*s.branch);
        case StmtKind::Switch: {
            bool hasDefault = false;
            for (const StmtPtr& section : s.body) {
                for (const ExprPtr& label : section->cases) {
                    if (!label) {
                        hasDefault = true;
                    }
                }
                bool sectionReturns = false;
                for (const StmtPtr& child : section->body) {
                    if (AlwaysReturns(*child)) {
                        sectionReturns = true;
                        break;
                    }
                }
                if (!sectionReturns) {
                    return false;
                }
            }
            return hasDefault;
        }
        default: return false;
    }
}

// vec2·vec3·vec4·quat·color 생성자에 준 인자 수가 맞는가(color 는 3개 또는 4개)
bool ConstructArgCountOk(const Expr& e) {
    size_t count = e.args.size();
    switch (e.token.kind) {
        case TokenKind::KwVec2: return count == 2;
        case TokenKind::KwVec3: return count == 3;
        case TokenKind::KwColor: return count == 3 || count == 4;
        default: return count == 4;
    }
}

// switch 의 case 섹션이 fallthrough 없이 끝나는가(break·continue·return·go 등)
bool AlwaysExitsSection(const Stmt& s) {
    switch (s.kind) {
        case StmtKind::Return:
        case StmtKind::Go:
        case StmtKind::Break:
        case StmtKind::Continue: return true;
        case StmtKind::Block:
            for (const StmtPtr& child : s.body) {
                if (AlwaysExitsSection(*child)) {
                    return true;
                }
            }
            return false;
        case StmtKind::If:
        case StmtKind::Watch: return s.elseBranch && AlwaysExitsSection(*s.branch) && AlwaysExitsSection(*s.elseBranch);
        case StmtKind::While: return s.value->kind == ExprKind::True && !BreaksOut(*s.branch);
        case StmtKind::For: return (!s.value || s.value->kind == ExprKind::True) && !BreaksOut(*s.branch);
        case StmtKind::Switch: return AlwaysReturns(s);
        default: return false;
    }
}

// 함수 하나(또는 맨 바깥 문장들)를 Proto 하나로 컴파일한다
class Compiler {
public:
    // self 는 컴파일하는 함수. 맨 바깥 문장들(main)이면 nullptr
    Compiler(ModuleContext& module, const FunctionInfo* self)
        : module_(module), strings_(module.strings), options_(module.options), self_(self) {}

    // 맨 바깥 문장들. 함수 선언은 따로 컴파일하므로 건너뛴다. 끝까지 오면 nil 을 돌려준다.
    // track 블록 뒤에 다른 문장이 오면 그 앞에 JOIN 을 낸다(앞선 트랙이 모두 끝난 뒤에 돈다). 끝에도 낸다
    std::unique_ptr<Proto> CompileMain(const std::vector<StmtPtr>& program) {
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
    std::unique_ptr<Proto> CompileHandler(const ScriptContext& script, const Stmt* state, const Stmt& handler) {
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
            Type paramType = ResolveType(param.type);
            failed_ = false;
            if (paramType.Is(StaticType::Record)) {
                Fail(param.type, "이벤트 인자로 레코드를 쓸 수 없다");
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

    void ClearFailed() { failed_ = false; }

    std::string_view TypeName(Type type) const {
        if (type.Is(StaticType::Enum) && type.index >= 0 && type.index < static_cast<int>(module_.enums.size())) {
            return module_.enums[type.index].name;
        }
        if (type.Is(StaticType::Record) && type.index >= 0 && type.index < static_cast<int>(module_.records.size())) {
            return module_.records[type.index].name;
        }
        return StaticTypeName(type.kind);
    }

    Type ResolveType(const Token& token, bool allowVoid = false) {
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

    // 필드의 초기값. 상수 식이어야 한다(인스턴스를 만들 때 바로 채운다). 초기값이 없으면 타입의 기본값이다
    Value FieldInitial(const ScriptContext& script, const FieldContext& field) {
        forceFold_ = true;  // 상수 접기를 끈 컴파일(테스트)에서도 필드 초기값은 계산해야 한다
        script_ = &script;
        const Expr* value = field.decl->value.get();
        if (!value) {
            return DefaultConstant(field.type);
        }
        std::optional<Value> constant = ConstantValue(*value);
        if (!constant) {
            Fail(value->token, "필드 초기값은 상수여야 한다");
            failed_ = false;
            return DefaultConstant(field.type);
        }
        Type actual = TypeOf(*value);
        if (failed_) {
            failed_ = false;
            return DefaultConstant(field.type);
        }
        if (!Assignable(actual, field.type)) {
            Fail(value->token, std::format("{} 필드에 넣을 수 없는 값이다: {}", TypeName(field.type),
                                           TypeName(actual)));
            failed_ = false;
            return DefaultConstant(field.type);
        }
        return ConvertConstant(*constant, field.type);
    }

    // const 선언의 초기값을 컴파일 타임에 계산한다
    Value EvalConst(const Stmt& decl, const ScriptContext* script = nullptr, Type* outType = nullptr) {
        ConstEvalGuard guard(*this, script);
        Type declared = ResolveType(decl.token);
        if (outType) {
            *outType = declared;
        }
        if (failed_) {
            return Value::Int(0);
        }
        if (declared.Is(StaticType::Record)) {
            RecordInfo& rec = module_.records[declared.index];
            if (rec.hasError) {
                return Value::Int(0);
            }
            module_.EnsureRecordArrays(declared.index);
            if (decl.value->kind == ExprKind::RecordInit) {
                std::vector<Value> row = EvalRecordInitRow(rec, *decl.value);
                size_t rowIdx = module_.moduleArrays[rec.fieldArrayIndices[0]].elements.size();
                for (size_t f = 0; f < rec.fields.size(); f++) {
                    module_.moduleArrays[rec.fieldArrayIndices[f]].elements.push_back(row[f]);
                }
                return Value::Int(static_cast<int64_t>(rowIdx));
            }
            Type actual = TypeOf(*decl.value);
            if (!failed_ && actual != declared) {
                Fail(decl.value->token,
                     std::format("{} 상수에 넣을 수 없는 값이다: {}", TypeName(declared), TypeName(actual)));
            }
            std::optional<Value> constant = failed_ ? std::nullopt : ConstantValue(*decl.value);
            if (!failed_ && !constant) {
                Fail(decl.value->token, "const 초기값은 상수여야 한다");
            }
            return failed_ ? Value::Int(0) : *constant;
        }
        if (decl.value->kind == ExprKind::RecordInit) {
            Fail(decl.value->token, "레코드 초기화는 레코드 상수에서만 쓸 수 있다");
            return DefaultConstant(declared);
        }
        Type actual = TypeOf(*decl.value);
        if (!failed_ && !Assignable(actual, declared)) {
            Fail(decl.value->token, std::format("{} 상수에 넣을 수 없는 값이다: {}", TypeName(declared),
                                                TypeName(actual)));
        }
        std::optional<Value> constant = failed_ ? std::nullopt : ConstantValue(*decl.value);
        if (!failed_ && !constant) {
            Fail(decl.value->token, "const 초기값은 상수여야 한다");
        }
        return failed_ ? DefaultConstant(declared) : ConvertConstant(*constant, declared);
    }

    EnumInfo EvalEnum(const Stmt& decl) {
        bool savedFold = forceFold_;
        forceFold_ = true;
        EnumInfo info;
        info.name = decl.name.text;
        int64_t nextValue = 0;
        for (const StmtPtr& member : decl.body) {
            if (info.FindMember(member->name.text)) {
                Fail(member->name, std::format("{} 에 이미 있는 멤버다: {}", info.name, member->name.text));
                continue;
            }
            int64_t val = nextValue;
            if (member->value) {
                failed_ = false;
                Type t = TypeOf(*member->value);
                if (!failed_ && t != StaticType::Int) {
                    Fail(member->value->token,
                         std::format("enum 멤버 값은 int 여야 한다(받은 값: {})", TypeName(t)));
                }
                std::optional<Value> c = failed_ ? std::nullopt : ConstantValue(*member->value);
                if (!failed_ && !c) {
                    Fail(member->value->token, "enum 멤버 값은 상수여야 한다");
                }
                if (!failed_ && c) {
                    val = c->integer;
                }
                failed_ = false;
            }
            info.members.push_back({member->name.text, val});
            nextValue = val + 1;
        }
        forceFold_ = savedFold;
        return info;
    }

    // record 선언을 검사해 RecordInfo 로 만든다
    RecordInfo EvalRecord(const Stmt& decl) {
        RecordInfo info{decl.name.text, {}};
        for (const Param& param : decl.params) {
            Type fieldType = ResolveType(param.type);
            if (failed_) {
                info.hasError = true;
            } else if (fieldType.Is(StaticType::Object)) {
                Fail(param.type, "object 는 record 필드로 쓸 수 없다");
                info.hasError = true;
            } else if (fieldType.Is(StaticType::Record)) {
                Fail(param.type, "record 는 record 필드로 쓸 수 없다");
                info.hasError = true;
            } else if (info.FindField(param.name.text) >= 0) {
                Fail(param.name, std::format("이미 있는 필드다: {}", param.name.text));
                info.hasError = true;
            } else {
                info.fields.push_back({param.name.text, fieldType});
            }
            failed_ = false;
        }
        return info;
    }

    std::vector<Value> EvalRecordInitRow(const RecordInfo& rec, const Expr& init) {
        size_t fieldCount = rec.fields.size();
        std::vector<Value> row(fieldCount, Value::Nil());
        if (init.fieldNames.empty()) {
            if (init.args.size() != fieldCount) {
                Fail(init.token, std::format("{} 필드는 {}개인데 {}개가 왔다", rec.name, fieldCount, init.args.size()));
            }
            for (size_t f = 0; f < fieldCount; f++) {
                if (f < init.args.size()) {
                    failed_ = false;
                    const Expr& arg = *init.args[f];
                    Type actual = TypeOf(arg);
                    Type expected = rec.fields[f].type;
                    if (!failed_ && !Assignable(actual, expected)) {
                        Fail(arg.token, std::format("{} 필드 '{}' 에 넣을 수 없는 값이다: {}", rec.name,
                                                    rec.fields[f].name, TypeName(actual)));
                    }
                    std::optional<Value> constant = failed_ ? std::nullopt : ConstantValue(arg);
                    if (!failed_ && !constant) {
                        Fail(arg.token, "상수 배열 요소는 상수여야 한다");
                    }
                    if (!failed_ && constant) {
                        row[f] = ConvertConstant(*constant, expected);
                    }
                }
            }
        } else {
            std::vector<bool> seen(fieldCount, false);
            for (size_t i = 0; i < init.args.size(); i++) {
                const Token& fname = init.fieldNames[i];
                int fi = rec.FindField(fname.text);
                if (fi < 0) {
                    Fail(fname, std::format("{} 에 없는 필드다: {}", rec.name, fname.text));
                    failed_ = false;
                    continue;
                }
                if (seen[fi]) {
                    Fail(fname, std::format("중복된 필드다: {}", fname.text));
                    failed_ = false;
                    continue;
                }
                seen[fi] = true;
                failed_ = false;
                const Expr& arg = *init.args[i];
                Type actual = TypeOf(arg);
                Type expected = rec.fields[fi].type;
                if (!failed_ && !Assignable(actual, expected)) {
                    Fail(arg.token, std::format("{} 필드 '{}' 에 넣을 수 없는 값이다: {}", rec.name,
                                                rec.fields[fi].name, TypeName(actual)));
                }
                std::optional<Value> constant = failed_ ? std::nullopt : ConstantValue(arg);
                if (!failed_ && !constant) {
                    Fail(arg.token, "상수 배열 요소는 상수여야 한다");
                }
                if (!failed_ && constant) {
                    row[fi] = ConvertConstant(*constant, expected);
                }
            }
            for (size_t f = 0; f < fieldCount; f++) {
                if (!seen[f]) {
                    Fail(init.token, std::format("{} 필드 '{}' 가 빠졌다", rec.name, rec.fields[f].name));
                    failed_ = false;
                }
            }
        }
        return row;
    }

    // const[] 선언의 요소들을 컴파일 타임에 계산한다. record 배열이면 같은 레코드 타입의 통합 SoA 상수 배열에 이어 붙인다
    ConstArrayInfo EvalConstArray(const Stmt& decl, int depth, const ScriptContext* script = nullptr) {
        ConstEvalGuard guard(*this, script);

        if (decl.cases.size() >= static_cast<size_t>(kMaxConstants)) {
            Fail(decl.name, "상수 배열 길이가 한도를 넘었다");
            return {decl.name.text, StaticType::Int, 0, 0, depth, -1, 0, true};
        }

        if (decl.token.kind == TokenKind::Identifier) {
            int recIdx = module_.FindRecordIndex(decl.token.text);
            if (recIdx < 0) {
                Fail(decl.token, std::format("선언하지 않은 레코드다: {}", decl.token.text));
                return {decl.name.text, StaticType::Int, 0, 0, depth, -1, 0, true};
            }
            RecordInfo& rec = module_.records[recIdx];
            if (rec.hasError) {
                return {decl.name.text, StaticType::Int, 0, 0, depth, recIdx, 0, true};
            }
            module_.EnsureRecordArrays(recIdx);
            size_t fieldCount = rec.fields.size();
            size_t rowStart = module_.moduleArrays[rec.fieldArrayIndices[0]].elements.size();
            for (const ExprPtr& item : decl.cases) {
                std::vector<Value> row(fieldCount, Value::Nil());
                if (item->kind == ExprKind::RecordInit) {
                    row = EvalRecordInitRow(rec, *item);
                } else {
                    failed_ = false;
                    Type actual = TypeOf(*item);
                    if (!failed_ && actual != Type(StaticType::Record, recIdx)) {
                        Fail(item->token, "레코드 초기화 '{ ... }' 가 와야 한다");
                    } else if (!failed_) {
                        std::optional<Value> constant = ConstantValue(*item);
                        if (!failed_ && !constant) {
                            Fail(item->token, "상수 배열 요소는 상수여야 한다");
                        } else if (!failed_ && constant) {
                            size_t srcRow = static_cast<size_t>(constant->integer);
                            for (size_t f = 0; f < fieldCount; f++) {
                                row[f] = module_.moduleArrays[rec.fieldArrayIndices[f]].elements[srcRow];
                            }
                        }
                    }
                    failed_ = false;
                }
                for (size_t f = 0; f < fieldCount; f++) {
                    module_.moduleArrays[rec.fieldArrayIndices[f]].elements.push_back(row[f]);
                }
            }
            return {decl.name.text, {StaticType::Record, recIdx}, 0, decl.cases.size(), depth, recIdx, rowStart};
        }

        Type elemType = DeclaredType(decl.token.kind);
        if (elemType.Is(StaticType::Object)) {
            Fail(decl.token, "object 상수 배열은 만들 수 없다");
        }
        std::vector<Value> elems;
        elems.reserve(decl.cases.size());
        for (const ExprPtr& item : decl.cases) {
            failed_ = false;
            Type actual = TypeOf(*item);
            if (!failed_ && !Assignable(actual, elemType)) {
                Fail(item->token, std::format("{} 배열에 넣을 수 없는 값이다: {}", TypeName(elemType),
                                              TypeName(actual)));
            }
            std::optional<Value> constant = failed_ ? std::nullopt : ConstantValue(*item);
            if (!failed_ && !constant) {
                Fail(item->token, "상수 배열 요소는 상수여야 한다");
            }
            if (!failed_ && constant) {
                elems.push_back(ConvertConstant(*constant, elemType));
            }
        }
        int idx = static_cast<int>(module_.moduleArrays.size());
        module_.moduleArrays.push_back({std::string(decl.name.text), ToValueType(elemType), std::move(elems)});
        return {decl.name.text, elemType, idx, decl.cases.size(), depth, -1, 0};
    }

    // 인자는 호출한 쪽이 r0 부터 차례로 넣어 둔다. 그 레지스터에 이름을 붙이는 것으로 인자 받기가 끝난다.
    // 인자 타입은 호출한 쪽이 검사했으므로(EmitArgument) 여기서는 검사하지 않는다
    std::unique_ptr<Proto> CompileFunction() {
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
            locals_.push_back({param.name.text, Allocate(param.name), ResolveType(param.type), depth_});
        }
        Statement(*decl.branch);
        if (!self_->isVoid && !AlwaysReturns(*decl.branch)) {
            module_.AddError(decl.name, std::format("모든 경로에서 값을 돌려줘야 한다: {}", decl.name.text));
        }
        EmitReturnNil(decl.name);
        return std::move(proto_);
    }

private:
    bool failed_ = false;

    // 지역 변수 하나. 선언한 순간 받은 레지스터에 스코프가 끝날 때까지 산다
    struct Local {
        std::string_view name;
        int reg;
        Type declared;    // var 면 초기값에서 추론한 타입
        int depth;              // 선언한 블록 깊이
        bool readOnly = false;  // 트랙 블록·defer 가 받은 바깥 변수. 읽기만 한다
    };

    bool allowTrack_ = false;             // main·핸들러(그 안의 제어문·일반 블록 포함)에서만 track 블록을 허용한다
    const ScriptContext* script_ = nullptr;  // 핸들러(와 그 트랙 블록)를 컴파일할 때 그 스크립트. 필드와 상태를 찾는다
    std::string_view noGo_;               // go 할 수 없는 자리(exit 핸들러, watch 조건)면 그 이름
    int watchDepth_ = 0;                  // 지금 자리를 둘러싼 watch 몸통의 수. break·continue 가 빠져나가며 풀 수를 센다
    int deferDepth_ = 0;                  // 지금 자리까지 건 defer 의 수(둘러싼 블록들의 것). 블록 끝·break·continue 가 풀 수를 센다
    std::vector<int> watchDeferMarks_;    // 둘러싼 watch 몸통마다 들어갈 때의 deferDepth_(바깥 것이 앞). 크기가 watchDepth_ 다
    bool inBlockList_ = false;            // 블록의 문장 목록에 바로 놓인 문장을 컴파일하는 중이다. defer 는 여기에만 온다
    std::string_view readOnlyOwner_ = "track 블록";  // 읽기 전용 바깥 변수에 넣으려 할 때 오류에 쓸 이름
    bool noReturn_ = false;               // return 을 쓸 수 없는 본문(defer)
    std::string_view noSuspend_;          // 멈출 수 없는 자리(exit, update 핸들러, until 조건)면 그 이름. 오류 메시지에 쓴다

    // 이 범위 동안 멈출 수 없는 자리로 둔다. 오류(예외)로 빠져나가도 되돌린다
    struct NoSuspend {
        Compiler& compiler;
        std::string_view saved;
        NoSuspend(Compiler& c, std::string_view name) : compiler(c), saved(c.noSuspend_) { c.noSuspend_ = name; }
        ~NoSuspend() { compiler.noSuspend_ = saved; }
        NoSuspend(const NoSuspend&) = delete;
        NoSuspend& operator=(const NoSuspend&) = delete;
    };
    struct ConstEvalGuard {
        Compiler& compiler;
        bool savedFold;
        const ScriptContext* savedScript;
        ConstEvalGuard(Compiler& c, const ScriptContext* script)
            : compiler(c), savedFold(c.forceFold_), savedScript(c.script_) {
            c.forceFold_ = true;
            c.script_ = script;
        }
        ~ConstEvalGuard() {
            compiler.failed_ = false;
            compiler.forceFold_ = savedFold;
            compiler.script_ = savedScript;
        }
        ConstEvalGuard(const ConstEvalGuard&) = delete;
        ConstEvalGuard& operator=(const ConstEvalGuard&) = delete;
    };
    bool forceFold_ = false;              // 옵션과 관계없이 상수를 접는다(필드 초기값)
    std::string_view returnValueError_;   // 값을 돌려줄 수 없는 본문(트랙 블록, 핸들러)이면 그 오류 메시지

    // 문장 목록을 컴파일한다. track 블록 뒤에 다른 문장이 오면 그 앞에 JOIN 을 내고, 목록 끝에도 pendingJoin 이면 JOIN 을 낸다
    // 목록에서 건 defer 는 목록 끝에서 UNDEFER 로 푼다(안쪽 것부터 돈다)
    void CompileStatements(const std::vector<StmtPtr>& statements, const Token& end, bool skipDecls, bool skipTopConst = false) {
        bool pendingJoin = false;
        int deferMark = deferDepth_;
        for (const StmtPtr& stmt : statements) {
            if (skipDecls && (stmt->kind == StmtKind::Function || stmt->kind == StmtKind::Script ||
                              stmt->kind == StmtKind::Enum || stmt->kind == StmtKind::Record ||
                              (skipTopConst && (stmt->kind == StmtKind::Const || stmt->kind == StmtKind::ConstArray)))) {
                continue;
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

    void EmitUndefer(int count, const Token& at) {
        while (count > 0) {
            int n = std::min(count, 255);
            Emit(EncodeABC(Op::Undefer, n, 0, 0), at);
            count -= n;
        }
    }

    // 본문 하나(main 의 맨 바깥 문장들, 핸들러의 문장들). 함수·스크립트 선언은 따로 컴파일하므로 건너뛴다
    void CompileBody(const std::vector<StmtPtr>& statements, const Token& end, bool isMain = false) {
        CompileStatements(statements, end, true, isMain);
    }

    Value DefaultConstant(Type type) {
        switch (type.kind) {
            case StaticType::Int: return Value::Int(0);
            case StaticType::Float: return Value::Float(0);
            case StaticType::Bool: return Value::Bool(false);
            case StaticType::String: return Value::String(strings_.Intern(""));
            case StaticType::Object: return Value::Handle(ObjectHandle::Null());
            case StaticType::Vec2: return Value::Vec2(0.0f, 0.0f);
        case StaticType::Vec3: return Value::Vec3(0.0f, 0.0f, 0.0f);
        case StaticType::Vec4: return Value::Vec4(0.0f, 0.0f, 0.0f, 0.0f);
        case StaticType::Quat: return Value::Quat(0.0f, 0.0f, 0.0f, 1.0f);
        case StaticType::Color: return Value::Color(0.0f, 0.0f, 0.0f, 1.0f);
            default: return Value::Nil();
        }
    }

    ModuleContext& module_;
    StringPool& strings_;
    const CompileOptions& options_;
    const FunctionInfo* self_;
    std::unique_ptr<Proto> proto_;
    std::vector<Local> locals_;
    std::vector<ConstInfo> consts_;
    std::vector<ConstArrayInfo> localArrays_;
    int depth_ = 0;
    int freeRegister_ = 0;  // 다음에 줄 레지스터. 아래쪽은 지역 변수, 그 위는 임시값이다
    // TypeOf 가 정한 식의 타입. 식 하나를 코드로 낼 때 그 안의 식마다 다시 물으므로 기억해 둔다.
    // 포인터를 열쇠로 찾기만 하고 순회하지 않으니 실행 순서와는 관계없다
    std::unordered_map<const Expr*, Type> types_;

    // 지금 컴파일하는 고리 하나. break·continue 의 점프는 도착할 곳을 아직 모르니 모아 뒀다가 고리가 끝날 때 채운다
    struct Loop {
        std::vector<size_t> breaks;
        std::vector<size_t> continues;
        int watchDepth = 0;  // 고리를 열 때의 watchDepth_. 이보다 안쪽 watch 는 break·continue 가 풀고 나간다
        int deferDepth = 0;  // 고리를 열 때의 deferDepth_. 이보다 뒤에 건 defer 는 break·continue 가 돌리고 나간다
        bool isSwitch = false;
    };
    std::vector<Loop> loops_;

    // 블록 스코프. 만들 때 깊이를 올리고, 없어질 때(오류로 빠져나갈 때도) 그 깊이의 지역 변수를 버린다
    class Scope {
    public:
        explicit Scope(Compiler& compiler) : compiler_(compiler) { compiler_.depth_++; }
        ~Scope() { compiler_.EndScope(); }
        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;

    private:
        Compiler& compiler_;
    };

    // 고리 하나를 여는 동안 loops_ 에 올려 둔다. 오류로 빠져나가도 내린다
    class LoopGuard {
    public:
        explicit LoopGuard(Compiler& compiler, bool isSwitch = false) : compiler_(compiler) {
            compiler_.loops_.emplace_back();
            compiler_.loops_.back().watchDepth = compiler_.watchDepth_;
            compiler_.loops_.back().deferDepth = compiler_.deferDepth_;
            compiler_.loops_.back().isSwitch = isSwitch;
        }
        ~LoopGuard() { compiler_.loops_.pop_back(); }
        LoopGuard(const LoopGuard&) = delete;
        LoopGuard& operator=(const LoopGuard&) = delete;

    private:
        Compiler& compiler_;
    };

    void Fail(const Token& at, std::string message) {
        if (failed_) {
            return;
        }
        module_.AddError(at, std::move(message));
        failed_ = true;
    }

    // ---- 레지스터 ----------------------------------------------------------------------------------------------

    // 레지스터는 스택처럼 준다. 맨 위 하나를 주고, 다 쓰면 잡기 전 높이로 되돌린다(Release)
    int Allocate(const Token& at) {
        if (freeRegister_ >= kMaxRegisters) {
            // 이 컴파일은 실패로 끝나 모듈을 내지 않는다. 8비트 칸에 넘치는 번호를 담지 않게 마지막 레지스터를 준다
            Fail(at, "레지스터가 모자란다(256개를 넘는다)");
            return kMaxRegisters - 1;
        }
        int reg = freeRegister_++;
        proto_->maxRegisters = std::max(proto_->maxRegisters, freeRegister_);
        return reg;
    }

    void Release(int mark) { freeRegister_ = mark; }

    // ---- 상수와 명령 -------------------------------------------------------------------------------------------

    // 상수 풀에서 같은 상수인가. 실수 성분은 비트로 견준다(0.0 과 -0.0 은 == 로는 같지만 1 / x 의 부호가 다르다)
    static bool SameConstant(const Value& a, const Value& b) {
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
    int Constant(const Value& value, const Token& at) {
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

    void Emit(Instruction instruction, const Token& at) {
        proto_->code.push_back(instruction);
        proto_->positions.push_back({at.line, at.column, at.file});
    }

    void LoadConstant(const Value& value, int target, const Token& at) {
        Emit(EncodeABx(Op::LoadK, target, Constant(value, at)), at);
    }

    // 컴파일 타임에 아는 값을 레지스터에 싣는다. nil·bool 은 상수 표를 안 쓰는 명령이 있다
    void LoadValue(const Value& value, int target, const Token& at) {
        switch (value.type) {
            case ValueType::Nil: Emit(EncodeABC(Op::LoadNil, target, 0, 0), at); return;
            case ValueType::Bool: Emit(EncodeABC(Op::LoadBool, target, value.boolean ? 1 : 0, 0), at); return;
            default: LoadConstant(value, target, at); return;
        }
    }

    // ---- 점프 ---------------------------------------------------------------------------------------------------

    // 다음에 낼 명령의 번호
    size_t Here() const { return proto_->code.size(); }

    // 도착할 곳을 아직 모르는 점프를 낸다(거리 0). 나중에 PatchJump 로 채운다
    size_t EmitJump(Op op, int reg, const Token& at) {
        Emit(EncodeAsBx(op, reg, 0), at);
        return Here() - 1;
    }

    // jump 번 점프가 target 번 명령으로 가게 거리를 채운다. 거리는 점프 다음 명령에서부터 잰다
    void PatchJump(size_t jump, size_t target) {
        int distance = static_cast<int>(target) - static_cast<int>(jump) - 1;
        if (distance < -kJumpBias || distance > 0xFFFF - kJumpBias) {
            SourcePos at = proto_->positions[jump];
            Fail(Token{TokenKind::Eof, "", at.line, at.column, at.file}, "점프가 너무 멀다(명령 32767개를 넘는다)");
        }
        Instruction& i = proto_->code[jump];
        i = EncodeAsBx(GetOp(i), GetA(i), distance);
    }

    // 이미 지나온 곳으로 돌아가는 점프(고리의 끝)
    void EmitJumpBack(size_t target, const Token& at) { PatchJump(EmitJump(Op::Jmp, 0, at), target); }

    // ---- 이름 ---------------------------------------------------------------------------------------------------

    const Local* FindLocal(std::string_view name) const {
        for (auto it = locals_.rbegin(); it != locals_.rend(); ++it) {
            if (it->name == name) {
                return &*it;
            }
        }
        return nullptr;
    }

    // 핸들러 안이면 그 스크립트의 필드
    const FieldContext* FindField(std::string_view name) const {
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
    const ConstInfo* FindConst(std::string_view name) const {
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

    const ConstArrayInfo* FindConstArray(std::string_view name) const {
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

    const EnumInfo* FindEnumVisible(std::string_view name) const {
        if (FindLocal(name) || FindField(name) || FindConst(name) || FindConstArray(name)) {
            return nullptr;
        }
        return module_.FindEnum(name);
    }

    // 지역 변수 이름인 식인가. 지역 변수는 레지스터에 있어 명령 없이 바로 피연산자가 된다(필드는 GETF 로 꺼내야 한다)
    bool IsLocalName(const Expr& e) const { return e.kind == ExprKind::Name && FindLocal(e.token.text); }

    const Local& Resolve(const Token& name) {
        if (const Local* local = FindLocal(name.text)) {
            return *local;
        }
        Fail(name, std::format("선언하지 않은 이름이다: {}", name.text));
        static const Local kDummyLocal{"", 0, StaticType::Int, 0, false};
        return kDummyLocal;
    }

    // 대입·증감의 대상: 지역 변수 또는 필드. 트랙 블록이 받은 바깥 변수에는 쓸 수 없다
    struct Place {
        const Local* local;
        const FieldContext* field;
        Type type;
    };
    Place Writable(const Token& name) {
        if (const Local* local = FindLocal(name.text)) {
            if (local->readOnly) {
                Fail(name, std::format("{} 밖의 변수는 읽기만 한다: {}", readOnlyOwner_, name.text));
            }
            return {local, nullptr, local->declared};
        }
        if (const FieldContext* field = FindField(name.text)) {
            return {nullptr, field, field->type};
        }
        if (FindConst(name.text)) {
            Fail(name, std::format("상수에는 넣을 수 없다: {}", name.text));
        }
        if (FindProperty(name.text) >= 0) {
            Fail(name, std::format("속성에는 넣을 수 없다: {}", name.text));
        }
        Fail(name, std::format("선언하지 않은 이름이다: {}", name.text));
        return {nullptr, nullptr, StaticType::Int};
    }

    // C# 처럼 바깥 블록에 같은 이름이 보이면 새로 선언할 수 없다(가리기 금지). 함수·호스트 함수 이름과도 겹칠 수 없다
    void CheckNewName(const Token& name) {
        for (const Local& local : locals_) {
            if (local.name == name.text) {
                Fail(name, std::format("이미 있는 이름이다: {}", name.text));
            }
        }
        if (FindCallee(name.text) || FindField(name.text) || FindSignal(name.text) >= 0 || FindConst(name.text) ||
            FindConstArray(name.text)) {
            Fail(name, std::format("이미 있는 이름이다: {}", name.text));
        }
    }

    // 이름으로 부를 것을 찾는다. 스크립트 함수가 먼저고, 없으면 호스트 함수다(둘이 겹치는 이름은 CompileProgram 이 막는다)
    std::optional<Callee> FindCallee(std::string_view name) const {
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
    const FunctionInfo* FindFunction(std::string_view name) const {
        return LookupFunction(module_, name, script_ ? script_->index : -1);
    }

    // 호스트 속성이면 그 호스트 함수 번호, 아니면 -1
    int FindProperty(std::string_view name) const {
        int index = module_.host.IndexOf(name);
        return index >= 0 && module_.host.At(index).property ? index : -1;
    }

    bool IsVariable(std::string_view name) const { return FindLocal(name) || FindField(name); }

    // ---- 문장 ---------------------------------------------------------------------------------------------------

    // 문장 하나. 오류가 나면 그 문장만 버리고 다음 문장으로 간다(오류를 한 번에 여러 개 알린다)
    void Statement(const Stmt& s) {
        StatementBody(s);
        if (failed_) {
            failed_ = false;
            Release(static_cast<int>(locals_.size()));
        }
        // 문장과 문장 사이에서는 임시 레지스터가 하나도 없어야 한다
        LOOM_ASSERT(freeRegister_ == static_cast<int>(locals_.size()), "문장이 끝났는데 임시 레지스터가 남았다");
    }

    void StatementBody(const Stmt& s) {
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
            case StmtKind::State:
            case StmtKind::Handler:
            case StmtKind::Ignore: LOOM_UNREACHABLE("파서가 여기에 두지 않는다");
            case StmtKind::Function: Fail(s.name, "함수는 맨 바깥에서만 선언할 수 있다");
        }
    }

    // 블록이 끝났다. 이 블록에서 선언한 지역 변수를 버리고 그 레지스터를 돌려준다
    // 따로 컴파일하는 본문(watch 조건·defer·트랙 블록)에 바깥의 지역 상수·상수 배열을 넘긴다.
    // 본문의 스코프는 0 부터 세므로 깊이를 0 으로 둔다. 그대로 두면 본문 안의 블록이 끝날 때 바깥 것까지 지운다
    void ShareConsts(Compiler& body) const {
        body.consts_ = consts_;
        body.localArrays_ = localArrays_;
        for (auto& c : body.consts_) {
            c.depth = 0;
        }
        for (auto& a : body.localArrays_) {
            a.depth = 0;
        }
    }

    void EndScope() {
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

    void ConstStatement(const Stmt& s) {
        CheckNewName(s.name);
        if (failed_) {
            return;
        }
        Type type;
        Value val = EvalConst(s, script_, &type);
        consts_.push_back({s.name.text, type, val, depth_});
    }

    void ConstArrayStatement(const Stmt& s) {
        CheckNewName(s.name);
        if (failed_) {
            return;
        }
        localArrays_.push_back(EvalConstArray(s, depth_, script_));
    }

    void BlockStatement(const Stmt& s) {
        Scope scope(*this);
        CompileStatements(s.body, s.token, false);
    }

    // if·while·for 의 몸통은 블록이 아니어도 제 스코프를 갖는다(if (c) int x = 1; 의 x 는 밖에서 안 보인다)
    void ScopedStatement(const Stmt& s) {
        Scope scope(*this);
        Statement(s);
        if (s.kind == StmtKind::Track) {
            Emit(EncodeABC(Op::Join, 0, 0, 0), s.token);
        }
    }

    // ---- 조건과 제어문 -------------------------------------------------------------------------------------------

    // 조건은 bool 이어야 한다
    void CheckCondition(const Expr& condition, const Token& at) {
        Type type = TypeOf(condition);
        if (type != StaticType::Bool) {
            Fail(at, std::format("조건은 bool 이어야 한다(받은 값: {})", TypeName(type)));
        }
    }

    // 조건이 거짓이면 뛰는 점프를 내고 그 번호를 돌려준다.
    // 상수 조건은 검사 명령을 안 낸다: 늘 참이면 점프가 없고(nullopt), 늘 거짓이면 무조건 점프다. while (true) 가 공짜다
    std::optional<size_t> JumpIfFalse(const Expr& condition) {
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

    void PatchJump(const std::optional<size_t>& jump, size_t target) {
        if (jump) {
            PatchJump(*jump, target);
        }
    }

    //     조건 → JMPF ┐            조건 → JMPF ┐
    //     참일 때      │            참일 때      │
    //  ┌─ JMP          │  (else 없음)          ←┘
    //  │  거짓일 때   ←┘
    //  └→
    void IfStatement(const Stmt& s) {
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
    void WhileStatement(const Stmt& s) {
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
    void ForStatement(const Stmt& s) {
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
    void FinishLoop(const std::optional<size_t>& exit, size_t continueTarget) {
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
    void EmitLeave(const Loop& loop, const Token& at) {
        int defers = deferDepth_;
        for (int w = watchDepth_; w > loop.watchDepth; w--) {
            int mark = watchDeferMarks_[static_cast<size_t>(w - 1)];
            EmitUndefer(defers - mark, at);
            Emit(EncodeABC(Op::Unwatch, 0, 0, 0), at);
            defers = mark;
        }
        EmitUndefer(defers - loop.deferDepth, at);
    }

    void JumpStatement(const Stmt& s) {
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

    void SwitchStatement(const Stmt& s) {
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
    void WatchStatement(const Stmt& s) {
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
    std::unique_ptr<Proto> CompileCondition(const Stmt& s, const std::vector<Local>& outer) {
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
    void DeferStatement(const Stmt& s, bool inBlockList) {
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
    std::unique_ptr<Proto> CompileDefer(const Stmt& s, const std::vector<Local>& outer) {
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

    // watch 몸통을 컴파일하는 동안 watchDepth_ 를 올려 둔다. 오류로 빠져나가도 내린다
    struct WatchGuard {
        Compiler& compiler;
        explicit WatchGuard(Compiler& c) : compiler(c) {
            compiler.watchDepth_++;
            compiler.watchDeferMarks_.push_back(compiler.deferDepth_);
        }
        ~WatchGuard() {
            compiler.watchDepth_--;
            compiler.watchDeferMarks_.pop_back();
        }
        WatchGuard(const WatchGuard&) = delete;
        WatchGuard& operator=(const WatchGuard&) = delete;
    };

    // track { … }  →  TRACK n f. 블록을 따로 함수(트랙 블록)로 컴파일하고, 지금 보이는 지역 변수 n 개를 넘겨 새 트랙으로 띄운다.
    // 넘긴 변수는 트랙 블록의 r0.. 에 같은 번호로 복사된다. 띄운 쪽은 합류(JOIN)에서 멈춰 있으니 값이 바뀌지 않고, 그래서 읽기만 하면
    // 복사본이 곧 같은 변수다. 쓰기는 막는다
    void TrackStatement(const Stmt& s) {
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
    std::unique_ptr<Proto> CompileTrack(const Stmt& s, const std::vector<Local>& outer) {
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
    void EmitStatement(const Stmt& s) {
        if (!script_) {
            Fail(s.token, "emit 은 스크립트 안에서만 쓸 수 있다");
        }
        int signal = FindSignal(s.name.text);
        if (signal < 0) {
            Fail(s.name, std::format("없는 시그널이다: {}", s.name.text));
        }
        Emit(EncodeABx(Op::Emit, 0, signal), s.token);
    }

    // 지금 스크립트의 시그널 번호. 없으면 -1
    int FindSignal(std::string_view name) const {
        if (!script_) {
            return -1;
        }
        for (size_t i = 0; i < script_->signals.size(); i++) {
            if (script_->signals[i] == name) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    int FindState(std::string_view name) const {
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
    void GoStatement(const Stmt& s) {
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
    void WaitStatement(const Stmt& s) {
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
    void VarStatement(const Stmt& s) {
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
            declared = ResolveType(s.token);
            if (failed_) {
                return;
            }
        }
        if (declared.Is(StaticType::Record) && !s.value) {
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
    void DefaultValue(const Local& local, const Token& at) {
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
    void AssignStatement(const Stmt& s) {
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
    int LoadField(const FieldContext& field, const Token& at) {
        int reg = Allocate(at);
        Emit(EncodeABC(Op::GetF, reg, field.index, 0), at);
        return reg;
    }

    // x++  →  LOADK t 1; ADDI x x t   (float 변수면 LOADK t 1.0; ADDF x x t)
    void IncrementStatement(const Stmt& s) {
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

    void ReturnStatement(const Stmt& s) {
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

    void EmitReturnNil(const Token& at) {
        int reg = Allocate(at);
        Emit(EncodeABC(Op::LoadNil, reg, 0, 0), at);
        Emit(EncodeABC(Op::Return, reg, 0, 0), at);
    }

    // 돌려줄 값이 든 레지스터. 반환 타입에 넣을 수 있어야 한다(타입을 적은 변수에 넣을 때와 같은 규칙). main 은 아무 값이나 돌려준다
    int ReturnValue(const Expr& value) {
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
    void ExprStatement(const Stmt& s) {
        const Expr& e = *s.value;
        if (e.kind == ExprKind::Wait) {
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

    // ---- 호출 ---------------------------------------------------------------------------------------------------

    // 부르는 함수를 찾고 인자 수를 맞춰 본다. 지역 변수 이름이면 함수가 아니다
    Callee CheckedCall(const Expr& call) {
        std::optional<Callee> callee;
        Token name;
        bool hasReceiver = false;
        if (call.left->kind == ExprKind::Name) {
            name = call.left->token;
            if (IsVariable(name.text)) {
                Fail(name, std::format("함수가 아니다: {}", name.text));
                return {};
            }
            callee = FindCallee(name.text);
            if (!callee) {
                Fail(name, std::format("선언하지 않은 함수다: {}", name.text));
                return {};
            }
        } else if (call.left->kind == ExprKind::Member) {
            Type receiver = TypeOf(*call.left->left);
            if (failed_) {
                return {};
            }
            if (receiver != StaticType::Object) {
                Fail(call.token, "호출할 수 없는 대상이다");
                return {};
            }
            name = call.left->token;
            int index = module_.host.IndexOfObjectMember(name.text);
            if (index < 0) {
                Fail(name, std::format("object 에 없는 메서드다: {}", name.text));
                return {};
            }
            const HostFunction& fn = module_.host.At(index);
            Callee c{fn.name, true, index, {}, fn.variadic, StaticType::Nil, !fn.returns, fn.waits, fn.property,
                     true, nullptr, fn.formatParam};
            for (HostType param : fn.params) {
                c.params.push_back(FromHostType(param));
            }
            if (fn.returns) {
                c.returns = FromHostType(*fn.returns);
            }
            callee = std::move(c);
            hasReceiver = true;
        } else {
            Fail(call.token, "호출할 수 없는 대상이다");
            return {};
        }

        size_t count = call.args.size();
        size_t receiverOffset = hasReceiver ? 1 : 0;
        size_t expectedParams = callee->params.size() - receiverOffset;
        if (callee->variadic) {
            size_t fixed = expectedParams - 1;
            if (count < fixed) {
                Fail(call.token, std::format("{} 는 인자를 {}개 이상 받는다(받은 수: {})", name.text, fixed, count));
            }
        } else if (count != expectedParams) {
            Fail(call.token,
                 std::format("{} 는 인자를 {}개 받는다(받은 수: {})", name.text, expectedParams, count));
        }
        if (!noSuspend_.empty() && callee->waits) {
            Fail(name, std::format("{} 에서는 멈추는 호스트 함수를 부를 수 없다: {}", noSuspend_, name.text));
        }
        if (callee->property) {
            Fail(name, std::format("속성은 괄호 없이 읽는다: {}", name.text));
        }
        // 멈출 수 없는 핸들러에서 멈출 수 있는(exit 면 go 할 수 있는) 함수를 부르면 안 된다. 까닭까지 가는 길을 보인다
        if (const FunctionInfo* fn = callee->function) {
            if (!noSuspend_.empty() && fn->mayWait) {
                Fail(name, std::format("{} 에서는 멈출 수 있는 함수를 부를 수 없다: {}", noSuspend_, EffectPath(*fn, true)));
            }
            if (!noGo_.empty() && fn->mayGo) {
                Fail(name, std::format("{} 에서는 go 할 수 있는 함수를 부를 수 없다: {}", noGo_, EffectPath(*fn, false)));
            }
        }
        // CALLHOST 의 B(인자 수)가 8비트다
        if (callee->host && count + receiverOffset > 255) {
            Fail(call.token, "인자가 너무 많다(255개를 넘는다)");
        }
        if (callee->formatParam >= static_cast<int>(receiverOffset)) {
            size_t fmtIndex = static_cast<size_t>(callee->formatParam) - receiverOffset;
            if (fmtIndex < count) {
                const Expr& fmtArg = *call.args[fmtIndex];
                if (TypeOf(fmtArg) == StaticType::String) {
                    if (std::optional<Value> constant = ConstantValue(fmtArg);
                        constant && constant->type == ValueType::String) {
                        size_t formatArgs = count - fmtIndex - 1;
                        if (std::optional<std::string> error =
                                ValidateFormatString(strings_.Get(constant->stringId), formatArgs)) {
                            Fail(fmtArg.token, *error);
                        }
                    }
                }
            }
        }
        return std::move(*callee);
    }

    // 인자를 base, base+1, … 에 차례로 계산하고 CALL(호스트 함수면 CALLHOST)을 낸다. 결과는 base 에 남는다.
    // VM 은 base 를 불린 함수의 r0 으로 삼는다. 그래서 인자가 복사 없이 그대로 불린 함수의 인자 레지스터가 된다
    void EmitCall(const Expr& call, const Callee& callee, int base) {
        size_t totalArgs = call.args.size() + (callee.hasReceiver ? 1 : 0);
        if (callee.hasReceiver) {
            CompileInto(*call.left->left, base);
            for (size_t i = 0; i < call.args.size(); i++) {
                int reg = Allocate(call.args[i]->token);
                if (failed_) {
                    return;
                }
                LOOM_ASSERT(reg == base + 1 + static_cast<int>(i), "인자 레지스터가 이어지지 않는다");
                EmitArgument(*call.args[i], callee.ParamType(i + 1), reg);
                if (failed_) {
                    return;
                }
            }
        } else {
            for (size_t i = 0; i < call.args.size(); i++) {
                int reg = i == 0 ? base : Allocate(call.args[i]->token);
                if (failed_) {
                    return;
                }
                LOOM_ASSERT(reg == base + static_cast<int>(i), "인자 레지스터가 이어지지 않는다");
                EmitArgument(*call.args[i], callee.ParamType(i), reg);
                if (failed_) {
                    return;
                }
            }
        }
        if (callee.host) {
            if (callee.variadic) {
                Emit(EncodeABx(Op::CallHostV, base, callee.index), call.token);
                Emit(static_cast<Instruction>(totalArgs), call.token);
            } else {
                Emit(EncodeABx(Op::CallHost, base, callee.index), call.token);
            }
        } else {
            Emit(EncodeABx(Op::Call, base, callee.index), call.token);
        }
    }

    // 인자 하나를 reg 에 계산한다. 인자 타입에 넣을 수 있어야 한다(타입을 적은 변수에 넣을 때와 같은 규칙).
    // 불린 쪽은 다시 보지 않는다: 호스트 함수는 받은 값을 그대로 C++ 타입으로 꺼낸다
    void EmitArgument(const Expr& arg, Type expected, int reg) {
        Type actual = TypeOf(arg);
        if (!Assignable(actual, expected)) {
            Fail(arg.token, std::format("인자 타입이 맞지 않는다(기대: {}, 받은 값: {})", TypeName(expected),
                                        TypeName(actual)));
        }
        CompileAs(arg, expected, reg);
    }

    // 값이 필요한 호출. 결과 자리가 맨 위의 임시 레지스터면 거기서부터 인자를 놓아 MOVE 를 아낀다(return f(x), int y = f(x))
    void CompileCall(const Expr& call, int target) {
        Callee callee = CheckedCall(call);
        if (failed_) {
            return;
        }
        int mark = freeRegister_;
        bool reuse = IsTemporary(target) && target == freeRegister_ - 1;
        int base = reuse ? target : Allocate(call.token);
        EmitCall(call, callee, base);
        if (base != target) {
            Emit(EncodeABC(Op::Move, target, base, 0), call.token);
        }
        Release(mark);
    }

    // ---- 지역 변수에 넣기와 타입 검사 ---------------------------------------------------------------------------------

    // 값을 지역 변수의 레지스터에 바로 계산한다. MOVE 가 필요 없다
    void Store(const Local& local, const Expr& value) {
        CheckAssignable(local.declared, TypeOf(value), value.token);
        CompileAs(value, local.declared, local.reg);
    }

    void CheckAssignable(Type declared, Type actual, const Token& at) {
        if (!Assignable(actual, declared)) {
            Fail(at, std::format("{} 변수에 넣을 수 없는 값이다: {}", TypeName(declared), TypeName(actual)));
        }
    }

    // value 를 want 타입의 값으로 target 에 계산한다. 넣을 수 있는지(Assignable)는 부른 쪽이 확인했다.
    // int 를 float 자리에 넣으면 바꾼다: 정수 상수는 컴파일 타임에 실수 상수로(float f = 1; → LOADK 1.0), 그 밖에는 TOFLOAT 로
    void CompileAs(const Expr& value, Type want, int target) {
        if (want == StaticType::Object && TypeOf(value) == StaticType::Nil) {
            LoadConstant(Value::Handle(ObjectHandle::Null()), target, value.token);
            return;
        }
        if (want != StaticType::Float || TypeOf(value) != StaticType::Int) {
            CompileInto(value, target);
            return;
        }
        std::optional<Value> constant = ConstantValue(value);
        if (constant) {
            LoadConstant(Value::Float(static_cast<double>(constant->integer)), target, value.token);
            return;
        }
        // 지역 변수면 그 레지스터에서 바로 바꿔 넣는다(MOVE 없음). 그 밖에는 target 에 계산한 뒤 그 자리에서 바꾼다
        int source = target;
        if (IsLocalName(value)) {
            source = Resolve(value.token).reg;
        } else {
            CompileInto(value, target);
        }
        Emit(EncodeABC(Op::ToFloat, target, source, 0), value.token);
    }

    // ---- 타입 검사 -----------------------------------------------------------------------------------------------

    // 식의 컴파일 타임 타입. 타입이 맞지 않는 식은 여기서 컴파일 오류가 된다. 코드를 내는 CompileInto 가 먼저 부르므로
    // 컴파일되는 식은 모두 검사를 거친다. 한 번 정한 타입은 기억해 둔다
    Type TypeOf(const Expr& e) {
        if (auto it = types_.find(&e); it != types_.end()) {
            return it->second;
        }
        Type type = ComputeType(e);
        types_.emplace(&e, type);
        return type;
    }

    Type ComputeType(const Expr& e) {
        switch (e.kind) {
            case ExprKind::Int:
            case ExprKind::Seconds: return StaticType::Int;
            case ExprKind::Float: return StaticType::Float;
            case ExprKind::String: return StaticType::String;
            case ExprKind::True:
            case ExprKind::False: return StaticType::Bool;
            case ExprKind::Nil: return StaticType::Nil;
            // 이름은 지역 변수 → 상수 → 필드 → 호스트 속성 순서로 찾는다
            case ExprKind::Name:
                if (const Local* local = FindLocal(e.token.text)) {
                    return local->declared;
                }
                if (const ConstInfo* c = FindConst(e.token.text)) {
                    return c->type;
                }
                if (const FieldContext* field = FindField(e.token.text)) {
                    return field->type;
                }
                if (int property = FindProperty(e.token.text); property >= 0) {
                    return FromHostType(*module_.host.At(property).returns);
                }
                if (FindSignal(e.token.text) >= 0) {
                    Fail(e.token, std::format("시그널은 값이 아니다: {}", e.token.text));
                }
                if (FindEnumVisible(e.token.text)) {
                    Fail(e.token, std::format("enum 이름은 단독으로 쓸 수 없다: {}", e.token.text));
                    return StaticType::Int;
                }
                if (FindConstArray(e.token.text)) {
                    Fail(e.token, std::format("상수 배열은 인덱싱([])이나 .Length 로만 쓸 수 있다: {}", e.token.text));
                    return StaticType::Int;
                }
                return Resolve(e.token).declared;
            case ExprKind::Unary: {
                Type operand = TypeOf(*e.left);
                if (e.token.kind == TokenKind::Bang) {
                    if (operand != StaticType::Bool) {
                        Fail(e.token, std::format("'!' 는 bool 에만 쓴다(받은 값: {})", TypeName(operand)));
                    }
                    return StaticType::Bool;
                }
                if (!IsNumber(operand) && operand != StaticType::Vec2 && operand != StaticType::Vec3 &&
                    operand != StaticType::Vec4 && operand != StaticType::Quat) {
                    Fail(e.token, std::format("계산할 수 없다: -{}", TypeName(operand)));
                }
                return operand;
            }
            case ExprKind::Binary:
                if (!IsLogical(e.token.kind) && !BinaryOperator(e.token.kind)) {
                    Fail(e.token, std::format("'{}' 는 아직 지원하지 않는다", e.token.text));
                }
                return BinaryType(e.token, TypeOf(*e.left), TypeOf(*e.right));
            case ExprKind::Ternary: {
                CheckCondition(*e.left, e.left->token);
                Type a = TypeOf(*e.right);
                Type b = TypeOf(*e.third);
                if (a == b) {
                    return a;
                }
                // int 와 float 가 섞이면 float 다. int 쪽을 실수로 바꿔 넣는다(CompileTernary)
                if (IsNumber(a) && IsNumber(b)) {
                    return StaticType::Float;
                }
                if ((a == StaticType::Object && b == StaticType::Nil) ||
                    (a == StaticType::Nil && b == StaticType::Object)) {
                    return StaticType::Object;
                }
                Fail(e.token, std::format("삼항의 두 갈래 타입이 다르다: {}, {}", TypeName(a), TypeName(b)));
                return a;
            }
            case ExprKind::Call: {
                Callee callee = CheckedCall(e);
                if (callee.isVoid) {
                    Fail(e.token, std::format("void 함수는 값을 돌려주지 않는다: {}", callee.name));
                }
                return callee.returns;
            }
            case ExprKind::Wait: {
                if (!noSuspend_.empty()) {
                    Fail(e.token, std::format("{} 에서는 기다릴 수 없다", noSuspend_));
                }
                if (e.left) {
                    if (Type ticks = TypeOf(*e.left); ticks != StaticType::Int) {
                        Fail(e.left->token, std::format("wait 의 틱 수는 int 여야 한다(받은 값: {})", TypeName(ticks)));
                    }
                }
                NoSuspend scope(*this, "until");
                CheckCondition(*e.right, e.right->token);
                return StaticType::Bool;
            }
            case ExprKind::Self:
                if (!script_) {
                    Fail(e.token, "self 는 스크립트 안에서만 쓸 수 있다");
                }
                return StaticType::Object;
            case ExprKind::IsState:
                if (!script_) {
                    Fail(e.token, "state 비교는 스크립트 안에서만 쓸 수 있다");
                }
                if (FindState(e.token.text) < 0) {
                    Fail(e.token, std::format("없는 상태다: {}", e.token.text));
                }
                return StaticType::Bool;
            case ExprKind::Construct: {
                Type type = DeclaredType(e.token.kind);
                if (!ConstructArgCountOk(e)) {
                    if (e.token.kind == TokenKind::KwColor) {
                        Fail(e.token, std::format("color 는 인자를 3개 또는 4개 받는다(받은 수: {})", e.args.size()));
                    }
                    size_t expected = type == StaticType::Vec2 ? 2 : type == StaticType::Vec3 ? 3 : 4;
                    Fail(e.token, std::format("{} 는 인자를 {}개 받는다(받은 수: {})", e.token.text, expected,
                                              e.args.size()));
                }
                for (const ExprPtr& arg : e.args) {
                    Type t = TypeOf(*arg);
                    if (!IsNumber(t)) {
                        Fail(arg->token,
                             std::format("{} 성분은 수여야 한다(받은 값: {})", e.token.text, TypeName(t)));
                    }
                }
                return type;
            }
            case ExprKind::Member: {
                if (e.left->kind == ExprKind::Name) {
                    if (const EnumInfo* en = FindEnumVisible(e.left->token.text)) {
                        if (!en->FindMember(e.token.text)) {
                            Fail(e.token, std::format("{} 에 없는 멤버다: {}", en->name, e.token.text));
                        }
                        return {StaticType::Enum, module_.FindEnumIndex(en->name)};
                    }
                    if (FindConstArray(e.left->token.text)) {
                        if (e.token.text != "Length") {
                            Fail(e.token, std::format("상수 배열에 없는 멤버다: {}", e.token.text));
                        }
                        return StaticType::Int;
                    }
                }
                Type obj = TypeOf(*e.left);
                std::string_view m = e.token.text;
                if (obj.Is(StaticType::Record)) {
                    const RecordInfo& rec = module_.records[obj.index];
                    int fi = rec.FindField(m);
                    if (fi < 0) {
                        Fail(e.token, std::format("{} 에 없는 필드다: {}", rec.name, m));
                        return StaticType::Int;
                    }
                    return rec.fields[fi].type;
                }
                if (obj.Is(StaticType::Vec2)) {
                    if (m != "x" && m != "y") {
                        Fail(e.token, std::format("vec2 에 없는 멤버다: {}", m));
                    }
                    return StaticType::Float;
                }
                if (obj.Is(StaticType::Vec3)) {
                    if (m != "x" && m != "y" && m != "z") {
                        Fail(e.token, std::format("vec3 에 없는 멤버다: {}", m));
                    }
                    return StaticType::Float;
                }
                if (obj.Is(StaticType::Vec4) || obj.Is(StaticType::Quat)) {
                    if (m != "x" && m != "y" && m != "z" && m != "w") {
                        Fail(e.token, std::format("{} 에 없는 멤버다: {}", TypeName(obj), m));
                    }
                    return StaticType::Float;
                }
                if (obj.Is(StaticType::Color)) {
                    if (m != "r" && m != "g" && m != "b" && m != "a") {
                        Fail(e.token, std::format("color 에 없는 멤버다: {}", m));
                    }
                    return StaticType::Float;
                }
                if (obj.Is(StaticType::Object)) {
                    int index = module_.host.IndexOfObjectMember(e.token.text);
                    if (index < 0) {
                        Fail(e.token, std::format("object 에 없는 멤버다: {}", e.token.text));
                        return StaticType::Int;
                    }
                    const HostFunction& fn = module_.host.At(index);
                    if (!fn.property) {
                        Fail(e.token, std::format("메서드는 괄호를 붙여 불러야 한다: {}", e.token.text));
                        return StaticType::Int;
                    }
                    return FromHostType(*fn.returns);
                }
                Fail(e.token, std::format("{} 에서는 멤버에 접근할 수 없다", TypeName(obj)));
                return StaticType::Int;
            }
            case ExprKind::Index: {
                if (e.left->kind == ExprKind::Name) {
                    if (const ConstArrayInfo* arr = FindConstArray(e.left->token.text)) {
                        if (arr->invalid) {
                            return StaticType::Int;
                        }
                        Type idxType = TypeOf(*e.right);
                        if (!IsIntLike(idxType)) {
                            Fail(e.right->token,
                                 std::format("배열 첨자는 int 여야 한다(받은 값: {})", TypeName(idxType)));
                        } else if (std::optional<Value> idx = ConstantValue(*e.right)) {
                            if (idx->integer < 0 || static_cast<size_t>(idx->integer) >= arr->length) {
                                Fail(e.right->token,
                                     std::format("배열 범위를 벗어났다(인덱스: {}, 길이: {})", idx->integer,
                                                 arr->length));
                            }
                        }
                        return arr->recordIndex >= 0 ? Type{StaticType::Record, arr->recordIndex} : arr->elementType;
                    }
                }
                Fail(e.token, "첨자는 아직 지원하지 않는다");
                return StaticType::Int;
            }
            case ExprKind::RecordInit:
                Fail(e.token, "레코드 초기화는 상수 레코드 선언에서만 쓸 수 있다");
                return StaticType::Int;
        }
        LOOM_UNREACHABLE("모르는 식 종류");
    }

    // 이항 연산(복합 대입 += 도)의 결과 타입. 피연산자 타입이 맞지 않으면 컴파일 오류다. 식 모양으로 알린다: "계산할 수 없다: string - int"
    //   + - * / %   수끼리. 정수끼리면 int, 섞이면 float(VM 의 규칙과 같다)
    //   < <= > >=   수끼리. bool
    //   == !=       같은 타입끼리, 또는 수끼리(1 == 1.0). bool
    //   && ||       bool 끼리. bool
    Type BinaryType(const Token& op, Type a, Type b) {
        bool numbers = IsNumber(a) && IsNumber(b);
        const char* verb = "계산할";
        if (IsLogical(op.kind)) {
            if (a.Is(StaticType::Bool) && b.Is(StaticType::Bool)) {
                return StaticType::Bool;
            }
        } else if (op.kind == TokenKind::EqualEqual || op.kind == TokenKind::BangEqual) {
            verb = "비교할";
            if (a == b || (numbers && !(a.Is(StaticType::Enum) && b.Is(StaticType::Enum) && a != b)) ||
                (a.Is(StaticType::Object) && b.Is(StaticType::Nil)) ||
                (a.Is(StaticType::Nil) && b.Is(StaticType::Object))) {
                return StaticType::Bool;
            }
        } else if (IsComparison(op.kind)) {
            verb = "비교할";
            if (numbers) {
                return StaticType::Bool;
            }
        } else if (numbers) {
            return IsIntLike(a) && IsIntLike(b) ? StaticType::Int : StaticType::Float;
        } else if (IsVectorLike(a) && a == b && (op.kind == TokenKind::Plus || op.kind == TokenKind::Minus)) {
            return a;
        } else if (((IsVectorLike(a) && IsNumber(b)) || (IsNumber(a) && IsVectorLike(b))) &&
                   op.kind == TokenKind::Star) {
            return IsVectorLike(a) ? a : b;
        } else if (IsVectorLike(a) && IsNumber(b) && op.kind == TokenKind::Slash) {
            return a;
        } else if (a.Is(StaticType::Color) && b.Is(StaticType::Color) && op.kind == TokenKind::Star) {
            return StaticType::Color;
        } else if (a.Is(StaticType::Quat) && b.Is(StaticType::Quat) && op.kind == TokenKind::Star) {
            return StaticType::Quat;
        } else if (a.Is(StaticType::Quat) && b.Is(StaticType::Vec3) && op.kind == TokenKind::Star) {
            return StaticType::Vec3;
        } else if (a.Is(StaticType::String) && b.Is(StaticType::String) && op.kind == TokenKind::Plus) {
            return StaticType::String;
        }
        Fail(op, std::format("{} 수 없다: {} {} {}", verb, TypeName(a), op.text, TypeName(b)));
        return StaticType::Int;
    }

    // ---- 상수 접기 ------------------------------------------------------------------------------------------------

    // 식이 컴파일 타임에 값을 아는 상수 식이면 그 값. 리터럴과, 피연산자가 모두 상수인 단항·이항 연산이다.
    // 계산은 VM 과 같은 함수(Operations.cpp)로 한다. 실행하면 반드시 실패하는 식(1 / 0)은 여기서 컴파일 오류가 된다
    std::optional<Value> ConstantValue(const Expr& e) {
        switch (e.kind) {
            case ExprKind::Int: return Value::Int(e.intValue);
            case ExprKind::Float: return Value::Float(e.floatValue);
            // 초 리터럴은 여기서 틱 정수가 된다. 런타임에는 단위가 없다
            case ExprKind::Seconds: {
                double ticks = e.floatValue * static_cast<double>(options_.tickRate);
                if (!std::isfinite(ticks) || ticks < static_cast<double>(std::numeric_limits<int64_t>::min()) ||
                    ticks >= static_cast<double>(std::numeric_limits<int64_t>::max())) {
                    Fail(e.token, "초 리터럴이 너무 크다");
                    return Value::Int(0);
                }
                return Value::Int(std::llround(ticks));
            }
            case ExprKind::String: return Value::String(strings_.Intern(e.stringValue));
            case ExprKind::True: return Value::Bool(true);
            case ExprKind::False: return Value::Bool(false);
            case ExprKind::Nil: return Value::Nil();
            case ExprKind::Name:
                if (const ConstInfo* c = FindConst(e.token.text)) {
                    return c->value;
                }
                return std::nullopt;
            case ExprKind::Unary: {
                if (!options_.foldConstants && !forceFold_) {
                    return std::nullopt;
                }
                std::optional<Value> operand = ConstantValue(*e.left);
                if (!operand) {
                    return std::nullopt;
                }
                Value result;
                if (std::optional<std::string> error = EvaluateUnary(UnaryOp(e), *operand, result)) {
                    Fail(e.token, *error);
                }
                return result;
            }
            case ExprKind::Binary: {
                std::optional<BinaryOp> binary = BinaryOperator(e.token.kind);
                if ((!options_.foldConstants && !forceFold_) || !binary) {
                    return std::nullopt;
                }
                std::optional<Value> left = ConstantValue(*e.left);
                if (!left) {
                    return std::nullopt;
                }
                std::optional<Value> right = ConstantValue(*e.right);
                if (!right) {
                    return std::nullopt;
                }
                // VM 이 할 일을 그대로 한다: 같은 명령을 고르고 같은 쪽을 실수로 바꾼다
                TypedBinary typed = SelectBinary(e.token.kind, TypeOf(*e.left), TypeOf(*e.right));
                Value a = ConvertConstant(*left, typed.leftAs);
                Value b = ConvertConstant(*right, typed.rightAs);
                if (typed.op == Op::Concat) {
                    std::string_view lhs = strings_.Get(a.stringId);
                    std::string_view rhs = strings_.Get(b.stringId);
                    std::string combined;
                    combined.reserve(lhs.size() + rhs.size());
                    combined.append(lhs);
                    combined.append(rhs);
                    return Value::String(strings_.Intern(combined));
                }
                Value result;
                if (std::optional<std::string> error =
                        typed.swap ? EvaluateBinary(typed.op, b, a, result) : EvaluateBinary(typed.op, a, b, result)) {
                    Fail(e.token, *error);
                }
                return result;
            }
            case ExprKind::Construct: {
                if ((!options_.foldConstants && !forceFold_) || !ConstructArgCountOk(e)) {
                    return std::nullopt;
                }
                float c[4] = {0.0f, 0.0f, 0.0f, 1.0f};
                for (size_t i = 0; i < e.args.size(); i++) {
                    std::optional<Value> arg = ConstantValue(*e.args[i]);
                    if (!arg || !arg->IsNumber()) {
                        return std::nullopt;
                    }
                    c[i] = static_cast<float>(arg->AsDouble());
                }
                switch (e.token.kind) {
                    case TokenKind::KwVec2: return Value::Vec2(c[0], c[1]);
                    case TokenKind::KwVec3: return Value::Vec3(c[0], c[1], c[2]);
                    case TokenKind::KwVec4: return Value::Vec4(c[0], c[1], c[2], c[3]);
                    case TokenKind::KwQuat: return Value::Quat(c[0], c[1], c[2], c[3]);
                    case TokenKind::KwColor: return Value::Color(c[0], c[1], c[2], c[3]);
                    default: return std::nullopt;
                }
            }
            case ExprKind::Member: {
                if (e.left->kind == ExprKind::Name) {
                    if (const EnumInfo* en = FindEnumVisible(e.left->token.text)) {
                        if (const int64_t* val = en->FindMember(e.token.text)) {
                            return Value::Int(*val);
                        }
                        return std::nullopt;
                    }
                    if (const ConstArrayInfo* arr = FindConstArray(e.left->token.text)) {
                        if (e.token.text == "Length") {
                            return Value::Int(static_cast<int64_t>(arr->length));
                        }
                        return std::nullopt;
                    }
                }
                if (!options_.foldConstants && !forceFold_) {
                    return std::nullopt;
                }
                std::optional<Value> obj = ConstantValue(*e.left);
                if (!obj) {
                    return std::nullopt;
                }
                if (obj->type == ValueType::Int) {
                    Type objType = TypeOf(*e.left);
                    if (objType.Is(StaticType::Record)) {
                        const RecordInfo& rec = module_.records[objType.index];
                        int fi = rec.FindField(e.token.text);
                        if (fi < 0 || static_cast<size_t>(fi) >= rec.fieldArrayIndices.size()) {
                            return std::nullopt;
                        }
                        const auto& elems = module_.moduleArrays[rec.fieldArrayIndices[fi]].elements;
                        if (obj->integer < 0 || static_cast<size_t>(obj->integer) >= elems.size()) {
                            return std::nullopt;
                        }
                        return elems[static_cast<size_t>(obj->integer)];
                    }
                    return std::nullopt;
                }
                std::string_view m = e.token.text;
                switch (obj->type) {
                    case ValueType::Vec2:
                        if (m == "x") return Value::Float(static_cast<double>(obj->vec2.x));
                        if (m == "y") return Value::Float(static_cast<double>(obj->vec2.y));
                        return std::nullopt;
                    case ValueType::Vec3:
                        if (m == "x") return Value::Float(static_cast<double>(obj->vec3.x));
                        if (m == "y") return Value::Float(static_cast<double>(obj->vec3.y));
                        if (m == "z") return Value::Float(static_cast<double>(obj->vec3.z));
                        return std::nullopt;
                    case ValueType::Vec4:
                        if (m == "x") return Value::Float(static_cast<double>(obj->vec4.x));
                        if (m == "y") return Value::Float(static_cast<double>(obj->vec4.y));
                        if (m == "z") return Value::Float(static_cast<double>(obj->vec4.z));
                        if (m == "w") return Value::Float(static_cast<double>(obj->vec4.w));
                        return std::nullopt;
                    case ValueType::Quat:
                        if (m == "x") return Value::Float(static_cast<double>(obj->quat.x));
                        if (m == "y") return Value::Float(static_cast<double>(obj->quat.y));
                        if (m == "z") return Value::Float(static_cast<double>(obj->quat.z));
                        if (m == "w") return Value::Float(static_cast<double>(obj->quat.w));
                        return std::nullopt;
                    case ValueType::Color:
                        if (m == "r") return Value::Float(static_cast<double>(obj->color.r));
                        if (m == "g") return Value::Float(static_cast<double>(obj->color.g));
                        if (m == "b") return Value::Float(static_cast<double>(obj->color.b));
                        if (m == "a") return Value::Float(static_cast<double>(obj->color.a));
                        return std::nullopt;
                    default: return std::nullopt;
                }
            }
            case ExprKind::Index: {
                if (!options_.foldConstants && !forceFold_) {
                    return std::nullopt;
                }
                if (e.left->kind == ExprKind::Name) {
                    if (const ConstArrayInfo* arr = FindConstArray(e.left->token.text)) {
                        if (arr->invalid) {
                            return std::nullopt;
                        }
                        std::optional<Value> idx = ConstantValue(*e.right);
                        if (!idx || idx->type != ValueType::Int || idx->integer < 0 ||
                            static_cast<size_t>(idx->integer) >= arr->length) {
                            return std::nullopt;
                        }
                        if (arr->recordIndex >= 0) {
                            return Value::Int(static_cast<int64_t>(arr->rowStart + static_cast<size_t>(idx->integer)));
                        }
                        return module_.moduleArrays[arr->arrayIndex].elements[static_cast<size_t>(idx->integer)];
                    }
                }
                return std::nullopt;
            }
            default: return std::nullopt;
        }
    }

    // ---- 식 -----------------------------------------------------------------------------------------------------

    // 식의 값이 든 레지스터를 돌려준다. 지역 변수면 그 레지스터 그대로(명령 없음), 아니면 새 임시에 계산한다.
    // 이것이 레지스터 머신의 이득이다: c = a + b 가 ADD rc ra rb 하나다
    int Operand(const Expr& e) {
        if (IsLocalName(e)) {
            return Resolve(e.token).reg;
        }
        int reg = Allocate(e.token);
        CompileInto(e, reg);
        return reg;
    }

    // Operand 와 같되 값을 as 타입으로 둔다. int 를 float 로 써야 하면 임시에 바꿔 넣는다(정수 상수는 실수 상수로)
    int OperandAs(const Expr& e, Type as) {
        if (!NeedsFloat(e, as)) {
            return Operand(e);
        }
        int reg = Allocate(e.token);
        CompileAs(e, as, reg);
        return reg;
    }

    bool NeedsFloat(const Expr& e, Type as) {
        return as == StaticType::Float && TypeOf(e) == StaticType::Int;
    }

    // NEGI·NEGF·NEGV·NOT 중 무엇인가
    Op UnaryOp(const Expr& e) {
        if (e.token.kind == TokenKind::Bang) {
            return Op::Not;
        }
        Type t = TypeOf(*e.left);
        if (t == StaticType::Vec2 || t == StaticType::Vec3 || t == StaticType::Vec4 || t == StaticType::Quat) {
            return Op::NegV;
        }
        return t == StaticType::Float ? Op::NegF : Op::NegI;
    }

    // target 이 이름 없는 임시 레지스터인가. 그렇다면 식이 계산 도중에 target 을 써도 그것을 읽을 이름이 없다
    bool IsTemporary(int reg) const { return reg >= static_cast<int>(locals_.size()); }

    // 첫 피연산자를 둘 레지스터. target 이 임시면 거기 바로 계산해 레지스터 하나를 아끼고,
    // 지역 변수면 따로 계산한다(x = 1 + x 에서 1 을 x 자리에 먼저 쓰면 오른쪽 x 가 망가진다).
    // as 가 float 이고 값이 int 면 바꿔 넣는다. 지역 변수도 바꿔야 하니 target 이 임시면 거기에 TOFLOAT 로 넣는다
    int FirstOperand(const Expr& e, Type as, int target) {
        if ((!IsLocalName(e) || NeedsFloat(e, as)) && IsTemporary(target)) {
            CompileAs(e, as, target);
            return target;
        }
        return OperandAs(e, as);
    }

    // 식 e 의 값을 레지스터 target 에 남기는 코드를 낸다.
    // target 이 지역 변수면 마지막 명령 하나만 target 에 쓴다. 그래서 x = y + x 처럼 자기를 읽는 식이 안전하다
    void CompileInto(const Expr& e, int target) {
        TypeOf(e);  // 타입 검사. 틀리면 여기서 컴파일 오류다. 아래에서 안쪽 식의 타입을 다시 물어도 기억해 둔 값이다
        if (failed_) {
            return;
        }
        // 상수 식은 계산한 값 하나를 싣는다. 10 * 60 * 60 은 LOADK 36000 하나다
        if (std::optional<Value> constant = ConstantValue(e)) {
            LoadValue(*constant, target, e.token);
            return;
        }
        switch (e.kind) {
            case ExprKind::Int:
            case ExprKind::Float:
            case ExprKind::Seconds:
            case ExprKind::String:
            case ExprKind::True:
            case ExprKind::False:
            case ExprKind::Nil: LOOM_UNREACHABLE("리터럴은 상수 접기에서 처리했어야 한다");
            case ExprKind::Name: {
                if (const FieldContext* field = FindField(e.token.text); field && !IsLocalName(e)) {
                    Emit(EncodeABC(Op::GetF, target, field->index, 0), e.token);
                    return;
                }
                // 속성: 인자 없는 호스트 함수 호출이다. 결과만 target 에 쓰므로 target 이 지역 변수여도 된다
                if (int property = FindProperty(e.token.text); property >= 0 && !IsLocalName(e)) {
                    Emit(EncodeABx(Op::CallHost, target, property), e.token);
                    return;
                }
                int reg = Resolve(e.token).reg;
                if (reg != target) {
                    Emit(EncodeABC(Op::Move, target, reg, 0), e.token);
                }
                return;
            }
            case ExprKind::Unary: {
                int mark = freeRegister_;
                int operand = FirstOperand(*e.left, TypeOf(*e.left), target);
                Emit(EncodeABC(UnaryOp(e), target, operand, 0), e.token);
                Release(mark);
                return;
            }
            case ExprKind::Binary:
                if (IsLogical(e.token.kind)) {
                    CompileLogical(e, target);
                } else {
                    CompileBinary(e, target);
                }
                return;
            case ExprKind::Ternary: CompileTernary(e, target); return;
            case ExprKind::Call: CompileCall(e, target); return;
            case ExprKind::Wait: CompileWaitUntil(e, target); return;
            case ExprKind::Self: Emit(EncodeABC(Op::Self, target, 0, 0), e.token); return;
            case ExprKind::IsState: {
                int index = FindState(e.token.text);
                Emit(EncodeABx(Op::IsState, target, index), e.token);
                if (e.intValue == 0) {
                    Emit(EncodeABC(Op::Not, target, target, 0), e.token);
                }
                return;
            }
            case ExprKind::Construct: {
                if (!ConstructArgCountOk(e)) {
                    return;  // 인자 수 오류는 TypeOf 가 알렸다
                }
                int mark = freeRegister_;
                if (e.token.kind == TokenKind::KwVec2) {
                    int x = FirstOperand(*e.args[0], StaticType::Float, target);
                    int y = OperandAs(*e.args[1], StaticType::Float);
                    Emit(EncodeABC(Op::MakeVec2, target, x, y), e.token);
                    Release(mark);
                    return;
                }
                int count = e.token.kind == TokenKind::KwVec3 ? 3 : 4;
                int base = freeRegister_;
                for (int i = 0; i < count; i++) {
                    Allocate(e.token);
                }
                for (size_t i = 0; i < e.args.size(); i++) {
                    CompileAs(*e.args[i], StaticType::Float, base + static_cast<int>(i));
                }
                if (e.token.kind == TokenKind::KwColor && e.args.size() == 3) {
                    LoadConstant(Value::Float(1.0), base + 3, e.token);
                }
                Op op = Op::MakeVec3;
                switch (e.token.kind) {
                    case TokenKind::KwVec3: op = Op::MakeVec3; break;
                    case TokenKind::KwVec4: op = Op::MakeVec4; break;
                    case TokenKind::KwQuat: op = Op::MakeQuat; break;
                    case TokenKind::KwColor: op = Op::MakeColor; break;
                    default: break;
                }
                Emit(EncodeABC(op, target, base, 0), e.token);
                Release(mark);
                return;
            }
            case ExprKind::Member: {
                if (e.left->kind == ExprKind::Name) {
                    if (const EnumInfo* en = FindEnumVisible(e.left->token.text)) {
                        if (const int64_t* val = en->FindMember(e.token.text)) {
                            Emit(EncodeABx(Op::LoadK, target, Constant(Value::Int(*val), e.token)), e.token);
                        }
                        return;
                    }
                    if (const ConstArrayInfo* arr = FindConstArray(e.left->token.text)) {
                        if (e.token.text == "Length") {
                            Emit(EncodeABx(Op::LoadK, target,
                                           Constant(Value::Int(static_cast<int64_t>(arr->length)), e.token)),
                                 e.token);
                        }
                        return;
                    }
                }
                Type objType = TypeOf(*e.left);
                if (objType.Is(StaticType::Record)) {
                    const RecordInfo& rec = module_.records[objType.index];
                    int fi = rec.FindField(e.token.text);
                    if (fi >= 0 && static_cast<size_t>(fi) < rec.fieldArrayIndices.size()) {
                        CompileInto(*e.left, target);
                        Emit(EncodeABx(Op::LoadElem, target, rec.fieldArrayIndices[fi]), e.token);
                    }
                    return;
                }
                if (objType.Is(StaticType::Object)) {
                    int index = module_.host.IndexOfObjectMember(e.token.text);
                    int mark = freeRegister_;
                    bool reuse = IsTemporary(target) && target == freeRegister_ - 1;
                    int base = reuse ? target : Allocate(e.token);
                    CompileInto(*e.left, base);
                    Emit(EncodeABx(Op::CallHost, base, index), e.token);
                    if (base != target) {
                        Emit(EncodeABC(Op::Move, target, base, 0), e.token);
                    }
                    Release(mark);
                    return;
                }
                int mark = freeRegister_;
                int obj = FirstOperand(*e.left, TypeOf(*e.left), target);
                std::string_view m = e.token.text;
                Op op = Op::GetX;
                if (m == "y" || m == "g") {
                    op = Op::GetY;
                } else if (m == "z" || m == "b") {
                    op = Op::GetZ;
                } else if (m == "w" || m == "a") {
                    op = Op::GetW;
                }
                Emit(EncodeABC(op, target, obj, 0), e.token);
                Release(mark);
                return;
            }
            case ExprKind::Index: {
                const ConstArrayInfo* arr =
                    e.left->kind == ExprKind::Name ? FindConstArray(e.left->token.text) : nullptr;
                if (!arr || arr->invalid) {
                    return;
                }
                CompileInto(*e.right, target);
                if (arr->recordIndex >= 0) {
                    Emit(EncodeABx(Op::CheckBounds, target, static_cast<int>(arr->length)), e.token);
                    if (arr->rowStart > 0) {
                        int mark = freeRegister_;
                        int offset = Allocate(e.token);
                        Emit(EncodeABx(Op::LoadK, offset,
                                       Constant(Value::Int(static_cast<int64_t>(arr->rowStart)), e.token)),
                             e.token);
                        Emit(EncodeABC(Op::AddI, target, target, offset), e.token);
                        Release(mark);
                    }
                    return;
                }
                Emit(EncodeABx(Op::LoadElem, target, arr->arrayIndex), e.token);
                return;
            }
            case ExprKind::RecordInit: return;
        }
    }

    // a && b: a 가 거짓이면 b 를 계산하지 않고 a(false)가 결과다. a || b 는 a 가 참이면 그렇다(짧은 계산).
    //   target = a;  JMPF target → 끝;  target = b;  끝:
    // target 에 두 번 쓰므로(a 를 먼저 쓰고 b 를 나중에) target 이 지역 변수면 안전하지 않다. x = a && x 에서 x 가 먼저 덮인다.
    // 그래서 지역 변수 자리면 임시에 계산한 뒤 MOVE 로 옮긴다
    void CompileLogical(const Expr& e, int target) {
        if (!IsTemporary(target)) {
            int mark = freeRegister_;
            int temp = Allocate(e.token);
            CompileLogical(e, temp);
            Emit(EncodeABC(Op::Move, target, temp, 0), e.token);
            Release(mark);
            return;
        }
        bool isAnd = e.token.kind == TokenKind::AndAnd;
        CompileInto(*e.left, target);
        size_t skip = EmitJump(isAnd ? Op::JmpF : Op::JmpT, target, e.token);
        CompileInto(*e.right, target);
        PatchJump(skip, Here());
    }

    // wait [n] until c. 조건을 틱마다 다시 계산하는 고리다. 새 명령 없이 WAIT 1 로 한 틱씩 쉰다.
    //   [남은 = n]  하나 = 1
    //   처음: 조건이 거짓이면 쉼으로 → JMP 참
    //   쉼:   [남은 <= 0 이면 거짓으로]  WAIT 하나  [남은 -= 1]  JMP 처음
    //   참:   target = true  [JMP 끝   거짓: target = false]  끝:
    // 조건은 들어올 때 한 번, 그 뒤 틱마다 본다. n 틱이 다 지난 틱에도 조건을 먼저 본다. 그래서 조건이 끝내 거짓이면 wait n 과 같은 틱에 풀린다.
    // target 에는 갈래마다 마지막에 한 번만 쓰므로 지역 변수여도 안전하다. 남은 틱 수는 지역 변수여도 임시에 복사해 줄인다
    void CompileWaitUntil(const Expr& e, int target) {
        int mark = freeRegister_;
        int remaining = -1;
        int zero = -1;
        if (e.left) {
            remaining = Allocate(e.token);
            CompileInto(*e.left, remaining);
            zero = Allocate(e.token);
            LoadConstant(Value::Int(0), zero, e.token);
        }
        int one = Allocate(e.token);
        LoadConstant(Value::Int(1), one, e.token);
        size_t start = Here();
        std::optional<size_t> toRest;
        {
            NoSuspend scope(*this, "until");
            toRest = JumpIfFalse(*e.right);
        }
        size_t toTrue = EmitJump(Op::Jmp, 0, e.token);
        PatchJump(toRest, Here());
        std::optional<size_t> toFalse;
        if (e.left) {
            int expired = Allocate(e.token);
            Emit(EncodeABC(Op::LeI, expired, remaining, zero), e.token);
            toFalse = EmitJump(Op::JmpT, expired, e.token);
        }
        Emit(EncodeABC(Op::Wait, one, 0, 0), e.token);
        if (e.left) {
            Emit(EncodeABC(Op::SubI, remaining, remaining, one), e.token);
        }
        EmitJumpBack(start, e.token);
        PatchJump(toTrue, Here());
        LoadValue(Value::Bool(true), target, e.token);
        if (toFalse) {
            size_t toEnd = EmitJump(Op::Jmp, 0, e.token);
            PatchJump(toFalse, Here());
            LoadValue(Value::Bool(false), target, e.token);
            PatchJump(toEnd, Here());
        }
        Release(mark);
    }

    // c ? a : b. 두 갈래가 각자 target 에 마지막으로 한 번만 쓰므로 target 이 지역 변수여도 안전하다.
    // int 와 float 가 섞이면 결과가 float 라서 int 쪽을 바꿔 넣는다
    void CompileTernary(const Expr& e, int target) {
        Type type = TypeOf(e);
        std::optional<size_t> skipThen = JumpIfFalse(*e.left);
        CompileAs(*e.right, type, target);
        size_t skipElse = EmitJump(Op::Jmp, 0, e.token);
        PatchJump(skipThen, Here());
        CompileAs(*e.third, type, target);
        PatchJump(skipElse, Here());
    }

    void CompileBinary(const Expr& e, int target) {
        // 피연산자 타입으로 명령을 고른다(ADDI 인가 ADDF 인가). 섞이면 int 쪽을 바꿔 넣는다
        TypedBinary binary = SelectBinary(e.token.kind, TypeOf(*e.left), TypeOf(*e.right));
        // 두 피연산자를 각자 레지스터에 둔다(지역 변수면 그 자리 그대로). 계산 순서는 늘 왼쪽 먼저다
        int mark = freeRegister_;
        int left = FirstOperand(*e.left, binary.leftAs, target);
        int right = OperandAs(*e.right, binary.rightAs);
        if (binary.swap) {
            Emit(EncodeABC(binary.op, target, right, left), e.token);
        } else {
            Emit(EncodeABC(binary.op, target, left, right), e.token);
        }
        Release(mark);
    }
};

}  // namespace

// 상속을 펼친 스크립트의 멤버. 조상부터 차례로 겹쳐 쌓는다
struct MergedScript {
    std::vector<const Stmt*> members;
    std::vector<char> initial;  // members 와 짝. initial 상태인가
};

// 같은 자리를 차지하는 멤버인가. 필드·함수·상태는 이름, 스크립트 바로 아래의 핸들러는 종류(와 on 의 이벤트 이름)로 본다
static bool SameSlot(const Stmt& a, const Stmt& b) {
    if (a.kind != b.kind) {
        return false;
    }
    switch (a.kind) {
        case StmtKind::Var:
        case StmtKind::Function:
        case StmtKind::State: return a.name.text == b.name.text;
        case StmtKind::Handler:
            return a.token.kind == b.token.kind && (a.token.kind != TokenKind::KwOn || a.name.text == b.name.text);
        default: return false;
    }
}

static bool SameTypeToken(const Token& a, const Token& b) {
    if (a.kind != b.kind) {
        return false;
    }
    return a.kind != TokenKind::Identifier || a.text == b.text;
}

static bool SameSignature(const Stmt& a, const Stmt& b) {
    if (!SameTypeToken(a.token, b.token) || a.params.size() != b.params.size()) {
        return false;
    }
    for (size_t i = 0; i < a.params.size(); i++) {
        if (!SameTypeToken(a.params[i].type, b.params[i].type)) {
            return false;
        }
    }
    return true;
}

// 상속 사슬을 뿌리부터 펼친다. 조상의 필드·함수·상태·핸들러를 같은 자리의 자손 것이 덮어쓴다(자리 순서는 조상의 것).
// 필드는 타입이, 함수는 인자·반환 타입이 같아야 한다. 어느 층이 initial 상태를 적으면 그 층의 것이 처음 상태다.
// 같은 층 안에서 겹친 것은 덮어쓰지 않고 그대로 두어 CollectScript 가 중복 오류를 낸다
static std::optional<MergedScript> MergeScript(ModuleContext& context, const Stmt& decl,
                                               std::span<const Stmt* const> scripts) {
    std::vector<const Stmt*> chain{&decl};
    while (!chain.back()->base.text.empty()) {
        const Token& baseName = chain.back()->base;
        const Stmt* base = nullptr;
        for (const Stmt* s : scripts) {
            if (s->name.text == baseName.text) {
                base = s;
                break;
            }
        }
        if (!base) {
            context.AddError(baseName, std::format("없는 스크립트다: {}", baseName.text));
            return std::nullopt;
        }
        if (std::find(chain.begin(), chain.end(), base) != chain.end()) {
            std::string path;
            for (const Stmt* s : chain) {
                path += std::format("{} → ", s->name.text);
            }
            context.AddError(decl.base, std::format("상속이 돈다: {}{}", path, base->name.text));
            return std::nullopt;
        }
        chain.push_back(base);
    }
    std::reverse(chain.begin(), chain.end());

    MergedScript merged;
    std::vector<size_t> layerOf;
    for (size_t layer = 0; layer < chain.size(); layer++) {
        bool declaresInitial = false;
        for (const StmtPtr& member : chain[layer]->body) {
            declaresInitial |= member->kind == StmtKind::State && member->token.kind == TokenKind::KwInitial;
        }
        if (declaresInitial) {
            std::fill(merged.initial.begin(), merged.initial.end(), char{0});
        }
        for (const StmtPtr& member : chain[layer]->body) {
            char initial = member->kind == StmtKind::State && member->token.kind == TokenKind::KwInitial ? 1 : 0;
            size_t slot = merged.members.size();
            for (size_t i = 0; i < merged.members.size(); i++) {
                if (layerOf[i] < layer && SameSlot(*merged.members[i], *member)) {
                    slot = i;
                    break;
                }
            }
            if (slot == merged.members.size()) {
                merged.members.push_back(member.get());
                merged.initial.push_back(initial);
                layerOf.push_back(layer);
                continue;
            }
            const Stmt& inherited = *merged.members[slot];
            if (member->kind == StmtKind::Var && !SameTypeToken(inherited.token, member->token)) {
                context.AddError(member->name, std::format("필드 {} 의 타입이 상속한 것과 다르다", member->name.text));
                continue;
            }
            if (member->kind == StmtKind::Function && !SameSignature(inherited, *member)) {
                context.AddError(member->name,
                                 std::format("함수 {} 의 인자·반환 타입이 상속한 것과 다르다", member->name.text));
                continue;
            }
            merged.members[slot] = member.get();
            layerOf[slot] = layer;
            if (declaresInitial) {
                merged.initial[slot] = initial;
            }
        }
    }
    return merged;
}

// 스크립트 하나의 이름·필드·상태를 모은다. 이름이 겹치면 오류다
static void CollectScript(ModuleContext& context, const Stmt& decl, std::span<const Stmt* const> scripts) {
    auto taken = [&](std::string_view name) {
        for (const FunctionInfo& fn : context.functions) {
            if (fn.name == name && fn.script < 0) {
                return true;
            }
        }
        for (const ConstInfo& c : context.constants) {
            if (c.name == name) {
                return true;
            }
        }
        for (const ConstArrayInfo& a : context.arrays) {
            if (a.name == name) {
                return true;
            }
        }
        for (const RecordInfo& r : context.records) {
            if (r.name == name) {
                return true;
            }
        }
        return context.host.Find(name) != nullptr;
    };
    auto error = [&](const Token& at, std::string message) {
        context.AddError(at, std::move(message));
    };
    for (const ScriptContext& other : context.scripts) {
        if (other.name == decl.name.text) {
            error(decl.name, std::format("이미 있는 이름이다: {}", decl.name.text));
            return;
        }
    }
    if (taken(decl.name.text)) {
        error(decl.name, std::format("이미 있는 이름이다: {}", decl.name.text));
        return;
    }
    std::optional<MergedScript> merged = MergeScript(context, decl, scripts);
    if (!merged) {
        return;
    }
    ScriptContext script{decl.name.text, static_cast<int>(context.scripts.size()), &decl, {}, {}};
    // 필드와 함수는 이름 공간 하나를 쓴다. 맨 바깥 함수·호스트 함수와도 겹칠 수 없다(가리기 금지)
    std::vector<std::string_view> names;
    auto duplicateName = [&](std::string_view name) {
        bool duplicate = taken(name) || std::find(names.begin(), names.end(), name) != names.end();
        names.push_back(name);
        return duplicate;
    };
    for (size_t m = 0; m < merged->members.size(); m++) {
        const Stmt* member = merged->members[m];
        const Token& name = member->name;
        if (member->kind == StmtKind::Function) {
            if (duplicateName(name.text)) {
                error(name, std::format("이미 있는 이름이다: {}", name.text));
                continue;
            }
            Compiler tc(context, nullptr);
            std::vector<Type> params;
            for (const Param& param : member->params) {
                tc.ClearFailed();
                params.push_back(tc.ResolveType(param.type));
            }
            tc.ClearFailed();
            Type retType = tc.ResolveType(member->token, true);
            context.functions.push_back({name.text, static_cast<int>(context.functions.size()) + 1, std::move(params),
                                         retType, member->token.kind == TokenKind::KwVoid,
                                         member, script.index});
        } else if (member->kind == StmtKind::Var) {
            if (duplicateName(name.text)) {
                error(name, std::format("이미 있는 이름이다: {}", name.text));
            } else if (member->token.kind == TokenKind::KwVar) {
                error(member->token, "필드에는 var 를 쓸 수 없다. 타입을 적는다");
            } else if (script.fields.size() >= kMaxRegisters) {
                error(name, "필드가 너무 많다(256개를 넘는다)");
            } else {
                Compiler tc(context, nullptr);
                Type fieldType = tc.ResolveType(member->token);
                if (fieldType.Is(StaticType::Record) && !member->value) {
                    error(name, std::format("{} 변수는 초기값이 있어야 한다", tc.TypeName(fieldType)));
                }
                script.fields.push_back({name.text, static_cast<int>(script.fields.size()), fieldType, member});
            }
        } else if (member->kind == StmtKind::Const) {
            if (duplicateName(name.text)) {
                error(name, std::format("이미 있는 이름이다: {}", name.text));
            } else {
                Type constType;
                Value val = Compiler(context, nullptr).EvalConst(*member, &script, &constType);
                script.constants.push_back({name.text, constType, val, 0});
            }
        } else if (member->kind == StmtKind::ConstArray) {
            if (duplicateName(name.text)) {
                error(name, std::format("이미 있는 이름이다: {}", name.text));
            } else {
                script.arrays.push_back(Compiler(context, nullptr).EvalConstArray(*member, 0, &script));
            }
        } else if (member->kind == StmtKind::Signal) {
            if (duplicateName(name.text)) {
                error(name, std::format("이미 있는 이름이다: {}", name.text));
            } else if (script.signals.size() > 0xFFFF) {
                error(name, "시그널이 너무 많다");
            } else {
                script.signals.push_back(name.text);
            }
        } else if (member->kind == StmtKind::Handler) {
            script.handlers.push_back(member);
        } else if (member->kind == StmtKind::State) {
            bool duplicate = false;
            for (const Stmt* state : script.states) {
                duplicate |= state->name.text == name.text;
            }
            if (duplicate) {
                error(name, std::format("이미 있는 상태다: {}", name.text));
            } else {
                script.states.push_back(member);
                script.stateInitial.push_back(merged->initial[m]);
            }
        }
    }
    context.scripts.push_back(std::move(script));
}

// on 핸들러의 이벤트 번호. 처음 나온 이벤트면 이벤트 표에 더한다. 인자가 앞서 나온 같은 이벤트와 다르면 오류이고 -1
template <typename ErrorFn>
int EventIndex(ScriptInfo& info, const Stmt& handler, ErrorFn& error) {
    std::vector<ValueType> params;
    for (const Param& param : handler.params) {
        params.push_back(param.type.kind == TokenKind::Identifier ? ValueType::Int
                                                                  : ToValueType(DeclaredType(param.type.kind)));
    }
    for (size_t i = 0; i < info.events.size(); i++) {
        if (info.events[i].name == handler.name.text) {
            if (info.events[i].params != params) {
                error(handler.name, std::format("이벤트 {} 의 인자가 다른 상태의 것과 다르다", handler.name.text));
                return -1;
            }
            return static_cast<int>(i);
        }
    }
    info.events.push_back({std::string(handler.name.text), std::move(params)});
    return static_cast<int>(info.events.size() - 1);
}

// 스크립트마다 필드 초기값을 계산하고 핸들러를 컴파일해 Module::scripts 에 넣는다
static void CompileScripts(ModuleContext& context, Module& module) {
    auto error = [&](const Token& at, std::string message) {
        context.AddError(at, std::move(message));
    };
    for (const ScriptContext& script : context.scripts) {
        ScriptInfo info;
        info.name = std::string(script.name);
        for (std::string_view signal : script.signals) {
            info.signals.push_back(std::string(signal));
        }
        for (const FieldContext& field : script.fields) {
            Value initial = Compiler(context, nullptr).FieldInitial(script, field);
            info.fields.push_back({std::string(field.name), ToValueType(field.type), initial});
        }
        // 핸들러 하나를 컴파일해 그 상태(state 가 nullptr 이면 모든 상태에 붙는 칸)의 자리에 넣는다
        auto addHandler = [&](StateInfo& slots, const Stmt* state, const Stmt& handler) {
            TokenKind kind = handler.token.kind;
            if (kind == TokenKind::KwOn) {
                int event = EventIndex(info, handler, error);
                if (event < 0) {
                    return;
                }
                slots.on.resize(info.events.size(), -1);
                if (slots.on[event] >= 0) {
                    error(handler.token, std::format("이미 있는 핸들러다: on {}", handler.name.text));
                    return;
                }
                slots.on[event] = context.AddProto(Compiler(context, nullptr).CompileHandler(script, state, handler));
                return;
            }
            int& slot = kind == TokenKind::KwEnter  ? slots.enter
                        : kind == TokenKind::KwExit ? slots.exit
                                                    : slots.update;
            if (slot >= 0) {
                error(handler.token, std::format("이미 있는 핸들러다: {}", handler.token.text));
                return;
            }
            slot = context.AddProto(Compiler(context, nullptr).CompileHandler(script, state, handler));
        };
        // 모든 상태에 붙는 핸들러를 먼저 컴파일한다
        for (const Stmt* handler : script.handlers) {
            addHandler(info.any, nullptr, *handler);
        }
        // ignore 는 이벤트 표가 다 모인 뒤에 푼다. 뒤 상태에서 처음 나온 이벤트도 막을 수 있게
        std::vector<std::pair<size_t, const Token*>> ignores;
        for (size_t i = 0; i < script.states.size(); i++) {
            const Stmt* state = script.states[i];
            StateInfo stateInfo{std::string(state->name.text)};
            if (script.stateInitial[i]) {
                if (info.initial >= 0) {
                    error(state->token, "initial 상태가 둘 이상이다");
                }
                info.initial = static_cast<int>(info.states.size());
            }
            for (const StmtPtr& handler : state->body) {
                if (handler->kind == StmtKind::Ignore) {
                    for (const Token& name : handler->names) {
                        ignores.emplace_back(info.states.size(), &name);
                    }
                    continue;
                }
                addHandler(stateInfo, state, *handler);
            }
            info.states.push_back(std::move(stateInfo));
        }
        // 이벤트 표가 다 모인 뒤 상태마다 길이를 맞춘다(뒤 상태에서 처음 나온 이벤트는 앞 상태에서 -1)
        for (StateInfo& state : info.states) {
            state.on.resize(info.events.size(), -1);
        }
        info.any.on.resize(info.events.size(), -1);
        for (const auto& [stateIndex, name] : ignores) {
            int event = -1;
            for (size_t e = 0; e < info.events.size(); e++) {
                if (info.events[e].name == name->text) {
                    event = static_cast<int>(e);
                }
            }
            if (event < 0) {
                error(*name, std::format("받지 않는 이벤트는 무시할 수 없다: {}", name->text));
                continue;
            }
            int& slot = info.states[stateIndex].on[event];
            if (slot == kIgnoredHandler) {
                error(*name, std::format("이미 무시한 이벤트다: {}", name->text));
            } else if (slot >= 0) {
                error(*name, std::format("on {} 핸들러가 있는 상태에서는 {} 를 무시할 수 없다", name->text, name->text));
            } else {
                slot = kIgnoredHandler;
            }
        }
        if (!info.states.empty() && info.initial < 0) {
            error(script.decl->name, std::format("initial 상태가 없다: {}", script.name));
        }
        module.scripts.push_back(std::move(info));
    }
}

namespace {

CompileResult CompileProgramWithFiles(const std::vector<StmtPtr>& program, std::vector<std::string> files,
                                      StringPool& strings, const Host& host, const CompileOptions& options) {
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

    // 1단계: 전역 enum, record 를 먼저 모은다 (함수의 인자·반환 타입에서 쓸 수 있다)
    for (const StmtPtr& stmt : program) {
        if (stmt->kind != StmtKind::Enum && stmt->kind != StmtKind::Record) {
            continue;
        }
        const Token& name = stmt->name;
        bool duplicate = host.Find(name.text) != nullptr;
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
        bool duplicate = false;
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
            params.push_back(tc.ResolveType(param.type));
        }
        bool isVoid = stmt->token.kind == TokenKind::KwVoid;
        tc.ClearFailed();
        Type retType = tc.ResolveType(stmt->token, true);
        context.functions.push_back({name.text, static_cast<int>(context.functions.size()) + 1, std::move(params),
                                     retType, isVoid, stmt.get()});
    }

    // 전역 상수, 상수 배열을 선언 순서대로 모은다. 스크립트와 함수에서 바로 쓸 수 있다
    for (const StmtPtr& stmt : program) {
        if (stmt->kind != StmtKind::Const && stmt->kind != StmtKind::ConstArray) {
            continue;
        }
        const Token& name = stmt->name;
        bool duplicate = host.Find(name.text) != nullptr;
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
    return CompileProgramWithFiles(program, {}, strings, host, options);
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
    return CompileProgramWithFiles(combined, std::move(files), strings, host, options);
}

}  // namespace loom
