# 스크립트와 상태

코드: [`Source/Loom/Parser.cpp`](../Source/Loom/Parser.cpp)(`ParseScript`, `ParseState`, `ParseHandler`, `ParseGo`),
[`Source/Loom/CompilerScript.cpp`](../Source/Loom/CompilerScript.cpp)(`MergeScript`, `CollectScript`, `CompileScripts`), [`Source/Loom/Compiler.cpp`](../Source/Loom/Compiler.cpp)(`CompileHandler`), [`Source/Loom/CompilerConst.cpp`](../Source/Loom/CompilerConst.cpp)(`FieldInitial`), [`Source/Loom/CompilerStmt.cpp`](../Source/Loom/CompilerStmt.cpp)(`GoStatement`),
[`Source/Loom/Scheduler.cpp`](../Source/Loom/Scheduler.cpp)(`SpawnScript`, `Transition`, `EnterState`), [`Include/Loom/Proto.h`](../Include/Loom/Proto.h)(`ScriptInfo`).
테스트: `Tests/Parser/scripts.loom`, `Tests/Compiler/scripts.loom`·`script_members.loom`·`script_handlers.loom`·`script_errors.loom`·`effects.loom`·`inherit.loom`·`inherit_errors.loom`, `Tests/Vm/scripts.loom`, `Tests/Tracks/scripts.loom`·`script_handlers.loom`·`inherit.loom`.

## 개념

게임 오브젝트 하나의 행동은 **상태 기계**로 적는다. 문은 닫힘·열림, 적은 순찰·추격·공격 상태가 있고, 한 번에 한 상태에 있다.
상태마다 들어갈 때(`enter`)와 나갈 때(`exit`) 할 일이 있고, `go` 로 다른 상태로 간다.

```
script Gate {
    int attempts = 0;

    initial state Closed {
        enter {
            attempts++;
            wait 10;
            if (attempts < 3) go Closed;
            go Open;
        }
        exit {
            Log("Closed 를 나간다({0})", attempts);
        }
    }

    state Open {
        enter { print("열렸다"); }
    }
}
```

- **스크립트**는 맨 바깥에 선언한다. 필드, 함수, 시그널, 모든 상태에 붙는 핸들러(`update`, `on`), 상태를 가진다
- **필드**는 인스턴스마다 따로 있고, 그 인스턴스의 모든 핸들러와 트랙이 함께 쓴다
- **상태**는 핸들러를 가진다. `initial` 이 붙은 상태에서 시작한다. 상태가 있으면 `initial` 이 꼭 하나 있어야 한다
- **`enter`** 는 트랙으로 돈다. 기다릴 수 있고, 본문에 `track` 블록을 둘 수 있다([`scheduler.md`](scheduler.md) "트랙 블록과 합류")
- **`update`** 는 매 틱 처음부터 끝까지 한 번 돈다. 기다릴 수 없고(`wait`·`track`·멈추는 호스트 함수), `go` 는 할 수 있다
- **`exit`** 는 그 자리에서 끝까지 돈다. 기다릴 수도, `go` 할 수도, `track` 블록을 쓸 수도, 멈추는 호스트 함수를 부를 수도 없다
- **`on 이벤트(인자) { … }`** 는 그 이벤트를 받으면 트랙으로 돈다([`events.md`](events.md))
- **`signal 이름;`** 은 그 인스턴스의 트랙끼리 때를 맞추는 표시다. `emit` 으로 켜고 `wait` 로 기다린다([`signals.md`](signals.md))
- **`go 상태;`** 는 그 인스턴스의 트랙을 모두 끊고 `exit` → 새 상태의 `enter` 순서로 돈다. 같은 상태로 가도 그렇다(`go Closed` 는 상태를 처음부터 다시)

## 필드

```
int attempts = 0;
float speed = 2 * 3;     6.0. 상수 식이면 된다
bool locked;             기본값 false
```

- **초기값은 상수 식이다.** 인스턴스를 만들 때 바로 채우므로 컴파일 타임에 계산한다(`FieldInitial`). 상수 접기를 끈 컴파일에서도 필드 초기값만은 접는다.
  레코드 행 참조·표 참조(`int[] pattern = NEAR;`) 필드는 초기값이 있어야 하고, 상수 배열 이름·`이름[상수]` 처럼 가리킬 표가 정해진 상수 식이어야 한다
