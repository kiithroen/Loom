# VM

트랙(코루틴) 해석 고리, 스케줄러, 명령 예산, 오류 스택, 문자열 GC, 바이트코드 직렬화의 구현 규칙이다. 겉 의미는 [`language.md`](language.md), 명령을 내는 쪽은 [`compiler.md`](compiler.md), 호스트 바인딩은 [`host.md`](host.md) 다.

코드: `Include/Loom/Value.h`, `Include/Loom/Opcode.h`, `Include/Loom/Vm.h`, `Include/Loom/Scheduler.h`, `Include/Loom/Serializer.h`, `Source/Loom/Vm.cpp`, `Source/Loom/Scheduler.cpp`, `Source/Loom/Operations.cpp`, `Source/Loom/Serializer.cpp`, `Source/Loom/SerializerValidate.cpp`, `Source/Loom/Debug.cpp`
테스트: `Tests/Vm/`, `Tests/Tracks/`, `Tests/CoreApiTests.cpp`(`Api/bytecode_serialization`·`Api/bytecode_validation`·`Api/string_gc`), `Tests/CoreRuntimeTests.cpp`(`Api/object_handles`)

## 값과 명령

- `Value` 는 종류 표시(`ValueType`)와 공용체로 24바이트이고 문자열은 `StringId`, 오브젝트는 `ObjectHandle` 이라 힙 할당이 없다
- 타입별 명령(`ADDI`·`ADDF` …)은 종류 표시를 읽지 않지만 쓰는 값에는 늘 붙인다(`EQ`·GC·호스트 경계가 읽는다)
- 연산 규칙(정수 넘침은 감싸기, 0 쪽 자르기, 0 으로 나누면 오류)은 `Operations.cpp` 한 곳에 있고 컴파일러의 상수 접기도 같은 함수를 쓴다
- 명령은 32비트 고정 폭(op·`A` 8비트, `B`·`C` 8비트 또는 `Bx` 16비트)이고 점프 거리는 `Bx - kJumpBias` 다. `CALLHOSTV` 다음 워드는 인자 수다. 목록은 `Opcode.h` 의 `LOOM_OPCODES` 가 원본이다

## 트랙

`Track` 은 값 스택 `stack_`(모든 함수의 레지스터)과 프레임 `frames_`(`{proto, pc, base}`)를 가진 코루틴이다. `Track::Resume` 이 해석 고리다.

- 맨 위 프레임의 `code`·`R`(= `stack_` + `base`)·`pc` 를 지역 변수로 꺼내 돈다. **부르기·돌아오기 뒤에는 다시 꺼낸다.** 값 스택이 커지면 `R` 이 무효가 된다
- `code[pc++]` 로 꺼내므로 오류 자리는 방금 꺼낸 명령(`pc - 1`)이다. `INDEX`·`LEN` 은 표 번호·첨자 범위를 실행 중에 본다

**멈추는 것은 `pc` 를 프레임에 맡기고 `Resume` 에서 돌아오는 것뿐이다.** 함수 호출은 C++ 재귀가 아니라 `frames_` 쌓기라서 함수 몇 단 안에서 멈춰도 C++ 스택에는 `Resume` 하나뿐이다(색 없는 코루틴). 트랙은 스케줄러를 모르고 돌려준 상태로 알린다.

`TrackState` 는 `WAIT`(1 이상) → `Waiting`, `TRACK` → `Spawning`, `JOIN` → `Joining`, 멈추는 호스트 함수 → `HostWaiting`, 꺼진 시그널의 `WAITS` → `SignalWaiting`, `GO` → `Going`, 맨 아래 `RETURN` → `Finished`, 오류 → `Failed` 다.

`TrackMode` 가 `Update`·`Exit`·`Condition`·`Defer` 면 멈출 수 없고 `Update` 말고는 `go` 도 못 한다(컴파일러와 역직렬화 검증이 막고 VM 은 `LOOM_ASSERT`).

### 호출 규약

