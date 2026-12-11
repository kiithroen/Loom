# 계층 구조

Loom 저장소는 단방향 의존성을 갖는 3계층(언어 `Loom::Core`, raylib 게임 프레임워크, 게임)으로 나눈다. 경계, 스레드·결정성 규칙, 게임 데이터 배치, 빌드 타깃을 적는다.

코드: `Include/Loom/`, `Source/`, `Framework/`, `Game/`, `Tests/`, `CMakeLists.txt`

```mermaid
flowchart TD
    Game["3계층: 게임"] --> Framework["2계층: 게임 프레임워크"]
    Framework --> Core["1계층: Loom::Core"]
    Framework --> Raylib["raylib (PC · 웹 · 안드로이드)"]
```

## 계층별 역할과 경계

| 계층 | 구성 | 책임 | 제약 |
|---|---|---|---|
| 1계층 `Loom::Core` | 렉서, 파서, 컴파일러, VM, 스케줄러, 직렬화, 호스트 바인딩, 표준 함수, JSON 읽기(`Loom/Json.h`), 폴더 나열(`Loom/FolderList.h`) | 스크립트 컴파일·실행, 결정적 틱 스케줄링 | 외부 라이브러리와 예외를 쓰지 않는다. 파일 시스템은 폴더 나열만 쓴다. 상위 계층을 참조하지 않는다 |
| 2계층 게임 프레임워크 | 헤드리스 공통 런타임과 raylib 플랫폼 셸(아래) | 3플랫폼 실행 루프, 캔버스, 입력·오디오·에셋, `Loom::Core` 통합, 게임 공통 도구 | 게임별 규칙을 넣지 않는다 |
| 3계층 게임 | 게임 규칙, 게임 전용 호스트 함수, 에셋, `.loom` 스크립트 | 스테이지·전투·UI·연출 | 프레임워크의 루프와 추상화 위에서만 돈다 |

게임도 헤드리스 시뮬레이션(`*_sim`: 월드, 호스트 바인딩, 데이터 읽기)과 raylib 앱(`Main.cpp`·`Renderer.cpp`·`Art.cpp`·`Capture.cpp`)으로 나눠, 게임 로직과 스크립트 연동을 창 없이 틱 단위로 테스트한다.

## 2계층: 헤드리스 공통 런타임과 플랫폼 셸

| 쪽 | 타깃 | 맡는 일 |
|---|---|---|
| 헤드리스 공통 런타임 | `loom_runtime`, `game_framework_headers`, `game_framework_data` | 스크립트 런타임과 개발 도구, 고정 틱 누적기, 월드 좌표 규약, 판정 모양, 오브젝트 테이블, 데이터 읽기, 타일 충돌, 칩튠 합성, 프로파일러 |
| 플랫폼 셸 | `game_framework`, `game_debug_ui` | 플랫폼별 메인 루프(`framework::RunApp`), 캔버스와 출력, 입력 장치·터치, 오디오, 에셋, 저장 파일, 디버그 패널 |

- 헤드리스 쪽 파일은 raylib 을 include 하지 않는다(`*_sim` 과 공통 테스트가 raylib 없이 링크한다). 헤더만인 도구는 `game_framework_headers`, 소스가 있는 것은 `game_framework_data` 에 둔다. 파일별 역할은 [`framework.md`](framework.md) 에 있다
- `loom_runtime` 은 스크립트 컴파일·실행과 개발 도구를 갖는다. 엔진과 상관없이 호스트가 쓰는 헤더만인 임베딩 도구(오브젝트 바인딩, 스크립트 칸, 답 기다리기, 고정 틱 루프)는 `Include/Loom/Embed/` 에 둔다([`host.md`](host.md) "호스트 쪽 도구"). 엔진에 붙일 때 가져가는 것은 `Include/Loom`·`Source/Loom` 이다. `Framework/` 는 게임 폴더를 include 경로로 열지 않는다
- 공개 헤더(`Include/Loom/*.h`)의 클래스와 `.cpp` 에 정의가 있는 자유 함수에는 `LOOM_API`(`Loom/Api.h`)를 단다. 기본은 빈 매크로라 정적 라이브러리 빌드는 그대로이고, Loom 을 DLL 로 나눠 쓰는 임베더(Unreal 에디터 빌드는 모듈마다 DLL 이다)가 컴파일 정의로 내보내기·가져오기 표시를 채운다. 헤더에만 있는 인라인·템플릿 코드와 `Source/Loom` 내부 헤더에는 달지 않는다. `LOOM_API` 클래스가 복사할 수 없는 멤버를 가지면 복사 연산을 명시적으로 지운다(MSVC 는 내보내는 클래스의 특수 멤버를 모두 만들려 한다). 새 공개 함수·클래스를 더할 때 함께 단다
- `ScriptRuntime` 의 `Load*` 는 새 모듈이 컴파일, `SetModuleCheck` 검사, 스케줄러 생성(`CheckHost`)을 모두 통과해야 바꾸고, 바꿀 때 옛 스케줄러를 `KillAll` 로 끊는다. 실패하면 돌던 모듈을 그대로 두므로 핫 리로드가 실패해도 게임이 계속 돈다

