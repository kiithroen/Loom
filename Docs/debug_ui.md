# 디버그 UI

Dear ImGui와 rlImGui 기반의 인게임 디버그 패널이다. 2계층이 패널 셸과 공통 Loom / Time 탭을 갖고, 게임은 자기 탭을 더한다.

## 빌드 정책

- **UI 스택**: Dear ImGui + rlImGui (`FetchContent` 로 받는다, 영문 기본 폰트)
- **CMake 옵션**: `LOOM_ENABLE_DEBUG_UI`
  - PC 데스크톱 빌드는 기본 `ON` 이다. 웹·안드로이드 빌드는 항상 `OFF` 다.
  - `-DLOOM_ENABLE_DEBUG_UI=OFF` 면 관련 코드와 의존성이 빠진다.
  - 켜면 `game_debug_ui` 타깃(`Framework/DebugUi.*`, `rlimgui_lib` 링크)이 생기고 `LOOM_ENABLE_DEBUG_UI` 매크로를 공개로 정의한다. 게임 실행 파일은 이 타깃과 게임 탭(`Game/TopView/DebugUi.*`)을 링크한다.

## 계층 분리

| 대상 | 계층 | 역할 |
|---|---|---|
| `Framework/DebugTime.h` (`DebugTimeControl`) | 2계층, 디버그 UI 를 꺼도 쓴다 | 시뮬레이션 일시정지·1틱 걸음·배속. 게임은 프레임마다 `ConsumeSteps()` 로 돌릴 틱 수를 받는다 |
| `Framework/DebugUi.h` (`framework::DebugUi`) | 2계층 | 토글·창 폭·캔버스 여백, 사이드 패널, 탭 바. 게임 탭(`DebugTab`) 뒤에 공통 Loom / Time 탭을 붙인다. 공통 탭이 읽는 상태는 `LoomDebugView` 로 받는다 |
| `Game/TopView/DebugUi.h` (`game::DebugUi`) | 3계층 | 게임 탭과 클릭 배치. `framework::DebugUi` 를 갖고 `World` 를 탭에 넘긴다 |

## UX · 입력 · 레이아웃 규칙

- **토글**: `F1` 또는 `` ` `` 키로 연다. 열면 창 오른쪽에 패널 폭만큼 넓히고 캔버스가 그 폭을 비킨다. 패널 창은 오른쪽에 고정되고 옮기거나 크기를 바꿀 수 없다.
- **해상도**: 가상 해상도 캔버스가 아닌 네이티브 창 해상도 오버레이(`AppHooks::onOverlayRender`)에 그린다.
- **게임 입력**: 패널이 열려 있어도 게임 루프는 돈다. ImGui 가 마우스(`WantCaptureMouse`)나 키보드(`WantCaptureKeyboard`)를 쓰는 동안에만 그 게임 입력을 막는다(`AppHooks::shouldBlockMouse`·`shouldBlockKeyboard`). 클릭 배치를 켜 두면 캔버스 클릭도 패널이 쓴다.

## 탭

| 탭 | 계층 | 기능 |
|---|---|---|
| **Player** | 게임 | 무적(God Mode, 적 공격·가드 브레이크·용암·가시 피해를 모두 막는다), HP/MaxHP 조절·풀회복, 스태미나·스킬·구르기 쿨타임 무시(No Cooldown), 패링 카운터 버프 부여, 플레이어 스크립트 상태·위치·스탯 |
| **Gear** | 게임 | 무기 교체(`Data/weapons.json`), 스킬 교체(`Data/skills.json`), 유물 개별 토글·전체 해제(`Data/relics.json`). 제거하면 그 유물 스크립트를 없애고 남은 유물 효과를 다시 건다 |
| **Combat** | 게임 | 적/보스(`Data/enemies.json`)를 플레이어 앞 안전 위치(벽·기둥 회피)에 소환, `Click to Spawn` 을 켜면 캔버스 클릭 타일에 배치(`Canvas::ScreenToCanvas` + 카메라 오프셋), 살아 있는 적 수, 전체 처치, 문 잠금/해제, 방 강제 클리어(방 컨트롤러 스크립트를 먼저 없애 스폰·보상이 나오지 않는다. 보스 방이면 계단·보상 또는 승리를 바로 처리한다) |
| **Dungeon** | 게임 | 층·방·시드·월드 틱 표시, 층 점프(1~`kMaxFloors`, 계단과 같은 경로), 현재 층 방 목록 선택 시 텔레포트, 시드 입력 새 런(`NewRun`) |
| **Loom / Time** | 프레임워크 | 일시정지 + 1틱 걸음, 배속(`0.25x`/`0.5x`/`1x`/`2x`), 게임 디버그 HUD 토글(이름은 게임이 정한다), `TickStats`, 최근 런타임 오류, 인스턴스·트랙 인스펙터(살아 있는 인스턴스를 번호 순으로, 노드마다 스크립트·상태와 트랙의 상태·함수:줄·대기 사유), 최근 추적 로그(`TraceRecorder`) |

인스펙터는 `Scheduler::LiveInstances`·`InspectTracks` 를, 대기 사유는 `loom::DescribeTrackWait`(F3 HUD 와 같은 표기)를 쓴다. 추적 로그는 게임이 디버그 HUD 를 켰을 때만 모은다.
