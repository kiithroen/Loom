# 조건 대기

코드: [`Source/Loom/Parser.cpp`](../Source/Loom/Parser.cpp)(`ParseWait`, `ParseWaitUntil`, `ParsePrefix` 의 `wait`),
[`Source/Loom/CompilerExpr.cpp`](../Source/Loom/CompilerExpr.cpp)(`CompileWaitUntil`, `ComputeType` 의 `Wait`), [`Source/Loom/CompilerDetail.h`](../Source/Loom/CompilerDetail.h)(`NoSuspend`), [`Source/Loom/CompilerScript.cpp`](../Source/Loom/CompilerScript.cpp)(`CollectEffects`).
테스트: `Tests/Parser/wait.loom`, `Tests/Compiler/wait.loom`, `Tests/Tracks/until.loom`.

## 개념

시간이 아니라 **일이 일어날 때까지** 기다린다. 체력이 0 이 될 때까지, 플레이어가 다가올 때까지.

```
wait until hp <= 0;                        조건이 참이 될 때까지
bool came = wait 30 until PlayerNear;      30 틱까지만. 조건 때문에 풀렸으면 true, 시간이 다 됐으면 false
if (wait 2s until PlayerNear) Say("어서 와"); else go Leave;
```

- `wait until 조건` 은 조건이 참이 될 때까지 멈춘다. 처음부터 참이면 멈추지 않는다
- `wait n until 조건` 은 n 틱까지만 기다린다. **조건 때문에 풀렸으면 `true`, n 틱이 다 지나면 `false`** 다.
  조건이 끝내 거짓이면 `wait n` 과 같은 틱에 풀린다. n 이 0 이하면 조건을 한 번만 보고 그 값이 결과다
- 둘 다 **식**이고 타입은 bool 이다. 문장으로 쓰면 결과를 버린다. `wait n;` 과 `wait 시그널;` 은 그대로 문장이다
- 조건은 bool 이어야 하고 **멈출 수 없다**(아래)

## 조건은 언제 보나

조건은 들어올 때 한 번 보고, 그 뒤로는 **그 트랙이 재개될 때마다**(틱마다 한 번) 본다. 트랙은 만든 순서로 도므로([`scheduler.md`](scheduler.md) "스케줄러: 한 틱"):

- 앞 번호 트랙이 이 틱에 바꾼 값은 이 틱에 본다
- 뒤 번호 트랙이 이 틱에 바꾼 값은 다음 틱에 본다

```
track { wait until hp == 0; print("앞 트랙이 본다"); }     틱 7 (한 틱 늦다)
track { … hp-- … }                                       틱 6 에 hp 가 0 이 된다
track { wait until hp == 0; print("뒤 트랙이 본다"); }     틱 6
```

순서가 정해져 있으니 몇 번을 돌려도 같다(결정적).

## 파싱

`wait` 다음에 `until` 이 오거나, 틱 수 식 다음에 `until` 이 오면 `ExprKind::Wait` 식이다(`left` 틱 수, 없으면 null. `right` 조건).

- 문장 자리(`ParseWait`)에서는 그 식을 식 문장으로 둔다. `until` 이 없으면 전처럼 `Wait` 문장이다
- 식 자리(`ParsePrefix`)의 `wait` 는 `until` 이 있어야 한다. 값이 그것이기 때문이다(`bool b = wait 3;` 은 오류)
- 틱 수와 조건은 가장 낮은 결합력으로 읽는다. 틱 수는 `until` 에서 멈추고, 조건은 끝까지 간다: `wait 30 until a && b` 의 조건은 `a && b` 다.
  더 큰 식 안에 넣으려면 괄호로 감싼다

AST 는 `(wait-until 30 (&& near ready))` 로 찍는다.

## 컴파일: 새 명령 없는 고리

조건을 틱마다 다시 계산하는 고리로 컴파일한다. VM·스케줄러는 바뀌지 않는다. 한 틱 쉬는 것은 `WAIT 1` 이다.

