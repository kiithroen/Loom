// LoomZero 보스 피격 규칙 테스트: 보스 피격 무적 없음, 발사 간격으로 정해지는 버스터 초당 피해와 세이버의 관계, 일반 샷이 보스·잡몹을
// 매 발 맞히는 것, 브레이크 게이지(깎는 공격, 브레이크와 접촉 피해 해제, 예고, 회복, 끝난 순간 겹친 플레이어), 게이지 없는 보스와 잡몹,
// 확정 딜 타임(OpenPunishWindow 의 접촉 피해 해제와 길이, 끝난 순간 겹친 플레이어, 브레이크와의 관계, 김을 끊는 예고)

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
    std::string s = "\nscript VoltHunter\n{\n";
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

// 확정 딜 타임 시험 보스. 제자리에 서서 체력이 줄 때마다 OpenPunishWindow(punish) 를 부른다. poise 는 BreakBossScript 와 같다
std::string PunishBossScript(int poise, int contact, int punish) {
    std::string s = "\nscript VoltHunter\n{\n";
    s += "    initial state Idle\n    {\n        enter\n        {\n";
    s += "            SetHp(" + std::to_string(kBossHp) + ");\n";
    if (poise > 0) {
        s += "            SetPoise(" + std::to_string(poise) + ");\n";
    }
    s += "            SetContactDamage(" + std::to_string(contact) + ");\n";
    s += "            while (true)\n            {\n";
    s += "                int hp = self.Hp;\n";
    s += "                wait until self.Hp < hp;\n";
    s += "                OpenPunishWindow(" + std::to_string(punish) + ");\n";
    s += "            }\n";
    s += "        }\n    }\n}\n";
    return s;
}

// 시험 보스의 확정 딜 타임 길이(틱). 자리 잡기 값이다
constexpr int kPunishTestTicks = 30;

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
    module += kDummyWallCannonScript;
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

