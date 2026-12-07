// 횡스크롤 샘플 화면 확인용 캡처 도구(데스크톱 전용). 숨긴 창에서 정해진 입력으로 월드를 돌려 정해진 틱의 화면을 한 장의 PNG 시트로 모은다.
// 게임과 같은 HDR 캔버스·블룸 설정(BloomSettings)과 UI 레이어(kUiScale)로 그리고 화면 배율 kFrameScale 에서 최종 패스를 거친 화면을 찍는다.
// 사용: loom_sideview_capture [boss|slide|hurt|ram] <출력.png>. 장면을 주지 않으면 시작 방을 오른쪽으로 달리고(막히면 점프·벽점프, 정해진 틱에 대시,
// 틈틈이 샷과 차지샷), boss 는 보스 방 입구에서 시작해 제자리에서 샷을 쏘며 보스가 다가오면 뛰고, 정해진 틱에 보스를 쓰러뜨린다.
// slide 는 슬라이드를 얻은 채 시작점에서 왼쪽으로 달리다 앞에 한 칸 높이 통로가 보이면 아래+대시로 미끄러져 지나간다.
// hurt 는 시작점에서 샷 없이 오른쪽으로 달려 잡몹과 부딪히고, 처음 맞은 틱부터 정해진 틱 뒤의 화면(피격 색수차가 줄어드는 모습)을 찍는다.
// ram 은 보스 방에서 걷는 보스 바로 앞에 플레이어를 세워 두어 보스가 뿔로 찌르게 하고, 처음 찌르기(ram 태그)를 하는 동안 프레임이 바뀌거나
// 플레이어가 맞을 때마다 판정 테두리를 덧그려 찍는다
#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Framework/App.h"
#include "Framework/AssetDir.h"
#include "Framework/DebugFont.h"
#include "Framework/FrameSheet.h"
#include "Renderer.h"
#include "Tuning.h"
#include "World.h"
#include "raylib.h"

namespace {

constexpr int kSheetColumns = 3;
constexpr int kFrameScale = 2;
constexpr std::array<int, 12> kRunTicks{1, 300, 433, 476, 500, 510, 523, 610, 633, 660, 690, 760};
constexpr std::array<int, 9> kBossTicks{1, 120, 180, 300, 302, 360, 362, 380, 400};
constexpr std::array<int, 9> kSlideTicks{1, 22, 50, 92, 104, 130, 170, 190, 230};
// hurt 장면은 처음 맞은 틱에서 이만큼 지난 틱을 찍는다. kHurtTickLimit 틱 안에 맞지 않으면 실패다
constexpr std::array<int, 6> kHurtOffsets{0, 4, 8, 12, 16, 30};
constexpr int kHurtTickLimit = 900;
// ram 장면은 이 틱 안에 보스가 뿔 찌르기를 끝내지 않으면 실패다
constexpr int kRamTickLimit = 1800;
constexpr std::string_view kRamTag = "ram";
// ram 장면은 찌르기 전까지 보스가 걷는 동안 플레이어를 보스가 보는 쪽 몸통 끝에서 이 거리(픽셀) 앞에 세운다
constexpr float kRamGap = 6.0f;
// 슬라이드 장면에서 몸통 왼쪽 앞 이 거리(픽셀) 안에 한 칸 높이 통로 입구가 있으면 미끄러진다
constexpr float kSlideLookAhead = 24.0f;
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

// 샷 없이 오른쪽으로 달리다 앞으로 나아가지 못하면 점프를 누른다
sideview::Input HurtBot(const sideview::World& world, float lastX, int /*tick*/) {
    sideview::Input in;
    in.moveX = 1;
    in.jumpPressed = world.PlayerState().body.x <= lastX;
    in.jumpHeld = true;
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
        const float gap = boss->body.x - body.x;
        in.jumpPressed = gap < kBossJumpDistance && gap > -kBossJumpDistance;
    }
    return in;
}

// 아무것도 누르지 않는다
sideview::Input IdleBot(const sideview::World& /*world*/, float /*lastX*/, int /*tick*/) { return {}; }

