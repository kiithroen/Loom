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
#include <string>
#include <string_view>
#include <vector>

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
    std::vector<std::string> scenes;
    if (!LoadSceneScripts(sceneRuntime, sceneDir, scenes, err)) {
        std::fprintf(stderr, "장면 스크립트 로드 실패: %s\n", err.c_str());
        return 1;
    }
    const std::string script = FindSceneScript(scenes, sceneName);
    if (script.empty()) {
        std::string names;
        for (const std::string& scene : scenes) {
            if (scene != kDefaultSceneScript) {
                names += (names.empty() ? "" : "|") + SceneNameOf(scene);
            }
        }
        std::fprintf(stderr, "사용: loom_loomzero_capture [%s] <출력.png>\n", names.c_str());
        return 2;
    }

    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(FLAG_WINDOW_HIDDEN);
    InitWindow(loomzero::kVirtualWidth, loomzero::kVirtualHeight, "loom_loomzero_capture");
    framework::LoadDebugFont();  // 게임처럼 오류 띠를 한글 디버그 글꼴로 그린다

    // 고정 방을 쓰는 장면은 프로젝트 방 대신 고정한 작은 방 하나를 쓴다
    loomzero::SpriteSheet art;
    if (!LoadSceneWorld(world, dir, script, err) || !art.Load(dir, world.Sprites(), err)) {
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
        // 지금 화면을 그려 라벨을 달고 시트에 더한다. 판정 테두리·로직 화면 테두리는 장면이 SetHitBoxes·SetLogicFrame 으로 정한 대로 덧그린다
        sceneHost.SetCapture([&](const std::string& label) {
            overlay.hitBoxes = sceneHost.HitBoxes();
            overlay.logicFrame = sceneHost.LogicFrame();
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
        });
        std::string report;
        if (!RunScene(sceneRuntime, sceneHost, world, script, report)) {
            code = 1;
        }
        std::fputs(report.c_str(), stderr);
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
