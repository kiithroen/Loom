#pragma once

#include <functional>
#include <string>
#include <vector>

namespace framework {
class Canvas;
}

namespace game {

class World;

struct DebugTimeControl {
    bool paused = false;
    int pendingStepTicks = 0;
    float timeScale = 1.0f;
};

#ifdef LOOM_ENABLE_DEBUG_UI

class DebugUi {
public:
    void Init();
    void Shutdown();

    void UpdateAndRender(World& world, framework::Canvas& canvas, bool integerScaling,
                         DebugTimeControl& timeControl, bool& debugHud,
                         const std::vector<std::string>& traceLogs,
                         const std::function<void()>& onToggleTrace);

    bool IsOpen() const { return open_; }
    void SetOpen(bool open) { open_ = open; }
    void Toggle() { open_ = !open_; }

    bool WantsCaptureMouse() const;
    bool WantsCaptureKeyboard() const;

private:
    void DrawPlayerTab(World& world);
    void DrawGearTab(World& world);
    void DrawCombatTab(World& world, const framework::Canvas& canvas, bool integerScaling);
    void DrawDungeonTab(World& world);
    void DrawLoomTimeTab(World& world, DebugTimeControl& timeControl, bool& debugHud,
                         const std::vector<std::string>& traceLogs,
                         const std::function<void()>& onToggleTrace);

    bool open_ = false;
    bool prevOpen_ = false;
    bool clickToSpawn_ = false;
    int selectedEnemyIdx_ = 0;
    char seedInput_[32] = "1";
};

#endif  // LOOM_ENABLE_DEBUG_UI

}  // namespace game
