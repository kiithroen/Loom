# 바이트코드 직렬화

코드: [`Include/Loom/Serializer.h`](../Include/Loom/Serializer.h), [`Source/Loom/Serializer.cpp`](../Source/Loom/Serializer.cpp)(쓰기·읽기),
[`Source/Loom/SerializerValidate.cpp`](../Source/Loom/SerializerValidate.cpp)(읽은 모듈 검증, `ValidateModule`).
테스트: `Tests/CoreApiTests.cpp`(`Api/bytecode_serialization`, 검증 규칙마다 고친 모듈을 거부하는지 보는 `Api/bytecode_validation`, 상수 목록을 싣고 검증하는 `Api/exported_constants`).

## API

- `SerializeModule(const Module& module, const StringPool& strings)` → `std::vector<uint8_t>`
- `DeserializeModule(std::span<const uint8_t> bytes, StringPool& strings)` → `DeserializeResult`
- `EmitBytecodeHeader(std::span<const uint8_t> bytes, symbolName, namespaceName = {})` → C++ `constexpr uint8_t` 배열 헤더 문자열
- CLI: `loom build [--no-fold] [--tick-rate N] [--test-host] [--header <심볼>] [--namespace <이름>] -o <출력> <파일> [파일...]`

## 포맷

리틀 엔디안 고정 바이너리 포맷이다.

1. 매직 `"LOOM"` (4바이트) + 버전 `uint32_t` (`kFormatVersion`). 버전이 다르면 읽지 않는다
2. 문자열 테이블: `Proto::constants`, `FieldInfo::initial`, `ConstArray::elements`, `ConstantInfo::value` 에 등장하는 `ValueType::String` 을 중복 제거해 저장한다. 역직렬화는 읽는 동안 테이블 순번을 임시 `StringId` 로 쓰고, 검증을 통과한 뒤에야 `strings.Intern` 으로 인터닝해 바꿔 끼운다. 거부한 입력의 문자열은 풀에 남지 않는다
3. 호스트 함수마다 이름(`hostNames`)과 시그니처(`hostSignatures`), 그다음 `files`
4. `functions`: `Proto` 메타데이터, 명령어(`Instruction`), 소스 위치(`SourcePos`), 상수 테이블
5. `scripts`: `ScriptInfo` (`fields`, `states`, `any`, `events`, `signals`, `constants`)
6. `arrays`: `ConstArray` (`name`, `elementType`, `elements`)
7. `constants`: 맨 바깥 `ConstantInfo` (`name`, `type`, `value`, `array`)

## 역직렬화 검증

손상된 입력에는 예외 없이 `DeserializeResult::Ok() == false` 와 오류 메시지를 돌려준다. VM 은 명령을 검사 없이 돌리므로 읽기는 두 단계로 막는다.

- **읽는 동안**: 개수 필드는 항목 하나의 최소 바이트 수와 곱해 남은 바이트를 넘으면 거부한다(손상된 개수로 큰 메모리를 잡지 않는다). 열거형 값과 문자열 테이블 번호의 범위를 본다
- **다 읽은 뒤**(`ValidateModule`):
  - **번호**: 명령마다 레지스터(`maxRegisters` 미만)·상수·함수·호스트 함수·필드·상태·시그널·상수 배열 번호와 점프 대상, `CALL` 인자 창, `CALLHOSTV` 인자 수 워드, `WATCH` 뒤 `JMP`, `TRACK`·`WATCH`·`DEFER` 가 넘길 변수 수를 본다. 함수는 `RETURN` 명령으로 끝나야 한다(마지막 워드가 `CALLHOSTV` 의 인자 수면 안 된다). 상태의 핸들러 번호, 이벤트 핸들러 수, 처음 상태, 필드 초기값 타입, 상수(`ConstantInfo`)의 값 타입과 상수 배열 번호·요소 타입도 본다. 모든 상태에 붙는 칸(`ScriptInfo::any`)은 `enter`·`exit` 를 가질 수 없다
  - **watch·defer 짝**: 명령마다 건 defer 수와 watch 중첩을 따라가며 갈림길에서 수가 맞는지, `UNWATCH`·`UNDEFER` 가 그 블록에서 건 것만 푸는지, 흐름이 명령 밖이나 데이터 워드로 나가지 않는지 본다. watch 중첩은 `kMaxWatchNesting` 단까지다
  - **함수 종류**: 0 번 함수(main)는 스크립트 밖(`script` 가 -1)의 `Function` 이다. `CALL` 은 `Function`, `TRACK` 은 `Track`, `WATCH` 는 `Condition`, `DEFER` 는 `Defer` 를 부른다. 상태의 핸들러 칸은 그 스크립트의 `Handler` 를 가리키고, 그 핸들러가 받는 인자 수는 `enter`·`exit`·`update` 면 0, `on` 이면 그 이벤트의 인자 수다
  - **스크립트 일치**: `CALL`·`TRACK`·`WATCH`·`DEFER` 로 부르는 함수의 `script` 는 -1 이거나 부르는 함수의 것과 같다. 불린 함수는 부른 트랙의 인스턴스에서 돌기 때문이다. 스크립트 밖의 함수는 `GETF`·`SETF`·`GO`·`ISSTATE`·`EMIT`·`WAITS` 를 쓸 수 없다
  - **멈출 수 없는 자리**: 함수마다 멈출 수 있는지(`WAIT`·`WAITS`·`TRACK`·`JOIN`·멈추는 호스트 함수)와 `go` 할 수 있는지(`GO`)를 `CALL` 을 따라 전이적으로 정한다(컴파일러의 `InferEffects` 와 같은 규칙). `update` 핸들러는 멈출 수 없고, `exit` 핸들러·`Condition`·`Defer` 는 멈출 수도 `go` 할 수도 없다. 오류는 까닭의 길(`Deep → Mid → Nap → WAIT`)을 보인다.
    멈추는 호스트 함수는 이름이 `Wait`(object 멤버는 `object.Wait`)로 시작하는 것으로 안다. `Host::Add` 가 이름과 `waits` 표시를 맞추고, `CheckHost` 가 돌리는 호스트의 이름 목록이 모듈의 것과 같은지 보기 때문이다

호스트 함수의 인자 수는 돌릴 호스트를 알아야 하므로 여기서 보지 않는다. `Scheduler::Create` 의 `CheckHost` 가 호스트 이름 목록과 시그니처(인자·반환 타입, 가변 인자·멈춤·속성·포맷 인자 여부, `Host::Signature`)가 같은지와 `CALLHOST` 의 인자 레지스터가 범위 안인지 본다.

골든 테스트의 `Compiler(바이트코드)`·`Vm(바이트코드)`·`Tracks(바이트코드)` 묶음이 컴파일한 모든 모듈을 직렬화했다가 다시 읽어 같은 기대 파일과 견준다.