- `CALL A Bx`: `pc` 를 맡기고 `base + A` 를 새 `base` 로 프레임을 쌓는다(`Enter`). 부르는 쪽 `R[A]..` 의 인자가 그대로 `r0..` 이고, 부르는 쪽의 살아 있는 값은 모두 `R[A]` 아래라 창이 겹쳐도 안전하다. 깊이는 `kMaxCallDepth` 까지다
- `RETURN A`: 결과를 먼저 꺼내고, 이 함수의 defer 를 안쪽 것부터 돌리고, 프레임을 내리고, 이 함수의 watch 를 버린다. 결과는 부르는 쪽 `R[A]` 에 둔다
- `CALLHOST`·`CALLHOSTV`: 인자 `R[A..]` 를 복사 없이 넘기고 결과를 `R[A]` 에 둔다. 콜백 **전에** `pc` 를 맡긴다(콜백 안의 `Despawn` 이 이 트랙의 defer 를 돌리고 그 오류 스택이 이 자리를 쓴다). 돌아와서 인스턴스가 파괴됐으면(`OwnerGone`) 남은 defer 를 돌리고 끝낸다(`Abandon`)

### 멈추는 호스트 함수

콜백이 `HostCall::waitUntil` 을 채우면 트랙은 그 함수와 결과 칸을 들고 `HostWaiting` 이 된다. 스케줄러가 `PollHostWait` 로 묻고, 끝났으면 결과를 그 칸에 넣고 다음 명령부터 돌린다. 끝나기 전에 끊기면(`go`·`Despawn`·재시작·watch 컷·`KillAll`) `CancelHostWait` 가 `onCancel` 을 부른다.

### watch 와 defer

- watch 는 `Watch{depth, function, captured, cutPc, deferMark}` 로 바깥 것부터 쌓인다. `WATCH` 는 다음 `JMP` 를 함께 읽어 `cutPc` 를 정하고 걸자마자 조건을 한 번 본다. `CheckWatches` 는 바깥 watch 부터 본다
- `RunCondition` 은 건 함수의 지역 변수를 볼 때마다 복사해 조건을 자식 트랙(`Condition` 모드)으로 돌린다
- `Cut`: 멈춘 호스트 함수를 끊고, `deferMark` 뒤에 건 defer 를 안쪽 것부터 돌리고, 프레임을 `depth` 까지 버리고, 그 watch 와 안쪽 watch 를 버리고, `pc = cutPc` 로 `Ready` 가 된다
- `RunDefer` 는 맨 뒤 defer 를 **꺼낸 뒤** 본문을 자식 트랙(`Defer` 모드)으로 돌린다. 그래서 겹쳐 불려도 두 번 돌지 않는다
- 블록 끝(`UNDEFER`)·`RETURN`·watch 컷에서 본문이 오류면 그 트랙이 오류로 멈춘다. 끊길 때(`Unwind`)는 걸린 것을 모두 돌리고 오류는 모아 돌려준다
- 조건·defer 본문은 C++ 재귀라 겹침 깊이(`nestLevel_`)가 `kMaxNestedTracks` 를 넘으면 오류다. 네이티브 스택이 작은 웹을 지킨다

## 스케줄러

`Scheduler` 는 트랙 목록 `tracks_`(`std::deque<Entry>`, 만든 순서)와 인스턴스 슬롯을 들고 게임의 고정 틱마다 `Tick` 을 돈다.

```
Tick:
  DispatchEvents            보낸 순서대로
  update                    슬롯 순서, 이번 틱에 상태에 들어온 인스턴스 제외.
                            any 것 → go 하지 않았으면 지금 상태 것
  돌 트랙이 없을 때까지:
    for i in 0 .. tracks_.size()-1    돌다 붙은 트랙도 돈다
      첫 바퀴면 watch 조건을 본다
      Runnable 이면 Run
  Sweep                     끝나거나 끊긴 트랙(keep 제외), 파괴된 인스턴스
  GC                        문턱을 넘었거나 미뤄 둔 회수가 있으면
  now_ += 1
```