// 왼쪽으로 달리다 서 있는 채로 앞(kSlideLookAhead 안)이 발 높이는 비고 머리 높이는 막힌 칸이면 아래+대시를 누른다
sideview::Input SlideLeftBot(const sideview::World& world, float /*lastX*/, int /*tick*/) {
    const sideview::Player& player = world.PlayerState();
    const sideview::Body& body = player.body;
    sideview::Input in;
    in.moveX = -1;
    if (body.grounded && !player.sliding) {
        const sideview::Room& room = world.CurrentRoom();
        const int column = framework::WorldToTile(sideview::Left(body) - kSlideLookAhead, sideview::kTileSize);
        const int feetRow = framework::WorldToTile(sideview::Bottom(body) - 1.0f, sideview::kTileSize);
        const bool lowPassage = !room.IsSolid(column, feetRow) && room.IsSolid(column, feetRow - 1);
        in.downHeld = lowPassage;
        in.dashPressed = lowPassage;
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
        // 몸통 왼쪽을 왼쪽 문 칸의 오른쪽 면에, 발을 바닥 줄 윗면에 둔다
        const float x = framework::CenterFromMinEdge(framework::TileOrigin(1, sideview::kTileSize), sideview::kTuning.playerWidth);
        const float floorTop = framework::TileOrigin(room.height - 1, sideview::kTileSize);
        world.WarpTo(static_cast<int>(i), x, floorTop - sideview::kTuning.playerHeight * 0.5f);
        return true;
    }
    return false;
}

}  // namespace

