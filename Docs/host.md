# 호스트 함수

코드: [`Source/Loom/Host.h`](../Source/Loom/Host.h)(`Host`, `Bind`), [`Source/Loom/Compiler.cpp`](../Source/Loom/Compiler.cpp)(`FindCallee`, `CheckedCall`, `EmitArgument`),
[`Source/Loom/Vm.cpp`](../Source/Loom/Vm.cpp)(`CALLHOST`), [`Source/Loom/StdLib.cpp`](../Source/Loom/StdLib.cpp)(표준 함수, `FormatValues`),
[`Source/Loom/Debug.cpp`](../Source/Loom/Debug.cpp)(테스트 호스트). 테스트: `Tests/Compiler/host.loom`, `Tests/Compiler/host_errors.loom`, `Tests/Vm/host.loom`.

## 개념

스크립트는 혼자서는 아무것도 못 한다. 화면에 찍거나, 적을 움직이거나, 거리를 재는 일은 C++ 게임(호스트)이 한다.
**호스트 함수**는 호스트가 스크립트에 걸어 둔 C++ 함수다. 스크립트에서는 스크립트 함수와 똑같이 이름으로 부른다.

```
float d = Max(a, 1);
Log("체력 {0}/{1}", hp, maxHp);
```

`Host` 는 그 함수들의 목록이다. 하나마다 이름, 인자 타입, 반환 타입, 그리고 실제로 부를 C++ 콜백이 있다.

- **컴파일러**는 이름과 타입을 본다. 없는 이름, 인자 수, 인자 타입을 컴파일 타임에 잡는다
- **VM** 은 번호로 부른다. 이름을 찾는 일은 실행 중에 없다

그래서 컴파일할 때와 돌릴 때 같은 `Host` 를 쓴다. 번호가 곧 `Host` 에 건 순서다.

## 거는 법

C++ 함수를 걸면 인자·반환 타입을 함수의 시그니처에서 읽는다.

```cpp
Host host;
host.Bind("Max", [](double a, double b) { return a > b ? a : b; });   // float Max(float, float)
host.Bind("Floor", [](double x) { return static_cast<int64_t>(std::floor(x)); });  // int Floor(float)
host.Bind("print", [&](Value v) { ... });                             // void print(아무 값)
```

| C++ 타입 | 스크립트 타입 |
|---|---|
| `bool` | `bool` |
| `int64_t` | `int` |
| `double` | `float` |
| `std::string_view`(인자), `std::string`·`std::string_view`(반환) | `string` |
| `Value` | 아무 값(`Any`) |
| `void`(반환) | `void` |

다른 C++ 타입을 쓰면 컴파일 오류(`static_assert`)다. `int` 나 `float` 를 실수로 쓰는 일을 막는다.

시그니처로 나타낼 수 없는 함수는 `Add` 로 `HostFunction` 을 직접 채워 건다.

- **가변 인자**: `variadic = true` 면 마지막 인자 타입으로 몇 개든 더 받는다. `Log(string, any...)` 는 `{String, Any}` 에 `variadic` 이다.
  최소 인자 수는 `params` 개수보다 하나 적다(`Log("hi")` 도 된다)
- **오류 내기**: 콜백이 메시지를 돌려주면 그 호출 자리의 런타임 오류가 된다. `Assert(false, "…")` 가 이렇게 한다

```cpp
using HostCallback = std::function<std::optional<std::string>(HostCall&)>;

struct HostCall {
    std::span<const Value> args;  // 인자. VM 의 레지스터를 그대로 보여 준다
    Value result;                 // 돌려줄 값. 기본은 nil
    StringPool& strings;          // 문자열을 돌려줄 때 인터닝한다
};
```

호스트 함수는 256 개까지다(`CALLHOST` 의 C 가 8비트).

## Bind 의 속: 템플릿으로 시그니처 읽기

`Bind` 는 C++ 함수 하나를 위의 `HostCallback` 모양으로 감싼다. 할 일은 셋이다.

1. **시그니처 꺼내기.** `FunctionTraits<F>` 가 람다의 `operator()` 타입(`R (C::*)(A...) const`)을 패턴 매칭해 반환 타입 `R` 과 인자 타입 묶음 `A...` 를 꺼낸다.
   함수 포인터(`R (*)(A...)`)도 같은 식이다
2. **타입 목록 만들기.** 인자 타입마다 `TypeOf<T>()` 로 `HostType` 을 얻어 `params` 에 넣는다. `if constexpr` 사슬이라 컴파일 타임에 다 정해진다
3. **부르기.** 콜백은 `args[0]`, `args[1]`, … 을 각 C++ 타입으로 꺼내(`FromValue`) 함수를 부르고, 결과를 `Value` 로 바꿔(`ToValue`) `result` 에 둔다.
   인자 개수만큼 펼치는 것은 `std::index_sequence<0, 1, …>` 다

