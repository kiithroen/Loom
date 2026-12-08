// LoomZero 캡처 도구의 저스트 대시·표식 장면: justdash(회피 창과 즉시 풀차지), mark(차지샷 표식과 격발)
#include "CaptureCommon.h"

namespace capture {
namespace {

// justdash 장면: kJustDashRoomText 의 표적(Dummy)이 kJustDashFireInterval 틱마다 플레이어 쪽으로 곧은 탄(샷 속도의 절반)을 쏜다. 땅에 선 채
// 적 탄 앞끝과 피격 판정 앞끝 사이가 kJustDashNearReach 안에 오면 탄 쪽으로 대시해 회피 창 안에 겹치게 하고(성공), 성공 무적·대시·창 간격이
// 다 끝난 뒤에는 kJustDashLateReach 안에 오면 바로 대시해 창이 지난 뒤 겹치게 한다(맞음). 첫 대시 틱, 성공한 틱(판정 테두리), 히트스톱 가운데,
// 히트스톱이 끝난 틱부터 kJustDashGhostOffsets 틱 뒤, 둘째 대시 틱과 그 창이 닫힌 틱, 맞은 틱(판정 테두리)을 찍는다. 잔상 장끼리의 간격을
// 4로 나눈 나머지가 2라서 4틱 주기 성공 무적 반짝임이 켜진 장과 꺼진 장이 함께 나온다. 즉시 풀차지: 히트스톱이 끝난 다음 틱에 충전이 다 모인
// 상태(charge 2)가 되는 틱을 찍고, 마지막 잔상 장 다음 틱(InstantShotTick)에 샷 키를 한 번 눌러 kInstantShotAfter 틱 뒤를 찍는다.
// kJustDashTickLimit 안에 성공이 꼭 한 번이 아니거나, 둘째 대시 전에 체력이 줄거나, 둘째 대시의 창이 열리지 않거나 창이 지난 뒤 맞지 않으면 실패다.
// 충전을 쥔 틱이 히트스톱 다음 틱이 아니거나 그때 플레이어 샷이 있거나, 누른 틱에 차지샷이 새로 나가 충전이 비지 않거나, 그 뒤 장에서 차지샷이
// 날아가지 않거나 충전이 다시 차 있어도 실패다
constexpr std::string_view kJustDashRoomText =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.P............d...#\n"
    "####################\n";
constexpr int kJustDashFireInterval = 120;
constexpr float kJustDashNearReach = 16.0f;
constexpr float kJustDashLateReach = 64.0f;
constexpr std::array<int, 3> kJustDashGhostOffsets{3, 9, 15};
constexpr int kJustDashTickLimit = 600;
constexpr int kInstantShotAfter = 2;
// mark 장면: kMarkRoomText 의 표적(Dummy)은 쏘지 않고 체력이 kMarkDummyHp 다. kMarkStartTick 부터 샷 키를 눌러 다 모이면 떼어 차지샷으로 표식을 걸고,
// 표식이 걸리면 표적 피격 판정 앞 kMarkSlashGap 안까지 걸어가 벤다(격발). 베기가 끝나면 그 자리에서 다시 모아 차지샷으로 표식을 걸고 기다린다.
// 첫 표식이 걸린 틱부터 kMarkOffsets 틱 뒤, 격발한 틱과 그 히트스톱이 끝난 틱부터 kBurstOffsets 틱 뒤, 기다린 표식이 깜빡이는 구간(남은 틱이
// markTicks 의 3분의 1 아래)에 든 틱부터 kMarkBlinkOffsets 틱 뒤, 꺼진 틱부터 kMarkGoneAfter 틱 뒤를 찍는다(걸린 틱·격발한 틱은 판정 테두리와 함께).
// kMarkOffsets·kMarkBlinkOffsets 의 두 장은 간격이 조준 틀의 숨 쉬기(8틱)·깜빡임(4틱) 반주기라서 두 모습이 함께 나온다.
// kMarkTickLimit 안에 표식이 걸리지 않거나, 격발(MarkBurst 소리와 Mark 피해 기록)이 없거나, 기다린 표식이 정한 틱에 꺼지지 않으면 실패다
constexpr std::string_view kMarkRoomText =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.P.......d........#\n"
    "####################\n";
constexpr int kMarkDummyHp = 60;
constexpr int kMarkStartTick = 10;
constexpr float kMarkSlashGap = 4.0f;
constexpr std::array<int, 3> kMarkOffsets{0, 4, 12};
constexpr std::array<int, 2> kBurstOffsets{2, 5};
constexpr std::array<int, 2> kMarkBlinkOffsets{0, 4};
constexpr int kMarkGoneAfter = 2;
constexpr int kMarkTickLimit = 700;

// justdash 장면: 성공 틱이 dodgeTick 일 때 즉시 풀차지로 쥔 충전을 쏘려고 샷 키를 한 번 누르는 틱. 마지막 잔상 장의 다음 틱이고, 성공 전이면 -1 이다
int InstantShotTick(int dodgeTick) {
    return dodgeTick < 0 ? -1 : dodgeTick + loomzero::kTuning.justDashHitstopTicks + kJustDashGhostOffsets.back() + 1;
}

// mark 장면의 입력. 샷 키를 눌러 버스터가 다 모이면 떼어 차지샷을 쏘고, 표식이 걸리면 표적 앞까지 걸어가 한 번 벤다.
// 베기와 히트스톱이 끝나면 그 자리에서 다시 모아 쏘고 그 뒤로는 아무것도 누르지 않는다
struct MarkBot {
    enum class Phase { Charge, WaitMark, Approach, Slash, Recharge, Idle };
    Phase phase = Phase::Charge;
    bool holding = false;  // 샷 키를 누르고 있는지

