# 편집기 지원

언어 서버 `loom lsp` 와 VS Code 확장이다. 서버는 실제 컴파일러를 쓰므로 편집기의 오류와 타입은 빌드와 같다.

코드: `Source/Lsp/`, `Tools/vscode-loom/`
테스트: `Tests/LspTests.cpp`(묶음 `lsp`)

## 언어 서버

- `Analysis.*`(`Project`)가 파일 묶음을 오류 복구로 파싱하고, `Binder.h` 가 선언 모으기 → 타입 이름 풀기 → 파일마다 묶기 순서로 심볼 표를 만든다. 이름은 지역 → 스크립트 멤버(조상 포함) → 전역 → 호스트 → 내장 순서로 찾는다
- `Features.cpp` 는 기능별 답, `Server.cpp` 는 JSON-RPC·문서·프로젝트 관리다
- 스레드가 없다. 메시지를 하나씩 처리하고, 쌓인 입력이 없고 타자가 잠시 멈췄을 때만 컴파일해 진단을 보낸다. 바뀔 때마다 그 프로젝트를 처음부터 다시 묶는다
- 분석 계층의 자리는 1 부터 세는 줄·코드 포인트 칸이고, 서버가 LSP 의 0 부터 세는 UTF-16 칸으로 바꾼다

## 프로젝트 묶기

- `.loom` 의 폴더부터 위로 `host_manifest.json` 을 찾는다. 찾으면 매니페스트 폴더 바로 아래 스크립트 뿌리(`Game/<게임>/Scripts`)와 하위 폴더의 `.loom` 전부를 게임 런타임과 같은 순서로 한 프로젝트로 묶고, 호스트와 틱 레이트는 매니페스트에서 복원한다. 진단 컴파일, 초 리터럴 hover 의 틱 수, `TickRate` 설명이 그 틱 레이트를 쓴다
- `<매니페스트 폴더>/Mods/<모드>/Scripts` 아래 파일은 기본 `Scripts` 위에 그 모드 하나를 게임과 같은 규칙으로 얹어 모드마다 한 프로젝트로 묶는다([`framework.md`](framework.md) "모드"). 진단과 작업 영역 기호는 모드 폴더 파일 것만 내고, 모드 때문에 기본 파일에서 난 오류는 모드 첫 파일의 맨 앞에 `기본 스크립트 <상대 경로>:줄:칸` 으로 모은다
- 매니페스트가 없으면 파일 하나를 표준 함수와 테스트 호스트, 기본 틱 레이트로 분석한다(`Tests/` 골든 스크립트)
- 열린 문서는 편집 중인 글을 쓴다. 매니페스트는 바뀌면 다시 읽고, 못 읽으면 표준 함수만으로 분석하며 출력 창에 까닭을 남긴다
- 작업 영역을 훑을 때(작업 영역 기호) 점·`build` 로 시작하는 폴더, `node_modules`·`dist`, Unreal 산출물(`Binaries`·`Intermediate`·`Saved`·`DerivedDataCache`), 서브모듈 폴더 `External` 에 들어가지 않는다

## 기능

| 기능 | 동작 |
|---|---|
| 진단 | 프로젝트 전체를 컴파일해 파일마다 보낸다 |
| hover | 선언, 출처, 선언 위 `//` 주석(없으면 줄 끝 주석), 키워드 설명, 초 리터럴의 틱 수. 호스트 이름은 C++ 등록 자리 위 주석 |
| 정의로 이동 | 스크립트 선언. 호스트 이름은 매니페스트의 `source`(등록한 C++ 파일, [`host.md`](host.md) "매니페스트")에서 등록 문자열(`"이름"`·`"이름(`)을 찾은 자리라 프로젝트의 폴더 구조와 상관없다. `source` 가 없거나 그 파일에 없는 이름만 매니페스트 폴더 바로 아래와 `loom.hostSourceDirs` 아래 두 단계의 `.cpp`·`.h` 에서 처음 찾은 자리다 |
| 참조·강조·이름 바꾸기 | 프로젝트 전체. 이름 바꾸기는 프로젝트에 선언이 있는 이름만 된다(호스트·내장 이름, 이벤트는 안 된다) |
| 완성·인자 도움말 | `.` 뒤는 받는 쪽 멤버, `go`·`emit`·`on`·`ignore`·`script 이름 :` 뒤는 문맥 후보, 그 밖은 이름 찾기 순서 다음 키워드. 호스트 인자 이름은 매니페스트의 `paramNames` 다 |
| 개요·작업 영역 기호 | 스크립트·멤버·상태 트리. 작업 영역 기호는 매니페스트 프로젝트를 모두 찾는다 |
| 시맨틱 토큰 | 호스트 이름은 `defaultLibrary`, 멈추는 호스트 함수는 `async`, 상수·enum 멤버는 `readonly` |

## VS Code 확장

- 빌드: `Tools/vscode-loom` 에서 `npm ci` 후 `npm run package` 가 `Tools/loom-lang-<버전>.vsix` 를 만든다(`npm run check` 는 타입 검사). `.vsix` 는 커밋한다
- 설치: `code --install-extension Tools/loom-lang-<버전>.vsix`
- 서버 찾기: `loom.server.path`(`loom.exe` 나 그 폴더)를 먼저 보고, 없으면 작업 영역 전체에서 VS Code 파일 검색(`files.exclude`·`search.exclude` 에서 켠 패턴 제외)으로 찾은 `loom.exe` 중 가장 최근 것을 쓴다. 폴더 이름·깊이를 가정하지 않으므로 서브모듈 빌드(`External/Loom/build/Debug`)도 찾는다. Loom 을 쓰는 엔진 프로젝트는 `.vscode/settings.json` 에 `loom.server.path` 를 두는 것이 확실하다. `build.bat` 은 Debug 만 빌드하므로 경로를 Release 로 고정하면 옛 서버가 돈다. 빌드 출력이 잠기지 않게 복사해 띄우고, 원본이 다시 빌드되면 다시 띄운다
- 설정: `loom.server.path`, `loom.hostSourceDirs`, `loom.trace.server`. 명령 `Loom: 언어 서버 다시 시작`

## 언어를 바꿀 때

키워드·문장·선언·스코프·이름 찾기를 바꾸면 컴파일러와 함께 `Binder`, `Features.cpp`(완성 문맥, 키워드 목록, `KeywordDoc`), `Server.cpp` 의 `IsIdentifier` 키워드 집합, `Tools/vscode-loom/syntaxes/loom.tmLanguage.json`(필요하면 `snippets/loom.json`)을 맞추고 `.vsix` 를 다시 싼다.

## 아직 안 하는 것

| 것 |
|---|
| 포매터, 빠른 수정, 인레이 힌트, 접기 범위 |
