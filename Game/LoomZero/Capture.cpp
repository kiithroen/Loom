// LoomZero 화면 확인용 캡처 도구(데스크톱 전용). 숨긴 창에서 정해진 입력으로 월드를 돌려 정해진 틱의 화면을 한 장의 PNG 시트로 모은다.
// 게임과 같은 HDR 캔버스·블룸 설정(BloomSettings)과 UI 레이어(kUiScale)로 그리고 화면 배율 kFrameScale 에서 최종 패스를 거친 화면을 찍는다.
// 사용: loom_loomzero_capture [slash|shot|hurt] <출력.png>. 장면을 주지 않으면 시작 방을 오른쪽으로 달리고(막히면 점프·벽점프, 정해진 틱에 대시,
// 바로 앞에 잡몹이 있으면 베기를 연달아 누른다), slash 는 Stage2 왼쪽 문 앞에 서서 다가오는 잡몹을 땅 베기 2연타로 쓰러뜨린 뒤 뛰어
// 공중 베기를 하고, 베기 태그·프레임이 바뀌거나 잡몹이 맞을 때마다 판정 테두리를 덧그려 찍는다.
// shot 은 같은 자리에서 일반 샷을 몇 발 쏜 뒤 샷 키를 눌러 모았다가 떼어 차지샷을 내는 모습을 정해진 틱에 찍는다.
// hurt 는 시작점에서 베기 없이 오른쪽으로 달려 잡몹과 부딪히고, 처음 맞은 틱부터 정해진 틱 뒤의 화면(피격 색수차가 줄어드는 모습)을 찍는다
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
constexpr std::array<int, 12> kRunTicks{1, 60, 120, 180, 240, 300, 360, 420, 480, 540, 600, 660};
// hurt 장면은 처음 맞은 틱에서 이만큼 지난 틱을 찍는다. kHurtTickLimit 틱 안에 맞지 않으면 실패다
constexpr std::array<int, 6> kHurtOffsets{0, 4, 8, 12, 16, 30};
constexpr int kHurtTickLimit = 900;
// 이 틱에 대시를 누른다(땅에 있을 때만 나간다)
constexpr std::array<int, 2> kDashTicks{30, 280};
// 달리기 장면은 잡몹 몸통이 플레이어 몸통 앞 이 거리(픽셀) 안에 있으면 kAttackPeriod 틱마다 베기를 누른다
constexpr float kAttackReach = 20.0f;
constexpr int kAttackPeriod = 8;
// slash 장면: 잡몹 몸통이 플레이어 몸통 앞 kSlashTrigger 안에 오면 베고 kComboDelay 틱 뒤에 한 번 더 누른다. 벤 잡몹이 쓰러지고 베기가 끝난 뒤
// kJumpDelay 틱에 뛰고, 뛴 뒤 kAirSlashDelay 틱에 공중에서 벤다. kSlashTickLimit 안에 공중 베기까지 끝내지 않으면 실패다
constexpr float kSlashTrigger = 10.0f;
constexpr int kComboDelay = 6;
constexpr int kJumpDelay = 10;
constexpr int kAirSlashDelay = 8;
constexpr int kSlashTickLimit = 900;
constexpr std::string_view kSlashRoom = "Stage2";
constexpr std::array<std::string_view, 3> kAttackTags{"slash1", "slash2", "airslash"};
// shot 장면: kShotPressTicks 에 일반 샷을 한 발씩 쏘고, kChargeStart 부터 kChargeRelease 직전까지 샷 키를 누르고 있다가 뗀다.
// 누르고 있는 틱 수는 스크립트의 CHARGE_FULL 보다 넉넉하다. kShotTicks 의 화면을 찍는다
constexpr std::array<int, 3> kShotPressTicks{10, 16, 22};
constexpr int kChargeStart = 50;
constexpr int kChargeRelease = 140;
constexpr std::array<int, 9> kShotTicks{12, 18, 26, 34, 70, 130, 142, 148, 156};

// 바라보는 쪽 앞에서 가장 가까운 살아 있는 잡몹 몸통까지의 틈(픽셀). 높이가 겹치는 잡몹만 보고, 없으면 큰 값이다
float GapToMobAhead(const loomzero::World& world) {
    const loomzero::Body& p = world.PlayerState().body;
    float best = 1.0e9f;
    for (const loomzero::Mob& mob : world.Mobs()) {
        const loomzero::Body& m = mob.body;
        if (loomzero::Bottom(m) <= loomzero::Top(p) || loomzero::Top(m) >= loomzero::Bottom(p)) {
            continue;
        }
        const float gap = p.facing > 0 ? loomzero::Left(m) - loomzero::Right(p) : loomzero::Left(p) - loomzero::Right(m);
        if (gap >= -m.w) {
            best = std::min(best, gap);
        }
    }
    return best;
}