- `Runnable`: `Ready`·`Waiting` 은 `wakeTick <= now`, `Joining` 은 `liveChildren == 0`, `HostWaiting` 은 `PollHostWait()`, `SignalWaiting` 은 시그널이 켜졌는지다. 끊긴 트랙은 돌지 않는다
- `Run` 은 트랙을 멈출 때까지 돌린다. `Spawning` 이면 자식을 맨 뒤에 붙이고 **바로 이어 돌린다**(연속한 `TRACK` 이 같은 틱에 다 나간다). `Finished`·`Failed` 는 `End`(부모의 `liveChildren` 을 줄인다), `Going` 은 `Transition` 이다
- **여러 바퀴 도는 까닭**: 자식은 부모보다 뒤 번호다. 자식이 끝나거나 뒤 트랙이 시그널을 켜면 앞 트랙 차례는 지났으니 한 바퀴 더 돌아 같은 틱에 풀어 준다. 합류·시그널로만 다시 돌아 바퀴 수는 유한하다
- watch 조건은 첫 바퀴에서만 본다. 앞 번호 트랙이 바꾼 값은 이 틱에, 뒤 번호 트랙이 바꾼 값은 다음 틱에 본다
- 트랙 목록이 `deque`, 인스턴스가 `unique_ptr` 라서 도는 도중 `SpawnScript` 가 붙여도 트랙과 필드가 옮겨지지 않는다
- `update`·`exit` 는 트랙 목록에 넣지 않고 재사용 버퍼(`ScratchGuard`)의 임시 트랙으로 그 자리에서 끝까지 돈다. `FlushEvents` 는 시계를 넘기지 않고 쌓인 이벤트만 처리한다
- 런타임 오류는 난 순서대로 모아 `TakeErrors` 로 꺼내고, 트랙 하나가 멈춰도 나머지는 돈다

### 이벤트

- `SendEvent` 는 인자 수·타입을 그 자리에서 본다(int → float, nil → 빈 핸들). 선언하지 않은 이벤트는 `SendStatus::Ignored`, 없는 인스턴스·틀린 인자는 `Error` 다. 쌓을 때 대상을 **핸들**로 들어 그사이 슬롯이 재사용돼도 새 인스턴스로 가지 않는다
- `DispatchEvents`: 상태 칸이 `kIgnoredHandler` 면 버리고, 비었으면 `ScriptInfo::any` 의 것을 쓴다. 같은 이벤트의 핸들러와 그 트랙 블록(`Entry::event`)을 끊고(재시작) 새 핸들러를 그 자리에서 첫 대기까지 돌린다

### 인스턴스와 상태 전환

- `SpawnScript` 는 필드를 초기값으로 채우고 initial 상태의 `enter` 를 붙인다. `FieldInit` 을 주면 없는 필드·중복 지정·타입 불일치·무효 문자열에서 인스턴스를 만들지 않고 `SpawnResult::error` 를 돌려준다.
- 필드 값 승격(`FieldAcceptsType`): 같은 타입이거나 int → float, nil → 빈 핸들만 받고 바꿔 넣는다. `FieldInit` 의 문자열은 `Intern` 으로 영구로 올리고 `SetField` 는 올리지 않는다(필드가 루트다). `SetField` 는 실패하면 `false` 와 `error`, `GetField` 는 죽은 인스턴스·없는 필드면 `nullopt` 다. private 필드(`public` 을 붙이지 않은 필드)는 내부 이름이라 소스의 이름으로는 `FieldInit`·`GetField`·`SetField`·`FindField` 모두 없는 필드다
- `Transition`:
  1. `KillTracks` 로 그 인스턴스의 트랙을 **나중에 만든 것부터** 끊는다(자식의 defer 가 부모 것보다 먼저 돈다). `Kill` 은 멈춘 호스트 함수를 끊고 예산을 채운 뒤 `Unwind` 한다
  2. 지금 상태의 `exit` 를 그 자리에서 돌린다(`Instance::exiting` 이 겹쳐 도는 것을 막는다). 1·2 뒤마다 defer·`exit` 안의 `Despawn` 으로 인스턴스가 파괴됐으면 그친다
  3. 시그널을 모두 끄고 상태를 바꾼 뒤 새 `enter` 를 붙인다. 뒤에 붙으므로 같은 틱 이번 바퀴에 돈다