int main(int argc, char** argv) {
    const std::string_view scene = argc == 3 ? std::string_view(argv[1]) : std::string_view{};
    const bool bossScene = scene == "boss";
    const bool slideScene = scene == "slide";
    const bool hurtScene = scene == "hurt";
    const bool ramScene = scene == "ram";
    if (argc < 2 || argc > 3 || (argc == 3 && !bossScene && !slideScene && !hurtScene && !ramScene)) {
        std::fprintf(stderr, "사용: loom_sideview_capture [boss|slide|hurt|ram] <출력.png>\n");
        return 2;
    }
    const char* outPath = argv[argc - 1];
    std::span<const int> captureTicks = kRunTicks;
    auto bot = RunRightBot;
    if (bossScene) {
        captureTicks = kBossTicks;
        bot = BossBot;
    } else if (slideScene) {
        captureTicks = kSlideTicks;
        bot = SlideLeftBot;
    } else if (hurtScene) {
        captureTicks = {};
        bot = HurtBot;
    } else if (ramScene) {
        captureTicks = {};
        bot = IdleBot;
    }
    sideview::RenderOverlay overlay;
    overlay.hitBoxes = ramScene;
    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(FLAG_WINDOW_HIDDEN);
    InitWindow(sideview::kVirtualWidth, sideview::kVirtualHeight, "loom_sideview_capture");
    framework::LoadDebugFont();  // 게임처럼 오류 띠를 한글 디버그 글꼴로 그린다

    sideview::World world;
    std::string err;
    const std::filesystem::path dir = framework::DesktopAssetDir(LOOM_SIDEVIEW_DIR);
    sideview::SpriteSheet art;
    if (!world.LoadRoomDirectory(dir / "Rooms", err) || !world.LoadScripts(dir / "Scripts", err) ||
        !world.LoadSprites(dir / "Assets", err) || !art.Load(dir, world.Sprites(), err)) {
        std::fprintf(stderr, "리소스 로드 실패: %s\n", err.c_str());
        framework::UnloadDebugFont();
        CloseWindow();
        return 1;
    }

    if ((bossScene || ramScene) && !WarpToBossRoom(world)) {
        std::fprintf(stderr, "보스 방이 없다\n");
        art.Unload();
        framework::UnloadDebugFont();
        CloseWindow();
        return 1;
    }
    if (slideScene) {
        world.UnlockAbility(sideview::Ability::Slide);
    }

    int code = 0;
    RenderTexture2D screen = LoadRenderTexture(sideview::kVirtualWidth * kFrameScale, sideview::kVirtualHeight * kFrameScale);
    {
        framework::Canvas canvas(sideview::kVirtualWidth, sideview::kVirtualHeight, true, sideview::BloomSettings());
        canvas.SetUiScale(sideview::kUiScale);
        framework::FrameSheet sheet(kSheetColumns, 1);
        float lastX = -1.0f;
        std::vector<int> hurtCaptureTicks;  // hurt 장면: 처음 맞은 틱에 kHurtOffsets 를 더한 틱. 맞기 전에는 비어 있다
        int ramStart = -1;                  // ram 장면: 보스가 뿔 찌르기를 시작한 틱. 시작 전에는 -1
        bool ramDone = false;
        for (int tick = 1; !ramDone; ++tick) {
            const int limit =
                hurtScene && hurtCaptureTicks.empty() ? kHurtTickLimit : (ramScene ? kRamTickLimit : captureTicks.back());
            if (tick > limit) {
                break;
            }
            if (ramScene && ramStart < 0) {
                // 걷는 보스 바로 앞에 세워 두면 걷기를 멈출 때 사거리 안이라 뛰어들지 않고 찌른다. 찌르기가 시작되면 그 자리에 둔다
                const sideview::Mob* boss = world.FindBoss();
                if (boss != nullptr && boss->walkSpeed != 0.0f) {
                    const sideview::Body& b = boss->body;
                    const sideview::Body& p = world.PlayerState().body;
                    const float half = p.w * 0.5f;
                    world.TeleportPlayer(b.facing > 0 ? sideview::Right(b) + kRamGap + half : sideview::Left(b) - kRamGap - half, p.y);
                }
            }
            const sideview::Input in = bot(world, lastX, tick);
            lastX = world.PlayerState().body.x;
            const int hpBefore = world.PlayerState().hp;
            world.Step(in);
            if (hurtScene && hurtCaptureTicks.empty() && world.PlayerState().hp < hpBefore) {
                for (int offset : kHurtOffsets) {
                    hurtCaptureTicks.push_back(tick + offset);
                }
                captureTicks = hurtCaptureTicks;
            }
            if (bossScene && tick == kBossFinishTick) {
                FinishBoss(world);
            }
            bool capture = std::find(captureTicks.begin(), captureTicks.end(), tick) != captureTicks.end();
            if (ramScene) {
                // 찌르기를 시작한 틱, 그 뒤 프레임이 바뀌거나 플레이어가 맞은 틱, 찌르기가 끝난 틱을 찍는다
                const sideview::Mob* boss = world.FindBoss();
                const bool ramming = boss != nullptr && boss->anim.animator.Current() == kRamTag;
                if (ramStart < 0 && ramming) {
                    ramStart = tick;
                    capture = true;
                } else if (ramStart >= 0) {
                    capture = !ramming || boss->anim.animator.FrameChanged() || world.PlayerState().hp < hpBefore;
                    ramDone = !ramming;
                }
            }
            if (capture) {
                canvas.SetAberration(world.Aberration().Amplitude());
                canvas.Begin();
                sideview::RenderWorld(world, art, overlay);
                canvas.End();
                canvas.BeginUi();
                sideview::RenderUi(world, overlay);
                canvas.EndUi();
                canvas.ApplyPostFx();
                BeginTextureMode(screen);
                canvas.PresentTo(screen.texture.width, screen.texture.height, BLACK, true);
                EndTextureMode();
                size_t mobs = 0;
                for (const sideview::Mob& mob : world.Mobs()) {
                    (void)mob;
                    mobs++;
                }
                // D 대시(대시 점프 포함), W 벽 미끄럼, L 슬라이드(기어가기 포함), 문 전환 중이면 O 열림·S 스크롤·C 닫힘
                const sideview::Player& player = world.PlayerState();
                const char* motion = player.dashTicks > 0 || player.dashJump ? " D" : (player.wallSliding ? " W" : "");
                if (player.sliding) {
                    motion = " L";
                }
                switch (world.CurrentTransition().phase) {
                    case sideview::TransitionPhase::Opening: motion = " O"; break;
                    case sideview::TransitionPhase::Scrolling: motion = " S"; break;
                    case sideview::TransitionPhase::Closing: motion = " C"; break;
                    case sideview::TransitionPhase::None: break;
                }
                char label[64];
                const sideview::Mob* boss = world.FindBoss();
                sideview::HitBox attack;
                if (ramScene && boss != nullptr) {
                    // 뿔 찌르기 장면: 시작부터 지난 틱, 태그 이름과 태그 안 프레임, 공격 상자가 켜졌으면 A, 플레이어 체력
                    std::snprintf(label, sizeof(label), "t%d ram+%d %s f%d%s hp %d", tick, tick - ramStart,
                                  std::string(boss->anim.animator.Current()).c_str(), boss->anim.animator.ClipFrame(),
                                  world.MobAttackBox(*boss, attack) ? " A" : "", player.hp);
                } else if (hurtScene) {
                    // 피격 장면: 처음 맞은 틱부터 지난 틱, 체력, 피격 색수차 세기(캔버스 픽셀)
                    std::snprintf(label, sizeof(label), "t%d hit+%d hp %d ab %.1f", tick, tick - hurtCaptureTicks.front(), player.hp,
                                  world.Aberration().Amplitude());
                } else if (boss != nullptr) {
                    // 보스 장면: 보스 체력, G 는 막는 중
                    std::snprintf(label, sizeof(label), "t%d boss %d/%d%s hp %d", tick, boss->hp, boss->maxHp, boss->guarded ? " G" : "",
                                  player.hp);
                } else {
                    std::snprintf(label, sizeof(label), "t%d cam %d mobs %zu%s", tick, world.CameraX(), mobs, motion);
                }
                sheet.Add(screen, label);
            }
        }
        if (hurtScene && hurtCaptureTicks.empty()) {
            std::fprintf(stderr, "hurt 장면: %d 틱 안에 맞지 않았다\n", kHurtTickLimit);
            code = 1;
        }
        if (ramScene && !ramDone) {
            std::fprintf(stderr, "ram 장면: %d 틱 안에 보스가 뿔 찌르기를 끝내지 않았다\n", kRamTickLimit);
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
