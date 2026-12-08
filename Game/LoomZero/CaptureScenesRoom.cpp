// LoomZero 캡처 도구의 방·카메라 장면: climb(벽점프 오르내리기), pit(구덩이), spike(가시), zoom(연출 카메라), outdoor(원경)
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
    if (name == "zoom") {
        return std::make_unique<ZoomScene>();
    }
    if (name == "outdoor") {
        return std::make_unique<OutdoorScene>();
    }
    return nullptr;
}

}  // namespace capture
