// LoomZero 보스 피격 규칙 테스트: 보스 피격 무적 없음, 보스 일반 샷 피격 간격과 버스터·세이버 초당 피해 관계, 브레이크 게이지(깎는 공격,
// 브레이크와 접촉 피해 해제, 예고, 회복, 끝난 순간 겹친 플레이어), 게이지 없는 보스와 잡몹

#include "LoomZeroTestSupport.h"

using namespace loomzero_test;

namespace {

// 플레이어는 왼쪽, 보스는 오른쪽 바닥에 선다
constexpr std::string_view kBreakRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.P.....B..........#\n"
    "####################\n";

// 같은 자리에 보스 대신 Walker 가 선다
constexpr std::string_view kBreakWalkerRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.P.....w..........#\n"
    "####################\n";

// 시험 보스 체력. 시험 중 쓰러지지 않을 만큼 크게 잡은 자리 잡기 값이다
constexpr int kBossHp = 100000;

// 제자리에 선 시험 보스. poise 가 0 보다 크면 SetPoise 로 게이지를 단다. Broken 을 받으면 막는 쪽을 Front 로, Recovered 를 받으면 All 로
// 바꿔 시험이 이벤트를 읽게 한다(막기는 켜지 않으므로 판정에는 영향이 없다). damagePoise 가 0 보다 크면 체력이 줄어든 틱에 DamagePoise 를 한 번 부른다
std::string BreakBossScript(int poise, int contact, int damagePoise = 0) {
    std::string s = "\nscript Boss\n{\n";
    s += "    on Broken() { SetGuardSide(GuardSide.Front); }\n";
    s += "    on Recovered() { SetGuardSide(GuardSide.All); }\n";
    s += "    initial state Idle\n    {\n        enter\n        {\n";
    s += "            SetHp(" + std::to_string(kBossHp) + ");\n";
    if (poise > 0) {
        s += "            SetPoise(" + std::to_string(poise) + ");\n";
    }
    s += "            SetContactDamage(" + std::to_string(contact) + ");\n";
    if (damagePoise > 0) {
        s += "            wait until self.Hp < self.MaxHp;\n";
        s += "            DamagePoise(" + std::to_string(damagePoise) + ");\n";
    }
    s += "        }\n    }\n}\n";
    return s;
}

// 실제 Player 스크립트에 boss 를 Boss, walker 를 Walker 로 붙인 모듈로 방과 시트를 띄우고 플레이어가 바닥에 설 때까지 돌린다
bool MakeBreakWorld(loomzero::World& world, std::string_view room, const std::string& boss, std::string& reason,
                    std::string_view walker = kDummyWalkerScript) {
    std::ifstream file(fs::path(LOOM_LOOMZERO_DIR) / "Scripts" / "Player" / "Player.loom", std::ios::binary);
    if (!file) {
        reason = "Player.loom 을 열지 못했다";
        return false;
    }
    std::string module((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    module += boss;
    module += walker;
    module += kDummyTurretScript;
    module += kDummyFlyerScript;
    module += kDummyShieldGuardScript;
    module += kDummyPracticeScript;
    module += DummyGimmickScripts();
    std::string err;
    if (!world.LoadSource(module, err) || !world.LoadRoomText("test", room, err) || !world.LoadSprites(LoomZeroAssets(), err)) {
        reason = err;
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 잡몹이 하나 나오지 않았다";
        return false;
    }
    return true;
}

const loomzero::Mob& Target(const loomzero::World& world) { return world.Mobs()[FirstLiveMob(world)]; }

// 플레이어 몸통 오른쪽 끝을 잡몹 몸통 왼쪽 끝에서 gap 픽셀 왼쪽에 두고 발을 잡몹 발 높이에 맞춘다
void PlaceLeftOf(loomzero::World& world, float gap) {
    const loomzero::Body& mb = Target(world).body;
    const loomzero::Body& pb = world.PlayerState().body;
    PlacePlayer(world, Left(mb) - gap - pb.w, Bottom(mb) - pb.h);
}

// 잡몹 체력·게이지가 한 번 바뀐 기록. tag 는 그 틱을 돌리기 전에 재생 중이던 플레이어 태그다
struct TargetHit {
    std::string tag;
    int hpDrop = 0;
    int poiseDrop = 0;
};

// 한 틱 돌리고 잡몹 체력이나 게이지가 바뀌었으면 log 에 더한다
void StepTarget(loomzero::World& world, const loomzero::Input& input, std::vector<TargetHit>& log) {
    const loomzero::Mob& mob = Target(world);
    const int hp = mob.hp;
    const int poise = mob.poise;
    const std::string tag(world.PlayerState().anim.animator.Current());
    world.Step(input);
    const loomzero::Mob& after = Target(world);
    if (after.hp != hp || after.poise != poise) {
        log.push_back({tag, hp - after.hp, poise - after.poise});
    }
}

// 땅 3연타 입력. 첫 틱에 1타를 누르고, 1타·2타 태그가 도는 동안 태그마다 한 번(히트스톱이 아닌 틱에) 다시 눌러 다음 타로 잇는다.
// 한 타가 끝난 틱과 다음 타가 시작하는 틱 사이에 베기가 아닌 틱이 하나 끼므로 끝은 3타 태그를 본 뒤 베기가 멈춘 것으로 본다
struct ComboInput {
    std::vector<std::string> tags;  // 본 베기 태그(바뀔 때마다)
    std::string pressedFor;
    bool started = false;

    loomzero::Input Next(const loomzero::World& world) {
        if (!started) {
            started = true;
            return PressAttack();
        }
        const std::string tag(world.PlayerState().anim.animator.Current());
        if (world.HitstopTicks() == 0 && world.IsSwinging() && (tag == "slash1" || tag == "slash2") && pressedFor != tag) {
            pressedFor = tag;
            return PressAttack();
        }
        return Hold(0);
    }
    void Observe(const loomzero::World& world) {
        const std::string tag(world.PlayerState().anim.animator.Current());
        if (tag.rfind("slash", 0) == 0 && (tags.empty() || tags.back() != tag)) {
            tags.push_back(tag);
        }
    }
    bool Done(const loomzero::World& world) const { return started && tags.size() >= 3 && !world.IsSwinging(); }
    bool Complete() const { return tags == std::vector<std::string>{"slash1", "slash2", std::string(loomzero::kComboFinishTag)}; }
};

// 땅 3연타를 한 번 하고 3타가 끝날 때까지 돌린다
bool GroundCombo(loomzero::World& world, std::vector<TargetHit>& log, std::string& reason) {
    ComboInput combo;
    for (int t = 0; t < kTickLimit && !combo.Done(world); ++t) {
        StepTarget(world, combo.Next(world), log);
        combo.Observe(world);
    }
    if (!combo.Complete()) {
        reason = "검사 배치가 틀렸다: 땅 3연타가 나오지 않았다";
        return false;
    }
    return true;
}

// 베기 그림이 끝난 틱에는 스크립트가 아직 베기 상태라 그다음 스크립트 틱까지 입력을 받지 않는다. 그 틈을 넘기는 자리 잡기 틱 수다
constexpr int kSettleTicks = 4;

// 베기가 끝나고 히트스톱이 풀린 뒤 스크립트가 베기 상태를 떠날 때까지 돌린다
void Settle(loomzero::World& world, std::vector<TargetHit>& log) {
    for (int t = 0; t < kTickLimit && (world.IsSwinging() || world.HitstopTicks() > 0); ++t) {
        StepTarget(world, Hold(0), log);
    }
    for (int t = 0; t < kSettleTicks; ++t) {
        StepTarget(world, Hold(0), log);
    }
}

// tag 로 맞힌 기록 하나를 찾는다. 없으면 nullptr
const TargetHit* HitWith(const std::vector<TargetHit>& log, std::string_view tag) {
    for (const TargetHit& h : log) {
        if (h.tag == tag && h.hpDrop > 0) {
            return &h;
        }
    }
    return nullptr;
}

// 보스는 맞아도 무적 시간이 없다: 땅 3연타의 세 타가 모두 그 베기 피해만큼 보스 체력을 줄인다
bool RunBossNoHitInvulnTest(std::string& reason) {
    loomzero::World world;
    if (!MakeBreakWorld(world, kBreakRoom, BreakBossScript(0, 0), reason)) {
        return false;
    }
    PlaceLeftOf(world, 1.0f);
    const loomzero::Player& player = world.PlayerState();
    std::vector<TargetHit> log;
    std::vector<int> damages;
    ComboInput combo;
    for (int t = 0; t < kTickLimit && !combo.Done(world); ++t) {
        const size_t before = log.size();
        StepTarget(world, combo.Next(world), log);
        combo.Observe(world);
        if (log.size() > before) {
            damages.push_back(player.swing.damage);
        }
    }
    if (log.size() != 3 || damages.size() != 3) {
        reason = "땅 3연타가 보스를 세 번 맞히지 않았다: " + std::to_string(log.size()) + " 번";
        return false;
    }
    const char* tags[] = {"slash1", "slash2", "slash3"};
    for (size_t i = 0; i < 3; ++i) {
        if (log[i].tag != tags[i] || log[i].hpDrop != damages[i] || damages[i] <= 0) {
            reason = std::string("보스가 ") + tags[i] + " 에 그 베기 피해만큼 맞지 않았다(피격 무적이 있다)";
            return false;
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// Player.loom 의 'const int name = <수>;' 값. 시험이 스크립트 상수를 옮겨 적지 않고 원본에서 읽는다. 못 찾으면 -1
int PlayerConst(std::string_view name) {
    std::ifstream file(fs::path(LOOM_LOOMZERO_DIR) / "Scripts" / "Player" / "Player.loom", std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    const std::string key = "const int " + std::string(name) + " = ";
    const size_t at = text.find(key);
    return at == std::string::npos ? -1 : std::atoi(text.c_str() + at + key.size());
}

// 데이터로 잰 초당 피해: 보스에게 주는 일반 샷 피해의 상한(샷 피해 ÷ 간격)이 세이버 땅 3연타의 초당 피해보다 낮다.
// 3연타 시간은 실제 플레이어 시트의 베기 태그 길이에 타마다 거는 세이버 히트스톱을 더한 틱이고, 피해는 Player.loom 의 베기 피해 상수다
bool RunBossBusterBelowSaberTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return false;
    }
    const framework::SpriteAnimSet* set = SheetNamed(world, loomzero::kPlayerSheet);
    if (set == nullptr) {
        reason = "플레이어 시트를 찾지 못했다";
        return false;
    }
    int damage = 0;
    int ticks = 0;
    const std::pair<const char*, const char*> combo[] = {{"slash1", "SLASH1_DAMAGE"}, {"slash2", "SLASH2_DAMAGE"}, {"slash3", "SLASH3_DAMAGE"}};
    for (const auto& [tag, constant] : combo) {
        const int d = PlayerConst(constant);
        const int t = ScriptedPlayTicks(*set, tag);
        if (d <= 0 || t <= 0) {
            reason = std::string("검사 배치가 틀렸다: ") + tag + " 태그 길이나 " + constant + " 를 읽지 못했다";
            return false;
        }
        damage += d;
        ticks += t + kTuning.saberHitstopTicks + d * kTuning.saberHitstopPerDamage;
    }
    if (kTuning.bossShotHitInterval <= 0 || kTuning.shotDamage <= 0) {
        reason = "bossShotHitInterval 이나 shotDamage 가 0 이하라 버스터 초당 피해에 상한이 없다";
        return false;
    }
    // 틱당 피해를 곱셈으로 견준다: shotDamage / interval < damage / ticks
    if (kTuning.shotDamage * ticks >= damage * kTuning.bossShotHitInterval) {
        reason = "보스에게 주는 일반 샷 초당 피해 상한(" + std::to_string(kTuning.shotDamage) + "/" + std::to_string(kTuning.bossShotHitInterval) +
                 " 틱)이 세이버 3연타(" + std::to_string(damage) + "/" + std::to_string(ticks) + " 틱)보다 낮지 않다";
        return false;
    }
    return true;
}

// 샷 키를 매 틱 새로 누르는 입력(누르고 있지 않아 모이지 않는다)
loomzero::Input TapShot() {
    loomzero::Input in = Hold(0);
    in.shotPressed = true;
    return in;
}

// 보스는 일반 샷 피해를 bossShotHitInterval 틱에 한 번만 받는다. 매 틱 쏘는 연타로도 피해 틱 사이는 간격 이상이고 체력 감소는 상한을 넘지 않는다.
// 간격 안에 맞은 일반 샷은 튕기지 않고 사라지며 피해·번쩍임·히트스톱 없이 약한 불꽃만 남는다. 차지샷은 간격 안에도 맞고 간격을 건드리지 않는다
bool RunBossShotIntervalTest(std::string& reason) {
    loomzero::World world;
    if (!MakeBreakWorld(world, kBreakRoom, BreakBossScript(0, 0), reason)) {
        return false;
    }
    const int interval = kTuning.bossShotHitInterval;
    const int window = interval * 6;
    std::vector<int> damageTicks;
    int fizzles = 0;
    int hpLoss = 0;
    const int hp0 = Target(world).hp;
    for (int t = 0; t < window; ++t) {
        const int hp = Target(world).hp;
        const int flash = Target(world).flashTicks;
        world.Step(TapShot());
        const loomzero::Mob& boss = Target(world);
        const std::vector<loomzero::HitSpark> fizzled = NewSparks(world, loomzero::HitSparkKind::Fizzle);
        if (boss.hp != hp) {
            if (hp - boss.hp != kTuning.shotDamage) {
                reason = "보스가 일반 샷에 샷 피해와 다르게 맞았다";
                return false;
            }
            damageTicks.push_back(t);
        } else if (!fizzled.empty() && (boss.flashTicks > flash || world.HitstopTicks() != 0)) {
            reason = "간격 안의 일반 샷이 보스를 번쩍이게 하거나 히트스톱을 걸었다";
            return false;
        }
        fizzles += static_cast<int>(fizzled.size());
        for (const loomzero::Shot& s : world.Shots()) {
            if (s.deflected) {
                reason = "간격 안의 일반 샷이 튕겨 나갔다";
                return false;
            }
        }
    }
    hpLoss = hp0 - Target(world).hp;
    if (damageTicks.size() < 3 || fizzles == 0) {
        reason = "검사 배치가 틀렸다: 연타가 보스를 세 번 이상 맞히지 않았거나 간격 안의 샷이 없었다";
        return false;
    }
    for (size_t i = 1; i < damageTicks.size(); ++i) {
        if (damageTicks[i] - damageTicks[i - 1] < interval) {
            reason = "일반 샷 피해 틱 사이가 bossShotHitInterval 보다 짧다: " + std::to_string(damageTicks[i] - damageTicks[i - 1]) + " 틱";
            return false;
        }
    }
    if (hpLoss > kTuning.shotDamage * (window / interval + 1)) {
        reason = "연타로 준 피해가 일반 샷 초당 피해 상한을 넘었다";
        return false;
    }
    // 차지샷: 간격을 길게 늘려 두고 일반 샷 한 발로 간격을 채운 뒤, 간격 안에 차지샷을 맞힌다
    TuningGuard guard;
    loomzero::MutableTuning().bossShotHitInterval = kTickLimit * 4;
    world.Reset();
    if (!StepUntilGrounded(world, Hold(0))) {
        reason = "검사 배치가 틀렸다: 다시 바닥에 서지 않았다";
        return false;
    }
    const int hp1 = Target(world).hp;
    world.Step(PressShot());
    for (int t = 0; t < kTickLimit && Target(world).hp == hp1; ++t) {
        world.Step(HoldShot());
    }
    for (int t = 0; t < kTickLimit && world.PlayerState().charge < 2; ++t) {
        world.Step(HoldShot());
    }
    const int hp2 = Target(world).hp;
    if (hp1 - hp2 != kTuning.shotDamage || Target(world).shotCooldownTicks <= 0 || world.PlayerState().charge < 2) {
        reason = "검사 배치가 틀렸다: 모으기 시작할 때 나간 일반 샷이 간격을 채우지 않았거나 다 모이지 않았다";
        return false;
    }
    world.Step(Hold(0));
    int cooldown = Target(world).shotCooldownTicks;
    bool hit = false;
    for (int t = 0; t < kTickLimit && !hit; ++t) {
        cooldown = Target(world).shotCooldownTicks;
        const bool frozen = world.HitstopTicks() > 0;
        world.Step(Hold(0));
        hit = Target(world).hp != hp2;
        const int expected = frozen ? cooldown : cooldown - 1;
        if (Target(world).shotCooldownTicks != expected) {
            reason = "차지샷이 보스 샷 간격을 건드렸다";
            return false;
        }
    }
    if (!hit || hp2 - Target(world).hp != kTuning.chargedShotDamage) {
        reason = "간격 안의 차지샷이 보스를 차지샷 피해만큼 맞히지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 세이버 땅 콤보 마지막 타·차지 베기·표식 격발만 브레이크 게이지를 그 튜닝 양만큼 깎는다. 1·2타, 공중 베기, 대시 베기, 일반 샷, 차지샷은 깎지 않는다
bool RunPoiseSourcesTest(std::string& reason) {
    loomzero::World world;
    if (!MakeBreakWorld(world, kBreakRoom, BreakBossScript(kBossHp, 0), reason)) {
        return false;
    }
    if (kTuning.poiseComboFinish <= 0 || kTuning.poiseChargeSlash <= 0 || kTuning.poiseMarkBurst <= 0 || !kTuning.markBurst) {
        reason = "검사 배치가 틀렸다: 게이지를 깎는 양이 0 이거나 표식 격발이 꺼져 있다";
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    std::vector<TargetHit> log;
    // 땅 3연타
    PlaceLeftOf(world, 1.0f);
    if (!GroundCombo(world, log, reason)) {
        return false;
    }
    Settle(world, log);
    const TargetHit* s1 = HitWith(log, "slash1");
    const TargetHit* s2 = HitWith(log, "slash2");
    const TargetHit* s3 = HitWith(log, loomzero::kComboFinishTag);
    if (s1 == nullptr || s2 == nullptr || s3 == nullptr) {
        reason = "검사 배치가 틀렸다: 3연타의 세 타가 모두 보스를 맞히지 않았다";
        return false;
    }
    if (s1->poiseDrop != 0 || s2->poiseDrop != 0 || s3->poiseDrop != kTuning.poiseComboFinish) {
        reason = "3연타가 게이지를 1·2타 0, 3타 poiseComboFinish 로 깎지 않았다: " + std::to_string(s1->poiseDrop) + ", " +
                 std::to_string(s2->poiseDrop) + ", " + std::to_string(s3->poiseDrop);
        return false;
    }
    // 공중 베기: 보스 바로 앞에서 뛰어 오르는 중에 벤다
    log.clear();
    PlaceLeftOf(world, 1.0f);
    world.Step(PressJump());
    for (int t = 0; t < kTickLimit && player.body.grounded; ++t) {
        world.Step(Hold(0, true));
    }
    StepTarget(world, PressAttack(0), log);
    Settle(world, log);
    StepUntilGrounded(world, Hold(0));
    // 대시 베기: 조금 떨어져 대시한 다음 틱에 벤다
    PlaceLeftOf(world, 2.0f * kTileSize);
    StepTarget(world, PressDash(), log);
    StepTarget(world, PressAttack(), log);
    Settle(world, log);
    for (int t = 0; t < kStayTicks / 4; ++t) {
        StepTarget(world, Hold(0), log);
    }
    const TargetHit* air = HitWith(log, "airslash");
    const TargetHit* dash = HitWith(log, "dashslash");
    if (air == nullptr || dash == nullptr) {
        reason = "검사 배치가 틀렸다: 공중 베기나 대시 베기가 보스를 맞히지 않았다";
        return false;
    }
    if (air->poiseDrop != 0 || dash->poiseDrop != 0) {
        reason = "공중 베기나 대시 베기가 게이지를 깎았다";
        return false;
    }
    // 차지 베기: 누르는 순간의 1타를 맞힌 뒤 다 모으고 뗀다
    log.clear();
    PlaceLeftOf(world, 1.0f);
    StepTarget(world, PressHoldAttack(), log);
    for (int t = 0; t < kTickLimit && (player.saberCharge < 2 || world.IsSwinging() || world.HitstopTicks() > 0); ++t) {
        StepTarget(world, HoldAttack(), log);
    }
    StepTarget(world, Hold(0), log);
    Settle(world, log);
    const TargetHit* charge = HitWith(log, loomzero::kChargeSlashTag);
    if (charge == nullptr || charge->poiseDrop != kTuning.poiseChargeSlash) {
        reason = "차지 베기가 게이지를 poiseChargeSlash 만큼 깎지 않았다";
        return false;
    }
    // 일반 샷·차지샷: 조금 떨어져 쏘고 다 모아 뗀다. 차지샷은 표식을 건다
    log.clear();
    PlaceLeftOf(world, 3.0f * kTileSize);
    StepTarget(world, PressShot(), log);
    for (int t = 0; t < kTickLimit && (player.charge < 2 || !world.Shots().empty()); ++t) {
        StepTarget(world, HoldShot(), log);
    }
    StepTarget(world, Hold(0), log);
    for (int t = 0; t < kTickLimit && Target(world).markTicks == 0; ++t) {
        StepTarget(world, Hold(0), log);
    }
    Settle(world, log);
    if (log.size() != 2 || Target(world).markTicks == 0) {
        reason = "검사 배치가 틀렸다: 일반 샷과 차지샷이 한 번씩 맞혀 표식을 걸지 않았다";
        return false;
    }
    if (log[0].poiseDrop != 0 || log[1].poiseDrop != 0) {
        reason = "일반 샷이나 차지샷이 게이지를 깎았다";
        return false;
    }
    // 표식 격발: 표식이 걸린 보스를 1타로 벤다. 1타는 깎지 않으므로 그 틱에 깎인 양이 격발 몫이다
    log.clear();
    PlaceLeftOf(world, 1.0f);
    StepTarget(world, PressAttack(), log);
    Settle(world, log);
    const TargetHit* burst = HitWith(log, "slash1");
    if (burst == nullptr || Target(world).markTicks != 0 || burst->poiseDrop != kTuning.poiseMarkBurst) {
        reason = "표식 격발이 게이지를 poiseMarkBurst 만큼 깎지 않았다";
        return false;
    }
    if (Target(world).breakTicks != 0) {
        reason = "게이지가 남았는데 브레이크에 빠졌다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 게이지가 3타 한 번으로 0 이 되면 그 틱에 breakTicks 로 브레이크에 빠지고 브레이크 소리가 난다. 접촉 피해가 꺼져 겹친 플레이어가 맞지 않고,
// 스크립트는 히트스톱이 풀린 첫 틱에 Broken 을 받는다. 브레이크 중에는 다시 3타를 맞아도 게이지가 깎이지 않고 브레이크 틱도 그대로 준다.
// 히트스톱으로 멈춘 틱을 빼고 breakTicks 틱이 지나면 게이지가 다 차고 그다음 스크립트 틱에 Recovered 를 받는다. 예고 구간은 마지막 breakWarnTicks 틱이다
bool RunPoiseBreakTest(std::string& reason) {
    loomzero::World world;
    if (!MakeBreakWorld(world, kBreakRoom, BreakBossScript(kTuning.poiseComboFinish, 1), reason)) {
        return false;
    }
    if (kTuning.breakWarnTicks <= 0 || kTuning.breakWarnTicks >= kTuning.breakTicks) {
        reason = "검사 배치가 틀렸다: 예고 구간이 브레이크 안에 있지 않다";
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const int hp0 = player.hp;
    PlaceLeftOf(world, 1.0f);
    // 3타가 맞는 틱을 찾는다
    ComboInput combo;
    int breakSfx = 0;
    for (int t = 0; t < kTickLimit && Target(world).breakTicks == 0 && !combo.Done(world); ++t) {
        const std::vector<loomzero::Sfx> ev = StepSfx(world, combo.Next(world));
        combo.Observe(world);
        breakSfx += CountSfx(ev, loomzero::Sfx::PoiseBreak);
    }
    const loomzero::Mob& boss = Target(world);
    if (boss.breakTicks != kTuning.breakTicks || boss.poise != 0 || player.swing.tag != loomzero::kComboFinishTag || breakSfx != 1) {
        reason = "3타로 게이지가 0 이 된 틱에 breakTicks 브레이크와 브레이크 소리가 나지 않았다";
        return false;
    }
    if (boss.guardSide != loomzero::GuardSide::All) {
        reason = "Broken 이 브레이크에 빠진 틱에 처리됐다(다음 스크립트 틱이어야 한다)";
        return false;
    }
    // 겹쳐 서서 남은 베기를 끝내고, Broken 을 받은 틱을 찾는다
    OverlapPlayerWithMob(world);
    int running = 0;  // 브레이크에 빠진 뒤 멈추지 않고 돈 틱
    for (int t = 0; t < kTickLimit && boss.guardSide != loomzero::GuardSide::Front; ++t) {
        running += world.HitstopTicks() > 0 ? 0 : 1;
        world.Step(Hold(0));
    }
    if (boss.guardSide != loomzero::GuardSide::Front || running != 1 || boss.breakTicks != kTuning.breakTicks - 1) {
        reason = "스크립트가 히트스톱이 풀린 첫 틱에 Broken 을 받지 않았다";
        return false;
    }
    // 브레이크 중 다시 3연타: 게이지·브레이크 틱이 그대로 간다
    for (int t = 0; t < kTickLimit && (world.IsSwinging() || world.HitstopTicks() > 0); ++t) {
        running += world.HitstopTicks() > 0 ? 0 : 1;
        world.Step(Hold(0));
    }
    for (int t = 0; t < kSettleTicks; ++t) {
        running += world.HitstopTicks() > 0 ? 0 : 1;
        world.Step(Hold(0));
    }
    std::vector<TargetHit> during;
    const int beforeCombo = boss.breakTicks;
    int comboRunning = 0;
    ComboInput again;
    for (int t = 0; t < kTickLimit && !again.Done(world); ++t) {
        comboRunning += world.HitstopTicks() > 0 ? 0 : 1;
        StepTarget(world, again.Next(world), during);
        again.Observe(world);
    }
    running += comboRunning;
    if (HitWith(during, loomzero::kComboFinishTag) == nullptr) {
        reason = "검사 배치가 틀렸다: 브레이크 중 3타가 보스를 맞히지 않았다";
        return false;
    }
    if (boss.poise != 0 || boss.breakTicks != beforeCombo - comboRunning) {
        reason = "브레이크 중에 게이지가 깎였거나 브레이크 틱이 멈추지 않은 틱마다 하나씩 줄지 않았다";
        return false;
    }
    // 회복까지 겹친 채 기다린다. 틱 끝에 예고가 켜진 브레이크 틱 값을 센다(히트스톱으로 멈춰 같은 값이 다시 보이면 세지 않는다)
    int warn = 0;
    bool warnBeforeTail = false;
    int lastSeen = boss.breakTicks;
    for (int t = 0; t < kTickLimit && boss.breakTicks > 0; ++t) {
        running += world.HitstopTicks() > 0 ? 0 : 1;
        world.Step(Hold(0));
        if (boss.breakTicks != lastSeen && loomzero::World::BreakWarning(boss)) {
            warn++;
            warnBeforeTail = warnBeforeTail || boss.breakTicks > kTuning.breakWarnTicks;
        }
        lastSeen = boss.breakTicks;
    }
    if (player.hp != hp0) {
        reason = "브레이크 중에 겹친 플레이어가 접촉 피해를 받았다";
        return false;
    }
    if (running != kTuning.breakTicks || boss.poise != boss.poiseMax || boss.poiseMax != kTuning.poiseComboFinish) {
        reason = "멈추지 않은 breakTicks 틱 뒤에 회복해 게이지를 다 채우지 않았다: " + std::to_string(running) + " 틱";
        return false;
    }
    // 남은 브레이크 틱 breakWarnTicks .. 1 이 끝난 틱마다 예고가 켜져 있고, 0 이 된 틱(회복)에는 꺼진다
    if (warn != kTuning.breakWarnTicks || warnBeforeTail || loomzero::World::BreakWarning(boss)) {
        reason = "예고 구간이 브레이크 마지막 breakWarnTicks 틱이 아니다: " + std::to_string(warn) + " 틱";
        return false;
    }
    if (boss.guardSide != loomzero::GuardSide::Front) {
        reason = "Recovered 가 회복한 틱에 처리됐다(다음 스크립트 틱이어야 한다)";
        return false;
    }
    world.Step(Hold(0));
    if (boss.guardSide != loomzero::GuardSide::All) {
        reason = "회복한 다음 틱에 스크립트가 Recovered 를 받지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 브레이크 중 예고가 남은 브레이크 틱의 마지막 breakWarnTicks 동안만 켜진다(World::BreakWarning)
bool RunBreakWarningRangeTest(std::string& reason) {
    loomzero::Mob mob;
    for (int left = 0; left <= kTuning.breakTicks; ++left) {
        mob.breakTicks = left;
        const bool expected = left > 0 && left <= kTuning.breakWarnTicks;
        if (loomzero::World::BreakWarning(mob) != expected) {
            reason = "남은 브레이크 " + std::to_string(left) + " 틱의 예고가 틀렸다";
            return false;
        }
    }
    return true;
}

// 브레이크가 끝난 순간 겹쳐 있던 플레이어는 겹친 동안 맞지 않는다. 떨어졌다가 다시 닿으면 맞는다
bool RunBreakRecoverOverlapTest(std::string& reason) {
    NoHurtHitstop noStop;
    loomzero::World world;
    if (!MakeBreakWorld(world, kBreakRoom, BreakBossScript(kTuning.poiseComboFinish, 1), reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const int hp0 = player.hp;
    PlaceLeftOf(world, 1.0f);
    std::vector<TargetHit> log;
    if (!GroundCombo(world, log, reason)) {
        return false;
    }
    const loomzero::Mob& boss = Target(world);
    if (boss.breakTicks == 0) {
        reason = "검사 배치가 틀렸다: 3타로 브레이크에 빠지지 않았다";
        return false;
    }
    OverlapPlayerWithMob(world);
    for (int t = 0; t < kTickLimit && boss.breakTicks > 0; ++t) {
        world.Step(Hold(0));
    }
    if (boss.breakTicks != 0 || !boss.contactHeld) {
        reason = "검사 배치가 틀렸다: 회복하지 않았거나 겹친 채 접촉 보류가 걸리지 않았다";
        return false;
    }
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
        if (player.hp != hp0) {
            reason = "브레이크가 끝난 순간 겹쳐 있던 플레이어가 겹친 채 맞았다";
            return false;
        }
    }
    // 떨어진다: 한 판정 뒤 보류가 풀린다
    PlaceLeftOf(world, 2.0f * kTileSize);
    world.Step(Hold(0));
    if (boss.contactHeld || player.hp != hp0) {
        reason = "떨어진 판정에서 접촉 보류가 풀리지 않았거나 맞았다";
        return false;
    }
    OverlapPlayerWithMob(world);
    world.Step(Hold(0));
    if (player.hp != hp0 - boss.contactDamage) {
        reason = "떨어졌다가 다시 닿은 플레이어가 접촉 피해를 받지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 게이지가 없는 보스(SetPoise 를 부르지 않음)는 3타·차지 베기·표식 격발에도 브레이크에 빠지지 않고 접촉 피해도 그대로다
bool RunPoiseNoneTest(std::string& reason) {
    NoHurtHitstop noStop;
    loomzero::World world;
    if (!MakeBreakWorld(world, kBreakRoom, BreakBossScript(0, 1), reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    std::vector<TargetHit> log;
    // 차지샷으로 표식을 걸어 두고 3연타(1타에 격발), 이어 차지 베기
    PlaceLeftOf(world, 3.0f * kTileSize);
    world.Step(PressShot());
    for (int t = 0; t < kTickLimit && player.charge < 2; ++t) {
        world.Step(HoldShot());
    }
    world.Step(Hold(0));
    for (int t = 0; t < kTickLimit && Target(world).markTicks == 0; ++t) {
        world.Step(Hold(0));
    }
    PlaceLeftOf(world, 1.0f);
    world.ConsumeSfxEvents();
    if (!GroundCombo(world, log, reason)) {
        return false;
    }
    Settle(world, log);
    PlaceLeftOf(world, 1.0f);
    StepTarget(world, PressHoldAttack(), log);
    for (int t = 0; t < kTickLimit && (player.saberCharge < 2 || world.IsSwinging() || world.HitstopTicks() > 0); ++t) {
        StepTarget(world, HoldAttack(), log);
    }
    StepTarget(world, Hold(0), log);
    Settle(world, log);
    const loomzero::Mob& boss = Target(world);
    if (HitWith(log, loomzero::kComboFinishTag) == nullptr || HitWith(log, loomzero::kChargeSlashTag) == nullptr || boss.markTicks != 0) {
        reason = "검사 배치가 틀렸다: 3타·차지 베기·표식 격발이 모두 나오지 않았다";
        return false;
    }
    if (boss.poiseMax != 0 || boss.poise != 0 || boss.breakTicks != 0 || boss.guardSide != loomzero::GuardSide::All ||
        CountSfx(world.ConsumeSfxEvents(), loomzero::Sfx::PoiseBreak) != 0) {
        reason = "게이지가 없는 보스가 브레이크에 빠졌다";
        return false;
    }
    const int hp = player.hp;
    OverlapPlayerWithMob(world);
    world.Step(Hold(0));
    if (player.hp != hp - boss.contactDamage) {
        reason = "게이지가 없는 보스의 접촉 피해가 꺼졌다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 잡몹은 보스 피격 규칙을 받지 않는다: 3타에도 게이지·브레이크가 없고, 일반 샷 연타는 bossShotHitInterval 보다 촘촘히 맞는다
bool RunPoiseMobUnaffectedTest(std::string& reason) {
    loomzero::World world;
    if (!MakeBreakWorld(world, kBreakWalkerRoom, kDummyBossScript.data(), reason)) {
        return false;
    }
    std::vector<TargetHit> log;
    PlaceLeftOf(world, 1.0f);
    if (!GroundCombo(world, log, reason)) {
        return false;
    }
    Settle(world, log);
    const loomzero::Mob& walker = Target(world);
    if (HitWith(log, loomzero::kComboFinishTag) == nullptr || walker.boss) {
        reason = "검사 배치가 틀렸다: 3타가 Walker 를 맞히지 않았다";
        return false;
    }
    if (walker.poise != 0 || walker.breakTicks != 0 || walker.contactHeld) {
        reason = "Walker 가 브레이크 게이지를 가졌다";
        return false;
    }
    PlaceLeftOf(world, 2.0f * kTileSize);
    std::vector<int> damageTicks;
    for (int t = 0; t < kTuning.bossShotHitInterval * 2; ++t) {
        const int hp = walker.hp;
        world.Step(TapShot());
        if (walker.hp != hp) {
            damageTicks.push_back(t);
        }
        if (!NewSparks(world, loomzero::HitSparkKind::Fizzle).empty() || walker.shotCooldownTicks != 0) {
            reason = "Walker 에게 일반 샷 간격이 걸렸다";
            return false;
        }
    }
    if (damageTicks.size() < 2 || damageTicks[1] - damageTicks[0] >= kTuning.bossShotHitInterval) {
        reason = "Walker 가 일반 샷 연타를 bossShotHitInterval 보다 촘촘히 맞지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 스크립트 동사 DamagePoise 도 게이지를 깎고 0 이 되면 브레이크에 빠뜨린다(약점 공격처럼 스크립트가 정하는 감소).
// 스크립트 단계가 효과 단계보다 앞이라 빠진 틱 끝에는 브레이크 틱이 이미 하나 줄어 있다
bool RunDamagePoiseVerbTest(std::string& reason) {
    loomzero::World world;
    const int poise = kTuning.poiseComboFinish + 1;
    if (!MakeBreakWorld(world, kBreakRoom, BreakBossScript(poise, 0, poise), reason)) {
        return false;
    }
    const size_t index = FirstLiveMob(world);
    world.DamageMob(index, 1);
    const loomzero::Mob& boss = Target(world);
    for (int t = 0; t < kStayTicks && boss.breakTicks == 0; ++t) {
        world.Step(Hold(0));
    }
    if (boss.poise != 0 || boss.breakTicks != kTuning.breakTicks - 1) {
        reason = "DamagePoise 가 게이지를 깎아 브레이크에 빠뜨리지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

}  // namespace

void RunLoomZeroBreakTests(int& passed, int& failed) {
    RunTest("LoomZero/boss_no_hit_invuln", RunBossNoHitInvulnTest, passed, failed);
    RunTest("LoomZero/boss_buster_below_saber", RunBossBusterBelowSaberTest, passed, failed);
    RunTest("LoomZero/boss_shot_interval", RunBossShotIntervalTest, passed, failed);
    RunTest("LoomZero/poise_sources", RunPoiseSourcesTest, passed, failed);
    RunTest("LoomZero/poise_break", RunPoiseBreakTest, passed, failed);
    RunTest("LoomZero/break_warning_range", RunBreakWarningRangeTest, passed, failed);
    RunTest("LoomZero/break_recover_overlap", RunBreakRecoverOverlapTest, passed, failed);
    RunTest("LoomZero/poise_none", RunPoiseNoneTest, passed, failed);
    RunTest("LoomZero/poise_mob_unaffected", RunPoiseMobUnaffectedTest, passed, failed);
    RunTest("LoomZero/damage_poise_verb", RunDamagePoiseVerbTest, passed, failed);
}
