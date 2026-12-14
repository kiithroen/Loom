// 횡스크롤 샘플 실행 파일(데스크톱·웹·안드로이드). 방 묶음과 스크립트를 읽어 프레임워크 앱 루프에 연결한다
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <optional>
#include <string>
#include <vector>

#include "Framework/App.h"
#include "Framework/AssetDir.h"
#include "Framework/DebugUi.h"
#include "Framework/ErrorStrip.h"
#include "Framework/HotReload.h"
#include "Framework/Profiler.h"
#include "Framework/ScriptCounters.h"
#include "Art.h"
#include "Controls.h"
#include "Loom/RuntimeTools.h"
#include "Renderer.h"
#include "World.h"

namespace {

// 프로파일러가 켜져 있을 때 스킬 버튼 한 번에 띄우는 부하 시험용 Walker 수
constexpr int kStressSpawn = 200;

// 프로파일러 카운터. 틱마다 마지막 값이 남는다
void SetProfilerCounters(sideview::World& world) {
    framework::Profiler& prof = framework::Profiler::Instance();
    prof.SetCounter("mobs", static_cast<int64_t>(world.Mobs().Size()));
    prof.SetCounter("shots", static_cast<int64_t>(world.Shots().size()));
    prof.SetCounter("enemy shots", static_cast<int64_t>(world.EnemyShots().size()));
    prof.SetCounter("explosions", static_cast<int64_t>(world.Explosions().size()));
    framework::SetScriptCounters(world.ScriptScheduler());
}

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

// 판마다 다른 스크립트 난수 시드를 만든다
uint64_t NewSeed() {
    return static_cast<uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
}

}  // namespace

int main([[maybe_unused]] int argc, [[maybe_unused]] char** argv) {
#ifdef LOOM_DEV
    // build.bat 이 host_manifest.json 을 갱신하는 개발용 진입점. 출시 구성에는 없다
    if (std::optional<std::filesystem::path> manifestPath = loom::FindDumpHostArg(argc, argv)) {
        sideview::World world;
        return loom::DumpHostManifest(world.Host(), *manifestPath, framework::kTickRate);
    }
#endif

    sideview::World world;
    world.SetRuntimeErrorSink(framework::LogScriptError);
    world.SetSeed(NewSeed());  // 방·스크립트를 읽을 때의 Reset 부터 쓴다
    sideview::SpriteSheet sheet;
    sideview::RenderOverlay overlay;
    framework::HotReload hotReload;
#ifdef LOOM_ENABLE_DEBUG_UI
    framework::DebugUi debugUi;
#endif
    const std::filesystem::path assetRoot = framework::GameAssetRoot(LOOM_SIDEVIEW_DIR);

    // 방 묶음을 먼저 읽고 스크립트를 읽는다. 다시 읽을 때 방 묶음이 그대로면 진행을 두고 스크립트만 바꾼다.
    // 캐릭터 시트는 시뮬레이션이 읽고, 그림(아틀라스·타일셋·시트 PNG)은 창이 생긴 뒤(onInit) 그 시트로 읽는다. 실패하면 돌던 것을 그대로 둔다
    auto loadAssets = [&](bool initial) {
        std::string roomErr;
        std::string scriptErr;
        std::string spriteErr;
        std::string atlasErr;
        world.LoadRoomDirectory(assetRoot / "Rooms", roomErr, framework::ReadAssetFolder);
        world.SetScriptMods(framework::ModDirs(assetRoot, "Scripts"));
        if (initial) {
            world.LoadScripts(assetRoot / "Scripts", scriptErr, framework::ReadAssetFolder);
            hotReload.Watch({assetRoot / "Scripts", assetRoot / "Mods", assetRoot / "Rooms", assetRoot / "Assets"});
        } else {
            world.ReloadScripts(assetRoot / "Scripts", scriptErr, framework::ReadAssetFolder);
        }
        world.LoadSprites(assetRoot / "Assets", spriteErr, framework::ReadAssetFolder);
        sheet.Load(assetRoot, world.Sprites(), atlasErr);
        overlay.loadError.clear();
        for (const std::string* err : {&roomErr, &scriptErr, &spriteErr, &atlasErr}) {
            if (!err->empty()) {
                overlay.loadError = *err;
                break;
            }
        }
        if (!overlay.loadError.empty()) {
            TraceLog(LOG_WARNING, "Failed to load assets: %s", overlay.loadError.c_str());
        }
    };

    framework::AppConfig config;
    config.title = "Loom Sideview";
    config.virtualWidth = sideview::kVirtualWidth;
    config.virtualHeight = sideview::kVirtualHeight;
    config.uiScale = sideview::kUiScale;
    config.tickRate = framework::kTickRate;
    config.bindings = sideview::ControlBindings();
    // S 는 게임에서 쓰지 않고 개발 구성의 프로파일러 부하 시험(Walker 띄우기)에만 보인다. 스틱은 좌우 우선이라 달리다 아래가 섞이지 않는다
    config.touchButtons = framework::Mask(framework::Button::Action) | framework::Mask(framework::Button::Secondary) |
                          framework::Mask(framework::Button::Roll) | framework::Mask(framework::Button::Pause);
#ifdef LOOM_DEV
    config.profilerTouchButtons = framework::Mask(framework::Button::Skill);
#endif
    config.touchStick = framework::TouchStickMode::Horizontal;
    config.hdr = true;
    config.postFx = sideview::BloomSettings();

    framework::AppHooks hooks;
    hooks.onInit = [&]() {
        loadAssets(true);
#ifdef LOOM_ENABLE_DEBUG_UI
        debugUi.Init();
#endif
    };
    // 텍스처는 창(GL 문맥)이 닫히기 전에 놓는다
    hooks.onShutdown = [&]() {
#ifdef LOOM_ENABLE_DEBUG_UI
        debugUi.Shutdown();
#endif
        sheet.Unload();
    };
    hooks.onSuspend = [&]() { overlay.paused = true; };
    hooks.onTick = [&](const framework::InputState& input) {
        // F5 를 누르거나 에셋 폴더의 파일이 바뀌면 다시 읽는다(데스크톱만). 읽기에 실패하면 돌던 스크립트·방을 그대로 둔다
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
        sideview::Input in;
        in.moveX = DigitalMoveX(input.moveX);
        in.jumpPressed = input.IsPressed(framework::Button::Action);
        in.jumpHeld = input.IsDown(framework::Button::Action);
        in.downHeld = input.moveY > 0.5f;
        in.dashPressed = input.IsPressed(framework::Button::Roll);
        in.shotPressed = input.IsPressed(framework::Button::Secondary);
        in.shotHeld = input.IsDown(framework::Button::Secondary);
#ifdef LOOM_DEV
        if (framework::Profiler::Instance().Enabled() && input.IsPressed(framework::Button::Skill)) {
            world.SpawnStressMobs(kStressSpawn);
        }
#endif
        world.Step(in);
        SetProfilerCounters(world);
    };
    hooks.onRender = [&](int, int) {
        framework::SetAberration(world.Aberration().Amplitude());
        sideview::RenderWorld(world, sheet, overlay);
    };
    hooks.onUiRender = [&](int, int) { sideview::RenderUi(world, overlay); };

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
