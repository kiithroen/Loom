# 호스트 함수

코드: [`Include/Loom/Host.h`](../Include/Loom/Host.h)(`Host`, `Bind`), [`Source/Loom/Compiler.cpp`](../Source/Loom/Compiler.cpp)(`FindCallee`), [`Source/Loom/CompilerExpr.cpp`](../Source/Loom/CompilerExpr.cpp)(`CheckedCall`, `EmitArgument`),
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
| `std::string_view`·`std::string`(인자), `std::string`·`std::string_view`(반환) | `string` |
| `ObjectHandle` | `object` |
| `Vec2` / `Vec3` / `Vec4` / `Quat` / `Color` | `vec2` / `vec3` / `vec4` / `quat` / `color` |
| `Value`(인자만) | 아무 값(`Any`) |
| `HostSelf`(첫 인자만, 스크립트 인자 아님) | 호출한 트랙의 `call.self` |
| `void`(반환) | `void` |

**인자 이름**: 등록 이름에 `"Clamp(x, lo, hi)"` 처럼 괄호로 인자 이름을 붙이면 `Add` 가 이름과 `HostFunction::paramNames` 로 나눈다. `Bind`·`Property`·`ObjectBind` 같은 모든 등록 함수에서 쓸 수 있고, `Add` 에 넘기는 `HostFunction` 은 `paramNames` 를 직접 채워도 된다.

- 이름은 스크립트에 보이는 인자만 센다. `HostSelf`·엔티티 인자(`BindSelf` 계열)와 `object` 멤버의 받는 쪽은 넣지 않고, 가변 인자는 마지막 인자 이름 하나로 적는다
- 이름 수가 인자 수와 다르거나, 식별자가 아니거나, 괄호가 닫히지 않으면 `Add` 가 거부한다
- 표시용(매니페스트·편집기 도움말)이라 호출 규칙과 `Signature` 에는 끼지 않는다. 이름이 없어도 된다

