// LoomZero 캡처 도구의 방·카메라 장면: climb(벽점프 오르내리기), pit(구덩이), spike(가시), checkpoint(체크포인트), zoom(연출 카메라), outdoor(원경),
// camera(선행 오프셋·고정 구역)
#include "CaptureCommon.h"

namespace capture {
namespace {

// climb·pit 장면: 전환 스크롤은 kScrollCaptureEvery 틱마다, climb 은 그 밖에 카메라 y 가 지난 장면보다 kClimbCaptureStep 픽셀 이상 움직이면 찍는다.
// 오르고 내릴 때 카메라 y 가 각각 화면 높이의 절반 이상 움직여야 한다. 바닥에 내려선 뒤 kClimbSettleTicks 틱에 끝낸다
constexpr std::string_view kClimbFromRoom = "Stage2";
constexpr int kClimbCaptureStep = 40;
constexpr int kClimbSettleTicks = 20;
constexpr int kClimbTickLimit = 1500;
// pit 장면: Shaft 오른쪽 문에서 Stage3 로 들어가 구덩이에 떨어진다. 떨어지는 동안 kPitFallEvery 틱마다, 쓰러진 틱에서 kPitDeathOffsets 뒤,
// 다시 시작한 틱에서 kPitRespawnOffsets 뒤를 찍는다
constexpr std::string_view kPitRoom = "Stage3";
constexpr int kPitFallEvery = 4;
constexpr std::array<int, 3> kPitDeathOffsets{0, 6, 12};
constexpr std::array<int, 2> kPitRespawnOffsets{0, 10};
constexpr int kPitTickLimit = 900;

// spike 장면: 고정한 작은 방의 바닥 줄에 가시 띠가 있고 천장 가시 띠와 오른쪽 벽 가시 띠가 따로 있다. 플레이어는 오른쪽으로 달리다 몸통 오른쪽 끝이
// kSpikeJumpGap 안으로 바닥 가시에 다가오면 뛰어 가시 위로 내려앉아 쓰러진다. 첫 틱, 뛴 kSpikeAirAfter 틱 뒤, 쓰러진 틱의 kSpikeDeathOffsets 뒤,
// 다시 시작한 틱의 kSpikeRespawnAfter 뒤를 찍는다. 체력이 가득한 채 방 안(구덩이가 아니라 가시)에서 쓰러지고 다시 시작하지 않으면 실패다
constexpr std::string_view kSpikeRoomText =
    "####################\n"
    "#.*..^^^^^^^^....*.#\n"
    "#..................#\n"
    "#.................^#\n"
    "#.................^#\n"
    "#.................^#\n"
    "#.................^#\n"
    "#..................#\n"
    "#.P................#\n"
    "########^^^^^^^#####\n";
constexpr float kSpikeStartX = 8.0f * 16.0f;
constexpr float kSpikeJumpGap = 24.0f;
constexpr int kSpikeAirAfter = 14;
constexpr std::array<int, 3> kSpikeDeathOffsets{0, 6, 14};
constexpr int kSpikeRespawnAfter = 10;
constexpr int kSpikeTickLimit = 600;

// checkpoint 장면: 시작 방 Stage1 에서 무적으로 오른쪽으로 달려(RunRightBot) 첫 체크포인트를 밟는다. 등이 화면 안쪽 kCheckpointViewMargin 픽셀 안에
// 처음 든 틱(꺼진 등), 밟은 틱(판정 테두리와 함께)과 그 kCheckpointLitAfter 틱 뒤(켜진 등)를 찍는다. 밟은 kCheckpointArmAfter 틱 뒤 무적을 끄고
// 체력을 1 로 줄여 베지 않고 달리다 앞의 잡몹에게 맞아 쓰러지고, 체크포인트 자리에서 다시 시작한다. 쓰러진 틱의 kCheckpointDeathOffsets 뒤,
// 다시 시작한 틱의 kCheckpointRespawnOffsets 뒤를 찍는다. 체크포인트 자리에서 켜진 채 재도전 횟수 1 로 다시 시작하지 않으면 실패다
constexpr std::string_view kCheckpointRoom = "Stage1";
constexpr int kCheckpointViewMargin = 40;
constexpr int kCheckpointLitAfter = 10;
constexpr int kCheckpointArmAfter = 20;
constexpr std::array<int, 2> kCheckpointDeathOffsets{0, 8};
constexpr std::array<int, 2> kCheckpointRespawnOffsets{0, 10};
constexpr int kCheckpointTickLimit = 1500;

// zoom 장면: 첫 틱에 kZoomIntroFrom 배율에서 kZoomIntroTicks 틱 동안 1 로 들어오고, kZoomRunTick 부터 오른쪽으로 달린다.
// kZoomFocusTick 에 첫 잡몹(없으면 플레이어)으로 kZoomFocusTicks 틱 동안 kZoomFocusZoom 배 당기고, kZoomReturnTick 에 같은 틱 수로 되돌아온다.
// kZoomWideTick 에 kZoomWide 배로 바로 줄였다가 다음 틱에 1 로 되돌린다. kZoomTicks 의 화면을 찍는다
constexpr float kZoomIntroFrom = 0.5f;
constexpr int kZoomIntroTicks = 90;
constexpr int kZoomRunTick = 100;
constexpr int kZoomFocusTick = 130;
constexpr float kZoomFocusZoom = 2.0f;
constexpr int kZoomFocusTicks = 30;
constexpr int kZoomReturnTick = 190;
constexpr int kZoomWideTick = 240;
constexpr float kZoomWide = 0.3f;
constexpr std::array<int, 12> kZoomTicks{1, 30, 60, 91, 131, 145, 161, 191, 205, 221, 240, 241};
// outdoor 장면: 첫 틱에 kOutdoorIntroFrom 배율에서 kOutdoorIntroTicks 틱 동안 1 로 들어오고 kOutdoorRunTick 부터 오른쪽으로 달린다.
// kOutdoorWideTick 에 kOutdoorWideTicks 틱 동안 kOutdoorWide 배로 줄이고 kOutdoorBackTick 에 같은 틱 수로 1 로 되돌린다. kOutdoorTicks 의 화면을 찍는다
constexpr std::string_view kOutdoorRoom = "Outdoor";
constexpr float kOutdoorIntroFrom = 0.5f;
constexpr int kOutdoorIntroTicks = 60;
constexpr int kOutdoorRunTick = 70;
constexpr int kOutdoorWideTick = 300;
constexpr int kOutdoorWideTicks = 30;
constexpr float kOutdoorWide = 0.6f;
constexpr int kOutdoorBackTick = 360;
constexpr std::array<int, 12> kOutdoorTicks{1, 30, 61, 100, 130, 160, 190, 220, 260, 331, 360, 400};

// spike 장면의 입력. 쓰러질 때까지 오른쪽으로 달리고, 바닥 가시에 가까워지면 한 번 뛴다. 쓰러진 뒤에는 서 있는다.
// jumpTick 은 뛴 틱을 받아 적는다
loomzero::Input SpikeBot(const loomzero::World& world, int tick, bool dead, int& jumpTick) {
    loomzero::Input in;
    in.moveX = dead ? 0 : 1;
    const loomzero::Body& p = world.PlayerState().body;
    if (!dead && jumpTick < 0 && loomzero::Right(p) >= kSpikeStartX - kSpikeJumpGap) {
        jumpTick = tick;
        in.jumpPressed = true;
    }
    in.jumpHeld = !dead && jumpTick >= 0 && tick < jumpTick + 20;
    return in;
}

// climb 장면의 입력. 오른쪽으로 달려 문을 지나 kClimbRoom 에 들어가고, 오른쪽 벽에 막히면 점프를 눌러 벽점프로 오른다.
// 방 위쪽 절반에 서면(턱) 왼쪽으로 걸어 턱에서 떨어지고, 공중에서는 손을 떼 벽에 붙지 않고 바닥까지 떨어진다
struct ClimbBot {
    enum class Phase { Enter, Climb, Descend, Settle };
    Phase phase = Phase::Enter;
    float lastX = -1.0f;
    int settledAt = -1;  // 바닥에 내려선 틱

