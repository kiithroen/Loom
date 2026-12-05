# 대기와 트랙

코드: [`Include/Loom/Vm.h`](../Include/Loom/Vm.h)·[`Vm.cpp`](../Source/Loom/Vm.cpp)(`Track`, `WAIT`·`TRACK`·`JOIN`), [`Include/Loom/Scheduler.h`](../Include/Loom/Scheduler.h)·[`Scheduler.cpp`](../Source/Loom/Scheduler.cpp),
[`Source/Loom/CompilerStmt.cpp`](../Source/Loom/CompilerStmt.cpp)(`WaitStatement`, `TrackStatement`, `CompileTrack`), [`Source/Loom/Compiler.cpp`](../Source/Loom/Compiler.cpp)(`CompileMain` 의 합류).
테스트: `Tests/Parser/wait.loom`·`track.loom`, `Tests/Compiler/wait.loom`·`tracks.loom`·`track_errors.loom`, `Tests/Tracks/`.

## 개념

게임 스크립트는 시간을 두고 일한다. "문을 열고, 30 틱 기다렸다가, 적을 부른다" 같은 것이다. 보통 함수로 적으면 상태 변수와 타이머로 쪼개야 하는데,
**코루틴**이면 위에서 아래로 그대로 적고 기다리는 자리에서 멈췄다가 나중에 이어 돈다.

```
OpenDoor();
wait 30;
Spawn("slime");
```

**트랙**은 코루틴 하나다. 자기 레지스터(값 스택)와 호출 프레임을 들고 있어서, 멈춘 자리와 그때의 지역 변수가 그대로 남는다.
**스케줄러**는 트랙들을 틱 단위로 돌린다. 게임은 고정 틱마다 `Tick` 을 한 번 부른다.

## wait

```
wait 30;      30 틱 뒤에 이어 돈다
wait 0.5s;    0.5 초. 컴파일 타임에 틱 수가 된다(compiler.md "초 리터럴")
wait n * 2;   식이어도 된다. int 여야 한다
```

- **틱 수는 int 다.** 아니면 컴파일 오류 `wait 의 틱 수는 int 여야 한다(받은 값: float)`
- **0 이하면 멈추지 않는다.** `wait 0;` 은 바로 다음 문장으로 간다. "대기는 반드시 기다리지는 않는다"([`language.md`](language.md) "실행 모델")
- **`wait 1` 은 다음 틱이다.** 틱 t 에서 `wait n` 하면 틱 t + n 에 이어 돈다

컴파일러는 `WAIT r` 명령 하나를 낸다. 틱 수가 지역 변수면 그 레지스터를 바로 쓴다(`wait n;` → `WAIT r0`).

조건이 참이 될 때까지 기다리는 `wait until 조건`, `wait n until 조건` 은 [`wait_until.md`](wait_until.md) 에 있다. 시그널을 기다리는 `wait 시그널` 은 [`signals.md`](signals.md) 에 있다.

## 트랙: 멈추는 것은 Resume 에서 빠져나오는 것

```cpp
class Track {
    std::vector<Value> stack_;   // 이 트랙의 모든 함수의 레지스터
    std::vector<Frame> frames_;  // {Proto, pc, base}
    TrackState state_;           // Ready, Waiting, Spawning, Joining, HostWaiting, SignalWaiting, Going, Finished, Failed
    ...
    TrackState Resume(const Host&, StringPool&);
};
```

`Resume` 은 해석 고리([`vm.md`](vm.md))다. 지금 프레임의 `pc` 부터 명령을 돌고, 다음 중 하나에서 돌아온다.

| 만난 것 | 돌려주는 상태 | 남기는 것 |
|---|---|---|
| `WAIT r` (틱 수 1 이상) | `Waiting` | 지금 프레임의 `pc`(다음 명령), 기다릴 틱 수 |
| `TRACK n f` | `Spawning` | `pc`, 띄울 트랙 블록 `f`, 넘길 변수 수 `n` |
| `JOIN` | `Joining` | `pc` |
| 멈추는 호스트 함수의 `CALLHOST` | `HostWaiting` | `pc`, 끝났는지 묻는 함수, 결과 칸 |
| 꺼진 시그널의 `WAITS b` | `SignalWaiting` | `pc`, 시그널 번호 `b`([`signals.md`](signals.md)) |
| `GO n` | `Going` | 갈 상태 `n`. 스케줄러가 상태를 바꾸고 이 트랙은 끊긴다([`scripts.md`](scripts.md)) |
| 맨 아래 함수의 `RETURN` | `Finished` | 돌려준 값 |
| 런타임 오류 | `Failed` | 오류와 소스 자리, 호출 스택([`errors.md`](errors.md)) |

