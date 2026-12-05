# 디버그 UI 구현 계획

Dear ImGui와 rlImGui 기반의 인게임 디버그 패널을 추가해 전투·장비·유물·던전·스크립트 상태를 실시간으로 제어하고 검증한다.

## 개요 및 빌드 정책

- **UI 스택**: Dear ImGui + rlImGui (`FetchContent`로 취득, 영문 기본 폰트 사용)
- **CMake 옵션**: `LOOM_ENABLE_DEBUG_UI`
  - PC 데스크톱(Debug/Release) 빌드에서는 기본 `ON`으로 설정한다.
  - Emscripten(웹)과 Android 빌드에서는 항상 `OFF`로 고정한다.
  - 정식 배포 빌드 시 `-DLOOM_ENABLE_DEBUG_UI=OFF`로 비활성화하면 관련 코드와 의존성이 완전히 제외된다.

## UX · 입력 · 레이아웃 규칙

- **토글**: `F1` 또는 `` ` `` 키로 디버그 패널을 열고 닫는다.
- **레이아웃**: 가상 해상도(`320×180`)가 아닌 네이티브 창 해상도 오버레이 위에 단일 플로팅 탭 패널로 그린다. 드래그·접기·리사이즈가 가능하다.
- **게임 실행 및 입력**: 패널이 열려 있어도 게임 루프는 계속 실행된다. ImGui가 마우스(`WantCaptureMouse`) 또는 키보드(`WantCaptureKeyboard`)를 점유한 동안에만 해당 게임 입력을 차단한다.

## 기능 명세 (5개 탭)

| 탭 | 기능 | 비고 |
|---|---|---|
| **Player** | 무적(God Mode, 적 공격·가드 브레이크·용암·가시 피해를 모두 막는다), HP/MaxHP 조절·풀회복, 스태미나·스킬·구르기 쿨타임 무시(No Cooldown), 패링 카운터 버프 부여 | `World` 디버그 플래그 및 상태 갱신 |
| **Gear** | 무기 즉시 교체(`Data/weapons.json`), 스킬 즉시 교체(`Data/skills.json`), 유물 개별 토글(획득/제거)·전체 해제(`Data/relics.json`). 제거하면 그 유물 스크립트를 없애고 남은 유물 효과를 다시 건다 | `World::Data()`에서 목록 동적 생성 |
| **Combat** | 적/보스 목록(`Data/enemies.json`) 클릭 시 플레이어 앞 안전 위치(벽·기둥 회피)에 즉시 소환, `Click to Spawn` 토글 활성화 시 게임 화면 클릭 타일에 배치, 현재 방 몹 전체 정리(Kill All), 문 강제 잠금/해제, 방 강제 클리어(방 컨트롤러 스크립트를 먼저 없애 컨트롤러의 스폰·보상이 나오지 않는다. 보스 방이면 계단·보상 또는 승리를 바로 처리한다) | `Canvas::ScreenToCanvas` + 카메라 오프셋으로 타일 좌표 변환 |
| **Dungeon** | 층 점프(1~`kMaxFloors`, 계단과 같은 경로로 플레이어 일시 상태를 비우고 런 상태를 `Playing` 으로 되돌린다), 현재 층 방 목록(`Start`/`Combat`/`Treasure`/`Boss`) 선택 시 즉시 텔레포트, 시드 직접 입력해 새 런 시작(`NewRun`) | 방 전환 시 기존 방 상태 정리 |
| **Loom / Time** | 일시정지 + 1틱 스텝, 배속 조절(`0.25x`/`0.5x`/`1x`/`2x`), 기존 `F3` 히트박스·적 상태 오버레이 연동 토글, 활성 `.loom` 인스턴스 상태·필드·최근 `TraceHooks` 로그 뷰어 | `ScriptRuntime`·`Scheduler` 상태 조회 |

## 계층별 변경 계획

| 대상 | 변경 내용 |
|---|---|
| `CMakeLists.txt` | `LOOM_ENABLE_DEBUG_UI` 옵션 추가, `imgui` + `rlImGui` `FetchContent` 선언, `loom_game` 조건부 링크 및 `LOOM_ENABLE_DEBUG_UI` 매크로 정의 |
| `Game/Framework/App.h`, `Game/Framework/App.cpp` | `AppHooks`에 네이티브 해상도 오버레이 콜백(`onOverlayRender`)과 입력 차단 콜백(`shouldBlockMouse`, `shouldBlockKeyboard`) 추가, `ScreenToCanvas` 접근 지원 |
| `Game/World.h`, `Game/World*.cpp` | 헤드리스 `loom_game_sim`에 디버그 API 추가: 치트 플래그(무적·노쿨), `RemoveRelic`/`ClearRelics`, `KillAllEnemies`, `SetDoorsLocked`/`ForceClearRoom`, `TeleportToRoom`/`JumpToFloor`, `SpawnEnemyById`(안전 위치 보정 포함), `GrantParryCounter`, `SetPlayerMaxHp` |
| `Game/DebugUi.h`, `Game/DebugUi.cpp` (신규) | `rlImGui` 초기화·종료, 5개 탭 렌더링, `Click to Spawn` 좌표 변환 |
| `Game/Main.cpp` | `DebugUi` 수명주기 및 `AppHooks` 연결, 배속·1틱 스텝 루프 제어, `F1`/`` ` `` 토글 연결 |

## 구현 순서 및 검증 계획

1. **1단계 (`World` 헤드리스 API)**: `World`에 디버그 제어 API를 추가하고 `Tests/GameProgressTests.cpp`(`Game/debug_api`)에 헤드리스 틱 테스트를 작성해 `build.bat` 통과를 확인한다.
2. **2단계 (빌드 및 프레임워크 훅)**: `CMakeLists.txt`에 `imgui` + `rlImGui`를 연결하고 `App.*`에 오버레이·입력 필터 훅을 추가한다.
3. **3단계 (`DebugUi` 및 `Main.cpp` 연동)**: `DebugUi.*`에 5개 탭을 구현하고 `Main.cpp`에서 수명주기·배속·1틱 스텝을 연결한다.
4. **4단계 (빌드·동작 검증)**: PC Debug/Release 빌드와 `-DLOOM_ENABLE_DEBUG_UI=OFF` 빌드를 모두 검증하고, 인게임에서 각 탭 동작을 수동 확인한다.
