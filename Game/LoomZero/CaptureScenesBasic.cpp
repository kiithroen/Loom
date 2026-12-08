// LoomZero 캡처 도구의 기본 장면: 시작 방 달리기, slash(땅·공중 베기), saber(세이버 기술), shot(일반 샷과 차지샷), hurt(피격 연출)
#include "CaptureCommon.h"

namespace capture {
namespace {

constexpr std::array<int, 12> kRunTicks{1, 60, 120, 180, 240, 300, 360, 420, 480, 540, 600, 660};
// hurt 장면은 처음 맞은 틱에서 이만큼 지난 틱을 찍는다. kHurtTickLimit 틱 안에 맞지 않으면 실패다
constexpr std::array<int, 6> kHurtOffsets{0, 2, 4, 6, 8, 30};
constexpr int kHurtTickLimit = 900;
// slash 장면: 잡몹 몸통이 플레이어 몸통 앞 kSlashTrigger 안에 오면 베고 kComboDelay 틱 뒤에 한 번 더 누른다. 벤 잡몹이 쓰러지고 베기가 끝난 뒤
// kJumpDelay 틱에 뛰고, 뛴 뒤 kAirSlashDelay 틱에 공중에서 벤다. kSlashTickLimit 안에 공중 베기까지 끝내지 않으면 실패다
constexpr float kSlashTrigger = 10.0f;
constexpr int kComboDelay = 6;
constexpr int kJumpDelay = 10;
constexpr int kAirSlashDelay = 8;
constexpr int kSlashTickLimit = 900;
constexpr std::array<std::string_view, 3> kAttackTags{"slash1", "slash2", "airslash"};
// shot 장면: kShotPressTicks 에 일반 샷을 한 발씩 쏘고, kChargeStart 부터 kChargeRelease 직전까지 샷 키를 누르고 있다가 뗀다.
// 누르고 있는 틱 수는 스크립트의 CHARGE_FULL 보다 넉넉하다. 이어 kShotWalkTick 부터 오른쪽으로 걸어 왼쪽 문에서 떨어진 뒤(문에 붙어 왼쪽을
// 누르면 전환이 시작된다) kShotTurnTick 한 틱 왼쪽을 눌러 돌아서고 kShotLeftTick 에 왼쪽으로 한 발 쏜다.
// kShotTicks 의 화면을 찍는다: 첫 샷·차지샷·왼쪽 샷을 낸 틱부터 두 틱마다 세 장(머즐 플래시 세 프레임과 자라는 꼬리), 일반 샷 세 발이
// 날아가는 장면, 다 모은 충전, 날아가는 차지샷
constexpr std::array<int, 3> kShotPressTicks{10, 16, 22};
constexpr int kChargeStart = 50;
constexpr int kChargeRelease = 140;
constexpr int kShotWalkTick = 160;
constexpr int kShotTurnTick = 180;
constexpr int kShotLeftTick = 182;
constexpr std::array<int, 12> kShotTicks{10, 12, 14, 26, 130, 140, 142, 144, 156, 182, 184, 186};
// saber 장면: 고정한 작은 방(오른쪽에 벽 턱)에서 단계마다 기술 하나를 쓰고, 그 베기가 끝나 kSaberGapTicks 틱 쉰 뒤 다음 단계로 넘어간다.
// 3연타는 단계 시작에서 kSaberComboTicks 틱에 누르고 2타 중에 한 번 더 누른다. 차지 베기는 베기와 샷을 함께 눌러 둘 다 다 모인 뒤
// kSaberChargeHoldTicks 틱 더 누르고 있다가 함께 뗀다. 벽 베기는 오른쪽 벽까지 걸어가 뛰어 벽 미끄럼 중에 벤다.
// kSaberTags 의 태그·프레임이 바뀔 때, 세이버 충전 단계가 오를 때, 다 모은 뒤 kSaberSparkEvery 틱마다 찍는다. kSaberTickLimit 안에
// 네 베기가 모두 나오고 버스터와 세이버가 함께 다 모이지 않으면 실패다
constexpr std::string_view kSaberRoomText =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.............######\n"
    "#.............######\n"
    "#.............######\n"
    "#.............######\n"
    "#.P...........######\n"
    "####################\n";
constexpr std::array<int, 2> kSaberComboTicks{10, 16};
constexpr int kSaberGapTicks = 12;
constexpr int kSaberChargeHoldTicks = 13;
constexpr int kSaberSparkEvery = 4;
constexpr int kSaberTickLimit = 1200;
// 단계 순서(SaberBot::Phase)대로 그 단계에서 나와야 하는 베기 태그
constexpr std::array<std::string_view, 4> kSaberTags{"slash3", "dashslash", "chargeslash", "wallslash"};

bool IsAttackTag(std::string_view tag) { return std::find(kAttackTags.begin(), kAttackTags.end(), tag) != kAttackTags.end(); }

// 베기 없이 오른쪽으로 달리다 앞으로 나아가지 못하면 점프를 누른다
loomzero::Input HurtBot(const loomzero::World& world, float lastX, int /*tick*/) {
    loomzero::Input in;
    in.moveX = 1;
    in.jumpPressed = world.PlayerState().body.x <= lastX;
    in.jumpHeld = true;
    return in;
}

// shot 장면의 입력. 제자리에 서서 일반 샷은 누른 틱에만 누르고 다음 틱에 떼고, 차지샷은 오래 누르고 있다가 뗀다. 끝에 왼쪽으로 돌아 한 발 쏜다
loomzero::Input ShotBot(int tick) {
    loomzero::Input in;
    for (int at : kShotPressTicks) {
        in.shotPressed = in.shotPressed || tick == at;
    }
    in.moveX = tick == kShotTurnTick ? -1 : (tick >= kShotWalkTick && tick < kShotTurnTick ? 1 : 0);
    in.shotPressed = in.shotPressed || tick == kChargeStart || tick == kShotLeftTick;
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

// saber 장면의 입력. 단계마다 kSaberTags 의 그 단계 베기를 쓰고, 그 베기가 끝나고(대시도 끝나고) kSaberGapTicks 틱이 지나면 다음 단계로 넘어간다
struct SaberBot {
    enum class Phase { Combo, Dash, Charge, Wall, Done };
    Phase phase = Phase::Combo;
    int phaseStart = 0;    // 이 단계를 시작한 틱
    int finishedAt = -1;   // 이 단계의 베기가 끝난 틱
    bool used = false;     // 이 단계의 베기가 나왔는지
    bool queued3 = false;  // Combo: 2타 중에 3타를 눌렀는지
    int fullSince = -1;    // Charge: 버스터와 세이버가 모두 다 모인 틱
    float lastX = -1.0f;   // Wall: 지난 틱의 몸통 x

    loomzero::Input Next(const loomzero::World& world, int tick) {
        const loomzero::Player& p = world.PlayerState();
        const bool swinging = world.IsSwinging();
        const std::string_view tag = swinging ? std::string_view(p.swing.tag) : std::string_view{};
        if (phase == Phase::Done) {
            return {};
        }
        used = used || tag == kSaberTags[static_cast<size_t>(phase)];
        if (used && finishedAt < 0 && !swinging && p.dashTicks == 0) {
            finishedAt = tick;
        }
        if (finishedAt >= 0) {
            if (tick < finishedAt + kSaberGapTicks) {
                return {};
            }
            phase = static_cast<Phase>(static_cast<int>(phase) + 1);
            phaseStart = tick;
            finishedAt = -1;
            used = false;
        }
        const int t = tick - phaseStart;
        loomzero::Input in;
        switch (phase) {
            case Phase::Combo:
                in.attackPressed = t == kSaberComboTicks[0] || t == kSaberComboTicks[1];
                if (tag == "slash2" && !queued3) {
                    queued3 = true;
                    in.attackPressed = true;
                }
                break;
            case Phase::Dash:
                in.moveX = t == 0 ? 1 : 0;
                in.dashPressed = t == 0;
                in.attackPressed = t == 1;
                break;
            case Phase::Charge: {
                if (p.saberCharge == 2 && p.charge == 2 && fullSince < 0) {
                    fullSince = tick;
                }
                const bool hold = !used && (fullSince < 0 || tick < fullSince + kSaberChargeHoldTicks);
                in.attackPressed = in.shotPressed = t == 0;
                in.attackHeld = in.shotHeld = hold;
                break;
            }
            case Phase::Wall:
                in.moveX = 1;
                in.jumpHeld = true;
                in.jumpPressed = p.body.grounded && p.body.x <= lastX && !swinging;
                in.attackPressed = p.wallSliding && !used;
                lastX = p.body.x;
                break;
            case Phase::Done:
                break;
        }
        return in;
    }
};

class RunScene final : public Scene {
public:
    std::span<const int> CaptureTicks() const override { return kRunTicks; }
    loomzero::Input Bot(loomzero::World& world, int tick, float lastX) override { return RunRightBot(world, lastX, tick); }
    void Label(const TickView& v, char* out, std::size_t size) const override {
        loomzero::World& world = v.world;
        const int tick = v.tick;
        const char* motion = v.motion;
        std::snprintf(out, size, "t%d cam %d mobs %zu%s", tick, world.CameraX(), world.Mobs().Size(), motion);
    }

private:
};

class SlashScene final : public Scene {
public:
    int TickLimit() const override { return kSlashTickLimit; }
    bool ShowBoxes() const override { return true; }
    bool Setup(loomzero::World& world) override {
        if (!WarpToDoor(world, kSlashRoom, -1)) {
            std::fprintf(stderr, "%s 방이나 그 문이 없다\n", std::string(kSlashRoom).c_str());
            return false;
        }
        return true;
    }
    loomzero::Input Bot(loomzero::World& world, int tick, float /*lastX*/) override { return slashBot.Next(world, tick); }
    void AfterStep(const TickView& v, TickResult& r) override {
        loomzero::World& world = v.world;
        const bool hit = v.hit;
        const bool killed = v.killed;
        const std::string& tag = v.tag;
        const int frame = v.frame;
        bool& capture = r.capture;
                kills += killed ? 1 : 0;
                const bool attacking = IsAttackTag(tag) && world.IsSwinging();
                capture = (attacking && (tag != lastTag || frame != lastFrame)) || hit;
                if (lastTag == "airslash" && !(tag == "airslash" && world.IsSwinging())) {
                    airSlashDone = true;
                    capture = true;
                }
                lastTag = world.IsSwinging() ? tag : std::string{};
                lastFrame = frame;
        r.sceneDone = airSlashDone;
    }
    void Label(const TickView& v, char* out, std::size_t size) const override {
        loomzero::World& world = v.world;
        const int tick = v.tick;
        const bool hit = v.hit;
        const std::string& tag = v.tag;
        const int frame = v.frame;
        loomzero::HitBox box;
        // 베기 장면: 태그와 태그 안 프레임, 베기 상자가 켜졌으면 A, 잡몹이 맞았으면 H, 남은 잡몹 수
        std::snprintf(out, size, "t%d %s f%d%s%s mobs %zu", tick, tag.c_str(), frame,
                      world.PlayerAttackBox(box) ? " A" : "", hit ? " H" : "", world.Mobs().Size());
    }
    bool Check(loomzero::World& /*world*/, bool /*sceneDone*/) override {
        bool ok = true;
        if ((kills == 0 || !airSlashDone)) {
            std::fprintf(stderr, "slash 장면: %d 틱 안에 잡몹을 쓰러뜨리고(%d) 공중 베기를 끝내지(%s) 못했다\n", kSlashTickLimit, kills,
                         airSlashDone ? "끝냄" : "못 끝냄");
            ok = false;
        }
        return ok;
    }

private:
    SlashBot slashBot;
    int kills = 0;              // 쓰러뜨린 잡몹 수
    bool airSlashDone = false;  // 공중 베기가 끝났는지
    std::string lastTag;        // 지난 틱의 플레이어 태그와 프레임
    int lastFrame = -1;
};

class SaberScene final : public Scene {
public:
    int TickLimit() const override { return kSaberTickLimit; }
    bool ShowBoxes() const override { return true; }
    std::string_view FixedRoomName() const override { return "Saber"; }
    std::string_view FixedRoomText() const override { return kSaberRoomText; }
    loomzero::Input Bot(loomzero::World& world, int tick, float /*lastX*/) override { return saberBot.Next(world, tick); }
    void AfterStep(const TickView& v, TickResult& r) override {
        loomzero::World& world = v.world;
        const int tick = v.tick;
        const std::string& tag = v.tag;
        const int frame = v.frame;
        const loomzero::Player& player = v.player;
        bool& capture = r.capture;
        bool& sceneDone = r.sceneDone;
                const bool swinging = world.IsSwinging();
                bool newTag = false;
                for (size_t i = 0; i < kSaberTags.size(); ++i) {
                    const bool now = swinging && tag == kSaberTags[i];
                    saberSeen[i] = saberSeen[i] || now;
                    newTag = newTag || now;
                }
                saberBothFull = saberBothFull || (player.saberCharge == 2 && player.charge == 2);
                saberFullTick = player.saberCharge == 2 ? (saberFullTick < 0 ? tick : saberFullTick) : -1;
                const bool spark = saberFullTick >= 0 && tick > saberFullTick && (tick - saberFullTick) % kSaberSparkEvery == 0;
                sceneDone = saberBot.phase == SaberBot::Phase::Done;
                capture = (newTag && (tag != lastTag || frame != lastFrame)) || player.saberCharge > lastSaberCharge || spark || sceneDone;
                lastTag = swinging ? tag : std::string{};
                lastFrame = frame;
                lastSaberCharge = player.saberCharge;
    }
    void Label(const TickView& v, char* out, std::size_t size) const override {
        loomzero::World& world = v.world;
        const int tick = v.tick;
        const std::string& tag = v.tag;
        const int frame = v.frame;
        const loomzero::Player& player = v.player;
        const char* motion = v.motion;
        loomzero::HitBox box;
        // 세이버 장면: 베는 중이면 태그와 태그 안 프레임, 베기 상자가 켜졌으면 A, 세이버·버스터 충전 단계, 움직임
        std::snprintf(out, size, "t%d %s f%d%s sc%d bc%d%s", tick, world.IsSwinging() ? tag.c_str() : "-", frame,
                      world.PlayerAttackBox(box) ? " A" : "", player.saberCharge, player.charge, motion);
    }
    bool Check(loomzero::World& /*world*/, bool sceneDone) override {
        bool ok = true;
        if ((!sceneDone || !saberBothFull || std::find(saberSeen.begin(), saberSeen.end(), false) != saberSeen.end())) {
            std::fprintf(stderr, "saber 장면: %d 틱 안에 3타(%s)·대시 베기(%s)·차지 베기(%s)·벽 베기(%s)를 모두 쓰지 못했거나 버스터와 세이버를 함께 다 모으지(%s) 못했다\n",
                         kSaberTickLimit, saberSeen[0] ? "예" : "아니오", saberSeen[1] ? "예" : "아니오", saberSeen[2] ? "예" : "아니오",
                         saberSeen[3] ? "예" : "아니오", saberBothFull ? "예" : "아니오");
            ok = false;
        }
        return ok;
    }

private:
    SaberBot saberBot;
    std::array<bool, kSaberTags.size()> saberSeen{};  // kSaberTags 의 베기가 나왔는지
    bool saberBothFull = false;  // 버스터와 세이버가 함께 다 모였는지
    int saberFullTick = -1;      // 세이버가 다 모인 틱
    int lastSaberCharge = 0;     // 지난 틱의 세이버 충전 단계
    std::string lastTag;
    int lastFrame = -1;
};

class ShotScene final : public Scene {
public:
    std::span<const int> CaptureTicks() const override { return kShotTicks; }
    bool Setup(loomzero::World& world) override {
        if (!WarpToDoor(world, kSlashRoom, -1)) {
            std::fprintf(stderr, "%s 방이나 그 문이 없다\n", std::string(kSlashRoom).c_str());
            return false;
        }
        return true;
    }
    loomzero::Input Bot(loomzero::World& /*world*/, int tick, float /*lastX*/) override { return ShotBot(tick); }
    void AfterStep(const TickView& v, TickResult& /*r*/) override {
        for (const loomzero::Shot& shot : v.world.Shots()) {
            (shot.charged ? sawCharged : sawShot) = true;
        }
    }
    void Label(const TickView& v, char* out, std::size_t size) const override {
        loomzero::World& world = v.world;
        const int tick = v.tick;
        const loomzero::Player& player = v.player;
        // 샷 장면: 화면의 샷 수와 충전 단계
        std::snprintf(out, size, "t%d shots %zu charge %d", tick, world.Shots().size(), player.charge);
    }
    bool Check(loomzero::World& /*world*/, bool /*sceneDone*/) override {
        bool ok = true;
        if ((!sawShot || !sawCharged)) {
            std::fprintf(stderr, "shot 장면: 일반 샷(%s)과 차지샷(%s)이 모두 나가지 않았다\n", sawShot ? "나감" : "안 나감",
                         sawCharged ? "나감" : "안 나감");
            ok = false;
        }
        return ok;
    }

private:
    bool sawShot = false;  // 일반 샷과 차지샷이 화면에 있었는지
    bool sawCharged = false;
};

class HurtScene final : public Scene {
public:
    std::span<const int> CaptureTicks() const override { return hurtCaptureTicks; }
    int TickLimit() const override { return hurtCaptureTicks.empty() ? kHurtTickLimit : 0; }
    loomzero::Input Bot(loomzero::World& world, int tick, float lastX) override { return HurtBot(world, lastX, tick); }
    void AfterStep(const TickView& v, TickResult& r) override {
        if (hurtCaptureTicks.empty() && v.world.PlayerState().hp < v.hpBefore) {
            for (int offset : kHurtOffsets) {
                hurtCaptureTicks.push_back(v.tick + offset);
            }
        }
        r.capture = std::find(hurtCaptureTicks.begin(), hurtCaptureTicks.end(), v.tick) != hurtCaptureTicks.end();
    }
    void Label(const TickView& v, char* out, std::size_t size) const override {
        loomzero::World& world = v.world;
        const int tick = v.tick;
        const loomzero::Player& player = v.player;
        // 피격 장면: 처음 맞은 틱부터 지난 틱, 체력, 피격 색수차 세기와 흔들림 오프셋(캔버스 픽셀), 남은 히트스톱 틱
        const auto [shakeX, shakeY] = world.Shake().Offset();
        std::snprintf(out, size, "t%d hit+%d hp %d ab %.1f sh %+.0f,%+.0f hs %d", tick,
                      tick - hurtCaptureTicks.front(), player.hp, world.Aberration().Amplitude(), std::round(shakeX),
                      std::round(shakeY), world.HitstopTicks());
    }
    bool Check(loomzero::World& /*world*/, bool /*sceneDone*/) override {
        if (hurtCaptureTicks.empty()) {
            std::fprintf(stderr, "hurt 장면: %d 틱 안에 맞지 않았다\n", kHurtTickLimit);
            return false;
        }
        return true;
    }

private:
    std::vector<int> hurtCaptureTicks;  // 처음 맞은 틱에 kHurtOffsets 를 더한 틱. 맞기 전에는 비어 있다
};

}  // namespace

std::unique_ptr<Scene> MakeBasicScene(std::string_view name) {
    if (name.empty()) {
        return std::make_unique<RunScene>();
    }
    if (name == "slash") {
        return std::make_unique<SlashScene>();
    }
    if (name == "saber") {
        return std::make_unique<SaberScene>();
    }
    if (name == "shot") {
        return std::make_unique<ShotScene>();
    }
    if (name == "hurt") {
        return std::make_unique<HurtScene>();
    }
    return nullptr;
}

}  // namespace capture
