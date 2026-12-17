#include "Framework/DebugUi.h"

#ifdef LOOM_ENABLE_DEBUG_UI

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>

#include "Framework/App.h"
#include "Loom/RuntimeTools.h"
#include "Loom/Scheduler.h"
#include "imgui.h"
#include "raylib.h"
#include "rlImGui.h"

namespace framework {
namespace {

constexpr int kSidePanelWidth = 420;
constexpr size_t kShownRuntimeErrors = 4;

const char* TrackStateLabel(loom::TrackState state) {
    switch (state) {
        case loom::TrackState::Ready:
            return "Ready";
        case loom::TrackState::Waiting:
            return "Wait";
        case loom::TrackState::Spawning:
            return "Spawn";
        case loom::TrackState::Joining:
            return "Join";
        case loom::TrackState::HostWaiting:
            return "Host";
        case loom::TrackState::Going:
            return "Go";
        case loom::TrackState::SignalWaiting:
            return "Signal";
        case loom::TrackState::Finished:
            return "Done";
        case loom::TrackState::Failed:
            return "Failed";
    }
    return "?";
}

void DrawTimeControls(DebugTimeControl& time) {
    ImGui::Checkbox("Pause Simulation", &time.paused);
    ImGui::SameLine();
    if (ImGui::Button("Step 1 Tick")) {
        time.paused = true;
        time.pendingStepTicks++;
    }

    const float scales[] = {0.25f, 0.5f, 1.0f, 2.0f};
    const char* scaleLabels[] = {"0.25x", "0.5x", "1x", "2x"};
    for (int i = 0; i < 4; ++i) {
        if (i > 0) {
            ImGui::SameLine();
        }
        bool active = (time.timeScale == scales[i]);
        if (active) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.25f, 0.55f, 0.85f, 1.0f));
        }
        if (ImGui::Button(scaleLabels[i])) {
            time.timeScale = scales[i];
        }
        if (active) {
            ImGui::PopStyleColor();
        }
    }
}

// 인스턴스 하나(inst 가 -1 이면 인스턴스가 없는 main 등의 트랙)를 접을 수 있는 노드로 그리고 그 트랙들을 나열한다.
// snaps 는 instance 순으로 정렬돼 있어야 한다
void DrawTrackGroup(const loom::Scheduler& scheduler, const std::vector<loom::TrackSnapshot>& snaps, int inst) {
    auto first = std::lower_bound(snaps.begin(), snaps.end(), inst,
                                  [](const loom::TrackSnapshot& s, int i) { return s.instance < i; });
    auto last = first;
    while (last != snaps.end() && last->instance == inst) {
        ++last;
    }
    const size_t count = static_cast<size_t>(last - first);
    char label[192];
    if (inst < 0) {
        if (count == 0) {
            return;
        }
        std::snprintf(label, sizeof(label), "Free tracks (%zu)", count);
    } else {
        const std::string script = loom::DisplaySymbolName(scheduler.ScriptNameOf(inst));
        const std::string_view state = scheduler.StateNameOf(inst);
        std::snprintf(label, sizeof(label), "#%d %.*s : %.*s (%zu)", inst, static_cast<int>(script.size()),
                      script.empty() ? "" : script.data(), static_cast<int>(state.size()),
                      state.empty() ? "" : state.data(), count);
    }
    // 상태가 바뀌어도 펼친 노드가 접히지 않게 ID 는 인스턴스 번호로 준다
    if (ImGui::TreeNode(reinterpret_cast<void*>(static_cast<intptr_t>(inst)), "%s", label)) {
        for (auto it = first; it != last; ++it) {
            const std::string wait = loom::DescribeTrackWait(*it);
            ImGui::Text("t%d %-6s %.*s:%d %s", it->trackId, TrackStateLabel(it->state),
                        static_cast<int>(it->function.size()), it->function.empty() ? "" : it->function.data(),
                        it->line, wait.c_str());
        }
        ImGui::TreePop();
    }
}

