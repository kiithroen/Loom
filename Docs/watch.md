# watch

코드: [`Source/Loom/Parser.cpp`](../Source/Loom/Parser.cpp)(`ParseWatch`), [`Source/Loom/CompilerStmt.cpp`](../Source/Loom/CompilerStmt.cpp)(`WatchStatement`, `CompileCondition`, `JumpStatement`), [`Source/Loom/CompilerDetail.h`](../Source/Loom/CompilerDetail.h)(`AlwaysReturns`),
[`Source/Loom/Vm.cpp`](../Source/Loom/Vm.cpp)(`WATCH`·`UNWATCH`, `CheckWatches`, `Cut`), [`Source/Loom/Scheduler.cpp`](../Source/Loom/Scheduler.cpp)(`Tick`, `CheckWatches`).
테스트: `Tests/Parser/watch.loom`, `Tests/Compiler/watch.loom`, `Tests/Tracks/watch.loom`.

## 개념

블록을 돌리다 조건이 참이 되면 **그 자리에서 끊는다.** 상태로 쪼개기엔 짧은 일에 쓴다. 연출 스킵이 대표다.

```
watch (SkipPressed) {
    Say("오래전 이 성에는…");
    wait 3s;
    WaitMoveTo(10);
    Say("…그리고 아무도 돌아오지 않았다");
} else {
    FadeOut();      끊겼을 때만 돈다
}
StartBattle();      끝까지 돌았든 끊겼든 여기로 온다
```

- `watch (조건) { … }`. 몸통은 블록이어야 한다. 조건은 bool 이다
- `else` 는 끊겼을 때만 돈다(`if` 의 `else` 처럼 문장 하나). 끝까지 돌았으면 돌지 않는다
- 몸통이 어디서 멈춰 있든 끊는다. `wait`, 멈추는 호스트 함수, 시그널 대기, 몸통이 부른 함수 몇 단 안쪽이어도 된다
- 조건은 지역 변수, 필드, 호스트 속성을 읽을 수 있다. **멈출 수도 `go` 할 수도 없다**(함수를 거쳐도)
- 몸통에 `track` 블록은 둘 수 없다. 트랙 블록은 핸들러 본문 바로 아래에만 온다(원래 규칙 그대로다)

`wait n until 조건` 과 비슷하지만 다르다. `wait until` 은 대기 하나를 조건으로 푸는 것이고, `watch` 는 여러 문장으로 된 일을 통째로 끊는다.

## 조건은 언제 보나

1. **들어갈 때.** `WATCH` 가 걸자마자 한 번 본다. 이미 참이면 몸통을 한 줄도 돌리지 않고 `else` 로 간다
2. **매 틱 그 트랙을 재개하기 전에.** 스케줄러가 첫 바퀴에서 트랙마다(만든 순서) 걸린 watch 의 조건을 본다.
   돌 차례가 아니어도(100 틱을 기다리는 중이어도) 본다. 참이면 끊고 그 틱에 바로 이어 돌린다

첫 바퀴에서 차례대로 보므로 `wait until` 과 같다. 앞 번호 트랙이 이 틱에 바꾼 값은 그 틱에, 뒤 번호 트랙이 바꾼 값은 다음 틱에 본다.
같은 틱의 뒤 바퀴(합류가 풀려 다시 도는 것)에서는 다시 보지 않는다. 틱마다 한 번이다.

**겹친 watch 는 바깥 것부터 본다.** 둘 다 참이면 바깥 것이 끊고, 안쪽 `else` 는 돌지 않는다. 안쪽만 참이면 안쪽이 끊기고 바깥 몸통은 이어 돈다.

## 컴파일

```
WATCH n f      조건 함수 f 에 지금 지역 변수 n 개를 넘겨 건다
JMP 끊김       끊겼을 때 갈 곳. VM 이 WATCH 와 함께 읽고, 그냥 돌 때는 건너뛴다
몸통
UNWATCH        끝까지 돌았으면 푼다
JMP 끝         (else 가 있을 때만)
끊김: else
끝:
```

- **조건은 따로 된 함수다**(`ProtoKind::Condition`, 이름은 자리 `12:5`). 트랙 블록처럼 건 쪽의 지역 변수를 같은 번호의 레지스터로 복사해 받고,
  조건의 값을 돌려준다. 복사해도 되는 것은 조건이 식이라 지역 변수를 바꿀 수 없기 때문이다. 볼 때마다 지금 값을 복사하니 몸통이 바꾼 값도 본다. 바깥 블록의 지역 상수·상수 배열도 넘긴다(`ShareConsts`)
- 조건을 몸통과 같은 함수 안에 두지 않은 까닭: 조건은 몸통이 다른 함수 안에서 멈춰 있을 때도 돌아야 한다. 그때 건 함수의 레지스터 위에는
  불린 함수의 창이 겹쳐 있어서, 조건의 임시값을 거기 쓰면 그 창이 망가진다. 따로 된 트랙에서 돌리면 그런 일이 없다
- 조건 함수를 컴파일하는 동안 `noSuspend_`·`noGo_` 를 `"watch"` 로 둔다. 멈추는 것·`go` 하는 것을 부르면 "watch 에서는 …" 오류다
- **`break`·`continue` 가 몸통을 빠져나가면 그만큼 `UNWATCH` 를 낸다.** 고리마다 열 때의 watch 깊이를 적어 두고(`Loop::watchDepth`) 차이만큼 낸다.
  각 `UNWATCH` 앞에서 그 몸통에서 건 defer 를 먼저 푼다([`defer.md`](defer.md))