// 데이터로 잰 초당 피해: 일반 샷 초당 피해의 상한(샷 피해 ÷ 발사 간격)이 세이버 땅 3연타의 초당 피해보다 낮다. 발사 간격은 플레이어 쪽
// 규칙이라 보스·잡몹 모든 대상에 같다. 3연타 시간은 실제 플레이어 시트의 베기 태그 길이에 타마다 거는 세이버 히트스톱을 더한 틱이고,
// 피해는 Player.loom 의 베기 피해 상수다
bool RunBusterBelowSaberTest(std::string& reason) {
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
        ticks += t + kTuning.saberHitstopTicks + d / kTuning.saberHitstopDamagePerTick;
    }
    if (kTuning.shotFireInterval <= 0 || kTuning.shotDamage <= 0) {
        reason = "shotFireInterval 이나 shotDamage 가 0 이하라 버스터 초당 피해에 상한이 없다";
        return false;
    }
    // 틱당 피해를 곱셈으로 견준다: shotDamage / interval < damage / ticks
    if (kTuning.shotDamage * ticks >= damage * kTuning.shotFireInterval) {
        reason = "일반 샷 초당 피해 상한(" + std::to_string(kTuning.shotDamage) + "/" + std::to_string(kTuning.shotFireInterval) +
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

// 일반 샷은 보스와 잡몹을 가리지 않고 맞힌 발마다 shotDamage 를 준다(튕기거나 피해 없이 사라지는 샷이 없다). 매 틱 새로 누르는 연타로도
// 샷은 shotFireInterval 틱마다 한 발씩만 나가므로 피해 틱 사이는 간격 이상이고, 준 피해는 초당 피해 상한(shotDamage ÷ shotFireInterval)을
// 넘지 않는다
bool RunShotEveryHitTest(std::string& reason) {
    struct Case {
        const char* name;
        std::string_view room;
        std::string boss;
    };
    const Case cases[] = {{"보스", kBreakRoom, BreakBossScript(0, 0)}, {"Walker", kBreakWalkerRoom, std::string(kDummyBossScript)}};
    for (const Case& c : cases) {
        loomzero::World world;
        if (!MakeBreakWorld(world, c.room, c.boss, reason)) {
            return false;
        }
        const int interval = kTuning.shotFireInterval;
        const int window = interval * 6;
        const int hp0 = Target(world).hp;
        std::vector<int> damageTicks;
        int fired = 0;
        int firedInWindow = 0;
        // 연타 구간 뒤에도 기억한 한 발이 나가고 날아가는 샷이 다 맞을 때까지 돌린다
        for (int t = 0; t < kTickLimit && (t < window || !world.Shots().empty() || world.PlayerState().queuedShot != loomzero::QueuedShot::None); ++t) {
            const int hp = Target(world).hp;
            const std::vector<loomzero::Sfx> ev = StepSfx(world, t < window ? TapShot() : Hold(0));
            fired += CountSfx(ev, loomzero::Sfx::Shot);
            firedInWindow += t < window ? CountSfx(ev, loomzero::Sfx::Shot) : 0;
            const int drop = hp - Target(world).hp;
            if (drop != 0 && drop != kTuning.shotDamage) {
                reason = std::string(c.name) + " 이(가) 한 틱에 일반 샷 피해와 다르게 맞았다: " + std::to_string(drop);
                return false;
            }
            if (drop != 0) {
                damageTicks.push_back(t);
            }
            if (!NewSparks(world, loomzero::HitSparkKind::Deflect).empty() ||
                std::any_of(world.Shots().begin(), world.Shots().end(), [](const loomzero::Shot& s) { return s.deflected; })) {
                reason = std::string(c.name) + " 에게 쏜 일반 샷이 튕겼다";
                return false;
            }
        }
        if (fired < 3 || static_cast<int>(damageTicks.size()) != fired || hp0 - Target(world).hp != fired * kTuning.shotDamage) {
            reason = std::string(c.name) + " 이(가) 쏜 일반 샷을 매 발 맞지 않았다: " + std::to_string(fired) + " 발 쏘아 " +
                     std::to_string(damageTicks.size()) + " 번 맞음";
            return false;
        }
        // 매 틱 누른 연타라도 window 틱 동안 나간 샷은 window ÷ interval 발(첫 틱에 한 발이 나가므로 나머지를 올림)을 넘지 않는다
        if (firedInWindow > (window + interval - 1) / interval) {
            reason = std::string(c.name) + ": 매 틱 누른 연타가 " + std::to_string(window) + " 틱에 " + std::to_string(firedInWindow) +
                     " 발을 내 발사 간격으로 정한 초당 피해 상한을 넘었다";
            return false;
        }
        for (size_t i = 1; i < damageTicks.size(); ++i) {
            if (damageTicks[i] - damageTicks[i - 1] < interval) {
                reason = std::string(c.name) + " 이(가) 맞은 틱 사이가 shotFireInterval 보다 짧다: " +
                         std::to_string(damageTicks[i] - damageTicks[i - 1]) + " 틱";
                return false;
            }
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    return true;
}

// 세이버 땅 콤보 마지막 타와 표식 격발만 브레이크 게이지를 그 튜닝 양만큼 깎는다. 1·2타, 공중 베기, 대시 베기, 일반 샷, 차지샷은
// 깎지 않는다. 표식이 걸린 채 맞은 1·2타도 깎지 않고, 3타가 맞은 틱에 3타 몫과 격발 몫이 함께 깎인다
bool RunPoiseSourcesTest(std::string& reason) {
    loomzero::World world;
    if (!MakeBreakWorld(world, kBreakRoom, BreakBossScript(kBossHp, 0), reason)) {
        return false;
    }
    if (kTuning.poiseComboFinish <= 0 || kTuning.poiseMarkBurst <= 0 || !kTuning.markBurst) {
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
    // 표식 격발: 표식이 걸린 보스에게 땅 3연타. 1·2타는 깎지 않고 표식도 남으며, 3타가 맞은 틱에 3타 몫과 격발 몫이 깎인다
    log.clear();
    PlaceLeftOf(world, 1.0f);
    if (!GroundCombo(world, log, reason)) {
        return false;
    }
    Settle(world, log);
    const TargetHit* m1 = HitWith(log, "slash1");
    const TargetHit* m2 = HitWith(log, "slash2");
    const TargetHit* m3 = HitWith(log, loomzero::kComboFinishTag);
    if (m1 == nullptr || m2 == nullptr || m3 == nullptr || Target(world).markTicks != 0) {
        reason = "검사 배치가 틀렸다: 표식이 걸린 보스를 3연타가 모두 맞히지 않았거나 표식이 터지지 않았다";
        return false;
    }
    if (m1->poiseDrop != 0 || m2->poiseDrop != 0 || m3->poiseDrop != kTuning.poiseComboFinish + kTuning.poiseMarkBurst) {
        reason = "표식이 걸린 보스에게 3연타가 게이지를 1·2타 0, 3타 poiseComboFinish + poiseMarkBurst 로 깎지 않았다: " +
                 std::to_string(m1->poiseDrop) + ", " + std::to_string(m2->poiseDrop) + ", " + std::to_string(m3->poiseDrop);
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

// 게이지가 없는 보스(SetPoise 를 부르지 않음)는 3타·표식 격발에도 브레이크에 빠지지 않고 접촉 피해도 그대로다
bool RunPoiseNoneTest(std::string& reason) {
    NoHurtHitstop noStop;
    loomzero::World world;
    if (!MakeBreakWorld(world, kBreakRoom, BreakBossScript(0, 1), reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    std::vector<TargetHit> log;
    // 차지샷으로 표식을 걸어 두고 3연타(3타에 격발)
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
    const loomzero::Mob& boss = Target(world);
    if (HitWith(log, loomzero::kComboFinishTag) == nullptr || boss.markTicks != 0) {
        reason = "검사 배치가 틀렸다: 3타와 표식 격발이 나오지 않았다";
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

// 잡몹은 브레이크 규칙을 받지 않는다: 3타에도 게이지·브레이크·접촉 보류가 없다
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

// 확정 딜 타임: 체력이 준 다음 스크립트 틱에 OpenPunishWindow 가 창을 열고, 열린 틱부터 남은 틱이 0 이 된 틱까지 kPunishTestTicks 틱 동안
// 겹쳐 선 플레이어는 맞지 않는다. 겹친 채 창이 닫히면 겹친 동안은 맞지 않고(접촉 보류), 떨어졌다가 다시 닿으면 맞는다
bool RunPunishWindowContactTest(std::string& reason) {
    NoHurtHitstop noStop;
    loomzero::World world;
    if (!MakeBreakWorld(world, kBreakRoom, PunishBossScript(0, 1, kPunishTestTicks), reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const int hp0 = player.hp;
    PlaceLeftOf(world, 2.0f * kTileSize);
    world.DamageMob(FirstLiveMob(world), 1);
    world.Step(Hold(0));
    const loomzero::Mob& boss = Target(world);
    if (boss.punishTicks <= 0 || boss.punishLength != kPunishTestTicks) {
        reason = "체력이 준 다음 스크립트 틱에 확정 딜 타임이 열리지 않았다";
        return false;
    }
    int window = 1;
    for (int t = 0; t < kTickLimit && boss.punishTicks > 0; ++t) {
        OverlapPlayerWithMob(world);
        world.Step(Hold(0));
        ++window;
        if (player.hp != hp0) {
            reason = "확정 딜 타임 동안 겹쳐 선 플레이어가 맞았다";
            return false;
        }
    }
    if (window != kPunishTestTicks || !boss.contactHeld) {
        reason = "확정 딜 타임이 kPunishTestTicks 틱이 아니거나 겹친 채 닫혀도 접촉 보류가 걸리지 않았다(" + std::to_string(window) + " 틱)";
        return false;
    }
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
        if (player.hp != hp0) {
            reason = "확정 딜 타임이 닫힌 순간 겹쳐 있던 플레이어가 겹친 채 맞았다";
            return false;
        }
    }
    PlaceLeftOf(world, 2.0f * kTileSize);
    world.Step(Hold(0));
    if (boss.contactHeld || player.hp != hp0) {
        reason = "떨어진 판정에서 접촉 보류가 풀리지 않았거나 맞았다";
        return false;
    }
    OverlapPlayerWithMob(world);
    world.Step(Hold(0));
    if (player.hp != hp0 - boss.contactDamage) {
        reason = "확정 딜 타임이 닫힌 뒤 떨어졌다가 다시 닿은 플레이어가 접촉 피해를 받지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 브레이크에 빠지면 열린 확정 딜 타임이 지워지고(브레이크가 접촉 피해 해제와 표시를 이어받는다), 브레이크 중에 부른 OpenPunishWindow 는 창을 열지 않는다
bool RunPunishWindowBreakTest(std::string& reason) {
    loomzero::World world;
    if (!MakeBreakWorld(world, kBreakRoom, PunishBossScript(1, 0, kPunishTestTicks), reason)) {
        return false;
    }
    PlaceLeftOf(world, 2.0f * kTileSize);
    const size_t index = FirstLiveMob(world);
    world.DamageMob(index, 1);
    world.Step(Hold(0));
    const loomzero::Mob& boss = Target(world);
    if (boss.punishTicks <= 0) {
        reason = "검사 배치가 틀렸다: 확정 딜 타임이 열리지 않았다";
        return false;
    }
    world.BreakMob(index);
    if (boss.breakTicks == 0 || boss.punishTicks != 0) {
        reason = "브레이크에 빠졌는데 확정 딜 타임이 남았다";
        return false;
    }
    world.DamageMob(index, 1);
    world.Step(Hold(0));
    if (boss.breakTicks == 0 || boss.punishTicks != 0) {
        reason = "브레이크 중에 부른 OpenPunishWindow 가 창을 열었다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 확정 딜 타임 중 예고(김을 끊는다)가 남은 틱의 마지막 punishWarnTicks 동안만 켜진다(World::PunishWarning)
bool RunPunishWarningRangeTest(std::string& reason) {
    loomzero::Mob mob;
    for (int left = 0; left <= kTuning.punishWarnTicks + kPunishTestTicks; ++left) {
        mob.punishTicks = left;
        const bool expected = left > 0 && left <= kTuning.punishWarnTicks;
        if (loomzero::World::PunishWarning(mob) != expected) {
            reason = "남은 딜 타임 " + std::to_string(left) + " 틱의 예고가 틀렸다";
            return false;
        }
    }
    return true;
}

}  // namespace

void RunLoomZeroBreakTests(int& passed, int& failed) {
    RunTest("LoomZero/boss_no_hit_invuln", RunBossNoHitInvulnTest, passed, failed);
    RunTest("LoomZero/buster_below_saber", RunBusterBelowSaberTest, passed, failed);
    RunTest("LoomZero/shot_every_hit", RunShotEveryHitTest, passed, failed);
    RunTest("LoomZero/poise_sources", RunPoiseSourcesTest, passed, failed);
    RunTest("LoomZero/poise_break", RunPoiseBreakTest, passed, failed);
    RunTest("LoomZero/break_warning_range", RunBreakWarningRangeTest, passed, failed);
    RunTest("LoomZero/break_recover_overlap", RunBreakRecoverOverlapTest, passed, failed);
    RunTest("LoomZero/poise_none", RunPoiseNoneTest, passed, failed);
    RunTest("LoomZero/poise_mob_unaffected", RunPoiseMobUnaffectedTest, passed, failed);
    RunTest("LoomZero/damage_poise_verb", RunDamagePoiseVerbTest, passed, failed);
    RunTest("LoomZero/punish_window_contact", RunPunishWindowContactTest, passed, failed);
    RunTest("LoomZero/punish_window_break", RunPunishWindowBreakTest, passed, failed);
    RunTest("LoomZero/punish_warning_range", RunPunishWarningRangeTest, passed, failed);
}
