#pragma once

#ifdef LOOM_ENABLE_DEBUG_UI

#include "Framework/DebugUi.h"

namespace framework {
class Canvas;
}

namespace game {

class World;

// 프레임워크 디버그 패널에 게임 탭(Player·Gear·Combat·Dungeon)과 클릭 배치를 더한다
class DebugUi {
public:
    void Init() { shell_.Init(); }
    void Shutdown() { shell_.Shutdown(); }

    // render.canvas 는 이번 프레임의 캔버스다(비어 있으면 안 된다)
    void UpdateAndRender(World& world, const framework::RenderDebugView& render, bool integerScaling,
                         const framework::LoomDebugView& loom);

    // 클릭 배치 중에는 캔버스 클릭도 디버그 UI 가 쓰므로 게임의 마우스 입력(공격·가드)을 막는다
    bool WantsCaptureMouse() const { return shell_.WantsCaptureMouse(clickToSpawn_); }
    bool WantsCaptureKeyboard() const { return shell_.WantsCaptureKeyboard(); }

private:
    void SpawnAtMouse(World& world, const framework::Canvas& canvas, bool integerScaling);
    void DrawPlayerTab(World& world);
    void DrawGearTab(World& world);
    void DrawCombatTab(World& world);
    void DrawDungeonTab(World& world);

    framework::DebugUi shell_;
    bool clickToSpawn_ = false;
    int selectedEnemyIdx_ = 0;
    char seedInput_[32] = "1";
};

}  // namespace game

#endif  // LOOM_ENABLE_DEBUG_UI
