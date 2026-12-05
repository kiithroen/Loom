# defer

코드: [`Source/Loom/Parser.cpp`](../Source/Loom/Parser.cpp)(`ParseDefer`), [`Source/Loom/CompilerStmt.cpp`](../Source/Loom/CompilerStmt.cpp)(`DeferStatement`, `CompileDefer`, `CompileStatements`, `JumpStatement`),
[`Source/Loom/Vm.cpp`](../Source/Loom/Vm.cpp)(`DEFER`·`UNDEFER`·`RETURN`, `RunDefer`, `Cut`, `Unwind`), [`Source/Loom/Scheduler.cpp`](../Source/Loom/Scheduler.cpp)(`Kill`, `KillTracks`, `RunUpdateHandler`).
테스트: `Tests/Parser/defer.loom`, `Tests/Compiler/defer.loom`, `Tests/Compiler/defer_errors.loom`, `Tests/Tracks/defer.loom`.

## 개념

`defer 문장;` 은 **둘러싼 블록을 어떻게 나가든** 그 문장을 돌린다. 켠 것을 끄는 정리를 켠 자리 바로 옆에 적는다.

```
void Telegraph(int ticks)
{
    SetTelegraph(true);
    defer SetTelegraph(false);   끝까지 기다렸든, 경직·사망으로 끊겼든 끈다
    wait ticks;
}
```

이것이 없으면 정리를 그 상태의 `exit` 에 따로 적어야 하고, 같은 일을 하는 상태마다 되풀이된다.

- 본문은 문장 하나다. 블록(`defer { … }`)이어도 된다
- **블록의 문장 목록에 바로 둔다.** `if (c) defer X;` 처럼 몸통 자리에 두면 오류다. 그 블록이 어디까지인지가 흐려진다
- 한 블록에 여럿 걸면 **나중에 건 것부터** 돈다
- 본문은 **멈출 수도 `go` 할 수도 `return` 할 수도 없다**(함수를 거쳐도). `track` 블록도 쓸 수 없다. 끊기는 중에 돌기 때문이다
- 바깥 지역 변수는 **돌 때의 값**을 읽고, 바꿀 수 없다. 필드와 호스트 함수는 그대로 쓴다
- 핸들러·트랙 블록·`update`·`exit`·함수·`main` 어디서나 쓸 수 있다

## 언제 도나

| 블록을 나가는 길 | 도는 defer |
|---|---|
| 블록 끝까지 돌았다 | 그 블록에서 건 것 |
| `break`·`continue` | 빠져나가는 블록들에서 건 것 |
| `return` | 그 함수에서 건 것 모두 |
| `watch` 가 끊었다 | 그 `watch` 안에서 건 것. 몸통이 부른 함수 몇 단 안쪽에서 건 것도 포함한다 |
| `go`·같은 이벤트의 재시작·`Despawn` 으로 트랙이 끊겼다 | 그 트랙에 걸린 것 모두. 그다음에 `exit` 가 돈다 |
| `update` 가 `go` 했다 | 그 `update` 에서 건 것. 그다음에 상태가 바뀐다 |
| 트랙이 런타임 오류로 멈췄다 | 돌지 않는다 |
| `KillAll`(스케줄러를 버리거나 모듈을 바꿀 때) | 돌지 않는다. `exit` 도 돌지 않는다 |

- **트랙 하나 안에서는 안쪽 것부터** 돈다. 함수 안에서 멈춘 채 끊기면 그 함수의 것, 부른 쪽의 것 순서다
- **여러 트랙을 함께 끊으면 나중에 만든 트랙부터** 푼다. 핸들러의 트랙 블록이 핸들러 본문보다 먼저다
- `Despawn` 으로 끊길 때도 끝까지 돈다. 파괴되는 중인 오브젝트의 호스트 함수도 부른다
- **트랙이 자기 오브젝트를 `Despawn` 하면**(호스트 함수로, 또는 defer·`update`·watch 조건 안에서) 그 트랙의 남은 defer 가 `exit` 보다 먼저 돌고,
  트랙은 그 자리에서 끝난다. `Despawn` 뒤의 문장, 부른 쪽으로 돌아간 뒤의 문장, watch 몸통이나 `else` 는 돌지 않는다.
  다만 `Despawn` 을 부른 defer 본문과 watch 조건 함수는 `Despawn` 이 돌아온 뒤 마저 돈다(그 함수의 defer 도 그때 돈다)
- 끊길 때 도는 defer 가 자기 오브젝트를 `Despawn` 하면, `go` 였으면 `exit` 는 `Despawn` 이 한 번만 돌리고 새 상태로 가지 않는다.
  재시작이었으면 새 핸들러를 띄우지 않는다
- **defer 본문·watch 조건이 겹쳐 도는 깊이에는 한도가 있다**(`kMaxNestedTracks`). 둘은 건 트랙 안에서 새 트랙으로 도는 C++ 재귀라서,
  defer 로 재귀하면 넘는다. 넘으면 런타임 오류로 멈춘다

