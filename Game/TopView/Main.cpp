#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Art.h"
#include "Audio.h"
#include "DebugUi.h"
#include "Framework/App.h"
#include "Framework/DebugTime.h"
#include "Framework/Profiler.h"
#include "Framework/Storage.h"
#include "Loom/RuntimeTools.h"
#include "Renderer.h"
#include "World.h"
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
#include "AssetDir.h"
#endif

namespace {

#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
// 데스크톱 개발 빌드가 에셋 폴더 변경을 살피는 간격(틱)
constexpr int kAssetPollTicks = 30;
#endif

constexpr const char* kSettingsFile = "settings.txt";
// 메타 진행(영혼 조각·해금) 저장 파일. 형식은 game::SerializeMetaProgress 가 정한다
constexpr const char* kProgressFile = "progress.txt";

// 런과 무관하게 남기는 사용자 설정. 저장 파일은 `키=값` 줄 모음이고 모르는 키는 건너뛴다
struct GameSettings {
    bool muted = false;
};

GameSettings LoadSettings() {
    GameSettings settings;
    std::optional<std::string> text = framework::ReadSaveFile(kSettingsFile);
    if (!text) {
        return settings;
    }
    size_t pos = 0;
    while (pos < text->size()) {
        size_t end = text->find('\n', pos);
        if (end == std::string::npos) end = text->size();
        std::string_view line(text->data() + pos, end - pos);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        pos = end + 1;
        if (line == "muted=1") {
            settings.muted = true;
        } else if (line == "muted=0") {
            settings.muted = false;
        }
    }
    return settings;
}

void SaveSettings(const GameSettings& settings) {
    std::string text = std::string("muted=") + (settings.muted ? "1" : "0") + "\n";
    if (!framework::WriteSaveFile(kSettingsFile, text) && framework::IsStorageAvailable()) {
        TraceLog(LOG_WARNING, "Failed to write %s", kSettingsFile);
    }
}

// 프로파일러가 켜져 있을 때 스킬 버튼 한 번에 띄우는 부하 시험용 적 수
constexpr int kStressSpawn = 200;

// 프로파일러 카운터. 프레임의 마지막 틱 값이 남는다
void SetProfilerCounters(const game::World& world) {
    framework::Profiler& prof = framework::Profiler::Instance();
    int64_t enemies = 0;
    for (const game::Enemy& enemy : world.Enemies()) {
        enemies += enemy.dead ? 0 : 1;
    }
    int64_t projectiles = 0;
    for (const game::Projectile& proj : world.Projectiles()) {
        projectiles += proj.alive ? 1 : 0;
    }
    prof.SetCounter("enemies", enemies);
    prof.SetCounter("projectiles", projectiles);
    prof.SetCounter("particles", static_cast<int64_t>(world.LiveParticleCount()));
    if (const loom::Scheduler* sched = world.ScriptScheduler()) {
        prof.SetCounter("script instances", static_cast<int64_t>(sched->LastTickStats().activeInstances));
        prof.SetCounter("script instructions", static_cast<int64_t>(sched->LastTickStats().instructionsExecuted));
    }
}

game::MetaProgress LoadMetaProgress() {
    std::optional<std::string> text = framework::ReadSaveFile(kProgressFile);
    return text ? game::ParseMetaProgress(*text) : game::MetaProgress{};
}

void SaveMetaProgress(const game::MetaProgress& progress) {
    if (!framework::WriteSaveFile(kProgressFile, game::SerializeMetaProgress(progress)) && framework::IsStorageAvailable()) {
        TraceLog(LOG_WARNING, "Failed to write %s", kProgressFile);
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (std::optional<std::filesystem::path> manifestPath = loom::FindDumpHostArg(argc, argv)) {
        game::World world;
        std::string error;
        if (!loom::WriteHostManifest(world.Host(), *manifestPath, error)) {
            std::fprintf(stderr, "%s\n", error.c_str());
            return 1;
        }
        return 0;
    }

    // 월드의 스케줄러가 기록기를 가리키므로 기록기를 먼저 만들어 나중에 사라지게 한다
    loom::TraceRecorder trace;
    game::World world;
    game::SpriteAtlas atlas;
    game::AudioSystem audio;
    std::string loadError;
    int playerWalkTicks = 0;
    bool paused = false;
    framework::DebugTimeControl debugTime;
#ifdef LOOM_ENABLE_DEBUG_UI
    game::DebugUi debugUi;
#endif
    bool debugHud = false;
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
    loom::SourceWatcher assetWatcher;
    int assetPollTicks = 0;
#endif

    // 추적 로그는 디버그 HUD 를 켰을 때만 모은다
    auto updateTraceHooks = [&]() { world.SetTraceHooks(debugHud ? trace.Hooks() : loom::TraceHooks{}); };

    framework::AppConfig config;
    config.title = "Loom Dungeon";
    config.storageId = "LoomDungeon";
    config.virtualWidth = game::kVirtualWidth;
    config.virtualHeight = game::kVirtualHeight;
    config.initialScale = 3;
    config.tickRate = game::kTickRate;
    config.integerScaling = true;
    config.letterboxColor = game::palette::kVoid;
#if defined(__ANDROID__)
    config.touchOverlay = framework::TouchOverlay::On;
#elif defined(__EMSCRIPTEN__)
    config.touchOverlay = framework::TouchOverlay::OnFirstTouch;
#endif

    auto loadGameAssets = [&](bool initial) {
        // 방 템플릿과 게임 데이터를 먼저 읽는다. 스크립트를 읽으면서 현재 방을 다시 세울 때 새 데이터를 쓰게 한다
        std::string scriptErr;
        std::string roomErr;
        std::string dataErr;
#if defined(__ANDROID__)
        std::vector<framework::AssetFile> files;
        if (framework::LoadManifestAssets("Rooms", files, roomErr)) {
            std::vector<game::RoomTemplateUnit> units;
            units.reserve(files.size());
            for (const framework::AssetFile& file : files) {
                units.push_back({file.name, file.text});
            }
            world.LoadRoomUnits(units, roomErr);
        }
        if (framework::LoadManifestAssets("Data", files, dataErr)) {
            std::vector<game::GameDataUnit> units;
            units.reserve(files.size());
            for (const framework::AssetFile& file : files) {
                units.push_back({file.name, file.text});
            }
            world.LoadDataUnits(units, dataErr);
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
#elif defined(__EMSCRIPTEN__)
        world.LoadRooms("/Rooms", roomErr);
        world.LoadData("/Data", dataErr);
        if (initial) {
            world.LoadScripts("/Scripts", scriptErr);
        } else {
            world.ReloadScripts("/Scripts", scriptErr);
        }
#else
        const std::filesystem::path gameDir = game::DesktopGameDir();
        const std::filesystem::path scriptsDir = gameDir / "Scripts";
        const std::filesystem::path roomsDir = gameDir / "Rooms";
        const std::filesystem::path dataDir = gameDir / "Data";
        world.LoadRooms(roomsDir, roomErr);
        world.LoadData(dataDir, dataErr);
        if (initial) {
            world.LoadScripts(scriptsDir, scriptErr);
            assetWatcher.Watch({scriptsDir, roomsDir, dataDir, gameDir / "Assets"});
        } else {
            world.ReloadScripts(scriptsDir, scriptErr);
        }
#endif
        if (!roomErr.empty()) {
            loadError = roomErr;
        } else if (!dataErr.empty()) {
            loadError = dataErr;
        } else if (!scriptErr.empty()) {
            loadError = scriptErr;
        } else {
            loadError.clear();
        }
    };

    framework::AppHooks hooks;
    hooks.onInit = [&]() {
        audio.Init();
        audio.SetMuted(LoadSettings().muted);
        loadGameAssets(true);
        std::string atlasErr;
        if (!atlas.Load(atlasErr) && loadError.empty()) {
            loadError = atlasErr;
        }
        world.SetMetaProgress(LoadMetaProgress());
        world.NewRun(1);
        if (!loadError.empty()) {
            TraceLog(LOG_ERROR, "Failed to load assets: %s", loadError.c_str());
        }
#ifdef LOOM_ENABLE_DEBUG_UI
        debugUi.Init();
#endif
    };
    hooks.onShutdown = [&]() {
#ifdef LOOM_ENABLE_DEBUG_UI
        debugUi.Shutdown();
#endif
        audio.Shutdown();
        atlas.Unload();
    };
    hooks.onSuspend = [&]() {
        if (world.State() == game::RunState::Playing) {
            paused = true;
            audio.SetPaused(true);
        }
    };
    hooks.onTick = [&](const framework::InputState& input) {
        bool restartedByAction = false;
        if (input.IsPressed(framework::Button::Reset)) {
            world.NewRun(world.Seed() + 1);
            restartedByAction = true;
        } else if (world.State() != game::RunState::Playing) {
            // 런 결과 화면: 방향으로 같은 시드 재도전과 새 시드를 고르고 A 로 시작한다
            game::Input menuInput{};
            menuInput.moveX = input.moveX;
            menuInput.moveY = input.moveY;
            menuInput.attack = input.IsPressed(framework::Button::Action);
            restartedByAction = world.StepEndMenu(menuInput);
        }
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
        // F5 를 누르거나 에셋 폴더의 파일이 바뀌면 다시 읽는다. 읽기에 실패하면 돌던 스크립트·데이터를 그대로 둔다
        bool reloadAssets = input.IsPressed(framework::Button::Reload);
        if (++assetPollTicks >= kAssetPollTicks) {
            assetPollTicks = 0;
            reloadAssets = assetWatcher.Poll() || reloadAssets;
        }
        if (reloadAssets) {
            loadGameAssets(false);
            std::string atlasErr;
            if (!atlas.Load(atlasErr) && loadError.empty()) {
                loadError = atlasErr;
            }
            if (loadError.empty()) {
                TraceLog(LOG_INFO, "Reloaded game assets");
            } else {
                TraceLog(LOG_WARNING, "Failed to reload assets: %s", loadError.c_str());
            }
        }
#endif
        if (input.IsPressed(framework::Button::Debug)) {
            debugHud = !debugHud;
            updateTraceHooks();
        }
        if (input.IsPressed(framework::Button::Mute)) {
            audio.ToggleMute();
            SaveSettings({audio.IsMuted()});
        }
        if (restartedByAction || world.State() != game::RunState::Playing) {
            paused = false;
        } else if (input.IsPressed(framework::Button::Pause)) {
            paused = !paused;
        }
        audio.SetPaused(paused);
        if (paused) {
            playerWalkTicks = 0;
            audio.Update();
            return;
        }
        const float prevX = world.PlayerState().x;
        const float prevY = world.PlayerState().y;
        game::Input gameInput{};
        gameInput.moveX = input.moveX;
        gameInput.moveY = input.moveY;
        gameInput.attack = !restartedByAction && input.IsPressed(framework::Button::Action);
        gameInput.attackHeld = !restartedByAction && input.IsDown(framework::Button::Action);
        gameInput.guard = input.IsDown(framework::Button::Secondary);
        gameInput.guardPressed = input.IsPressed(framework::Button::Secondary);
        gameInput.roll = !restartedByAction && input.IsPressed(framework::Button::Roll);
        // 프로파일러가 켜져 있으면 스킬 버튼은 스킬 대신 부하 시험 적을 띄운다
        const bool stressSpawn = framework::Profiler::Instance().Enabled() && input.IsPressed(framework::Button::Skill);
        if (stressSpawn) {
            world.SpawnStressEnemies(kStressSpawn);
        }
        gameInput.skill = !restartedByAction && !stressSpawn && input.IsPressed(framework::Button::Skill);
        const int stepsToRun = debugTime.ConsumeSteps();
        // 한 프레임에 여러 틱을 돌리면(배속) 누름 에지는 첫 틱에만 넘기고, 이동·가드 유지 같은 지속 입력은 모든 틱에 넘긴다
        game::Input heldInput = gameInput;
        heldInput.attack = false;
        heldInput.guardPressed = false;
        heldInput.roll = false;
        heldInput.skill = false;
        for (int s = 0; s < stepsToRun; ++s) {
            world.Step(s == 0 ? gameInput : heldInput);
        }
        SetProfilerCounters(world);
        for (game::SfxId sfx : world.ConsumeSfxEvents()) {
            audio.PlaySfx(sfx);
        }
        // 런이 끝나 조각을 받았거나 제단에서 해금했으면 바로 저장한다
        if (world.ConsumeMetaChanged()) {
            SaveMetaProgress(world.Meta());
        }
        game::BgmTrack desiredBgm = world.FloorNumber() == 1
                                        ? game::BgmTrack::Dungeon
                                        : (world.FloorNumber() == 2 ? game::BgmTrack::DungeonFloor2
                                                                    : game::BgmTrack::DungeonFloor3);
        if (world.State() != game::RunState::Playing) {
            desiredBgm = game::BgmTrack::None;
        } else if (world.CurrentRoom().type == game::RoomType::Boss && !world.CurrentRoom().cleared) {
            desiredBgm = game::BgmTrack::Boss;
        }
        audio.SetBgm(desiredBgm);
        audio.Update();
        const float dx = world.PlayerState().x - prevX;
        const float dy = world.PlayerState().y - prevY;
        if (dx * dx + dy * dy > 1e-6f) {
            playerWalkTicks++;
        } else {
            playerWalkTicks = 0;
        }
    };

    hooks.onRender = [&](int width, int height) {
        game::RenderWorld(atlas, world, width, height,
                          {playerWalkTicks, paused, audio.IsMuted(), debugHud, loadError, trace.Lines(),
                           framework::IsTouchOverlayActive()});
    };

#ifdef LOOM_ENABLE_DEBUG_UI
    hooks.onOverlayRender = [&](framework::Canvas& canvas) {
        framework::LoomDebugView loom;
        loom.scheduler = world.ScriptScheduler();
        loom.runtimeErrors = &world.RuntimeErrors();
        loom.traceLines = &trace.Lines();
        loom.time = &debugTime;
        loom.overlay = &debugHud;
        loom.overlayLabel = "F3 Hitbox & State Overlay";
        loom.onOverlayToggled = updateTraceHooks;
        debugUi.UpdateAndRender(world, canvas, config.integerScaling, loom);
    };
    hooks.shouldBlockMouse = [&]() { return debugUi.WantsCaptureMouse(); };
    hooks.shouldBlockKeyboard = [&]() { return debugUi.WantsCaptureKeyboard(); };
#endif

    return framework::RunApp(config, std::move(hooks));
}