다른 C++ 타입을 쓰면 컴파일 오류(`static_assert`)다. `int` 나 `float` 를 실수로 쓰는 일을 막는다.
`Value` 를 돌려주는 함수도 컴파일 오류다. 스크립트의 모든 식은 컴파일 타임에 타입이 정해져야 하기 때문이다(`Add` 에 `returns = Any` 를 주면 예외를 던진다).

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
    HostWait waitUntil;           // 멈추는 호스트 함수가 채운다(아래)
    HostCancel onCancel;          // waitUntil 로 멈춘 뒤 끝나기 전에 트랙이 끊기면 부른다(선택)
    int self;                     // 부른 트랙의 스크립트 인스턴스. 스크립트 밖이면 -1
};
```

`self` 로 호스트는 "어느 게임 오브젝트의 일인가" 를 안다. 인스턴스 번호는 `Scheduler::SpawnScript` 가 돌려준 것이므로 호스트가 오브젝트와 짝지어 둔다.

호스트 함수는 65536 개까지다(`CALLHOST`·`CALLHOSTV` 의 Bx 가 16비트).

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

## 호출 규약: CALLHOST · CALLHOSTV

```
CALLHOST  A Bx     고정 인자 호스트 함수 Bx 를 부른다. 인자는 R[A] 부터, 결과는 R[A] 에
CALLHOSTV A Bx     가변 인자 호스트 함수 Bx 를 부른다. 다음 워드에 인자 수
```

스크립트 함수 호출([`calls.md`](calls.md))과 같은 자리 약속이다. 컴파일러는 인자를 `R[A]`, `R[A+1]`, … 에 계산하고 `CALL` 대신 `CALLHOST` 를 낸다.
VM 은 그 레지스터 구간을 `std::span` 으로 감싸 콜백에 넘긴다. **인자를 복사하지 않는다.** 콜백이 돌아오면 `result` 를 `R[A]` 에 둔다.

스크립트 함수와 달리 프레임을 쌓지 않는다. C++ 함수는 그 자리에서 끝까지 돌고 돌아온다. 시간이 걸리는 일(이동, 애니메이션)은
"멈추는 호스트 함수" 로 건다(아래).

```
0013  13:5   LOADK     r5 k3       ; "{0} {1}"
0014  13:16  MOVE      r6 r0
0015  13:19  MOVE      r7 r1
0016  13:4   CALLHOSTV r5 3 h8     ; Log
```

디스어셈블은 `h번호` 와 이름을 보인다. 이름은 `Module::hostNames` 에서 온다. 컴파일할 때 호스트의 이름 목록을 모듈에 복사해 두므로, 디스어셈블러는 `Host` 없이 모듈만 보면 된다.
스케줄러는 만들 때 이 목록과 시그니처 목록(`Module::hostSignatures`, `Host::Signature`)이 돌리는 호스트와 같은지 맞춰 보고(`CheckHost`), 다르면 거부한다. 번호로 부르니 다른 호스트로 돌리면 엉뚱한 함수를 부르고, 이름이 같아도 타입이 다르면 값을 잘못 읽기 때문이다.

## 속성

```cpp
host.Property("Position", [world]() { return world->position; });
```

```
int here = Position;      괄호 없이 읽는다
```

**속성**은 인자 없이 값을 돌려주는 호스트 함수다(`property = true`). 스크립트에서는 이름만 쓰면 읽힌다. 컴파일러는 인자 없는 `CALLHOST` 를 낸다.
수신자를 안 적은 속성(`Health`)은 그 스크립트가 붙은 오브젝트의 것이므로, 콜백이 `call.self` 를 보고 오브젝트를 고른다.

- 인자가 있거나, 값을 돌려주지 않거나, 멈출 수 있는(`waits`) 속성은 `Add` 가 예외를 던진다
- 이름을 찾는 순서는 지역 변수 → 필드 → 속성이다. 속성에 넣거나 괄호를 붙여 부르면 컴파일 오류다
- `Property` 는 `Bind` 와 같이 시그니처에서 반환 타입을 읽는다. `self` 가 필요하면 `HostSelf` 를 첫 인자로 받는다(`host.Property("ObjectId", [](HostSelf s) { ... })`)
- **`object` 멤버 바인딩**: `Host::ObjectProperty("Hp", [](ObjectHandle target) { ... })` 와 `Host::ObjectBind("Damage", [](ObjectHandle target, int64_t dmg) { ... })` 로 `object` 핸들의 `.` 속성·메서드를 등록한다(`HostFunction::objectMember = true`). `DisplayName` 은 `"object." + name` 형태로 디스어셈블과 `CheckHost` 에 쓰인다

## 멈추는 호스트 함수

`WaitMoveTo(x)` 처럼 **일이 끝날 때까지 부른 트랙을 멈추는** 호스트 함수다. C++ 함수는 그 자리에서 돌아와야 하니(C++ 스택을 넘어 멈출 수 없다),
일을 시작한 뒤 "끝났나?" 를 묻는 함수를 맡기고 돌아온다.

```cpp
HostFunction moveTo{"WaitMoveTo", {HostType::Int}, false, HostType::Int,
    [world](HostCall& call) -> std::optional<std::string> {
        int64_t target = call.args[0].integer;
        world->target = target;                       // 일을 시작한다
        if (world->position == target) {              // 이미 끝났으면 멈추지 않는다
            call.result = Value::Int(0);
            return std::nullopt;
        }
        int64_t start = world->steps;
        call.waitUntil = [world, target, start](Value& result) {   // 끝났나?
            if (world->position != target) return false;
            result = Value::Int(world->steps - start);             // 끝났으면 돌려줄 값
            return true;
        };
        return std::nullopt;
    }};
