# 이벤트

코드: [`Source/Loom/Parser.cpp`](../Source/Loom/Parser.cpp)(`ParseHandler` 의 `on`), [`Source/Loom/CompilerScript.cpp`](../Source/Loom/CompilerScript.cpp)(`EventIndex`), [`Source/Loom/Compiler.cpp`](../Source/Loom/Compiler.cpp)(`CompileHandler`),
[`Source/Loom/Scheduler.cpp`](../Source/Loom/Scheduler.cpp)(`SendEvent`, `DispatchEvents`). 테스트: `Tests/Compiler/events.loom`, `Tests/Compiler/script_errors.loom`, `Tests/Tracks/events.loom`.

## 개념

게임 오브젝트는 바깥에서 일어난 일에 반응한다. 맞았다, 문을 찼다, 플레이어가 다가왔다. 이것을 **이벤트**로 받는다.
상태마다 받는 이벤트와 하는 일이 다르다. 문은 잠긴 상태에서 차이면 실패 연출을, 열린 상태에서는 아무것도 하지 않는다.

```
script Target {
    int hp = 10;
    initial state Alive {
        on Hit(int damage) {
            hp -= damage;
            if (hp <= 0) go Dead;
        }
    }
    state Dead {
        on Hit(int damage) { print("이미 쓰러졌다"); }
    }
}
```

- `on 이벤트 { … }` 또는 `on 이벤트(타입 인자, …) { … }`. 인자에는 타입을 적는다
- **같은 이벤트는 스크립트 안의 모든 상태에서 인자가 같아야 한다.** 보내는 쪽은 상태를 모르고 이벤트를 보내기 때문이다
- 핸들러는 `enter` 처럼 트랙으로 돈다. 기다릴 수 있고, `go` 할 수 있고, 본문에 `track` 블록을 둘 수 있다. 값은 돌려줄 수 없다
- 한 상태에 같은 이벤트의 핸들러는 하나다. 인자 이름은 필드와 겹칠 수 없다
- 스크립트 바로 아래에 둔 `on` 은 모든 상태에 붙는다. 지금 상태에 그 이벤트의 핸들러가 없을 때 받는다([`scripts.md`](scripts.md) "모든 상태에 붙는 핸들러")

## 보내기

이벤트를 보내는 것은 호스트다. 게임이 충돌·입력·트리거를 감지해 그 오브젝트의 스크립트 인스턴스에 보낸다.

```cpp
enum class SendStatus { Queued, Ignored, Error };
struct SendResult { SendStatus status; std::string error; bool Ok() const; };

SendResult Scheduler::SendEvent(int instance, std::string_view event, std::span<const Value> args);
```

- **보낸 이벤트는 쌓였다가 다음 Tick 처음에 처리된다.** 틱 안에서 보낸 것(스크립트가 테스트 호스트의 `Send` 로 보낸 것도)은 다음 틱에 간다
- **인자 타입은 보낼 때 맞춰 본다.** 호스트가 준 값이라 컴파일 타임에 모르기 때문이다. int 는 float 인자에 실수로 들어간다.
  그 스크립트가 선언하지 않은 이벤트면 `Ignored`(정상 무시), 없는 인스턴스이거나 인자 수·타입이 틀리면 `Error` 와 오류 메시지를 돌려준다. 스크립트 안의 모든 식이 정적 타입이고,
  실행 중에 타입을 보는 곳은 이렇게 호스트와 만나는 경계뿐이다
- 테스트 호스트의 `Send(대상, 이벤트, 인자…)` 가 이것을 부른다. 대상은 인스턴스 번호(`ObjectId`)다. 오류면 그 호출 자리의 런타임 오류가 된다

## 처리: 이벤트 → update → 트랙

한 틱은 **이벤트 처리 → `update` → 트랙 재개** 순서다([`language.md`](language.md) "실행 모델").

```
DispatchEvents:
    쌓인 이벤트를 보낸 순서대로:
        지금 상태가 그 이벤트를 ignore 로 막았으면 버린다
        지금 상태에 그 이벤트의 on 핸들러가 없으면 스크립트 바로 아래의 것을 쓰고, 그것도 없으면 버린다
        같은 이벤트의 핸들러(와 그 트랙 블록)가 돌고 있으면 끊는다      ← 재시작
        핸들러를 트랙으로 만들고 인자를 r0.. 에 넣어 그 자리에서 첫 대기까지 돌린다
```

