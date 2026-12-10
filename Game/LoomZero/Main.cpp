// LoomZero 실행 파일(데스크톱·웹·안드로이드). 방 묶음과 스크립트를 읽어 프레임워크 앱 루프에 연결한다
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Framework/App.h"
#include "Framework/AssetDir.h"
#include "Framework/AudioPlayer.h"
#include "Framework/ErrorStrip.h"
#include "Framework/HotReload.h"
#include "Framework/Profiler.h"
#include "Framework/ScriptCounters.h"
#include "Art.h"
#include "Controls.h"
#include "DebugUi.h"
#ifdef LOOM_DEV
#include "DevVars.h"
#endif
#include "Loom/RuntimeTools.h"
#include "Renderer.h"
#include "Sound.h"
#include "TuningData.h"
#include "World.h"

namespace {

#ifdef LOOM_DEV
// 프로파일러가 켜져 있을 때 아래를 누른 채 스킬(베기) 버튼을 누르면 띄우는 부하 시험용 Walker 수. 그 누름은 베기로 보내지 않는다(개발 구성)
constexpr int kStressSpawn = 200;

// 명령줄 개발 옵션(개발 구성). --practice 는 처음 에셋을 읽은 뒤 Practice 방으로 옮기고, --set 이름=값 은 개발 변수를 정한다(여러 번)
struct DevArgs {
    bool startInPractice = false;
    std::vector<std::string> sets;
};

DevArgs ParseDevArgs(int argc, char** argv) {
    DevArgs args;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--practice") {
            args.startInPractice = true;
        } else if (arg == "--set") {
            if (i + 1 < argc) {
                args.sets.emplace_back(argv[++i]);
            } else {
                TraceLog(LOG_WARNING, "--set: missing name=value");
            }
        }
    }
    return args;
}

// 개발 변수를 적용한다. 에셋 뿌리의 dev.cfg 가 있으면 먼저, 명령줄 --set 값을 그 뒤에 적용한다. 잘못된 줄·값은 경고 로그로 남기고 나머지는 적용한다
void ApplyDevVars(loomzero::PracticeSettings& settings, const std::filesystem::path& assetRoot, const std::vector<std::string>& sets) {
    const std::filesystem::path configPath = assetRoot / loomzero::kDevConfigFile;
    if (std::ifstream file{configPath, std::ios::binary}) {
        const std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
        std::vector<std::string> errors;
        loomzero::ApplyDevConfig(text, settings, errors);
        for (const std::string& error : errors) {
            TraceLog(LOG_WARNING, "dev.cfg: %s", error.c_str());
        }
        TraceLog(LOG_INFO, "Applied %s", configPath.generic_string().c_str());
    }
    for (const std::string& set : sets) {
        std::string error;
        if (!loomzero::ApplyDevAssignment(set, settings, error)) {
            TraceLog(LOG_WARNING, "--set %s: %s", set.c_str(), error.c_str());
        }
    }
}
#endif

// 효과음·루프 효과음에 곱하는 마스터 게인. 소리끼리의 크기 비율은 레시피(Sound.cpp)가 정한다
constexpr float kSfxGain = 0.5f;

// 오디오 장치가 있으면 효과음과 루프 효과음을 모두 합성해 칸 번호(Sfx·SfxLoop 값)에 올린다
void LoadSounds(framework::AudioPlayer& audio) {
    if (!audio.Init()) {
        return;
    }
    for (int i = 0; i < loomzero::kSfxCount; ++i) {
        audio.LoadSfx(i, loomzero::SfxSamples(static_cast<loomzero::Sfx>(i)), kSfxGain);
    }
    for (int i = 0; i < loomzero::kSfxLoopCount; ++i) {
        audio.LoadLoop(i, loomzero::LoopSamples(static_cast<loomzero::SfxLoop>(i)), kSfxGain);
    }
}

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

#ifdef LOOM_DEV
    const DevArgs devArgs = ParseDevArgs(argc, argv);
#endif

    loomzero::World world;
    framework::AudioPlayer audio;
    world.SetRuntimeErrorSink(framework::LogScriptError);
    world.SetSeed(NewSeed());  // 방·스크립트를 읽을 때의 Reset 부터 쓴다
    loomzero::SpriteSheet sheet;
    loomzero::RenderOverlay overlay;
    // Scripts·Rooms·Assets 를 살피고 F5 에도 참인 다시 읽기와, Data 만 살펴 튜닝만 다시 읽는 다시 읽기를 따로 둔다.
    // 튜닝만 바뀌었을 때 스크립트 인스턴스를 다시 띄우지 않기 위해서다
    framework::HotReload hotReload;
    framework::HotReload tuningReload;