멈출 때 하는 일은 **`pc` 를 프레임에 맡겨 두고 C++ 함수에서 돌아오는 것뿐**이다. 레지스터는 원래 `stack_` 에 살고 있으니 옮길 것이 없다.
다음 `Resume` 은 `frames_.back()` 에서 `pc` 와 레지스터 창을 다시 꺼내(`load`) 이어 돈다.

### 색 없는 코루틴

스크립트 함수 호출은 C++ 재귀가 아니라 `frames_` 에 프레임을 하나 쌓는 것이다([`calls.md`](calls.md)). 그래서 함수 세 단 안에서 `wait` 해도
C++ 스택에는 `Resume` 하나뿐이고, 거기서 빠져나오면 트랙 전체가 멈춘다. 다시 돌면 가장 안쪽 함수부터 이어 가고, 돌아오면서 부른 쪽도 이어 계산한다.

```
int Slow(int n) {
    wait n;
    return n * 2;
}
int a = Slow(5) + Slow(7);    틱 0 에 시작해 틱 5 에 첫 결과, 틱 12 에 a = 24
```

`Slow(5)` 의 결과는 `+` 의 왼쪽 임시 레지스터에 든 채로 `Slow(7)` 이 7 틱을 기다린다. 레지스터가 트랙의 값 스택에 있으니 그대로 남는다.

그래서 함수에 "멈출 수 있음" 표시(`async`, 제너레이터의 `function*`)가 필요 없다. 이것을 **색 없는(colorless) 코루틴**이라고 한다.
JS 의 제너레이터는 멈출 수 있는 범위가 그 함수 하나다(스택 없는 코루틴). 안쪽 함수가 멈추려면 그 함수도 제너레이터로 만들고 `yield*` 로 불러야 해서 색이 번진다.

## 트랙 블록과 합류

```
track {                       트랙 A
    print("A 시작");          [0]
    wait 10;
    print("A 끝");            [10]
}
track {                       트랙 B
    print("B 시작");          [0]
    wait 5;
    print("B 끝");            [5]
}
print("합류");                [10]  앞선 트랙이 모두 끝난 틱
```

- **연속한 `track` 블록은 각자 트랙 하나가 되어 나란히 돈다.** 블록 뒤의 다른 문장은 앞선 트랙이 모두 끝난 뒤에 돈다(합류).
  프로그램 끝에도 합류가 있다. 합류 뒤의 `track` 블록은 새 무리로 띄운다
- **`track` 블록은 `if`·`while`·`for`·일반 블록 안에서도 쓸 수 있다.** `watch`·함수·다른 `track` 블록·`update`·`exit` 안에서는 컴파일 오류다
  ([`language.md`](language.md) "실행 모델", [`scripts.md`](scripts.md))
- **`return;` 은 그 트랙만 끝낸다.** 값은 돌려줄 수 없다

### 컴파일: 블록을 따로 함수로

`track` 블록 하나는 **트랙 블록**이라는 함수 하나(`Proto`, `track = true`)로 따로 컴파일한다. 함수들 뒤에 번호를 받는다(main 0, 함수 1..F, 트랙 블록 F+1..).
main 에는 두 명령이 나온다.

```
int hp = 3;
track { print(hp); }          TRACK 1 f1        hp(r0) 하나를 넘겨 f1 을 띄운다
track { wait hp; }            TRACK 1 f2
print("합류");                JOIN              앞의 TRACK 들이 띄운 트랙이 다 끝날 때까지
                              … print …
```

- `TRACK n f` 는 지금 보이는 지역 변수 `n` 개(`r0..r(n-1)`)를 넘긴다. 트랙 블록은 그것을 **같은 번호의 레지스터**에 받아 같은 이름으로 쓰고,
  자기 지역 변수는 그 위(`rn..`)에 둔다
- `JOIN` 은 `track` 블록 뒤에 다른 문장이 처음 올 때 그 앞에, 그리고 프로그램 끝에 낸다(`CompileMain`)

### 바깥 변수는 읽기만 한다

트랙 블록은 바깥 변수를 **값으로 복사해** 받는다. 그런데 띄운 쪽(바깥 트랙)은 띄운 직후 합류에서 멈추고, 트랙 블록들이 다 끝나야 이어 돈다.
그동안 바깥 변수는 바뀌지 않으니 **읽기만 하면 복사본이 곧 같은 변수다.** 그래서 쓰기(`hp = 1;`, `hp++;`)는 컴파일 오류로 막는다
(`track 블록 밖의 변수는 읽기만 한다: hp`). 트랙끼리 함께 쓰는 상태는 스크립트의 필드가 맡는다. 필드는 핸들러 안의 트랙 블록에서도 읽고 쓸 수 있다.

