#pragma once

#ifdef LOOM_ENABLE_DEBUG_UI

#include <functional>
#include <span>
#include <string>
#include <vector>

#include "Framework/Crt.h"
#include "Framework/DebugTime.h"
#include "Framework/PostFx.h"
#include "Loom/Diagnostic.h"

namespace loom {
class Scheduler;
}

namespace framework {

class Canvas;

// 게임이 디버그 패널에 더하는 탭. draw 는 ImGui 프레임 안에서 그 탭이 보일 때만 불린다
struct DebugTab {
    const char* name;
    std::function<void()> draw;
};

// 공통 "Loom / Time" 탭이 읽고 바꾸는 런타임 상태. 비어 있는 칸은 그리지 않는다
struct LoomDebugView {
    const loom::Scheduler* scheduler = nullptr;
    const std::vector<loom::Diagnostic>* runtimeErrors = nullptr;
    const std::vector<std::string>* traceLines = nullptr;
    DebugTimeControl* time = nullptr;
    // 게임의 디버그 HUD 켜기. 바꾸면 onOverlayToggled 를 부른다
    bool* overlay = nullptr;
    const char* overlayLabel = "Debug Overlay";
    std::function<void()> onOverlayToggled;
};

// 공통 "Render" 탭이 바꾸는 캔버스와 Reset 이 되돌릴 게임 기본값(AppConfig 의 postFx·crt). HDR 캔버스면 블룸·비네트·LUT 섞는
// 비율, LDR 캔버스면 CRT 설정을 보인다. 바꾼 값은 저장하지 않고 실행 중에만 남으며, 정한 값은 Copy 로 게임 코드에 옮긴다
struct RenderDebugView {
    Canvas* canvas = nullptr;
    PostFxSettings defaultPostFx;
    CrtSettings defaultCrt;
};

// F1·` 로 여닫는 Dear ImGui 사이드 패널. 열면 창 오른쪽에 패널 폭만큼 넓히고 캔버스가 그 폭을 비킨다.
// 게임 탭 뒤에 공통 Loom / Time 탭(시간 조절, 틱 통계, 런타임 오류, 인스턴스·트랙 인스펙터, 추적 로그)과 Render 탭(블룸·CRT)을 붙인다
class DebugUi {
public:
    DebugUi() = default;
    ~DebugUi() { Shutdown(); }

    DebugUi(const DebugUi&) = delete;
    DebugUi& operator=(const DebugUi&) = delete;

    void Init();
    void Shutdown();

    // 토글 키를 보고 창 폭과 캔버스 오른쪽 여백을 맞춘다. 패널이 열려 있으면 true
    bool Update(Canvas& canvas);
    // 패널을 그린다. Update 가 true 를 돌려준 프레임에만 부른다
    void Render(std::span<const DebugTab> tabs, const LoomDebugView& loom, const RenderDebugView& render);

    bool IsOpen() const { return open_; }
    // 패널이 마우스를 쓰는 중이면 게임 마우스 입력을 막는다. canvasClicks 면 캔버스 클릭도 패널 기능(클릭 배치 등)이 쓴다
    bool WantsCaptureMouse(bool canvasClicks = false) const;
    bool WantsCaptureKeyboard() const;
    // 마우스가 ImGui 창 위에 있다. 캔버스 클릭을 받는 패널 기능은 이때 클릭을 무시한다
    static bool IsMouseOverPanel();

private:
    void DrawLoomTab(const LoomDebugView& loom);
    void DrawRenderTab(const RenderDebugView& render);

    bool initialized_ = false;
    bool open_ = false;
    bool prevOpen_ = false;
    bool windowExpanded_ = false;
};

}  // namespace framework

#endif  // LOOM_ENABLE_DEBUG_UI
