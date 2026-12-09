#pragma once

#ifdef LOOM_ENABLE_DEBUG_UI

#include <cstddef>
#include <filesystem>
#include <string>
#include <utility>

#include "Framework/DebugUi.h"

namespace framework {
class Canvas;
}

namespace loomzero {

class World;
struct RenderOverlay;

// 프레임워크 디버그 패널에 게임 탭(Practice·Player·Tuning)과 클릭 스폰을 더한다. 시뮬레이션 API(World 의 연습 방 디버그 API)와
// 튜닝(MutableTuning, TuningData.h 의 읽기·쓰기)만 쓰고 게임 규칙은 건드리지 않는다
class DebugUi {
public:
    // tuningDir 는 Tuning 탭이 tuning.json 을 쓰고 다시 읽는 데이터 폴더(에셋 뿌리의 Data/)다
    void Init(std::filesystem::path tuningDir) {
        tuningDir_ = std::move(tuningDir);
        shell_.Init();
    }
    void Shutdown() { shell_.Shutdown(); }

    // render.canvas 는 이번 프레임의 캔버스다(비어 있으면 안 된다). overlay.hitBoxes 는 Hitboxes 토글이 바꾼다.
    // 패널이 열려 있고 클릭 스폰이 켜져 있으면 패널 밖 왼쪽 클릭 자리에 고른 스크립트의 잡몹을 띄운다
    void UpdateAndRender(World& world, RenderOverlay& overlay, const framework::RenderDebugView& render, bool integerScaling,
                         const framework::LoomDebugView& loom);

    // 클릭 스폰 중에는 캔버스 클릭도 디버그 UI 가 쓰므로 게임의 마우스 입력을 막는다
    bool WantsCaptureMouse() const { return shell_.WantsCaptureMouse(clickToSpawn_); }
    bool WantsCaptureKeyboard() const { return shell_.WantsCaptureKeyboard(); }

    // Tuning 탭이 tuning.json 을 썼으면 한 번 참을 돌려준다. 호스트는 Data 감시 기준을 새로 잡아 방금 쓴 파일을 다시 읽지 않는다
    bool ConsumeTuningSaved() { return std::exchange(tuningSaved_, false); }

private:
    void SpawnAtMouse(World& world, const framework::Canvas& canvas, bool integerScaling);
    void DrawPracticeTab(World& world, RenderOverlay& overlay);
    void DrawCameraSection(World& world, RenderOverlay& overlay);
    void DrawDpsSection(World& world);
    void DrawPlayerTab(World& world);
    void DrawTuningTab(World& world);
    void SaveTuningFile();
    void ReloadTuningFile();

    framework::DebugUi shell_;
    std::filesystem::path tuningDir_;
    std::string tuningStatus_;  // Tuning 탭의 마지막 저장·다시 읽기 결과
    bool tuningStatusError_ = false;
    bool tuningSaved_ = false;
    bool clickToSpawn_ = false;
    int spawnScript_ = 0;      // SpawnGlyphs 표의 인덱스
    float spawnDistance_ = 48.0f;
    int warpRoom_ = 0;
    int dpsWindowSeconds_ = 5;
};

}  // namespace loomzero

#endif  // LOOM_ENABLE_DEBUG_UI