    loomzero::Input Next(const loomzero::World& world, int tick) {
        const loomzero::Body& body = world.PlayerState().body;
        const bool upperHalf = loomzero::Bottom(body) < world.CurrentRoom().PixelHeight() * 0.5f;
        const bool inRoom = world.CurrentTransition().phase == loomzero::TransitionPhase::None && world.CurrentRoom().name == kClimbRoom;
        if (phase == Phase::Enter && inRoom) {
            phase = Phase::Climb;
            lastX = body.x - 1.0f;  // 들어오자마자 막힌 것으로 보지 않는다
        } else if (phase == Phase::Climb && body.grounded && upperHalf) {
            phase = Phase::Descend;
        } else if (phase == Phase::Descend && body.grounded && !upperHalf) {
            phase = Phase::Settle;
            settledAt = tick;
        }
        loomzero::Input in;
        switch (phase) {
            case Phase::Enter: in.moveX = 1; break;
            case Phase::Climb:
                in.moveX = 1;
                in.jumpPressed = body.x <= lastX;
                in.jumpHeld = true;
                break;
            case Phase::Descend: in.moveX = body.grounded ? -1 : 0; break;
            case Phase::Settle: break;
        }
        lastX = body.x;
        return in;
    }
};

// zoom 장면의 연출 카메라 명령. 그 틱의 Step 전에 건다
void ZoomDirector(loomzero::World& world, int tick) {
    if (tick == 1) {
        world.ZoomCamera(kZoomIntroFrom, 0);
        world.ZoomCamera(1.0f, kZoomIntroTicks);
    } else if (tick == kZoomFocusTick) {
        const loomzero::Body* target = &world.PlayerState().body;
        if (auto it = world.Mobs().begin(); it != world.Mobs().end()) {
            target = &(*it).body;
        }
        world.FocusCamera(target->x, target->y, kZoomFocusTicks);
        world.ZoomCamera(kZoomFocusZoom, kZoomFocusTicks);
    } else if (tick == kZoomReturnTick) {
        world.FollowCamera(kZoomFocusTicks);
        world.ZoomCamera(1.0f, kZoomFocusTicks);
    } else if (tick == kZoomWideTick) {
        world.ZoomCamera(kZoomWide, 0);
    } else if (tick == kZoomWideTick + 1) {
        world.ZoomCamera(1.0f, 0);
    }
}

// outdoor 장면의 연출 카메라 명령. 그 틱의 Step 전에 건다
void OutdoorDirector(loomzero::World& world, int tick) {
    if (tick == 1) {
        world.ZoomCamera(kOutdoorIntroFrom, 0);
        world.ZoomCamera(1.0f, kOutdoorIntroTicks);
    } else if (tick == kOutdoorWideTick) {
        world.ZoomCamera(kOutdoorWide, kOutdoorWideTicks);
    } else if (tick == kOutdoorBackTick) {
        world.ZoomCamera(1.0f, kOutdoorWideTicks);
    }
}

// 줌·야외 장면의 화면 라벨. 그리기 카메라 배율과 왼쪽 위, 로직 카메라
void CameraLabel(const TickView& v, char* out, std::size_t size) {
    loomzero::World& world = v.world;
    const int tick = v.tick;
    // 줌·야외 장면: 그리기 카메라 배율과 왼쪽 위, 로직 카메라
    const loomzero::RenderCamera cam = world.ViewCamera();
    std::snprintf(out, size, "t%d zoom %.2f view %.0f,%.0f cam %d,%d", tick, cam.zoom, cam.x, cam.y,
                  world.CameraX(), world.CameraY());
}

class ClimbScene final : public Scene {
public:
    int TickLimit() const override { return kClimbTickLimit; }
    bool Setup(loomzero::World& world) override {
        // Stage2 오른쪽 문 앞에서 시작해 오른쪽으로 달려 Shaft 로 넘어간다
        if (!WarpToDoor(world, kClimbFromRoom, 1)) {
            std::fprintf(stderr, "%s 방이나 그 문이 없다\n", std::string(kClimbFromRoom).c_str());
            return false;
        }
        return true;
    }
    loomzero::Input Bot(loomzero::World& world, int tick, float /*lastX*/) override { return climbBot.Next(world, tick); }
    void AfterStep(const TickView& v, TickResult& r) override {
        loomzero::World& world = v.world;
        const int tick = v.tick;
        const bool scrollShot = v.scrollShot;
        bool& capture = r.capture;
        bool& sceneDone = r.sceneDone;
                const bool justEntered = !climbing && climbBot.phase == ClimbBot::Phase::Climb;
                if (justEntered) {
                    climbing = true;
                    startCameraY = minCameraY = world.CameraY();
                }
                if (climbing && climbBot.phase == ClimbBot::Phase::Climb) {
                    minCameraY = std::min(minCameraY, world.CameraY());
                }
                const bool moved = climbing && std::abs(world.CameraY() - lastShotCameraY) >= kClimbCaptureStep;
                const bool settled = climbBot.phase == ClimbBot::Phase::Settle && tick >= climbBot.settledAt + kClimbSettleTicks;
                // 턱에 올라선 틱
                const bool onLedge = climbBot.phase == ClimbBot::Phase::Descend && lastClimbPhase == ClimbBot::Phase::Climb;
                lastClimbPhase = climbBot.phase;
                capture = tick == 1 || scrollShot || onLedge || moved || settled;
                sceneDone = settled;
                lastShotCameraY = capture ? world.CameraY() : lastShotCameraY;
    }
    void Label(const TickView& v, char* out, std::size_t size) const override {
        loomzero::World& world = v.world;
        const int tick = v.tick;
        const loomzero::Player& player = v.player;
        const char* motion = v.motion;
        // 오르기 장면: 카메라 x, y 와 몸통 발 높이
        std::snprintf(out, size, "t%d cam %d,%d foot %d%s", tick, world.CameraX(), world.CameraY(),
                      static_cast<int>(loomzero::Bottom(player.body)), motion);
    }
    bool Check(loomzero::World& world, bool sceneDone) override {
        bool ok = true;
        // 오르면서 카메라가 화면 높이 절반 이상 올라가고, 내려와서 다시 그만큼 내려가야 한다
        const int rise = startCameraY - minCameraY;
        const int fall = world.CameraY() - minCameraY;
        if (!sceneDone || world.CurrentRoom().name != kClimbRoom || rise * 2 < loomzero::kViewHeight ||
            fall * 2 < loomzero::kViewHeight) {
            std::fprintf(stderr, "climb 장면: %s 에서 오르고 내려오지 못했다(끝남 %s, 카메라 오름 %d, 내림 %d)\n",
                         std::string(kClimbRoom).c_str(), sceneDone ? "예" : "아니오", rise, fall);
            ok = false;
        }
        return ok;
    }

private:
    ClimbBot climbBot;
    int startCameraY = 0;      // Shaft 에 들어와 오르기 시작할 때의 카메라 y
    int minCameraY = 0;        // 오르는 동안 가장 위의 카메라 y
    int lastShotCameraY = 0;   // 지난 장면의 카메라 y
    bool climbing = false;
    ClimbBot::Phase lastClimbPhase = ClimbBot::Phase::Enter;
};

class PitScene final : public Scene {
public:
    int TickLimit() const override { return kPitTickLimit; }
    bool Setup(loomzero::World& world) override {
        // Shaft 오른쪽 문 앞(위쪽 턱)에서 시작해 오른쪽으로 달려 Stage3 로 넘어간다
        if (!WarpToDoor(world, kClimbRoom, 1)) {
            std::fprintf(stderr, "%s 방이나 그 문이 없다\n", std::string(kClimbRoom).c_str());
            return false;
        }
        return true;
    }
    loomzero::Input Bot(loomzero::World& /*world*/, int /*tick*/, float /*lastX*/) override {
        // 구덩이에 떨어져 쓰러질 때까지 오른쪽으로 달리고, 다시 시작한 뒤에는 서 있는다
        loomzero::Input in;
        in.moveX = pitDeathTick < 0 ? 1 : 0;
        return in;
    }
    void AfterStep(const TickView& v, TickResult& r) override {
        loomzero::World& world = v.world;
        const int tick = v.tick;
        const int hpBefore = v.hpBefore;
        const bool deadBefore = v.deadBefore;
        const loomzero::Player& player = v.player;
        const bool scrollShot = v.scrollShot;
        bool& capture = r.capture;
        bool& sceneDone = r.sceneDone;
                const bool dead = player.deadTicks > 0;
                if (dead && !deadBefore) {
                    pitDeathTick = tick;
                    pitDeathAtFullHp = hpBefore == loomzero::kTuning.playerMaxHp;
                }
                if (!dead && deadBefore) {
                    pitRespawnTick = tick;
                }
                const bool falling = !dead && pitDeathTick < 0 && world.CurrentRoom().name == kPitRoom &&
                                     loomzero::Bottom(player.body) > world.CurrentRoom().PixelHeight() - loomzero::kTileSize &&
                                     tick % kPitFallEvery == 0;
                bool marked = false;
                for (int offset : kPitDeathOffsets) {
                    marked = marked || (pitDeathTick >= 0 && tick == pitDeathTick + offset);
                }
                for (int offset : kPitRespawnOffsets) {
                    marked = marked || (pitRespawnTick >= 0 && tick == pitRespawnTick + offset);
                }
                capture = tick == 1 || scrollShot || falling || marked;
                sceneDone = pitRespawnTick >= 0 && tick >= pitRespawnTick + kPitRespawnOffsets.back();
    }
    void Label(const TickView& v, char* out, std::size_t size) const override {
        loomzero::World& world = v.world;
        const int tick = v.tick;
        const loomzero::Player& player = v.player;
        const char* motion = v.motion;
        // 구덩이 장면: 카메라 x, y, 발 높이, 체력. 쓰러져 있으면 다시 시작까지 남은 틱
        if (player.deadTicks > 0) {
            std::snprintf(out, size, "t%d cam %d,%d dead %d", tick, world.CameraX(), world.CameraY(),
                          player.deadTicks);
        } else {
            std::snprintf(out, size, "t%d cam %d,%d foot %d hp %d%s", tick, world.CameraX(), world.CameraY(),
                          static_cast<int>(loomzero::Bottom(player.body)), player.hp, motion);
        }
    }
    bool Check(loomzero::World& world, bool /*sceneDone*/) override {
        bool ok = true;
        const loomzero::Player& player = world.PlayerState();
        if (pitDeathTick < 0 || !pitDeathAtFullHp || pitRespawnTick < 0 || world.CurrentRoom().name != kPitRoom ||
            player.hp != loomzero::kTuning.playerMaxHp) {
            std::fprintf(stderr, "pit 장면: %s 구덩이에 떨어져 쓰러지고 방 입구에서 다시 시작하지 못했다(쓰러짐 %d, 다시 시작 %d)\n",
                         std::string(kPitRoom).c_str(), pitDeathTick, pitRespawnTick);
            ok = false;
        }
        return ok;
    }

private:
    int pitDeathTick = -1;          // 쓰러진 틱
    int pitRespawnTick = -1;        // 다시 시작한 틱
    bool pitDeathAtFullHp = false;  // 체력이 가득한 채 쓰러졌는지(체력이 아니라 구덩이로 쓰러졌는지)
};

class SpikeScene final : public Scene {
public:
    int TickLimit() const override { return kSpikeTickLimit; }
    std::string_view FixedRoomName() const override { return "Spike"; }
    std::string_view FixedRoomText() const override { return kSpikeRoomText; }
    loomzero::Input Bot(loomzero::World& world, int tick, float /*lastX*/) override {
        return SpikeBot(world, tick, spikeDeathTick >= 0, spikeJumpTick);
    }
    void AfterStep(const TickView& v, TickResult& r) override {
        loomzero::World& world = v.world;
        const int tick = v.tick;
        const int hpBefore = v.hpBefore;
        const bool deadBefore = v.deadBefore;
        const loomzero::Player& player = v.player;
        bool& capture = r.capture;
        bool& sceneDone = r.sceneDone;
                const bool dead = player.deadTicks > 0;
                if (dead && !deadBefore) {
                    spikeDeathTick = tick;
                    spikeDeathOnSpike = hpBefore == loomzero::kTuning.playerMaxHp &&
                                        loomzero::Top(player.body) < world.CurrentRoom().PixelHeight();
                }
                if (!dead && deadBefore) {
                    spikeRespawnTick = tick;
                }
                auto at = [tick](int from, int after) { return from >= 0 && tick == from + after; };
                bool marked = false;
                for (int offset : kSpikeDeathOffsets) {
                    marked = marked || at(spikeDeathTick, offset);
                }
                capture = tick == 1 || at(spikeJumpTick, kSpikeAirAfter) || marked || at(spikeRespawnTick, kSpikeRespawnAfter);
                sceneDone = spikeRespawnTick >= 0 && tick >= spikeRespawnTick + kSpikeRespawnAfter;
    }
    void Label(const TickView& v, char* out, std::size_t size) const override {
        const int tick = v.tick;
        const loomzero::Player& player = v.player;
        const char* motion = v.motion;
        // 가시 장면: 체력. 쓰러져 있으면 다시 시작까지 남은 틱
        if (player.deadTicks > 0) {
            std::snprintf(out, size, "t%d hp %d dead %d", tick, player.hp, player.deadTicks);
        } else {
            std::snprintf(out, size, "t%d hp %d x %d%s", tick, player.hp, static_cast<int>(player.body.x), motion);
        }
    }
    bool Check(loomzero::World& world, bool /*sceneDone*/) override {
        bool ok = true;
        if ((spikeDeathTick < 0 || !spikeDeathOnSpike || spikeRespawnTick < 0 ||
                           world.PlayerState().hp != loomzero::kTuning.playerMaxHp)) {
            std::fprintf(stderr, "spike 장면: 가시에 닿아 쓰러지고(쓰러짐 %d, 방 안·체력 가득 %s) 다시 시작하지(%d) 못했다\n", spikeDeathTick,
                         spikeDeathOnSpike ? "예" : "아니오", spikeRespawnTick);
            ok = false;
        }
        return ok;
    }

private:
    int spikeJumpTick = -1;      // 뛴 틱
    int spikeDeathTick = -1;     // 쓰러진 틱
    int spikeRespawnTick = -1;   // 다시 시작한 틱
    bool spikeDeathOnSpike = false;  // 체력이 가득하고 방 안에서(구덩이가 아니라) 쓰러졌는지
};

class CheckpointScene final : public Scene {
public:
    int TickLimit() const override { return kCheckpointTickLimit; }
    bool Setup(loomzero::World& world) override {
        if (world.CurrentRoom().name != kCheckpointRoom || world.CurrentRoom().checkpoints.empty()) {
            std::fprintf(stderr, "checkpoint 장면: 시작 방이 %s 가 아니거나 체크포인트가 없다\n", std::string(kCheckpointRoom).c_str());
            return false;
        }
        room = world.CurrentRoomIndex();
        world.MutablePractice().godMode = true;
        return true;
    }
    loomzero::Input Bot(loomzero::World& world, int tick, float lastX) override {
        if (!armed) {
            return RunRightBot(world, lastX, tick);
        }
        // 무적을 끈 뒤에는 베지 않고 달린다(막히면 점프). 쓰러진 뒤와 다시 시작한 뒤에는 서 있는다
        loomzero::Input in;
        if (deathTick < 0) {
            in.moveX = 1;
            in.jumpPressed = world.PlayerState().body.x <= lastX;
            in.jumpHeld = true;
        }
        return in;
    }
    void BeforeStep(loomzero::World& world, int tick) override {
        if (!armed && litTick >= 0 && tick == litTick + kCheckpointArmAfter) {
            armed = true;
            world.MutablePractice().godMode = false;
            world.SetPlayerHp(1);
        }
    }
    void AfterStep(const TickView& v, TickResult& r) override {
        loomzero::World& world = v.world;
        const int tick = v.tick;
        const loomzero::Player& player = v.player;
        const loomzero::Checkpoint& cp = world.Rooms()[static_cast<size_t>(room)].checkpoints.front();
        const bool lit = world.CheckpointActive(room, 0);
        const int lampX = static_cast<int>(cp.SpotX()) - world.CameraX();
        if (!lit && seenTick < 0 && world.CurrentRoomIndex() == room && lampX >= kCheckpointViewMargin &&
            lampX <= loomzero::kVirtualWidth - kCheckpointViewMargin) {
            seenTick = tick;
        }
        if (lit && litTick < 0) {
            litTick = tick;
            r.showBoxes = true;
        }
        const bool dead = player.deadTicks > 0;
        if (dead && !v.deadBefore && deathTick < 0) {
            deathTick = tick;
            deathByHp = armed && v.hpBefore > 0 && loomzero::Top(player.body) < world.CurrentRoom().PixelHeight();
        }
        if (!dead && v.deadBefore && respawnTick < 0) {
            respawnTick = tick;
            respawnAtSpot = world.CurrentRoomIndex() == room && std::fabs(player.body.x - cp.SpotX()) < 0.01f &&
                            std::fabs(loomzero::Bottom(player.body) - cp.SpotFeetY()) < 0.01f;
        }
        auto at = [tick](int from, int after) { return from >= 0 && tick == from + after; };
        bool marked = false;
        for (int offset : kCheckpointDeathOffsets) {
            marked = marked || at(deathTick, offset);
        }
        for (int offset : kCheckpointRespawnOffsets) {
            marked = marked || at(respawnTick, offset);
        }
        r.capture = tick == 1 || tick == seenTick || at(litTick, 0) || at(litTick, kCheckpointLitAfter) || marked;
        r.sceneDone = respawnTick >= 0 && tick >= respawnTick + kCheckpointRespawnOffsets.back();
    }
    void Label(const TickView& v, char* out, std::size_t size) const override {
        const loomzero::World& world = v.world;
        const loomzero::Player& player = v.player;
        // 체크포인트 장면: 체크포인트 켜짐, 재도전 횟수, 체력. 쓰러져 있으면 다시 시작까지 남은 틱
        const char* lamp = world.CheckpointActive(room, 0) ? "on" : "off";
        if (player.deadTicks > 0) {
            std::snprintf(out, size, "t%d cp %s retry %d dead %d", v.tick, lamp, world.RetryCount(), player.deadTicks);
        } else {
            std::snprintf(out, size, "t%d cp %s retry %d hp %d%s", v.tick, lamp, world.RetryCount(), player.hp, v.motion);
        }
    }
    bool Check(loomzero::World& world, bool sceneDone) override {
        if (seenTick < 0 || litTick < 0 || deathTick < 0 || !deathByHp || respawnTick < 0 || !respawnAtSpot ||
            !world.CheckpointActive(room, 0) || world.RetryCount() != 1 || !sceneDone) {
            std::fprintf(stderr,
                         "checkpoint 장면: 꺼진 등을 보고(%d) 체크포인트를 밟아(%d) 잡몹에게 쓰러진 뒤(%d, 무적을 끈 뒤 방 안 %s) 체크포인트 자리에서(%s) "
                         "켜진 채(%s) 다시 시작하지(%d) 못했거나 재도전 횟수(%d)가 1 이 아니다\n",
                         seenTick, litTick, deathTick, deathByHp ? "예" : "아니오", respawnAtSpot ? "예" : "아니오",
                         world.CheckpointActive(room, 0) ? "예" : "아니오", respawnTick, world.RetryCount());
            return false;
        }
        return true;
    }

private:
    int room = 0;
    bool armed = false;          // 무적을 끄고 체력을 1 로 줄였는지
    int seenTick = -1;           // 꺼진 등이 처음 화면 안쪽에 든 틱
    int litTick = -1;            // 체크포인트를 밟은 틱
    int deathTick = -1;          // 쓰러진 틱
    int respawnTick = -1;        // 다시 시작한 틱
    bool deathByHp = false;      // 무적을 끈 뒤 방 안에서(구덩이가 아니라) 쓰러졌는지
    bool respawnAtSpot = false;  // 다시 시작한 틱에 체크포인트 자리(아래 가운데)에 섰는지
};

class ZoomScene final : public Scene {
public:
    std::span<const int> CaptureTicks() const override { return kZoomTicks; }
    bool LogicFrame() const override { return true; }
    loomzero::Input Bot(loomzero::World& world, int tick, float lastX) override {
        return tick >= kZoomRunTick ? RunRightBot(world, lastX, tick) : loomzero::Input{};
    }
    void BeforeStep(loomzero::World& world, int tick) override { ZoomDirector(world, tick); }
    void AfterStep(const TickView& v, TickResult& /*r*/) override {
        loomzero::World& world = v.world;
        const int tick = v.tick;
                const loomzero::RenderCamera cam = world.ViewCamera();
                const bool onLogic = cam.zoom == 1.0f && cam.x == static_cast<float>(world.CameraX()) &&
                                     cam.y == static_cast<float>(world.CameraY());
                zoomIntroSeen = zoomIntroSeen || (tick < kZoomIntroTicks && cam.zoom < 1.0f);
                zoomIntroLanded = zoomIntroLanded || (tick > kZoomIntroTicks && tick < kZoomFocusTick && onLogic);
                zoomFocusReached = zoomFocusReached || (tick > kZoomFocusTick + kZoomFocusTicks && tick < kZoomReturnTick &&
                                                        cam.zoom == kZoomFocusZoom);
                zoomReturned = zoomReturned || (tick > kZoomReturnTick + kZoomFocusTicks && tick < kZoomWideTick && onLogic);
    }
    void Label(const TickView& v, char* out, std::size_t size) const override { CameraLabel(v, out, size); }
    bool Check(loomzero::World& /*world*/, bool /*sceneDone*/) override {
        bool ok = true;
        if ((!zoomIntroSeen || !zoomIntroLanded || !zoomFocusReached || !zoomReturned)) {
            std::fprintf(stderr, "zoom 장면: 줌 아웃(%s) 뒤 원래 화면(%s), 당기기(%s), 되돌아오기(%s)가 나오지 않았다\n", zoomIntroSeen ? "예" : "아니오",
                         zoomIntroLanded ? "예" : "아니오", zoomFocusReached ? "예" : "아니오", zoomReturned ? "예" : "아니오");
            ok = false;
        }
        return ok;
    }

private:
    bool zoomIntroSeen = false;     // 들어오는 동안 배율이 1 보다 작았는지
    bool zoomIntroLanded = false;   // 들어온 뒤 그리기 카메라가 로직 카메라와 같았는지
    bool zoomFocusReached = false;  // 당긴 배율에 닿았는지
    bool zoomReturned = false;      // 되돌아온 뒤 그리기 카메라가 로직 카메라와 같았는지
};

class OutdoorScene final : public Scene {
public:
    bool Setup(loomzero::World& world) override {
        const int outdoorIndex = world.FindRoomIndex(kOutdoorRoom);
        if (outdoorIndex >= 0) {
            world.WarpToRoom(outdoorIndex);
        }
        if (outdoorIndex < 0 || world.CurrentRoomIndex() != outdoorIndex || world.CurrentRoom().backdrop.empty()) {
            std::fprintf(stderr, "outdoor 장면: 원경이 있는 %s 방으로 워프하지 못했다\n", std::string(kOutdoorRoom).c_str());
            return false;
        }
        outdoorStartCameraY = world.CameraY();
        return true;
    }
    std::span<const int> CaptureTicks() const override { return kOutdoorTicks; }
    loomzero::Input Bot(loomzero::World& world, int tick, float lastX) override {
        return tick >= kOutdoorRunTick ? RunRightBot(world, lastX, tick) : loomzero::Input{};
    }
    void BeforeStep(loomzero::World& world, int tick) override { OutdoorDirector(world, tick); }
    void AfterStep(const TickView& v, TickResult& /*r*/) override {
        loomzero::World& world = v.world;
        const int tick = v.tick;
                const loomzero::RenderCamera cam = world.ViewCamera();
                const bool onLogic = cam.zoom == 1.0f && cam.x == static_cast<float>(world.CameraX()) &&
                                     cam.y == static_cast<float>(world.CameraY());
                outdoorRose = outdoorRose || world.CameraY() < outdoorStartCameraY;
                outdoorWideReached = outdoorWideReached || (tick < kOutdoorBackTick && cam.zoom == kOutdoorWide);
                outdoorReturned = outdoorReturned || (tick > kOutdoorBackTick + kOutdoorWideTicks && onLogic);
    }
    void Label(const TickView& v, char* out, std::size_t size) const override { CameraLabel(v, out, size); }
    bool Check(loomzero::World& /*world*/, bool /*sceneDone*/) override {
        bool ok = true;
        if ((!outdoorRose || !outdoorWideReached || !outdoorReturned)) {
            std::fprintf(stderr, "outdoor 장면: 언덕에서 카메라 오르기(%s), 줄이기(%s), 되돌아오기(%s)가 나오지 않았다\n", outdoorRose ? "예" : "아니오",
                         outdoorWideReached ? "예" : "아니오", outdoorReturned ? "예" : "아니오");
            ok = false;
        }
        return ok;
    }

private:
    int outdoorStartCameraY = 0;      // 방에 들어선 직후의 로직 카메라 y
    bool outdoorRose = false;         // 달리는 동안 로직 카메라가 처음보다 위로 올라갔는지(언덕)
    bool outdoorWideReached = false;  // 줄인 배율에 닿았는지
    bool outdoorReturned = false;     // 되돌아온 뒤 그리기 카메라가 로직 카메라와 같았는지
};

// camera 장면: 로직 카메라의 선행 오프셋과 고정 구역을 로직 화면 테두리(고정 구역 사각형 포함)와 함께 시험한다. 시작 방(godMode)에서 서 있다가
// kCameraRunRightTicks 틱 오른쪽으로 달리고(카메라가 앞서 간다), 선행 방향을 바꾸지 않을 만큼 톡 쳐서 뒤돌아 쏜 뒤(오프셋 그대로), 왼쪽으로 이어
// 달려 오프셋이 반대쪽으로 넘어가는 동안과 그 뒤를 찍는다. 그다음 kCameraArenaRoom 으로 워프해 복도에서 아레나로 걸어 들어가 고정 구역에 섞여
// 고정되는 동안과 그 뒤, 아레나 안에서 좌우로 달려도 화면이 그대로인 모습을 찍는다
constexpr std::string_view kCameraArenaRoom = "Arena";
constexpr int kCameraStandTicks = 10;
constexpr int kCameraRunRightTicks = 60;
constexpr int kCameraShotWatchTicks = 8;      // 뒤돌아 쏜 뒤 서서 보는 틱
constexpr int kCameraLeftSettleTicks = 15;    // 오프셋이 반대쪽에 닿은 뒤 더 달리는 틱
constexpr int kCameraCorridorEvery = 90;      // 복도를 걷는 동안 찍는 간격(틱)
constexpr std::array<int, 3> kCameraArenaRuns{60, -60, 30};  // 섞기가 끝난 뒤 아레나 안에서 달리는 틱(부호가 방향)
constexpr int kCameraTickLimit = 1200;

class CameraScene final : public Scene {
public:
    int TickLimit() const override { return kCameraTickLimit; }
    bool LogicFrame() const override { return true; }
    bool Setup(loomzero::World& world) override {
        // 잡몹에 밀리면 선행 방향을 바꾸지 않으므로 맞지 않게 한다. 장면은 튜닝을 읽기 전에 만들어지므로 첫 오프셋은 여기서 잰다
        world.MutablePractice().godMode = true;
        lastLead = world.CameraLead();
        return true;
    }
    loomzero::Input Bot(loomzero::World& world, int tick, float lastX) override {
        const loomzero::Body& body = world.PlayerState().body;
        loomzero::Input in;
        const int elapsed = tick - phaseTick;
        switch (phase) {
            case Phase::Stand: break;
            case Phase::RunRight: in.moveX = 1; break;
            case Phase::Tap: in.moveX = -1; break;
            case Phase::Shoot:
                in.shotPressed = elapsed == 0;
                in.shotHeld = elapsed == 0;
                break;
            case Phase::RunLeft: in.moveX = -1; break;
            case Phase::Warp: break;
            case Phase::Corridor: in.moveX = 1; break;
            case Phase::Arena: in.moveX = kCameraArenaRuns[static_cast<size_t>(arenaRun)] > 0 ? 1 : -1; break;
            case Phase::Done: break;
        }
        // 막히면 뛰어넘는다
        if (in.moveX != 0 && body.grounded && std::fabs(body.x - lastX) < 0.01f && elapsed > 1) {
            in.jumpPressed = true;
        }
        in.jumpHeld = in.jumpPressed || !body.grounded;
        return in;
    }
    void BeforeStep(loomzero::World& world, int /*tick*/) override {
        if (phase == Phase::Warp && !warped) {
            const int arena = world.FindRoomIndex(kCameraArenaRoom);
            if (arena >= 0) {
                world.WarpToRoom(arena);
            }
            warped = true;
            warpOk = arena >= 0 && world.CurrentRoomIndex() == arena && world.CurrentRoom().cameraLocks.size() == 1;
        }
    }
    void AfterStep(const TickView& v, TickResult& r) override {
        loomzero::World& world = v.world;
        const int tick = v.tick;
        const float lead = world.CameraLead();
        const float full = loomzero::kTuning.cameraLead;
        const int elapsed = tick - phaseTick + 1;  // 이 단계에서 지난 틱(첫 틱이 1)
        // 선행 오프셋은 틱마다 PerTick(cameraLeadSpeed) 를 넘게 움직이지 않는다(다시 시작·워프 틱은 바로 맞춘다)
        if (phase != Phase::Warp && std::fabs(lead - lastLead) > framework::PerTick(loomzero::kTuning.cameraLeadSpeed) + 1.0e-3f) {
            leadJumped = true;
        }
        lastLead = lead;
        switch (phase) {
            case Phase::Stand:
                r.capture = tick == 1;
                leadAtStart = lead == full && FollowsLead(world);
                if (elapsed >= kCameraStandTicks) {
                    Next(Phase::RunRight, tick);
                }
                break;
            case Phase::RunRight:
                if (elapsed >= kCameraRunRightTicks) {
                    r.capture = true;
                    leadAhead = lead == full && FollowsLead(world);
                    Next(Phase::Tap, tick);
                }
                break;
            case Phase::Tap:
                if (elapsed >= std::max(1, loomzero::kTuning.cameraLeadTurnTicks / 2)) {
                    Next(Phase::Shoot, tick);
                }
                break;
            case Phase::Shoot:
                if (elapsed >= kCameraShotWatchTicks) {
                    r.capture = true;
                    const auto& shots = world.Shots();
                    const bool shotLeft = std::any_of(shots.begin(), shots.end(), [](const loomzero::Shot& s) { return s.vx < 0.0f; });
                    backShotKept = shotLeft && v.player.body.facing < 0 && lead == full && FollowsLead(world);
                    Next(Phase::RunLeft, tick);
                }
                break;
            case Phase::RunLeft:
                // 넘어가기 시작한 틱, 가운데를 지난 틱, 반대쪽에 닿은 틱과 그 뒤를 찍는다
                if (lead < full && crossStart < 0) {
                    crossStart = tick;
                    r.capture = true;
                }
                if (lead <= 0.0f && crossMid < 0) {
                    crossMid = tick;
                    r.capture = true;
                }
                if (lead == -full && crossEnd < 0) {
                    crossEnd = tick;
                    r.capture = true;
                }
                if (!FollowsLead(world)) {
                    leadFollowBroken = true;
                }
                if (crossEnd >= 0 && tick - crossEnd >= kCameraLeftSettleTicks) {
                    r.capture = true;
                    crossed = crossStart >= 0 && crossMid > crossStart && crossEnd > crossMid && lead == -full &&
                              crossStart - phaseTick + 1 >= std::max(1, loomzero::kTuning.cameraLeadTurnTicks);
                    Next(Phase::Warp, tick);
                } else if (elapsed > kCameraTickLimit / 4) {
                    Next(Phase::Warp, tick);
                }
                break;
            case Phase::Warp:
                r.capture = true;
                Next(Phase::Corridor, tick);
                break;
            case Phase::Corridor:
                if (world.CameraLockZone() < 0) {
                    r.capture = elapsed % kCameraCorridorEvery == 0;
                    corridorFollow = corridorFollow && FollowsLead(world);
                    preLockX = world.CameraX();
                    preLockY = world.CameraY();
                    if (elapsed > kCameraTickLimit / 2) {
                        Next(Phase::Done, tick);
                    }
                    break;
                }
                // 든 틱부터 cameraLockBlendTicks 틱 동안 섞는다. 첫 틱, 가운데, 끝을 찍는다
                if (blendStart < 0) {
                    blendStart = tick;
                }
                {
                    const int blendTick = tick - blendStart + 1;
                    const int blendTicks = loomzero::kTuning.cameraLockBlendTicks;
                    r.capture = blendTick == 1 || blendTick == std::max(1, blendTicks / 2) || blendTick >= blendTicks;
                    blendSeen = blendSeen || (world.CameraLockBlending() && blendTick < blendTicks);
                    if (blendTick >= blendTicks) {
                        // 아레나 구역은 너비가 화면과 같아 구역 왼쪽 끝에, 높이는 시야보다 낮아 구역 가운데에 화면 가운데가 온다
                        const loomzero::Room& room = world.CurrentRoom();
                        const loomzero::CameraLock& lock = room.cameraLocks.front();
                        const float viewH = static_cast<float>(loomzero::kViewHeight);
                        const float centerY = (static_cast<float>(lock.ty) + static_cast<float>(lock.h) * 0.5f) * loomzero::kTileSize;
                        lockX = lock.tx * loomzero::kTileSize;
                        lockY = framework::SnapToPixel(std::clamp(centerY - viewH * 0.5f, 0.0f, std::max(0.0f, room.PixelHeight() - viewH)));
                        blendLanded = !world.CameraLockBlending() && world.CameraX() == lockX && world.CameraY() == lockY &&
                                      (preLockX != lockX || preLockY != lockY);
                        arenaStartX = v.player.body.x;
                        Next(Phase::Arena, tick);
                    }
                }
                break;
            case Phase::Arena: {
                const loomzero::Body& body = v.player.body;
                arenaFixed = arenaFixed && world.CameraLockZone() == 0 && world.CameraX() == lockX && world.CameraY() == lockY;
                arenaMinX = std::min(arenaMinX, body.x);
                arenaMaxX = std::max(arenaMaxX, body.x);
                if (elapsed >= std::abs(kCameraArenaRuns[static_cast<size_t>(arenaRun)])) {
                    r.capture = true;
                    if (++arenaRun >= static_cast<int>(kCameraArenaRuns.size())) {
                        Next(Phase::Done, tick);
                        r.sceneDone = true;
                    } else {
                        phaseTick = tick + 1;
                    }
                }
                break;
            }
            case Phase::Done: r.sceneDone = true; break;
        }
    }
    void Label(const TickView& v, char* out, std::size_t size) const override {
        const loomzero::World& world = v.world;
        std::snprintf(out, size, "t%d cam %d,%d lead %+.0f z%d%s", v.tick, world.CameraX(), world.CameraY(), world.CameraLead(),
                      world.CameraLockZone(), world.CameraLockBlending() ? " blend" : "");
    }
    bool Check(loomzero::World& /*world*/, bool /*sceneDone*/) override {
        const float minTravel = 2.0f * static_cast<float>(loomzero::kTileSize);
        const bool arenaMoved = arenaMaxX - arenaStartX >= minTravel && arenaMaxX - arenaMinX >= minTravel;
        const bool ok = leadAtStart && leadAhead && backShotKept && crossed && !leadFollowBroken && !leadJumped && warpOk &&
                        corridorFollow && blendSeen && blendLanded && arenaFixed && arenaMoved && phase == Phase::Done;
        if (!ok) {
            std::fprintf(stderr,
                         "camera 장면: 시작 선행(%s), 달리며 앞섬(%s), 뒤돌아 쏴도 그대로(%s), 반대쪽으로 넘어감(%s), 늘 (몸통+오프셋) 기준(%s), "
                         "틱마다 빠르기 안(%s), %s 워프(%s), 복도 따라감(%s), 섞기(%s), 구역에 고정(%s), 아레나 안 고정(%s), 아레나 안 이동(%s), 끝까지 진행(%s)\n",
                         Yes(leadAtStart), Yes(leadAhead), Yes(backShotKept), Yes(crossed), Yes(!leadFollowBroken), Yes(!leadJumped),
                         std::string(kCameraArenaRoom).c_str(), Yes(warpOk), Yes(corridorFollow), Yes(blendSeen), Yes(blendLanded),
                         Yes(arenaFixed), Yes(arenaMoved), Yes(phase == Phase::Done));
        }
        return ok;
    }

private:
    enum class Phase { Stand, RunRight, Tap, Shoot, RunLeft, Warp, Corridor, Arena, Done };