moveTo.waits = true;
host.Add(std::move(moveTo));
```

- **`waitUntil` 을 채우면 트랙이 멈춘다.** VM 은 `CALLHOST` 다음 명령을 `pc` 로 맡기고, 묻는 함수와 결과 칸(`R[A]`)을 기억한 채 `HostWaiting` 으로 돌아간다
- **`onCancel` 로 취소 알림을 받는다.** `go`, `watch` 끊김, 같은 `on` 이벤트 재시작, `Despawn` 으로 끝나기 전에 트랙이 끊기면 `CancelHostWait` 가 `onCancel` 을 부른다(정상 완료 때는 부르지 않는다)
- **스케줄러가 묻는다.** 틱마다 `HostWaiting` 트랙의 묻는 함수를 부르고, true 면 돌려준 값을 결과 칸에 넣고 이어 돌린다([`scheduler.md`](scheduler.md)).
  한 틱에 여러 번 물을 수 있으니 묻는 함수는 월드를 바꾸지 않고 묻기만 한다
- **이미 끝났으면 채우지 않는다.** 그러면 보통 호스트 함수처럼 `result` 를 돌려주고 멈추지 않는다. "대기는 반드시 기다리지는 않는다"([`language.md`](language.md))
- **멈출 수 있는 함수는 이름이 `Wait` 로 시작한다.** `waits = true` 로 표시하고, 이름과 표시가 맞지 않으면 `Add` 가 예외를 던진다.
  스크립트를 읽을 때 어디서 트랙이 멈추는지 이름으로 보인다. 나중에 멈출 수 없는 자리(`update`, `exit`)에서 부르는 것을 컴파일러가 막을 때도 이 표시를 쓴다
- 색 없는 코루틴이라 스크립트 함수 안에서 불러도, 식 한가운데서 불러도 트랙 전체가 멈췄다가 이어 계산한다(`WaitMoveTo(2) + WaitMoveTo(0)`)
- **`BindWait`·`ObjectBindWait` 헬퍼**: `WaitResult<T>`(`Done`, `Pending(poll, onCancel)`, `Fail`)를 돌려주는 C++ 함수를 `host.BindWait("Wait...", fn)` 로 바로 걸 수 있다(`HostSelf` 첫 인자 지원). `Add` 로 `HostFunction` 을 직접 조립할 필요를 줄인다

## 인자 타입은 부르는 쪽에서 검사한다

호출 자리에서 인자마다 타입을 맞춘다(`EmitArgument`). 타입을 적은 변수에 넣을 때와 같은 규칙이다.

| 인자 타입 | 넘기는 값의 컴파일 타임 타입 | 내는 것 |
|---|---|---|
| 아무 값(`Any`) | 무엇이든 | 없다 |
| `float` | 정수 **상수**(`Max(f, 1)`) | 실수 상수로 바꿔 싣는다. 검사 없음 |
| 같은 타입 | | 없다 |
| `float` | `int` | `TOFLOAT 인자 r`. 실수로 바꿔 넣는다 |
| 무엇이든 | 다른 타입 | 컴파일 오류 `인자 타입이 맞지 않는다(기대: float, 받은 값: string)` |

`TOFLOAT` 가 쓰는 곳은 인자 레지스터, 곧 부르는 쪽의 임시다. 넘긴 변수는 그대로 int 다.

**스크립트 함수도 같은 곳에서 검사한다.** 모든 호출이 컴파일 타임에 어느 함수를 부르는지 알기 때문에(함수는 값이 아니다), 호출 자리에서 다 맞추면
불린 쪽은 다시 볼 필요가 없다. 그래서 스크립트 함수의 시작에는 인자 검사가 없다. 이점이 둘이다.

- 검사가 모두 컴파일 타임이라 명령이 없다. int 를 float 자리에 넘길 때만 `TOFLOAT` 하나다
- 호스트 함수는 받은 값을 검사 없이 C++ 타입으로 꺼낼 수 있다(`FromValue`)

반환 타입도 컴파일러가 안다. `int c = Floor(f);` 는 검사 없이 넣고, `int i = Sqrt(4);` 는 컴파일 오류다.

## 이름

스크립트 함수와 호스트 함수는 이름 공간 하나를 같이 쓴다.

- 스크립트 함수, 지역 변수, 인자의 이름은 호스트 함수 이름과 겹칠 수 없다(`이미 있는 이름이다`)
- 호출을 만나면 지역 변수(→ `함수가 아니다`), 스크립트 함수, 호스트 함수 순서로 찾는다(`FindCallee`). 겹치는 이름이 없으니 순서는 결과를 바꾸지 않는다

`Any` 는 호스트 함수의 인자에만 있다. 스크립트에는 아무 값 타입을 적을 문법이 없고, 호스트 함수도 `Any` 를 돌려줄 수 없다.
그래서 스크립트의 식은 모두 타입이 정해진다. 아무 값이나 받아야 하는 것(출력, 포맷)은 C++ 이 받은 값의 종류 표시를 보고 직접 다룬다.

## 문자열을 돌려줄 때

호스트 함수가 문자열을 돌려주면 `StringPool::InternDynamic` 으로 인터닝한다(`ToValue`). 실행 중 생긴 동적 문자열은 틱 끝에 문자열 전용 표시-청소 GC 가 회수한다([`strings.md`](strings.md)).

## 포맷

글자 조립은 호스트가 한다. `FormatValues(format, args, out)` 은 C# 의 `string.Format` 처럼 `{0}` 자리에 `args[0]` 을 넣는다.

- `{n}` 은 n 번 인자다. 같은 번호를 여러 번, 아무 순서로 써도 된다
- `{{` 와 `}}` 는 중괄호 하나다
- 값은 `ToDisplayString` 으로 찍는다(문자열은 따옴표 없이)
- 닫지 않은 `{`, 숫자가 아닌 `{x}`, 인자가 없는 번호는 오류 메시지를 돌려준다. 그 호출 자리의 런타임 오류가 된다
- `HostFunction::formatParam` 에 포맷 문자열 인자 위치를 지정하면 리터럴이나 `const string` 이 전달될 때 위 규칙을 컴파일 타임에도 검사한다(변수는 런타임 검사)

포맷한 글은 호스트 함수가 바로 쓴다(로그, 대사 창). 스크립트로 돌려주지 않는다.

## 표준 함수

`AddStandardLibrary(host)` 가 거는 것.

| 함수 | 타입 |
|---|---|
| `Abs(x)`, `Sqrt(x)` | `float → float` |
| `Min(a, b)`, `Max(a, b)` | `float, float → float` |
| `Clamp(x, lo, hi)` | `float, float, float → float` |
| `AbsInt(x)` | `int → int` |
| `MinInt(a, b)`, `MaxInt(a, b)` | `int, int → int` |
| `ClampInt(x, lo, hi)` | `int, int, int → int` |
| `StrLen(s)`, `Find(s, needle)` | `string → int`, `string, string → int` (UTF-8 글자 단위) |
| `Substr(s, start, len)` | `string, int, int → string` (UTF-8 글자 단위) |
| `Contains(s, needle)`, `StartsWith(s, pre)`, `EndsWith(s, suf)` | `string, string → bool` |
| `ToString(x)` | `any → string` |
| `Floor(x)`, `Round(x)`, `Ceil(x)` | `float → int`. `Round` 는 0 에서 먼 쪽으로 반올림한다(`2.5` → `3`) |
| `Sign(x)`, `Pow(base, exp)` | `float → float`, `float, float → float` |
| `Sin(r)`, `Cos(r)`, `Tan(r)`, `Asin(x)`, `Acos(x)`, `Atan2(y, x)` | 라디안 삼각함수 (`float`) |
| `DegToRad(deg)`, `RadToDeg(rad)` | 각도 ↔ 라디안 변환 (`float → float`) |
| `Clamp01(x)`, `Lerp(a, b, t)`, `InverseLerp(a, b, v)`, `SmoothStep(e0, e1, x)`, `MoveTowards(cur, target, maxDelta)` | 보간·이동 보조 (`float`) |
| `RandomSeed(seed)` | `int → void`. 호스트별 결정적 PRNG(`SplitMix64`) 시드 설정 |
| `Random()`, `RandomRange(min, max)`, `RandomInt(min, max)`, `RandomChance(p)` | 결정적 난수 (`float`, `float`, `int` 양끝 포함, `bool`) |
| `Length(v)`, `Distance(a, b)`, `Dot(a, b)` | `vec2` 길이·거리·내적(`float`) |
| `Normalize(v)`, `Lerp2(a, b, t)` | `vec2` 정규화·선형 보간 |
| `Length3(v)`, `Distance3(a, b)`, `Dot3(a, b)`, `Normalize3(v)`, `Cross(a, b)`, `Lerp3(a, b, t)` | `vec3` 연산 |
| `Length4(v)`, `Dot4(a, b)`, `Normalize4(v)` | `vec4` 연산 |
| `QuatIdentity()`, `QuatFromAxisAngle(axis, rad)`, `QuatNormalize(q)`, `QuatConjugate(q)`, `QuatSlerp(a, b, t)` | `quat` 생성·보간 |
| `LerpColor(a, b, t)` | `color, color, float → color` |

난수 상태는 `AddStandardLibrary` 가 돌려주는 `StandardRandom` 이다. 호스트에 붙어 있어 스케줄러를 새로 만들어도 이어지므로, 시뮬레이션을 처음부터 다시 돌릴 때는 `Seed` 로 판 시드를 넣는다(`Reset()` 은 시드 없는 처음 상태로 되돌린다). 샘플 게임들은 `World::Reset` 에서 판 시드로 `Seed` 해 판마다 수열이 다르고, 같은 시드와 같은 입력이면 같은 판이 된다. 같은 시드를 쓰는 게임 C++ 난수가 있으면 그 수열과 겹치지 않게 시드에 고정 상수를 XOR 해 넣는다(탑다운·서바이버).

게임 C++ 도 같은 `StandardRandom` 을 따로 만들어 쓴다(던전 생성, 보상 셔플, 스폰 위치). 시드를 생성자나 `Seed` 로 주고 `Next`(64비트)·`NextDouble`(위 53비트)·`NextFloat`(위 24비트)·`NextIndex(bound)`(`Next() % bound`, bound 가 1 이하면 수를 쓰지 않고 0) 로 뽑으며, `loom::Shuffle(span, rng)` 은 뒤 칸부터 `NextIndex(i + 1)` 과 바꾸는 피셔-예이츠다. 스크립트 난수와 게임 난수, 게임 안의 흐름(월드·연출)은 서로 섞지 않는다.

실수판은 인자가 `float` 라서 `int` 를 넘기면 실수로 바뀌고, 결과도 `float` 다. `int hp = Min(hp, 100);` 은 컴파일 오류이므로 정수 결과가 필요하면 `MinInt`·`MaxInt`·`ClampInt`·`AbsInt` 를 쓴다.

`TickRate`·`Seconds(ticks)` 는 호스트 함수가 아니라 컴파일러가 처리하는 언어 내장이다([`language.md`](language.md), [`Builtins.h`](../Include/Loom/Builtins.h)). 틱 레이트를 컴파일 옵션 하나에서만 가져오려는 것이다. 이 이름으로는 호스트 함수·enum 을 걸 수 없다(`Add`·`AddEnum` 이 거부한다).

## 테스트 호스트

`loom` CLI 와 골든 테스트는 표준 함수에 테스트용 함수를 더한 호스트를 쓴다(`AddTestFunctions`, [`Debug.h`](../Source/Loom/Debug.h)).

| 함수 | 하는 일 |
|---|---|
| `print(any)` | 값을 `종류 값` 으로 한 줄 찍는다(`int 7`, `string "hi"`) |
| `Log(string, any...)` | 포맷해 한 줄 찍는다 |
| `Assert(bool, string)` | 거짓이면 그 메시지로 런타임 오류를 낸다 |
| `Position → int` | (속성) 가짜 월드의 액터 자리 |
| `InstructionBudget → int` | (속성) 스케줄러의 틱당 명령 예산([`budget.md`](budget.md)) |
| `ObjectId → int` | (속성) 부른 트랙의 스크립트 인스턴스 번호(`call.self`). 스크립트 밖이면 -1 |
| `Send(int, string, any...)` | 그 인스턴스에 이벤트를 보낸다(다음 틱 처음에 처리한다. [`events.md`](events.md)). 없는 이벤트·틀린 인자는 런타임 오류 |
| `WaitMoveTo(int) → int` | 액터를 그 자리로 움직이고 도착할 때까지 트랙을 멈춘다. 걸린 틱 수를 돌려준다(이미 그 자리면 멈추지 않고 0) |
| `WaitSay(string, string, any...)` | `말하는 이: 대사` 를 찍고(대사는 `Log` 처럼 포맷한다) 가짜 플레이어가 넘길 때까지(다음 틱) 멈춘다([`dialogue.md`](dialogue.md)) |
| `WaitChoose(string...) → int` | 선택지를 찍고 가짜 플레이어가 고를 때까지(다음 틱) 멈춘 뒤 고른 선택지의 인자 자리를 돌려준다. 빈 문자열은 숨긴 선택지다 |
| `PlayerChooses(int...)` | 가짜 플레이어가 앞으로 고를 선택지 번호를 차례로 준비한다 |

**가짜 월드**(`FakeWorld`)는 수직선 위의 액터 하나다. 한 틱은 스크립트(스케줄러) 다음에 월드가 목표 쪽으로 한 칸 움직이는 순서다.
그래서 틱 0 에 `WaitMoveTo(3)` 하면 틱 3 에 도착해 이어 돈다. 게임 없이 시간이 걸리는 호스트 함수를 틱 단위로 시험하려고 둔다.

## 오류

| 오류 | 언제 |
|---|---|
| 선언하지 않은 함수다 | 스크립트 함수에도 호스트에도 없는 이름 |
| `Max` 는 인자를 2개 받는다(받은 수: 1) | 인자 수가 다를 때 |
| `Log` 는 인자를 1개 이상 받는다(받은 수: 0) | 가변 인자 함수에 고정 인자가 모자랄 때 |
| 인자 타입이 맞지 않는다(기대: X, 받은 값: Y) | 인자 타입에 넣을 수 없는 값을 넘길 때 |
| void 함수는 값을 돌려주지 않는다 | `print` 처럼 반환 타입이 없는 함수의 값을 쓸 때 |
| 이미 있는 이름이다 | 호스트 함수 이름으로 변수·인자·함수를 선언할 때 |
| 속성에는 넣을 수 없다 / 속성은 괄호 없이 읽는다 | 속성에 대입할 때, 괄호를 붙여 부를 때 |
| (콜백의 메시지) | 런타임. 콜백이 오류를 돌려줄 때 |

## 아직 안 하는 것

| 것 | 언제 |
|---|---|
| 오버로드(같은 이름, 다른 인자 타입. 정수용 `Min`) | 정하지 않았다 |

## 커스텀 타입 바인딩 (`HostTypeTraits<T>`)

`loom::HostTypeTraits<T>` 를 특수화하면 엔진의 자체 벡터·문자열 타입(`FVector`, `FString` 등)을 래퍼 없이 `Bind`, `Property`, `ObjectBind`, `ObjectProperty` 에 바로 쓸 수 있다.

- `kSupported`, `kCanReturn`, `kType` (`HostType`)
- `FromValue(const Value&, const StringPool&)`
- `ToValue(const T&, StringPool&)`

## 호스트 enum (`Host::Enum` · `Host::AddEnum`)

C++ `enum` / `enum class` 나 정수 상수 묶음을 `host.Enum("SpikeState", {{"Retracted", SpikePhase::Retracted}, ...})` 로 등록하면, 스크립트에서 별도 `enum` 선언 없이 `SpikeState.Retracted` 처럼 컴파일 타임 `int` 상수로 바로 읽을 수 있다.

- 호스트 함수 및 다른 호스트 enum 과 이름이 겹칠 수 없으며, 스크립트에서 같은 이름의 `enum`·함수·전역 상수를 재선언하면 컴파일 오류다


## 호스트 매니페스트

`Host::ExportManifestJson()` 은 등록된 `enum`·함수 시그니처를 결정적 순서(등록 순서)의 JSON 으로 내보낸다. `Host::ImportManifestJson()` 은 이를 `Loom/Json.h` 로 읽어 컴파일·타입 검사 전용 `Host` 를 복원하며, 복원된 함수의 콜백은 호출 시 런타임 오류를 반환한다. `version` 은 1 이어야 하고, 함수 항목에서 빠진 선택 필드는 `HostFunction` 기본값이다. 잘못된 항목은 `functions[3].params[1]: 까닭` 처럼 자리를 붙여 거부하고, 실패하면 원래 `Host` 를 바꾸지 않는다. 함수 항목의 `paramNames` 는 인자 이름 배열이다(내보낼 때는 늘 적고, 읽을 때는 선택이며 수는 위 인자 이름 규칙대로 스크립트에 보이는 인자 수와 같아야 한다).
