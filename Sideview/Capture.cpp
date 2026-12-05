// 횡스크롤 샘플 화면 확인용 캡처 도구(데스크톱 전용). 숨긴 창에서 시작 방을 오른쪽으로 달리며(막히면 점프) 정해진 틱의 화면을
// 한 장의 PNG 시트로 모은다. 사용: loom_sideview_capture <출력.png>
#include <array>
#include <cstdio>
#include <filesystem>
#include <string>

#include "Framework/AssetDir.h"
#include "Framework/FrameSheet.h"
#include "Renderer.h"
#include "World.h"
#include "raylib.h"

namespace {

constexpr int kSheetColumns = 3;
constexpr int kFrameScale = 2;
constexpr std::array<int, 6> kCaptureTicks{1, 40, 110, 200, 300, 420};

// 오른쪽으로 달리다 바닥에서 앞으로 나아가지 못하면 점프하고, 착지할 때까지 점프 키를 누르고 있는다
sideview::Input RunRightBot(const sideview::World& world, float lastX) {
    const sideview::Body& body = world.PlayerState().body;
    sideview::Input in;
    in.moveX = 1;
    const bool stalled = body.grounded && body.x <= lastX;
    in.jumpPressed = stalled;
    in.jumpHeld = stalled || !body.grounded;
    return in;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "사용: loom_sideview_capture <출력.png>\n");
        return 2;
    }
    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(FLAG_WINDOW_HIDDEN);
    InitWindow(sideview::kVirtualWidth, sideview::kVirtualHeight, "loom_sideview_capture");

    sideview::World world;
    std::string err;
    const std::filesystem::path dir = framework::DesktopAssetDir(LOOM_SIDEVIEW_DIR);
    if (!world.LoadRoomFile(dir / "Rooms" / "Stage.txt", err) || !world.LoadScripts(dir / "Scripts", err)) {
        std::fprintf(stderr, "리소스 로드 실패: %s\n", err.c_str());
        CloseWindow();
        return 1;
    }

    int code = 0;
    RenderTexture2D target = LoadRenderTexture(sideview::kVirtualWidth, sideview::kVirtualHeight);
    {
        framework::FrameSheet sheet(kSheetColumns, kFrameScale);
        float lastX = -1.0f;
        for (int tick = 1; tick <= kCaptureTicks.back(); ++tick) {
            const sideview::Input in = RunRightBot(world, lastX);
            lastX = world.PlayerState().body.x;
            world.Step(in);
            for (int at : kCaptureTicks) {
                if (tick != at) {
                    continue;
                }
                BeginTextureMode(target);
                sideview::RenderWorld(world, {});
                EndTextureMode();
                size_t mobs = 0;
                for (const sideview::Mob& mob : world.Mobs()) {
                    (void)mob;
                    mobs++;
                }
                char label[64];
                std::snprintf(label, sizeof(label), "t%d cam %d mobs %zu", tick, static_cast<int>(world.CameraX()), mobs);
                sheet.Add(target, label);
            }
        }
        if (!world.RuntimeErrors().empty()) {
            std::fprintf(stderr, "런타임 오류: %s\n", world.RuntimeErrors().front().message.c_str());
            code = 1;
        }
        if (!sheet.Export(argv[1])) {
            std::fprintf(stderr, "PNG 저장 실패: %s\n", argv[1]);
            code = 1;
        } else {
            std::printf("저장: %s\n", argv[1]);
        }
    }
    UnloadRenderTexture(target);
    CloseWindow();
    return code;
}
