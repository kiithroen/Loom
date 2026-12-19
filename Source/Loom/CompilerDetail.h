#pragma once

#include <deque>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "Loom/Ast.h"
#include "Loom/Builtins.h"
#include "Loom/Compiler.h"

// Compiler*.cpp 가 같이 쓰는 컴파일러 내부 타입·헬퍼와 Compiler 클래스 선언이다. 공개 진입점은 Loom/Compiler.h·CompilerInternal.h 다.
// Compiler 의 멤버 함수는 역할별 .cpp 에 나눠 정의하고('정의:' 주석이 파일을 가리킨다), 함수마다의 설명은 정의 옆에 둔다
namespace loom::detail {

// 식의 컴파일 타임 타입. 모든 식은 컴파일 타임에 타입이 정해진다(정적 타입).
// Any 는 식의 타입이 아니라 호스트 함수의 인자 자리에만 있다. 아무 값이나 받는다는 뜻이다(print, Log).
// Array 는 상수 배열을 가리키는 읽기 전용 표 참조(int[], Wave[])다. 런타임 값은 Module::arrays 의 번호(int)다
enum class StaticType { Nil, Bool, Int, Float, String, Object, Vec2, Vec3, Vec4, Quat, Color, Enum, Record, Array, Any };

struct Type {
    StaticType kind = StaticType::Nil;
    int index = -1;                          // Enum·Record 면 그 번호. Array 면 요소의 번호
    StaticType element = StaticType::Nil;    // Array 의 요소 종류. 그 밖에는 Nil

    constexpr Type() = default;
    constexpr Type(StaticType k, int idx = -1, StaticType elem = StaticType::Nil) : kind(k), index(idx), element(elem) {}

    bool operator==(const Type& o) const { return kind == o.kind && index == o.index && element == o.element; }
    bool operator!=(const Type& o) const { return !(*this == o); }
    bool Is(StaticType k) const { return kind == k; }
};

// 요소 타입 element 의 표 참조 타입. 표 안에 표는 없다(상수 배열은 1차원이다)
inline Type ArrayOf(Type element) { return {StaticType::Array, element.index, element.kind}; }

// 표 참조 타입의 요소 타입
inline Type ElementOf(Type array) { return {array.element, array.index}; }

inline const char* StaticTypeName(StaticType type) {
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
        case StaticType::Array: return "표";
        case StaticType::Any: return "아무 값";
    }
    return "?";
}

