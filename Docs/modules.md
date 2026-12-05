# 다중 파일 컴파일

코드: [`Include/Loom/Compiler.h`](../Include/Loom/Compiler.h), [`Source/Loom/Compiler.cpp`](../Source/Loom/Compiler.cpp). 테스트: [`Tests/CoreApiTests.cpp`](../Tests/CoreApiTests.cpp) (`Api/multi_file`).

여러 `.loom` 소스 파일을 하나의 `Module`로 합쳐 컴파일한다.

## 파이프라인

`CompileUnits(units, strings, host, options)`는 `SourceUnit{name, source}` 배열을 받아 다음 순서로 처리한다.

1. **렉싱과 파싱**: `units[i]`마다 `Lex(source, i)`와 `Parser(tokens, name)`를 실행한다. 모든 토큰에 파일 인덱스 `Token::file = i`가 기록된다.
2. **파싱 오류 수집**: 한 파일에서 파싱 오류가 나더라도 나머지 파일을 끝까지 파싱해 모든 파싱 오류를 입력 파일 순서대로 모아 반환한다.
3. **AST 병합**: 파싱 오류가 없으면 모든 파일의 최상위 문장을 순서대로 하나의 `std::vector<StmtPtr>`에 이어 붙여 단일 `Module`로 컴파일한다.

## 이름 공간과 실행 규칙

- **공유 이름 공간**: 모든 파일의 최상위 함수와 스크립트는 하나의 이름 공간을 공유한다. 선언 순서와 무관하게 다른 파일의 함수를 호출할 수 있고, 파일 간 중복 이름이나 호스트 함수와의 충돌은 컴파일 오류다.
- **effect 검사**: `InferEffects`가 전체 함수를 한 번에 분석하므로, 다른 파일에 정의된 멈추는 함수를 `update`나 `exit`에서 부르는 것도 컴파일 타임에 잡는다.
- **최상위 문장(`main`)**: 각 파일의 최상위 문장들은 입력 파일 순서대로 `0`번 함수(`main`)에 이어 붙는다.

## 파일 위치 추적

| 단계 | 저장 위치 | 용도 |
|---|---|---|
| 렉서 | `Token::file` | `Module::files` 인덱스 (단일 소스는 `-1`) |
| 파서 | `Diagnostic::file` | 파싱 오류 파일 이름 |
| 컴파일러 | `Proto::positions[pc].file`, `Diagnostic::file` | 바이트코드 명령 위치와 컴파일 오류 파일 이름 |
| VM | `Diagnostic::file`, `StackFrame::file` | 런타임 오류와 호출 스택의 파일 이름 |

진단 정렬은 파일 인덱스 → 줄 → 열 순서다. `Module::files`가 비어 있는 단일 파일 `CompileProgram` 경로에서는 파일 이름을 출력하지 않는다.

## CLI와 게임 연결

- **CLI**: `loom dis|run|ticks [--no-fold] <파일> [파일...]`로 여러 파일을 넘겨 컴파일·실행할 수 있다.
- **게임 런타임**: `ScriptRuntime::LoadDirectory(dir)`(두 샘플의 `World::LoadScripts` 가 부른다)가 디렉터리 안의 `.loom` 파일을 파일명 오름차순으로 정렬해 결정적 순서로 `CompileUnits`에 넘긴다.