```
         [남은 = n]  [영 = 0]  하나 = 1
처음:    조건이 거짓이면 쉼으로
         JMP 참
쉼:      [남은 <= 0 이면 거짓으로]
         WAIT 하나
         [남은 -= 1]
         JMP 처음
참:      target = true
         [JMP 끝
거짓:    target = false]
끝:
```

`[ ]` 는 틱 수가 있을 때만 낸다.

- **n 틱이 다 지난 틱에도 조건을 먼저 본다.** 그 틱에 조건이 참이 됐으면 `true` 다
- 남은 틱 수는 지역 변수여도 임시에 복사해서 줄인다. 변수 자체를 바꾸면 안 되기 때문이다
- 임시 레지스터(남은 틱, 상수 0·1)는 멈춘 동안 트랙의 값 스택에 그대로 남는다. 그래서 **식 가운데서 멈춰도 된다.**
  `Log("{0} {1}", 7, wait 2 until false)` 에서 먼저 계산한 `7` 은 2 틱 뒤에도 인자 자리에 있다
- `target` 에는 갈래마다 마지막에 한 번만 쓴다. 그래서 `target` 이 지역 변수여도 안전하다(삼항과 같다)
- 상수 조건은 `JumpIfFalse` 가 검사 명령 없이 처리한다. `wait until true` 는 바로 참으로 뛴다

```
0002  17:12  JMPF      r0 -> 0004      wait until near;
0003  17:1   JMP       -> 0006
0004  17:1   WAIT      r2
0005  17:1   JMP       -> 0002
0006  17:1   LOADBOOL  r1 true
```

틱마다 트랙이 깨어 조건을 계산하는 것이 비용이다. 조건은 짧은 식이라 싸다. 스케줄러가 조건을 따로 들고 묻는 방식(멈추는 호스트 함수의 `PollHostWait` 같은)은
조건을 별도 함수로 컴파일해야 해서 쓰지 않았다.

## 조건은 멈출 수 없다

조건 안에서 멈추면 "조건을 본다" 가 한 틱 안에 끝나지 않는다. 그래서 `update`·`exit` 처럼 멈출 수 없는 자리로 둔다.

- 조건을 타입 검사하고 컴파일하는 동안 `noSuspend_` 를 `"until"` 로 둔다(`NoSuspend`, 오류로 빠져나가도 되돌린다).
  멈추는 호스트 함수, 멈출 수 있는 스크립트 함수(함수를 거쳐도, [`scripts.md`](scripts.md) "멈출 수 있는 함수"), 조건 안의 또 다른 `wait … until` 을 막는다
- `wait … until` 자체도 멈추는 것이다. `update`·`exit` 에서 쓰면 오류고, 이것을 담은 함수는 멈출 수 있는 함수가 된다(`CollectEffects` 가 식의 `Wait` 를 센다)
- `go` 하는 함수는 조건에서 불러도 된다. 그 트랙이 끊길 뿐이다

## 오류

| 오류 | 언제 |
|---|---|
| until 이 와야 하는데 … | 식 자리의 `wait` 에 `until` 이 없을 때(`bool b = wait 3;`) |
| wait 의 틱 수는 int 여야 한다 | 틱 수가 int 가 아닐 때 |
| 조건은 bool 이어야 한다 | 조건이 bool 이 아닐 때 |
| until 에서는 멈출 수 있는 함수를 부를 수 없다: F → wait | 조건 안에서 멈출 수 있는 함수를 부를 때 |
| until 에서는 멈추는 호스트 함수를 부를 수 없다: X | 조건 안에서 `Wait…` 호스트 함수를 부를 때 |
| until 에서는 기다릴 수 없다 | 조건 안의 `wait … until` |
| update 에서는 기다릴 수 없다 (exit 도 같다) | `update`·`exit` 의 `wait … until` |
