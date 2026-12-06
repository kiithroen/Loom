// 서바이버 샘플 실행 파일(데스크톱 전용). 스크립트를 읽어 프레임워크 앱 루프에 연결한다
#include <chrono>
#include <cstdint>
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

// 개발 빌드가 스크립트 폴더 변경을 살피는 간격(틱)
constexpr int kAssetPollTicks = 30;
// 위아래 입력으로 치는 아날로그 문턱
constexpr float kStickThreshold = 0.5f;

// 실행마다 다른 시드를 만든다
uint64_t NewSeed() {
    return static_cast<uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
}

}  // namespace

int main(int argc, char** argv) {
    if (std::optional<std::filesystem::path> manifestPath = loom::FindDumpHostArg(argc, argv)) {
        survivor::World world;
        std::string error;
        if (!loom::WriteHostManifest(world.Host(), *manifestPath, error)) {
            std::fprintf(stderr, "%s\n", error.c_str());
            return 1;
        }
        return 0;
    }

    survivor::World world;
    survivor::RenderOverlay overlay;
    loom::SourceWatcher assetWatcher;
    int assetPollTicks = 0;
    float prevMoveY = 0.0f;
    const std::filesystem::path assetDir = framework::DesktopAssetDir(LOOM_SURVIVOR_DIR);

    bool loaded = false;
    auto loadAssets = [&](bool initial) {
        std::string error;
        if (initial || !loaded) {
            world.SetSeed(NewSeed());
            loaded = world.LoadScripts(assetDir / "Scripts", error);
            assetWatcher.Watch({assetDir / "Scripts"});
        } else {
            world.ReloadScripts(assetDir / "Scripts", error);
        }
        overlay.loadError = error;
        if (!overlay.loadError.empty()) {
            TraceLog(LOG_WARNING, "Failed to load assets: %s", overlay.loadError.c_str());
        }
    };

    framework::AppConfig config;
    config.title = "Loom Survivor";
    config.virtualWidth = survivor::kVirtualWidth;
    config.virtualHeight = survivor::kVirtualHeight;
    config.initialScale = 3;
    config.tickRate = survivor::kTickRate;
    config.integerScaling = true;

    framework::AppHooks hooks;
    hooks.onInit = [&]() { loadAssets(true); };
    hooks.onSuspend = [&]() { overlay.paused = true; };
    hooks.onTick = [&](const framework::InputState& input) {
        // F5 를 누르거나 스크립트 폴더의 파일이 바뀌면 다시 읽는다. 읽기에 실패하면 돌던 스크립트를 그대로 둔다
        bool reload = input.IsPressed(framework::Button::Reload);
        if (++assetPollTicks >= kAssetPollTicks) {
            assetPollTicks = 0;
            reload = assetWatcher.Poll() || reload;
        }
        if (reload) {
            loadAssets(false);
        }
        if (input.IsPressed(framework::Button::Reset)) {
            world.SetSeed(NewSeed());
            world.Reset();
            overlay.paused = false;
        }
        if (input.IsPressed(framework::Button::Pause)) {
            overlay.paused = !overlay.paused;
        }
        if (overlay.paused) {
            return;
        }
        survivor::Input in;
        in.moveX = input.moveX;
        in.moveY = input.moveY;
        // 선택 화면 커서는 스틱이 문턱을 넘는 틱에만 한 칸 움직인다
        in.upPressed = input.moveY < -kStickThreshold && prevMoveY >= -kStickThreshold;
        in.downPressed = input.moveY > kStickThreshold && prevMoveY <= kStickThreshold;
        in.confirmPressed = input.IsPressed(framework::Button::Action);
        prevMoveY = input.moveY;
        world.Step(in);
    };
    hooks.onRender = [&](int, int) { survivor::RenderWorld(world, overlay); };

    return framework::RunApp(config, std::move(hooks));
}
