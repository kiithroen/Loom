# 디버그 UI

Dear ImGui와 rlImGui 기반의 인게임 디버그 패널이다. 2계층이 패널 셸과 공통 Loom / Time 탭을 갖고, 게임은 자기 탭을 더한다. 지금은 탑다운 샘플(`loom_topview`)만 디버그 UI 를 링크하고, 그 게임 탭은 [`sample_topview.md`](sample_topview.md) "디버그 UI 탭"에 있다.

## 빌드 정책

- **UI 스택**: Dear ImGui + rlImGui (`FetchContent` 로 받는다, 영문 기본 폰트)
- **CMake 옵션**: `LOOM_ENABLE_DEBUG_UI`
  - PC 데스크톱 빌드는 기본 `ON` 이다. 웹·안드로이드 빌드는 항상 `OFF` 다.
  - `-DLOOM_ENABLE_DEBUG_UI=OFF` 면 관련 코드와 의존성이 빠진다.
  - 켜면 `game_debug_ui` 타깃(`Framework/DebugUi.*`, `rlimgui_lib` 링크)이 생기고 `LOOM_ENABLE_DEBUG_UI` 매크로를 공개로 정의한다. 게임 실행 파일은 이 타깃과 자기 게임 탭을 링크한다.
  - 게임 실행 파일은 개발 구성(`Debug`·`RelWithDebInfo`)에서만 이 타깃을 링크한다. 출시 구성(`Release`·`MinSizeRel`)은 매크로가 정의되지 않아 패널 코드와 ImGui 가 실행 파일에 들어가지 않는다. 최적화한 빌드에서 패널이 필요하면 `RelWithDebInfo` 로 빌드한다.

## 계층 분리

| 대상 | 계층 | 역할 |
|---|---|---|
| `Framework/DebugTime.h` (`DebugTimeControl`) | 2계층, 디버그 UI 를 꺼도 쓴다 | 시뮬레이션 일시정지·1틱 걸음·배속. 게임은 프레임마다 `ConsumeSteps()` 로 돌릴 틱 수를 받는다 |
| `Framework/DebugUi.h` (`framework::DebugUi`) | 2계층 | 토글·창 폭·캔버스 여백, 사이드 패널, 탭 바. 게임 탭(`DebugTab`) 뒤에 공통 Loom / Time 탭을 붙인다. 공통 탭이 읽는 상태는 `LoomDebugView` 로 받는다 |
| 게임의 `DebugUi` | 3계층 | 게임 탭과 클릭 배치. `framework::DebugUi` 를 갖고 게임 월드를 탭에 넘긴다 |

## UX · 입력 · 레이아웃 규칙

- **토글**: `F1` 또는 `` ` `` 키로 연다. 열면 창 오른쪽에 패널 폭만큼 넓히고 캔버스가 그 폭을 비킨다. 패널 창은 오른쪽에 고정되고 옮기거나 크기를 바꿀 수 없다.
- **해상도**: 가상 해상도 캔버스가 아닌 네이티브 창 해상도 오버레이(`AppHooks::onOverlayRender`)에 그린다.
- **게임 입력**: 패널이 열려 있어도 게임 루프는 돈다. ImGui 가 마우스(`WantCaptureMouse`)나 키보드(`WantCaptureKeyboard`)를 쓰는 동안에만 그 게임 입력을 막는다(`AppHooks::shouldBlockMouse`·`shouldBlockKeyboard`). 클릭 배치를 켜 두면 캔버스 클릭도 패널이 쓴다.

## 탭

공통 탭이다. 게임 탭은 그 앞에 붙는다.

| 탭 | 계층 | 기능 |
|---|---|---|
| **Loom / Time** | 프레임워크 | 일시정지 + 1틱 걸음, 배속(`0.25x`/`0.5x`/`1x`/`2x`), 게임 디버그 HUD 토글(이름은 게임이 정한다), `TickStats`, 최근 런타임 오류, 인스턴스·트랙 인스펙터(살아 있는 인스턴스를 번호 순으로, 노드마다 스크립트·상태와 트랙의 상태·함수:줄·대기 사유), 최근 추적 로그(`TraceRecorder`) |

인스펙터는 `Scheduler::LiveInstances`·`InspectTracks` 를, 대기 사유는 `loom::DescribeTrackWait`(F3 HUD 와 같은 표기)를 쓴다. 추적 로그는 게임이 디버그 HUD 를 켰을 때만 모은다.
