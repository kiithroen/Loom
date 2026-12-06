// 횡스크롤 샘플 실행 파일(데스크톱·웹·안드로이드). 방 묶음과 스크립트를 읽어 프레임워크 앱 루프에 연결한다
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "Framework/App.h"
#include "Framework/Profiler.h"
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
#include "Framework/AssetDir.h"
#endif
#include "Art.h"
#include "Loom/RuntimeTools.h"
#include "Renderer.h"
#include "World.h"

namespace {

#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
// 데스크톱 개발 빌드가 에셋 폴더 변경을 살피는 간격(틱)
constexpr int kAssetPollTicks = 30;
#endif

// 프로파일러가 켜져 있을 때 스킬 버튼 한 번에 띄우는 부하 시험용 Walker 수
constexpr int kStressSpawn = 200;

// 프로파일러 카운터. 틱마다 마지막 값이 남는다
void SetProfilerCounters(sideview::World& world) {
    framework::Profiler& prof = framework::Profiler::Instance();
    prof.SetCounter("mobs", static_cast<int64_t>(world.Mobs().Size()));
    prof.SetCounter("shots", static_cast<int64_t>(world.Shots().size()));
    prof.SetCounter("enemy shots", static_cast<int64_t>(world.EnemyShots().size()));
    prof.SetCounter("explosions", static_cast<int64_t>(world.Explosions().size()));
    if (const loom::Scheduler* sched = world.ScriptScheduler()) {
        prof.SetCounter("script instances", static_cast<int64_t>(sched->LastTickStats().activeInstances));
        prof.SetCounter("script instructions", static_cast<int64_t>(sched->LastTickStats().instructionsExecuted));
    }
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
    sideview::SpriteSheet sheet;
    sideview::RenderOverlay overlay;
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
    loom::SourceWatcher assetWatcher;
    int assetPollTicks = 0;
    const std::filesystem::path assetDir = framework::DesktopAssetDir(LOOM_SIDEVIEW_DIR);
#endif

    // 방 묶음을 먼저 읽고 스크립트를 읽는다. 다시 읽을 때 방 묶음이 그대로면 진행을 두고 스크립트만 바꾼다.
    // 아틀라스는 창이 생긴 뒤(onInit) 읽고, 실패하면 돌던 그림을 그대로 둔다
    auto loadAssets = [&](bool initial) {
        std::string roomErr;
        std::string scriptErr;
        std::string atlasErr;
#if defined(__ANDROID__)
        // 방 이름은 파일 이름에서 확장자를 뺀 것이다(LoadRoomDirectory 와 같다)
        std::vector<framework::AssetFile> roomFiles;
        if (framework::LoadManifestAssets("Rooms", roomFiles, roomErr)) {
            std::vector<sideview::RoomSource> rooms;
            rooms.reserve(roomFiles.size());
            for (framework::AssetFile& file : roomFiles) {
                rooms.push_back({std::filesystem::path(file.name).stem().string(), std::move(file.text)});
            }
            world.LoadRooms(rooms, roomErr);
        }
        // SourceUnit 은 원문을 빌려 쓰므로 scriptFiles 가 LoadUnits 가 끝날 때까지 살아 있어야 한다
        std::vector<framework::AssetFile> scriptFiles;
        if (framework::LoadManifestAssets("Scripts", scriptFiles, scriptErr)) {
            std::vector<loom::SourceUnit> units;
            units.reserve(scriptFiles.size());
            for (const framework::AssetFile& file : scriptFiles) {
                units.push_back({file.name, file.text});
            }
            world.LoadUnits(units, scriptErr);
        }
        (void)initial;
        sheet.Load({}, atlasErr);
#elif defined(__EMSCRIPTEN__)
        // --preload-file 이 Rooms·Scripts 를 가상 파일 시스템 루트에 둔다
        world.LoadRoomDirectory("/Rooms", roomErr);
        world.LoadScripts("/Scripts", scriptErr);
        (void)initial;
        sheet.Load({}, atlasErr);
#else
        world.LoadRoomDirectory(assetDir / "Rooms", roomErr);
        if (initial) {
            world.LoadScripts(assetDir / "Scripts", scriptErr);
            assetWatcher.Watch({assetDir / "Scripts", assetDir / "Rooms", assetDir / "Assets"});
        } else {
            world.ReloadScripts(assetDir / "Scripts", scriptErr);
        }
        sheet.Load(assetDir, atlasErr);
#endif
        overlay.loadError = !roomErr.empty() ? roomErr : (!scriptErr.empty() ? scriptErr : atlasErr);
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
#if defined(__ANDROID__)
    config.touchOverlay = framework::TouchOverlay::On;
#elif defined(__EMSCRIPTEN__)
    config.touchOverlay = framework::TouchOverlay::OnFirstTouch;
#endif

    framework::AppHooks hooks;
    hooks.onInit = [&]() { loadAssets(true); };
    // 텍스처는 창(GL 문맥)이 닫히기 전에 놓는다
    hooks.onShutdown = [&]() { sheet.Unload(); };
    hooks.onSuspend = [&]() { overlay.paused = true; };
    hooks.onTick = [&](const framework::InputState& input) {
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
        // F5 를 누르거나 에셋 폴더의 파일이 바뀌면 다시 읽는다. 읽기에 실패하면 돌던 스크립트·방을 그대로 둔다
        bool reload = input.IsPressed(framework::Button::Reload);
        if (++assetPollTicks >= kAssetPollTicks) {
            assetPollTicks = 0;
            reload = assetWatcher.Poll() || reload;
        }
        if (reload) {
            loadAssets(false);
        }
#endif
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
        if (framework::Profiler::Instance().Enabled() && input.IsPressed(framework::Button::Skill)) {
            world.SpawnStressMobs(kStressSpawn);
        }
        world.Step(in);
        SetProfilerCounters(world);
    };
    hooks.onRender = [&](int, int) { sideview::RenderWorld(world, sheet, overlay); };

    return framework::RunApp(config, std::move(hooks));
}