bool IsAttackTag(std::string_view tag) { return std::find(kAttackTags.begin(), kAttackTags.end(), tag) != kAttackTags.end(); }

// 오른쪽으로 달리다 앞으로 나아가지 못하면 점프를 누른다. 땅에서는 점프, 벽에 붙은 공중에서는 벽점프가 된다. 점프 키는 계속 누르고 있는다.
// 바로 앞에 잡몹이 있으면 kAttackPeriod 틱마다 베기를 누른다(땅이면 2연타로 이어진다)
loomzero::Input RunRightBot(const loomzero::World& world, float lastX, int tick) {
    const loomzero::Body& body = world.PlayerState().body;
    loomzero::Input in;
    in.moveX = 1;
    in.jumpPressed = body.x <= lastX && !world.IsSwinging();
    in.jumpHeld = true;
    for (int at : kDashTicks) {
        in.dashPressed = in.dashPressed || tick == at;
    }
    in.attackPressed = GapToMobAhead(world) <= kAttackReach && tick % kAttackPeriod == 0;
    return in;
}

// 베기 없이 오른쪽으로 달리다 앞으로 나아가지 못하면 점프를 누른다
loomzero::Input HurtBot(const loomzero::World& world, float lastX, int /*tick*/) {
    loomzero::Input in;
    in.moveX = 1;
    in.jumpPressed = world.PlayerState().body.x <= lastX;
    in.jumpHeld = true;
    return in;
}

// shot 장면의 입력. 제자리에 서서 일반 샷은 누른 틱에만 누르고 다음 틱에 떼고, 차지샷은 오래 누르고 있다가 뗀다
loomzero::Input ShotBot(int tick) {
    loomzero::Input in;
    for (int at : kShotPressTicks) {
        in.shotPressed = in.shotPressed || tick == at;
    }
    in.shotPressed = in.shotPressed || tick == kChargeStart;
    in.shotHeld = in.shotPressed || (tick >= kChargeStart && tick < kChargeRelease);
    return in;
}

// slash 장면의 입력. 다가오는 잡몹을 땅 베기 2연타로 쓰러뜨리고, 베기가 끝나면 뛰어서 공중 베기를 한다
struct SlashBot {
    int firstSlash = -1;  // 땅 베기를 처음 누른 틱
    int jumpTick = -1;    // 뛴 틱
    int idleSince = -1;   // 벤 잡몹이 쓰러지고 베지 않게 된 틱
    size_t mobsAtSlash = 0;  // 땅 베기를 처음 누를 때의 잡몹 수

    loomzero::Input Next(const loomzero::World& world, int tick) {
        loomzero::Input in;
        in.jumpHeld = jumpTick >= 0;
        if (firstSlash < 0) {
            if (GapToMobAhead(world) <= kSlashTrigger) {
                firstSlash = tick;
                mobsAtSlash = world.Mobs().Size();
                in.attackPressed = true;
            }
            return in;
        }
        if (tick == firstSlash + kComboDelay) {
            in.attackPressed = true;
            return in;
        }
        if (jumpTick < 0) {
            const bool idle = world.Mobs().Size() < mobsAtSlash && !world.IsSwinging();
            if (!idle) {
                idleSince = -1;
            } else if (idleSince < 0) {
                idleSince = tick;
            } else if (tick >= idleSince + kJumpDelay) {
                jumpTick = tick;
                in.jumpPressed = true;
                in.jumpHeld = true;
            }
            return in;
        }
        in.attackPressed = tick == jumpTick + kAirSlashDelay;
        return in;
    }
};

// 이름이 name 인 방의 왼쪽 문 앞, 바닥 줄 위로 옮긴다. 방이 없으면 false
bool WarpToRoomEntry(loomzero::World& world, std::string_view name) {
    const auto& rooms = world.Rooms();
    for (size_t i = 0; i < rooms.size(); ++i) {
        const loomzero::Room& room = rooms[i];
        if (room.name != name) {
            continue;
        }
        // 몸통 왼쪽을 왼쪽 문 칸의 오른쪽 면에, 발을 바닥 줄 윗면에 둔다
        const float x = framework::CenterFromMinEdge(framework::TileOrigin(1, loomzero::kTileSize), loomzero::kTuning.playerWidth);
        const float floorTop = framework::TileOrigin(room.height - 1, loomzero::kTileSize);
        world.WarpTo(static_cast<int>(i), x, floorTop - loomzero::kTuning.playerHeight * 0.5f);
        return true;
    }
    return false;
}

}  // namespace