- `update` 는 `KillTracks` 가 닿지 않아 `go` 하면 전환 전에 제 defer 를 돌리고, 도는 동안 `updateTrack_` 에 적혀 `Despawn` 이 `Unwind` 한다
- 한 틱에 `kMaxTransitionsPerTick` 번을 넘는 `go` 는 그 트랙만 오류로 멈춘다. 전환마다 새 `enter` 가 새 예산으로 돌아 예산으로는 같은 틱의 순환을 끊지 못한다
- `Despawn`: 생존 표시를 끄고, 돌고 있는 `update` 를 `Unwind` 하고, `KillTracks`, 쌓인 이벤트를 지우고, `exit` 를 돈다. 틱 밖이면 바로 `Sweep` 하지만 defer·`exit` 안의 `Despawn` 은 가장 바깥 것이 끝날 때 정리한다(`despawnDepth_`)
- `KillAll` 은 모든 트랙을 끊으며 멈춘 호스트 함수의 `onCancel` 만 부른다(defer·`exit` 는 돌리지 않는다). 스케줄러를 버리거나 모듈을 바꾸기 전에 부른다

### 상수 읽기

`Module::FindConstant` 는 맨 바깥 상수, `ScriptInfo::FindConstant` 는 그 스크립트 상수의 `ConstantInfo` 를 이름으로 준다(없으면 `nullptr`). 스칼라는 `value`(enum 은 int, 초 리터럴은 틱 수 int)에 있고 `array` 가 -1 이다. 스칼라 요소 상수 배열은 `array` 가 `Module::arrays` 번호, `type` 이 요소 타입이고 요소는 `Module::ArrayOf` 로 읽는다. 레코드 상수·레코드 배열은 남기지 않는다. private 상수(맨 바깥의 `private` 상수, `public` 을 붙이지 않은 스크립트 상수)는 남기지 않는다(`exportPrivateConstants` 면 내부 이름으로 남는다).

### 오브젝트 핸들

`ObjectHandle{id, generation}` 이고 `generation == 0` 이 빈 핸들이다. `SpawnScript` 는 가장 작은 빈 슬롯을 쓰며 세대를 1 올린다(0 은 건너뛴다). `ResolveHandle` 은 슬롯이 살아 있고 세대가 같을 때만 인스턴스 번호를 주므로 옛 핸들은 재사용된 슬롯을 가리키지 않는다.

## 명령 예산

트랙 하나가 한 틱에 돌 수 있는 명령 수로, 대기 없는 고리가 `Tick` 을 세우지 못하게 한다.

- **검사는 해석 고리의 명령 꺼내기 직후 한 곳이다.** 지역 변수 `budget` 이 0 이면 그 명령 자리의 오류로 `Failed`, 아니면 하나 줄인다. 고리를 나가거나 콜백·자식 트랙을 부르기 전에 `budget_` 에 되써 둔다
- 다음 틱으로 미루지 않고 오류로 멈춘다(나눠 돌리면 `update` 가 멈추지 않는다는 약속이 깨진다)
- `Refill` 은 `Entry::budgetTick` 이 지금 틱과 다를 때만 채운다(같은 틱에 다시 돌면 남은 것을 쓴다). `update`·`exit` 는 돌 때마다 채우고, 조건·defer 본문은 건 트랙의 남은 예산을 쓴다. 끊을 때는 채운 뒤 `Unwind` 해 지난 틱에 다 쓴 트랙도 defer 가 돈다
- 크기는 `SetInstructionBudget`, 기본값은 `kDefaultInstructionBudget` 이다

## 오류 스택

`Diagnostic` 은 줄·열·메시지·파일이고, 런타임 오류는 `stack`(맨 위부터 `StackFrame`)과 `where` 도 있다.

- `Track::Fail` 에서 `AppendStack` 이 프레임을 맨 위부터 훑는다. 맨 위는 방금 꺼낸 명령, 아래 프레임은 맡겨 둔 `pc` 의 앞 명령, 곧 `CALL` 자리다. 그래서 **멈추거나 콜백을 부르기 전에 `pc` 를 맡기는 것**이 스택이 맞는 조건이다
- 함수 이름은 `Proto::name` 이고, 트랙 블록·조건·defer 본문은 `FrameName` 이 `track 블록(줄:열)`·`watch 조건(줄:열)`·`defer(줄:열)` 로 감싼다
- 조건·defer 본문의 오류는 자식 스택 아래에 건 트랙의 스택을 잇는다. 끊을 때 돈 defer 는 끊긴 트랙이 멈춰 있던 자리를 잇는다. 트랙 블록은 띄운 쪽을 잇지 않는다
- `where`(`인스턴스 0 (Door, 상태 Closed)`)는 VM 이 이름을 몰라 스케줄러의 `Report` 가 붙인다. `AppendDiagnostic` 은 위 `kStackHead` 단, 아래 `kStackTail` 단만 찍는다