- 한 함수 안에서 겹칠 수 있는 watch 몸통은 `kMaxWatchNesting`([`Opcode.h`](../Include/Loom/Opcode.h))단이다. 역직렬화 검증도 같은 상한을 지킨다
- **`UNWATCH` 는 이 함수에서 건 watch 만 푼다.** 걸린 것이 없거나 맨 위가 부른 쪽의 것이면 아무것도 하지 않는다(조작된 바이트코드 대비)
- **`return` 은 VM 이 푼다.** 함수가 돌아올 때 그 함수에서 건 watch 를 함께 버린다
- 모든 경로에서 값을 돌려주는지 볼 때 watch 는 `if` 와 같다. 몸통은 끊길 수 있으니 `else` 도 돌려줘야 한다

```
0002  4:1    WATCH     2 f1        ; 조건 4:1
0003  4:1    JMP       -> 0008
0004  5:10   LOADK     r2 k2       ; 10
0005  5:5    WAIT      r2
0006  4:1    UNWATCH
0007  4:1    JMP       -> 0010
0008  7:11   LOADK     r2 k3       ; "끊겼다"
...
== 조건 f1 4:1(받은 변수 2)
0000  4:8    CALLHOST  r2 0 h10    ; Position
0001  4:17   LEI       r2 r0 r2
0002  4:17   RETURN    r2
```

## 실행

트랙은 걸린 watch 를 바깥 것부터 쌓아 둔다(`Track::watches_`).

```cpp
struct Watch {
    size_t depth;     // 걸 때의 프레임 수. 끊으면 여기까지 되감는다
    int function;     // 조건 함수
    int captured;     // 넘길 지역 변수 수
    size_t cutPc;     // 끊겼을 때 이어 돌 곳(건 함수 안)
    size_t deferMark; // 걸 때의 defer 수. 끊으면 그 뒤에 건 defer 를 돌린다
};
```

- **조건을 본다**(`RunCondition`): 건 함수의 프레임(`frames_[depth - 1]`)에서 지역 변수를 복사해 조건 함수를 새 트랙으로 끝까지 돌린다.
  그 트랙은 `TrackMode::Condition` 이라 멈추거나 `go` 하면 컴파일러의 버그로 보고 예외를 던진다. 런타임 오류면 그 오류가 이 트랙의 오류가 된다.
  건 함수가 이미 돌아갔는데 watch 가 남아 있어도(풀지 않고 빠져나간 버그) 예외를 던진다
- **끊는다**(`Cut`): 멈춘 호스트 함수에 알리고, 그 watch 를 건 뒤에 건 defer 를 안쪽 것부터 돌리고(`Watch::deferMark`, [`defer.md`](defer.md)), 그 watch 와 안쪽 watch 를 버리고,
  프레임을 `depth` 까지 버리고, 건 함수의 `pc` 를 `cutPc` 로 둔다. 상태는 `Ready` 다. defer 가 오류면 트랙이 오류로 멈춘다.
  레지스터는 옮기지 않는다. `cutPc` 자리에서 컴파일러는 watch 문장의 임시값을 모두 풀어 둔 상태라 몸통이 남긴 값을 읽지 않는다
- 스케줄러는 끊긴 트랙의 `wakeTick` 을 지금 틱으로 두어 그 틱에 바로 돌린다. 조건이 오류면 트랙을 끝내고(`End`) 부모를 합류에서 푼다.
  둘 다 무언가 바뀐 것이니 한 바퀴 더 돈다

## 오류

| 오류 | 언제 |
|---|---|
| '(' 가 와야 하는데 … | `watch` 뒤에 괄호가 없을 때 |
| watch 몸통 '{' 가 와야 하는데 … | 몸통이 블록이 아닐 때 |
| 조건은 bool 이어야 한다 | 컴파일 |
| watch 에서는 멈출 수 있는 함수를 부를 수 없다: F → wait | 조건이 멈출 수 있는 함수를 부를 때. 멈추는 호스트 함수, 조건 안의 `wait … until` 도 막는다 |
| watch 에서는 go 할 수 있는 함수를 부를 수 없다: F → go | 조건이 `go` 할 수 있는 함수를 부를 때 |
| 모든 경로에서 값을 돌려줘야 한다 | 함수가 watch 몸통에서만 돌려줄 때(else 가 없거나 else 가 안 돌려줄 때) |
| watch 가 너무 깊게 겹쳤다(N단을 넘는다) | 한 함수 안에서 watch 몸통이 `kMaxWatchNesting` 단을 넘게 겹칠 때 |
| (런타임) 조건의 오류 | 조건을 볼 때 난 오류. 그 트랙이 오류로 멈춘다 |
| (런타임) defer·watch 조건이 너무 깊게 겹쳤다(N단을 넘는다) | 조건 안에서 또 watch 조건·defer 가 겹쳐 도는 깊이가 `kMaxNestedTracks` 를 넘을 때([`defer.md`](defer.md)) |

## 아직 안 하는 것

| 것 | 언제 |
|---|---|
