// 서바이버 샘플 실행 파일(데스크톱·웹·안드로이드). 스크립트를 읽어 프레임워크 앱 루프에 연결한다
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Framework/App.h"
#include "Framework/Profiler.h"
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
#include "Framework/AssetDir.h"
#endif
#include "Loom/RuntimeTools.h"
#include "Art.h"
#include "Renderer.h"
#include "Tuning.h"
#include "World.h"

namespace {

#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
// 데스크톱 개발 빌드가 스크립트 폴더 변경을 살피는 간격(틱)
constexpr int kAssetPollTicks = 30;
#endif
// 위아래 입력으로 치는 아날로그 문턱
constexpr float kStickThreshold = 0.5f;

// 프로파일러가 켜져 있을 때 스킬 버튼 한 번에 띄우는 부하 시험용 좀비 수
constexpr int kStressSpawn = 200;
// 부하 시험 좀비를 까는 고리의 안쪽·바깥 반지름(플레이어에서)
constexpr float kStressInner = 60.0f;
constexpr float kStressOuter = 160.0f;
constexpr float kGoldenAngle = 2.39996323f;

// 플레이어 둘레 고리에 좀비를 황금각 나선으로 깐다. 상한을 보지 않으므로 부하 시험에만 쓴다
void SpawnStressWave(survivor::World& world) {
    int zombie = 0;
    for (size_t i = 0; i < survivor::kEnemyKinds.size(); ++i) {
        zombie = std::string_view(survivor::kEnemyKinds[i].name) == "Zombie" ? static_cast<int>(i) : zombie;
    }
    const survivor::Player& p = world.PlayerState();
    for (int i = 0; i < kStressSpawn; ++i) {
        const float t = (static_cast<float>(i) + 0.5f) / static_cast<float>(kStressSpawn);
        const float r = kStressInner + (kStressOuter - kStressInner) * t;
        const float a = kGoldenAngle * static_cast<float>(i);
        world.SpawnEnemy(zombie, p.x + std::cos(a) * r, p.y + std::sin(a) * r);
    }
}

// 프로파일러 카운터. 틱마다 마지막 값이 남는다
void SetProfilerCounters(survivor::World& world) {
    framework::Profiler& prof = framework::Profiler::Instance();
    prof.SetCounter("enemies", static_cast<int64_t>(world.Enemies().Size()));
    prof.SetCounter("hitboxes", static_cast<int64_t>(world.Hitboxes().size()));
    prof.SetCounter("gems", static_cast<int64_t>(world.Gems().size()));
    if (const loom::Scheduler* sched = world.ScriptScheduler()) {
        prof.SetCounter("script instances", static_cast<int64_t>(sched->LastTickStats().activeInstances));
        prof.SetCounter("script instructions", static_cast<int64_t>(sched->LastTickStats().instructionsExecuted));
    }
}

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
    survivor::SpriteSheet art;
    float prevMoveY = 0.0f;
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
    loom::SourceWatcher assetWatcher;
    int assetPollTicks = 0;
    const std::filesystem::path assetDir = framework::DesktopAssetDir(LOOM_SURVIVOR_DIR);
    bool loaded = false;
#endif

    auto loadAssets = [&](bool initial) {
        std::string error;
#if defined(__ANDROID__)
        // SourceUnit 은 원문을 빌려 쓰므로 scriptFiles 가 LoadUnits 가 끝날 때까지 살아 있어야 한다
        std::vector<framework::AssetFile> scriptFiles;
        if (framework::LoadManifestAssets("Scripts", scriptFiles, error)) {
            std::vector<loom::SourceUnit> units;
            units.reserve(scriptFiles.size());
            for (const framework::AssetFile& file : scriptFiles) {
                units.push_back({file.name, file.text});
            }
            world.SetSeed(NewSeed());
            world.LoadUnits(units, error);
        }
        (void)initial;
#elif defined(__EMSCRIPTEN__)
        // --preload-file 이 Scripts 를 가상 파일 시스템 루트에 둔다
        world.SetSeed(NewSeed());
        world.LoadScripts("/Scripts", error);
        (void)initial;
#else
        if (initial || !loaded) {
            world.SetSeed(NewSeed());
            loaded = world.LoadScripts(assetDir / "Scripts", error);
            assetWatcher.Watch({assetDir / "Scripts", assetDir / "Assets"});
        } else {
            world.ReloadScripts(assetDir / "Scripts", error);
        }
#endif
        // 아틀라스도 함께 다시 읽는다. 실패하면 돌던 텍스처를 그대로 두고 스크립트 오류를 먼저 보인다
        std::string artError;
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
        art.Load(assetDir, artError);
#else
        art.Load({}, artError);
#endif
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
    config.initialScale = 3;
    config.tickRate = survivor::kTickRate;
    config.integerScaling = true;
#if defined(__ANDROID__)
    config.touchOverlay = framework::TouchOverlay::On;
#elif defined(__EMSCRIPTEN__)
    config.touchOverlay = framework::TouchOverlay::OnFirstTouch;
#endif

    framework::AppHooks hooks;
    hooks.onInit = [&]() { loadAssets(true); };
    hooks.onSuspend = [&]() { overlay.paused = true; };
    hooks.onTick = [&](const framework::InputState& input) {
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
        // F5 를 누르거나 스크립트·에셋 폴더의 파일이 바뀌면 다시 읽는다. 읽기에 실패하면 돌던 스크립트를 그대로 둔다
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
        if (framework::Profiler::Instance().Enabled() && input.IsPressed(framework::Button::Skill)) {
            SpawnStressWave(world);
        }
        world.Step(in);
        SetProfilerCounters(world);
    };
    hooks.onRender = [&](int, int) { survivor::RenderWorld(world, art, overlay); };
    // 텍스처는 창(GL 문맥)이 닫히기 전에 내려야 한다
    hooks.onShutdown = [&]() { art.Unload(); };

    return framework::RunApp(config, std::move(hooks));
}
