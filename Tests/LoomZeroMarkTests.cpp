// LoomZero 표식·충전 테스트: 차지샷 표식 걸기, 땅 3타 격발과 1·2타의 표식 유지, 공중·대시 베기, 만료·토글, 충전과 베기·피격, 즉시 풀차지

#include "LoomZeroTestSupport.h"

using namespace loomzero_test;

namespace {

// --- 표식 격발 ---

// 첫 살아 있는 잡몹의 표식 남은 틱. 잡몹이 없으면 -1
int FirstMobMark(const loomzero::World& world) { return LiveMobs(world) == 0 ? -1 : (*world.Mobs().begin()).markTicks; }

// 이번 틱(TickCount)에 남은 피해 기록(남은 순서)
std::vector<loomzero::DamageRecord> DamageThisTick(const loomzero::World& world) {
    std::vector<loomzero::DamageRecord> out;
    for (const loomzero::DamageRecord& r : world.DamageLog()) {
        if (r.tick == world.TickCount()) {
            out.push_back(r);
        }
    }
    return out;
}

// 피해 기록이 출처 source 한 건뿐인지
bool OnlyDamage(const std::vector<loomzero::DamageRecord>& log, DamageSource source) {
    return log.size() == 1 && log[0].source == source;
}

// 실패 메시지용 피해 기록 목록("Saber 2, Mark 4" 꼴)
std::string DamageList(const std::vector<loomzero::DamageRecord>& log) {
    std::string out;
    for (const loomzero::DamageRecord& r : log) {
        const char* name = "Debug";
        switch (r.source) {
            case DamageSource::Shot: name = "Shot"; break;
            case DamageSource::ChargedShot: name = "ChargedShot"; break;
            case DamageSource::Saber: name = "Saber"; break;
            case DamageSource::Mark: name = "Mark"; break;
            case DamageSource::Debug: break;
        }
        out += (out.empty() ? "" : ", ") + std::string(name) + " " + std::to_string(r.damage);
    }
    return out;
}

// 베기 피해 damage 가 거는 세이버 히트스톱
int SaberHitstop(int damage) { return kTuning.saberHitstopTicks + damage * kTuning.saberHitstopPerDamage; }

// 표식 시험 배치. 실제 Player 스크립트와 시트에 walker 잡몹을 붙여 kSlashRoom(플레이어 바로 앞에 잡몹이 붙어 선다)에 띄운다.
// 끝나면 플레이어는 잡몹 쪽(오른쪽)을 보고 서 있다
bool MakeMarkWorld(loomzero::World& world, std::string& reason, std::string_view walker = kDummyWalkerScript) {
    if (!MakeSlashWorld(world, kSlashRoom, reason, walker)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1 || world.PlayerState().body.facing != 1) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 잡몹이 하나 나오지 않았거나 잡몹 쪽을 보지 않는다";
        return false;
    }
    return true;
}

// 샷 키를 누르고(그 틱에 일반 샷이 나간다) 차지가 다 찰 때까지 누르고 있는다. 틱을 돌릴 때마다 afterStep() 을 부르고 거짓이면 멈춘다.
// 다 찼으면 true
template <typename AfterStep>
bool ChargeShotKey(loomzero::World& world, AfterStep&& afterStep) {
    world.Step(PressShot());
    if (!afterStep()) {
        return false;
    }
    for (int t = 0; t < kTickLimit && world.PlayerState().charge < 2; ++t) {
        world.Step(HoldShot());
        if (!afterStep()) {
            return false;
        }
    }
    return world.PlayerState().charge >= 2;
}

// 바로 앞 잡몹에 차지샷을 맞혀 표식을 건다. 뗀 틱에 차지샷이 맞히고 잡몹이 살아남아 표식이 markTicks 로 걸렸는지 보고, 차지샷의 히트스톱과
// 흔들림, 발사 간격이 끝날 때까지 돌린다(뒤에 보는 히트스톱·흔들림이 격발 몫만 남고, 다음에 누른 샷이 그 틱에 나가게)
bool MarkFirstMob(loomzero::World& world, std::string& reason) {
    if (!ChargeShotKey(world, [] { return true; })) {
        reason = "검사 배치가 틀렸다: 샷 차지가 다 차지 않았다";
        return false;
    }
    world.Step(Hold(0));
    if (!OnlyDamage(DamageThisTick(world), DamageSource::ChargedShot) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: 뗀 틱에 차지샷이 바로 앞 잡몹을 맞히지 않았거나 잡몹이 쓰러졌다";
        return false;
    }
    if (FirstMobMark(world) != kTuning.markTicks) {
        reason = "차지샷에 맞고 살아남은 잡몹에 그 틱 표식이 markTicks 로 걸리지 않았다 (" + std::to_string(FirstMobMark(world)) + ")";
        return false;
    }
    for (int t = 0; t < kTickLimit && (world.HitstopTicks() > 0 || world.Shake().Active() || world.PlayerState().fireCooldownTicks > 0); ++t) {
        world.Step(Hold(0));
    }
    if (FirstMobMark(world) <= 0) {
        reason = "검사 배치가 틀렸다: 차지샷의 히트스톱·흔들림·발사 간격이 끝나기 전에 표식이 다 지났다";
        return false;
    }
    return true;
}

// 베기가 잡몹에 처음 피해를 준 틱의 모습
struct BurstStep {
    int damage = 0;                           // 그 베기의 피해(swing.damage)
    int saberHitstop = 0;                     // 그 베기 피해가 거는 세이버 히트스톱
    int hpBefore = 0;                         // 그 틱 전 잡몹 체력
    int hpAfter = -1;                         // 그 틱 뒤 잡몹 체력. 쓰러졌으면 -1
    int mark = -1;                            // 그 틱 뒤 표식 남은 틱. 쓰러졌으면 -1
    int instance = -1;                        // 벤 잡몹의 인스턴스 번호
    int hitstop = 0;                          // 그 틱 뒤 남은 히트스톱
    int facing = 0;                           // 그 틱 뒤 플레이어가 보는 쪽
    bool shake = false;                       // 그 틱에 약한 흔들림이 새로 걸렸는지
    bool shaking = false;                     // 그 틱 뒤 화면이 흔들리고 있는지
    loomzero::HitBox hurt;                    // 그 틱 전 잡몹 피격 판정(서 있는 잡몹이라 그 틱 판정 자리와 같다)
    std::vector<loomzero::Sfx> sfx;           // 그 틱에 난 효과음
    std::vector<loomzero::DamageRecord> log;  // 그 틱 피해 기록(남은 순서)
    std::vector<loomzero::HitSpark> bursts;   // 그 틱에 생긴 격발 불꽃
};

// 바로 앞 잡몹이 처음 피해를 입은 틱까지 돌린다. 베는 중이 아니면 베기를 눌러 1타로 시작하고, 베는 중이면(ComboToFinish 로 3타를 띄운 뒤)
// 누르지 않고 그 베기를 잇는다. hitstopOffset 이 있으면 맞기 전에 markBurstHitstopTicks 를 그 베기의 세이버 히트스톱 + offset(1 이상)으로
// 바꾼다(부른 쪽이 TuningGuard 를 든다)
bool SlashUntilMobHit(loomzero::World& world, BurstStep& out, std::string& reason, const int* hitstopOffset = nullptr) {
    const loomzero::Player& player = world.PlayerState();
    const bool press = !world.IsSwinging();
    loomzero::Input input = press ? PressAttack() : Hold(0);
    const auto readSwing = [&] {
        out.damage = player.swing.damage;
        out.saberHitstop = SaberHitstop(out.damage);
        if (hitstopOffset != nullptr) {
            loomzero::MutableTuning().markBurstHitstopTicks = std::max(1, out.saberHitstop + *hitstopOffset);
        }
    };
    if (!press) {
        readSwing();
    }
    for (int t = 0; t < kTickLimit; ++t) {
        if (LiveMobs(world) != 1) {
            reason = "검사 배치가 틀렸다: 벨 잡몹이 하나가 아니다";
            return false;
        }
        const loomzero::Mob& mob = *world.Mobs().begin();
        const loomzero::HitBox hurt = world.MobHurtBox(mob);
        const int hp = mob.hp;
        const int instance = mob.instance;
        std::vector<loomzero::Sfx> sfx = StepSfx(world, input);
        input = Hold(0);
        std::vector<loomzero::DamageRecord> log = DamageThisTick(world);
        if (t == 0 && press) {
            if (!world.IsSwinging() || player.swing.damage <= 0) {
                reason = "검사 배치가 틀렸다: 공격을 누른 틱에 베기가 시작되지 않았다";
                return false;
            }
            if (!log.empty() && hitstopOffset != nullptr) {
                reason = "검사 배치가 틀렸다: 베기를 누른 틱에 맞아 격발 히트스톱을 바꿀 틈이 없다";
                return false;
            }
            readSwing();
        }
        if (log.empty()) {
            if (!world.IsSwinging()) {
                reason = "검사 배치가 틀렸다: 베기가 바로 앞 잡몹에 닿지 않고 끝났다";
                return false;
            }
            continue;
        }
        out.hurt = hurt;
        out.hpBefore = hp;
        out.instance = instance;
        out.sfx = std::move(sfx);
        out.log = std::move(log);
        out.hpAfter = LiveMobs(world) == 1 ? FirstMobHp(world) : -1;
        out.mark = FirstMobMark(world);
        out.hitstop = world.HitstopTicks();
        out.facing = player.body.facing;
        out.shake = ShakeStarted(world.Shake(), kTuning.shakeLightPx, kTuning.shakeLightTicks);
        out.shaking = world.Shake().Active();
        out.bursts = NewSparks(world, loomzero::HitSparkKind::MarkBurst);
        return true;
    }
    reason = "검사 배치가 틀렸다: 베기가 잡몹을 맞히지 않았다";
    return false;
}