    loomzero::Input Next(const loomzero::World& world, int tick) {
        const loomzero::Player& p = world.PlayerState();
        const loomzero::Mob* dummy = FirstMob(world);
        loomzero::Input in;
        if (tick < kMarkStartTick || dummy == nullptr) {
            return in;
        }
        switch (phase) {
            case Phase::Charge:
            case Phase::Recharge:
                // 다 모인 것을 본 다음 틱에 떼면 스크립트가 차지샷을 낸다
                if (holding && p.charge == 2) {
                    holding = false;
                    phase = phase == Phase::Charge ? Phase::WaitMark : Phase::Idle;
                    break;
                }
                in.shotPressed = !holding;
                in.shotHeld = true;
                holding = true;
                break;
            case Phase::WaitMark:
                phase = dummy->markTicks > 0 ? Phase::Approach : phase;
                break;
            case Phase::Approach:
                if (loomzero::Left(world.MobHurtBox(*dummy)) - loomzero::Right(p.body) > kMarkSlashGap) {
                    in.moveX = 1;
                } else {
                    in.attackPressed = true;
                    phase = Phase::Slash;
                }
                break;
            case Phase::Slash:
                phase = !world.IsSwinging() && world.HitstopTicks() == 0 ? Phase::Recharge : phase;
                break;
            case Phase::Idle:
                break;
        }
        return in;
    }
};

// justdash 장면의 입력. 땅에 선 채 다가오는 적 탄 앞끝이 피격 판정 오른쪽 끝 앞 reach 안에 오면 오른쪽(탄 쪽)으로 대시를 한 틱 누른다.
// 첫 대시 뒤에는 성공 무적·대시·창 간격·히트스톱이 다 끝날 때까지 기다렸다가 둘째 대시를 한 번 더 누른다
struct JustDashBot {
    enum class Phase { Near, Wait, Late, Done };
    Phase phase = Phase::Near;
    int nearTick = -1;  // 첫 대시를 누른 틱
    int lateTick = -1;  // 둘째 대시를 누른 틱

