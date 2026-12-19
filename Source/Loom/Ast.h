#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "Loom/Token.h"

namespace loom {

enum class ExprKind {
    Int,      // 42
    Float,    // 3.25
    Seconds,  // 0.5s (틱으로 바꾸는 것은 컴파일러)
    String,   // "..."
    True,
    False,
    Nil,
    Self,
    IsState,  // state == Name, state != Name (intValue: 1 이면 ==, 0 이면 !=)
    Name,     // attempts
    Unary,    // -x, !x
    Binary,   // a + b
    Ternary,  // c ? a : b
    Call,     // f(a, b)
    Member,   // obj.name
    Index,    // arr[i]
    Wait,       // wait until c,  wait n until c  (조건 때문에 풀렸으면 true)
    Construct,  // vec2(x, y), vec3(x, y, z), vec4(...), quat(...), color(...)
    RecordInit, // { a, b } 또는 { x = a, y = b }
};

struct Expr;
using ExprPtr = std::unique_ptr<Expr>;

// 식 노드 하나. 종류마다 쓰는 칸이 다르다(Docs/compiler.md "파서").
// token 은 오류 위치와 이름·연산자를 위해 둔다. 원문을 가리키므로 원문이 AST 보다 오래 살아야 한다
struct Expr {
    ExprKind kind;
    Token token;               // 리터럴·이름은 그 토큰, 연산자는 연산자 토큰, Member 는 점 뒤 이름, Call·Index 는 여는 괄호
    int64_t intValue = 0;      // Int
    double floatValue = 0;     // Float, Seconds
    std::string stringValue;   // String. 이스케이프를 푼 값
    ExprPtr left;              // Unary 피연산자, Binary 왼쪽, Ternary 조건, Call 호출 대상, Member·Index 대상, Wait 틱 수(없으면 null)
    ExprPtr right;             // Binary 오른쪽, Ternary 참일 때, Index 첨자, Wait 조건
    ExprPtr third;               // Ternary 거짓일 때
    std::vector<ExprPtr> args;   // Call·Construct·RecordInit 인자
    std::vector<Token> fieldNames; // RecordInit 이름 지정 초기화일 때 args[i] 에 대응하는 필드 이름
};

enum class StmtKind {
    Expr,       // print(x);  식 문장
    Var,        // int x = 1;  var y = x;  int z;
    Const,      // const int MAX = 10;
    ConstArray, // const int[] ARR = { 1, 2 };
    Assign,     // x = 1;  x += 2;
    Increment,  // x++;  x--;
    Block,      // { … }
    Return,     // return x;  return;
    If,         // if (c) … else …
    While,      // while (c) …
    For,        // for (init; c; step) …
    Switch,     // switch (v) { case 1: … default: … }
    Case,       // case 1: case 2: … (cases 에 라벨 식, nullptr 은 default)
    Break,      // break;
    Continue,   // continue;
    Wait,       // wait n;   n 틱 동안 트랙을 멈춘다
    Track,      // track { … }   나란히 도는 트랙 하나
    Function,   // int Add(int a, int b) { … }   맨 바깥에만 온다
    Script,     // script Gate { 필드… 함수… 상태… }  script Slime : Enemy { … }   맨 바깥에만 온다
    Enum,       // enum Dir { Up, Down = 5 }   맨 바깥에만 온다
    Record,     // record Wave { string enemy; int count; }   맨 바깥에만 온다
    State,      // [initial] state Closed { 핸들러… }   스크립트 안에만 온다
    Handler,    // enter { … }  exit { … }  update { … }  on 이벤트(인자) { … }   상태 안에만 온다
    Ignore,     // ignore Hit, Parried;   상태 안에만 온다. 스크립트 바로 아래의 on 을 그 상태에서 막는다
    Go,         // go Open;   다른 상태로 간다
    Signal,     // signal Arrived;   스크립트 안에만 온다
    Emit,       // emit Arrived;   시그널을 켠다
    Watch,      // watch (c) { … } else …   c 가 참이 되면 몸통을 끊는다
    Defer,      // defer 문장;   둘러싼 블록을 나갈 때(끊길 때 포함) 돈다
    Namespace,  // namespace 이름;   파일 단위 네임스페이스 선언(파일 맨 앞에 한 번)
};

// 함수의 인자 하나
struct Param {
    Token type;  // 타입 키워드(int float bool string var) 또는 record·enum 이름
    Token name;
    bool array = false;  // 타입 뒤에 [] 를 붙였다(상수 배열을 가리키는 표 참조, int[] offs)
    Token typeQualifier{};  // 한정 타입(Ns.Type)의 네임스페이스 이름. 없으면 비어 있다
};

struct Stmt;
using StmtPtr = std::unique_ptr<Stmt>;

// 문장 노드 하나. 종류마다 쓰는 칸이 다르다(Docs/compiler.md "파서")
struct Stmt {
    StmtKind kind;
    Token token;                // 자리와 종류: Var 는 타입 키워드, Assign·Increment 는 연산자, Block 은 '{', State 는 initial 또는 state, 나머지는 키워드
    Token name;                 // Var·Function·Script·State·Signal 의 이름, Go 의 상태 이름, on 핸들러의 이벤트 이름, Emit 의 시그널 이름
    ExprPtr target;             // Assign·Increment 의 대상
    ExprPtr value;              // Expr 의 식, Var 의 초기값, Assign 의 값, Return 의 값, If·While·For 의 조건, Wait 의 틱 수. 없을 수 있다
    std::vector<StmtPtr> body;  // Block 안의 문장, Script 의 필드(Var)·함수·시그널·상태, State 의 핸들러
    StmtPtr branch;             // If 의 참일 때, While·For·Function·Track·Handler·Defer 의 몸통
    StmtPtr elseBranch;         // If 의 거짓일 때. 없을 수 있다
    StmtPtr init;               // For 의 처음. 없을 수 있다
    StmtPtr step;               // For 의 매번 끝. 없을 수 있다
    std::vector<Param> params;  // Function 의 인자. token 은 반환 타입 키워드(void 포함)
    std::vector<ExprPtr> cases; // Case 섹션의 라벨 식 목록(nullptr 은 default)
    Token base{};               // Script 가 상속하는 스크립트 이름. 상속하지 않으면 text 가 비어 있다
    Token baseQualifier{};      // Script 상속 대상이 한정 이름(Ns.Base)일 때의 네임스페이스 이름
    Token typeQualifier{};      // Var·Const·ConstArray·Function 반환 타입이 한정 이름(Ns.Type)일 때의 네임스페이스 이름
    std::vector<Token> names;   // Ignore 의 이벤트 이름들
    bool arrayType = false;     // Var 의 타입·Function 의 반환 타입 뒤에 [] 를 붙였다(token 은 요소 타입)
    // 비공개 선언. 맨 바깥 선언은 private 를 적었을 때이고 그 파일 안에서만 보인다. 스크립트 멤버(필드·함수·상수·시그널)는
    // public·override 를 적지 않았을 때이고(기본) 그 스크립트 본문에서만 보인다
    bool isPrivate = false;
    // override 를 적었다. 스크립트 바로 아래의 필드·함수·상태·핸들러(on, update)가 조상의 같은 자리를 바꾼다
    bool isOverride = false;
};

// 트리를 S-식으로 찍는다. (+ 1 (* 2 3)) 처럼 괄호가 곧 구조라서 우선순위가 눈에 보인다
std::string ToSExpr(const Expr& expr);

// 문장을 S-식으로 찍는다. 블록 안의 문장은 줄을 바꿔 두 칸씩 들여 쓴다
std::string ToSExpr(const Stmt& stmt);

}  // namespace loom
