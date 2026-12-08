// LoomZero 실행 파일(데스크톱·웹·안드로이드). 방 묶음과 스크립트를 읽어 프레임워크 앱 루프에 연결한다
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Framework/App.h"
#include "Framework/AssetDir.h"
#include "Framework/ErrorStrip.h"
#include "Framework/HotReload.h"
#include "Framework/Profiler.h"
#include "Framework/ScriptCounters.h"
#include "Art.h"
#include "DebugUi.h"
#include "Loom/RuntimeTools.h"
#include "Renderer.h"
#include "World.h"

namespace {

// 프로파일러가 켜져 있을 때 아래를 누른 채 스킬(베기) 버튼을 누르면 띄우는 부하 시험용 Walker 수. 그 누름은 베기로 보내지 않는다
constexpr int kStressSpawn = 200;

// 프로파일러 카운터. 틱마다 마지막 값이 남는다
void SetProfilerCounters(loomzero::World& world) {
    framework::Profiler& prof = framework::Profiler::Instance();
    prof.SetCounter("mobs", static_cast<int64_t>(world.Mobs().Size()));
    prof.SetCounter("shots", static_cast<int64_t>(world.Shots().size()));
    prof.SetCounter("enemy shots", static_cast<int64_t>(world.EnemyShots().size()));
    prof.SetCounter("explosions", static_cast<int64_t>(world.Explosions().size()));
    prof.SetCounter("hit sparks", static_cast<int64_t>(world.HitSparks().size()));
    prof.SetCounter("dust", static_cast<int64_t>(world.Dusts().size()));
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

int main(int argc, char** argv) {
    if (std::optional<std::filesystem::path> manifestPath = loom::FindDumpHostArg(argc, argv)) {
        loomzero::World world;
        return loom::DumpHostManifest(world.Host(), *manifestPath);
    }

    // --practice: 처음 에셋을 읽은 뒤 Practice 방으로 옮긴다
    bool startInPractice = false;
    for (int i = 1; i < argc; ++i) {
        startInPractice = startInPractice || std::string_view(argv[i]) == "--practice";
    }

    loomzero::World world;
    world.SetRuntimeErrorSink(framework::LogScriptError);
    world.SetSeed(NewSeed());  // 방·스크립트를 읽을 때의 Reset 부터 쓴다
    loomzero::SpriteSheet sheet;
    loomzero::RenderOverlay overlay;
    framework::HotReload hotReload;
#ifdef LOOM_ENABLE_DEBUG_UI
    loomzero::DebugUi debugUi;
#endif
    const std::filesystem::path assetRoot = framework::GameAssetRoot(LOOM_LOOMZERO_DIR);

    // 방 묶음을 먼저 읽고 스크립트를 읽는다. 다시 읽을 때 방 묶음이 그대로면 진행을 두고 스크립트만 바꾼다.
    // 캐릭터 시트는 시뮬레이션이 읽고, 그림(아틀라스·타일셋·시트 PNG)은 창이 생긴 뒤(onInit) 그 시트로 읽는다. 실패하면 돌던 것을 그대로 둔다
    auto loadAssets = [&](bool initial) {
        std::string roomErr;
        std::string scriptErr;
        std::string spriteErr;
        std::string atlasErr;
        world.LoadRoomDirectory(assetRoot / "Rooms", roomErr, framework::ReadAssetFolder);
        if (initial) {
            world.LoadScripts(assetRoot / "Scripts", scriptErr, framework::ReadAssetFolder);
            hotReload.Watch({assetRoot / "Scripts", assetRoot / "Rooms", assetRoot / "Assets"});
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
    config.title = "LoomZero";
    config.virtualWidth = loomzero::kVirtualWidth;
    config.virtualHeight = loomzero::kVirtualHeight;
    config.uiScale = loomzero::kUiScale;
    config.tickRate = framework::kTickRate;
    // A 점프, B 샷(누르고 있으면 충전), C 대시, S 베기. 스틱은 좌우 우선이라 달리다 아래가 섞이지 않는다
    config.touchButtons = framework::Mask(framework::Button::Action) | framework::Mask(framework::Button::Secondary) |
                          framework::Mask(framework::Button::Roll) | framework::Mask(framework::Button::Skill) |
                          framework::Mask(framework::Button::Pause);
    config.touchStick = framework::TouchStickMode::Horizontal;
    config.hdr = true;
    config.postFx = loomzero::BloomSettings();

    framework::AppHooks hooks;
    hooks.onInit = [&]() {
        loadAssets(true);
        if (startInPractice) {
            const int practiceRoom = world.FindRoomIndex("Practice");
            if (practiceRoom >= 0) {
                world.WarpToRoom(practiceRoom);
            } else {
                TraceLog(LOG_WARNING, "--practice: no Practice room");
            }
        }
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
    // 부하 시험을 띄운 베기 누름. 뗄 때까지 세이버 충전으로 넘기지 않는다
    bool stressAttackHeld = false;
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
        loomzero::Input in;
        in.moveX = DigitalMoveX(input.moveX);
        in.jumpPressed = input.IsPressed(framework::Button::Action);
        in.jumpHeld = input.IsDown(framework::Button::Action);
        in.downHeld = input.moveY > 0.5f;
        in.dashPressed = input.IsPressed(framework::Button::Roll);
        in.shotPressed = input.IsPressed(framework::Button::Secondary);
        in.shotHeld = input.IsDown(framework::Button::Secondary);
        in.attackPressed = input.IsPressed(framework::Button::Skill);
        in.attackHeld = input.IsDown(framework::Button::Skill);
#if !defined(NDEBUG)
        if (in.attackPressed && in.downHeld && framework::Profiler::Instance().Enabled()) {
            world.SpawnStressMobs(kStressSpawn);
            in.attackPressed = false;
            stressAttackHeld = true;
        }
        stressAttackHeld = stressAttackHeld && in.attackHeld;
        in.attackHeld = in.attackHeld && !stressAttackHeld;
#endif
        world.Step(in);
        SetProfilerCounters(world);
    };
    hooks.onRender = [&](int, int) {
        framework::SetAberration(world.Aberration().Amplitude());
        loomzero::RenderWorld(world, sheet, overlay);
    };
    hooks.onUiRender = [&](int, int) { loomzero::RenderUi(world, overlay); };

#ifdef LOOM_ENABLE_DEBUG_UI
    hooks.onOverlayRender = [&](framework::Canvas& canvas) {
        framework::LoomDebugView loom;
        loom.scheduler = world.ScriptScheduler();
        loom.runtimeErrors = &world.RuntimeErrors();
        debugUi.UpdateAndRender(world, overlay, {&canvas, config.postFx, config.crt}, framework::CurrentOptions().integerScaling, loom);
    };
    hooks.shouldBlockMouse = [&]() { return debugUi.WantsCaptureMouse(); };
    hooks.shouldBlockKeyboard = [&]() { return debugUi.WantsCaptureKeyboard(); };
#endif

    return framework::RunApp(config, std::move(hooks));
}