## 컴파일

```
DEFER n f      본문 함수 f 를 건다. 지금 지역 변수 n 개를 넘긴다
몸통
UNDEFER k      블록 끝. 이 블록에서 건 k 개를 안쪽 것부터 풀며 돌린다
```

- **본문은 따로 된 함수다**(`ProtoKind::Defer`, 이름은 자리 `12:5`). watch 조건·트랙 블록처럼 건 쪽의 지역 변수를 같은 번호의 레지스터로 복사해 받는다.
  복사는 돌 때 하므로 건 뒤에 바뀐 값을 읽는다. 받은 변수는 읽기 전용이라 복사해도 된다
- 바깥 블록의 지역 상수·상수 배열도 넘긴다(`ShareConsts`). 본문의 스코프는 0 부터 세므로 넘길 때 깊이를 0 으로 둔다. 트랙 블록·watch 조건도 같다
- 따로 된 함수인 까닭은 watch 조건과 같다. 끊길 때는 건 함수의 창 위에 불린 함수의 창이 겹쳐 있어서 건 함수의 임시값 자리를 쓸 수 없다
- 본문을 컴파일하는 동안 `noSuspend_`·`noGo_` 를 `"defer"` 로, `noReturn_` 을 켜 둔다. 바깥 변수에 대입하면 "defer 밖의 변수는 읽기만 한다" 다
- 문장 목록(`CompileStatements`)은 들어갈 때 건 defer 수(`deferDepth_`)를 적어 두고, 끝에서 늘어난 만큼 `UNDEFER` 를 낸다. 핸들러 본문은 끝의 `JOIN` 뒤에 낸다.
  그래서 본문의 defer 는 트랙 블록이 모두 끝난 뒤에 돈다
- **`break`·`continue` 는 빠져나가는 만큼 `UNDEFER` 를 낸다.** 고리마다 열 때의 수를 적어 두고(`Loop::deferDepth`) 차이만큼 낸다.
  사이에 watch 몸통이 있으면 안쪽부터 그 watch 안에서 건 것을 풀고(`UNDEFER`) 그 watch 를 푼다(`UNWATCH`). watch 몸통마다 들어갈 때의 수를 적어 둔다(`watchDeferMarks_`, `EmitLeave`)
- **`return` 은 VM 이 돌린다.** 블록 안의 `return` 은 블록 끝의 `UNDEFER` 에 닿지 않기 때문이다
- `UNDEFER` 의 수는 8비트라 255 개를 넘으면 나눠 낸다. 받을 지역 변수가 255 개를 넘으면 오류다

```
0004  12:5   DEFER     1 f2        ; defer 12:5
0005  13:14  LOADK     r2 k2       ; 1
0006  13:11  EQ        r1 r0 r2
0007  13:11  JMPF      r1 -> 0010
0008  13:17  UNDEFER   1           continue 가 이 고리 몸통에서 건 것을 돌리고 나간다
0009  13:17  JMP       -> 0016
...
0015  11:29  UNDEFER   1           몸통 블록 끝
...
== defer f2 12:5(받은 변수 1)
0000  12:17  MOVE      r1 r0
0001  12:16  CALLHOST  r1 h59      ; print
0002  12:5   LOADNIL   r1
0003  12:5   RETURN    r1
```

## 실행

트랙은 건 defer 를 먼저 건 것부터 쌓아 둔다(`Track::defers_`).

```cpp
struct Defer {
    size_t depth;   // 걸 때의 프레임 수. 본문은 frames_[depth - 1] 의 r0.. 을 받는다
    int function;   // 본문 함수
    int captured;   // 넘길 지역 변수 수
};
```

- **돌린다**(`RunDefer`): 맨 뒤의 것을 꺼내 건 함수의 프레임에서 지역 변수를 복사하고 본문을 새 트랙(`TrackMode::Defer`)으로 끝까지 돌린다.
  예산은 watch 조건처럼 건 트랙의 남은 것을 받아 쓰고 돌려준다. 멈추거나 `go` 하면 컴파일러의 버그로 보고 예외를 던진다
- `UNDEFER k` 는 `k` 개를 돌린다. 이 함수에서 건 것(`depth` 가 지금 프레임 수인 것)만 세므로, 조작된 바이트코드도 부른 쪽의 defer 를 꺼내지 못한다. `RETURN` 은 돌려줄 값을 먼저 계산하고, 그 함수에서 건 것(`depth` 가 지금 프레임 수인 것)을 돌린 뒤 프레임을 버린다
- **watch 로 끊을 때**(`Cut`): `Watch::deferMark` 에 걸 때의 defer 수를 적어 둔다. 끊으면 멈춘 호스트 함수에 알리고, 그 뒤에 건 defer 를 돌린 다음 프레임을 버린다
- 이 셋에서 본문이 오류면 그 트랙이 오류로 멈춘다. 오류의 스택은 본문의 것 아래에 건 트랙의 것을 잇는다([`errors.md`](errors.md))
- **트랙을 끊을 때**(`Unwind`): 스케줄러의 `Kill` 이 멈춘 호스트 함수에 알리고, 예산을 이 틱의 것으로 채운 뒤(`Refill`) 부른다.
  걸린 것을 모두 돌리고 오류는 보고만 한다. 오류의 스택은 본문의 것 아래에 끊긴 트랙이 멈춰 있던 자리의 것을 잇는다. 오류가 나도 나머지는 마저 돈다.
  끝났거나 오류로 멈춘 트랙은 돌리지 않는다
