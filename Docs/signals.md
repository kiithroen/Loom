# 시그널

코드: [`Source/Loom/Parser.cpp`](../Source/Loom/Parser.cpp)(`ParseScriptMember` 의 `signal`, `emit` 문장), [`Source/Loom/CompilerStmt.cpp`](../Source/Loom/CompilerStmt.cpp)(`EmitStatement`, `WaitStatement`, `FindSignal`),
[`Source/Loom/Vm.cpp`](../Source/Loom/Vm.cpp)(`EMIT`, `WAITS`), [`Source/Loom/Scheduler.cpp`](../Source/Loom/Scheduler.cpp)(`Runnable`, `Transition`).
테스트: `Tests/Parser/scripts.loom`, `Tests/Compiler/signals.loom`·`script_errors.loom`, `Tests/Tracks/signals.loom`.

## 개념

한 상태 안의 트랙들이 서로 때를 맞출 때 쓴다. 컷신에서 플레이어와 동료가 각자 자리로 걸어간 뒤 둘 다 도착해야 다음 연출로 넘어가는 식이다.
트랙은 상대가 언제 도착할지 모르니, 도착하면 **표시를 켜고** 상대의 표시가 켜질 때까지 **기다린다**.

```
script Scene {
    signal PlayerReady;
    signal SullyReady;
    initial state Play {
        enter {
            track { WaitMoveTo(10); emit PlayerReady; wait SullyReady; print("플레이어 출발"); }
            track { WaitMoveTo(20); emit SullyReady;  wait PlayerReady; print("설리 출발"); }
        }
    }
}
```

- `signal 이름;` 은 스크립트 멤버다. 인스턴스마다 켜짐·꺼짐 하나를 갖는다
- `emit 이름;` 은 켠다. 그 스크립트의 핸들러·트랙 블록·함수 어디서나 쓴다. 멈추지 않으므로 `update`·`exit` 에서도 쓸 수 있다
- `wait 이름;` 은 켜질 때까지 멈춘다. **이미 켜져 있으면 바로 지나간다**
- **켜지면 상태를 나갈 때까지 켜진 채다.** 그래서 누가 먼저 도착하든 순서에 상관없이 맞는다. 위에서 플레이어가 먼저 켜고 기다리면
  설리가 켤 때 풀리고, 설리는 이미 켜진 `PlayerReady` 를 바로 지나간다. 둘 다 같은 틱에 출발한다
- 끄는 문장은 없다. `go` 로 상태를 바꾸면(같은 상태로 다시 들어가도) 모두 꺼진다

이벤트와 다른 점:

| | 이벤트 | 시그널 |
|---|---|---|
| 누가 일으키나 | 호스트(바깥) | 같은 인스턴스의 스크립트 |
| 받는 쪽 | 상태의 `on` 핸들러가 새 트랙으로 돈다 | 기다리던 트랙이 이어 돈다 |
| 남는가 | 받지 않는 상태면 버린다 | 상태를 나갈 때까지 켜진 채 |
| 되풀이 | 올 때마다 핸들러가 돈다 | 한 번 켜지면 끝이다 |

되풀이되는 일은 시그널이 아니라 이벤트로 적는다([`events.md`](events.md)).

## 이름

시그널 이름은 필드·함수·호스트 함수와 같은 이름 공간이다. 겹칠 수 없고 지역 변수도 시그널 이름을 쓸 수 없다.
그래서 `wait 이름;` 에서 이름이 시그널이면 시그널 대기, 아니면 틱 수다. 헷갈릴 일이 없다.

시그널은 값이 아니다. 식에 쓰면(`bool b = Ready;`) 컴파일 오류다.

## 컴파일

- `CollectScript` 가 시그널 이름을 모아 번호를 매긴다(선언 순서). `ScriptInfo::signals` 에 이름이 들어간다
- `emit 이름;` → `EMIT 번호`. `wait 이름;` → `WAITS 번호`(`WaitStatement` 가 이름을 먼저 시그널에서 찾는다)
- `wait 시그널` 도 `wait` 이므로 멈출 수 있는 함수의 추론에 그대로 잡힌다. `update`·`exit` 에서 직접 쓰거나 그런 함수를 부르면 오류다([`scripts.md`](scripts.md) "멈출 수 있는 함수")
- 디스어셈블은 명령 뒤에 시그널 이름을, 스크립트 표에 `시그널 번호 이름` 줄을 붙인다

```
0000  14:21  WAITS     0           ; Ready
0001  14:33  EMIT      1           ; Arrived
...
== 스크립트 Sully
필드 0 int count = 0
시그널 0 Ready
시그널 1 Arrived
```

## 실행

- 인스턴스가 시그널 칸(`Instance::signals`, 시그널마다 0 또는 1)을 갖는다. 트랙은 필드처럼 `TrackOwner::signals` 포인터로 이것을 함께 쓴다
- `EMIT b` 는 칸 `b` 를 켠다. `WAITS b` 는 켜져 있으면 지나가고, 아니면 `pc` 와 시그널 번호를 남기고 `SignalWaiting` 으로 돌아간다
- 스케줄러는 돌 트랙을 고를 때 `SignalWaiting` 트랙이 기다리는 칸이 켜졌는지 본다(`Runnable`). 켜졌으면 이어 돈다
- 같은 틱 안에서도 풀린다. 앞 번호 트랙이 기다리고 뒤 번호 트랙이 켜면, 스케줄러가 한 바퀴 더 돌 때 앞 트랙이 이어 돈다([`scheduler.md`](scheduler.md) "여러 바퀴 도는 까닭")
- `Transition` 은 `exit` 를 돈 뒤, 새 상태로 들어가기 전에 칸을 모두 끈다. `exit` 가 켠 시그널도 새 상태에는 남지 않는다

```
틱 0  enter: emit Done; wait 1;
틱 1  go A → 시그널이 꺼진다. 새 enter 의 트랙 블록이 wait Done 으로 멈춘다
틱 4  다른 트랙 블록이 emit Done → 같은 틱에 기다리던 트랙이 이어 돈다
```

## 오류

| 오류 | 언제 |
|---|---|
| 없는 시그널이다: X | `emit` 의 이름이 그 스크립트의 시그널이 아닐 때 |
| emit 은 스크립트 안에서만 쓸 수 있다 | 스크립트 밖(main, 맨 바깥 함수)의 `emit` |
| 시그널은 값이 아니다: X | 식에 시그널 이름을 쓸 때 |
| 이미 있는 이름이다: X | 시그널 이름이 필드·함수와 겹치거나, 지역 변수가 시그널 이름을 쓸 때 |
| update 에서는 기다릴 수 없다 (exit 도 같다) | `update`·`exit` 의 `wait 시그널` |

`wait 이름;` 에서 이름이 시그널도 변수도 아니면 틱 수로 보고 "선언하지 않은 이름이다" 가 난다.