### 실행: 띄우기와 합류는 스케줄러가 한다

트랙은 스케줄러를 모른다. `TRACK` 을 만나면 무엇을 띄울지 남기고 `Spawning` 으로 돌아가고, `JOIN` 이면 `Joining` 으로 돌아간다.

- **`Spawning`:** 스케줄러가 새 트랙을 만들어(넘길 변수를 복사해) 맨 뒤에 붙이고, 띄운 트랙을 **바로 이어 돌린다.** 그래서 연속한 `TRACK` 이 같은 틱에 다 나간다
- **`Joining`:** 트랙마다 "띄워서 아직 안 끝난 트랙 수"(`liveChildren`)를 센다. 0 이면 바로 이어 돌고, 아니면 멈춰 둔다. 자식 트랙이 끝나거나 오류로 멈추면 부모의 수를 하나 줄인다
- 자식 트랙이 오류로 멈춰도 끝난 것으로 쳐서 부모는 합류에서 풀린다. 오류는 그 틱에 찍힌다

## 스케줄러: 한 틱

```cpp
class Scheduler {
    int Spawn(int function);   // 트랙을 만든다. 다음 Tick 에 처음 돈다
    void Tick();               // 지금 틱을 돈다
    int64_t Now() const;       // 다음 Tick 이 돌 틱. 처음은 0
    bool Idle() const;         // 돌 트랙이 남지 않았다
};
```

트랙마다 **깨어날 틱**(`wakeTick`)과 **안 끝난 자식 수**(`liveChildren`)를 둔다. `Tick` 은 이렇게 돈다.

```
쌓인 이벤트를 보낸 순서대로 처리한다(on 핸들러를 띄워 첫 대기까지 돌린다. events.md)
인스턴스마다(만든 순서) 지금 상태의 update 를 그 자리에서 끝까지 돌린다(이번 틱에 상태에 들어온 인스턴스는 건너뛴다). go 하면 상태를 바꾼다
돌 트랙이 없을 때까지 되풀이:
    for 트랙 i = 0, 1, … (만든 순서):
        첫 바퀴면 걸린 watch 의 조건을 본다. 참이면 끊고 바로 돌 수 있게 한다(watch.md)
        돌 때가 됐으면(새 트랙이거나 wakeTick 이 됐다, 합류에서 기다리는데 자식이 다 끝났다,
                       멈춘 호스트 함수에 물어보니 끝났다, 기다리던 시그널이 켜졌다) Resume
        Waiting  → wakeTick = 지금 틱 + 기다릴 틱 수
        Spawning → 새 트랙을 맨 뒤에 붙이고 바로 이어 돌린다
        Going    → 그 인스턴스의 상태를 바꾼다(트랙을 끊고 걸린 defer → exit → enter)
        끝남·오류 → 부모의 liveChildren 을 줄인다
지금 틱 += 1
```

- **순서는 만든 순서다.** 해시나 포인터 주소에 기대지 않으므로 몇 번을 돌려도 같은 결과다(결정적)
- **번호로 돈다.** 돌다가 트랙이 늘어도 새 트랙은 뒤에 붙어 이번 바퀴에 돈다. `Spawn` 으로 띄운 트랙만 끝난 뒤에도 결과를 읽을 수 있게 남기고, 나머지(핸들러·트랙 블록)는 끝나거나 끊기면 틱 끝에 지운다
- **끊긴 트랙의 `hostWait_` 는 즉시 비운다.** `go`·`Despawn`·이벤트 재시작으로 트랙을 끊을 때 바로 해제해 틱 끝을 기다리지 않는다
- **끊긴 트랙의 defer 는 그 자리에서 돈다.** 나중에 만든 트랙부터 끊으므로 자식 트랙의 것이 부모의 것보다 먼저다(`KillTracks`). `KillAll` 은 돌리지 않는다([`defer.md`](defer.md))
- **여러 바퀴 도는 까닭:** 자식 트랙은 부모보다 뒤 번호다. 자식이 이 틱에 끝나면 부모 차례는 이미 지났으니, 한 바퀴 더 돌아 **같은 틱에** 부모를 합류에서 풀어 준다.
  기다리지 않는 트랙(`track { print(1); } print(2);`)이면 둘 다 틱 0 에 찍힌다
- 시그널도 같다. 앞 번호 트랙이 시그널을 기다리고 뒤 번호 트랙이 켜면 한 바퀴 더 돌 때 **같은 틱에** 풀린다
- **끝없이 돌지 않는다.** 한 번 돈 트랙은 다음 틱 이후로 깨거나(wait) 합류·시그널에서 멈춘다. 같은 틱에 다시 도는 것은 합류가 풀리거나
  시그널이 켜질 때뿐이다. 자식 수가 유한하고 시그널은 꺼지지 않으니(꺼지는 것은 `go` 로 그 트랙들이 끊길 때다) 바퀴도 유한하다