    loomzero::Input Next(const loomzero::World& world, int tick) {
        const loomzero::Player& p = world.PlayerState();
        if (phase == Phase::Wait && p.dashTicks == 0 && p.dodgeInvulnTicks == 0 && p.dodgeCooldownTicks == 0 && world.HitstopTicks() == 0) {
            phase = Phase::Late;
        }
        loomzero::Input in;
        if ((phase != Phase::Near && phase != Phase::Late) || !p.body.grounded) {
            return in;
        }
        const float reach = phase == Phase::Near ? kJustDashNearReach : kJustDashLateReach;
        const float front = loomzero::Right(world.PlayerHurtBox());
        for (const loomzero::EnemyShot& s : world.EnemyShots()) {
            const float gap = s.x - s.radius - front;
            in.dashPressed = in.dashPressed || (gap >= 0.0f && gap <= reach);
        }
        if (in.dashPressed) {
            in.moveX = 1;
            (phase == Phase::Near ? nearTick : lateTick) = tick;
            phase = phase == Phase::Near ? Phase::Wait : Phase::Done;
        }
        return in;
    }
};

class JustDashScene final : public Scene {
public:
    int TickLimit() const override { return kJustDashTickLimit; }
    std::string_view FixedRoomName() const override { return "JustDash"; }
    std::string_view FixedRoomText() const override { return kJustDashRoomText; }
    bool Setup(loomzero::World& world) override {
        loomzero::Tuning& tuning = loomzero::MutableTuning();
        tuning.justDash = true;
        tuning.instantCharge = true;
        // 차지샷이 표적에 표식을 걸어 둘째 시도 장을 어지럽히지 않게 끈다
        tuning.markBurst = false;
        loomzero::PracticeSettings& settings = world.MutablePractice();
        settings.dummyFire = loomzero::DummyFire::Straight;
        settings.dummyFireIntervalTicks = kJustDashFireInterval;
        settings.dummyShotSpeed = loomzero::kTuning.shotSpeed * 0.5f;
        return true;
    }
    loomzero::Input Bot(loomzero::World& world, int tick, float /*lastX*/) override {
        loomzero::Input in = justDashBot.Next(world, tick);
        in.shotPressed = in.shotHeld = tick == InstantShotTick(dodgeTick);
        return in;
    }
    void AfterStep(const TickView& v, TickResult& r) override {
        loomzero::World& world = v.world;
        const int tick = v.tick;
        const int hpBefore = v.hpBefore;
        const int dodgeInvulnBefore = v.dodgeInvulnBefore;
        const std::ptrdiff_t chargedBefore = v.chargedBefore;
        const loomzero::Player& player = v.player;
        bool& capture = r.capture;
        bool& showBoxes = r.showBoxes;
        bool& sceneDone = r.sceneDone;
                const bool dodged = dodgeInvulnBefore == 0 && player.dodgeInvulnTicks > 0;
                const bool hurt = player.hp < hpBefore;
                dodgeCount += dodged ? 1 : 0;
                if (dodged && dodgeTick < 0) {
                    dodgeTick = tick;
                }
                // 둘째 대시를 누른 틱에는 창이 열려 있어야 한다(그 틱에 바로 성공했으면 JustDodge 가 창을 닫았다)
                if (tick == justDashBot.lateTick) {
                    lateWindowOpened = player.dodgeTicks > 0 || dodged;
                }
                hurtBeforeLate = hurtBeforeLate || (hurt && justDashBot.lateTick < 0);
                if (hurt && justDashBot.lateTick >= 0 && lateHitTick < 0) {
                    lateHitTick = tick;
                }
                auto at = [tick](int from, int after) { return from >= 0 && tick == from + after; };
                // 잔상은 히트스톱 동안 줄지 않으므로 히트스톱이 끝난 틱부터 잰다
                const int stopTicks = loomzero::kTuning.justDashHitstopTicks;
                bool marked = at(justDashBot.nearTick, 0) || at(dodgeTick, 0) || at(dodgeTick, std::max(1, stopTicks / 2)) ||
                              at(justDashBot.lateTick, 0) || at(justDashBot.lateTick, loomzero::kTuning.justDashWindowTicks) ||
                              at(lateHitTick, 0);
                for (int offset : kJustDashGhostOffsets) {
                    marked = marked || at(dodgeTick, stopTicks + offset);
                }
                // 즉시 풀차지: 쥔 충전은 샷 키를 누르기 전까지 쏘지 않고, 누른 틱에 차지샷으로 나간다
                const auto chargedNow =
                    std::count_if(world.Shots().begin(), world.Shots().end(), [](const loomzero::Shot& s) { return s.charged; });
                if (dodgeTick >= 0 && bankTick < 0 && player.charge == 2) {
                    bankTick = tick;
                    bankClean = world.Shots().empty();
                }
                const int pressTick = InstantShotTick(dodgeTick);
                if (at(pressTick, 0)) {
                    instantFired = chargedNow > chargedBefore && player.charge == 0;
                }
                if (at(pressTick, kInstantShotAfter)) {
                    instantFlying = chargedNow > 0 && player.charge == 0;
                }
                marked = marked || at(bankTick, 0) || at(pressTick, kInstantShotAfter);
                capture = marked;
                showBoxes = at(dodgeTick, 0) || at(lateHitTick, 0);
                sceneDone = lateHitTick >= 0;
    }
    void Label(const TickView& v, char* out, std::size_t size) const override {
        loomzero::World& world = v.world;
        const int tick = v.tick;
        const loomzero::Player& player = v.player;
        const char* motion = v.motion;
        // 저스트 대시 장면: 남은 회피 창(dodgeTicks), 남은 성공 무적(dodgeInvulnTicks), 남은 히트스톱, 적 탄 수, 플레이어 체력, 움직임
        std::snprintf(out, size, "t%d win %d inv %d hs %d enemy %zu hp %d ch %d shots %zu%s", tick, player.dodgeTicks,
                      player.dodgeInvulnTicks, world.HitstopTicks(), world.EnemyShots().size(), player.hp, player.charge,
                      world.Shots().size(), motion);
    }
    bool Check(loomzero::World& /*world*/, bool /*sceneDone*/) override {
        bool ok = true;
        // 둘째 대시 뒤의 피격은 창(justDashWindowTicks 번의 판정)이 지난 뒤여야 한다
        const bool lateHit = lateHitTick >= 0 && lateHitTick >= justDashBot.lateTick + loomzero::kTuning.justDashWindowTicks;
        if (dodgeTick < 0 || dodgeCount != 1 || hurtBeforeLate || !lateWindowOpened || !lateHit) {
            std::fprintf(stderr,
                         "justdash 장면: 저스트 대시 성공(%d번, 한 번이어야 한다), 둘째 대시 전까지 체력 유지(%s), 둘째 대시의 창 열림(%s), "
                         "창이 지난 뒤 맞기(%s)가 나오지 않았다(첫 대시 %d, 성공 %d, 둘째 대시 %d, 맞음 %d)\n",
                         dodgeCount, hurtBeforeLate ? "아니오" : "예", lateWindowOpened ? "예" : "아니오", lateHit ? "예" : "아니오",
                         justDashBot.nearTick, dodgeTick, justDashBot.lateTick, lateHitTick);
            ok = false;
        }
        // 즉시 풀차지: JustDodge 이벤트는 히트스톱이 끝난 다음 스크립트 틱에 받는다
        const int expectedBank = dodgeTick >= 0 ? dodgeTick + loomzero::kTuning.justDashHitstopTicks + 1 : -1;
        if (bankTick < 0 || bankTick != expectedBank || !bankClean || !instantFired || !instantFlying) {
            std::fprintf(stderr,
                         "justdash 장면: 히트스톱 다음 틱(%d)에 충전 쥐기(%d), 그때 샷 없음(%s), 누른 틱(%d)에 차지샷 발사와 충전 비움(%s), "
                         "%d 틱 뒤 차지샷 비행(%s)이 나오지 않았다\n",
                         expectedBank, bankTick, bankClean ? "예" : "아니오", InstantShotTick(dodgeTick), instantFired ? "예" : "아니오",
                         kInstantShotAfter, instantFlying ? "예" : "아니오");
            ok = false;
        }
        return ok;
    }

private:
    JustDashBot justDashBot;
    int dodgeTick = -1;             // 처음 저스트 대시에 성공한 틱
    int dodgeCount = 0;             // 저스트 대시에 성공한 횟수
    int lateHitTick = -1;           // 둘째 대시를 누른 뒤 처음 맞은 틱
    bool lateWindowOpened = false;  // 둘째 대시에서 회피 창이 열렸는지
    bool hurtBeforeLate = false;    // 둘째 대시를 누르기 전에 체력이 줄었는지
    int bankTick = -1;              // 성공 뒤 충전이 처음 다 모인 상태(charge 2)가 된 틱
    bool bankClean = false;         // 그 틱에 플레이어 샷이 하나도 없었는지(샷 키를 누르지 않았다)
    bool instantFired = false;      // 샷 키를 누른 틱에 차지샷이 새로 나가고 충전이 비었는지
    bool instantFlying = false;     // 그 kInstantShotAfter 틱 뒤에 차지샷이 날아가고 충전이 비어 있는지
};

class MarkScene final : public Scene {
public:
    int TickLimit() const override { return kMarkTickLimit; }
    std::string_view FixedRoomName() const override { return "Mark"; }
    std::string_view FixedRoomText() const override { return kMarkRoomText; }
    bool Setup(loomzero::World& world) override {
        loomzero::MutableTuning().markBurst = true;
        loomzero::PracticeSettings& settings = world.MutablePractice();
        settings.dummyFire = loomzero::DummyFire::None;
        settings.dummyHp = kMarkDummyHp;
        return true;
    }
    loomzero::Input Bot(loomzero::World& world, int tick, float /*lastX*/) override { return markBot.Next(world, tick); }
    void AfterStep(const TickView& v, TickResult& r) override {
        loomzero::World& world = v.world;
        const int tick = v.tick;
        const int markBefore = v.markBefore;
        bool& capture = r.capture;
        bool& showBoxes = r.showBoxes;
        bool& sceneDone = r.sceneDone;
                // 격발은 효과음으로 센다. 효과음 대기열은 넘치면 버리므로 틱마다 비워 이번 틱 것만 본다
                const std::vector<loomzero::Sfx> sfx = world.ConsumeSfxEvents();
                const bool burst = std::find(sfx.begin(), sfx.end(), loomzero::Sfx::MarkBurst) != sfx.end();
                const loomzero::Mob* dummy = FirstMob(world);
                const int markNow = dummy != nullptr ? dummy->markTicks : 0;
                // 차지샷이 건 틱에는 표식이 markTicks 로 가득 차 있다(효과 틱이 샷보다 먼저 돈다)
                const bool marked = markBefore < markNow && markNow == loomzero::kTuning.markTicks;
                if (burst && burstTick < 0 && markTick >= 0) {
                    burstTick = tick;
                    const std::vector<loomzero::DamageRecord>& log = world.DamageLog();
                    burstDamage = std::any_of(log.begin(), log.end(), [&world](const loomzero::DamageRecord& r) {
                        return r.source == loomzero::DamageSource::Mark && r.tick == world.TickCount();
                    });
                }
                if (marked && markTick < 0) {
                    markTick = tick;
                } else if (marked && burstTick >= 0 && remarkTick < 0) {
                    remarkTick = tick;
                }
                if (remarkTick >= 0 && blinkTick < 0 && markNow > 0 && markNow * 3 < loomzero::kTuning.markTicks) {
                    blinkTick = tick;
                }
                if (remarkTick >= 0 && goneTick < 0 && markBefore > 0 && markNow == 0) {
                    goneTick = tick;
                }
                auto at = [tick](int from, int after) { return from >= 0 && tick == from + after; };
                const int burstStop = burstTick >= 0 ? burstTick + loomzero::kTuning.markBurstHitstopTicks : -1;
                bool shot = at(burstTick, 0) || at(goneTick, kMarkGoneAfter);
                for (int offset : kMarkOffsets) {
                    shot = shot || at(markTick, offset);
                }
                for (int offset : kBurstOffsets) {
                    shot = shot || at(burstStop, offset);
                }
                for (int offset : kMarkBlinkOffsets) {
                    shot = shot || at(blinkTick, offset);
                }
                capture = shot;
                showBoxes = at(markTick, 0) || at(burstTick, 0);
                sceneDone = goneTick >= 0 && tick >= goneTick + kMarkGoneAfter;
    }
    void Label(const TickView& v, char* out, std::size_t size) const override {
        loomzero::World& world = v.world;
        const int tick = v.tick;
        const std::string& tag = v.tag;
        const loomzero::Player& player = v.player;
        const char* motion = v.motion;
        // 표식 장면: 표적의 표식 남은 틱과 체력, 버스터 충전 단계, 베는 중이면 태그, 움직임
        const loomzero::Mob* dummy = FirstMob(world);
        std::snprintf(out, size, "t%d mark %d dummy %d charge %d %s%s", tick, dummy ? dummy->markTicks : -1,
                      dummy ? dummy->hp : -1, player.charge, world.IsSwinging() ? tag.c_str() : "-", motion);
    }
    bool Check(loomzero::World& /*world*/, bool /*sceneDone*/) override {
        bool ok = true;
        // 효과 틱은 히트스톱 동안 멈추므로 다시 건 표식은 그 틱의 차지샷 히트스톱만큼 늦게, markTicks 틱 뒤에 꺼져야 한다
        const int expectedGone =
            remarkTick >= 0 ? remarkTick + loomzero::kTuning.chargedShotHitstopTicks + loomzero::kTuning.markTicks : -1;
        if (markTick < 0 || burstTick < 0 || !burstDamage || remarkTick < 0 || goneTick != expectedGone) {
            std::fprintf(stderr,
                         "mark 장면: %d 틱 안에 표식 걸기(%d), 격발(%d, Mark 피해 %s), 다시 걸기(%d), 정한 틱(%d)에 꺼지기(%d)가 나오지 않았다\n",
                         kMarkTickLimit, markTick, burstTick, burstDamage ? "있음" : "없음", remarkTick, expectedGone, goneTick);
            ok = false;
        }
        return ok;
    }

private:
    MarkBot markBot;
    int markTick = -1;           // 첫 표식이 걸린 틱
    int burstTick = -1;          // 첫 격발 틱(MarkBurst 소리)
    bool burstDamage = false;    // 격발 틱에 Mark 피해 기록이 생겼는지
    int remarkTick = -1;         // 격발 뒤 다시 표식이 걸린 틱
    int blinkTick = -1;          // 다시 건 표식이 깜빡이는 구간에 든 틱
    int goneTick = -1;           // 다시 건 표식이 꺼진 틱
};

}  // namespace

std::unique_ptr<Scene> MakeDodgeScene(std::string_view name) {
    if (name == "justdash") {
        return std::make_unique<JustDashScene>();
    }
    if (name == "mark") {
        return std::make_unique<MarkScene>();
    }
    return nullptr;
}

}  // namespace capture