## 스레드

게임 코드는 메인 스레드 하나에서 돈다. 프레임 루프(`framework::RunApp`)가 입력 → 고정 틱(월드 시뮬레이션과 스크립트 VM) → 그리기 → 화면 출력을 차례로 하고, 스크립트의 동시성은 틱 안에서 정해진 순서로 번갈아 도는 코루틴(트랙)이다. 그래서 실행 순서가 결정적이고, 웹은 스레드에 필요한 SharedArrayBuffer(COOP·COEP 헤더) 없이 배포한다.

- 스레드를 새로 쓰지 않는다. 결정성과 무관한 일(에셋 로드·저장)을 나눠야 할 때도 상태를 공유하지 않고 메시지로만 주고받는다
- 게임 코드 밖의 스레드는 데스크톱·안드로이드의 raylib 오디오(miniaudio) 장치 스레드다. 게임은 메인 스레드에서 `UpdateMusicStream` 으로 BGM 을 채우고 동기화는 raylib 이 한다
- 안드로이드는 `native_app_glue` 가 게임 루프를 자바 UI 스레드와 다른 네이티브 스레드에서 돌린다. 수명주기 콜백도 그 스레드의 이벤트 폴링 안에서 불린다
- 웹은 pthread 없이 빌드해 브라우저 메인 스레드에서 돈다. 저장(IndexedDB)은 스레드가 아니라 비동기 콜백이다

## 결정성

같은 입력과 시드면 같은 결과가 나와야 한다. 헤드리스 테스트와 기대 파일이 이것에 기댄다.

- 해시 순서, 포인터 주소, 디렉터리 순회 순서에 기대는 반복을 쓰지 않는다. 폴더 안 파일은 `loom::ListFolderFiles` 가 상대 경로 바이트 순으로 나열하고, 런타임·`loom check`·언어 서버가 이 순서를 같이 쓴다
- 게임 상태는 고정 틱에서만 바뀐다. 틱 레이트는 화면 주사율과 따로 고정이고, 틱 사이를 보간해 그리지 않는다([`framework.md`](framework.md) "월드 좌표와 틱")
- 난수는 시드를 정한 `loom::StandardRandom`(`Loom/StdLib.h`)을 쓴다. 화면 흔들림(`Framework/ScreenFx.h`)처럼 연출만 바꾸는 값도 난수 없이 남은 틱으로 정한다
- 테스트의 시간은 틱 수로 잰다. 벽시계는 결과에 영향을 주지 않는 측정(프로파일러)에만 쓴다

## 게임 데이터 배치

게임 데이터(수치 표·목록)는 읽는 쪽에 따라 둘 곳을 정한다. 호스트는 모듈에서 스칼라 상수와 스칼라 요소의 상수 배열만 이름으로 읽고(`Module::FindConstant`·`ScriptInfo::FindConstant`) 레코드 상수·레코드 배열은 읽지 못하며, 표 참조·레코드 행은 호스트 함수 인자로 넘길 수 없다. 그래서 C++ 이 읽는 초기화 데이터는 JSON 으로 두고 C++ 이 원본을 든다.

| 데이터 | 둘 곳 | 예 |
|---|---|---|
| 스크립트만 읽는다 | `.loom` 의 `const`·`const 레코드[]` | 서바이버 스킬 목록·진화(`Progression.loom`), 웨이브(`Director.loom`) |
| C++ 이 읽고 자주 고치는 초기화 데이터 | 게임의 `Data/*.json`(핫 리로드된다) | 탑다운 적·유물·상점·전투 수치(`Game/TopView/Data/`) |
| C++ 이 읽고 거의 바뀌지 않는 상수 | 게임의 C++ 상수 헤더(다시 빌드해야 바뀐다) | 횡스크롤·서바이버 `Tuning.h` 의 `Tuning` |