- 트랙 하나가 오류로 멈춰도 다른 트랙은 계속 돈다. 오류(트랙, `update`·`exit`)는 스케줄러가 난 순서대로 모아 두고, 호스트가 `TakeErrors` 로 꺼낸다
- 오래 기다리는 트랙만 있어도 틱은 하나씩 넘긴다. 깨어날 트랙이 없는 틱은 고리를 한 바퀴 돌고 끝난다

## 멈추는 호스트 함수

`WaitMoveTo` 처럼 월드의 일이 끝날 때까지 트랙을 멈추는 호스트 함수다(만드는 법은 [`host.md`](host.md) "멈추는 호스트 함수").

- 호스트 함수가 "끝났나?" 를 묻는 함수(`waitUntil`)를 맡기면 트랙은 `HostWaiting` 으로 멈춘다. 결과를 넣을 칸(`CALLHOST` 의 `R[A]`)도 기억한다
- 스케줄러는 돌 트랙을 고를 때 `HostWaiting` 트랙에 물어본다(`PollHostWait`). 끝났으면 결과가 그 칸에 들어가고 바로 이어 돈다
- 게임의 한 틱은 **스크립트(스케줄러) 다음에 월드**다. 월드가 움직인 결과를 다음 틱의 스크립트가 본다

```
int took = WaitMoveTo(3);     틱 0 에 멈춘다. 월드가 틱 0·1·2 뒤에 한 칸씩 움직인다
print(took);                  [3] int 3
```

## 테스트: 틱이 붙은 출력

`loom ticks 파일` 과 `Tests/Tracks/` 묶음은 프로그램(맨 바깥 문장들)을 트랙 하나로 만들어 끝날 때까지 틱을 넘기며 돌린다.
파일에 스크립트가 있으면 스크립트마다 인스턴스를 하나씩 먼저 만들고, main 이 끝나면 멈춘다([`scripts.md`](scripts.md) "테스트에서 돌리기").
줄마다 그 줄을 찍은 틱이 붙는다. 테스트의 시간은 이렇게 틱으로 잰다(벽시계를 쓰지 않는다).

```
print("시작");          [0] string "시작"
wait 30;
print("30 틱 뒤");      [30] string "30 틱 뒤"
                        [30] 끝
```

- 돌려준 값은 `[n] 반환 int 1`, 런타임 오류는 `[n] 오류 줄:열 메시지` 로 그 틱을 붙인다. 그 아래 들여 쓴 줄은 호출 스택과 난 곳이다([`errors.md`](errors.md)).
  다른 트랙(트랙 블록, 핸들러)의 오류도 그 틱이 끝난 뒤 난 순서대로 찍는다
- 끝나지 않는 고리(`while (true) wait 1000;`)는 틱 제한에서 `오류 틱 제한을 넘어 멈췄다` 로 멈춘다. 제한 값이 바뀌어도 기대 파일이 그대로이게 틱은 붙이지 않는다.
  대기가 아예 없는 고리(`while (true) { }`)는 그 틱 안에서 명령 예산을 다 써 그 트랙만 오류로 멈춘다([`budget.md`](budget.md))
- `loom run`·`Vm` 묶음도 같은 스케줄러로 돌린다. 틱을 붙이지 않을 뿐이다

## 아직 안 하는 것

| 것 | 언제 |
|---|---|


## 트레이스·인스펙터·틱 통계

- `Scheduler::SetTraceHooks(TraceHooks)` 는 상태 전환(`onTransition`), 이벤트 처리(`onEvent`), 시그널 방출(`onEmit`) 콜백을 등록한다. 미등록 시 런타임 오버헤드가 없다.
- `Scheduler::LiveInstances()` 는 살아 있는 스크립트 인스턴스 번호를 오름차순으로 반환한다(트랙이 없는 인스턴스 포함).
- `Scheduler::InspectTracks(instanceFilter)` 는 살아 있는 트랙의 상태·대기 사유(`remainingWaitTicks`, `waitSignal`, `waitHost`, `liveChildren`)·최상위 함수·줄 번호 스냅샷을 반환한다.
- `Scheduler::LastTickStats()` 는 최근 틱의 실행 명령 수(`instructionsExecuted`), 활성 인스턴스/트랙 수, 처리 이벤트 수, 동적 문자열·GC 회수 수, 소요 시간(`tickTimeUs`)을 반환한다.