// 살아 있는 인스턴스를 번호 순으로, 그 뒤에 인스턴스 없는 트랙 묶음을 그린다
void DrawInstanceInspector(const loom::Scheduler& scheduler) {
    std::vector<loom::TrackSnapshot> snaps = scheduler.InspectTracks();
    std::stable_sort(snaps.begin(), snaps.end(),
                     [](const loom::TrackSnapshot& a, const loom::TrackSnapshot& b) { return a.instance < b.instance; });
    const std::vector<int> instances = scheduler.LiveInstances();
    ImGui::Text("Script Instances: %zu  Live Tracks: %zu", instances.size(), snaps.size());
    ImGui::BeginChild("InstanceScroll", ImVec2(0.0f, 220.0f), true);
    for (int inst : instances) {
        DrawTrackGroup(scheduler, snaps, inst);
    }
    DrawTrackGroup(scheduler, snaps, -1);
    ImGui::EndChild();
}

// float 를 C++ 리터럴로 적는다(소수 셋째 자리까지, 끝의 0 은 지우되 소수점 아래 한 자리는 남긴다)
std::string FloatLiteral(float v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.3f", v);
    std::string s = buf;
    while (s.size() > 1 && s.back() == '0' && s[s.size() - 2] != '.') {
        s.pop_back();
    }
    return s + "f";
}

// 구조체 기본값과 다른 필드만 "settings.field = 값;" 줄로 모은다. 게임의 설정 함수(BloomSettings·CrtLook)에 붙여 넣는 꼴이다
void AppendOverride(std::string& out, const char* field, float value, float base) {
    if (FloatLiteral(value) != FloatLiteral(base)) {
        out += std::string("settings.") + field + " = " + FloatLiteral(value) + ";\n";
    }
}

void AppendOverride(std::string& out, const char* field, bool value, bool base) {
    if (value != base) {
        out += std::string("settings.") + field + " = " + (value ? "true" : "false") + ";\n";
    }
}

std::string FormatOverrides(const PostFxSettings& s) {
    const PostFxSettings base;
    std::string out;
    AppendOverride(out, "bloom", s.bloom, base.bloom);
    AppendOverride(out, "bloomIntensity", s.bloomIntensity, base.bloomIntensity);
    AppendOverride(out, "bloomThreshold", s.bloomThreshold, base.bloomThreshold);
    AppendOverride(out, "bloomKnee", s.bloomKnee, base.bloomKnee);
    AppendOverride(out, "bloomScatter", s.bloomScatter, base.bloomScatter);
    AppendOverride(out, "vignette", s.vignette, base.vignette);
    AppendOverride(out, "colorLutAmount", s.colorLutAmount, base.colorLutAmount);
    return out;
}

std::string FormatOverrides(const CrtSettings& s) {
    const CrtSettings base;
    std::string out;
    AppendOverride(out, "enabled", s.enabled, base.enabled);
    AppendOverride(out, "scanline", s.scanline, base.scanline);
    AppendOverride(out, "scanlineGain", s.scanlineGain, base.scanlineGain);
    AppendOverride(out, "mask", s.mask, base.mask);
    AppendOverride(out, "curvature", s.curvature, base.curvature);
    AppendOverride(out, "vignette", s.vignette, base.vignette);
    AppendOverride(out, "sharpness", s.sharpness, base.sharpness);
    return out;
}

// Reset 은 게임 기본값으로 되돌리고, Copy 는 지금 값을 클립보드에 넣는다. 바꾸면 true
template <typename Settings>
bool DrawResetCopy(Settings& settings, const Settings& defaults) {
    bool changed = false;
    if (ImGui::Button("Reset to Game Default")) {
        settings = defaults;
        changed = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Copy as C++")) {
        const std::string text = FormatOverrides(settings);
        SetClipboardText(text.empty() ? "// framework defaults\n" : text.c_str());
    }
    return changed;
}

}  // namespace

void DebugUi::Init() {
    if (initialized_) {
        return;
    }
    rlImGuiSetup(true);
    initialized_ = true;
}

void DebugUi::Shutdown() {
    if (!initialized_) {
        return;
    }
    rlImGuiShutdown();
    initialized_ = false;
}

bool DebugUi::WantsCaptureMouse(bool canvasClicks) const {
    if (!initialized_ || !open_) {
        return false;
    }
    return canvasClicks || ImGui::GetIO().WantCaptureMouse;
}

bool DebugUi::WantsCaptureKeyboard() const { return initialized_ && open_ && ImGui::GetIO().WantCaptureKeyboard; }