```cpp
template <typename F, typename Args, size_t... I>
auto Invoke(F& function, const HostCall& call, std::index_sequence<I...>) {
    return function(FromValue<std::tuple_element_t<I, Args>>(call.args[I])...);
}
```

`FromValue` 는 값을 검사하지 않고 꺼내기만 한다(`double` 이면 `value.number`). 타입이 맞는다는 것을 컴파일러가 보장하기 때문이다(아래).

## 호출 규약: CALLHOST

```
CALLHOST A B C     호스트 함수 C 를 인자 B 개로 부른다. 인자는 R[A] 부터, 결과는 R[A] 에
```

스크립트 함수 호출([`calls.md`](calls.md))과 같은 자리 약속이다. 컴파일러는 인자를 `R[A]`, `R[A+1]`, … 에 계산하고 `CALL` 대신 `CALLHOST` 를 낸다.
VM 은 그 레지스터 구간을 `std::span` 으로 감싸 콜백에 넘긴다. **인자를 복사하지 않는다.** 콜백이 돌아오면 `result` 를 `R[A]` 에 둔다.

스크립트 함수와 달리 프레임을 쌓지 않는다. C++ 함수는 그 자리에서 끝까지 돌고 돌아온다. 그래서 호스트 함수는 스크립트를 멈출 수 없다
(멈추는 호스트 함수, 예를 들어 `WaitMove` 는 대기와 트랙 단계에서 따로 다룬다).

```
0013  13:5   LOADK     r5 k3       ; "{0} {1}"
0014  13:16  MOVE      r6 r0
0015  13:19  MOVE      r7 r1
0016  13:4   CALLHOST  r5 3 h8     ; Log
```

디스어셈블은 `h번호` 와 이름을 보인다. 이름은 `Module::hostNames` 에서 온다. 컴파일할 때 호스트의 이름 목록을 모듈에 복사해 두므로, 디스어셈블러는 `Host` 없이 모듈만 보면 된다.
`Execute` 는 이 목록이 돌리는 호스트와 같은지 맞춰 보고, 다르면 예외를 던진다. 번호로 부르니 다른 호스트로 돌리면 엉뚱한 함수를 부르기 때문이다.

## 인자 타입은 부르는 쪽에서 검사한다

호출 자리에서 인자마다 타입을 맞춘다(`EmitArgument`). 타입을 적은 변수에 넣을 때와 같은 규칙이다.

| 인자 타입 | 넘기는 값의 컴파일 타임 타입 | 내는 것 |
|---|---|---|
| 아무 값(`Any`, 스크립트의 `var` 인자) | 무엇이든 | 없다 |
| `float` | 정수 **상수**(`Max(f, 1)`) | 실수 상수로 바꿔 싣는다. 검사 없음 |
| 같은 타입 | | 없다 |
| `float` | `int` | `CHECK r float`. 실수로 바꾼다 |
| 무엇이든 | 모른다(`Echo` 의 결과, `var` 함수의 결과) | `CHECK r 타입`. 틀리면 런타임 오류 |
| 무엇이든 | 다른 타입이 확실하다 | 컴파일 오류 `인자 타입이 맞지 않는다(기대: float, 받은 값: string)` |

`CHECK` 가 값을 바꿔도(int → float) 바뀌는 것은 인자 레지스터, 곧 부르는 쪽의 임시다. 넘긴 변수는 그대로 int 다.

**스크립트 함수도 같은 곳에서 검사한다.** 모든 호출이 컴파일 타임에 어느 함수를 부르는지 알기 때문에(함수는 값이 아니다), 호출 자리에서 다 맞추면
불린 쪽은 다시 볼 필요가 없다. 그래서 스크립트 함수의 시작에는 인자 검사가 없다. 이점이 둘이다.

- 타입을 아는 호출(`Add(1, 2)`)은 검사 명령이 하나도 없다. 불린 쪽에서 검사하면 늘 낸다
- 호스트 함수는 받은 값을 검사 없이 C++ 타입으로 꺼낼 수 있다(`FromValue`)

반환 타입도 컴파일러가 안다. `int c = Floor(f);` 는 검사 없이 넣고, `int i = Sqrt(4);` 는 컴파일 오류다. `Any` 를 돌려주는 함수(`Echo`)의 결과는 타입을 모르는 값이다.

## 이름

스크립트 함수와 호스트 함수는 이름 공간 하나를 같이 쓴다.