- 타입을 적는다. `var` 는 쓸 수 없다(C# 의 필드와 같다). int 상수는 float 필드에 실수로 들어간다
- 핸들러 안에서 이름을 찾는 순서는 지역 변수 → 필드다. 지역 변수는 필드 이름과 겹칠 수 없다(가리기 금지). 필드는 함수·호스트 함수 이름과도 겹칠 수 없다
- 필드는 레지스터가 아니라 인스턴스에 산다. 읽을 때 `GETF`, 쓸 때 `SETF` 를 낸다

```
attempts++;       GETF  r0 0        ; attempts
                  LOADK r1 1
                  ADDI  r0 r0 r1
                  SETF  0 r0        ; attempts
int n = attempts; GETF  r0 0        ; attempts   (지역 변수 자리에 바로 꺼낸다)
```

지역 변수는 그 레지스터를 바로 피연산자로 쓰지만(`IsLocalName`), 필드는 임시에 꺼내야 한다. 그래서 식을 컴파일하는 곳에서 "이름이면 레지스터 그대로" 를
"지역 변수 이름이면 레지스터 그대로" 로 좁혔다. 필드 이름은 다른 식처럼 `CompileInto` 가 `GETF` 로 계산한다.

## 스크립트 안의 함수

```
script Patrol {
    int laps = 0;
    void Lap() {
        WaitMoveTo(2);
        WaitMoveTo(0);
        laps++;
        if (laps == 2) go Rest;
    }
    ...
}
```

- **그 스크립트 안에서만 보인다.** 핸들러, 그 안의 트랙 블록, 같은 스크립트의 다른 함수가 부를 수 있다. 맨 바깥 문장이나 다른 스크립트에서는 없는 이름이다.
  다른 스크립트에 같은 이름의 함수가 있어도 된다
- **필드를 읽고 쓰고 `go` 할 수 있다.** 부른 트랙 안에서 돌기 때문이다(`CALL` 은 같은 트랙에 프레임을 쌓을 뿐이다). 그래서 부른 트랙의 인스턴스 필드가 곧 그 함수의 필드다
- 기다릴 수 있다(색 없는 코루틴). 그런 함수는 `update`·`exit` 에서 부를 수 없다(아래 "멈출 수 있는 함수")
- 이름은 필드와 같은 이름 공간이다. 필드·맨 바깥 함수·호스트 함수 이름과 겹칠 수 없다
- 컴파일하면 보통 함수와 같은 `Proto` 이고 이름이 `Patrol.Lap` 이다. 맨 바깥 함수들 뒤에 번호를 받는다

## 모든 상태에 붙는 핸들러

상태 안이 아니라 **스크립트 바로 아래**에 둔 `update`·`on` 은 모든 상태에 붙는다. 어느 상태에서든 맞으면 체력이 깎이고, 체력이 0 이면 쓰러지는 것처럼
상태마다 되풀이해 적을 일을 한 번만 적는다.

```
script Enemy {
    int hp = 10;
    on Hit(int damage) { hp -= damage; }            모든 상태에서 받는다
    update { if (hp <= 0 && state != Dead) go Dead; } 모든 상태에서 돈다
    initial state Idle {
        on Hit(int damage) { hp -= damage * 2; }     Idle 에서는 이것이 받는다
    }
    state Dead {
        ignore Hit;                                  Dead 에서는 버린다
    }
}
```

- **`on X` 는 지금 상태의 것이 이긴다.** 지금 상태에 그 이벤트의 핸들러가 없을 때만 스크립트의 것이 받는다
- **`ignore X, Y;` 는 그 상태에서 스크립트의 `on X`·`on Y` 를 막는다.** 이벤트를 버리고 핸들러를 띄우지 않으므로 돌고 있는 같은 이벤트의 핸들러도 끊지 않는다.
  스크립트가 받지 않는 이벤트, 스크립트 바로 아래(상속을 펼친 조상 포함)에 `on` 이 없어 막을 것이 없는 이벤트(다른 상태에만 `on` 이 있을 때),
  같은 상태의 `on` 과 겹친 이벤트, 겹친 이름은 컴파일 오류다. 상태 안에만 둔다. `StateInfo::on` 의 그 칸이 `kIgnoredHandler` 다
- **`update` 는 둘 다 돈다.** 스크립트의 것이 먼저 돌고, 그다음 지금 상태의 것이 돈다. 스크립트의 것이 `go` 하면 그 틱에는 (새) 상태의 `update` 도 돌지 않는다.
  상태의 `update` 가 `go` 하면 트랙이 그 틱에 돌지 않는 것과 같은 모양이다
- 스크립트의 `update` 는 **`Dead` 에서도 돈다.** `if (hp <= 0) go Dead;` 만 적으면 `Dead` 에서 틱마다 다시 `go Dead` 해 `enter` 가 되풀이된다.
  위처럼 `state != Dead` 로 막는다. `state == 상태이름`·`state != 상태이름` 은 스크립트의 핸들러·함수·트랙 블록에서 쓸 수 있고, 상태 이름은 컴파일 타임에 검사한다(`ISSTATE`)
- `enter`·`exit` 는 스크립트 바로 아래에 둘 수 없다. 들어가고 나가는 것은 상태의 일이다
- 같은 이벤트는 스크립트의 것을 포함해 모든 상태에서 인자가 같아야 한다. 스크립트의 `update` 도 멈출 수 없다
- 핸들러가 띄운 트랙은 그 인스턴스의 것이라 `go` 하면 끊긴다. 스크립트의 핸들러도 같다
- 상태가 없는 스크립트도 스크립트의 핸들러로 돈다

컴파일하면 핸들러 함수의 이름은 `스크립트.update`, `스크립트.on 이벤트` 이고, `ScriptInfo::any` 에 상태와 같은 꼴(`StateInfo`)로 들어간다.
디스어셈블의 스크립트 표에는 `모든 상태 update f2 on Hit f1` 줄로 찍는다. 스케줄러는 이벤트를 처리할 때 지금 상태의 핸들러가 없으면 `any` 의 것을 쓰고(`DispatchEvents`),
`update` 는 `any` 의 것을 먼저 돌린 뒤 `go` 하지 않았으면 지금 상태의 것을 돌린다(`RunUpdate`).

## 상속

```
script Mob {
    int stun = 0.8s;
    on Hit(int damage) { go Stagger; }
    initial state Chase { }                     자손이 덮어쓴다
    state Stagger { enter { wait stun; go Chase; } }
}
script Slime : Mob {
    int stun = 0.9s;                            초기값만 바꾼다
    initial state Chase { update { … } }        상태를 통째로 바꾼다
}
```

- **컴파일 타임에 펼친다**(`MergeScript`). 뿌리 조상부터 차례로 멤버를 겹쳐 쌓아 보통 스크립트 하나를 만든다. 런타임 디스패치가 없고 `ScriptInfo`·직렬화·핫 리로드는 상속을 모른다
- **같은 자리면 덮어쓴다.** 필드·함수·상태는 이름, 스크립트 바로 아래의 `update`·`on` 은 종류(와 이벤트 이름)가 같은 자리다. 자리 순서(필드 번호·상태 번호)는 조상의 것이고 새 멤버는 뒤에 붙는다
- 필드는 타입이, 함수는 인자·반환 타입이 같아야 한다. 상태와 핸들러는 통째로 바뀐다(핸들러끼리 섞지 않는다). 시그널·상수의 이름이 겹치면 오류다
- **조상의 핸들러·함수는 자손마다 다시 컴파일한다.** 그래서 조상이 쓴 `go Chase`, 필드, 스크립트 함수 호출이 자손의 것을 가리킨다. 같은 자리에서 나는 진단은 한 번만 알린다
- **처음 상태:** 어느 층이 `initial` 을 적으면 그 층의 것이 처음 상태다. 적지 않은 층은 조상의 처음 상태를 물려받는다(덮어쓴 상태여도 그 자리가 처음 상태다)
- 조상은 선언 순서·파일과 상관없이 이름으로 찾는다. 조상도 그 자체로 보통 스크립트로 컴파일된다

## 호스트 속성

```
int here = Position;      CALLHOST r0 0 h10     ; Position
```

호스트가 `Property` 로 건 함수는 괄호 없이 이름으로 읽는다. 인자 없는 호스트 함수 호출이다([`host.md`](host.md) "속성").
이름은 **지역 변수 → 필드 → 호스트 속성** 순서로 찾는다. 속성에는 넣을 수 없고(`속성에는 넣을 수 없다`), 괄호를 붙여 부르면 오류다(`속성은 괄호 없이 읽는다`).

호스트 함수는 부른 트랙의 인스턴스 번호를 `HostCall::self` 로 받는다. 그래서 `Health` 처럼 수신자를 안 적은 속성이 "이 스크립트가 붙은 오브젝트의 것" 이 된다.

## 멈출 수 있는 함수

`update` 와 `exit` 는 멈출 수 없고, `exit` 는 `go` 도 할 수 없다. 본문에 `wait` 를 직접 쓰는 것만 막아서는 모자란다. 함수를 거치면 되기 때문이다.

```
void Sleep() { wait 1; }
void Deep() { Sleep(); }
...
update { Deep(); }     오류: update 에서는 멈출 수 있는 함수를 부를 수 없다: Deep → Sleep → wait
```

그래서 컴파일러는 함수마다 두 성질을 정한다(`InferEffects`).

| 성질 | 직접 그런 경우 | 막는 곳 |
|---|---|---|
| 멈출 수 있다(`mayWait`) | `wait`, 멈추는 호스트 함수(`WaitMoveTo`) | `update`·`exit` 에서 부르기 |
| go 할 수 있다(`mayGo`) | `go` | `exit` 에서 부르기 |

1. **직접 효과를 모은다**(`CollectEffects`). 함수 본문의 문장과 식을 모두 훑어 `wait`·`go`·멈추는 호스트 함수 호출을 찾고, 부르는 스크립트 함수를 목록에 적는다
2. **퍼뜨린다.** 부르는 함수 중 하나가 그 성질이면 이 함수도 그렇다. 더 바뀌는 것이 없을 때까지 함수 목록을 되풀이해 돈다(**고정점**)

- **재귀가 있어도 끝난다.** 성질은 거짓에서 참으로만 바뀌고 함수 수가 유한하므로, 되풀이할 때마다 적어도 하나가 바뀌거나 멈춘다.
  멈추지 않는 재귀(`Loop(n - 1)`)는 그대로 멈추지 않는 함수다
- **까닭의 길을 남긴다.** 부른 함수 때문에 그 성질이 되면 그 함수를 적어 둔다(`waitVia`). 오류는 그것을 따라가 `Deep2 → Deep → Sleep → wait` 처럼 보인다.
  적어 두는 것은 이미 그 성질인 함수뿐이라 길은 돌지 않고 직접 까닭에서 끝난다
- 보수적인 분석이다. 실제로는 기다리지 않는 갈래에 있는 `wait`(`if (false) wait 1;`)도 "멈출 수 있다" 로 친다. 구조만 보는 "모든 경로에서 값을 돌려줘야 한다" 와 같은 태도다
- 함수가 값이 아니라서(변수에 담거나 넘길 수 없다) 모든 호출의 대상을 컴파일 타임에 안다. 그래서 이 분석으로 빠짐없이 막힌다.
  VM 의 `update`·`exit` 트랙은 그래도 멈추려 하면 컴파일러의 버그로 보고 예외를 던진다

## 컴파일

두 단계로 컴파일한다([`calls.md`](calls.md) "두 단계로 컴파일한다").

1. **모은다**(`CollectScript`). 스크립트마다 이름, 필드(이름·번호·타입), 함수, 상태 이름을 모은다. 핸들러가 다른 상태로 `go` 하거나
   뒤에 선언한 함수를 부르려면 미리 알아야 한다
2. **컴파일한다**(`CompileScripts`). 필드 초기값을 계산하고, 핸들러를 하나씩 함수(`Proto`, `kind = Handler`)로 컴파일한다.
   핸들러 본문은 main 의 맨 바깥 문장들처럼 컴파일한다(`CompileBody`: `track` 블록과 `JOIN`)

결과는 `Module::scripts` 의 `ScriptInfo` 다.

```cpp
struct ScriptInfo {
    std::string name;
    std::vector<FieldInfo> fields;   // 이름, 타입, 초기값
    std::vector<StateInfo> states;   // 이름, enter·exit·update·on 핸들러의 함수 번호(없으면 -1)
    std::vector<EventInfo> events;   // 받는 이벤트의 이름과 인자 타입(events.md)
    std::vector<std::string> signals;   // 시그널 이름(signals.md)
    std::vector<ConstantInfo> constants;   // 스크립트 const(아래 "상수 읽기")
    int initial;
};
```

- 핸들러 안의 `track` 블록도 그 스크립트를 안다. 필드를 읽고 쓰고, `go` 할 수 있다
- `go` 는 상태 번호를 담은 `GO n` 이다. 스크립트 핸들러(와 그 트랙 블록) 밖에서는 컴파일 오류다
- 디스어셈블은 끝에 스크립트 표(필드와 초기값, 상태와 핸들러 함수 번호)를 붙인다

### 상수 읽기

컴파일러는 `const` 를 쓰인 자리에 인라인하지만, 호스트·테스트가 스크립트의 수치를 원본에서 읽도록 맨 바깥과 스크립트의 상수를 모듈에도 남긴다(`ConstantInfo`).

```cpp
struct ConstantInfo {
    std::string name;
    ValueType type;   // 스칼라는 값의 타입, 상수 배열은 요소 타입
    Value value;      // 스칼라 값. 상수 배열이면 nil
    int array;        // 상수 배열이면 Module::arrays 의 번호, 스칼라면 -1
};
```

- **`Module::FindConstant(이름)`** 은 맨 바깥 상수를, **`ScriptInfo::FindConstant(이름)`** 은 스크립트 상수를 찾는다(없으면 `nullptr`). 상수 배열의 요소는 `Module::ArrayOf(상수)` 로 읽는다
- 스크립트 상수는 상속을 펼친 결과라 조상의 상수도 들어 있다. 목록 순서는 스칼라 다음에 배열이고, 각각 선언 순서(조상 것이 앞)다
- 값은 접은 결과다. enum 상수는 `int`, 초 리터럴(`0.5s`)은 틱 수 `int` 다
- 레코드 상수·레코드 배열, 언어 내장 `TickRate`, 지역 상수는 남기지 않는다
- 직렬화에 함께 실리고, 역직렬화 검증이 값 타입과 배열 번호·요소 타입을 본다([`serialization.md`](serialization.md))

## 실행: 인스턴스와 상태 전환

```cpp
struct Instance {
    int script;
    std::vector<Value> fields;   // 그 인스턴스의 트랙들이 포인터로 함께 쓴다
    std::vector<char> signals;   // 시그널마다 켜짐(1)·꺼짐(0). 필드처럼 함께 쓴다
    int state;
};
```

- **`SpawnScript(n)`**·**`SpawnScript(이름)`** 이 인스턴스를 만든다. 필드를 초기값으로 채우고 initial 상태의 `enter` 를 트랙으로 띄운다. 호스트는 게임 오브젝트마다 이것을 부른다
- **`SpawnScript(n, fields)`**·**`SpawnScript(이름, fields)`** 는 `FieldInit{이름, 값}` 목록으로 초기 필드값을 덮어써 인스턴스를 만든다(`SpawnResult{instance, error}`). `int` 값은 `float` 필드에 실수로 들어가고, 문자열은 `StringPool` 에 인터닝된다. 없는 스크립트·필드, 타입 불일치, 중복 지정, 빈 문자열 포인터가 있으면 인스턴스를 만들지 않고 오류를 돌려준다
- **`StateNameOf(instance)`**·**`ScriptNameOf(instance)`** 로 인스턴스의 현재 상태·스크립트 이름을 읽고, `Module::FindScript`·`ScriptInfo::FindState`·`FindField` 로 이름 기반 번호를 찾는다
- **`GetField(instance/handle, name)`**·**`SetField(instance/handle, name, value, &error)`** 로 실행 중인 인스턴스의 필드를 C++ 에서 읽고 쓴다(`int` → `float` 승격, `nil` → 빈 핸들 허용)
- **`Despawn(instance)`** 가 인스턴스를 파괴한다. 그 인스턴스의 트랙과 대기 이벤트를 모두 끊고(끊긴 트랙과 돌고 있던 `update` 의 defer 가 돈다) 지금 상태의 `exit` 를 돌린 뒤 틱 끝에 정리한다. 살아 있는지는 `IsAlive(instance)` 로 본다
  - 틱 밖에서 부르면 바로 정리한다. 다만 defer·`exit` 안에서 또 `Despawn` 하면(다른 오브젝트든 자기든) 가장 바깥 `Despawn` 이 끝날 때 정리한다. 바깥이 아직 트랙 목록과 그 인스턴스의 필드로 돌고 있기 때문이다
  - `exit` 가 자기를 `Despawn` 해도 `exit` 는 한 번만 돈다(`Instance::exiting`). 파괴된 인스턴스의 트랙이 마저 돌다 `go` 해도 전환하지 않는다
- **`KillAll()`** 은 모든 트랙을 끊고 멈춘 호스트 함수의 `onCancel` 을 부른다(defer·`exit` 는 돌리지 않는다). 스케줄러를 버리거나 바꾸기 전에 부른다. 소멸자는 `onCancel` 을 부르지 않는다
- 트랙 목록은 `std::deque` 다. 트랙이 도는 도중에 호스트 함수가 `SpawnScript` 로 트랙을 붙여도 돌던 트랙은 제자리에 있다
- **트랙은 인스턴스에 속한다.** 트랙마다 인스턴스 번호와 필드 포인터(`TrackOwner`)를 갖는다. `track` 블록이 띄운 트랙은 부모의 것을 물려받는다
- **`update`** 는 틱마다 트랙들보다 먼저, 인스턴스를 만든 순서대로 돈다(`RunUpdate`). 멈출 수 없으니 트랙 목록에 넣지 않고 그 자리에서 끝까지 돌린다.
  이번 틱에 상태에 들어온 인스턴스(초기 상태 진입·`go` 전환·`update` 중 새로 만든 인스턴스)는 건너뛰어 `enter` 가 먼저 돌고, `update` 는 다음 틱부터 돈다.
  `go` 하면 상태를 바꾸므로 그 상태의 트랙은 끊겨 그 틱에 돌지 않는다. "맞으면 끊는다" 를 `update` 의 조건 하나로 적는 것이 이 순서 덕분이다
- **`GO`** 를 만나면 트랙은 갈 상태를 남기고 `Going` 으로 돌아간다. 스케줄러가 바꾼다(`Transition`)

```
Transition(인스턴스, 새 상태):
    그 인스턴스의 트랙을 모두 끊는다(go 한 트랙도, 합류에서 기다리던 enter 도). 나중에 만든 트랙부터 걸린 defer 를 돌린다(defer.md)
    defer 가 자기를 Despawn 했으면 여기서 그친다(exit 는 Despawn 이 돌렸다)
    지금 상태의 exit 를 그 자리에서 끝까지 돌린다(트랙 목록에 넣지 않는다)
    시그널을 모두 끈다(signals.md)
    상태 = 새 상태
    새 상태의 enter 를 트랙으로 띄운다     ← 같은 틱 이번 바퀴에 돈다(뒤에 붙으므로)
```

- **끊긴 트랙**은 다시 돌지 않는다(`killed`). 끝난 것으로 쳐서 스케줄러가 기다리지 않는다
- **`update` 가 `go` 하면** 상태를 바꾸기 전에 그 `update` 에서 건 defer 를 돌린다. `update` 는 트랙 목록에 없는 임시 트랙이라 `Transition` 이 끊지 않기 때문이다
- **`update`·`exit` 는 멈출 수 없는 트랙**(`TrackMode::Update`·`Exit`)으로 돈다. 멈추는 것(`exit` 는 `go` 도)은 함수를 거치는 것까지 컴파일러가 막는다
  ("멈출 수 있는 함수"). 그래도 멈추려 하면 컴파일러의 버그로 보고 예외를 던진다
- 한 틱에 두 트랙이 `go` 하면 먼저 도는(번호가 앞선) 트랙의 전환이 다른 트랙을 끊으므로 뒤의 것은 돌지 않는다. 순서가 정해져 있어 결정적이다

## 테스트에서 돌리기

`loom run`·`loom ticks` 와 테스트 묶음은 파일의 스크립트마다 인스턴스를 하나씩 만들고(선언한 순서), 그다음 맨 바깥 문장들(main)을 돌린다.
스크립트는 끝나지 않으므로 **main 이 끝나면 멈춘다.** 그래서 스크립트 테스트는 main 에 `wait 40;` 처럼 돌릴 시간을 적는다.

```
[0] int 1
[10] Closed 를 나간다(1)
[10] int 2
…
[30] string "열렸다"
[40] 끝
```

## 오류

| 오류 | 언제 |
|---|---|
| script 는 맨 바깥에서만 선언할 수 있다 | 블록·함수 안의 `script` |
| 스크립트에는 필드, 함수, 상태만 둘 수 있는데 … | 스크립트 안의 다른 문장 |
| 상태에는 핸들러(enter, exit, update, on)와 ignore 만 둘 수 있는데 … | 상태 안의 다른 문장 |
| ignore 는 상태 안에만 둘 수 있다 | 스크립트 바로 아래의 `ignore` |
| 받지 않는 이벤트는 무시할 수 없다 / 스크립트 바로 아래에 on 이 없는 이벤트는 무시할 수 없다 / 이미 무시한 이벤트다 / on X 핸들러가 있는 상태에서는 X 를 무시할 수 없다 | `ignore` |
| 없는 스크립트다 / 상속이 돈다 | 조상 이름 |
| 필드 X 의 타입이 상속한 것과 다르다 / 함수 X 의 인자·반환 타입이 상속한 것과 다르다 | 덮어쓰는 필드·함수 |
| initial 상태가 없다 / 둘 이상이다 | |
| 이미 있는 이름이다 / 상태다 / 핸들러다 | 겹치는 스크립트·필드·상태 이름, 한 상태의 같은 핸들러 둘 |
| 필드에는 var 를 쓸 수 없다 | |
| 필드 초기값은 상수여야 한다 | |
| 레코드 변수는 초기값이 있어야 한다 / int[] 변수는 초기값이 있어야 한다 | 초기값 없는 레코드 행 참조·표 참조 필드(타입 이름이 들어간다) |
| 없는 상태다 | `go` 의 상태 이름이 없을 때 |
| go 는 스크립트의 핸들러 안에서만 쓸 수 있다 | main·함수의 `go` |
| state 비교는 스크립트 안에서만 쓸 수 있다 | 스크립트 밖의 `state == ...` |
| exit·update 에서는 기다릴 수 없다 / track 블록을 쓸 수 없다 / 멈추는 호스트 함수를 부를 수 없다 | `exit`·`update` 본문 |
| exit·update 에서는 멈출 수 있는 함수를 부를 수 없다: 길 | 멈출 수 있는 스크립트 함수를 부를 때 |
| exit 에서는 go 할 수 없다 / go 할 수 있는 함수를 부를 수 없다: 길 | `exit` 본문의 `go`, go 할 수 있는 함수를 부를 때 |
| 속성에는 넣을 수 없다 / 속성은 괄호 없이 읽는다 | 호스트 속성에 대입, `Position()` |
| 핸들러는 값을 돌려줄 수 없다 | 핸들러의 `return 값;`. `return;` 은 그 트랙을 끝낸다 |
| 없는 스크립트/필드, 필드 중복 지정, 필드 타입 불일치 | `SpawnScript(..., fields)` 로 초기 필드값을 넘길 때 |

## 아직 안 하는 것

| 것 | 언제 |
|---|---|
| 태그 | 정하지 않았다 |