// 타입 키워드 → 선언한 타입. void 는 Nil(돌려주는 값이 없다)
inline Type DeclaredType(TokenKind keyword) {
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
inline Type FromHostType(HostType type) {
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

// 호스트 enum 이름 → 컴파일 타임 enum 타입. 호스트 enum 은 ModuleContext::enums 의 맨 앞에 Host::Enums() 순서로 들어가므로
// (CompileProgramWithFiles) 호스트의 번호가 곧 enum 번호다
inline Type HostEnumType(const Host& host, std::string_view name) { return {StaticType::Enum, host.IndexOfEnum(name)}; }

// 호스트 함수의 i 번 인자(params 의 자리)의 타입. enum 타입을 적은 자리(HostFunction::paramEnums)는 그 호스트 enum 이다
inline Type HostParamType(const Host& host, const HostFunction& fn, size_t i) {
    if (i < fn.paramEnums.size() && !fn.paramEnums[i].empty()) {
        return HostEnumType(host, fn.paramEnums[i]);
    }
    return FromHostType(fn.params[i]);
}

// 호스트 함수의 반환 타입. 값을 돌려주는 함수에만 부른다. enum 타입을 적었으면(returnEnum) 그 호스트 enum 이다
inline Type HostReturnType(const Host& host, const HostFunction& fn) {
    return fn.returnEnum.empty() ? FromHostType(*fn.returns) : HostEnumType(host, fn.returnEnum);
}

inline bool IsNumber(Type type) {
    return type.kind == StaticType::Int || type.kind == StaticType::Float || type.kind == StaticType::Enum;
}

inline bool IsIntLike(Type type) { return type.kind == StaticType::Int || type.kind == StaticType::Enum; }

inline bool IsVectorLike(Type type) {
    return type.kind == StaticType::Vec2 || type.kind == StaticType::Vec3 || type.kind == StaticType::Vec4 ||
           type.kind == StaticType::Color;
}

inline ValueType ToValueType(Type type) {
    switch (type.kind) {
        case StaticType::Bool: return ValueType::Bool;
        case StaticType::Int:
        case StaticType::Enum:
        case StaticType::Record:
        case StaticType::Array: return ValueType::Int;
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
// 같은 타입이거나, enum -> int, int/enum -> float, nil -> object, (레코드·표 제외) -> Any.
// 표는 요소 타입까지 같아야 한다(int[] 를 float[] 자리에 넣지 않는다. 요소를 바꿔 줄 곳이 없다)
inline bool Assignable(Type from, Type to) {
    if (from == to) return true;
    if (to.kind == StaticType::Any) return from.kind != StaticType::Record && from.kind != StaticType::Array;
    if (to.kind == StaticType::Int && from.kind == StaticType::Enum) return true;
    if (to.kind == StaticType::Float && (from.kind == StaticType::Int || from.kind == StaticType::Enum)) return true;
    if (to.kind == StaticType::Object && from.kind == StaticType::Nil) return true;
    return false;
}

inline bool IsLogical(TokenKind kind) { return kind == TokenKind::AndAnd || kind == TokenKind::OrOr; }

inline bool IsComparison(TokenKind kind) {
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
inline TokenKind CompoundBase(TokenKind kind) {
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
inline std::optional<BinaryOp> BinaryOperator(TokenKind kind) {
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
inline TypedBinary SelectBinary(TokenKind kind, Type left, Type right) {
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
inline Value ConvertConstant(const Value& value, Type as) {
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
    int script = -1;                 // 스크립트 안의 함수면 그 스크립트(ModuleContext::scripts 의 번호). 그 스크립트 안에서만 보인다. 상속한 함수는 자손마다 하나씩 있다
    std::string_view shortName{};    // 네임스페이스 없는 원래 이름
    std::string_view ns{};           // 소속 네임스페이스(전역이면 비어 있다)
    int declFile = -1;               // 선언된 파일 인덱스
    int declLine = 0;                // 선언된 줄 번호
    bool isPrivate = false;          // private. 맨 바깥 함수면 파일 비공개, 스크립트 함수면 선언한 스크립트(owner)의 코드에서만 보이고 name 이 내부 이름이다
    std::string_view owner{};        // 스크립트 함수면 선언한 스크립트(ModuleContext::MemberOwner). 이 함수 본문이 보는 private 멤버를 정한다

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
    std::string_view name;  // private 필드는 내부 이름(PrivateMemberName)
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
    std::string_view shortName{};
    std::string_view ns{};
    int declFile = -1;
    int declLine = 0;
    bool isPrivate = false;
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
    std::string_view shortName{};
    std::string_view ns{};
    int declFile = -1;
    int declLine = 0;
    bool isPrivate = false;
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
    std::string_view shortName{};
    std::string_view ns{};
    int declFile = -1;
    int declLine = 0;
    bool isPrivate = false;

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
    std::string_view shortName{};
    std::string_view ns{};
    int declFile = -1;
    int declLine = 0;
    bool isPrivate = false;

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
    std::vector<std::string_view> signals;  // private 시그널은 내부 이름
    std::vector<const Stmt*> handlers;  // 스크립트 바로 아래의 update·on 핸들러(모든 상태에 붙는다)
    std::string_view shortName{};
    std::string_view ns{};
    int declFile = -1;
    int declLine = 0;
    bool isPrivate = false;
    // 상속을 펼친 private 멤버(필드·함수·상수·상수 배열·시그널) 모두의 (선언한 스크립트, 소스 이름). 멤버를 모으기 전에 채운다
    std::vector<std::pair<std::string_view, std::string_view>> privateMembers;
};

// 모은 스크립트 선언 하나. 모든 스크립트를 먼저 모아 두므로 조상을 선언 순서와 상관없이 찾는다
struct ScriptEntry {
    const Stmt* decl = nullptr;
    std::string_view shortName{};
    std::string_view ns{};
    int declFile = -1;
    int declLine = 0;
    bool isPrivate = false;
    std::string_view owner{};  // 멤버를 선언한 스크립트로서의 이름(표시 이름, 네임스페이스 스크립트는 "Ns.이름"). private 멤버 내부 이름의 열쇠다
};

// 스크립트 멤버 이름 memberName 이 owner 가 선언한 private 멤버 name 의 내부 이름인가
inline bool IsPrivateMemberOf(std::string_view memberName, std::string_view owner, std::string_view name) {
    const size_t p = kPrivateSymbolPrefix.size();
    return !owner.empty() && memberName.size() == p + owner.size() + 1 + name.size() &&
           memberName.starts_with(kPrivateSymbolPrefix) && memberName.substr(p, owner.size()) == owner &&
           memberName[p + owner.size()] == '#' && memberName.ends_with(name);
}

// owner 가 script 에 name 이라는 private 멤버를 종류와 상관없이 선언했나. 그러면 owner 의 코드에서 name 은 그 멤버뿐이고,
// 자손이 선언한 같은 이름의 공용 멤버는 종류가 달라도 보이지 않는다(멤버 종류마다 따로 찾는 곳이 그 공용 멤버를 집지 않게)
inline bool DeclaresPrivateMember(const ScriptContext& script, std::string_view owner, std::string_view name) {
    if (owner.empty()) {
        return false;
    }
    for (const auto& [declarer, member] : script.privateMembers) {
        if (declarer == owner && member == name) {
            return true;
        }
    }
    return false;
}

// script 의 멤버 목록 members(필드·상수·상수 배열·시그널)에서 owner 가 선언한 코드가 name 으로 부르는 것의 번호. 없으면 -1.
// owner 의 private 멤버가 먼저고, owner 가 그 이름의 private 멤버를 다른 종류로 두지 않았을 때만 공용 멤버다.
// 다른 스크립트(조상·자손)의 private 멤버는 보이지 않는다
template <typename Members, typename NameOf>
int VisibleMemberIndex(const ScriptContext& script, const Members& members, std::string_view owner,
                       std::string_view name, NameOf nameOf) {
    if (!owner.empty()) {
        for (size_t i = 0; i < members.size(); i++) {
            if (IsPrivateMemberOf(nameOf(members[i]), owner, name)) {
                return static_cast<int>(i);
            }
        }
        if (DeclaresPrivateMember(script, owner, name)) {
            return -1;
        }
    }
    for (size_t i = 0; i < members.size(); i++) {
        if (nameOf(members[i]) == name) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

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
    std::vector<int> fileLayers;
    std::vector<std::string> fileNamespaces;
    std::string defaultNamespace;
    std::vector<std::string> namespaces;
    std::deque<std::string> ownedNames;
    // 스크립트 바로 아래 멤버 → 그것을 선언한 스크립트(ScriptEntry::owner). 상속을 펼쳐도 멤버 코드가 보는 private 멤버와
    // private 멤버의 내부 이름을 정한다. 찾기만 하고 순회하지 않는다
    std::unordered_map<const Stmt*, std::string_view> memberOwners;

    std::string_view InternName(std::string s) {
        ownedNames.push_back(std::move(s));
        return ownedNames.back();
    }

    std::string_view MemberOwner(const Stmt* member) const {
        auto it = memberOwners.find(member);
        return it == memberOwners.end() ? std::string_view{} : it->second;
    }

    // 스크립트 멤버의 모듈 안 이름. private 면 선언한 스크립트를 붙인 내부 이름이다
    std::string_view MemberSymbolName(const Stmt& member) {
        return member.isPrivate ? InternName(PrivateMemberName(MemberOwner(&member), member.name.text)) : member.name.text;
    }

    int FileLayer(int file) const {
        if (file >= 0 && file < static_cast<int>(fileLayers.size())) {
            return fileLayers[file];
        }
        return 0;
    }

    std::string_view FileNamespace(int file) const {
        if (file >= 0 && file < static_cast<int>(fileNamespaces.size())) {
            return fileNamespaces[file];
        }
        return defaultNamespace;
    }

    bool HasNamespace(std::string_view name) const {
        for (const std::string& ns : namespaces) {
            if (ns == name) {
                return true;
            }
        }
        return false;
    }

    std::string_view MakeSymbolName(std::string_view ns, std::string_view shortName, bool isPrivate, int declFile) {
        if (isPrivate) {
            return InternName(std::format("{}{}#{}", kPrivateSymbolPrefix, declFile, shortName));
        }
        if (!ns.empty()) {
            return InternName(std::format("{}.{}", ns, shortName));
        }
        return shortName;
    }

    // 다른 명명된 파일에서 먼저 정의된 심볼과 겹친 경우에만 출처(파일:줄)를 붙인다(단일 파일 골든 출력 보존)
    std::string FormatDuplicateMessage(std::string_view displayName, const Token& at, int prevFile, int prevLine) const {
        if (prevFile >= 0 && prevFile != at.file && prevLine > 0) {
            const std::string prevName = FileName(prevFile);
            if (!prevName.empty()) {
                return std::format("이미 있는 이름이다: {} (먼저 정의: {}:{})", displayName, prevName, prevLine);
            }
        }
        return std::format("이미 있는 이름이다: {}", displayName);
    }

    // 레코드 상수 배열을 표 참조로 쓸 때 만든 행 번호 배열(Module::arrays 의 번호). 같은 배열은 하나만 만든다
    struct RecordArrayRef {
        std::string_view name;
        int recordIndex;
        size_t rowStart;
        size_t length;
        int arrayIndex;
    };
    std::vector<RecordArrayRef> recordArrayRefs;

    // 상수 배열 arr 을 가리키는 표 참조의 값(Module::arrays 의 번호). 스칼라 배열은 그 배열 자체이고,
    // 레코드 배열은 요소가 통합 SoA 의 행 번호인 int 배열을 처음 쓸 때 만든다. 그래서 p[i] 가 레코드 행 참조를 돌려준다.
    // 빈 배열(length == 0)은 선언 이름까지 비교해 서로 다른 빈 배열이 같은 번호를 공유하지 않게 한다
    int ArrayRef(const ConstArrayInfo& arr) {
        if (arr.recordIndex < 0) {
            return arr.arrayIndex;
        }
        for (const RecordArrayRef& ref : recordArrayRefs) {
            if (ref.recordIndex == arr.recordIndex && ref.rowStart == arr.rowStart && ref.length == arr.length &&
                (arr.length > 0 || ref.name == arr.name)) {
                return ref.arrayIndex;
            }
        }
        int idx = static_cast<int>(moduleArrays.size());
        ConstArray rows{std::string(arr.name), ValueType::Int, {}};
        rows.elements.reserve(arr.length);
        for (size_t i = 0; i < arr.length; i++) {
            rows.elements.push_back(Value::Int(static_cast<int64_t>(arr.rowStart + i)));
        }
        moduleArrays.push_back(std::move(rows));
        recordArrayRefs.push_back({arr.name, arr.recordIndex, arr.rowStart, arr.length, idx});
        return idx;
    }

    int FindEnumIndex(std::string_view name, int fromFile = -1, std::string_view qualifier = {}) const {
        if (!qualifier.empty()) {
            for (size_t i = 0; i < enums.size(); i++) {
                if (!enums[i].isPrivate && enums[i].ns == qualifier &&
                    (enums[i].shortName.empty() ? enums[i].name : enums[i].shortName) == name) {
                    return static_cast<int>(i);
                }
            }
            return -1;
        }
        for (size_t i = 0; i < enums.size(); i++) {
            if (enums[i].isPrivate && enums[i].declFile == fromFile &&
                (enums[i].shortName.empty() ? enums[i].name : enums[i].shortName) == name) {
                return static_cast<int>(i);
            }
        }
        const std::string_view curNs = FileNamespace(fromFile);
        if (!curNs.empty()) {
            for (size_t i = 0; i < enums.size(); i++) {
                if (!enums[i].isPrivate && enums[i].ns == curNs &&
                    (enums[i].shortName.empty() ? enums[i].name : enums[i].shortName) == name) {
                    return static_cast<int>(i);
                }
            }
        }
        for (size_t i = 0; i < enums.size(); i++) {
            if (!enums[i].isPrivate && enums[i].ns.empty() &&
                (enums[i].shortName.empty() ? enums[i].name : enums[i].shortName) == name) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    const EnumInfo* FindEnum(std::string_view name, int fromFile = -1, std::string_view qualifier = {}) const {
        int idx = FindEnumIndex(name, fromFile, qualifier);
        return idx >= 0 ? &enums[idx] : nullptr;
    }

    int FindRecordIndex(std::string_view name, int fromFile = -1, std::string_view qualifier = {}) const {
        if (!qualifier.empty()) {
            for (size_t i = 0; i < records.size(); i++) {
                if (!records[i].isPrivate && records[i].ns == qualifier &&
                    (records[i].shortName.empty() ? records[i].name : records[i].shortName) == name) {
                    return static_cast<int>(i);
                }
            }
            return -1;
        }
        for (size_t i = 0; i < records.size(); i++) {
            if (records[i].isPrivate && records[i].declFile == fromFile &&
                (records[i].shortName.empty() ? records[i].name : records[i].shortName) == name) {
                return static_cast<int>(i);
            }
        }
        const std::string_view curNs = FileNamespace(fromFile);
        if (!curNs.empty()) {
            for (size_t i = 0; i < records.size(); i++) {
                if (!records[i].isPrivate && records[i].ns == curNs &&
                    (records[i].shortName.empty() ? records[i].name : records[i].shortName) == name) {
                    return static_cast<int>(i);
                }
            }
        }
        for (size_t i = 0; i < records.size(); i++) {
            if (!records[i].isPrivate && records[i].ns.empty() &&
                (records[i].shortName.empty() ? records[i].name : records[i].shortName) == name) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    const ConstInfo* FindGlobalConst(std::string_view name, int fromFile = -1, std::string_view qualifier = {}) const {
        if (!qualifier.empty()) {
            for (const ConstInfo& c : constants) {
                if (!c.isPrivate && c.ns == qualifier &&
                    (c.shortName.empty() ? c.name : c.shortName) == name) {
                    return &c;
                }
            }
            return nullptr;
        }
        for (const ConstInfo& c : constants) {
            if (c.isPrivate && c.declFile == fromFile &&
                (c.shortName.empty() ? c.name : c.shortName) == name) {
                return &c;
            }
        }
        const std::string_view curNs = FileNamespace(fromFile);
        if (!curNs.empty()) {
            for (const ConstInfo& c : constants) {
                if (!c.isPrivate && c.ns == curNs &&
                    (c.shortName.empty() ? c.name : c.shortName) == name) {
                    return &c;
                }
            }
        }
        for (const ConstInfo& c : constants) {
            if (!c.isPrivate && c.ns.empty() &&
                (c.shortName.empty() ? c.name : c.shortName) == name) {
                return &c;
            }
        }
        return nullptr;
    }

    const ConstArrayInfo* FindGlobalConstArray(std::string_view name, int fromFile = -1, std::string_view qualifier = {}) const {
        if (!qualifier.empty()) {
            for (const ConstArrayInfo& a : arrays) {
                if (!a.isPrivate && a.ns == qualifier &&
                    (a.shortName.empty() ? a.name : a.shortName) == name) {
                    return &a;
                }
            }
            return nullptr;
        }
        for (const ConstArrayInfo& a : arrays) {
            if (a.isPrivate && a.declFile == fromFile &&
                (a.shortName.empty() ? a.name : a.shortName) == name) {
                return &a;
            }
        }
        const std::string_view curNs = FileNamespace(fromFile);
        if (!curNs.empty()) {
            for (const ConstArrayInfo& a : arrays) {
                if (!a.isPrivate && a.ns == curNs &&
                    (a.shortName.empty() ? a.name : a.shortName) == name) {
                    return &a;
                }
            }
        }
        for (const ConstArrayInfo& a : arrays) {
            if (!a.isPrivate && a.ns.empty() &&
                (a.shortName.empty() ? a.name : a.shortName) == name) {
                return &a;
            }
        }
        return nullptr;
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

// name 이라는 함수. 스크립트(script 가 있으면 그 스크립트) 함수 → 같은 파일 private → 같은 네임스페이스 → 전역 순으로 찾는다.
// 스크립트 함수는 owner(부르는 코드를 선언한 스크립트)의 private 함수가 먼저고, 다른 스크립트의 private 함수는 보이지 않는다.
// owner 가 그 이름의 private 멤버를 함수 아닌 종류로 두었으면 같은 이름의 공용 스크립트 함수도 보이지 않는다(DeclaresPrivateMember)
inline const FunctionInfo* LookupFunction(const ModuleContext& context, std::string_view name,
                                          const ScriptContext* script, int fromFile = -1,
                                          std::string_view qualifier = {}, std::string_view owner = {}) {
    if (!qualifier.empty()) {
        for (const FunctionInfo& fn : context.functions) {
            if (fn.script < 0 && !fn.isPrivate && fn.ns == qualifier &&
                (fn.shortName.empty() ? fn.name : fn.shortName) == name) {
                return &fn;
            }
        }
        return nullptr;
    }
    if (script) {
        if (!owner.empty()) {
            for (const FunctionInfo& fn : context.functions) {
                if (fn.script == script->index && fn.isPrivate && fn.owner == owner && fn.shortName == name) {
                    return &fn;
                }
            }
        }
        if (!DeclaresPrivateMember(*script, owner, name)) {
            for (const FunctionInfo& fn : context.functions) {
                if (fn.script == script->index && !fn.isPrivate &&
                    (fn.shortName.empty() ? fn.name : fn.shortName) == name) {
                    return &fn;
                }
            }
        }
    }
    for (const FunctionInfo& fn : context.functions) {
        if (fn.script < 0 && fn.isPrivate && fn.declFile == fromFile &&
            (fn.shortName.empty() ? fn.name : fn.shortName) == name) {
            return &fn;
        }
    }
    const std::string_view curNs = context.FileNamespace(fromFile);
    if (!curNs.empty()) {
        for (const FunctionInfo& fn : context.functions) {
            if (fn.script < 0 && !fn.isPrivate && fn.ns == curNs &&
                (fn.shortName.empty() ? fn.name : fn.shortName) == name) {
                return &fn;
            }
        }
    }
    for (const FunctionInfo& fn : context.functions) {
        if (fn.script < 0 && !fn.isPrivate && fn.ns.empty() &&
            (fn.shortName.empty() ? fn.name : fn.shortName) == name) {
            return &fn;
        }
    }
    return nullptr;
}

// 함수 효과 추론. CompilerScript.cpp 에 정의한다(규칙은 정의 옆 주석).
// EffectPath 는 멈추는(wait 가 거짓이면 go 하는) 까닭까지 가는 길을, InferEffects 는 함수마다 멈출 수 있는지·go 할 수 있는지를 정한다
std::string EffectPath(const FunctionInfo& fn, bool wait);
void InferEffects(ModuleContext& context);

// s 안에서 이 고리를 빠져나가는 break 가 있나. 안쪽 고리의 break 는 그 고리 것이라 세지 않는다
inline bool BreaksOut(const Stmt& s) {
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
inline bool AlwaysReturns(const Stmt& s) {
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
inline bool ConstructArgCountOk(const Expr& e) {
    size_t count = e.args.size();
    switch (e.token.kind) {
        case TokenKind::KwVec2: return count == 2;
        case TokenKind::KwVec3: return count == 3;
        case TokenKind::KwColor: return count == 3 || count == 4;
        default: return count == 4;
    }
}

// switch 의 case 섹션이 fallthrough 없이 끝나는가(break·continue·return·go 등)
inline bool AlwaysExitsSection(const Stmt& s) {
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

    // 정의: Compiler.cpp
    std::unique_ptr<Proto> CompileMain(const std::vector<StmtPtr>& program);
    std::unique_ptr<Proto> CompileHandler(const ScriptContext& script, const Stmt* state, const Stmt& handler);

    void ClearFailed() { failed_ = false; }

    std::string TypeName(Type type) const;
    Type ResolveType(const Token& token, bool allowVoid = false, bool array = false, const Token& qualifier = {});
    void SetCurrentFile(int file) { currentFile_ = file; }
    void SetMemberOwner(std::string_view owner) { memberOwner_ = owner; }

    // 정의: CompilerConst.cpp
    Value FieldInitial(const ScriptContext& script, const FieldContext& field);
    Value EvalConst(const Stmt& decl, const ScriptContext* script = nullptr, Type* outType = nullptr);
    EnumInfo EvalEnum(const Stmt& decl);
    RecordInfo EvalRecord(const Stmt& decl);
    std::vector<Value> EvalRecordInitRow(const RecordInfo& rec, const Expr& init);
    ConstArrayInfo EvalConstArray(const Stmt& decl, int depth, const ScriptContext* script = nullptr);

    // 정의: Compiler.cpp
    std::unique_ptr<Proto> CompileFunction();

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
    int currentFile_ = -1;                // 지금 컴파일하는 선언/문장의 파일 인덱스(private·namespace 조회용)
    const ScriptContext* script_ = nullptr;  // 핸들러(와 그 트랙 블록)를 컴파일할 때 그 스크립트. 필드와 상태를 찾는다
    // 지금 컴파일하는 코드를 선언한 스크립트(ModuleContext::MemberOwner). 조상의 코드는 자손마다 다시 컴파일해도 조상의 private 멤버를 본다
    std::string_view memberOwner_;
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

    // 정의: CompilerStmt.cpp
    void CompileStatements(const std::vector<StmtPtr>& statements, const Token& end, bool skipDecls, bool skipTopConst = false);
    void EmitUndefer(int count, const Token& at);
    void CompileBody(const std::vector<StmtPtr>& statements, const Token& end, bool isMain = false);

    // 정의: CompilerConst.cpp
    Value DefaultConstant(Type type);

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

    // 정의: Compiler.cpp
    void Fail(const Token& at, std::string message);

    // ---- 레지스터 ----------------------------------------------------------------------------------------------

    int Allocate(const Token& at);

    void Release(int mark) { freeRegister_ = mark; }

    // ---- 상수와 명령 -------------------------------------------------------------------------------------------

    static bool SameConstant(const Value& a, const Value& b);
    int Constant(const Value& value, const Token& at);
    void Emit(Instruction instruction, const Token& at);
    void LoadConstant(const Value& value, int target, const Token& at);
    void LoadValue(const Value& value, int target, const Token& at);

    // ---- 점프 ---------------------------------------------------------------------------------------------------

    // 다음에 낼 명령의 번호
    size_t Here() const { return proto_->code.size(); }

    size_t EmitJump(Op op, int reg, const Token& at);
    void PatchJump(size_t jump, size_t target);

    // 이미 지나온 곳으로 돌아가는 점프(고리의 끝)
    void EmitJumpBack(size_t target, const Token& at) { PatchJump(EmitJump(Op::Jmp, 0, at), target); }

    // ---- 이름 ---------------------------------------------------------------------------------------------------

    const Local* FindLocal(std::string_view name) const;
    const FieldContext* FindField(std::string_view name) const;
    const ConstInfo* FindConst(std::string_view name) const;
    const ConstArrayInfo* FindConstArray(std::string_view name) const;
    const EnumInfo* FindEnumVisible(std::string_view name) const;
    bool IsVisibleNamespace(std::string_view name) const;

    // 지역 변수 이름인 식인가. 지역 변수는 레지스터에 있어 명령 없이 바로 피연산자가 된다(필드는 GETF 로 꺼내야 한다)
    bool IsLocalName(const Expr& e) const { return e.kind == ExprKind::Name && FindLocal(e.token.text); }

    const Local& Resolve(const Token& name);

    // 대입·증감의 대상: 지역 변수 또는 필드. 트랙 블록이 받은 바깥 변수에는 쓸 수 없다
    struct Place {
        const Local* local;
        const FieldContext* field;
        Type type;
    };
    Place Writable(const Token& name);
    void CheckNewName(const Token& name);
    std::optional<Callee> FindCallee(std::string_view name) const;
    const FunctionInfo* FindFunction(std::string_view name) const;
    int FindProperty(std::string_view name) const;

    bool IsVariable(std::string_view name) const { return FindLocal(name) || FindField(name); }

    // ---- 문장 ---------------------------------------------------------------------------------------------------

    // 정의: CompilerStmt.cpp
    void Statement(const Stmt& s);
    void StatementBody(const Stmt& s);
    void ShareConsts(Compiler& body) const;
    void EndScope();
    void ConstStatement(const Stmt& s);
    void ConstArrayStatement(const Stmt& s);
    void BlockStatement(const Stmt& s);
    void ScopedStatement(const Stmt& s);

    // ---- 조건과 제어문 -------------------------------------------------------------------------------------------

    void CheckCondition(const Expr& condition, const Token& at);
    std::optional<size_t> JumpIfFalse(const Expr& condition);
    void PatchJump(const std::optional<size_t>& jump, size_t target);
    void IfStatement(const Stmt& s);
    void WhileStatement(const Stmt& s);
    void ForStatement(const Stmt& s);
    void FinishLoop(const std::optional<size_t>& exit, size_t continueTarget);
    void EmitLeave(const Loop& loop, const Token& at);
    void JumpStatement(const Stmt& s);
    void SwitchStatement(const Stmt& s);
    void WatchStatement(const Stmt& s);
    std::unique_ptr<Proto> CompileCondition(const Stmt& s, const std::vector<Local>& outer);
    void DeferStatement(const Stmt& s, bool inBlockList);
    std::unique_ptr<Proto> CompileDefer(const Stmt& s, const std::vector<Local>& outer);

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

    void TrackStatement(const Stmt& s);
    std::unique_ptr<Proto> CompileTrack(const Stmt& s, const std::vector<Local>& outer);
    void EmitStatement(const Stmt& s);
    int FindSignal(std::string_view name) const;
    int FindState(std::string_view name) const;
    void GoStatement(const Stmt& s);
    void WaitStatement(const Stmt& s);
    void VarStatement(const Stmt& s);
    void DefaultValue(const Local& local, const Token& at);
    void AssignStatement(const Stmt& s);
    int LoadField(const FieldContext& field, const Token& at);
    void IncrementStatement(const Stmt& s);
    void ReturnStatement(const Stmt& s);
    void EmitReturnNil(const Token& at);
    int ReturnValue(const Expr& value);
    void ExprStatement(const Stmt& s);

    // ---- 호출 ---------------------------------------------------------------------------------------------------

    // 정의: CompilerExpr.cpp
    Callee CheckedCall(const Expr& call);
    // 언어 내장 함수 Seconds(ticks) 호출인지. 이 이름은 선언할 수 없어서 이름만 보면 된다
    static bool IsSecondsCall(const Expr& call) {
        return call.left->kind == ExprKind::Name && call.left->token.text == kSecondsName;
    }
    void CheckSecondsCall(const Expr& call);
    void CompileSeconds(const Expr& call, int target);
    void EmitCall(const Expr& call, const Callee& callee, int base);
    void EmitArgument(const Expr& arg, Type expected, int reg);
    void CompileCall(const Expr& call, int target);

    // ---- 지역 변수에 넣기와 타입 검사 ---------------------------------------------------------------------------------

    void Store(const Local& local, const Expr& value);
    void CheckAssignable(Type declared, Type actual, const Token& at);
    void CompileAs(const Expr& value, Type want, int target);

    // ---- 타입 검사 -----------------------------------------------------------------------------------------------

    Type TypeOf(const Expr& e);
    Type ComputeType(const Expr& e);
    Type BinaryType(const Token& op, Type a, Type b);

    // ---- 상수 접기 ------------------------------------------------------------------------------------------------

    // 정의: CompilerConst.cpp
    std::optional<Value> ConstantValue(const Expr& e);

    // ---- 식 -----------------------------------------------------------------------------------------------------

    // 정의: CompilerExpr.cpp
    int Operand(const Expr& e);
    int OperandAs(const Expr& e, Type as);
    bool NeedsFloat(const Expr& e, Type as);
    Op UnaryOp(const Expr& e);

    // target 이 이름 없는 임시 레지스터인가. 그렇다면 식이 계산 도중에 target 을 써도 그것을 읽을 이름이 없다
    bool IsTemporary(int reg) const { return reg >= static_cast<int>(locals_.size()); }

    int FirstOperand(const Expr& e, Type as, int target);
    void CompileInto(const Expr& e, int target);
    void CompileLogical(const Expr& e, int target);
    void CompileWaitUntil(const Expr& e, int target);
    void CompileTernary(const Expr& e, int target);
    void CompileBinary(const Expr& e, int target);
};

// 스크립트 수집·방출. CompilerScript.cpp 에 정의한다.
// CollectScript 는 상속을 펼친 스크립트 하나의 이름·필드·상태를 모으고, CompileScripts 는 모은 스크립트마다 필드 초기값과 핸들러를 Module::scripts 에 넣는다
void CollectScript(ModuleContext& context, const ScriptEntry& entry, std::span<const ScriptEntry> scripts);
void CompileScripts(ModuleContext& context, Module& module);

// 컴파일 타임 const 를 모듈에 남길 꼴(ConstantInfo)로 바꾼다. 스칼라 상수 다음에 상수 배열이고 각각 선언 순서다.
// 레코드 상수·레코드 배열과 언어 내장 TickRate 는 뺀다. private 상수는 keepPrivate 일 때만 남긴다
std::vector<ConstantInfo> ExportConstants(std::span<const ConstInfo> constants, std::span<const ConstArrayInfo> arrays,
                                          bool keepPrivate = false);

}  // namespace loom::detail