    static const char* Yes(bool v) { return v ? "예" : "아니오"; }
    // 고정 구역 밖의 로직 카메라 규칙: (몸통 x + 선행 오프셋, 몸통 y)를 화면 가운데에 두고 방 끝에서 자른다
    static bool FollowsLead(const loomzero::World& world) {
        const loomzero::Body& b = world.PlayerState().body;
        const loomzero::Room& room = world.CurrentRoom();
        const auto axis = [](float center, float roomSize, float view) {
            const float pos = center - view * 0.5f;
            return framework::SnapToPixel(roomSize >= view ? std::clamp(pos, 0.0f, roomSize - view) : roomSize - view);
        };
        return world.CameraLockZone() < 0 &&
               world.CameraX() == axis(b.x + world.CameraLead(), room.PixelWidth(), static_cast<float>(loomzero::kVirtualWidth)) &&
               world.CameraY() == axis(b.y, room.PixelHeight(), static_cast<float>(loomzero::kViewHeight));
    }
    void Next(Phase next, int tick) {
        phase = next;
        phaseTick = tick + 1;
    }

    Phase phase = Phase::Stand;
    int phaseTick = 1;  // 지금 단계의 첫 틱
    float lastLead = 0.0f;  // 지난 틱의 선행 오프셋
    int crossStart = -1;  // 선행 오프셋이 반대쪽으로 움직이기 시작한 틱
    int crossMid = -1;    // 0 을 지난 틱
    int crossEnd = -1;    // 반대쪽 크기에 닿은 틱
    bool warped = false;
    int blendStart = -1;  // 고정 구역에 든 틱
    int preLockX = 0;     // 구역에 들기 직전 카메라
    int preLockY = 0;
    int lockX = 0;  // 섞기가 끝난 뒤의 구역 카메라
    int lockY = 0;
    int arenaRun = 0;
    float arenaStartX = 0.0f;
    float arenaMinX = 1.0e9f;
    float arenaMaxX = -1.0e9f;
    bool leadAtStart = false;       // 시작할 때 바라보는 쪽 크기였는지
    bool leadAhead = false;         // 오른쪽으로 달린 뒤 카메라가 오른쪽으로 앞섰는지
    bool backShotKept = false;      // 톡 쳐서 뒤돌아 왼쪽으로 쏜 뒤에도 오프셋이 그대로였는지
    bool crossed = false;           // 왼쪽으로 이어 달려 뒤돌기 틱 뒤에 반대쪽으로 넘어갔는지
    bool leadFollowBroken = false;  // 넘어가는 동안 카메라가 (몸통 x + 오프셋) 기준을 벗어났는지
    bool leadJumped = false;        // 오프셋이 한 틱에 빠르기보다 많이 움직였는지
    bool warpOk = false;            // 고정 구역이 하나인 아레나 방으로 워프했는지
    bool corridorFollow = true;     // 복도에서 카메라가 구역 밖 규칙을 따랐는지
    bool blendSeen = false;         // 구역에 들 때 섞는 틱이 있었는지
    bool blendLanded = false;       // 섞기가 끝난 틱에 구역 카메라(들기 직전과 다른 화면)에 닿았는지
    bool arenaFixed = true;         // 아레나 안에서 달리는 동안 카메라가 그대로였는지
};

}  // namespace

std::unique_ptr<Scene> MakeRoomScene(std::string_view name) {
    if (name == "climb") {
        return std::make_unique<ClimbScene>();
    }
    if (name == "pit") {
        return std::make_unique<PitScene>();
    }
    if (name == "spike") {
        return std::make_unique<SpikeScene>();
    }
    if (name == "checkpoint") {
        return std::make_unique<CheckpointScene>();
    }
    if (name == "zoom") {
        return std::make_unique<ZoomScene>();
    }
    if (name == "outdoor") {
        return std::make_unique<OutdoorScene>();
    }
    if (name == "camera") {
        return std::make_unique<CameraScene>();
    }
    return nullptr;
}

}  // namespace capture
