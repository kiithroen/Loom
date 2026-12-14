// 서바이버 샘플 실행 파일(데스크톱·웹·안드로이드). 스크립트를 읽어 프레임워크 앱 루프에 연결한다
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Framework/App.h"
#include "Framework/AssetDir.h"
#include "Framework/DebugUi.h"
#include "Framework/ErrorStrip.h"
#include "Framework/HotReload.h"
#include "Framework/Profiler.h"
#include "Framework/ScriptCounters.h"
#include "Loom/RuntimeTools.h"
#include "Art.h"
#include "Bench.h"
#include "Controls.h"
#include "Renderer.h"
#include "Tuning.h"
#include "World.h"

namespace {

// 위아래 입력으로 치는 아날로그 문턱
constexpr float kStickThreshold = 0.5f;

// 프로파일러가 켜져 있을 때 스킬 버튼 한 번에 띄우는 부하 시험용 좀비 수
constexpr int kStressSpawn = 200;
// 프로파일러 카운터. 틱마다 마지막 값이 남는다
void SetProfilerCounters(survivor::World& world) {
    framework::Profiler& prof = framework::Profiler::Instance();
    prof.SetCounter("enemies", static_cast<int64_t>(world.Enemies().Size()));
    prof.SetCounter("hitboxes", static_cast<int64_t>(world.Hitboxes().size()));
    prof.SetCounter("gems", static_cast<int64_t>(world.Gems().size()));
    framework::SetScriptCounters(world.ScriptScheduler());
}

// 실행마다 다른 시드를 만든다
uint64_t NewSeed() {
    return static_cast<uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
}

}  // namespace

int main([[maybe_unused]] int argc, [[maybe_unused]] char** argv) {
#ifdef LOOM_DEV
    // build.bat 이 host_manifest.json 을 갱신하는 개발용 진입점. 출시 구성에는 없다
    if (std::optional<std::filesystem::path> manifestPath = loom::FindDumpHostArg(argc, argv)) {
        survivor::World world;
        return loom::DumpHostManifest(world.Host(), *manifestPath, framework::kTickRate);
    }
#endif

    survivor::World world;
    world.SetRuntimeErrorSink(framework::LogScriptError);
    survivor::RenderOverlay overlay;
    survivor::SpriteSheet art;
    float prevMoveY = 0.0f;
    framework::HotReload hotReload;
#ifdef LOOM_ENABLE_DEBUG_UI
    framework::DebugUi debugUi;
#endif
    const std::filesystem::path assetRoot = framework::GameAssetRoot(LOOM_SURVIVOR_DIR);
    bool loaded = false;

    auto loadAssets = [&](bool initial) {
        std::string error;
        world.SetScriptMods(framework::ModDirs(assetRoot, "Scripts"));
        if (initial || !loaded) {
            world.SetSeed(NewSeed());
            loaded = world.LoadScripts(assetRoot / "Scripts", error, framework::ReadAssetFolder);
            hotReload.Watch({assetRoot / "Scripts", assetRoot / "Mods", assetRoot / "Assets"});
        } else {
            world.ReloadScripts(assetRoot / "Scripts", error, framework::ReadAssetFolder);
        }
        // 아틀라스도 함께 다시 읽는다. 실패하면 돌던 텍스처를 그대로 두고 스크립트 오류를 먼저 보인다
        std::string artError;
        art.Load(assetRoot, artError);
        if (error.empty()) {
            error = artError;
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
    config.tickRate = framework::kTickRate;
    config.bindings = survivor::ControlBindings();
    // 확정(A)과 일시정지만 쓴다. S 는 프로파일러 부하 시험(좀비 띄우기)에만 보인다
    config.touchButtons = framework::Mask(framework::Button::Action) | framework::Mask(framework::Button::Pause);
    // 이동은 여덟 방향에 묶지 않고 스틱이 기운 쪽으로 간다
    config.touchStick = framework::TouchStickMode::Analog;
#ifdef LOOM_DEV
    config.profilerTouchButtons = framework::Mask(framework::Button::Skill);
#endif
    config.hdr = true;
    config.postFx = survivor::BloomSettings();

    framework::AppHooks hooks;
    hooks.onInit = [&]() {
        loadAssets(true);
#ifdef LOOM_ENABLE_DEBUG_UI
        debugUi.Init();
#endif
    };
    hooks.onSuspend = [&]() { overlay.paused = true; };
    hooks.onTick = [&](const framework::InputState& input) {
        // F5 를 누르거나 스크립트·에셋 폴더의 파일이 바뀌면 다시 읽는다(데스크톱만). 읽기에 실패하면 돌던 스크립트를 그대로 둔다
        if (hotReload.Update(input)) {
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
#ifdef LOOM_DEV
        if (framework::Profiler::Instance().Enabled() && input.IsPressed(framework::Button::Skill)) {
            survivor::SpawnStressRing(world, kStressSpawn);
        }
#endif
        if (world.RunOver() && in.confirmPressed) {
            world.SetSeed(NewSeed());
        }
        world.Step(in);
        SetProfilerCounters(world);
    };
    hooks.onRender = [&](int, int) { survivor::RenderWorld(world, art, overlay); };
    // 텍스처는 창(GL 문맥)이 닫히기 전에 내려야 한다
    hooks.onShutdown = [&]() {
#ifdef LOOM_ENABLE_DEBUG_UI
        debugUi.Shutdown();
#endif
        art.Unload();
    };

#ifdef LOOM_ENABLE_DEBUG_UI
    // 게임 탭 없이 공통 Loom / Time 탭과 Render 탭만 보인다
    hooks.onOverlayRender = [&](framework::Canvas& canvas) {
        if (!debugUi.Update(canvas)) {
            return;
        }
        framework::LoomDebugView loom;
        loom.scheduler = world.ScriptScheduler();
        loom.runtimeErrors = &world.RuntimeErrors();
        debugUi.Render({}, loom, {&canvas, config.postFx, config.crt});
    };
    hooks.shouldBlockMouse = [&]() { return debugUi.WantsCaptureMouse(); };
    hooks.shouldBlockKeyboard = [&]() { return debugUi.WantsCaptureKeyboard(); };
#endif

    return framework::RunApp(config, std::move(hooks));
}
