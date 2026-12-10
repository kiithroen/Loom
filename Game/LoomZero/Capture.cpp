// LoomZero 화면 확인용 캡처 도구(데스크톱 전용). 숨긴 창에서 정해진 입력으로 월드를 돌려 정해진 틱의 화면을 한 장의 PNG 시트로 모은다.
// 게임과 같은 HDR 캔버스·블룸 설정(BloomSettings)과 UI 레이어(kUiScale)로 그리고 화면 배율 kFrameScale 에서 최종 패스를 거친 화면을 찍는다.
// 사용: loom_loomzero_capture [장면] <출력.png>, loom_loomzero_capture --dump-host <매니페스트.json>.
// 장면은 모두 장면 스크립트(CaptureScenes/*.loom, CaptureScript.h)다. 장면 이름은 스크립트 이름의 소문자이고 장면을 주지 않으면 Default 가 돈다.
// 장면 스크립트가 무엇을 하는지는 각 스크립트 머리 주석에 있고, 스크립트는 Check 로 남긴 검사가 하나라도 false 면 실패(종료 코드 1)다.
// 모르는 장면 이름이면 장면 이름을 보이고 종료 코드 2 로 끝난다.
// 장면이 World 의 개발 API(연습 설정·워프·디버그 스폰)를 쓰므로 개발 구성 전용이다
#ifndef LOOM_DEV
#error "개발 구성(Debug·RelWithDebInfo)에서만 빌드한다"
#endif
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>

#include "CaptureScript.h"
#include "Framework/App.h"
#include "Framework/AssetDir.h"
#include "Framework/DebugFont.h"
#include "Framework/FrameSheet.h"
#include "Loom/RuntimeTools.h"
#include "Loom/ScriptRuntime.h"
#include "Renderer.h"
#include "Tuning.h"
#include "TuningData.h"
#include "raylib.h"

namespace capture {
namespace {

constexpr int kSheetColumns = 3;
constexpr int kFrameScale = 2;

// 지금 화면을 그려 label 을 달고 시트에 더한다. hitBoxes·logicFrame 은 판정 테두리·로직 화면 테두리를 덧그릴지다
using RenderFn = std::function<void(const std::string& label, bool hitBoxes, bool logicFrame)>;

// 장면 스크립트 하나를 끝까지 돌린다. 턴(장면 런타임 Tick) → 끝났는지 보기 → 월드 Step 순서로 되풀이하고, 턴은 늘 Step 바로 전에 돈다.
// EndScene 을 부른 턴이 끝나거나 장면의 트랙이 모두 끝나면 더 Step 하지 않는다. 장면 스크립트 런타임 오류·안전 한도 초과·false 검사가 있으면 false
bool RunScriptScene(loom::ScriptRuntime& runtime, SceneHost& host, const std::string& script, const RenderFn& render) {
    host.SetCapture([&](const std::string& label) { render(label, host.HitBoxes(), host.LogicFrame()); });
    loom::Scheduler& scheduler = *runtime.Scheduler();
    scheduler.SpawnScript(script);
    const std::string scene = SceneNameOf(script);
    bool ok = true;
    for (;;) {
        runtime.Tick();
        if (!runtime.RuntimeErrors().empty()) {
            std::fprintf(stderr, "장면 스크립트 오류: %s\n", loom::FormatRuntimeError(runtime.RuntimeErrors().front()).c_str());
            ok = false;
            break;
        }
        if (host.EndRequested() || scheduler.Idle()) {
            break;
        }
        if (host.Ticks() >= kMaxSceneTicks) {
            std::fprintf(stderr, "%s 장면: %d 틱 안에 끝나지 않았다(EndScene 이 없다)\n", scene.c_str(), kMaxSceneTicks);
            ok = false;
            break;
        }
        host.Step();
    }
    // 장면 끝 검사: 하나라도 아니오면 남긴 순서대로 "이름(예/아니오)" 를 한 줄에 찍는다
    bool checksOk = true;
    std::string line;
    for (const SceneCheck& check : host.Checks()) {
        checksOk = checksOk && check.ok;
        line += (line.empty() ? "" : "·") + check.name + (check.ok ? "(예)" : "(아니오)");
    }
    if (!checksOk) {
        std::fprintf(stderr, "%s 장면: %s\n", scene.c_str(), line.c_str());
    }
    return ok && checksOk;
}

// 장면 스크립트의 고정 방 본문. 장면 스크립트 폴더의 Rooms/<스크립트 이름>.txt 가 있으면 true 이고 text 에 본문을 담는다
bool ReadFixedRoom(const std::filesystem::path& sceneDir, const std::string& script, std::string& text) {
    std::ifstream file(sceneDir / kFixedRoomDir / (script + ".txt"), std::ios::binary);
    if (!file) {
        return false;
    }
    std::ostringstream body;
    body << file.rdbuf();
    text = body.str();
    return true;
}

}  // namespace

}  // namespace capture