// 표식이 터지지 않은 베기 명중의 표식 규칙: 그 틱의 기록은 그 베기 피해의 Saber 하나이고 격발 불꽃·MarkBurst 소리가 없다. 표식은
// 그 틱 효과 단계에서 하나 준 값(히트스톱으로 멈춘 틱이면 그대로)이고, 그 값이 남아 있으면서 extend 면 markHoldTicks 보다 적지 않게 늘어난다.
// before 는 그 틱 전 표식, frozen 은 그 틱이 히트스톱으로 멈춘 틱이었는지다
bool CheckMarkKept(int before, bool frozen, bool extend, int damage, const std::vector<loomzero::DamageRecord>& log,
                   const std::vector<loomzero::Sfx>& sfx, size_t bursts, int after, const std::string& what, std::string& reason) {
    if (!OnlyDamage(log, DamageSource::Saber) || log[0].damage != damage || CountSfx(sfx, loomzero::Sfx::MarkBurst) != 0 || bursts != 0) {
        reason = what + " 이(가) 표식이 남은 잡몹을 맞힌 틱에 표식이 터졌다 (" + DamageList(log) + "): " + SfxList(sfx);
        return false;
    }
    const int decayed = frozen ? before : std::max(before - 1, 0);
    const int expect = extend && decayed > 0 ? std::max(decayed, kTuning.markHoldTicks) : decayed;
    if (after != expect) {
        reason = what + " 이(가) 맞힌 틱 뒤 표식이 " + std::to_string(expect) + " 이 아니다 (전 " + std::to_string(before) + ", 뒤 " +
                 std::to_string(after) + ")";
        return false;
    }
    return true;
}

// 땅 3연타를 눌러 3타(kComboFinishTag)가 시작된 틱까지 돌린다. 그동안 1·2타가 바로 앞 잡몹을 맞힌 틱마다 표식이 터지지 않고
// markHoldTicks 까지 늘어나는지(CheckMarkKept) 보고, 늘어나 전보다 커진 횟수를 extended 에 더한다. 3타는 아직 맞히지 않은 채 돌려준다
bool ComboToFinish(loomzero::World& world, std::string& reason, int* extended = nullptr) {
    const loomzero::Player& player = world.PlayerState();
    ComboInput combo;
    for (int t = 0; t < kTickLimit; ++t) {
        const int before = FirstMobMark(world);
        const bool frozen = world.HitstopTicks() > 0;
        const loomzero::Input input = combo.Next(world);
        const std::vector<loomzero::Sfx> sfx = StepSfx(world, input);
        combo.Observe(world);
        const std::vector<loomzero::DamageRecord> log = DamageThisTick(world);
        if (world.IsSwinging() && player.swing.tag == loomzero::kComboFinishTag) {
            if (!log.empty() || combo.tags != std::vector<std::string>{"slash1", "slash2", std::string(loomzero::kComboFinishTag)}) {
                reason = "검사 배치가 틀렸다: 1·2타를 거쳐 3타가 맞기 전에 멈추지 못했다";
                return false;
            }
            return true;
        }
        if (log.empty()) {
            continue;
        }
        if (LiveMobs(world) != 1 || !loomzero::IsComboLeadTag(player.swing.tag)) {
            reason = "검사 배치가 틀렸다: 3타 전의 피해가 1·2타가 아니거나 잡몹이 쓰러졌다";
            return false;
        }
        const int after = FirstMobMark(world);
        if (!CheckMarkKept(before, frozen, true, player.swing.damage, log, sfx, NewSparks(world, loomzero::HitSparkKind::MarkBurst).size(), after,
                           player.swing.tag, reason)) {
            return false;
        }
        if (extended != nullptr && after > before) {
            ++*extended;
        }
    }
    reason = "검사 배치가 틀렸다: 3타가 시작되지 않았다";
    return false;
}

// 격발 없이 베기만 맞은 틱인지: 기록은 그 베기 피해의 Saber 하나이고 체력도 그만큼만 줄며, 격발 불꽃·MarkBurst 소리·흔들림이 없고
// 명중 소리는 SaberHit 하나, 히트스톱은 세이버 몫이다
bool PlainSlashHit(const BurstStep& b) {
    return OnlyDamage(b.log, DamageSource::Saber) && b.log[0].damage == b.damage && b.hpAfter == b.hpBefore - b.damage && b.bursts.empty() &&
           CountSfx(b.sfx, loomzero::Sfx::MarkBurst) == 0 && CountSfx(b.sfx, loomzero::Sfx::SaberHit) == 1 && b.hitstop == b.saberHitstop &&
           !b.shaking;
}

// 격발 불꽃 하나가 피격 판정 가운데에 플레이어가 보는 쪽(오른쪽)으로 남았고, 히트스톱이 세이버 히트스톱과 markBurstHitstopTicks 가운데
// 긴 쪽이며 약한 흔들림이 걸렸는지
bool CheckBurstEffects(const BurstStep& b, const std::string& what, std::string& reason) {
    if (b.bursts.size() != 1 || b.facing != 1 || !SparkAt(b.bursts[0], b.hurt, b.hurt.x, b.hurt.y, b.facing)) {
        reason = what + ": 격발 불꽃이 피격 판정 가운데에 플레이어가 보는 쪽으로 하나 남지 않았다 (" + std::to_string(b.bursts.size()) + " 개)";
        return false;
    }
    const int expect = std::max(b.saberHitstop, kTuning.markBurstHitstopTicks);
    if (b.hitstop != expect || !b.shake) {
        reason = what + ": 히트스톱이 세이버 히트스톱과 markBurstHitstopTicks 가운데 긴 쪽(" + std::to_string(expect) + ")이 아니거나 약한 흔들림이 " +
                 "걸리지 않았다 (" + std::to_string(b.hitstop) + ")";
        return false;
    }
    return true;
}

// 살아남은 표식 잡몹의 격발 틱인지: 기록은 Saber(베기 피해) 다음 Mark(markBurstDamage) 이고 체력이 둘의 합만큼 줄며 표식은 0 이다.
// 소리는 MarkBurst 와 베기 명중 SaberHit 만 하나씩 나고 Mark 몫의 명중 소리는 없다
bool CheckBurst(const BurstStep& b, const std::string& what, std::string& reason) {
    const int burst = kTuning.markBurstDamage;
    if (b.log.size() != 2 || b.log[0].source != DamageSource::Saber || b.log[0].damage != b.damage || b.log[1].source != DamageSource::Mark ||
        b.log[1].damage != burst || b.log[0].mobInstance != b.instance || b.log[1].mobInstance != b.instance) {
        reason = what + ": 표식 잡몹을 벤 틱의 피해 기록이 그 잡몹의 Saber(베기 피해) 다음 Mark(markBurstDamage) 가 아니다 (" + DamageList(b.log) + ")";
        return false;
    }
    if (b.hpAfter != b.hpBefore - b.damage - burst || b.mark != 0) {
        reason = what + ": 체력이 베기 피해와 격발 피해의 합만큼 줄지 않았거나 표식이 남았다 (표식 " + std::to_string(b.mark) + ")";
        return false;
    }
    if (CountSfx(b.sfx, loomzero::Sfx::MarkBurst) != 1 || CountSfx(b.sfx, loomzero::Sfx::SaberHit) != 1 || CountSfx(b.sfx, loomzero::Sfx::ShotHit) != 0 ||
        CountSfx(b.sfx, loomzero::Sfx::Explode) != 0) {
        reason = what + ": 격발 틱에 MarkBurst 소리와 베기 명중 SaberHit 만 하나씩 나지 않았다: " + SfxList(b.sfx);
        return false;
    }
    return CheckBurstEffects(b, what, reason);
}

