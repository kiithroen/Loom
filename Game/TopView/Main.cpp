#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "Art.h"
#include "Audio.h"
#include "Controls.h"
#include "DebugUi.h"
#include "DialogueLayout.h"
#include "Framework/App.h"
#include "Framework/AssetDir.h"
#include "Framework/ErrorStrip.h"
#include "Framework/DebugTime.h"
#include "Framework/HotReload.h"
#include "Framework/OptionsMenu.h"
#include "Framework/Profiler.h"
#include "Framework/ScriptCounters.h"
#include "Framework/Storage.h"
#include "Loom/RuntimeTools.h"
#include "Renderer.h"
#include "World.h"

namespace {

// 메타 진행(영혼 조각·해금) 저장 파일. 형식은 game::SerializeMetaProgress 가 정한다
constexpr const char* kProgressFile = "progress.txt";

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
    framework::SetScriptCounters(world.ScriptScheduler());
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

int main([[maybe_unused]] int argc, [[maybe_unused]] char** argv) {
#ifdef LOOM_DEV
    // build.bat 이 host_manifest.json 을 갱신하는 개발용 진입점. 출시 구성에는 없다
    if (std::optional<std::filesystem::path> manifestPath = loom::FindDumpHostArg(argc, argv)) {
        game::World world;
        return loom::DumpHostManifest(world.Host(), *manifestPath, framework::kTickRate);
    }
#endif

    // 월드의 스케줄러가 기록기를 가리키므로 기록기를 먼저 만들어 나중에 사라지게 한다
    loom::TraceRecorder trace;
    game::World world;
    world.SetRuntimeErrorSink(framework::LogScriptError);
    game::SpriteAtlas atlas;
    game::AudioSystem audio;
    std::string loadError;
    int playerWalkTicks = 0;
    bool paused = false;
    // 일시정지 화면의 설정 줄. 일시정지할 때마다 지원 옵션으로 다시 열고 커서를 맨 위에 둔다
    framework::OptionsMenu optionsMenu;
    framework::DebugTimeControl debugTime;
#ifdef LOOM_ENABLE_DEBUG_UI
    game::DebugUi debugUi;
#endif
    bool debugHud = false;
    framework::HotReload hotReload;
    const std::filesystem::path assetRoot = framework::GameAssetRoot(LOOM_TOPVIEW_DIR);

#ifdef LOOM_DEV
    // 추적 로그는 디버그 HUD 를 켰을 때만 모은다. 출시 구성은 HUD 를 켤 수 없어 훅을 걸지 않는다
    auto updateTraceHooks = [&]() { world.SetTraceHooks(debugHud ? trace.Hooks() : loom::TraceHooks{}); };
#endif

    framework::AppConfig config;
    config.title = "Loom Dungeon";
    config.storageId = "LoomDungeon";
    config.virtualWidth = game::kVirtualWidth;
    config.virtualHeight = game::kVirtualHeight;
    config.tickRate = framework::kTickRate;
    config.bindings = game::ControlBindings();
    config.letterboxColor = game::palette::kVoid;
    config.crt = game::CrtLook();

    // initial 이 거짓인 다시 읽기는 데스크톱 핫 리로드만 부른다. 웹·안드로이드는 에셋이 묶여 있어 처음 한 번만 읽는다
    auto loadGameAssets = [&](bool initial) {
        // 방 템플릿과 게임 데이터를 먼저 읽는다. 스크립트를 읽으면서 현재 방을 다시 세울 때 새 데이터를 쓰게 한다
        std::string scriptErr;
        std::string roomErr;
        std::string dataErr;
        const std::filesystem::path scriptsDir = assetRoot / "Scripts";
        const std::filesystem::path roomsDir = assetRoot / "Rooms";
        const std::filesystem::path dataDir = assetRoot / "Data";
        world.LoadRooms(roomsDir, roomErr, framework::ReadAssetFolder);
        world.SetScriptMods(framework::ModDirs(assetRoot, "Scripts"));
        world.SetDataMods(framework::ModDirs(assetRoot, "Data"));
        if (initial) {
            world.LoadDataAndScripts(dataDir, scriptsDir, scriptErr, framework::ReadAssetFolder);
            hotReload.Watch({scriptsDir, assetRoot / "Mods", roomsDir, dataDir, assetRoot / "Assets"});
        } else {
            world.ReloadDataAndScripts(dataDir, scriptsDir, scriptErr, framework::ReadAssetFolder);
        }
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
        loadGameAssets(true);
        std::string atlasErr;
        if (!atlas.Load(assetRoot, atlasErr) && loadError.empty()) {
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
            if (!paused) {
                optionsMenu.Open(framework::SupportedOptions());
            }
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
        // F5 를 누르거나 에셋 폴더의 파일이 바뀌면 다시 읽는다(데스크톱만). 읽기에 실패하면 돌던 스크립트·데이터를 그대로 둔다
        if (hotReload.Update(input)) {
            loadGameAssets(false);
            std::string atlasErr;
            if (!atlas.Load(assetRoot, atlasErr) && loadError.empty()) {
                loadError = atlasErr;
            }
            if (loadError.empty()) {
                TraceLog(LOG_INFO, "Reloaded game assets");
            } else {
                TraceLog(LOG_WARNING, "Failed to reload assets: %s", loadError.c_str());
            }
        }
#ifdef LOOM_DEV
        if (input.IsPressed(framework::Button::Debug)) {
            debugHud = !debugHud;
            updateTraceHooks();
        }
#endif
        // 음소거는 프레임워크 공통 옵션이다. 마스터 볼륨으로 적용되고 저장 파일에 남는다
        if (input.IsPressed(framework::Button::Mute)) {
            framework::GameOptions options = framework::CurrentOptions();
            options.muted = !options.muted;
            framework::SetOptions(options);
        }
        if (restartedByAction || world.State() != game::RunState::Playing) {
            paused = false;
        } else if (input.IsPressed(framework::Button::Pause)) {
            paused = !paused;
            if (paused) {
                optionsMenu.Open(framework::SupportedOptions(), input.moveX, input.moveY);
            }
        }
        audio.SetPaused(paused);
        if (paused) {
            // 일시정지 화면에서 공통 옵션을 바꾼다. 바로 적용하고 저장한다
            framework::GameOptions options = framework::CurrentOptions();
            if (optionsMenu.Step(input.moveX, input.moveY, input.IsPressed(framework::Button::Action), options)) {
                framework::SetOptions(options);
            }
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
        game::ApplyDialogueTap(world.Dialogue(), game::kVirtualWidth, game::kVirtualHeight, input, gameInput, MeasureText);
#ifdef LOOM_DEV
        // 프로파일러가 켜져 있으면 스킬 버튼은 스킬 대신 부하 시험 적을 띄운다
        const bool stressSpawn = framework::Profiler::Instance().Enabled() && input.IsPressed(framework::Button::Skill);
        if (stressSpawn) {
            world.SpawnStressEnemies(kStressSpawn);
        }
#else
        const bool stressSpawn = false;
#endif
        gameInput.skill = !restartedByAction && !stressSpawn && input.IsPressed(framework::Button::Skill);
        const int stepsToRun = debugTime.ConsumeSteps();
        // 한 프레임에 여러 틱을 돌리면(배속) 누름 에지는 첫 틱에만 넘기고, 이동·가드 유지 같은 지속 입력은 모든 틱에 넘긴다
        game::Input heldInput = gameInput;
        heldInput.attack = false;
        heldInput.guardPressed = false;
        heldInput.roll = false;
        heldInput.skill = false;
        heldInput.choice = -1;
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
        if (dx * dx + dy * dy > 2.56e-4f) {
            playerWalkTicks++;
        } else {
            playerWalkTicks = 0;
        }
    };

    // 대화 중에는 터치 조작을 숨기고 탭으로 넘긴다(대화창이 화면 아래 스틱·버튼 자리를 덮는다). 일시정지 화면은 스틱으로 고른다
    hooks.touchTapMode = [&]() { return world.State() == game::RunState::Playing && world.Dialogue().active && !paused; };

    hooks.onRender = [&](int width, int height) {
        game::RenderWorld(atlas, world, width, height,
                          {playerWalkTicks, paused, framework::CurrentOptions().muted, debugHud, loadError, trace.Lines(),
                           framework::IsTouchOverlayActive(), &optionsMenu, framework::CurrentOptions()});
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
        debugUi.UpdateAndRender(world, {&canvas, config.postFx, config.crt}, framework::CurrentOptions().integerScaling, loom);
    };
    hooks.shouldBlockMouse = [&]() { return debugUi.WantsCaptureMouse(); };
    hooks.shouldBlockKeyboard = [&]() { return debugUi.WantsCaptureKeyboard(); };
#endif

    return framework::RunApp(config, std::move(hooks));
}