int main(int argc, char** argv) {
    using namespace capture;
    const std::filesystem::path dir = framework::DesktopAssetDir(LOOM_LOOMZERO_DIR);
    const std::filesystem::path sceneDir = dir / kSceneScriptDir;
    // 장면 스크립트 호스트 매니페스트만 쓰고 끝낸다(build.bat 이 CaptureScenes/host_manifest.json 을 갱신한다)
    if (const std::optional<std::filesystem::path> manifest = loom::FindDumpHostArg(argc, argv)) {
        loomzero::World world;
        loom::ScriptRuntime runtime;
        SceneHost host(world, runtime.Host());
        return loom::DumpHostManifest(runtime.Host(), *manifest);
    }
    if (argc < 2 || argc > 3) {
        std::fprintf(stderr, "사용: loom_loomzero_capture [장면] <출력.png>\n");
        return 2;
    }
    const std::string_view sceneName = argc == 3 ? std::string_view(argv[1]) : std::string_view{};
    const char* outPath = argv[argc - 1];
    // 방을 읽을 때 플레이어를 튜닝 크기로 세우므로 튜닝을 먼저 읽는다
    std::string err;
    if (!loomzero::LoadTuning(dir / "Data", err)) {
        std::fprintf(stderr, "튜닝 로드 실패: %s\n", err.c_str());
        return 1;
    }

    // 장면 스크립트는 게임 월드의 스크립트 런타임과 따로 도는 이 런타임에서 돈다
    loomzero::World world;
    loom::ScriptRuntime sceneRuntime;
    SceneHost sceneHost(world, sceneRuntime.Host());
    if (!sceneRuntime.LoadDirectory(sceneDir, err, framework::kTickRate)) {
        std::fprintf(stderr, "장면 스크립트 로드 실패: %s\n", err.c_str());
        return 1;
    }
    const std::string script = FindSceneScript(*sceneRuntime.Module(), sceneName);
    if (script.empty()) {
        std::string names;
        for (const loom::ScriptInfo& info : sceneRuntime.Module()->scripts) {
            if (info.name != kDefaultSceneScript) {
                names += (names.empty() ? "" : "|") + SceneNameOf(info.name);
            }
        }
        std::fprintf(stderr, "사용: loom_loomzero_capture [%s] <출력.png>\n", names.c_str());
        return 2;
    }
    // 고정 방을 쓰는 장면은 프로젝트 방 대신 고정한 작은 방 하나를 쓴다
    std::string fixedText;
    const bool fixedRoom = ReadFixedRoom(sceneDir, script, fixedText);

    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(FLAG_WINDOW_HIDDEN);
    InitWindow(loomzero::kVirtualWidth, loomzero::kVirtualHeight, "loom_loomzero_capture");
    framework::LoadDebugFont();  // 게임처럼 오류 띠를 한글 디버그 글꼴로 그린다

    loomzero::SpriteSheet art;
    const bool roomsLoaded = fixedRoom ? true : world.LoadRoomDirectory(dir / "Rooms", err);
    if (!roomsLoaded || !world.LoadScripts(dir / "Scripts", err) || (fixedRoom && !world.LoadRoomText(script, fixedText, err)) ||
        !world.LoadSprites(dir / "Assets", err) || !art.Load(dir, world.Sprites(), err)) {
        std::fprintf(stderr, "리소스 로드 실패: %s\n", err.c_str());
        framework::UnloadDebugFont();
        CloseWindow();
        return 1;
    }

    int code = 0;
    RenderTexture2D screen = LoadRenderTexture(loomzero::kVirtualWidth * kFrameScale, loomzero::kVirtualHeight * kFrameScale);
    {
        framework::Canvas canvas(loomzero::kVirtualWidth, loomzero::kVirtualHeight, true, loomzero::BloomSettings());
        canvas.SetUiScale(loomzero::kUiScale);
        framework::FrameSheet sheet(kSheetColumns, 1);
        loomzero::RenderOverlay overlay;
        const RenderFn render = [&](const std::string& label, bool hitBoxes, bool logicFrame) {
            overlay.hitBoxes = hitBoxes;
            overlay.logicFrame = logicFrame;
            canvas.SetAberration(world.Aberration().Amplitude());
            canvas.Begin();
            loomzero::RenderWorld(world, art, overlay);
            canvas.End();
            canvas.BeginUi();
            loomzero::RenderUi(world, art, overlay);
            canvas.EndUi();
            canvas.ApplyPostFx();
            BeginTextureMode(screen);
            canvas.PresentTo(screen.texture.width, screen.texture.height, BLACK, true);
            EndTextureMode();
            sheet.Add(screen, label);
        };
        const bool ok = RunScriptScene(sceneRuntime, sceneHost, script, render);
        if (!ok) {
            code = 1;
        }
        if (!world.RuntimeErrors().empty()) {
            std::fprintf(stderr, "런타임 오류: %s\n", loom::FormatDiagnostic(world.RuntimeErrors().front()).c_str());
            code = 1;
        }
        if (!sheet.Export(outPath)) {
            std::fprintf(stderr, "PNG 저장 실패: %s\n", outPath);
            code = 1;
        } else {
            std::printf("저장: %s\n", outPath);
        }
    }
    UnloadRenderTexture(screen);
    art.Unload();
    framework::UnloadDebugFont();
    CloseWindow();
    return code;
}