bool DebugUi::IsMouseOverPanel() {
    return ImGui::GetCurrentContext() != nullptr && ImGui::GetIO().WantCaptureMouse;
}

bool DebugUi::Update(Canvas& canvas) {
    if (IsKeyPressed(KEY_F1) || IsKeyPressed(KEY_GRAVE)) {
        open_ = !open_;
    }
    const bool windowed = !IsWindowState(FLAG_BORDERLESS_WINDOWED_MODE);
    if (open_ != prevOpen_) {
        // 전체 화면(테두리 없는 창)은 모니터 크기라 창을 넓히지 않고 캔버스만 비킨다
        if (open_) {
            if (windowed && !windowExpanded_) {
                SetWindowSize(GetScreenWidth() + kSidePanelWidth, GetScreenHeight());
                windowExpanded_ = true;
            }
            canvas.SetRightReserved(kSidePanelWidth);
        } else {
            if (windowed && windowExpanded_) {
                SetWindowSize(std::max(320, GetScreenWidth() - kSidePanelWidth), GetScreenHeight());
                windowExpanded_ = false;
            }
            canvas.SetRightReserved(0);
        }
        prevOpen_ = open_;
    } else if (!open_ && windowed && windowExpanded_) {
        // 창 모드에서 패널을 열고 전체화면에서 닫은 뒤 창 모드로 돌아왔을 때 늘어난 폭을 되돌린다
        SetWindowSize(std::max(320, GetScreenWidth() - kSidePanelWidth), GetScreenHeight());
        windowExpanded_ = false;
    }
    return open_;
}

