# 명령 예산

코드: [`Source/Loom/Vm.cpp`](../Source/Loom/Vm.cpp)(`Resume` 의 해석 고리, `RunCondition`), [`Source/Loom/Scheduler.cpp`](../Source/Loom/Scheduler.cpp)(`Refill`, `RunUpdate`, `Transition`).
테스트: `Tests/Tracks/budget.loom`.

## 개념

스크립트는 게임과 같은 스레드에서 돈다. 대기 없는 고리(`while (true) { }`) 하나가 `Tick` 에서 돌아오지 않으면 게임 전체가 선다.
그래서 **트랙 하나가 한 틱에 돌 수 있는 명령 수**를 정해 두고, 넘으면 그 트랙만 런타임 오류로 멈춘다. 다른 트랙과 게임은 계속 돈다.

```
track { while (true) { } }               [0] 오류 2:9 한 틱의 명령 예산을 다 써서 멈췄다
track { wait 2; print("계속 돈다"); }     [2] string "계속 돈다"
```

- **멈추는 것은 오류다.** 다음 틱에 이어 돌리지 않는다. 예산을 넘은 것은 고리가 대기를 빠뜨린 버그라서, 몰래 여러 틱으로 나눠 돌리면
  `update` 가 멈추지 않는다는 약속이나 한 틱 안의 순서가 깨진다
- 예산은 명령 수로 잰다. 벽시계로 재지 않으므로 결과가 결정적이다. 같은 프로그램은 늘 같은 자리에서 멈춘다
- 호스트 함수 안에서 쓴 시간은 세지 않는다. 호스트 함수 호출은 `CALLHOST` 명령 하나다

## 누가 예산을 갖나

| 도는 것 | 예산 |
|---|---|
| 트랙(main, 트랙 블록, enter, on 핸들러) | 틱마다 처음 돌 때 다시 찬다. 같은 틱에 여러 번 돌면(합류가 풀려 다음 바퀴에 다시 돌 때) 남은 것을 이어 쓴다 |
| `update`·`exit` 핸들러 | 한 번 돌 때마다 새로 찬다 |
| `watch` 조건 | 건 트랙의 남은 예산을 받아 쓰고, 쓴 만큼 건 트랙에서 빠진다 |
| `defer` 본문 | watch 조건과 같다. 트랙을 끊을 때 도는 것은 건 트랙의 예산을 그 틱의 것으로 채운 뒤 쓴다 |

예산의 크기는 `Scheduler::SetInstructionBudget` 으로 정한다. 기본값은 `kDefaultInstructionBudget`([`Vm.h`](../Include/Loom/Vm.h))다.
테스트 호스트의 `InstructionBudget` 속성이 지금 값을 읽는다. 테스트는 이 값으로 고리 횟수를 계산하고 숫자를 적지 않는다.

## 구현

- 트랙마다 남은 예산(`Track::budget_`)이 있다. 해석 고리가 명령을 꺼낼 때마다 0 인지 보고 하나 줄인다. 0 이면 그 명령의 자리로 오류를 남기고 `Failed` 다.
  명령마다 비교와 뺄셈 하나가 드는 셈이다
- 스케줄러는 트랙 항목에 마지막으로 채운 틱(`Entry::budgetTick`)을 적어 두고, 트랙을 돌리거나 watch 조건을 보기 전에(`Refill`) 틱이 바뀌었으면 다시 채운다
- `update`·`exit` 는 돌 때마다 트랙을 새로 만드니 만들 때 채운다
- watch 조건(`RunCondition`)은 조건 트랙에 건 트랙의 남은 예산을 넘기고, 끝나면 남은 것을 돌려받는다. 조건 안에서 다 쓰면 조건의 오류가 곧 건 트랙의 오류다
- defer 본문(`RunDefer`)도 같다. 스케줄러가 트랙을 끊을 때(`Kill`)는 `Refill` 로 채운 뒤 돌린다. 지난 틱에 예산을 거의 다 쓰고 멈춘 트랙이어도 정리가 예산 때문에 실패하지 않는다

## 오류

| 오류 | 언제 |
|---|---|
| 한 틱의 명령 예산을 다 써서 멈췄다 | 런타임. 트랙(또는 `update`·`exit`·watch 조건·defer 본문)이 한 틱의 예산을 넘을 때. 자리는 예산이 떨어진 명령이다 |
| 한 틱에 상태를 너무 많이 바꿨다 | 런타임. 인스턴스 하나가 한 틱에 `kMaxTransitionsPerTick`([`Scheduler.h`](../Include/Loom/Scheduler.h))번을 넘게 `go` 할 때. 그 `go` 를 한 트랙(enter·on 핸들러·`update`)만 오류로 멈추고 상태는 그대로다. 전환마다 새 enter 트랙이 새 예산으로 돌아 명령 예산으로는 같은 틱의 순환(`A → B → A`)을 끊지 못한다 |
