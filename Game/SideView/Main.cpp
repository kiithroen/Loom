// 횡스크롤 샘플 실행 파일(데스크톱 전용). 방 하나와 스크립트를 읽어 프레임워크 앱 루프에 연결한다
#include <cstdio>
#include <filesystem>
#include <optional>
#include <string>

#include "Framework/App.h"
#include "Framework/AssetDir.h"
#include "Loom/RuntimeTools.h"
#include "Renderer.h"
#include "World.h"

namespace {

// 개발 빌드가 에셋 폴더 변경을 살피는 간격(틱)
constexpr int kAssetPollTicks = 30;

// 아날로그 스틱이 반쯤 넘어가야 달린다
int DigitalMoveX(float moveX) {
    if (moveX > 0.5f) {
        return 1;
    }
    if (moveX < -0.5f) {
        return -1;
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (std::optional<std::filesystem::path> manifestPath = loom::FindDumpHostArg(argc, argv)) {
        sideview::World world;
        std::string error;
        if (!loom::WriteHostManifest(world.Host(), *manifestPath, error)) {
            std::fprintf(stderr, "%s\n", error.c_str());
            return 1;
        }
        return 0;
    }

    sideview::World world;
    sideview::RenderOverlay overlay;
    loom::SourceWatcher assetWatcher;
    int assetPollTicks = 0;
    const std::filesystem::path assetDir = framework::DesktopAssetDir(LOOM_SIDEVIEW_DIR);

    // 방 묶음을 먼저 읽고 스크립트를 읽는다. 다시 읽을 때 방 묶음이 그대로면 진행을 두고 스크립트만 바꾼다
    auto loadAssets = [&](bool initial) {
        std::string roomErr;
        std::string scriptErr;
        world.LoadRoomDirectory(assetDir / "Rooms", roomErr);
        if (initial) {
            world.LoadScripts(assetDir / "Scripts", scriptErr);
            assetWatcher.Watch({assetDir / "Scripts", assetDir / "Rooms"});
        } else {
            world.ReloadScripts(assetDir / "Scripts", scriptErr);
        }
        overlay.loadError = !roomErr.empty() ? roomErr : scriptErr;
        if (!overlay.loadError.empty()) {
            TraceLog(LOG_WARNING, "Failed to load assets: %s", overlay.loadError.c_str());
        }
    };

    framework::AppConfig config;
    config.title = "Loom Sideview";
    config.virtualWidth = sideview::kVirtualWidth;
    config.virtualHeight = sideview::kVirtualHeight;
    config.initialScale = 3;
    config.tickRate = sideview::kTickRate;
    config.integerScaling = true;

    framework::AppHooks hooks;
    hooks.onInit = [&]() { loadAssets(true); };
    hooks.onSuspend = [&]() { overlay.paused = true; };
    hooks.onTick = [&](const framework::InputState& input) {
        // F5 를 누르거나 에셋 폴더의 파일이 바뀌면 다시 읽는다. 읽기에 실패하면 돌던 스크립트·방을 그대로 둔다
        bool reload = input.IsPressed(framework::Button::Reload);
        if (++assetPollTicks >= kAssetPollTicks) {
            assetPollTicks = 0;
            reload = assetWatcher.Poll() || reload;
        }
        if (reload) {
            loadAssets(false);
        }
        if (input.IsPressed(framework::Button::Reset)) {
            world.Reset();
            overlay.paused = false;
        }
        if (input.IsPressed(framework::Button::Pause)) {
            overlay.paused = !overlay.paused;
        }
        if (overlay.paused) {
            return;
        }
        sideview::Input in;
        in.moveX = DigitalMoveX(input.moveX);
        in.jumpPressed = input.IsPressed(framework::Button::Action);
        in.jumpHeld = input.IsDown(framework::Button::Action);
        in.downHeld = input.moveY > 0.5f;
        in.dashPressed = input.IsPressed(framework::Button::Roll);
        in.shotPressed = input.IsPressed(framework::Button::Secondary);
        in.shotHeld = input.IsDown(framework::Button::Secondary);
        world.Step(in);
    };
    hooks.onRender = [&](int, int) { sideview::RenderWorld(world, overlay); };

    return framework::RunApp(config, std::move(hooks));
}