- 스크립트 함수, 지역 변수, 인자의 이름은 호스트 함수 이름과 겹칠 수 없다(`이미 있는 이름이다`)
- 호출을 만나면 지역 변수(→ `함수가 아니다`), 스크립트 함수, 호스트 함수 순서로 찾는다(`FindCallee`). 겹치는 이름이 없으니 순서는 결과를 바꾸지 않는다

`Any` 는 호스트 함수에만 있다. 스크립트에는 아무 값 타입을 적을 문법이 없다. 아무 값이나 받아야 하는 것(출력, 포맷)은 C++ 이 직접 다룬다.

## 문자열을 돌려줄 때

호스트 함수가 문자열을 돌려주면 `StringPool` 에 인터닝한다(`ToValue`). VM 은 문자열을 지우지 않으므로([`vm.md`](vm.md) "문자열"),
돌려주는 문자열은 유한한 집합에서 와야 한다. 데이터 테이블의 ID, 태그 이름 같은 것이다. 포맷한 글처럼 매번 새로 생기는 문자열은 돌려주지 않는다.

## 포맷

글자 조립은 호스트가 한다. `FormatValues(format, args, out)` 은 C# 의 `string.Format` 처럼 `{0}` 자리에 `args[0]` 을 넣는다.

- `{n}` 은 n 번 인자다. 같은 번호를 여러 번, 아무 순서로 써도 된다
- `{{` 와 `}}` 는 중괄호 하나다
- 값은 `ToDisplayString` 으로 찍는다(문자열은 따옴표 없이)
- 닫지 않은 `{`, 숫자가 아닌 `{x}`, 인자가 없는 번호는 오류 메시지를 돌려준다. 그 호출 자리의 런타임 오류가 된다

포맷한 글은 호스트 함수가 바로 쓴다(로그, 대사 창). 스크립트로 돌려주지 않는다.

## 표준 함수

`AddStandardLibrary(host)` 가 거는 것. 지금은 실수 수학뿐이다.

| 함수 | 타입 |
|---|---|
| `Abs(x)`, `Sqrt(x)` | `float → float` |
| `Min(a, b)`, `Max(a, b)` | `float, float → float` |
| `Clamp(x, lo, hi)` | `float, float, float → float` |
| `Floor(x)`, `Round(x)` | `float → int`. `Round` 는 0 에서 먼 쪽으로 반올림한다(`2.5` → `3`) |

인자가 `float` 라서 `int` 를 넘기면 실수로 바뀌고, 결과도 `float` 다. `int hp = Min(hp, 100);` 은 컴파일 오류다.

## 테스트 호스트

`loom` CLI 와 골든 테스트는 표준 함수에 테스트용 함수를 더한 호스트를 쓴다(`AddTestFunctions`, [`Debug.h`](../Source/Loom/Debug.h)).

| 함수 | 하는 일 |
|---|---|
| `print(any)` | 값을 `종류 값` 으로 한 줄 찍는다(`int 7`, `string "hi"`) |
| `Log(string, any...)` | 포맷해 한 줄 찍는다 |
| `Echo(any) → any` | 받은 값을 그대로 돌려준다. 컴파일 타임에 타입을 모르는 값을 만들어 런타임 검사를 시험할 때 쓴다 |
| `Assert(bool, string)` | 거짓이면 그 메시지로 런타임 오류를 낸다 |

## 오류

| 오류 | 언제 |
|---|---|
| 선언하지 않은 함수다 | 스크립트 함수에도 호스트에도 없는 이름 |
| `Max` 는 인자를 2개 받는다(받은 수: 1) | 인자 수가 다를 때 |
| `Log` 는 인자를 1개 이상 받는다(받은 수: 0) | 가변 인자 함수에 고정 인자가 모자랄 때 |
| 인자 타입이 맞지 않는다(기대: X, 받은 값: Y) | 컴파일 타임에 틀린 것이 확실할 때 |
| 타입이 맞지 않는다(기대: X, 받은 값: Y) | 런타임. 호출 자리의 `CHECK` 가 실패할 때 |
| void 함수는 값을 돌려주지 않는다 | `print` 처럼 반환 타입이 없는 함수의 값을 쓸 때 |
| 이미 있는 이름이다 | 호스트 함수 이름으로 변수·인자·함수를 선언할 때 |
| (콜백의 메시지) | 런타임. 콜백이 오류를 돌려줄 때 |

## 아직 안 하는 것

| 것 | 언제 |
|---|---|
| 오버로드(같은 이름, 다른 인자 타입. 정수용 `Min`) | 정하지 않았다 |
| 속성(`Health` 처럼 괄호 없이 읽는 게터) | 스크립트와 상태 단계 |
| 멈추는 호스트 함수(`WaitMove`) | 대기와 트랙 단계 |