- 개체 종류가 적고 값이 몇 개뿐이면 그 스크립트의 `const` 를 `enter` 에서 호스트 함수로 넣어도 된다(횡스크롤 적의 `SetHp`·`SetContactDamage`·`SetSize`). 부르기 전에는 C++ 기본값이다. 스폰 전에 C++ 이 값을 알아야 하거나 개체끼리 수치를 맞춰 볼 일이 생기면 JSON 으로 옮긴다
- 스크립트 상수는 `loom check` 가 타입·enum·필드 이름을 검사하고 시간 단위(`2.5s`)와 상수식을 쓸 수 있다. 레코드 상수는 필드를 모두 채워야 하므로 선택 필드가 많은 데이터는 JSON 이 낫다
- JSON 은 읽는 게임 코드가 형식·범위·ID 참조를 검사한다
- C++ 과 스크립트가 함께 쓰는 데이터는 C++ 이 JSON 원본을 든다. 실행 중에 바뀌거나 C++ 도 쓰는 값은 호스트 함수·속성으로 읽게 하고(`Hp`, `WeaponCooldownTicks()`), 스크립트만 쓰는 고정 값은 스폰할 때 필드 초기값으로 넣는다(탑다운 `enemies.json` 의 `fields`, 스크립트 필드에는 기본값을 둔다)
- 스크립트가 C++ 의 설정 묶음(게임 모드, 난이도)을 고를 때는 ID 를 넘긴다. JSON 에서 늘리는 묶음은 문자열 ID, C++ 이 정한 고정 목록은 호스트 enum 이다. 문자열 ID 참조는 컴파일러가 검사하지 않는다

## 빌드 타깃

계층은 한 저장소 안의 CMake 타깃으로 나눈다. 게임·테스트 타깃은 `loom_sources_exist` 로 감싼다. 빌드 방법은 [`build.md`](build.md) 에 있다.

| 타깃 | 계층 | 경로 |
|---|---|---|
| `loom_core` (`Loom::Core`) | 1계층 | `Include/Loom/`, `Source/Loom/` |
| `loom_runtime` | 2계층 헤드리스 스크립트 런타임 | `ScriptRuntime.*`, `RuntimeTools.*`, `HeadlessTest.h`(`Include/Loom/`, `Source/Loom/`) |
| `game_framework_headers` | 2계층 헤더만인 도구(include 경로 `"Framework/X.h"`) | raylib 없는 `Framework/*.h` |
| `game_framework_data` | 2계층 헤드리스 소스 | `Framework/Ldtk.*`, `SpriteAnim.*`, `TileCollision.*`, `Synth.*` |
| `game_framework` | 2계층 raylib 플랫폼 셸 | `Framework/App.*` 와 raylib 을 쓰는 나머지 `Framework/` |
| `game_debug_ui` | 2계층 디버그 패널(데스크톱 개발 구성) | `Framework/DebugUi.*` |
| `topview_sim` / `loom_topview` / `loom_topview_capture` | 3계층 탑다운 샘플 | `Game/TopView/` ([`sample_topview.md`](sample_topview.md)) |
| `sideview_sim` / `loom_sideview` / `loom_sideview_capture` | 3계층 횡스크롤 샘플 | `Game/SideView/` ([`sample_sideview.md`](sample_sideview.md)) |
| `survivor_sim` / `loom_survivor` / `loom_survivor_capture` / `loom_survivor_bench` | 3계층 서바이버 샘플 | `Game/Survivor/` ([`sample_survivor.md`](sample_survivor.md)) |
| `loom_tests_common` / `loom_tests_topview` / `loom_tests_sideview` / `loom_tests_survivor` / `loom_tests_render` | 테스트 | `Tests/` |
| `loom_debug` / `loom_lsp` / `loom_cli` | 개발 도구(CLI·테스트만 링크한다) | `Source/Loom/Debug.cpp`, `Source/Lsp/` ([`editor.md`](editor.md)), `Source/Cli/` (`loom.exe`) |

- 캡처 도구는 데스크톱에서만, 벤치는 데스크톱·웹에서 만든다. 안드로이드는 게임을 공유 라이브러리로 만든다
- 공통 테스트는 raylib 없이 링크하고, 게임 테스트는 다른 게임의 코드를 링크하지 않으므로 한 게임 코드가 깨져도 다른 쪽을 검증할 수 있다. 그리기 테스트(`loom_tests_render`)는 `game_framework` 를 링크하고 숨긴 창으로 GL 컨텍스트를 연다
- 그 밖의 폴더: `Tools/`(에셋 생성·내보내기 스크립트, raylib 패치, VS Code 확장), `Web/`(웹 셸 HTML), `Android/`(Gradle 프로젝트), `Licenses/`(서드파티 고지)