#ifdef LOOM_ENABLE_DEBUG_UI
    loomzero::DebugUi debugUi;
#endif
    const std::filesystem::path assetRoot = framework::GameAssetRoot(LOOM_LOOMZERO_DIR);
    const std::filesystem::path dataDir = assetRoot / "Data";
#ifdef LOOM_DEV
    ApplyDevVars(world.MutablePractice(), assetRoot, devArgs.sets);
#endif

    // 마지막 튜닝 읽기 오류와 마지막 방·스크립트·시트·그림 읽기 오류. 화면 아래 띠에는 튜닝 오류를 먼저 띄운다
    std::string tuningError;
    std::string assetError;
    auto showLoadError = [&]() { overlay.loadError = !tuningError.empty() ? tuningError : assetError; };
    // 튜닝을 읽는다. 실패하면 돌던 튜닝을 그대로 둔다
    auto loadTuning = [&]() {
        tuningError.clear();
        if (!loomzero::LoadTuning(dataDir, tuningError, framework::ReadAssetFolder)) {
            TraceLog(LOG_WARNING, "Failed to load tuning: %s", tuningError.c_str());
        }
    };

    // 튜닝, 방 묶음, 스크립트 순서로 읽는다(방을 읽을 때 플레이어를 튜닝 크기로 세운다). 다시 읽을 때 방 묶음이 그대로면 진행을 두고 스크립트만 바꾼다.
    // 캐릭터 시트는 시뮬레이션이 읽고, 그림(아틀라스·타일셋·시트 PNG)은 창이 생긴 뒤(onInit) 그 시트로 읽는다. 실패하면 돌던 것을 그대로 둔다
    auto loadAssets = [&](bool initial) {
        std::string roomErr;
        std::string scriptErr;
        std::string spriteErr;
        std::string atlasErr;
        loadTuning();
        world.LoadRoomDirectory(assetRoot / "Rooms", roomErr, framework::ReadAssetFolder);
        if (initial) {
            world.LoadScripts(assetRoot / "Scripts", scriptErr, framework::ReadAssetFolder);
            hotReload.Watch({assetRoot / "Scripts", assetRoot / "Rooms", assetRoot / "Assets"});
            tuningReload.Watch({dataDir});
        } else {
            world.ReloadScripts(assetRoot / "Scripts", scriptErr, framework::ReadAssetFolder);
        }
        world.LoadSprites(assetRoot / "Assets", spriteErr, framework::ReadAssetFolder);
        sheet.Load(assetRoot, world.Sprites(), atlasErr);
        assetError.clear();
        for (const std::string* err : {&roomErr, &scriptErr, &spriteErr, &atlasErr}) {
            if (!err->empty()) {
                assetError = *err;
                break;
            }
        }
        if (!assetError.empty()) {
            TraceLog(LOG_WARNING, "Failed to load assets: %s", assetError.c_str());
        }
        showLoadError();
    };

    framework::AppConfig config;
    config.title = "LoomZero";
    config.virtualWidth = loomzero::kVirtualWidth;
    config.virtualHeight = loomzero::kVirtualHeight;
    config.uiScale = loomzero::kUiScale;
    config.tickRate = framework::kTickRate;
    // 키보드·마우스·패드 배치는 Controls.h 다(마우스 왼쪽 베기, 오른쪽 샷)
    config.bindings = loomzero::ControlBindings();
    // 터치는 A 점프, B 샷(누르고 있으면 충전), C 대시, S 베기. 스틱은 좌우 우선이라 달리다 아래가 섞이지 않는다
    config.touchButtons = framework::Mask(framework::Button::Action) | framework::Mask(framework::Button::Secondary) |
                          framework::Mask(framework::Button::Roll) | framework::Mask(framework::Button::Skill) |
                          framework::Mask(framework::Button::Pause);
    config.touchStick = framework::TouchStickMode::Horizontal;
    config.hdr = true;
    config.postFx = loomzero::BloomSettings();

    framework::AppHooks hooks;
    hooks.onInit = [&]() {
        LoadSounds(audio);
        loadAssets(true);
#ifdef LOOM_DEV
        if (devArgs.startInPractice) {
            const int practiceRoom = world.FindRoomIndex("Practice");
            if (practiceRoom >= 0) {
                world.WarpToRoom(practiceRoom);
            } else {
                TraceLog(LOG_WARNING, "--practice: no Practice room");
            }
        }
#endif
#ifdef LOOM_ENABLE_DEBUG_UI
        debugUi.Init(dataDir);
#endif
    };
    // 텍스처는 창(GL 문맥)이 닫히기 전에 놓는다
    hooks.onShutdown = [&]() {
#ifdef LOOM_ENABLE_DEBUG_UI
        debugUi.Shutdown();
#endif
        audio.Shutdown();
        sheet.Unload();
    };
    // 앱이 화면에서 내려가면(웹 탭 숨김·안드로이드 전환) 일시정지하고 루프 효과음을 멈춘다
    hooks.onSuspend = [&]() {
        overlay.paused = true;
        audio.SetPaused(true);
    };