int main(int argc, char** argv) {
    const std::string_view scene = argc == 3 ? std::string_view(argv[1]) : std::string_view{};
    const bool slashScene = scene == "slash";
    const bool shotScene = scene == "shot";
    const bool hurtScene = scene == "hurt";
    if (argc < 2 || argc > 3 || (argc == 3 && !slashScene && !shotScene && !hurtScene)) {
        std::fprintf(stderr, "사용: loom_loomzero_capture [slash|shot|hurt] <출력.png>\n");
        return 2;
    }
    const char* outPath = argv[argc - 1];
    std::span<const int> captureTicks = kRunTicks;
    if (slashScene || hurtScene) {
        captureTicks = {};
    }
    if (shotScene) {
        captureTicks = kShotTicks;
    }
    loomzero::RenderOverlay overlay;
    overlay.hitBoxes = slashScene;
    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(FLAG_WINDOW_HIDDEN);
    InitWindow(loomzero::kVirtualWidth, loomzero::kVirtualHeight, "loom_loomzero_capture");
    framework::LoadDebugFont();  // 게임처럼 오류 띠를 한글 디버그 글꼴로 그린다

    loomzero::World world;
    std::string err;
    const std::filesystem::path dir = framework::DesktopAssetDir(LOOM_LOOMZERO_DIR);
    loomzero::SpriteSheet art;
    if (!world.LoadRoomDirectory(dir / "Rooms", err) || !world.LoadScripts(dir / "Scripts", err) ||
        !world.LoadSprites(dir / "Assets", err) || !art.Load(dir, world.Sprites(), err)) {
        std::fprintf(stderr, "리소스 로드 실패: %s\n", err.c_str());
        framework::UnloadDebugFont();
        CloseWindow();
        return 1;
    }
    if ((slashScene || shotScene) && !WarpToRoomEntry(world, kSlashRoom)) {
        std::fprintf(stderr, "%s 방이 없다\n", std::string(kSlashRoom).c_str());
        art.Unload();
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
        float lastX = -1.0f;
        std::vector<int> hurtCaptureTicks;  // hurt 장면: 처음 맞은 틱에 kHurtOffsets 를 더한 틱. 맞기 전에는 비어 있다
        SlashBot slashBot;
        int kills = 0;                      // slash 장면: 쓰러뜨린 잡몹 수
        bool airSlashDone = false;          // slash 장면: 공중 베기가 끝났는지
        std::string lastTag;                // slash 장면: 지난 틱의 플레이어 태그와 프레임
        int lastFrame = -1;
        bool sawShot = false;               // shot 장면: 일반 샷과 차지샷이 화면에 있었는지
        bool sawCharged = false;
        for (int tick = 1; !airSlashDone; ++tick) {
            const int limit = slashScene ? kSlashTickLimit
                                         : (hurtScene && hurtCaptureTicks.empty() ? kHurtTickLimit : captureTicks.back());
            if (tick > limit) {
                break;
            }
            loomzero::Input in;
            if (slashScene) {
                in = slashBot.Next(world, tick);
            } else if (shotScene) {
                in = ShotBot(tick);
            } else if (hurtScene) {
                in = HurtBot(world, lastX, tick);
            } else {
                in = RunRightBot(world, lastX, tick);
            }
            lastX = world.PlayerState().body.x;
            const int hpBefore = world.PlayerState().hp;
            const size_t explosionsBefore = world.Explosions().size();
            int flashBefore = 0;
            for (const loomzero::Mob& mob : world.Mobs()) {
                flashBefore += mob.flashTicks;
            }
            world.Step(in);
            if (hurtScene && hurtCaptureTicks.empty() && world.PlayerState().hp < hpBefore) {
                for (int offset : kHurtOffsets) {
                    hurtCaptureTicks.push_back(tick + offset);
                }
                captureTicks = hurtCaptureTicks;
            }
            bool capture = std::find(captureTicks.begin(), captureTicks.end(), tick) != captureTicks.end();
            const loomzero::Player& player = world.PlayerState();
            const std::string tag(player.anim.animator.Current());
            const int frame = player.anim.animator.ClipFrame();
            // 이번 틱에 잡몹이 맞았는지(번쩍임이 새로 켜졌거나 쓰러져 폭발이 생겼다)
            int flashAfter = 0;
            for (const loomzero::Mob& mob : world.Mobs()) {
                flashAfter += mob.flashTicks;
            }
            const bool killed = world.Explosions().size() > explosionsBefore;
            const bool hit = killed || flashAfter > flashBefore;
            for (const loomzero::Shot& shot : world.Shots()) {
                (shot.charged ? sawCharged : sawShot) = true;
            }
            if (slashScene) {
                kills += killed ? 1 : 0;
                const bool attacking = IsAttackTag(tag) && world.IsSwinging();
                capture = (attacking && (tag != lastTag || frame != lastFrame)) || hit;
                if (lastTag == "airslash" && !(tag == "airslash" && world.IsSwinging())) {
                    airSlashDone = true;
                    capture = true;
                }
                lastTag = world.IsSwinging() ? tag : std::string{};
                lastFrame = frame;
            }
            if (capture) {
                canvas.SetAberration(world.Aberration().Amplitude());
                canvas.Begin();
                loomzero::RenderWorld(world, art, overlay);
                canvas.End();
                canvas.BeginUi();
                loomzero::RenderUi(world, overlay);
                canvas.EndUi();
                canvas.ApplyPostFx();
                BeginTextureMode(screen);
                canvas.PresentTo(screen.texture.width, screen.texture.height, BLACK, true);
                EndTextureMode();
                // D 대시(대시 점프 포함), W 벽 미끄럼, X 베는 중, 문 전환 중이면 O 열림·S 스크롤·C 닫힘
                const char* motion = player.dashTicks > 0 || player.dashJump ? " D" : (player.wallSliding ? " W" : "");
                if (world.IsSwinging()) {
                    motion = " X";
                }
                switch (world.CurrentTransition().phase) {
                    case loomzero::TransitionPhase::Opening: motion = " O"; break;
                    case loomzero::TransitionPhase::Scrolling: motion = " S"; break;
                    case loomzero::TransitionPhase::Closing: motion = " C"; break;
                    case loomzero::TransitionPhase::None: break;
                }
                char label[64];
                loomzero::HitBox box;
                if (slashScene) {
                    // 베기 장면: 태그와 태그 안 프레임, 베기 상자가 켜졌으면 A, 잡몹이 맞았으면 H, 남은 잡몹 수
                    std::snprintf(label, sizeof(label), "t%d %s f%d%s%s mobs %zu", tick, tag.c_str(), frame,
                                  world.PlayerAttackBox(box) ? " A" : "", hit ? " H" : "", world.Mobs().Size());
                } else if (shotScene) {
                    // 샷 장면: 화면의 샷 수와 충전 단계
                    std::snprintf(label, sizeof(label), "t%d shots %zu charge %d", tick, world.Shots().size(), player.charge);
                } else if (hurtScene) {
                    // 피격 장면: 처음 맞은 틱부터 지난 틱, 체력, 피격 색수차 세기(캔버스 픽셀)
                    std::snprintf(label, sizeof(label), "t%d hit+%d hp %d ab %.1f", tick, tick - hurtCaptureTicks.front(), player.hp,
                                  world.Aberration().Amplitude());
                } else {
                    std::snprintf(label, sizeof(label), "t%d cam %d mobs %zu%s", tick, world.CameraX(), world.Mobs().Size(), motion);
                }
                sheet.Add(screen, label);
            }
        }
        if (shotScene && (!sawShot || !sawCharged)) {
            std::fprintf(stderr, "shot 장면: 일반 샷(%s)과 차지샷(%s)이 모두 나가지 않았다\n", sawShot ? "나감" : "안 나감",
                         sawCharged ? "나감" : "안 나감");
            code = 1;
        }
        if (hurtScene && hurtCaptureTicks.empty()) {
            std::fprintf(stderr, "hurt 장면: %d 틱 안에 맞지 않았다\n", kHurtTickLimit);
            code = 1;
        }
        if (slashScene && (kills == 0 || !airSlashDone)) {
            std::fprintf(stderr, "slash 장면: %d 틱 안에 잡몹을 쓰러뜨리고(%d) 공중 베기를 끝내지(%s) 못했다\n", kSlashTickLimit, kills,
                         airSlashDone ? "끝냄" : "못 끝냄");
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
