// 횡스크롤 샘플 화면 확인용 캡처 도구(데스크톱 전용). 숨긴 창에서 정해진 입력으로 월드를 돌려 정해진 틱의 화면을 한 장의 PNG 시트로 모은다.
// 사용: loom_sideview_capture [boss] <출력.png>. 장면을 주지 않으면 시작 방을 오른쪽으로 달리고(막히면 점프·벽점프, 정해진 틱에 대시, 틈틈이 샷과 차지샷),
// boss 는 보스 방 입구에서 시작해 제자리에서 샷을 쏘며 보스가 다가오면 뛰고, 정해진 틱에 보스를 쓰러뜨린다
#include <array>
#include <cstdio>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>

#include "Framework/AssetDir.h"
#include "Framework/FrameSheet.h"
#include "Renderer.h"
#include "World.h"
#include "raylib.h"

namespace {

constexpr int kSheetColumns = 3;
constexpr int kFrameScale = 2;
constexpr std::array<int, 12> kRunTicks{1, 300, 433, 476, 500, 510, 523, 610, 633, 660, 690, 760};
constexpr std::array<int, 9> kBossTicks{1, 120, 180, 300, 302, 360, 362, 380, 400};
// 보스 장면은 이 틱에 보스를 바로 쓰러뜨려 처치 폭발과 열린 문을 보인다
constexpr int kBossFinishTick = 361;
// 보스 장면에서 보스 몸통 가운데가 플레이어 몸통 가운데에서 이 거리(픽셀) 안에 들어오면 점프를 누른다
constexpr float kBossJumpDistance = 40.0f;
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

// 보스 방 입구에서 오른쪽을 보고 서서 kShotPeriod 틱마다 샷을 쏘고, 보스가 가까우면 점프한다
sideview::Input BossBot(const sideview::World& world, float /*lastX*/, int tick) {
    const sideview::Body& body = world.PlayerState().body;
    sideview::Input in;
    in.shotPressed = tick % kShotPeriod == 0;
    in.shotHeld = in.shotPressed;
    in.jumpHeld = true;
    if (const sideview::Mob* boss = world.FindBoss()) {
        const float gap = (boss->body.x + boss->body.w * 0.5f) - (body.x + body.w * 0.5f);
        in.jumpPressed = gap < kBossJumpDistance && gap > -kBossJumpDistance;
    }
    return in;
}

// 살아 있는 보스의 남은 체력만큼 피해를 준다
void FinishBoss(sideview::World& world) {
    const auto& mobs = world.Mobs();
    for (size_t i = 0; i < mobs.Size(); ++i) {
        if (mobs.IsLive(i) && mobs[i].boss) {
            world.DamageMob(i, mobs[i].hp);
            return;
        }
    }
}

// 보스 방(보스 스폰이 있는 방)의 왼쪽 문 앞으로 옮긴다. 보스 방이 없으면 false
bool WarpToBossRoom(sideview::World& world) {
    const auto& rooms = world.Rooms();
    for (size_t i = 0; i < rooms.size(); ++i) {
        const sideview::Room& room = rooms[i];
        if (room.bossSpawn < 0) {
            continue;
        }
        const float tile = static_cast<float>(sideview::kTileSize);
        const float floorTop = static_cast<float>(room.height - 1) * tile;
        world.WarpTo(static_cast<int>(i), tile, floorTop - world.PlayerState().body.h);
        return true;
    }
    return false;
}

}  // namespace

int main(int argc, char** argv) {
    const bool bossScene = argc == 3 && std::string_view(argv[1]) == "boss";
    if (argc != 2 && !bossScene) {
        std::fprintf(stderr, "사용: loom_sideview_capture [boss] <출력.png>\n");
        return 2;
    }
    const char* outPath = argv[argc - 1];
    const std::span<const int> captureTicks = bossScene ? std::span<const int>(kBossTicks) : std::span<const int>(kRunTicks);
    auto bot = bossScene ? BossBot : RunRightBot;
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

    if (bossScene && !WarpToBossRoom(world)) {
        std::fprintf(stderr, "보스 방이 없다\n");
        CloseWindow();
        return 1;
    }

    int code = 0;
    RenderTexture2D target = LoadRenderTexture(sideview::kVirtualWidth, sideview::kVirtualHeight);
    {
        framework::FrameSheet sheet(kSheetColumns, kFrameScale);
        float lastX = -1.0f;
        for (int tick = 1; tick <= captureTicks.back(); ++tick) {
            const sideview::Input in = bot(world, lastX, tick);
            lastX = world.PlayerState().body.x;
            world.Step(in);
            if (bossScene && tick == kBossFinishTick) {
                FinishBoss(world);
            }
            for (int at : captureTicks) {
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
                if (const sideview::Mob* boss = world.FindBoss()) {
                    // 보스 장면: 보스 체력, G 는 막는 중
                    std::snprintf(label, sizeof(label), "t%d boss %d/%d%s hp %d", tick, boss->hp, boss->maxHp, boss->guarded ? " G" : "",
                                  player.hp);
                } else {
                    std::snprintf(label, sizeof(label), "t%d cam %d mobs %zu%s", tick, static_cast<int>(world.CameraX()), mobs, motion);
                }
                sheet.Add(target, label);
            }
        }
        if (!world.RuntimeErrors().empty()) {
            std::fprintf(stderr, "런타임 오류: %s\n", world.RuntimeErrors().front().message.c_str());
            code = 1;
        }
        if (!sheet.Export(outPath)) {
            std::fprintf(stderr, "PNG 저장 실패: %s\n", outPath);
            code = 1;
        } else {
            std::printf("저장: %s\n", outPath);
        }
    }
    UnloadRenderTexture(target);
    CloseWindow();
    return code;
}