#ifdef LOOM_DEV
    // 부하 시험을 띄운 베기 누름. 뗄 때까지 누르지 않은 것으로 쳐서 스크립트에 뗀 이벤트(AttackReleased)도 가지 않는다
    bool stressAttackHeld = false;
#endif
    hooks.onTick = [&](const framework::InputState& input) {
        // F5 를 누르거나 Scripts·Rooms·Assets 파일이 바뀌면 튜닝까지 모두 다시 읽고, Data 파일만 바뀌면 튜닝만 다시 읽는다(데스크톱만).
        // 두 판단은 폴링 주기를 지키도록 틱마다 함께 묻는다(F5 는 둘 다 참이다). 읽기에 실패하면 돌던 튜닝·스크립트·방을 그대로 둔다
        const bool reloadAll = hotReload.Update(input);
        const bool reloadTuning = tuningReload.Update(input);
        if (reloadAll) {
            loadAssets(false);
            audio.SetLoop(static_cast<int>(world.CurrentLoop()));
        } else if (reloadTuning) {
            loadTuning();
            showLoadError();
            if (tuningError.empty()) {
                TraceLog(LOG_INFO, "Reloaded tuning");
            }
        }
        if (input.IsPressed(framework::Button::Reset)) {
            world.SetSeed(NewSeed());
            world.Reset();
            (void)world.ConsumeSfxEvents();
            audio.SetLoop(static_cast<int>(world.CurrentLoop()));
            overlay.paused = false;
        }
        if (input.IsPressed(framework::Button::Pause)) {
            overlay.paused = !overlay.paused;
        }
        // 음소거는 프레임워크 공통 옵션이다. 마스터 볼륨으로 적용되고 저장 파일에 남는다
        if (input.IsPressed(framework::Button::Mute)) {
            framework::GameOptions options = framework::CurrentOptions();
            options.muted = !options.muted;
            framework::SetOptions(options);
        }
        audio.SetPaused(overlay.paused);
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
#ifdef LOOM_DEV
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
        // 이번 틱까지 난 효과음(틱 사이에 디버그 패널이 낸 것 포함)을 틀고, 루프 효과음을 지금 상태에 맞춘다
        for (loomzero::Sfx sfx : world.ConsumeSfxEvents()) {
            audio.PlaySfx(static_cast<int>(sfx));
        }
        const loomzero::SfxLoop loop = world.CurrentLoop();
        audio.SetLoop(loop == loomzero::SfxLoop::None ? framework::AudioPlayer::kNoLoop : static_cast<int>(loop));
        audio.Update();
    };
    hooks.onRender = [&](int, int) {
        framework::SetAberration(world.Aberration().Amplitude());
        loomzero::RenderWorld(world, sheet, overlay);
    };
    hooks.onUiRender = [&](int, int) { loomzero::RenderUi(world, sheet, overlay); };

#ifdef LOOM_ENABLE_DEBUG_UI
    hooks.onOverlayRender = [&](framework::Canvas& canvas) {
        framework::LoomDebugView loom;
        loom.scheduler = world.ScriptScheduler();
        loom.runtimeErrors = &world.RuntimeErrors();
        debugUi.UpdateAndRender(world, overlay, {&canvas, config.postFx, config.crt}, framework::CurrentOptions().integerScaling, loom);
        // 패널이 저장한 tuning.json 을 감시가 바뀐 파일로 보고 다시 읽으면 그사이 패널에서 고친 값을 덮으므로 기준을 새로 잡는다
        if (debugUi.ConsumeTuningSaved()) {
            tuningReload.Watch({dataDir});
        }
    };
    hooks.shouldBlockMouse = [&]() { return debugUi.WantsCaptureMouse(); };
    hooks.shouldBlockKeyboard = [&]() { return debugUi.WantsCaptureKeyboard(); };
#endif

    return framework::RunApp(config, std::move(hooks));
}
