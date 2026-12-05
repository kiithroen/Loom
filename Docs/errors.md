# 오류 보고

코드: [`Include/Loom/Diagnostic.h`](../Include/Loom/Diagnostic.h)(`Diagnostic`, `StackFrame`), [`Source/Loom/Vm.cpp`](../Source/Loom/Vm.cpp)(`Fail`, `AppendStack`, `RunCondition`),
[`Source/Loom/Scheduler.cpp`](../Source/Loom/Scheduler.cpp)(`Report`), [`Source/Loom/Debug.cpp`](../Source/Loom/Debug.cpp)(`AppendDiagnostic`).
테스트: `Tests/Tracks/trace.loom`, 그리고 런타임 오류를 찍는 모든 기대 파일.

## 개념

오류 자리 하나만으로는 부족하다. `Divide` 안에서 0 으로 나눴다는 것보다 **누가 `Divide` 를 불렀는지**가 고칠 곳을 알려 준다.
게임에는 같은 스크립트의 인스턴스가 여럿이므로 **어느 오브젝트가 어느 상태에서** 그랬는지도 필요하다.

```
[1] 오류 10:34 정수를 0으로 나눴다
  Door.Ratio 10:34                    ← 오류 자리
  Door.Closed.on Kick 13:23           ← Ratio 를 부른 자리
  인스턴스 0 (Door, 상태 Closed)       ← 난 곳
```

- 첫 줄은 전과 같다: `오류 줄:열 메시지`
- 그 아래에 **호출 스택**을 맨 위(오류가 난 함수)부터 들여 찍는다. 줄마다 함수 이름과 그 함수가 있던 자리다. 맨 위는 오류 자리, 그 아래는 위 함수를 부른 자리다
- 스크립트 인스턴스의 트랙(핸들러, 그 트랙 블록, `update`·`exit`)이면 마지막에 **인스턴스 번호, 스크립트, 지금 상태**를 붙인다
- 컴파일 오류에는 스택이 없다. 첫 줄뿐이다

## 함수 이름

| 함수 | 이름 |
|---|---|
| 맨 바깥 문장들 | `main` |
| 선언한 함수 | `Divide`, 스크립트 안의 함수는 `Door.Ratio` |
| 핸들러 | `스크립트.상태.핸들러`: `Door.Closed.exit`, `Door.Closed.on Kick` |
| 트랙 블록 | `track 블록(줄:열)`. 이름이 없어 `track` 키워드의 자리로 부른다 |
| watch 조건 | `watch 조건(줄:열)`. `watch` 키워드의 자리다 |
| defer 본문 | `defer(줄:열)`. `defer` 키워드의 자리다 |

트랙 블록의 스택은 그 트랙 안에서 끝난다. 띄운 트랙의 스택은 이어 붙이지 않는다. 띄운 쪽은 합류에서 기다릴 뿐 그 호출의 일부가 아니기 때문이다.

## watch 조건의 오류

조건은 따로 된 트랙에서 돈다([`watch.md`](watch.md)). 조건이 오류면 조건 트랙의 스택 아래에 **건 트랙의 스택**을 잇는다.
틱마다 볼 때 난 오류면 건 트랙이 멈춰 있던 자리가 찍힌다.

```
[1] 오류 34:30 정수를 0으로 나눴다
  Check 34:30
  watch 조건(36:1) 36:13
  Pause 33:16          ← 건 트랙이 wait 로 멈춰 있던 자리
  main 38:10
```

## 깊은 스택

끝나지 않는 재귀는 호출이 너무 깊어 멈추는데, 그 스택을 다 찍으면 수백 줄이다. 그래서 찍을 때(`AppendDiagnostic`) 깊으면 맨 위 몇 단과 맨 아래 몇 단만 찍고
가운데는 `… n단 생략` 한 줄로 줄인다. `Diagnostic::stack` 에는 다 남아 있다. 몇 단씩 찍는지는 `kStackHead`·`kStackTail` 이다.

## 구현

```cpp
struct StackFrame { std::string function; int line; int column; };
struct Diagnostic {
    int line, column;
    std::string message;
    std::vector<StackFrame> stack;   // 런타임 오류만. 맨 위부터
    std::string where;               // 스크립트 인스턴스의 것이면 "인스턴스 0 (Door, 상태 Closed)"
};
```

- **스택은 VM 이 오류를 남길 때 만든다**(`Track::Fail`). 프레임을 맨 위부터 훑어 함수 이름과 자리를 붙인다(`AppendStack`).
  맨 위 프레임의 자리는 방금 꺼낸 명령(`pc - 1`)이다. 아래 프레임은 부를 때 `pc` 를 맡겨 두었으니(부른 명령 다음) 그 앞 명령, 곧 `CALL` 의 자리다.
  명령마다 소스 자리(`Proto::positions`)가 있어서 따로 기록할 것이 없다
- defer 본문의 오류도 본문 트랙의 오류에 건 트랙의 스택을 잇는다(`RunDefers`). 트랙을 끊을 때 돈 defer 의 오류는 끊긴 트랙이 멈춰 있던 자리의 스택을 잇는다
- watch 조건의 오류는 조건 트랙의 오류에 건 트랙의 스택을 잇는다(`RunCondition`). `WATCH` 가 들어갈 때 바로 보는 경우를 위해 `WATCH` 는 조건을 보기 전에 `pc` 를 프레임에 맡긴다
- **난 곳은 스케줄러가 붙인다**(`Report`). VM 은 인스턴스 번호만 알고 스크립트·상태 이름은 모른다. 오류를 모을 때 그 트랙의 인스턴스와 지금 상태로 적는다.
  `exit` 의 오류는 상태를 바꾸기 전에 나므로 나가는 상태가 찍힌다
- 호스트는 `TakeErrors` 로 이 구조를 받아 제 방식으로 찍으면 된다. 테스트와 CLI 는 `AppendDiagnostic` 으로 위처럼 찍는다
