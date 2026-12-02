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

역직렬화는 모든 길이·인덱스·열거형 범위를 검사하며, 손상된 입력에 대해 예외 없이 `DeserializeResult::Ok() == false` 와 오류 메시지를 돌려준다.
