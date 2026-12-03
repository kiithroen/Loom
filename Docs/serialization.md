# 바이트코드 직렬화

코드: [`Include/Loom/Serializer.h`](../Include/Loom/Serializer.h), [`Source/Loom/Serializer.cpp`](../Source/Loom/Serializer.cpp).
테스트: `Tests/Runner.cpp`(`Api/bytecode_serialization`).

## API

- `SerializeModule(const Module& module, const StringPool& strings)` → `std::vector<uint8_t>`
- `DeserializeModule(std::span<const uint8_t> bytes, StringPool& strings)` → `DeserializeResult`
- `EmitBytecodeHeader(std::span<const uint8_t> bytes, symbolName, namespaceName = {})` → C++ `constexpr uint8_t` 배열 헤더 문자열
- CLI: `loom build [--no-fold] [--tick-rate N] [--test-host] [--header <심볼>] [--namespace <이름>] -o <출력> <파일> [파일...]`

## 포맷

리틀 엔디안 고정 바이너리 포맷이다.

1. 매직 `"LOOM"` (4바이트) + 버전 `uint32_t` (`2`)
2. 문자열 테이블: `Proto::constants`, `FieldInfo::initial`, `ConstArray::elements` 에 등장하는 `ValueType::String` 을 중복 제거해 저장하고, 역직렬화 시 `strings.Intern` 으로 새 `StringId` 를 발급한다
3. `hostNames`, `files`
4. `functions`: `Proto` 메타데이터, 명령어(`Instruction`), 소스 위치(`SourcePos`), 상수 테이블
5. `scripts`: `ScriptInfo` (`fields`, `states`, `any`, `events`, `signals`)
6. `arrays`: `ConstArray` (`name`, `elementType`, `elements`)

## 역직렬화 검증

손상된 입력에는 예외 없이 `DeserializeResult::Ok() == false` 와 오류 메시지를 돌려준다. VM 은 명령을 검사 없이 돌리므로 읽기는 두 단계로 막는다.

- **읽는 동안**: 개수 필드는 항목 하나의 최소 바이트 수와 곱해 남은 바이트를 넘으면 거부한다(손상된 개수로 큰 메모리를 잡지 않는다). 열거형 값과 문자열 테이블 번호의 범위를 본다
- **다 읽은 뒤**(`ValidateModule`): 명령마다 레지스터(`maxRegisters` 미만)·상수·함수·호스트 함수·필드·상태·시그널·상수 배열 번호와 점프 대상, `CALL` 인자 창, `CALLHOSTV` 인자 수 워드, `WATCH` 뒤 `JMP`, `DEFER` 의 함수가 defer 본문인지와 넘길 변수 수를 본다. 함수는 `RETURN` 으로 끝나야 한다. 상태의 핸들러 번호, 이벤트 핸들러 수, 처음 상태, 필드 초기값 타입도 본다

호스트 함수의 인자 수는 모듈만으로는 알 수 없어 보지 않는다(`Scheduler::Create` 의 `CheckHost` 가 호스트 이름 목록이 같은지만 본다).

골든 테스트의 `Compiler(바이트코드)`·`Vm(바이트코드)`·`Tracks(바이트코드)` 묶음이 컴파일한 모든 모듈을 직렬화했다가 다시 읽어 같은 기대 파일과 견준다.