- **`ignore` 로 막은 상태면 버린다.** 스크립트 바로 아래의 `on` 으로 넘기지 않는다([`scripts.md`](scripts.md) "모든 상태에 붙는 핸들러")
- **받지 않는 상태면 버린다.** 쌓아 두었다가 나중 상태에 주지 않는다. "지금" 받을 수 있는 이벤트만 의미가 있기 때문이다
- **재시작:** 같은 이벤트가 다시 오면 그 이벤트의 핸들러가 아직 돌고 있을 때 끊고 새 인자로 처음부터 돈다. 트랙마다 어느 이벤트의 핸들러인지 적어 두고
  (`Entry::event`, `track` 블록이 띄운 트랙도 물려받는다) 그것을 모두 끊는다. 끊긴 핸들러에 걸린 defer 는 새 핸들러보다 먼저 돈다([`defer.md`](defer.md)). 다른 이벤트의 핸들러는 그대로다
- **그 자리에서 첫 대기까지 돌린다.** 그래서 한 틱에 같은 이벤트가 둘 와도 둘 다 돈다. 끊기는 것은 기다리고 있던(아직 끝나지 않은) 핸들러뿐이다.
  `Hit` 둘이 한 틱에 오면 두 번 맞는다. 앞 핸들러가 `go` 하면 뒤 이벤트는 새 상태의 핸들러가 받는다
- 끊기면 안 되는 일은 그 이벤트를 받지 않는 상태로 `go` 해서 처리한다([`language.md`](language.md))
- 같은 인스턴스의 트랙끼리 때를 맞추는 것은 이벤트가 아니라 시그널이다([`signals.md`](signals.md))
- 핸들러를 트랙으로 만드는 것은 트랙 블록과 같다. 인자를 넘길 변수처럼 `r0..` 에 복사한다(`Track` 의 `captured`)

```
Send(0, "Knock", 1);   틱 1: Knock(1) 핸들러가 트랙 블록을 띄우고 3 틱을 기다린다
wait 2;
Send(0, "Knock", 2);   틱 3: Knock(1) 핸들러와 그 트랙 블록이 끊기고 Knock(2) 가 처음부터 돈다
                       틱 6: "노크 2 에 답한다"
```

## 컴파일

- on 핸들러는 다른 핸들러처럼 함수 하나(`Proto`, 이름 `Target.Alive.on Hit`)다. 인자는 함수 인자처럼 `r0` 부터 지역 변수가 된다
- 스크립트마다 **이벤트 표**(`ScriptInfo::events`: 이름과 인자 타입)를 만든다. 처음 나온 순서다. 상태마다 이벤트 번호별 핸들러(`StateInfo::on`, 없으면 -1)를 둔다
- 같은 이벤트가 다른 상태에서 다른 인자로 나오면 오류다(`EventIndex`)

```
== 스크립트 Target
필드 0 int hp = 10
이벤트 0 Hit(int)
이벤트 1 Heal(float)
상태 0 Alive (initial) enter - exit - update - on Hit f1 on Heal f3
상태 1 Dead enter - exit - update - on Hit f4
```

## 오류

| 오류 | 언제 |
|---|---|
| 이벤트 X 의 인자가 다른 상태의 것과 다르다 | 컴파일. 같은 이벤트의 인자 타입이 상태마다 다를 때 |
| 이미 있는 핸들러다: on X | 컴파일. 한 상태에 같은 이벤트 핸들러가 둘일 때 |
| 이벤트 인자로 레코드를 쓸 수 없다 / 이벤트 인자로 표를 쓸 수 없다 | 컴파일. 인자 타입이 레코드 행 참조·표 참조(`int[]`)일 때 |
| 이미 있는 이름이다 | 컴파일. 인자 이름이 필드와 겹칠 때 |
| S 스크립트는 받지 않는 이벤트다: X | 보낼 때. 어느 상태에도 그 이벤트의 핸들러가 없을 때 |
| X 이벤트는 인자를 n개 받는다 / 인자 타입이 맞지 않는다 | 보낼 때 |
| 없는 인스턴스다 | 보낼 때 |

## 아직 안 하는 것

없다. 스크립트 간 오브젝트 핸들 이벤트 전송은 [`handles.md`](handles.md)를 본다.
