# 대기와 트랙

코드: [`Source/Loom/Vm.h`](../Source/Loom/Vm.h)·[`Vm.cpp`](../Source/Loom/Vm.cpp)(`Track`, `WAIT`), [`Source/Loom/Scheduler.h`](../Source/Loom/Scheduler.h)·[`Scheduler.cpp`](../Source/Loom/Scheduler.cpp),
[`Source/Loom/Compiler.cpp`](../Source/Loom/Compiler.cpp)(`WaitStatement`). 테스트: `Tests/Parser/wait.loom`, `Tests/Compiler/wait.loom`, `Tests/Tracks/`.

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

## 트랙: 멈추는 것은 Resume 에서 빠져나오는 것

```cpp
class Track {
    std::vector<Value> stack_;   // 이 트랙의 모든 함수의 레지스터
    std::vector<Frame> frames_;  // {Proto, pc, base}
    TrackState state_;           // Ready, Waiting, Finished, Failed
    ...
    TrackState Resume(const Host&, StringPool&);
};
```

`Resume` 은 해석 고리([`vm.md`](vm.md))다. 지금 프레임의 `pc` 부터 명령을 돌고, 다음 중 하나에서 돌아온다.

| 만난 것 | 돌려주는 상태 | 남기는 것 |
|---|---|---|
| `WAIT r` (틱 수 1 이상) | `Waiting` | 지금 프레임의 `pc`(다음 명령), 기다릴 틱 수 |
| 맨 아래 함수의 `RETURN` | `Finished` | 돌려준 값 |
| 런타임 오류 | `Failed` | 오류와 소스 자리 |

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

## 스케줄러: 한 틱

```cpp
class Scheduler {
    int Spawn(int function);   // 트랙을 만든다. 다음 Tick 에 처음 돈다
    void Tick();               // 지금 틱을 돈다
    int64_t Now() const;       // 다음 Tick 이 돌 틱. 처음은 0
    bool Idle() const;         // 돌 트랙이 남지 않았다
};
```

트랙마다 **깨어날 틱**(`wakeTick`)을 둔다. `Tick` 은 이렇게 돈다.

```
for 트랙 i = 0, 1, … (만든 순서):
    끝났거나 오류로 멈췄으면 건너뛴다
    wakeTick > 지금 틱이면 건너뛴다
    Resume
    Waiting 이면 wakeTick = 지금 틱 + 기다릴 틱 수
지금 틱 += 1
```

- **순서는 만든 순서다.** 해시나 포인터 주소에 기대지 않으므로 몇 번을 돌려도 같은 결과다(결정적)
- **번호로 돈다.** 돌다가 트랙이 늘어도 순서가 정해져 있다. 끝난 트랙도 지우지 않아서 번호가 바뀌지 않는다
- 트랙 하나가 오류로 멈춰도 다른 트랙은 계속 돈다
- 오래 기다리는 트랙만 있어도 틱은 하나씩 넘긴다. 깨어날 트랙이 없는 틱은 고리를 한 바퀴 돌고 끝난다

## 테스트: 틱이 붙은 출력

`loom ticks 파일` 과 `Tests/Tracks/` 묶음은 프로그램(맨 바깥 문장들)을 트랙 하나로 만들어 끝날 때까지 틱을 넘기며 돌린다.
줄마다 그 줄을 찍은 틱이 붙는다. 테스트의 시간은 이렇게 틱으로 잰다(벽시계를 쓰지 않는다).

```
print("시작");          [0] string "시작"
wait 30;
print("30 틱 뒤");      [30] string "30 틱 뒤"
                        [30] 끝
```

- 돌려준 값은 `[n] 반환 int 1`, 런타임 오류는 `[n] 오류 줄:열 메시지` 로 그 틱을 붙인다
- 끝나지 않는 고리(`while (true) wait 1000;`)는 틱 제한에서 `오류 틱 제한을 넘어 멈췄다` 로 멈춘다. 제한 값이 바뀌어도 기대 파일이 그대로이게 틱은 붙이지 않는다
- `loom run`·`Vm` 묶음도 같은 스케줄러로 돌린다. 틱을 붙이지 않을 뿐이다

## 아직 안 하는 것

| 것 | 언제 |
|---|---|
| `track { }` 블록과 합류 | 다음 |
| 멈추는 호스트 함수(`WaitMove`)와 가짜 월드 | 그다음 |
| 멈출 수 없는 자리(`update`, `exit`, `watch` 조건)의 `wait` 막기 | 스크립트와 상태, `watch` 단계 |
| `wait until 조건`, `wait 시그널`, `wait n until 조건` | 이벤트·시그널 단계 |
