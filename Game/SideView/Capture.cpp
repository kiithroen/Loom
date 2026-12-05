// 횡스크롤 샘플 화면 확인용 캡처 도구(데스크톱 전용). 숨긴 창에서 시작 방을 오른쪽으로 달리며(막히면 점프·벽점프, 정해진 틱에 대시, 틈틈이 샷과 차지샷)
// 정해진 틱의 화면을 한 장의 PNG 시트로 모은다. 사용: loom_sideview_capture <출력.png>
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
constexpr std::array<int, 12> kCaptureTicks{1, 300, 433, 476, 500, 510, 523, 610, 633, 660, 690, 760};
// 이 틱에 대시를 누른다(땅에 있을 때만 나간다)
constexpr std::array<int, 2> kDashTicks{30, 280};
// kChargeStart 틱부터 샷 키를 누르고 있다가 kChargeRelease 틱에 떼어 차지샷을 쏜다. 그 밖에는 kShotPeriod 틱마다 샷 키를 한 번씩 누른다
constexpr int kChargeStart = 400;
constexpr int kChargeRelease = 491;
constexpr int kShotPeriod = 12;

// 오른쪽으로 달리다 앞으로 나아가지 못하면 점프를 누른다. 땅에서는 점프, 벽에 붙은 공중에서는 벽점프가 된다. 점프 키는 계속 누르고 있는다
sideview::Input RunRightBot(const sideview::World& world, float lastX, int tick) {
    const sideview::Body& body = world.PlayerState().body;
    sideview::Input in;
    in.moveX = 1;
    in.jumpPressed = body.x <= lastX;
    in.jumpHeld = true;
    for (int at : kDashTicks) {
        in.dashPressed = in.dashPressed || tick == at;
    }
    const bool charging = tick >= kChargeStart && tick < kChargeRelease;
    in.shotPressed = tick == kChargeStart || (!charging && tick % kShotPeriod == 0);
    in.shotHeld = charging || in.shotPressed;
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
    if (!world.LoadRoomDirectory(dir / "Rooms", err) || !world.LoadScripts(dir / "Scripts", err)) {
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
            const sideview::Input in = RunRightBot(world, lastX, tick);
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
                // D 대시(대시 점프 포함), W 벽 미끄럼, 문 전환 중이면 O 열림·S 스크롤·C 닫힘
                const sideview::Player& player = world.PlayerState();
                const char* motion = player.dashTicks > 0 || player.dashJump ? " D" : (player.wallSliding ? " W" : "");
                switch (world.CurrentTransition().phase) {
                    case sideview::TransitionPhase::Opening: motion = " O"; break;
                    case sideview::TransitionPhase::Scrolling: motion = " S"; break;
                    case sideview::TransitionPhase::Closing: motion = " C"; break;
                    case sideview::TransitionPhase::None: break;
                }
                char label[64];
                std::snprintf(label, sizeof(label), "t%d cam %d mobs %zu%s", tick, static_cast<int>(world.CameraX()), mobs, motion);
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