## 문자열과 GC

- `StringPool` 은 1부터 세는 `StringId` 로 슬롯을 가리키고 같은 내용은 하나만 둔다. 컴파일 상수는 `Intern`(영구), 실행 중 `CONCAT`·호스트 함수가 만든 것은 `InternDynamic`(회수 대상)이다. 동적 문자열을 `Intern` 하면 영구로 올린다
- 표시-청소다. 문자열은 다른 값을 가리키지 않아 루트만 훑는다: 끊기지 않은 트랙의 값 스택(끝난 트랙은 결과만), 살아 있는 인스턴스의 필드, 쌓인 이벤트 인자
- **회수는 틱 끝에서만 한다.** `DynamicCount() >= GcThreshold()` 면 돈다(`SetGcThreshold(0)` 은 자동 회수를 끈다). 틱 도중의 `CollectGarbage()` 는 0 을 돌려주고 틱 끝으로 미룬다. 도는 `update`·`exit`·defer 의 임시 트랙과 꺼내 둔 이벤트 인자가 루트에 없기 때문이다
- **함정: 호스트가 든 동적 `StringId`(`GetField`·호스트 함수 인자로 받은 것)는 루트가 아니므로 틱을 넘어 들고 있으면 안 된다.** 회수한 슬롯은 세대 번호 없이 다시 쓰여 옛 번호가 다른 문자열을 가리킨다. 넘겨 쓰려면 `std::string` 으로 복사하거나 `Intern` 한다

## 직렬화

`SerializeModule`·`DeserializeModule`(`DeserializeResult`)·`EmitBytecodeHeader`(C++ 배열 헤더)이고 CLI 는 `loom build` 다. 리틀 엔디안 고정 포맷이고 순서는 매직 `"LOOM"`, 버전(`kFormatVersion`, 다르면 읽지 않는다), 문자열 표, 호스트 함수 이름·시그니처, `files`, `functions`(메타, 명령, `positions`, 상수), `scripts`, `arrays`, 맨 바깥 `constants` 다. 실행 상태는 싣지 않는다.

**역직렬화 검증**: VM 은 명령을 검사 없이 돌리므로 읽을 때 막는다. 손상된 입력에도 예외 없이 오류를 돌려준다.

- 읽는 동안: 개수 필드는 항목 최소 바이트 수와 곱해 남은 바이트를 넘으면 거부한다(`ReadCount`). 문자열은 표 순번을 임시 `StringId` 로 쓰다가 **검증을 통과한 뒤에** `Intern` 해 바꿔 끼운다(거부한 입력의 문자열은 풀에 남지 않는다)
- `ValidateModule`: 번호 범위와 점프 대상(데이터 워드 금지), 흐름을 따라 defer 수·watch 중첩(`kMaxWatchNesting` 까지)이 갈림길마다 맞고 `UNWATCH`·`UNDEFER` 가 그 블록 것만 푸는지, 함수 종류(`CALL` → `Function`, `TRACK` → `Track`, `WATCH` → `Condition`, `DEFER` → `Defer`, 상태 칸 → `Handler`), 불린 함수의 `script` 가 -1 이거나 부른 쪽과 같은지, enum 타입 이름을 단 이벤트 인자가 `Int` 인지, 효과 규칙(`InferEffects` 와 같다)을 본다. 멈추는 호스트 함수는 이름이 `Wait`(object 멤버는 `object.Wait`)로 시작하는 것으로 안다(호스트 등록이 그렇게 강제한다)
- 호스트 쪽은 `Scheduler::Create` 의 `CheckHost` 가 본다. 이름 목록과 시그니처(`Host::Signature`)가 같은지, `CALLHOST` 인자 레지스터가 범위 안인지다. 다르면 `CALLHOST` 가 번호로 엉뚱한 함수를 부른다
- 골든 `…(바이트코드)` 묶음이 모든 모듈을 직렬화했다 다시 읽어 같은 기대 파일과 견준다

## 돌리기와 보기

`loom run 파일`(스크립트마다 인스턴스 하나, main 을 끝까지)과 `loom ticks`(줄마다 틱)로 돌리고, 실행 중에는 `SetTraceHooks`·`InspectTracks`·`LastTickStats` 로 본다.