- `KillTracks` 는 트랙 목록을 뒤에서부터 끊는다. `go`·`Despawn` 은 그 인스턴스의 트랙 모두, 재시작은 그 이벤트의 핸들러와 그 트랙 블록이다
- **이미 끊긴 트랙을 또 `Kill` 해도 남은 defer 를 돌린다.** 끊기며 돌던 defer 가 자기 오브젝트를 `Despawn` 하면 `Despawn` 의 `KillTracks` 가
  그 트랙의 남은 것을 `exit` 보다 먼저 마저 돌린다. `RunDefer` 는 꺼낸 뒤에 돌리므로 겹쳐 불러도 같은 defer 를 두 번 돌리지 않는다
- `update` 는 트랙 목록에 없는 임시 트랙이다. 도는 동안 스케줄러가 그 트랙과 인스턴스를 적어 두고(`updateTrack_`), 그 인스턴스를 `Despawn` 하면
  다른 트랙보다 먼저 그 트랙을 `Unwind` 한다. `go` 하면 `RunUpdateHandler` 가 상태를 바꾸기 전에 `Unwind` 한다
- **돌고 있는 트랙이 `Unwind` 될 수 있다.** 호스트 함수가 자기 오브젝트를 `Despawn` 하면 그 호스트 함수 안에서 이 트랙의 defer 가 돈다.
  그래서 `CALLHOST` 는 콜백을 부르기 전에 `pc` 를 프레임에 맡기고, `RunDefers` 는 목록이 비면 멈춘다
- 인스턴스가 파괴된 것은 `CALLHOST`·`WATCH`·`UNDEFER`·`RETURN` 뒤에 본다(`OwnerGone`). 파괴됐으면 남은 defer 를 돌리고 끝낸다(`Abandon`).
  트랙 목록의 트랙은 `Kill` 이 이미 다 돌려 두었으니 남는 것이 없고, 목록에 없는 watch 조건 트랙의 defer 가 여기서 돈다.
  스케줄러가 watch 조건을 보다가(`CheckWatches`·`Cut`) 파괴됐으면 그 트랙은 끊긴 것이라 다시 돌지 않는다
- `Defer` 모드의 트랙은 인스턴스가 파괴되는 중이어도 호스트 함수를 부른 뒤 끝내지 않는다(`exit` 와 같다)
- 겹친 트랙은 만들 때 건 트랙의 단수(`nestLevel_`)에 하나를 더해 받는다. `Resume` 이 처음 돌 때 한도를 넘었으면 첫 명령의 자리로 멈춘다
- 걸린 defer 는 실행 상태라 직렬화하지 않는다. 바이트코드를 읽을 때 `DEFER` 의 함수가 같은 스크립트의 `Defer` 인지, 넘길 수가 레지스터 수를 넘지 않는지,
  본문이 멈추거나 `go` 할 수 없는지 본다([`serialization.md`](serialization.md))

## 오류

| 오류 | 언제 |
|---|---|
| defer 는 블록 안에 바로 둬야 한다 | `if`·`while` 의 몸통 자리처럼 문장 목록이 아닌 곳에 둘 때 |
| defer 에서는 기다릴 수 없다 | 본문의 `wait` |
| defer 에서는 멈출 수 있는 함수를 부를 수 없다: F → wait | 본문이 멈출 수 있는 함수를 부를 때 |
| defer 에서는 go 할 수 없다 | 본문의 `go` |
| defer 에서는 go 할 수 있는 함수를 부를 수 없다: F → go | 본문이 `go` 할 수 있는 함수를 부를 때 |
| defer 에서는 return 할 수 없다 | 본문의 `return` |
| defer 에서는 track 블록을 쓸 수 없다 | 본문의 `track` |
| defer 밖의 변수는 읽기만 한다: x | 받은 지역 변수에 대입할 때 |
| break 는 고리나 switch 안에서만 쓸 수 있다 | 본문이 바깥 고리를 `break` 할 때. 본문은 따로 된 함수다 |
| defer 가 받을 변수가 너무 많다(255개를 넘는다) | 컴파일 |
| (런타임) defer·watch 조건이 너무 깊게 겹쳤다(N단을 넘는다) | 겹친 깊이가 `kMaxNestedTracks` 를 넘을 때. 자리는 넘은 본문의 첫 명령이다 |
| (런타임) 본문의 오류 | 블록 끝·`return`·`break`·watch 컷에서 돌 때는 그 트랙이 오류로 멈춘다. 끊길 때 돌 때는 보고만 한다 |