// 일반 샷은 표식을 걸지 않는다. 차지샷에 맞고 살아남은 잡몹에는 그 틱에 markTicks 표식이 걸리고, 차지샷 히트스톱 동안은 줄지 않다가 그 뒤
// 틱마다 하나씩 줄어 markTicks 틱 뒤 0 이 된다. 다 지난 뒤에도, 남아 있는 동안에도 다시 차지샷을 맞히면 처음 값으로 돌아가고, 그 사이 맞힌
// 일반 샷은 표식을 건드리지 않는다. 막는 잡몹에 튕긴 차지샷은 표식을 걸지 않는다
bool RunMarkApplyTest(std::string& reason) {
    const int full = kTuning.markTicks;
    if (full < 2 || kTuning.chargedShotHitstopTicks < 1) {
        reason = "검사 배치가 틀렸다: 표식 틱이 두 틱보다 짧거나 차지샷 히트스톱이 없다";
        return false;
    }
    {
        loomzero::World world;
        if (!MakeMarkWorld(world, reason)) {
            return false;
        }
        // (가) 누른 틱의 일반 샷이 맞혀도, 모으는 동안에도 표식이 없다
        bool pressed = false;
        if (!ChargeShotKey(world, [&] {
                if (!pressed) {
                    pressed = true;
                    if (!OnlyDamage(DamageThisTick(world), DamageSource::Shot)) {
                        reason = "검사 배치가 틀렸다: 샷 키를 누른 틱에 일반 샷이 바로 앞 잡몹을 맞히지 않았다";
                        return false;
                    }
                }
                if (FirstMobMark(world) != 0) {
                    reason = "일반 샷에 맞은 잡몹에 표식이 걸렸다";
                    return false;
                }
                return true;
            })) {
            reason = reason.empty() ? "검사 배치가 틀렸다: 샷 차지가 다 차지 않았다" : reason;
            return false;
        }
        // (나) 차지샷: 그 틱에 처음 값, 히트스톱 동안 그대로, 그 뒤 틱마다 하나씩 줄어 full 틱 뒤 0
        world.Step(Hold(0));
        if (!OnlyDamage(DamageThisTick(world), DamageSource::ChargedShot) || LiveMobs(world) != 1 || world.HitstopTicks() == 0) {
            reason = "검사 배치가 틀렸다: 뗀 틱에 차지샷이 바로 앞 잡몹을 맞히고 히트스톱을 걸지 않았거나 잡몹이 쓰러졌다";
            return false;
        }
        if (FirstMobMark(world) != full) {
            reason = "차지샷에 맞고 살아남은 잡몹에 그 틱 표식이 markTicks 로 걸리지 않았다 (" + std::to_string(FirstMobMark(world)) + ")";
            return false;
        }
        for (int t = 0; t < kTickLimit && world.HitstopTicks() > 0; ++t) {
            world.Step(Hold(0));
            if (FirstMobMark(world) != full) {
                reason = "차지샷 히트스톱 동안 표식이 줄었다 (" + std::to_string(FirstMobMark(world)) + ")";
                return false;
            }
        }
        for (int k = 1; k <= full; ++k) {
            world.Step(Hold(0));
            if (world.HitstopTicks() != 0 || FirstMobMark(world) != full - k) {
                reason = "히트스톱이 끝난 뒤 표식이 틱마다 하나씩 줄지 않았다 (" + std::to_string(k) + " 틱째 " + std::to_string(FirstMobMark(world)) + ")";
                return false;
            }
        }
        for (int t = 0; t < kStayTicks; ++t) {
            world.Step(Hold(0));
            if (FirstMobMark(world) != 0) {
                reason = "0 이 된 표식이 다시 생겼다";
                return false;
            }
        }
        // (다) 다 지난 뒤 다시 맞힌 차지샷은 처음 값으로 건다
        if (!MarkFirstMob(world, reason)) {
            return false;
        }
        // (라) 남은 표식 위에서: 누른 틱에 맞힌 일반 샷과 모으는 동안은 틱마다 하나씩 줄 뿐이고, 다시 맞힌 차지샷은 처음 값으로 되돌린다
        int expect = FirstMobMark(world);
        pressed = false;
        if (!ChargeShotKey(world, [&] {
                if (!pressed) {
                    pressed = true;
                    if (!OnlyDamage(DamageThisTick(world), DamageSource::Shot)) {
                        reason = "검사 배치가 틀렸다: 샷 키를 다시 누른 틱에 일반 샷이 바로 앞 잡몹을 맞히지 않았다";
                        return false;
                    }
                }
                expect = std::max(expect - 1, 0);
                if (world.HitstopTicks() != 0 || FirstMobMark(world) != expect) {
                    reason = "표식이 남은 잡몹이 일반 샷을 맞거나 샷을 모으는 동안 표식이 틱마다 하나씩 줄지 않았다 (" + std::to_string(FirstMobMark(world)) +
                             ", 기대 " + std::to_string(expect) + ")";
                    return false;
                }
                return true;
            })) {
            reason = reason.empty() ? "검사 배치가 틀렸다: 샷 차지가 다시 다 차지 않았다" : reason;
            return false;
        }
        if (expect <= 0) {
            reason = "검사 배치가 틀렸다: 샷을 다시 모으는 동안 표식이 다 지났다";
            return false;
        }
        world.Step(Hold(0));
        if (!OnlyDamage(DamageThisTick(world), DamageSource::ChargedShot) || FirstMobMark(world) != full) {
            reason = "표식이 남은 잡몹에 다시 맞힌 차지샷이 표식을 처음 값으로 되돌리지 않았다 (" + std::to_string(expect) + " 에서 " +
                     std::to_string(FirstMobMark(world)) + ")";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    // (마) 막는 잡몹에 튕긴 차지샷
    loomzero::World world;
    if (!MakeMarkWorld(world, reason, kGuardedWalkerScript) || !(*world.Mobs().begin()).guarded) {
        reason = reason.empty() ? "검사 배치가 틀렸다: 잡몹이 막고 있지 않다" : reason;
        return false;
    }
    const int hp0 = FirstMobHp(world);
    if (!ChargeShotKey(world, [] { return true; })) {
        reason = "검사 배치가 틀렸다: 샷 차지가 다 차지 않았다";
        return false;
    }
    const std::vector<loomzero::Sfx> ev = StepSfx(world, Hold(0));
    const bool deflected = std::any_of(world.Shots().begin(), world.Shots().end(), [](const loomzero::Shot& s) { return s.charged && s.deflected; });
    if (CountSfx(ev, loomzero::Sfx::Deflect) != 1 || !deflected) {
        reason = "검사 배치가 틀렸다: 뗀 틱에 차지샷이 막는 잡몹에 튕기지 않았다: " + SfxList(ev);
        return false;
    }
    for (int t = 0; t <= kStayTicks; ++t) {
        if (FirstMobMark(world) != 0 || FirstMobHp(world) != hp0 || !world.DamageLog().empty()) {
            reason = "막는 잡몹에 튕긴 차지샷이 표식을 걸었거나 피해를 주었다";
            return false;
        }
        world.Step(Hold(0));
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 표식이 남은 잡몹을 땅 3타(kComboFinishTag)가 베면 표식이 터진다. 그 틱 피해 기록은 Saber(베기 피해) 다음 Mark(markBurstDamage) 이고
// 체력이 둘의 합만큼 줄며 표식은 0 이 된다. 격발 불꽃 하나(피격 판정 가운데, 플레이어가 보는 쪽)와 MarkBurst 소리 하나, 베기 명중 SaberHit 하나만 나고 Mark 몫의 명중 소리는
// 없다. 히트스톱은 세이버 히트스톱과 markBurstHitstopTicks 가운데 긴 쪽이고 약한 흔들림이 걸린다. 같은 베기의 남은 프레임이나 다음 베기에서는
// 다시 터지지 않는다
bool RunMarkBurstTest(std::string& reason) {
    {
        loomzero::World world;
        if (!MakeMarkWorld(world, reason) || !MarkFirstMob(world, reason)) {
            return false;
        }
        BurstStep b;
        if (!ComboToFinish(world, reason) || !SlashUntilMobHit(world, b, reason) || !CheckBurst(b, "기본 튜닝", reason)) {
            return false;
        }
        // 히트스톱으로 멈춘 틱에는 불꽃 틱도 줄지 않아 격발 틱의 불꽃이 새것처럼 보이므로, 멈추지 않은 틱에서만 새 불꽃을 본다
        for (int t = 0; t < kTickLimit && world.IsSwinging(); ++t) {
            const bool frozen = world.HitstopTicks() > 0;
            const std::vector<loomzero::Sfx> ev = StepSfx(world, Hold(0));
            if (CountSfx(ev, loomzero::Sfx::MarkBurst) != 0 || (!frozen && !NewSparks(world, loomzero::HitSparkKind::MarkBurst).empty()) ||
                !DamageThisTick(world).empty()) {
                reason = "같은 베기의 남은 프레임에 표식이 다시 터졌거나 잡몹이 또 맞았다: " + SfxList(ev);
                return false;
            }
        }
        // 3타 상태를 벗어날 때까지 서 있다가 다시 3연타를 한다
        for (int t = 0; t < kStayTicks / 4; ++t) {
            world.Step(Hold(0));
        }
        BurstStep again;
        if (!ComboToFinish(world, reason) || !SlashUntilMobHit(world, again, reason)) {
            return false;
        }
        if (!PlainSlashHit(again) || again.mark != 0) {
            reason = "터진 표식이 다음 베기에 다시 터졌다 (" + DamageList(again.log) + "): " + SfxList(again.sfx);
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    // 히트스톱은 긴 쪽이다: markBurstHitstopTicks 를 그 베기의 세이버 히트스톱보다 한 틱 길게·짧게 바꿔 본다
    for (const int offset : {1, -1}) {
        const TuningGuard guard;
        loomzero::World world;
        BurstStep b;
        if (!MakeMarkWorld(world, reason) || !MarkFirstMob(world, reason) || !ComboToFinish(world, reason) || !SlashUntilMobHit(world, b, reason, &offset) ||
            !CheckBurst(b, offset > 0 ? "격발 히트스톱이 세이버보다 긴 튜닝" : "격발 히트스톱이 세이버보다 짧은 튜닝", reason)) {
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    return true;
}

// 3타에 쓰러진 표식 잡몹도 격발 불꽃·MarkBurst 소리·히트스톱·약한 흔들림은 나지만, 피해 기록은 Saber 하나뿐이고 Mark 피해는 없다.
// 명중 소리 대신 Explode 가 한 번 난다
bool RunMarkBurstKillTest(std::string& reason) {
    loomzero::World world;
    if (!MakeMarkWorld(world, reason) || !MarkFirstMob(world, reason)) {
        return false;
    }
    if (!ComboToFinish(world, reason)) {
        return false;
    }
    world.SetMobHp(FirstLiveMob(world), 1);
    BurstStep b;
    if (!SlashUntilMobHit(world, b, reason)) {
        return false;
    }
    if (b.hpAfter != -1 || LiveMobs(world) != 0) {
        reason = "검사 배치가 틀렸다: 체력 1 인 표식 잡몹이 3타에 쓰러지지 않았다";
        return false;
    }
    if (!OnlyDamage(b.log, DamageSource::Saber) || b.log[0].damage != b.damage) {
        reason = "베기에 쓰러진 표식 잡몹의 피해 기록이 Saber 하나가 아니다 (" + DamageList(b.log) + ")";
        return false;
    }
    if (CountSfx(b.sfx, loomzero::Sfx::MarkBurst) != 1 || CountSfx(b.sfx, loomzero::Sfx::Explode) != 1 ||
        CountSfx(b.sfx, loomzero::Sfx::SaberHit) != 0 || CountSfx(b.sfx, loomzero::Sfx::ShotHit) != 0) {
        reason = "베기에 쓰러진 표식 잡몹에서 MarkBurst 와 Explode 만 하나씩 나지 않았다: " + SfxList(b.sfx);
        return false;
    }
    return CheckBurstEffects(b, "베기에 쓰러진 표식 잡몹", reason) && NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 3타에는 살아남고 격발의 Mark 피해로 쓰러진 표식 잡몹. 그 틱 피해 기록은 Saber 다음 Mark 이고 소리는 SaberHit·MarkBurst·Explode 차례로 나며,
// 잡몹 자리에 폭발이 하나 생기고 격발 불꽃·히트스톱·흔들림도 난다. 쓰러진 잡몹 칸은 같은 틱 끝에 걷혀 칸 수가 준다
bool RunMarkBurstFinishTest(std::string& reason) {
    if (kTuning.markBurstDamage < 1) {
        reason = "검사 배치가 틀렸다: 격발 피해가 없다";
        return false;
    }
    loomzero::World world;
    if (!MakeMarkWorld(world, reason) || !MarkFirstMob(world, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    // 3타가 시작되면 그 베기 피해를 읽어 체력을 베기 피해 + 1 로 맞춘다(3타에는 1 이 남고 격발 피해에 쓰러진다)
    if (!ComboToFinish(world, reason)) {
        return false;
    }
    BurstStep b;
    b.damage = player.swing.damage;
    b.saberHitstop = SaberHitstop(b.damage);
    world.SetMobHp(FirstLiveMob(world), b.damage + 1);
    loomzero::Body body;
    size_t slots = 0;
    for (int t = 0; t < kTickLimit && b.log.empty(); ++t) {
        if (LiveMobs(world) != 1 || !world.IsSwinging()) {
            reason = "검사 배치가 틀렸다: 베기가 바로 앞 잡몹에 닿지 않고 끝났다";
            return false;
        }
        const loomzero::Mob& mob = *world.Mobs().begin();
        b.hurt = world.MobHurtBox(mob);
        b.hpBefore = mob.hp;
        b.instance = mob.instance;
        body = mob.body;
        slots = world.Mobs().Size();
        b.sfx = StepSfx(world, Hold(0));
        b.log = DamageThisTick(world);
    }
    if (b.log.empty() || b.hpBefore != b.damage + 1) {
        reason = "검사 배치가 틀렸다: 베기가 체력을 맞춘 잡몹을 맞히지 않았다";
        return false;
    }
    b.hitstop = world.HitstopTicks();
    b.facing = player.body.facing;
    b.shake = ShakeStarted(world.Shake(), kTuning.shakeLightPx, kTuning.shakeLightTicks);
    b.bursts = NewSparks(world, loomzero::HitSparkKind::MarkBurst);
    if (b.log.size() != 2 || b.log[0].source != DamageSource::Saber || b.log[0].damage != b.damage || b.log[1].source != DamageSource::Mark ||
        b.log[1].damage != kTuning.markBurstDamage || b.log[0].mobInstance != b.instance || b.log[1].mobInstance != b.instance) {
        reason = "베기에 살아남은 표식 잡몹의 피해 기록이 Saber 다음 Mark 가 아니다 (" + DamageList(b.log) + ")";
        return false;
    }
    if (b.sfx != std::vector<loomzero::Sfx>{loomzero::Sfx::SaberHit, loomzero::Sfx::MarkBurst, loomzero::Sfx::Explode}) {
        reason = "격발 피해에 쓰러진 틱의 소리가 SaberHit, MarkBurst, Explode 가 아니다: " + SfxList(b.sfx);
        return false;
    }
    int explosions = 0;
    bool atMob = true;
    for (const loomzero::Explosion& e : world.Explosions()) {
        if (e.ticks == kTuning.explosionTicks) {
            ++explosions;
            atMob = atMob && std::fabs(e.x - body.x) <= kEps && std::fabs(e.y - body.y) <= kEps;
        }
    }
    if (explosions != 1 || !atMob) {
        reason = "격발 피해에 쓰러진 잡몹 자리에 폭발이 하나 생기지 않았다 (" + std::to_string(explosions) + " 개)";
        return false;
    }
    if (LiveMobs(world) != 0 || world.Mobs().Size() != slots - 1) {
        reason = "격발 피해에 쓰러진 잡몹 칸이 같은 틱 끝에 걷히지 않았다 (칸 " + std::to_string(slots) + " 에서 " + std::to_string(world.Mobs().Size()) + ")";
        return false;
    }
    return CheckBurstEffects(b, "격발 피해에 쓰러진 표식 잡몹", reason) && NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 다 지난 표식은 터지지 않는다. 표식이 0 이 된 뒤 3연타하면 1·2타는 표식을 다시 걸지 않고, 3타 기록은 Saber 하나이며 격발 불꽃·MarkBurst
// 소리·흔들림이 없고 히트스톱은 세이버 몫이다
bool RunMarkExpiredTest(std::string& reason) {
    loomzero::World world;
    if (!MakeMarkWorld(world, reason) || !MarkFirstMob(world, reason)) {
        return false;
    }
    for (int t = 0; t < kTickLimit && FirstMobMark(world) > 0; ++t) {
        world.Step(Hold(0));
    }
    if (FirstMobMark(world) != 0) {
        reason = "검사 배치가 틀렸다: 표식이 다 지나지 않았다";
        return false;
    }
    BurstStep b;
    if (!ComboToFinish(world, reason) || !SlashUntilMobHit(world, b, reason)) {
        return false;
    }
    if (!PlainSlashHit(b) || b.mark != 0) {
        reason = "다 지난 표식이 3타에 터졌거나 다시 걸렸다 (" + DamageList(b.log) + "): " + SfxList(b.sfx);
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 기능 토글 markBurst 를 끄면 차지샷이 표식을 걸지 않고 그 잡몹을 3타로 베어도 터지지 않는다. 다시 켜면 차지샷이 표식을 건다(토글이 가르는지 본다)
bool RunMarkToggleTest(std::string& reason) {
    const TuningGuard guard;
    loomzero::World world;
    if (!MakeMarkWorld(world, reason)) {
        return false;
    }
    loomzero::MutableTuning().markBurst = false;
    if (!ChargeShotKey(world, [] { return true; })) {
        reason = "검사 배치가 틀렸다: 샷 차지가 다 차지 않았다";
        return false;
    }
    world.Step(Hold(0));
    if (!OnlyDamage(DamageThisTick(world), DamageSource::ChargedShot) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: 뗀 틱에 차지샷이 바로 앞 잡몹을 맞히지 않았거나 잡몹이 쓰러졌다";
        return false;
    }
    if (FirstMobMark(world) != 0) {
        reason = "markBurst 를 껐는데 차지샷이 표식을 걸었다";
        return false;
    }
    for (int t = 0; t < kTickLimit && (world.HitstopTicks() > 0 || world.Shake().Active()); ++t) {
        world.Step(Hold(0));
    }
    BurstStep b;
    if (!ComboToFinish(world, reason) || !SlashUntilMobHit(world, b, reason)) {
        return false;
    }
    if (!PlainSlashHit(b)) {
        reason = "markBurst 를 끈 채 차지샷을 맞힌 잡몹을 3타로 베었는데 표식이 터졌다 (" + DamageList(b.log) + "): " + SfxList(b.sfx);
        return false;
    }
    // 베기가 끝날 때까지 돌리고 잠깐 서 있다가 다시 쏜다
    for (int t = 0; t < kTickLimit && world.IsSwinging(); ++t) {
        world.Step(Hold(0));
    }
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
    }
    loomzero::MutableTuning().markBurst = true;
    return MarkFirstMob(world, reason) && NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 표식 남은 틱이 markHoldTicks 보다 하나 적어질 때까지 기다린다(그 뒤 맞힌 베기가 표식을 늘렸는지 보이게). 표식이 없거나 markHoldTicks 가
// 2 보다 작으면 거짓
bool WaitMarkBelowHold(loomzero::World& world, std::string& reason) {
    for (int t = 0; t < kTickLimit && FirstMobMark(world) >= kTuning.markHoldTicks; ++t) {
        world.Step(Hold(0));
    }
    if (kTuning.markHoldTicks < 2 || FirstMobMark(world) != kTuning.markHoldTicks - 1) {
        reason = "검사 배치가 틀렸다: 표식 남은 틱이 markHoldTicks - 1 에 머물지 않았다 (" + std::to_string(FirstMobMark(world)) + ")";
        return false;
    }
    return true;
}

// 지금 틱부터 input 을 한 번 주고 Hold(0) 로 돌리며 바로 앞 잡몹이 처음 맞은 틱을 찾아, 그 베기가 표식을 터뜨리지도 늘리지도 않았는지
// (CheckMarkKept, extend 거짓) 본다. 맞힌 베기 태그가 tag 가 아니거나 표식이 지나기 전에 맞히지 못하면 검사 배치가 틀린 것이다
bool CheckSlashKeepsMark(loomzero::World& world, const loomzero::Input& input, std::string_view tag, std::string& reason) {
    const loomzero::Player& player = world.PlayerState();
    loomzero::Input in = input;
    for (int t = 0; t < kTickLimit && FirstMobMark(world) > 0; ++t) {
        const int before = FirstMobMark(world);
        const bool frozen = world.HitstopTicks() > 0;
        const std::vector<loomzero::Sfx> sfx = StepSfx(world, in);
        in = Hold(0, input.jumpHeld);
        const std::vector<loomzero::DamageRecord> log = DamageThisTick(world);
        if (log.empty()) {
            continue;
        }
        if (player.swing.tag != tag || LiveMobs(world) != 1) {
            reason = "검사 배치가 틀렸다: " + std::string(tag) + " 이(가) 아니라 " + player.swing.tag + " 이(가) 잡몹을 맞혔다";
            return false;
        }
        return CheckMarkKept(before, frozen, false, player.swing.damage, log, sfx, NewSparks(world, loomzero::HitSparkKind::MarkBurst).size(),
                             FirstMobMark(world), std::string(tag), reason);
    }
    reason = "검사 배치가 틀렸다: " + std::string(tag) + " 이(가) 표식이 지나기 전에 잡몹을 맞히지 못했다";
    return false;
}

// 표식이 남은 잡몹을 땅 1·2타가 맞히면 터지지 않고(기록은 Saber 하나, 격발 불꽃·MarkBurst 소리 없음), 그 틱 뒤 표식은 효과 단계에서 하나 준
// 값과 markHoldTicks 가운데 큰 쪽이다. 남은 틱이 markHoldTicks 보다 적을 때 1타를 시작하면 늘어나는 것이 보이고, 표식은 3타까지 남아 3타에
// 터진다. 공중 베기와 대시 베기는 표식이 남은 잡몹을 맞혀도 터뜨리지도 늘리지도 않는다
bool RunMarkComboHoldTest(std::string& reason) {
    // (가) 1·2타는 터뜨리지 않고 늘리며, 3타가 터뜨린다
    {
        loomzero::World world;
        if (!MakeMarkWorld(world, reason) || !MarkFirstMob(world, reason) || !WaitMarkBelowHold(world, reason)) {
            return false;
        }
        int extended = 0;
        BurstStep b;
        if (!ComboToFinish(world, reason, &extended)) {
            return false;
        }
        if (extended == 0) {
            reason = "표식 남은 틱이 markHoldTicks 보다 적을 때 맞은 1·2타가 표식을 늘리지 않았다";
            return false;
        }
        if (!SlashUntilMobHit(world, b, reason) || !CheckBurst(b, "1·2타 뒤의 3타", reason)) {
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    // (나) 공중 베기: 잡몹 옆에서 뛰어올라 벤다
    {
        loomzero::World world;
        if (!MakeMarkWorld(world, reason) || !MarkFirstMob(world, reason) || !WaitMarkBelowHold(world, reason)) {
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        world.Step(PressJump());
        if (player.body.grounded) {
            reason = "검사 배치가 틀렸다: 뛰어오르지 않았다";
            return false;
        }
        loomzero::Input air = PressAttack();
        air.jumpHeld = true;
        if (!CheckSlashKeepsMark(world, air, "airslash", reason) || !NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    // (다) 대시 베기: 잡몹 왼쪽 두 칸 떨어진 곳에서 대시한 다음 틱에 벤다
    {
        loomzero::World world;
        if (!MakeMarkWorld(world, reason) || !MarkFirstMob(world, reason)) {
            return false;
        }
        const loomzero::Body& mb = (*world.Mobs().begin()).body;
        const loomzero::Body& pb = world.PlayerState().body;
        PlacePlayer(world, Left(mb) - 2.0f * kTileSize - pb.w, Bottom(mb) - pb.h);
        if (!StepUntilGrounded(world, Hold(0)) || !WaitMarkBelowHold(world, reason)) {
            reason = reason.empty() ? "검사 배치가 틀렸다: 옮긴 자리에서 바닥에 서지 않았다" : reason;
            return false;
        }
        world.Step(PressDash(1));
        if (!CheckSlashKeepsMark(world, PressAttack(1), "dashslash", reason) || !NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    return true;
}

// --- 누름을 받지 않는 상태의 샷 충전 ---

// 플레이어 스크립트의 지금 상태 이름
std::string PlayerScriptState(loomzero::World& world) {
    const loom::Scheduler* sched = world.ScriptScheduler();
    return sched == nullptr ? std::string() : std::string(sched->StateNameOf(world.PlayerState().instance));
}

// 샷 키를 누르고 충전이 다 찰 때까지 누르고 있다가 뗀 모습. 틱 수는 누른 틱을 1 로 센다
struct ChargeRun {
    std::string pressState;            // 누르기 전 플레이어 스크립트 상태
    bool pressFired = false;           // 누른 틱에 일반 샷이 나갔는지(샷 수가 늘었다)
    std::vector<loomzero::Sfx> pressSfx;  // 누른 틱에 난 효과음
    int toStart = -1;                  // 충전이 1(모으는 중)이 된 틱
    int toFull = -1;                   // 충전이 2(다 모음)가 된 틱
    bool releasedCharged = false;      // 뗀 틱에 차지샷이 나가고(ChargedShot 소리, 차지 머즐 플래시) 충전이 풀렸는지
};

// 지금 틱부터 샷 키를 누르고 충전이 2 가 될 때까지 누르고 있다가 뗀다. 충전은 0 에서 1 을 거쳐 2 로만 올라가야 한다
bool HoldShotUntilFull(loomzero::World& world, ChargeRun& out, std::string& reason) {
    const loomzero::Player& player = world.PlayerState();
    out.pressState = PlayerScriptState(world);
    const size_t shots = world.Shots().size();
    out.pressSfx = StepSfx(world, PressShot());
    out.pressFired = world.Shots().size() > shots;
    int last = 0;
    for (int t = 1; t <= kTickLimit; ++t) {
        if (t > 1) {
            world.Step(HoldShot());
        }
        if (player.charge < last || player.charge > last + 1) {
            reason = "샷 키를 누르고 있는 동안 충전이 0, 1, 2 차례로 오르지 않았다 (" + std::to_string(t) + " 틱째 " + std::to_string(last) + " 에서 " +
                     std::to_string(player.charge) + ")";
            return false;
        }
        if (player.charge == 1 && out.toStart < 0) {
            out.toStart = t;
        }
        last = player.charge;
        if (player.charge == 2) {
            out.toFull = t;
            break;
        }
    }
    if (out.toFull < 0) {
        reason = "샷 키를 누르고 있어도 충전이 다 차지 않았다 (누른 상태 " + out.pressState + ")";
        return false;
    }
    // 차지샷은 앞에 잡몹이 있으면 낸 틱에 맞고 사라지므로 샷 수 대신 소리와 머즐 플래시로 본다
    const std::vector<loomzero::Sfx> ev = StepSfx(world, Hold(0));
    out.releasedCharged = CountSfx(ev, loomzero::Sfx::ChargedShot) == 1 && player.muzzleTick == world.TickCount() && player.muzzleCharged &&
                          player.charge == 0;
    return true;
}

// 충전이 서서 누른 기준과 같은 틱에 1·2 가 되고 뗀 틱에 차지샷이 나갔는지
bool SameChargeTiming(const ChargeRun& run, const ChargeRun& base, const std::string& what, std::string& reason) {
    if (run.toStart != base.toStart || run.toFull != base.toFull || !run.releasedCharged) {
        reason = what + ": 누른 틱부터 센 충전이 서서 누른 것과 같은 틱에 1·2 가 되지 않았거나 뗀 틱에 차지샷이 나가지 않았다 (1: " +
                 std::to_string(run.toStart) + "/" + std::to_string(base.toStart) + ", 2: " + std::to_string(run.toFull) + "/" +
                 std::to_string(base.toFull) + ")";
        return false;
    }
    return true;
}

// 베기·밀려남처럼 샷 누름을 받지 않는 상태에서 누른 샷 키도 누르고 있으면 그 틱부터 충전을 센다. 스크립트 충전 상수는 옮겨 적지 않고
// 같은 방에서 서서 누른 기준과 충전이 1·2 가 되는 틱 수를 견준다. 이벤트로 새 상태에 들어간 틱은 update 가 돌지 않아 셈이 한 틱 밀리므로
// 충전하는 동안 공격 누름 같은 입력은 섞지 않는다. 그동안 일어나는 상태 전환(베기 끝, 착지)은 이벤트로 일어나지 않아 셈을 건너뛰지 않는다
//  (가) 서서 누르면 그 틱에 일반 샷과 Shot 소리가 나고, 누르고 있으면 차서 뗀 틱에 차지샷이 나간다(기준)
//  (나) 베기 상자가 켜진 틱에 누르면 그 틱에 일반 샷도 Shot 소리도 없고, 충전은 기준과 같은 틱에 찬다
//  (다) 베기가 끝나 IsSwinging 이 거짓이 된 바로 다음 틱(스크립트는 아직 베기 상태다)에 누르면 기준과 같은 틱에 찬다
bool RunShotChargeSlashTest(std::string& reason) {
    ChargeRun base;
    {
        loomzero::World world;
        if (!MakeSlashWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            reason = reason.empty() ? "검사 배치가 틀렸다: 바닥에 서지 않았다" : reason;
            return false;
        }
        if (!HoldShotUntilFull(world, base, reason)) {
            return false;
        }
        if (!base.pressFired || CountSfx(base.pressSfx, loomzero::Sfx::Shot) != 1 || !base.releasedCharged || base.toStart < 1 ||
            base.toFull <= base.toStart) {
            reason = "서서 누른 샷 키가 그 틱에 일반 샷과 Shot 소리를 내지 않았거나, 누르고 있어도 모으는 중을 거쳐 차서 차지샷이 나가지 않았다: " +
                     SfxList(base.pressSfx);
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    // (나) 베기 상자가 켜진 틱
    {
        loomzero::World world;
        if (!MakeSlashWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            reason = reason.empty() ? "검사 배치가 틀렸다: 바닥에 서지 않았다" : reason;
            return false;
        }
        world.Step(PressAttack());
        loomzero::HitBox box;
        for (int t = 0; t < kTickLimit && world.IsSwinging() && !world.PlayerAttackBox(box); ++t) {
            world.Step(Hold(0));
        }
        if (!world.PlayerAttackBox(box)) {
            reason = "검사 배치가 틀렸다: 베기 상자가 켜지지 않았다";
            return false;
        }
        ChargeRun run;
        if (!HoldShotUntilFull(world, run, reason)) {
            return false;
        }
        if (run.pressState != "Slash1") {
            reason = "검사 배치가 틀렸다: 베기 상자가 켜진 틱에 스크립트가 Slash1 이 아니다 (" + run.pressState + ")";
            return false;
        }
        if (run.pressFired || CountSfx(run.pressSfx, loomzero::Sfx::Shot) != 0) {
            reason = "베는 도중에 누른 샷 키가 그 틱에 일반 샷이나 Shot 소리를 냈다: " + SfxList(run.pressSfx);
            return false;
        }
        if (!SameChargeTiming(run, base, "베는 도중에 누른 샷 키", reason) || !NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    // (다) 베기가 끝난 바로 다음 틱
    loomzero::World world;
    if (!MakeSlashWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
        reason = reason.empty() ? "검사 배치가 틀렸다: 바닥에 서지 않았다" : reason;
        return false;
    }
    world.Step(PressAttack());
    for (int t = 0; t < kTickLimit && world.IsSwinging(); ++t) {
        world.Step(Hold(0));
    }
    if (world.IsSwinging()) {
        reason = "검사 배치가 틀렸다: 베기가 끝나지 않았다";
        return false;
    }
    ChargeRun run;
    if (!HoldShotUntilFull(world, run, reason)) {
        return false;
    }
    if (run.pressState != "Slash1") {
        reason = "검사 배치가 틀렸다: 베기가 끝난 다음 틱에 스크립트가 이미 Slash1 을 나갔다 (" + run.pressState + ")";
        return false;
    }
    return SameChargeTiming(run, base, "베기가 끝난 바로 다음 틱에 누른 샷 키", reason) && NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 맞고 밀려나는 동안(스크립트 Hurt) 누른 샷 키는 일반 샷 없이 그 틱부터 충전을 센다. 서서 누른 기준과 같은 틱에 1·2 가 되고 뗀 틱에 차지샷이
// 나간다(밀려남이 끝나 공중으로 가는 전환과 착지도 셈을 건너뛰지 않는다). 접촉 피해를 주는 잡몹의 왼쪽 끝에 조금 겹쳐 맞고(밀려난 뒤
// 무적이 끝나도 다시 닿지 않는다), 스크립트가 Hurt 에 들어간 뒤 아직 밀려나는 틱에 누른다
bool RunShotChargeHurtTest(std::string& reason) {
    ChargeRun base;
    {
        ShooterOrder order;
        loomzero::World world;
        if (!SetUpJustDash(world, order, 1, reason) || !HoldShotUntilFull(world, base, reason)) {
            return false;
        }
    }
    ShooterOrder order;
    loomzero::World world;
    if (!SetUpJustDash(world, order, 1, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    PlaceHurtBoxLeftOf(world, Left((*world.Mobs().begin()).body), -2.0f);
    world.Step(Hold(0));
    if (player.hp != kTuning.playerMaxHp - 1 || player.hurtTicks <= 0) {
        reason = "검사 배치가 틀렸다: 잡몹에 겹쳤는데 맞지 않았다";
        return false;
    }
    // 맞음 이벤트는 피격 히트스톱이 끝난 뒤 스크립트 틱에서 받으므로 스크립트가 Hurt 에 들어갈 때까지 돌린다
    for (int t = 0; t < kTickLimit && (world.HitstopTicks() > 0 || PlayerScriptState(world) != "Hurt") && player.hurtTicks > 0; ++t) {
        world.Step(Hold(0));
    }
    const int hp = player.hp;
    ChargeRun run;
    if (player.hurtTicks <= 0 || !HoldShotUntilFull(world, run, reason)) {
        reason = reason.empty() ? "검사 배치가 틀렸다: 스크립트가 Hurt 에 들어가기 전에 밀려남이 끝났다" : reason;
        return false;
    }
    if (run.pressState != "Hurt" || player.hp != hp) {
        reason = "검사 배치가 틀렸다: 누른 틱에 스크립트가 Hurt 가 아니었거나 충전하는 동안 또 맞았다 (" + run.pressState + ")";
        return false;
    }
    if (run.pressFired || CountSfx(run.pressSfx, loomzero::Sfx::Shot) != 0) {
        reason = "밀려나는 동안 누른 샷 키가 그 틱에 일반 샷이나 Shot 소리를 냈다: " + SfxList(run.pressSfx);
        return false;
    }
    return SameChargeTiming(run, base, "밀려나는 동안 누른 샷 키", reason) && NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 샷 키를 누른 입력(shotPressed)만 있고 누르고 있음(shotHeld)이 없으면 그 틱에 일반 샷은 나가지만 충전은 세지 않는다. 서서 누르고 있을 때
// 다 차는 틱 수보다 넉넉히 기다려도 충전은 0 이고 차지샷도 없다
bool RunShotPressWithoutHoldTest(std::string& reason) {
    loomzero::World world;
    if (!MakeSlashWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
        reason = reason.empty() ? "검사 배치가 틀렸다: 바닥에 서지 않았다" : reason;
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    loomzero::Input press = Hold(0);
    press.shotPressed = true;
    const size_t shots = world.Shots().size();
    const std::vector<loomzero::Sfx> ev = StepSfx(world, press);
    if (world.Shots().size() != shots + 1 || CountSfx(ev, loomzero::Sfx::Shot) != 1) {
        reason = "누르고 있음 없이 누른 샷 키가 그 틱에 일반 샷을 내지 않았다: " + SfxList(ev);
        return false;
    }
    // 기준: 같은 방에서 서서 누르고 있을 때 다 차는 틱 수
    ChargeRun base;
    {
        loomzero::World ref;
        if (!MakeSlashWorld(ref, kFlatRoom, reason) || !StepUntilGrounded(ref, Hold(0)) || !HoldShotUntilFull(ref, base, reason)) {
            reason = reason.empty() ? "검사 배치가 틀렸다: 기준 충전을 재지 못했다" : reason;
            return false;
        }
    }
    for (int t = 0; t < base.toFull + kStayTicks; ++t) {
        if (player.charge != 0 || ChargedShots(world) != 0) {
            reason = "누르고 있음 없이 누른 샷 키가 충전을 세었다 (" + std::to_string(t) + " 틱 뒤 충전 " + std::to_string(player.charge) + ")";
            return false;
        }
        world.Step(Hold(0));
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// --- 즉시 풀차지 ---

// 샷 키를 누르거나 뗀 틱에 나간 샷. 앞에 잡몹이 있으면 샷이 낸 틱에 맞고 사라질 수 있으므로 샷 수 대신 소리로 센다
struct ShotSfxCount {
    int normal = 0;   // Shot 소리(일반 샷)
    int charged = 0;  // ChargedShot 소리(차지샷)
};

ShotSfxCount StepShotSfx(loomzero::World& world, const loomzero::Input& input) {
    const std::vector<loomzero::Sfx> ev = StepSfx(world, input);
    return {CountSfx(ev, loomzero::Sfx::Shot), CountSfx(ev, loomzero::Sfx::ChargedShot)};
}

// 저스트 대시 성공으로 충전을 쥐는 시험의 모습
struct DodgeCharge {
    int chargeBefore = 0;                  // 성공 직전 버스터 충전 단계
    std::vector<loomzero::Sfx> eventSfx;  // 히트스톱이 끝난 첫 틱(스크립트가 JustDodge 이벤트를 받는 틱)에 난 효과음
};

// 저스트 대시 시험 배치에서 적 탄을 한 발 쏘게 하고 대시로 맞서 저스트 대시에 성공한 뒤, 성공 히트스톱 동안 충전이 그대로이고 샷이
// 나가지 않는지 보며 히트스톱이 끝난 첫 틱까지 돌린다. shotHeld 면 대시를 누를 때 샷 키도 눌러 내내 누르고 있는다. pressInHitstop 이면
// 성공 히트스톱의 첫 틱에 샷 키를 눌러 그 뒤로 누르고 있는다
bool DodgeForCharge(loomzero::World& world, ShooterOrder& order, bool shotHeld, DodgeCharge& out, std::string& reason,
                    bool pressInHitstop = false) {
    order.velocity = kDodgeShotVelocity;
    order.damage = 1;
    FireStep(world, order);
    if (world.EnemyShots().size() != 1) {
        reason = "검사 배치가 틀렸다: 잡몹이 적 탄을 한 발 쏘지 않았다";
        return false;
    }
    const loomzero::EnemyShot fired = world.EnemyShots().front();
    PlaceHurtBoxLeftOf(world, fired.x - fired.radius, DodgeApproachGap());
    DodgeContact c;
    if (!DashUntilContact(world, c, reason, shotHeld)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    if (CountSfx(c.sfx, loomzero::Sfx::Dodge) != 1 || c.hp != kTuning.playerMaxHp || world.HitstopTicks() == 0) {
        reason = "검사 배치가 틀렸다: 대시가 적 탄에 닿아 저스트 대시에 성공하지 않았다: " + SfxList(c.sfx);
        return false;
    }
    out.chargeBefore = c.chargeBefore;
    const int frozen = player.charge;
    loomzero::Input hold = Hold(0);
    hold.shotHeld = shotHeld || pressInHitstop;
    for (int t = 0; t < kTickLimit && world.HitstopTicks() > 0; ++t) {
        const ShotSfxCount frozenShots = StepShotSfx(world, pressInHitstop && t == 0 ? PressShot() : hold);
        if (player.charge != frozen || frozenShots.normal != 0 || frozenShots.charged != 0) {
            reason = "저스트 대시 성공 히트스톱 동안 충전 단계가 바뀌었거나 샷이 나갔다";
            return false;
        }
    }
    out.eventSfx = StepSfx(world, hold);
    return true;
}

// 즉시 풀차지 시험 배치. 저스트 대시 시험과 같은 방·잡몹으로 띄우고 설정을 고친 뒤 샷 키를 누르지 않은 채 저스트 대시에 성공한다
bool SetUpInstantCharge(loomzero::World& world, ShooterOrder& order, std::string& reason) {
    DodgeCharge dc;
    if (!SetUpJustDash(world, order, 0, reason)) {
        return false;
    }
    if (!DodgeForCharge(world, order, false, dc, reason)) {
        return false;
    }
    if (dc.chargeBefore != 0) {
        reason = "검사 배치가 틀렸다: 샷 키를 누르지 않았는데 성공 직전 충전이 있다";
        return false;
    }
    return true;
}

// 샷 키를 누르지 않은 채 저스트 대시에 성공하면 히트스톱이 끝난 첫 틱에 다 모은 충전(2)을 쥐고(충전 완료 소리 ChargeReady 한 번) 샷은
// 아직 없다. 쥔 충전은 기다려도 그대로이고,
// 샷 키를 누르는 그 틱에 차지샷 한 발만 나가며(일반 샷 없음) 충전이 0 이 된다. 같은 누름을 다 모이기 전까지 누르고 있다 떼도 차지샷이 또
// 나가지 않는다
bool RunInstantChargeBankedTest(std::string& reason) {
    ShooterOrder order;
    loomzero::World world;
    if (!SetUpJustDash(world, order, 0, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    DodgeCharge dc;
    if (!DodgeForCharge(world, order, false, dc, reason)) {
        return false;
    }
    if (dc.chargeBefore != 0 || player.charge != 2 || !world.Shots().empty() || CountSfx(dc.eventSfx, loomzero::Sfx::ChargeReady) != 1) {
        reason = "샷 키를 누르지 않은 채 저스트 대시에 성공했는데 히트스톱이 끝난 첫 틱에 다 모은 충전을 ChargeReady 소리와 함께 쥐지 않았거나 샷이 " +
                 std::string("나갔다 (충전 ") + std::to_string(dc.chargeBefore) + " -> " + std::to_string(player.charge) + "): " + SfxList(dc.eventSfx);
        return false;
    }
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
        if (player.charge != 2 || !world.Shots().empty()) {
            reason = "쥔 충전이 샷 키를 누르기 전에 풀렸거나 샷이 나갔다";
            return false;
        }
    }
    const ShotSfxCount press = StepShotSfx(world, PressShot());
    if (press.charged != 1 || press.normal != 0 || !player.muzzleCharged || player.muzzleTick != world.TickCount() || player.charge != 0) {
        reason = "쥔 충전이 있을 때 누른 샷 키가 그 틱에 차지샷 한 발만 내고 충전을 풀지 않았다 (차지샷 " + std::to_string(press.charged) +
                 ", 일반 샷 " + std::to_string(press.normal) + ", 충전 " + std::to_string(player.charge) + ")";
        return false;
    }
    // 같은 누름을 모으는 중(1)이 될 때까지 누르고 있다가 다 모이기 전에 뗀다
    for (int t = 0; t < kTickLimit && player.charge == 0; ++t) {
        if (StepShotSfx(world, HoldShot()).charged != 0) {
            reason = "차지샷을 낸 누름을 누르고 있는데 차지샷이 또 나갔다";
            return false;
        }
    }
    if (player.charge != 1) {
        reason = "차지샷을 낸 뒤 같은 누름을 누르고 있는데 충전이 처음부터 모으는 중(1)으로 다시 쌓이지 않았다 (" + std::to_string(player.charge) + ")";
        return false;
    }
    const ShotSfxCount release = StepShotSfx(world, Hold(0));
    if (release.charged != 0 || release.normal != 0 || player.charge != 0) {
        reason = "쥔 충전으로 차지샷을 낸 누름을 다 모이기 전에 뗐는데 샷이 또 나갔거나 충전이 남았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 샷 키를 누르고 있어 아직 다 모이지 않은 채(성공 직전 충전 2 미만) 저스트 대시에 성공하면 히트스톱이 끝난 첫 틱에 충전이 2 가 된다
// (ChargeReady 한 번).
//  (가) 바로 떼면 차지샷 한 발이 나가고 충전이 풀린다. 쥔 충전도 함께 버려서 다음에 누르면 일반 샷이다
//  (나) 떼지 않고 누르고 있는 동안 충전은 2 그대로이고(누른 틱 수로 센 단계로 내려가지 않는다), 떼면 차지샷 한 발이다
bool RunInstantChargeHeldTest(std::string& reason) {
    for (const bool keepHolding : {false, true}) {
        const std::string what = keepHolding ? "(나) 누르고 있다 뗌" : "(가) 바로 뗌";
        ShooterOrder order;
        loomzero::World world;
        if (!SetUpJustDash(world, order, 0, reason)) {
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        DodgeCharge dc;
        if (!DodgeForCharge(world, order, true, dc, reason)) {
            return false;
        }
        if (dc.chargeBefore >= 2) {
            reason = what + ": 검사 배치가 틀렸다: 저스트 대시 성공 직전에 충전이 이미 다 모였다";
            return false;
        }
        if (player.charge != 2 || CountSfx(dc.eventSfx, loomzero::Sfx::ChargeReady) != 1) {
            reason = what + ": 샷 키를 누른 채 저스트 대시에 성공했는데 히트스톱이 끝난 첫 틱에 충전이 ChargeReady 소리와 함께 2 가 되지 않았다 (" +
                     std::to_string(player.charge) + "): " + SfxList(dc.eventSfx);
            return false;
        }
        for (int t = 0; keepHolding && t < kStayTicks; ++t) {
            const ShotSfxCount held = StepShotSfx(world, HoldShot());
            if (player.charge != 2 || held.charged != 0 || held.normal != 0) {
                reason = what + ": 쥔 충전을 누르고 있는 동안 충전이 2 에서 내려갔거나 샷이 나갔다 (" + std::to_string(t + 1) + " 틱째 " +
                         std::to_string(player.charge) + ")";
                return false;
            }
        }
        // 대시를 누를 때 나간 일반 샷의 발사 간격이 남았으면 차지샷은 뗀 틱에 기억되었다가 남은 간격만큼 늦게 나간다
        const int wait = player.fireCooldownTicks;
        const int64_t expectTick = world.TickCount() + 1 + wait;
        ShotSfxCount release = StepShotSfx(world, Hold(0));
        if (player.charge != 0) {
            reason = what + ": 쥔 충전을 뗀 틱에 충전이 풀리지 않았다 (" + std::to_string(player.charge) + ")";
            return false;
        }
        for (int t = 0; t < wait; ++t) {
            const ShotSfxCount s = StepShotSfx(world, Hold(0));
            release.normal += s.normal;
            release.charged += s.charged;
        }
        if (release.charged != 1 || release.normal != 0 || !player.muzzleCharged || player.muzzleTick != expectTick) {
            reason = what + ": 쥔 충전을 뗀 뒤 차지샷 한 발만 뗀 틱(발사 간격이 남았으면 그 끝 틱)에 나가지 않았다 (차지샷 " +
                     std::to_string(release.charged) + ", 일반 샷 " + std::to_string(release.normal) + ", 남은 간격 " + std::to_string(wait) + ")";
            return false;
        }
        WaitFireInterval(world);
        const ShotSfxCount again = StepShotSfx(world, PressShot());
        if (again.normal != 1 || again.charged != 0) {
            reason = what + ": 쥔 충전으로 차지샷을 낸 뒤 다시 누른 샷 키가 일반 샷이 아니다 (차지샷 " + std::to_string(again.charged) + ")";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    return true;
}

// 샷 키를 누르지 않은 채 저스트 대시에 성공하고 성공 히트스톱 동안 샷 키를 누르면(히트스톱 동안의 누름은 미뤄진다) 히트스톱이 끝난
// 첫 틱에 차지샷 한 발만 나가고(일반 샷 없음) 충전이 0 이 된다. 같은 누름을 다 모이기 전까지 누르고 있다 떼도 샷이 더 나가지 않는다
bool RunInstantChargePressInHitstopTest(std::string& reason) {
    ShooterOrder order;
    loomzero::World world;
    if (!SetUpJustDash(world, order, 0, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    DodgeCharge dc;
    if (!DodgeForCharge(world, order, false, dc, reason, true)) {
        return false;
    }
    if (dc.chargeBefore != 0) {
        reason = "검사 배치가 틀렸다: 샷 키를 누르지 않았는데 성공 직전 충전이 있다";
        return false;
    }
    const int charged = CountSfx(dc.eventSfx, loomzero::Sfx::ChargedShot);
    const int normal = CountSfx(dc.eventSfx, loomzero::Sfx::Shot);
    if (charged != 1 || normal != 0 || !player.muzzleCharged || player.muzzleTick != world.TickCount() || player.charge != 0) {
        reason = "성공 히트스톱 동안 누른 샷 키가 히트스톱이 끝난 첫 틱에 차지샷 한 발만 내고 충전을 풀지 않았다 (차지샷 " + std::to_string(charged) +
                 ", 일반 샷 " + std::to_string(normal) + ", 충전 " + std::to_string(player.charge) + "): " + SfxList(dc.eventSfx);
        return false;
    }
    // 같은 누름을 모으는 중(1)이 될 때까지 누르고 있다가 다 모이기 전에 뗀다
    for (int t = 0; t < kTickLimit && player.charge == 0; ++t) {
        const ShotSfxCount held = StepShotSfx(world, HoldShot());
        if (held.charged != 0 || held.normal != 0) {
            reason = "히트스톱 동안 누른 샷 키를 누르고 있는데 샷이 또 나갔다";
            return false;
        }
    }
    if (player.charge != 1) {
        reason = "차지샷을 낸 누름을 누르고 있는데 충전이 처음부터 모으는 중(1)으로 다시 쌓이지 않았다 (" + std::to_string(player.charge) + ")";
        return false;
    }
    const ShotSfxCount release = StepShotSfx(world, Hold(0));
    if (release.charged != 0 || release.normal != 0 || player.charge != 0) {
        reason = "히트스톱 동안 누른 샷 키를 다 모이기 전에 뗐는데 샷이 또 나갔거나 충전이 남았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 쥔 충전이 없을 때의 모습: 이벤트 틱에 충전 완료 소리가 없고(한 틱 안에 쥐었다 버리지도 않았다), 기다려도 충전이 0 이며, 누른 샷 키는
// 일반 샷 한 발이다
bool NoBankedCharge(loomzero::World& world, const DodgeCharge& dc, const std::string& what, std::string& reason) {
    const loomzero::Player& player = world.PlayerState();
    if (CountSfx(dc.eventSfx, loomzero::Sfx::ChargeReady) != 0) {
        reason = what + ": 저스트 대시에 성공한 뒤 히트스톱이 끝난 첫 틱에 충전 완료 소리가 났다: " + SfxList(dc.eventSfx);
        return false;
    }
    for (int t = 0; t <= kStayTicks; ++t) {
        if (player.charge != 0 || !world.Shots().empty()) {
            reason = what + ": 저스트 대시에 성공한 뒤 충전을 쥐었거나 샷이 나갔다 (충전 " + std::to_string(player.charge) + ")";
            return false;
        }
        world.Step(Hold(0));
    }
    const ShotSfxCount press = StepShotSfx(world, PressShot());
    if (press.normal != 1 || press.charged != 0 || player.muzzleCharged) {
        reason = what + ": 누른 샷 키가 일반 샷 한 발이 아니다 (차지샷 " + std::to_string(press.charged) + ")";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 기능 토글 instantCharge 를 끄면 저스트 대시에 성공해도 충전을 쥐지 않고, 누른 샷 키는 일반 샷이다
bool RunInstantChargeToggleOffTest(std::string& reason) {
    const TuningGuard guard;
    ShooterOrder order;
    loomzero::World world;
    if (!SetUpJustDash(world, order, 0, reason)) {
        return false;
    }
    loomzero::MutableTuning().instantCharge = false;
    DodgeCharge dc;
    return DodgeForCharge(world, order, false, dc, reason) && NoBankedCharge(world, dc, "instantCharge 를 끔", reason);
}

// ChargeShot 어빌리티를 끈 채 저스트 대시에 성공하면 충전을 쥐지 않고, 누른 샷 키는 일반 샷이다
bool RunInstantChargeAbilityOffTest(std::string& reason) {
    ShooterOrder order;
    loomzero::World world;
    if (!SetUpJustDash(world, order, 0, reason)) {
        return false;
    }
    world.SetAbility(Ability::ChargeShot, false);
    DodgeCharge dc;
    return DodgeForCharge(world, order, false, dc, reason) && NoBankedCharge(world, dc, "ChargeShot 어빌리티를 끔", reason);
}

// 충전을 쥔 뒤 ChargeShot 어빌리티를 끄면 다음 틱에 충전이 0 이 되고 누른 샷 키는 일반 샷이다. 쥔 충전은 버린 것이라 어빌리티를 다시 켜도
// 돌아오지 않는다
bool RunInstantChargeAbilityLostTest(std::string& reason) {
    ShooterOrder order;
    loomzero::World world;
    if (!SetUpInstantCharge(world, order, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    if (player.charge != 2) {
        reason = "검사 배치가 틀렸다: 저스트 대시에 성공했는데 충전을 쥐지 않았다";
        return false;
    }
    world.SetAbility(Ability::ChargeShot, false);
    world.Step(Hold(0));
    if (player.charge != 0) {
        reason = "충전을 쥔 뒤 ChargeShot 어빌리티를 껐는데 다음 틱에 충전이 0 이 되지 않았다 (" + std::to_string(player.charge) + ")";
        return false;
    }
    const ShotSfxCount press = StepShotSfx(world, PressShot());
    if (press.normal != 1 || press.charged != 0) {
        reason = "충전 어빌리티를 끈 뒤 누른 샷 키가 일반 샷 한 발이 아니다 (차지샷 " + std::to_string(press.charged) + ")";
        return false;
    }
    world.Step(Hold(0));
    world.SetAbility(Ability::ChargeShot, true);
    world.Step(Hold(0));
    if (player.charge != 0) {
        reason = "버린 충전이 ChargeShot 어빌리티를 다시 켜자 돌아왔다";
        return false;
    }
    WaitFireInterval(world);
    const ShotSfxCount again = StepShotSfx(world, PressShot());
    if (again.normal != 1 || again.charged != 0) {
        reason = "버린 충전이 ChargeShot 어빌리티를 다시 켠 뒤 누른 샷 키에 차지샷으로 나갔다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

}  // namespace

void RunLoomZeroMarkTests(int& passed, int& failed) {
    RunTest("LoomZero/mark_apply", RunMarkApplyTest, passed, failed);
    RunTest("LoomZero/mark_burst", RunMarkBurstTest, passed, failed);
    RunTest("LoomZero/mark_burst_kill", RunMarkBurstKillTest, passed, failed);
    RunTest("LoomZero/mark_burst_finish", RunMarkBurstFinishTest, passed, failed);
    RunTest("LoomZero/mark_combo_hold", RunMarkComboHoldTest, passed, failed);
    RunTest("LoomZero/mark_expired", RunMarkExpiredTest, passed, failed);
    RunTest("LoomZero/mark_toggle", RunMarkToggleTest, passed, failed);
    RunTest("LoomZero/shot_charge_slash", RunShotChargeSlashTest, passed, failed);
    RunTest("LoomZero/shot_charge_hurt", RunShotChargeHurtTest, passed, failed);
    RunTest("LoomZero/shot_press_without_hold", RunShotPressWithoutHoldTest, passed, failed);
    RunTest("LoomZero/instant_charge_banked", RunInstantChargeBankedTest, passed, failed);
    RunTest("LoomZero/instant_charge_held", RunInstantChargeHeldTest, passed, failed);
    RunTest("LoomZero/instant_charge_press_in_hitstop", RunInstantChargePressInHitstopTest, passed, failed);
    RunTest("LoomZero/instant_charge_toggle_off", RunInstantChargeToggleOffTest, passed, failed);
    RunTest("LoomZero/instant_charge_ability_off", RunInstantChargeAbilityOffTest, passed, failed);
    RunTest("LoomZero/instant_charge_ability_lost", RunInstantChargeAbilityLostTest, passed, failed);
}