void DebugUi::Render(std::span<const DebugTab> tabs, const LoomDebugView& loom, const RenderDebugView& render) {
    if (!initialized_) {
        return;
    }
    rlImGuiBegin();

    const int screenW = GetScreenWidth();
    const int screenH = GetScreenHeight();
    const int panelW = std::min(kSidePanelWidth, std::max(1, screenW));
    ImGui::SetNextWindowPos(ImVec2(static_cast<float>(screenW - panelW), 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(static_cast<float>(panelW), static_cast<float>(screenH)), ImGuiCond_Always);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse;
    // 창의 닫기 버튼은 open_ 만 끈다. 창 폭은 다음 Update 가 되돌린다
    if (ImGui::Begin("Loom Debug UI (F1 / `)", &open_, flags)) {
        if (ImGui::BeginTabBar("DebugTabs")) {
            for (const DebugTab& tab : tabs) {
                if (ImGui::BeginTabItem(tab.name)) {
                    if (tab.draw) {
                        tab.draw();
                    }
                    ImGui::EndTabItem();
                }
            }
            if (ImGui::BeginTabItem("Loom / Time")) {
                DrawLoomTab(loom);
                ImGui::EndTabItem();
            }
            if (render.canvas && ImGui::BeginTabItem("Render")) {
                DrawRenderTab(render);
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
    }
    ImGui::End();

    rlImGuiEnd();
}

void DebugUi::DrawLoomTab(const LoomDebugView& loom) {
    if (loom.time) {
        DrawTimeControls(*loom.time);
    }
    if (loom.overlay && ImGui::Checkbox(loom.overlayLabel, loom.overlay) && loom.onOverlayToggled) {
        loom.onOverlayToggled();
    }

    if (loom.scheduler) {
        const loom::TickStats& stats = loom.scheduler->LastTickStats();
        ImGui::Separator();
        ImGui::Text("Tick: %lld  Instances: %d  Tracks: %d  Events: %d", static_cast<long long>(stats.tick),
                    stats.activeInstances, stats.activeTracks, stats.eventsDispatched);
        ImGui::Text("Ops: %lld  Time: %lld us  Strings: %zu (GC -%zu)",
                    static_cast<long long>(stats.instructionsExecuted), static_cast<long long>(stats.tickTimeUs),
                    stats.dynamicStrings, stats.gcFreedStrings);
    }

    if (loom.runtimeErrors && !loom.runtimeErrors->empty()) {
        const std::vector<loom::Diagnostic>& errors = *loom.runtimeErrors;
        ImGui::Separator();
        ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "Runtime Errors (%zu):", errors.size());
        const size_t first = errors.size() > kShownRuntimeErrors ? errors.size() - kShownRuntimeErrors : 0;
        for (size_t i = first; i < errors.size(); ++i) {
            const loom::Diagnostic& d = errors[i];
            ImGui::TextWrapped("%s:%d: %s", d.file.c_str(), d.line, d.message.c_str());
        }
    }

    if (loom.scheduler) {
        ImGui::Separator();
        DrawInstanceInspector(*loom.scheduler);
    }

    if (loom.traceLines) {
        ImGui::Separator();
        ImGui::Text("Recent Trace Logs (%zu):", loom.traceLines->size());
        ImGui::BeginChild("TraceLogScroll", ImVec2(0.0f, 160.0f), true);
        for (const std::string& line : *loom.traceLines) {
            ImGui::TextUnformatted(line.c_str());
        }
        ImGui::EndChild();
    }
}

// 슬라이더 범위는 실험용 폭이다. 설정 구조체가 받는 범위를 넘지 않게 잡고, 정한 값은 Copy 로 게임 코드에 옮긴다.
// 프로파일러의 렌더 모드 전환(F4)이 캔버스를 바꿔도 매 프레임 지금 캔버스의 값을 읽어 그린다
void DebugUi::DrawRenderTab(const RenderDebugView& render) {
    Canvas& canvas = *render.canvas;
    if (canvas.Hdr()) {
        ImGui::TextUnformatted("Canvas: HDR (RGBA16F linear)");
        ImGui::Separator();
        PostFxSettings s = canvas.CurrentPostFx();
        bool changed = ImGui::Checkbox("Bloom", &s.bloom);
        ImGui::BeginDisabled(!s.bloom);
        changed |= ImGui::SliderFloat("Intensity", &s.bloomIntensity, 0.0f, 3.0f, "%.2f");
        changed |= ImGui::SliderFloat("Threshold", &s.bloomThreshold, 0.0f, 4.0f, "%.2f");
        changed |= ImGui::SliderFloat("Knee", &s.bloomKnee, 0.0f, 2.0f, "%.2f");
        changed |= ImGui::SliderFloat("Scatter", &s.bloomScatter, 0.0f, 1.0f, "%.2f");
        ImGui::EndDisabled();
        changed |= ImGui::SliderFloat("Vignette", &s.vignette, 0.0f, 1.0f, "%.2f");
        const ColorLut* lut = canvas.CurrentColorLut();
        ImGui::BeginDisabled(lut == nullptr || !lut->IsLoaded());
        changed |= ImGui::SliderFloat("LUT Amount", &s.colorLutAmount, 0.0f, 1.0f, "%.2f");
        ImGui::EndDisabled();
        changed |= DrawResetCopy(s, render.defaultPostFx);
        if (changed) {
            canvas.SetPostFx(s);
        }
        return;
    }
    ImGui::TextUnformatted("Canvas: LDR (RGBA8)");
    ImGui::Separator();
    CrtSettings s = canvas.CurrentCrt();
    bool changed = ImGui::Checkbox("CRT", &s.enabled);
    ImGui::BeginDisabled(!s.enabled);
    changed |= ImGui::SliderFloat("Scanline", &s.scanline, 0.0f, 1.0f, "%.2f");
    changed |= ImGui::SliderFloat("Scanline Gain", &s.scanlineGain, 0.5f, 2.0f, "%.2f");
    changed |= ImGui::SliderFloat("Mask", &s.mask, 0.0f, 1.0f, "%.2f");
    changed |= ImGui::SliderFloat("Curvature", &s.curvature, 0.0f, 0.15f, "%.3f");
    changed |= ImGui::SliderFloat("Vignette", &s.vignette, 0.0f, 1.0f, "%.2f");
    changed |= ImGui::SliderFloat("Sharpness", &s.sharpness, 1.0f, 8.0f, "%.2f");
    ImGui::EndDisabled();
    changed |= DrawResetCopy(s, render.defaultCrt);
    if (changed) {
        canvas.SetCrt(s);
    }
    ImGui::TextDisabled("Scanline and mask fade in between 2x and 3x screen scale.");
}

}  // namespace framework

#endif  // LOOM_ENABLE_DEBUG_UI
