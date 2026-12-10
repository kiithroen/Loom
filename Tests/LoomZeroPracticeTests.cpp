// LoomZero 튜닝 저장·어빌리티·연습 기능 테스트: 튜닝 저장소, 어빌리티 끄기, 무적·표적·디버그 잡몹·피해 기록, 방 워프와 진입점, 연습 방 프로젝트, 표적 사격,
// 개발 변수 표와 설정 파일, 개발 전용 방 건너뛰기

#include <set>

#include "Game/LoomZero/DevVars.h"
#include "LoomZeroTestSupport.h"

using namespace loomzero_test;

namespace {

bool RunTuningStorageTest(std::string& reason) {
    // kTuning 은 MutableTuning 저장소를 그대로 읽는다. 값을 바꾸면 몸통 물리가 따라가고, 보호 객체가 끝나면 파일 값으로 돌아온다
    {
        TuningGuard guard;
        loomzero::MutableTuning().runSpeed = loomzero::LoadedTuning().runSpeed * 0.5f;
        if (kTuning.runSpeed != loomzero::MutableTuning().runSpeed || kTuning.runSpeed == loomzero::LoadedTuning().runSpeed) {
            reason = "kTuning 이 바꾼 튜닝 저장소를 읽지 않는다";
            return false;
        }
        loomzero::World world;
        if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        const float x0 = world.PlayerState().body.x;
        world.Step(Hold(1));
        if (std::fabs((world.PlayerState().body.x - x0) - PerTick(kTuning.runSpeed)) > kEps) {
            reason = "바꾼 달리기 속도가 한 틱 이동에 반영되지 않았다";
            return false;
        }
    }
    if (kTuning.runSpeed != loomzero::LoadedTuning().runSpeed) {
        reason = "보호 객체가 끝났는데 튜닝이 파일 값으로 돌아오지 않았다";
        return false;
    }
    return true;
}

bool RunAbilityDefaultsTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return false;
    }
    std::vector<std::string> names;
    for (int i = 0; i < loomzero::kAbilityCount; ++i) {
        const std::string name = loomzero::AbilityName(static_cast<Ability>(i));
        if (!world.HasAbility(static_cast<Ability>(i)) || name.empty() || std::find(names.begin(), names.end(), name) != names.end()) {
            reason = "어빌리티가 기본으로 켜져 있지 않거나 이름이 비었거나 겹친다: " + std::to_string(i);
            return false;
        }
        names.push_back(name);
    }
    // 어빌리티는 설정이라 Reset·다시 시작·스크립트 다시 읽기에도 그대로다
    world.SetAbility(Ability::Dash, false);
    world.SetAbility(Ability::Saber, false);
    std::string err;
    world.Reset();
    world.WarpTo(0, 3.0f * kTileSize, kFloorTop - kTuning.playerHeight * 0.5f);
    if (!world.ReloadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err)) {
        reason = err;
        return false;
    }
    for (int i = 0; i < loomzero::kAbilityCount; ++i) {
        const auto ability = static_cast<Ability>(i);
        if (world.HasAbility(ability) != (ability != Ability::Dash && ability != Ability::Saber)) {
            reason = "Reset·다시 시작·스크립트 다시 읽기가 어빌리티를 바꿨다: " + std::to_string(i);
            return false;
        }
    }
    return true;
}

// 서서 대시를 누르고 5틱 달린 거리를 distance 에 넣고, 대시 틱이 걸렸는지 돌려준다
bool RunDashFor(loomzero::World& world, float& distance) {
    const float x0 = world.PlayerState().body.x;
    world.Step(PressDash(1));
    const bool dashed = world.PlayerState().dashTicks > 0;
    for (int t = 0; t < 4; ++t) {
        world.Step(Hold(1));
    }
    distance = world.PlayerState().body.x - x0;
    return dashed;
}

bool RunAbilityDashTest(std::string& reason) {
    float onDistance = 0.0f;
    float offDistance = 0.0f;
    for (const bool on : {true, false}) {
        loomzero::World world;
        if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        world.SetAbility(Ability::Dash, on);
        if (RunDashFor(world, on ? onDistance : offDistance) != on) {
            reason = on ? "대시가 켜져 있는데 대시가 걸리지 않았다" : "대시가 꺼져 있는데 대시가 걸렸다";
            return false;
        }
        // 꺼져 있으면 대시 점프도 없다
        world.Step(PressJump(1));
        if (world.PlayerState().dashJump && !on) {
            reason = "대시가 꺼져 있는데 대시 점프가 걸렸다";
            return false;
        }
    }
    if (std::fabs(offDistance - 5.0f * PerTick(kTuning.runSpeed)) > kEps || onDistance <= offDistance) {
        reason = "대시를 끄면 달리기 속도로만 가야 하고 켜면 더 멀리 가야 한다";
        return false;
    }
    return true;
}

bool RunAbilityWallJumpTest(std::string& reason) {
    // 벽에 붙어 떨어지는 플레이어: 켜져 있으면 벽 미끄럼에 들어가 점프로 벽을 차고, 꺼져 있으면 아무것도 없다
    for (const bool on : {true, false}) {
        loomzero::World world;
        if (!MakeWorld(world, kLedgeRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        world.SetAbility(Ability::WallJump, on);
        PlacePlayer(world, 14.0f * kTileSize - kTuning.playerWidth, 5.0f * kTileSize);
        bool slid = false;
        for (int t = 0; t < 10; ++t) {
            world.Step(Hold(1));
            slid = slid || world.PlayerState().wallSliding;
        }
        const bool grounded = world.PlayerState().body.grounded;
        world.Step(PressJump(1));
        const bool kicked = world.PlayerState().kickTicks > 0;
        if (grounded || slid != on || kicked != on) {
            reason = std::string("벽점프 어빌리티 ") + (on ? "켬" : "끔") + ": 벽 미끄럼·벽점프 결과가 다르다";
            return false;
        }
    }
    return true;
}

bool RunAbilityShotTest(std::string& reason) {
    // 버스터를 끄면 샷도 충전도 없다
    {
        loomzero::World world;
        if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        world.SetAbility(Ability::Buster, false);
        world.Step(PressShot());
        for (int t = 0; t < kStayTicks; ++t) {
            world.Step(HoldShot());
            if (!world.Shots().empty() || world.PlayerState().charge != loomzero::ChargeLevel::None) {
                reason = "버스터가 꺼져 있는데 샷이 나갔거나 충전했다";
                return false;
            }
        }
        world.Step(Hold(0));
        if (!world.Shots().empty() || world.PlayerState().charge != loomzero::ChargeLevel::None) {
            reason = "버스터가 꺼져 있는데 뗀 샷 키가 샷을 쏘았다";
            return false;
        }
    }
    // 차지샷을 끄면 일반 샷만 나가고 충전 단계는 0 이다
    {
        loomzero::World world;
        if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        world.SetAbility(Ability::ChargeShot, false);
        world.Step(PressShot());
        if (world.Shots().size() != 1 || ChargedShots(world) != 0) {
            reason = "차지샷이 꺼져 있어도 눌렀을 때 일반 샷이 한 발 나가야 한다";
            return false;
        }
        for (int t = 0; t < kStayTicks; ++t) {
            world.Step(HoldShot());
            if (world.PlayerState().charge != loomzero::ChargeLevel::None) {
                reason = "차지샷이 꺼져 있는데 충전했다";
                return false;
            }
        }
        world.Step(Hold(0));
        if (ChargedShots(world) != 0) {
            reason = "차지샷이 꺼져 있는데 차지샷이 나갔다";
            return false;
        }
    }
    // 모으는 도중에 차지샷을 끄면 충전이 풀리고 떼도 차지샷이 나가지 않는다
    {
        loomzero::World world;
        if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        world.Step(PressShot());
        for (int t = 0; t < kTickLimit && world.PlayerState().charge != loomzero::ChargeLevel::Full; ++t) {
            world.Step(HoldShot());
        }
        if (world.PlayerState().charge != loomzero::ChargeLevel::Full) {
            reason = "검사 배치가 틀렸다: 충전이 다 차지 않았다";
            return false;
        }
        world.SetAbility(Ability::ChargeShot, false);
        world.Step(HoldShot());
        world.Step(Hold(0));
        if (world.PlayerState().charge != loomzero::ChargeLevel::None || ChargedShots(world) != 0) {
            reason = "모으던 도중에 차지샷을 껐는데 충전이 남았거나 차지샷이 나갔다";
            return false;
        }
    }
    return true;
}

bool RunAbilitySaberTest(std::string& reason) {
    // 베기를 끄면 땅에서 베지 않는다
    for (const bool on : {true, false}) {
        loomzero::World world;
        if (!MakeSlashWorld(world, kSlashRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        world.SetAbility(Ability::Saber, on);
        world.Step(PressAttack());
        if (world.IsSwinging() != on) {
            reason = on ? "베기가 켜져 있는데 베지 않았다" : "베기가 꺼져 있는데 땅에서 베었다";
            return false;
        }
        if (!on) {
            for (int t = 0; t < 5; ++t) {
                world.Step(Hold(0));
            }
            if (!world.DamageLog().empty()) {
                reason = "베기가 꺼져 있는데 잡몹이 맞았다";
                return false;
            }
        }
    }
    // 공중에서도 베지 않고, 공중 베기만 끄면 땅 베기는 되고 공중 베기는 안 된다
    for (const bool saber : {false, true}) {
        for (const bool air : {true, false}) {
            loomzero::World world;
            if (!MakeSlashWorld(world, kSlashRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
                return false;
            }
            world.SetAbility(Ability::Saber, saber);
            world.SetAbility(Ability::AirSlash, air);
            PlacePlayer(world, 2.0f * kTileSize, 2.0f * kTileSize);
            world.Step(Hold(0));
            world.Step(Hold(0));
            if (world.PlayerState().body.grounded) {
                reason = "검사 배치가 틀렸다: 공중에 있지 않다";
                return false;
            }
            world.Step(PressAttack());
            if (world.IsSwinging() != (saber && air)) {
                reason = std::string("공중 베기(베기 ") + (saber ? "켬" : "끔") + ", 공중 베기 " + (air ? "켬" : "끔") + "): 결과가 다르다";
                return false;
            }
        }
    }
    // 땅 베기는 공중 베기 어빌리티와 상관없다
    {
        loomzero::World world;
        if (!MakeSlashWorld(world, kSlashRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        world.SetAbility(Ability::AirSlash, false);
        world.Step(PressAttack());
        if (!world.IsSwinging()) {
            reason = "공중 베기를 꺼도 땅 베기는 되어야 한다";
            return false;
        }
    }
    // 베기 연타를 끄면 1타가 2타로 이어지지 않는다(켜 두면 이어진다)
    for (const bool on : {true, false}) {
        loomzero::World world;
        if (!MakeSlashWorld(world, kSlashRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        world.SetAbility(Ability::SaberCombo, on);
        std::vector<SlashHit> hits;
        std::vector<std::string> tags;
        StepLogging(world, PressAttack(), hits, tags);
        StepLogging(world, Hold(0), hits, tags);
        StepLogging(world, PressAttack(), hits, tags);
        for (int t = 0; t < kStayTicks * 2; ++t) {
            StepLogging(world, Hold(0), hits, tags);
        }
        const std::vector<std::string> expected = on ? std::vector<std::string>{"slash1", "slash2"} : std::vector<std::string>{"slash1"};
        if (tags != expected) {
            reason = std::string("베기 연타 어빌리티 ") + (on ? "켬" : "끔") + ": 베기 태그 순서가 다르다";
            return false;
        }
    }
    return true;
}

bool RunGodModeTest(std::string& reason) {
    // 잡몹 접촉과 적 탄: 체력도 무적·밀림도 없다. 조절군으로 godMode 가 꺼져 있으면 맞는지 먼저 본다
    {
        ShooterOrder order;
        order.contact = 1;
        loomzero::World world;
        if (!MakeShooterWorld(world, order, kShotRoom, reason)) {
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        OverlapPlayerWithMob(world);
        world.Step(Hold(0));
        if (player.hp >= kTuning.playerMaxHp) {
            reason = "검사 배치가 틀렸다: godMode 가 꺼져 있는데 접촉으로 맞지 않았다";
            return false;
        }
        world.MutablePractice().godMode = true;
        world.SetPlayerHp(kTuning.playerMaxHp);
        if (!StepUntilVulnerable(world)) {
            reason = "무적이 끝나지 않았다";
            return false;
        }
        for (int t = 0; t < kStayTicks; ++t) {
            OverlapPlayerWithMob(world);
            world.Step(Hold(0));
            if (player.hp != kTuning.playerMaxHp || player.invulnTicks != 0 || player.hurtTicks != 0) {
                reason = "godMode 인데 잡몹 접촉에 맞았다";
                return false;
            }
        }
        order.velocity = {-kTuning.shotSpeed, 0.0f};
        order.damage = 1;
        const loomzero::Body& mob = (*world.Mobs().begin()).body;
        PlacePlayer(world, mob.x - 5.0f * kTileSize, kFloorTop - kTuning.playerHeight);
        world.Step(Hold(0));
        FireStep(world, order);
        loomzero::EnemyShot last;
        if (world.EnemyShots().empty() || !StepUntilNoEnemyShots(world, last)) {
            reason = "검사 배치가 틀렸다: 적 탄이 나가지 않았거나 사라지지 않았다";
            return false;
        }
        if (player.hp != kTuning.playerMaxHp || player.invulnTicks != 0 || player.deadTicks != 0) {
            reason = "godMode 인데 적 탄에 맞았다";
            return false;
        }
    }
    // 보스 공격 상자
    {
        loomzero::World world;
        std::string module(kBossDashScript);
        for (const loomzero::SpawnGlyph& glyph : loomzero::SpawnGlyphs()) {
            if (std::string_view(glyph.script) != "VoltHunter") {
                module += "script " + std::string(glyph.script) + " { initial state Idle { } }\n";
            }
        }
        module += DummyGimmickScripts();
        std::string err;
        if (!world.LoadSource(module, err) || !world.LoadRoomText("test", kBossDashRoom, err) || !world.LoadSprites(LoomZeroAssets(), err) ||
            BossIndex(world) < 0 || !StepUntilGrounded(world, Hold(0))) {
            reason = "검사 배치가 틀렸다: " + err;
            return false;
        }
        world.MutablePractice().godMode = true;
        const loomzero::Mob& boss = world.Mobs()[static_cast<size_t>(BossIndex(world))];
        const loomzero::Player& player = world.PlayerState();
        // 피격 판정의 오른쪽 끝을 보스 몸통 왼쪽 1px 밖에 둔다
        PlacePlayer(world, Left(boss.body) - 1.0f - (player.body.w + world.PlayerHurtBox().w) * 0.5f, kFloorTop - player.body.h);
        bool armedOnPlayer = false;
        for (int t = 0; t < kTickLimit / 2; ++t) {
            loomzero::HitBox box;
            armedOnPlayer = armedOnPlayer || (world.MobAttackBox(boss, box) && loomzero::BoxesOverlap(world.PlayerHurtBox(), box));
            world.Step(Hold(0));
            if (player.hp != kTuning.playerMaxHp) {
                reason = "godMode 인데 보스 공격 상자에 맞았다";
                return false;
            }
        }
        if (!armedOnPlayer) {
            reason = "검사 배치가 틀렸다: 공격 상자가 플레이어에 닿지 않았다";
            return false;
        }
    }
    // 가시는 피해가 없다
    {
        loomzero::World world;
        if (!MakeWorld(world, kSpikeRoom, reason)) {
            return false;
        }
        world.MutablePractice().godMode = true;
        PlaceOverSpikeFloor(world, kFloorTop - kTuning.playerHeight - 4.0f);
        for (int t = 0; t < kStayTicks; ++t) {
            world.Step(Hold(0));
            if (world.PlayerState().deadTicks != 0 || world.PlayerState().hp != kTuning.playerMaxHp) {
                reason = "godMode 인데 가시에 닿아 쓰러졌다";
                return false;
            }
        }
    }
    // 구덩이는 그대로 쓰러뜨리고, 다시 시작한 뒤에도 godMode 가 남는다
    {
        loomzero::World world;
        if (!MakeWorld(world, kPitRoom, reason)) {
            return false;
        }
        world.MutablePractice().godMode = true;
        PlaceOverPit(world);
        const loomzero::Room& room = world.CurrentRoom();
        const int fall = TicksToFallBelow(Top(world.PlayerState().body), room.PixelHeight());
        for (int t = 0; t < fall + 1; ++t) {
            world.Step(Hold(0));
        }
        if (world.PlayerState().deadTicks == 0) {
            reason = "godMode 인데 구덩이에 떨어진 플레이어가 쓰러지지 않았다";
            return false;
        }
        for (int t = 0; t < kTuning.respawnTicks + 2; ++t) {
            world.Step(Hold(0));
        }
        if (world.PlayerState().deadTicks != 0 || world.PlayerState().hp != kTuning.playerMaxHp || !world.Practice().godMode) {
            reason = "구덩이에서 쓰러진 뒤 다시 시작하지 않았거나 godMode 가 풀렸다";
            return false;
        }
    }
    return true;
}

bool RunMobsInvincibleTest(std::string& reason) {
    loomzero::World world;
    if (!MakeSlashWorld(world, kSlashRoom, reason) || !StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: " + reason;
        return false;
    }
    const loomzero::Mob& mob = *world.Mobs().begin();
    world.SetMobHp(0, 1);
    world.MutablePractice().mobsInvincible = true;
    world.DamageMob(0, 99);
    if (LiveMobs(world) != 1 || mob.hp != 1 || mob.flashTicks != kTuning.hitFlashTicks || world.DamageLog().size() != 1 ||
        world.DamageLog().front().damage != 99 || !world.Explosions().empty()) {
        reason = "무적인 잡몹이 체력을 잃었거나 번쩍이지 않았거나 피해 기록이 남지 않았다";
        return false;
    }
    // 샷과 베기도 체력을 깎지 않고 기록만 남긴다
    world.Step(PressShot());
    world.Step(Hold(0));
    world.Step(PressAttack());
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
    }
    bool saber = false;
    bool shot = false;
    for (const loomzero::DamageRecord& r : world.DamageLog()) {
        saber = saber || r.source == DamageSource::Saber;
        shot = shot || r.source == DamageSource::Shot;
    }
    if (LiveMobs(world) != 1 || mob.hp != 1 || !saber || !shot) {
        reason = "무적인 잡몹이 샷·베기에 체력을 잃었거나 기록이 남지 않았다";
        return false;
    }
    // 끄면 같은 피해로 쓰러진다
    world.MutablePractice().mobsInvincible = false;
    world.DamageMob(0, 1);
    if (LiveMobs(world) != 0 || world.Explosions().empty()) {
        reason = "무적을 껐는데 잡몹이 쓰러지지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunKillMobAtTest(std::string& reason) {
    loomzero::World world;
    if (!MakeSlashWorld(world, kSlashRoom, reason) || !StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: " + reason;
        return false;
    }
    if (!world.SpawnDebugMob("Walker", 10.0f * kTileSize, kFloorTop)) {
        reason = "검사 배치가 틀렸다: 디버그 잡몹을 띄우지 못했다";
        return false;
    }
    world.Step(Hold(0));
    const size_t count = LiveMobs(world);
    // 무적이어도 하나만 쓰러지고 폭발이 남으며 피해 기록은 남지 않는다
    world.MutablePractice().mobsInvincible = true;
    world.KillMobAt(0);
    if (LiveMobs(world) != count - 1 || world.Explosions().empty() || !world.DamageLog().empty()) {
        reason = "KillMobAt 이 무적에서 잡몹 하나를 쓰러뜨리지 않았거나 피해 기록을 남겼다";
        return false;
    }
    world.KillMobAt(1000);
    if (LiveMobs(world) != count - 1) {
        reason = "KillMobAt 이 범위 밖 칸에서 잡몹을 지웠다";
        return false;
    }
    // RespawnPlayer 는 지금 튜닝 체력으로 다시 시작한다
    loomzero::Tuning& tuning = loomzero::MutableTuning();
    const loomzero::Tuning saved = tuning;
    tuning.playerMaxHp = saved.playerMaxHp + 3;
    world.RespawnPlayer();
    const bool ok = world.PlayerState().hp == tuning.playerMaxHp;
    tuning = saved;
    if (!ok) {
        reason = "RespawnPlayer 가 바뀐 최대 체력으로 시작하지 않았다";
        return false;
    }
    return true;
}

bool RunDamageLogTest(std::string& reason) {
    loomzero::World world;
    if (!MakeSlashWorld(world, kSlashRoom, reason) || !StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: " + reason;
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const int instance = (*world.Mobs().begin()).instance;
    // 기록이 정확히 하나이고 출처·피해·잡몹·틱이 맞는지
    auto only = [&](DamageSource source, int damage, const char* what) {
        const auto& log = world.DamageLog();
        if (log.size() != 1 || log[0].source != source || log[0].damage != damage || log[0].mobInstance != instance ||
            log[0].tick != world.TickCount()) {
            reason = std::string(what) + ": 피해 기록이 하나가 아니거나 출처·피해·잡몹·틱이 다르다";
            return false;
        }
        return true;
    };
    world.DamageMob(0, 3);
    if (!only(DamageSource::Debug, 3, "DamageMob")) {
        return false;
    }
    world.ClearDamageLog();
    world.Step(PressShot());
    if (!only(DamageSource::Shot, kTuning.shotDamage, "일반 샷")) {
        return false;
    }
    // 차지샷: 모아서 뗀다
    for (int t = 0; t < kTickLimit && player.charge != loomzero::ChargeLevel::Full; ++t) {
        world.Step(HoldShot());
    }
    world.ClearDamageLog();
    world.Step(Hold(0));
    if (!only(DamageSource::ChargedShot, kTuning.chargedShotDamage, "차지샷")) {
        return false;
    }
    // 베기: 한 번 베면 한 번 기록되고 피해는 그 베기의 피해다
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
    }
    world.ClearDamageLog();
    world.Step(PressAttack());
    const int slashDamage = player.swing.damage;
    for (int t = 0; t < kTickLimit && world.IsSwinging(); ++t) {
        world.Step(Hold(0));
    }
    if (slashDamage <= 0 || world.DamageLog().size() != 1 || world.DamageLog()[0].source != DamageSource::Saber ||
        world.DamageLog()[0].damage != slashDamage) {
        reason = "베기가 Saber 출처로 한 번 기록되지 않았다";
        return false;
    }
    // 다시 시작은 기록을 지우지 않고 Reset 은 지운다
    world.WarpTo(0, 3.0f * kTileSize, kFloorTop - kTuning.playerHeight * 0.5f);
    if (world.DamageLog().size() != 1) {
        reason = "다시 시작이 피해 기록을 지웠다";
        return false;
    }
    world.Reset();
    if (!world.DamageLog().empty()) {
        reason = "Reset 이 피해 기록을 지우지 않았다";
        return false;
    }
    // 틱마다 한 번씩 맞히면 창 길이만큼의 기록만 남고, 남은 것은 창 안의 최근 기록이다
    world.Step(Hold(0));
    for (int64_t t = 0; t < loomzero::kDamageLogTicks + 20; ++t) {
        if (LiveMobs(world) == 0) {
            reason = "검사 배치가 틀렸다: 잡몹이 사라졌다";
            return false;
        }
        world.DamageMob(0, 1);
        world.Step(Hold(0));
    }
    const auto& log = world.DamageLog();
    const int64_t last = world.TickCount() - 1;
    if (static_cast<int64_t>(log.size()) != loomzero::kDamageLogTicks || log.back().tick != last ||
        log.front().tick != last - loomzero::kDamageLogTicks + 1) {
        reason = "피해 기록이 창 길이만큼의 최근 기록만 남기지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunSpawnDebugMobTest(std::string& reason) {
    // 화면 밖 먼 곳에 띄워도 지워지지 않고, 발이 주어진 높이에 서며, 플레이어 쪽을 보고, 스폰 지점에 묶이지 않는다
    {
        loomzero::World world;
        if (!MakeWorld(world, kWideRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        const float x = 50.0f * kTileSize + 8.0f;
        if (!world.SpawnDebugMob("Walker", x, kFloorTop)) {
            reason = "SpawnDebugMob 이 Walker 를 띄우지 못했다";
            return false;
        }
        for (int t = 0; t < kStayTicks; ++t) {
            world.Step(Hold(0));
        }
        const loomzero::Mob* found = nullptr;
        for (const loomzero::Mob& mob : world.Mobs()) {
            if (mob.debug) {
                found = &mob;
            }
        }
        if (found == nullptr || x < static_cast<float>(world.CameraX() + loomzero::kVirtualWidth) + kTuning.cullMargin) {
            reason = "화면 밖의 디버그 잡몹이 지워졌거나 검사 배치가 틀렸다";
            return false;
        }
        if (!found->body.grounded || std::fabs(Bottom(found->body) - kFloorTop) > kEps || found->body.facing != -1 || found->spawnPoint != -1 ||
            found->boss || world.MobScript(*found) != "Walker") {
            reason = "디버그 잡몹의 발 높이·바라보는 쪽·스폰 지점·스크립트 이름이 다르다";
            return false;
        }
    }
    // 방 아래로 빠지면 폭발 없이 지워진다
    {
        loomzero::World world;
        if (!MakeWorld(world, kPitRoom, reason)) {
            return false;
        }
        const float pitCenter = framework::TileOrigin(kPitFirstTx, kTileSize) +
                                static_cast<float>((kPitLastTx - kPitFirstTx + 1) * kTileSize) * 0.5f;
        if (!world.SpawnDebugMob("Walker", pitCenter, kFloorTop)) {
            reason = "SpawnDebugMob 이 구덩이 위에 띄우지 못했다";
            return false;
        }
        auto debugMobs = [&]() {
            int n = 0;
            for (const loomzero::Mob& mob : world.Mobs()) {
                n += mob.debug ? 1 : 0;
            }
            return n;
        };
        world.Step(Hold(0));
        if (debugMobs() != 1) {
            reason = "구덩이 위에 띄운 디버그 잡몹이 떨어지기 전에 지워졌다";
            return false;
        }
        for (int t = 0; t < kTickLimit && debugMobs() != 0; ++t) {
            world.Step(Hold(0));
        }
        if (debugMobs() != 0 || !world.Explosions().empty()) {
            reason = "방 아래로 빠진 디버그 잡몹이 폭발 없이 지워지지 않았다";
            return false;
        }
    }
    // 보스 스크립트는 boss 로 띄운다. 방에 보스 스폰이 없으니 문은 잠기지 않고, 쓰러져도 처치 기록이 남지 않는다. 모르는 스크립트는 실패한다
    {
        loomzero::World world;
        if (!MakeWorld(world, kFlatRoom, reason)) {
            return false;
        }
        const size_t before = world.Mobs().Size();
        if (world.SpawnDebugMob("Ghost", 100.0f, kFloorTop) || world.SpawnDebugMob("Player", 100.0f, kFloorTop) || world.Mobs().Size() != before) {
            reason = "SpawnGlyphs 표에 없는 스크립트를 띄웠다";
            return false;
        }
        if (!world.SpawnDebugMob("VoltHunter", 200.0f, kFloorTop) || world.FindBoss() == nullptr || !world.FindBoss()->debug || world.DoorsLocked()) {
            reason = "VoltHunter 를 boss 로 띄우지 못했거나 문이 잠겼다";
            return false;
        }
        world.KillAllMobs();
        if (LiveMobs(world) != 0 || world.BossDefeated(0) || world.Explosions().size() < 5) {
            reason = "디버그 보스를 쓰러뜨렸는데 폭발이 없거나 처치가 기록됐다";
            return false;
        }
    }
    return true;
}

// KillBoss 는 지금 방의 살아 있는 보스를 잡몹 무적과 상관없이 쓰러뜨려 처치를 적고 문을 연다. 보스가 없으면 아무것도 하지 않고 false 다
bool RunKillBossTest(std::string& reason) {
    loomzero::World world;
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) || !world.LoadRoomDirectory(fs::path(LOOM_LOOMZERO_DIR) / "Rooms", err)) {
        reason = err;
        return false;
    }
    world.Step(Hold(0));
    if (world.FindBoss() != nullptr || world.KillBoss()) {
        reason = "보스가 없는 방에서 KillBoss 가 true 를 돌려줬다";
        return false;
    }
    const int room = world.FindRoomIndex("S1Boss");
    if (room < 0) {
        reason = "검사 배치가 틀렸다: S1Boss 방이 없다";
        return false;
    }
    world.MutablePractice().godMode = true;
    world.MutablePractice().mobsInvincible = true;
    world.WarpToRoom(room);
    if (!StepUntilGrounded(world, Hold(0)) || world.FindBoss() == nullptr || !world.DoorsLocked()) {
        reason = "검사 배치가 틀렸다: S1Boss 에 보스가 나오지 않았거나 문이 잠기지 않았다";
        return false;
    }
    if (!world.KillBoss() || world.FindBoss() != nullptr || world.DoorsLocked() || !world.BossDefeated(room) || world.Explosions().empty()) {
        reason = "KillBoss 가 보스를 쓰러뜨려 처치를 적고 문을 열지 않았다";
        return false;
    }
    if (world.KillBoss()) {
        reason = "보스를 쓰러뜨린 뒤 KillBoss 가 다시 true 를 돌려줬다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunMobControlTest(std::string& reason) {
    // 지우기는 폭발이 없고, 쓰러뜨리기는 잡몹마다 폭발이 남는다
    loomzero::World world;
    if (!MakeSlashWorld(world, kSlashRoom, reason) || !StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: " + reason;
        return false;
    }
    for (int i = 0; i < 2; ++i) {
        if (!world.SpawnDebugMob("Walker", 10.0f * kTileSize + static_cast<float>(i) * kTileSize, kFloorTop)) {
            reason = "검사 배치가 틀렸다: 디버그 잡몹을 띄우지 못했다";
            return false;
        }
    }
    world.Step(Hold(0));
    const size_t count = LiveMobs(world);
    if (count != 3) {
        reason = "검사 배치가 틀렸다: 잡몹이 셋이 아니다";
        return false;
    }
    world.SetMobHp(0, 7);
    if ((*world.Mobs().begin()).hp != 7 || (*world.Mobs().begin()).maxHp < 7) {
        reason = "SetMobHp 가 체력을 정하지 않았다";
        return false;
    }
    world.SetMobHp(0, -4);
    if ((*world.Mobs().begin()).hp != 1) {
        reason = "SetMobHp 가 체력을 1 이상으로 자르지 않았다";
        return false;
    }
    world.KillAllMobs();
    if (LiveMobs(world) != 0 || world.Explosions().size() < count) {
        reason = "KillAllMobs 가 잡몹을 쓰러뜨린 폭발을 남기지 않았다";
        return false;
    }
    world.WarpTo(0, 3.0f * kTileSize, kFloorTop - kTuning.playerHeight * 0.5f);
    if (!world.SpawnDebugMob("Walker", 10.0f * kTileSize, kFloorTop)) {
        reason = "검사 배치가 틀렸다: 디버그 잡몹을 띄우지 못했다";
        return false;
    }
    world.DespawnAllMobs();
    if (LiveMobs(world) != 0 || !world.Explosions().empty()) {
        reason = "DespawnAllMobs 가 잡몹을 남겼거나 폭발을 남겼다";
        return false;
    }
    // 보스 방: 지우면 처치가 기록되지 않고, 쓰러뜨리면 기록돼 문이 열린다
    for (const bool kill : {false, true}) {
        loomzero::World arena;
        std::string err;
        if (!arena.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) || !arena.LoadRooms(BossRooms(), err)) {
            reason = err;
            return false;
        }
        const float doorX = framework::CenterFromMinEdge(static_cast<float>(kTileSize), kTuning.playerWidth);
        arena.WarpTo(kArenaIndex, doorX, kFloorTop - kTuning.playerHeight * 0.5f);
        if (BossIndex(arena) < 0 || !arena.DoorsLocked()) {
            reason = "검사 배치가 틀렸다: 보스 방에 보스가 없다";
            return false;
        }
        if (kill) {
            arena.KillAllMobs();
        } else {
            arena.DespawnAllMobs();
        }
        const bool defeated = arena.BossDefeated(kArenaIndex);
        const bool exploded = !arena.Explosions().empty();
        if (defeated != kill || arena.DoorsLocked() == kill || BossIndex(arena) >= 0 || exploded != kill) {
            reason = kill ? "KillAllMobs 가 보스 처치를 기록하지 않았거나 폭발이 없다" : "DespawnAllMobs 가 보스 처치를 기록했거나 폭발을 남겼다";
            return false;
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// kPitRoom 의 구덩이 칸에 놓인 잡몹이 방 아래로 빠져 지워질 때까지 제자리에 서서 돌린다(구덩이 왼쪽 잡몹 하나만 남는다).
// 구덩이 위에 놓은 몸통이 떨어지는 잡몹에 맞지 않고 구덩이로만 쓰러지게 한다
bool StepUntilPitMobGone(loomzero::World& world) {
    for (int t = 0; t < kTickLimit && LiveMobs(world) > 1; ++t) {
        world.Step(Hold(0));
    }
    return LiveMobs(world) == 1;
}

bool RunPlayerHpAndRespawnHereTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kPitRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
        return false;
    }
    if (!StepUntilPitMobGone(world)) {
        reason = "검사 배치가 틀렸다: 구덩이 칸의 잡몹이 빠지지 않았다";
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    world.SetPlayerHp(0);
    if (player.hp != 1) {
        reason = "SetPlayerHp(0) 이 1 로 자르지 않았다";
        return false;
    }
    world.SetPlayerHp(kTuning.playerMaxHp + 5);
    if (player.hp != kTuning.playerMaxHp) {
        reason = "SetPlayerHp 가 최대 체력으로 자르지 않았다";
        return false;
    }
    world.SetPlayerHp(2);
    if (player.hp != 2) {
        reason = "SetPlayerHp 가 체력을 정하지 않았다";
        return false;
    }
    // 지금 자리와 바라보는 쪽이 다시 시작 자리가 된다
    for (int t = 0; t < 5; ++t) {
        world.Step(Hold(-1));
    }
    world.Step(Hold(0));
    const float x = player.body.x;
    const float feet = Bottom(player.body);
    world.SetRespawnHere();
    PlaceOverPit(world);
    for (int t = 0; t < kTickLimit && player.deadTicks == 0; ++t) {
        world.Step(Hold(0));
    }
    if (player.deadTicks == 0) {
        reason = "검사 배치가 틀렸다: 구덩이에 떨어져도 쓰러지지 않았다";
        return false;
    }
    for (int t = 0; t < kTuning.respawnTicks + 2 && player.deadTicks != 0; ++t) {
        world.Step(Hold(0));
    }
    if (player.deadTicks != 0 || std::fabs(player.body.x - x) > kEps || std::fabs(Bottom(player.body) - feet) > kEps ||
        player.body.facing != -1 || player.hp != kTuning.playerMaxHp) {
        reason = "SetRespawnHere 자리에서 다시 시작하지 않았다";
        return false;
    }
    // 쓰러져 있는 동안은 체력을 바꾸지 않는다. 다시 시작하며 구덩이 칸 잡몹도 다시 나오므로 빠질 때까지 기다린다
    if (!StepUntilPitMobGone(world)) {
        reason = "검사 배치가 틀렸다: 다시 시작한 뒤 구덩이 칸의 잡몹이 빠지지 않았다";
        return false;
    }
    PlaceOverPit(world);
    for (int t = 0; t < kTickLimit && player.deadTicks == 0; ++t) {
        world.Step(Hold(0));
    }
    world.SetPlayerHp(5);
    if (player.hp != 0) {
        reason = "쓰러져 있는 플레이어의 체력을 바꿨다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 워프 시험 방. 가로 20칸 x 세로 10칸이고 왼쪽·오른쪽 끝 열의 5~8번째 줄이 문(left·right 글자)이며 8번째 줄 안쪽을 row8 로 정한다
std::string WarpRoomText(char left, char right, std::string_view row8) {
    std::string text(kFlatRoom.substr(0, 5 * 21));
    const std::string open(18, '.');
    for (int row = 5; row < 8; ++row) {
        text += std::string(1, left) + open + std::string(1, right) + "\n";
    }
    text += std::string(1, left) + std::string(row8) + std::string(1, right) + "\n";
    text += "####################\n";
    return text;
}

// Q(오른쪽 문만) - Mid(양쪽 문) - S(시작점, 양쪽 문, 진입점이 있을 수 있다) - M(왼쪽 문만), 문이 없는 Plain, 진입점 E 만 있는 EntryRoom
std::vector<loomzero::RoomSource> WarpRooms(bool withEntry) {
    std::string sRow(18, '.');
    sRow[1] = 'P';
    if (withEntry) {
        sRow[9] = 'E';
    }
    std::string plain(kFlatRoom);
    plain[plain.find('P')] = '.';
    std::string entryRoom(kFlatRoom);
    entryRoom[entryRoom.find('P')] = 'E';
    const std::string open(18, '.');
    return {
        {"Q", WarpRoomText('#', '|', open) + "\nright = Mid\n"},
        {"Mid", WarpRoomText('|', '|', open) + "\nleft = Q\nright = S\n"},
        {"S", WarpRoomText('|', '|', sRow) + "\nleft = Mid\nright = M\n"},
        {"M", WarpRoomText('|', '#', open) + "\nleft = S\n"},
        {"Plain", plain},
        {"EntryRoom", entryRoom},
    };
}

bool RunWarpToRoomTest(std::string& reason) {
    for (const bool withEntry : {true, false}) {
        loomzero::World world;
        std::string err;
        if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) || !world.LoadRooms(WarpRooms(withEntry), err)) {
            reason = err;
            return false;
        }
        if (world.FindRoomIndex("Nope") != -1 || world.FindRoomIndex("S") != 2) {
            reason = "FindRoomIndex 가 방 이름의 인덱스를 돌려주지 않았다";
            return false;
        }
        const loomzero::Body& body = world.PlayerState().body;
        // edge: 'c' 몸통 가운데 x, 'l' 왼쪽 끝, 'r' 오른쪽 끝이 want 이고 발이 kFloorTop 이어야 한다
        auto warp = [&](const char* name, char edge, float want, const char* what) {
            const int index = world.FindRoomIndex(name);
            world.WarpToRoom(index);
            const float x = edge == 'c' ? body.x : (edge == 'l' ? Left(body) : Right(body));
            if (world.CurrentRoomIndex() != index || std::fabs(x - want) > kEps || std::fabs(Bottom(body) - kFloorTop) > kEps) {
                reason = std::string(withEntry ? "진입점 있는 묶음: " : "진입점 없는 묶음: ") + what + " 자리가 다르다";
                return false;
            }
            return true;
        };
        // 진입점이 시작점보다 먼저이고, 문이 양쪽이면 왼쪽 문이 먼저다
        if (!warp("S", 'c', framework::TileCenter(withEntry ? 10 : 2, kTileSize), "진입점 또는 시작점") ||
            !warp("Mid", 'l', framework::TileOrigin(1, kTileSize), "왼쪽 문 안쪽") ||
            !warp("M", 'l', framework::TileOrigin(1, kTileSize), "왼쪽 문 안쪽(M)") ||
            !warp("Q", 'r', framework::TileOrigin(19, kTileSize), "오른쪽 문 안쪽") ||
            !warp("Plain", 'c', framework::TileCenter(10, kTileSize), "방 가운데 바닥") ||
            !warp("EntryRoom", 'c', framework::TileCenter(2, kTileSize), "진입점만 있는 방")) {
            return false;
        }
        // 범위 밖 인덱스는 아무것도 하지 않는다
        const int here = world.CurrentRoomIndex();
        world.WarpToRoom(-1);
        world.WarpToRoom(100);
        if (world.CurrentRoomIndex() != here) {
            reason = "범위 밖 방으로 워프했다";
            return false;
        }
    }
    return true;
}

bool RunEntryParseTest(std::string& reason) {
    // 방 텍스트 'E': 빈칸이고 진입점이 된다. 없으면 -1, 한 방에 둘이면 오류다
    std::string text(kFlatRoom);
    loomzero::Room room;
    std::string err;
    if (!loomzero::ParseRoom("x", text, room, err) || room.entryTx != -1 || room.entryTy != -1) {
        reason = "진입점이 없는 방의 진입점이 -1 이 아니다";
        return false;
    }
    text[text.find("#.P") + 1] = 'E';
    if (!loomzero::ParseRoom("x", text, room, err) || room.entryTx != 1 || room.entryTy != 8 ||
        room.ShapeAt(1, 8) != framework::TileShape::Empty) {
        reason = "방 텍스트 E 가 진입점으로 읽히지 않았다: " + err;
        return false;
    }
    text[text.find("#.P") + 10] = 'E';
    if (loomzero::ParseRoom("x", text, room, err) || err.find("한 개까지") == std::string::npos) {
        reason = "진입점 둘을 받아들였거나 오류가 다르다: " + err;
        return false;
    }
    // LDtk Entry·Dummy 엔티티: 같은 내용이면 같은 방이고, Entry 가 둘이면 오류다
    std::string one(kFlatRoom);
    one[one.find("#.P") + 4] = 'E';
    one[one.find("#.P") + 1] = 'd';
    const LdtkLevel level = LdtkLevelFromText("E", one);
    std::vector<loomzero::Room> fromLdtk;
    loomzero::Room fromText;
    if (!loomzero::ParseRoom("E", one, fromText, err) || !loomzero::AppendLdtkRooms("test.ldtk", LdtkProjectJson({level}), fromLdtk, err) ||
        fromLdtk.size() != 1 || fromLdtk[0] != fromText || fromLdtk[0].entryTx < 0 || fromLdtk[0].spawns.size() != 1 ||
        fromLdtk[0].spawns[0].script != "Dummy") {
        reason = "LDtk Entry·Dummy 엔티티와 방 텍스트 E·d 가 같은 방이 아니다: " + err;
        return false;
    }
    LdtkLevel two = level;
    two.entities.push_back(LdtkEntityAt("Entry", 12, 8, 0.5f, 1.0f));
    fromLdtk.clear();
    if (loomzero::AppendLdtkRooms("test.ldtk", LdtkProjectJson({two}), fromLdtk, err) || err.find("Entry 엔티티는 한 개까지") == std::string::npos) {
        reason = "Entry 엔티티 둘을 받아들였거나 오류가 다르다: " + err;
        return false;
    }
    return true;
}

bool RunPracticeRoomProjectTest(std::string& reason) {
    loomzero::World world;
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) ||
        !world.LoadRoomDirectory(fs::path(LOOM_LOOMZERO_DIR) / "Rooms", err) || !world.LoadSprites(LoomZeroAssets(), err)) {
        reason = err;
        return false;
    }
    const int index = world.FindRoomIndex("Practice");
    if (index < 0) {
        reason = "Practice 방이 없다";
        return false;
    }
    const loomzero::Room& room = world.Rooms()[static_cast<size_t>(index)];
    if (!room.doors.empty() || room.hasStart || room.entryTx < 0 || room.bossSpawn >= 0 || index == world.CurrentRoomIndex()) {
        reason = "Practice 방은 문·시작점·보스 없이 Entry 만 가진 별도 방이어야 한다";
        return false;
    }
    for (const loomzero::Room& other : world.Rooms()) {
        for (const loomzero::Door& door : other.doors) {
            if (door.target == "Practice") {
                reason = "다른 방의 문이 Practice 로 이어진다";
                return false;
            }
        }
    }
    // 바닥 줄은 모두 고체이고 가시가 없다
    for (int tx = 0; tx < room.width; ++tx) {
        if (room.tiles[static_cast<size_t>((room.height - 1) * room.width + tx)] != loomzero::Tile::Solid) {
            reason = "Practice 바닥 줄에 고체가 아닌 칸이 있다: " + std::to_string(tx);
            return false;
        }
    }
    if (std::any_of(room.tiles.begin(), room.tiles.end(), [](loomzero::Tile t) { return t == loomzero::Tile::Spike; })) {
        reason = "Practice 방에 가시가 있다";
        return false;
    }
    int dummies = 0;
    for (const loomzero::SpawnPoint& spawn : room.spawns) {
        dummies += spawn.script == "Dummy" ? 1 : 0;
    }
    if (dummies != 1 || room.torches.empty()) {
        reason = "Practice 방에 Dummy 가 하나, 횃불이 하나 이상 있어야 한다";
        return false;
    }
    // 워프하면 진입점 위에 서고, 표적 쪽으로 가면 표적이 나온다
    world.WarpToRoom(index);
    if (world.CurrentRoomIndex() != index || !StepUntilGrounded(world, Hold(0)) ||
        std::fabs(world.PlayerState().body.x - framework::TileCenter(room.entryTx, kTileSize)) > kEps) {
        reason = "Practice 로 워프해 진입점에 서지 않았다";
        return false;
    }
    for (const loomzero::SpawnPoint& spawn : room.spawns) {
        if (spawn.script == "Dummy") {
            world.TeleportPlayer(framework::TileCenter(spawn.tx, kTileSize) - 3.0f * kTileSize, world.PlayerState().body.y);
        }
    }
    for (int t = 0; t < 5; ++t) {
        world.Step(Hold(0));
    }
    bool found = false;
    for (const loomzero::Mob& mob : world.Mobs()) {
        found = found || world.MobScript(mob) == "Dummy";
    }
    if (!found) {
        reason = "Practice 의 Dummy 가 나오지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 원의 각도 차이를 (-pi, pi] 로 줄인다
float WrapAngle(float angle) { return std::remainder(angle, 2.0f * std::numbers::pi_v<float>); }

bool RunDummyFireModesTest(std::string& reason) {
    constexpr int kInterval = 12;
    constexpr int kObserve = kInterval * 3 + kInterval / 2 + 1;
    for (const DummyFire mode : {DummyFire::None, DummyFire::Straight, DummyFire::Aimed, DummyFire::Spread}) {
        loomzero::World world;
        if (!MakeDummyWorld(world, mode, kInterval, reason)) {
            return false;
        }
        std::vector<FireEvent> events;
        CollectFires(world, kObserve, events);
        if (LiveMobs(world) != 1) {
            reason = "검사 배치가 틀렸다: 표적이 하나 나오지 않았다";
            return false;
        }
        const loomzero::Mob& dummy = *world.Mobs().begin();
        if (dummy.hp != world.Practice().dummyHp || dummy.maxHp != world.Practice().dummyHp) {
            reason = "표적 체력이 연습 설정과 다르다";
            return false;
        }
        const size_t expectEvents = mode == DummyFire::None ? 0 : 3;
        if (events.size() != expectEvents) {
            reason = std::string(loomzero::DummyFireName(mode)) + ": 쏜 횟수가 " + std::to_string(events.size()) + " 로 기대 " +
                     std::to_string(expectEvents) + " 와 다르다";
            return false;
        }
        const float speed = world.Practice().dummyShotSpeed;
        const loomzero::Body& player = world.PlayerState().body;
        const float toX = player.x - dummy.body.x;
        const float toY = player.y - dummy.body.y;
        for (const FireEvent& event : events) {
            const size_t expectShots = mode == DummyFire::Spread ? static_cast<size_t>(world.Practice().dummySpreadCount) : 1;
            if (event.shots.size() != expectShots) {
                reason = "한 번에 나간 탄 수가 다르다";
                return false;
            }
            for (const loomzero::EnemyShot& shot : event.shots) {
                if (std::fabs(std::hypot(shot.vx, shot.vy) - speed) > 0.01f || shot.damage != world.Practice().dummyShotDamage) {
                    reason = "탄의 속력이나 피해가 설정과 다르다";
                    return false;
                }
            }
            if (mode == DummyFire::Straight) {
                const loomzero::EnemyShot& shot = event.shots[0];
                if (std::fabs(shot.vy) > kEps || shot.vx * static_cast<float>(dummy.body.facing) <= 0.0f || toX * shot.vx <= 0.0f) {
                    reason = "곧은 탄이 수평으로 바라보는 쪽(플레이어 쪽)으로 나가지 않았다";
                    return false;
                }
            } else if (mode == DummyFire::Aimed) {
                const loomzero::EnemyShot& shot = event.shots[0];
                const float cross = shot.vx * toY - shot.vy * toX;
                if (std::fabs(cross) > 0.001f * speed * std::hypot(toX, toY) || shot.vx * toX + shot.vy * toY <= 0.0f) {
                    reason = "조준 탄이 플레이어 쪽으로 나가지 않았다";
                    return false;
                }
            } else if (mode == DummyFire::Spread) {
                // 탄은 플레이어 쪽을 가운데로 spreadDeg 간격이다
                const float step = world.Practice().dummySpreadDeg * std::numbers::pi_v<float> / 180.0f;
                const float aimed = std::atan2(toY, toX);
                const float mid = static_cast<float>(event.shots.size() - 1) * 0.5f;
                for (size_t i = 0; i < event.shots.size(); ++i) {
                    const float angle = std::atan2(event.shots[i].vy, event.shots[i].vx);
                    if (std::fabs(WrapAngle(angle - aimed) - step * (static_cast<float>(i) - mid)) > 0.001f) {
                        reason = "부채꼴 탄의 각도가 플레이어 쪽을 가운데로 한 설정 간격과 다르다";
                        return false;
                    }
                }
            }
        }
    }
    return true;
}

bool RunDummySettingsLiveTest(std::string& reason) {
    constexpr int kInterval = 12;
    loomzero::World world;
    if (!MakeDummyWorld(world, DummyFire::Straight, kInterval, reason)) {
        return false;
    }
    loomzero::PracticeSettings& s = world.MutablePractice();
    s.dummyContactDamage = 2;
    world.Step(Hold(0));
    const loomzero::Mob& dummy = *world.Mobs().begin();
    if (dummy.contactDamage != 2) {
        reason = "표적 접촉 피해가 연습 설정과 다르다";
        return false;
    }
    // 간격은 다음 주기부터, 쏘는 방식은 다음 발사부터, 접촉 피해는 다음 주기부터 따라간다
    s.dummyFireIntervalTicks = kInterval * 3;
    std::vector<FireEvent> events;
    CollectFires(world, kInterval + 2, events, 2);
    if (events.size() != 1 || events[0].shots.size() != 1) {
        reason = "첫 발사가 처음 간격으로 나가지 않았다";
        return false;
    }
    s.dummyFire = DummyFire::Spread;
    s.dummyContactDamage = 3;
    CollectFires(world, kInterval * 3 + 2, events, kInterval + 4);
    if (events.size() != 2 || events[1].shots.size() != static_cast<size_t>(s.dummySpreadCount) ||
        std::abs((events[1].tick - events[0].tick) - kInterval * 3) > 1) {
        reason = "바꾼 간격·발사 방식이 다음 발사에 반영되지 않았다";
        return false;
    }
    if (dummy.contactDamage != 3) {
        reason = "바꾼 접촉 피해가 다음 주기에 반영되지 않았다";
        return false;
    }
    // 연습 설정은 Reset·다시 시작·스크립트 다시 읽기에도 남는다
    s.godMode = true;
    s.mobsInvincible = true;
    std::string err;
    world.Reset();
    world.WarpTo(0, 3.0f * kTileSize, kFloorTop - kTuning.playerHeight * 0.5f);
    if (!world.ReloadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err)) {
        reason = err;
        return false;
    }
    if (!world.Practice().godMode || !world.Practice().mobsInvincible || world.Practice().dummyFire != DummyFire::Spread ||
        world.Practice().dummyFireIntervalTicks != kInterval * 3) {
        reason = "연습 설정이 Reset·다시 시작·스크립트 다시 읽기에 바뀌었다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 표 순서대로 모든 개발 변수 값을 적은 것. 두 설정이 같은지 비교하는 데 쓴다(Float 표기는 다시 읽어 같은 값이 되는 가장 짧은 꼴이다)
std::vector<std::string> DevVarSnapshot(const loomzero::PracticeSettings& settings) {
    std::vector<std::string> out;
    for (const loomzero::DevVar& var : loomzero::DevVars()) {
        out.push_back(loomzero::FormatDevVar(settings, var));
    }
    return out;
}

// 기본값과 다른, 범위 안의 값 표기. Int·Float 는 표의 끝값 가운데 기본값이 아닌 쪽, Bool 은 반대 값, Enum 은 기본값 다음 멤버다
std::string OtherDevValue(const loomzero::DevVar& var) {
    const loomzero::PracticeSettings defaults;
    switch (var.kind) {
        case loomzero::DevVarKind::Bool:
            return defaults.*var.boolMember ? "false" : "true";
        case loomzero::DevVarKind::Int:
            return std::to_string(static_cast<int>(defaults.*var.intMember == static_cast<int>(var.min) ? var.max : var.min));
        case loomzero::DevVarKind::Float: {
            loomzero::PracticeSettings s;
            s.*var.floatMember = static_cast<float>(static_cast<double>(defaults.*var.floatMember) == var.min ? var.max : var.min);
            return loomzero::FormatDevVar(s, var);
        }
        case loomzero::DevVarKind::Enum:
            return var.enumName((var.getEnum(defaults) + 1) % var.enumCount);
    }
    return {};
}

// 표: 이름이 겹치지 않고 설명·묶음이 있으며 같은 묶음이 이어져 있다. 항목마다 기본값과 다른 값을 넣으면 그 항목만 바뀐다.
// 표 길이가 PracticeSettings 필드 수와 같다는 것은 DevVars.cpp 의 static_assert 가 보므로, 둘을 합치면 모든 필드를 한 번씩 덮는다
bool RunDevVarTableTest(std::string& reason) {
    const auto vars = loomzero::DevVars();
    std::set<std::string> names;
    std::set<std::string> closedGroups;
    std::string group;
    for (const loomzero::DevVar& var : vars) {
        if (!names.insert(var.name).second || var.help == nullptr || *var.help == '\0') {
            reason = std::string("이름이 겹치거나 설명이 없다: ") + var.name;
            return false;
        }
        if (loomzero::FindDevVar(var.name) != &var) {
            reason = std::string("FindDevVar 가 표 항목을 찾지 못한다: ") + var.name;
            return false;
        }
        if (std::string_view(var.group) != loomzero::kDevGroupToggles && std::string_view(var.group) != loomzero::kDevGroupDummy) {
            reason = std::string("모르는 묶음이다: ") + var.name;
            return false;
        }
        if (var.group != group) {
            if (!group.empty()) {
                closedGroups.insert(group);
            }
            if (closedGroups.count(var.group) != 0) {
                reason = std::string("같은 묶음이 이어져 있지 않다: ") + var.group;
                return false;
            }
            group = var.group;
        }
        if ((var.kind == loomzero::DevVarKind::Int || var.kind == loomzero::DevVarKind::Float) && !(var.min < var.max)) {
            reason = std::string("범위가 비었다: ") + var.name;
            return false;
        }
    }
    const loomzero::PracticeSettings defaults;
    const std::vector<std::string> base = DevVarSnapshot(defaults);
    for (size_t i = 0; i < vars.size(); ++i) {
        loomzero::PracticeSettings s;
        std::string err;
        if (!loomzero::SetDevVar(s, vars[i].name, OtherDevValue(vars[i]), err)) {
            reason = err;
            return false;
        }
        const std::vector<std::string> now = DevVarSnapshot(s);
        for (size_t j = 0; j < vars.size(); ++j) {
            if ((now[j] != base[j]) != (i == j)) {
                reason = std::string(vars[i].name) + " 을 바꿨는데 " + vars[j].name + (i == j ? " 이 바뀌지 않았다" : " 도 바뀌었다");
                return false;
            }
        }
    }
    return true;
}

// 이름으로 정하기: 종류마다 받는 표기와 범위 끝값, 거절하는 표기(모르는 이름, 형식 오류, 범위 밖, 모르는 enum 이름)와 거절하면 값이 그대로인지
bool RunDevVarSetTest(std::string& reason) {
    std::string err;
    for (const loomzero::DevVar& var : loomzero::DevVars()) {
        std::vector<std::string> accepted;
        std::vector<std::string> rejected = {"", "x"};
        switch (var.kind) {
            case loomzero::DevVarKind::Bool:
                accepted = {"true", "false", "1", "0"};
                rejected.insert(rejected.end(), {"yes", "2", "True"});
                break;
            case loomzero::DevVarKind::Int:
                accepted = {std::to_string(static_cast<int>(var.min)), std::to_string(static_cast<int>(var.max))};
                rejected.insert(rejected.end(), {std::to_string(static_cast<int>(var.min) - 1), std::to_string(static_cast<int>(var.max) + 1),
                                                 std::to_string(static_cast<int>(var.min)) + ".5", std::to_string(static_cast<int>(var.max)) + "x"});
                break;
            case loomzero::DevVarKind::Float: {
                loomzero::PracticeSettings bound;
                bound.*var.floatMember = static_cast<float>(var.min);
                const std::string minText = loomzero::FormatDevVar(bound, var);
                bound.*var.floatMember = static_cast<float>(var.max);
                const std::string maxText = loomzero::FormatDevVar(bound, var);
                bound.*var.floatMember = static_cast<float>((var.min + var.max) * 0.5);
                accepted = {minText, maxText, loomzero::FormatDevVar(bound, var)};
                bound.*var.floatMember = static_cast<float>(var.max + 1.0);
                const std::string overText = loomzero::FormatDevVar(bound, var);
                bound.*var.floatMember = static_cast<float>(var.min - 1.0);
                const std::string underText = loomzero::FormatDevVar(bound, var);
                rejected.insert(rejected.end(), {overText, underText, maxText + "x", "nan", "inf", "0x1p0", "\v" + minText, "\f" + minText});
                break;
            }
            case loomzero::DevVarKind::Enum:
                for (int i = 0; i < var.enumCount; ++i) {
                    accepted.emplace_back(var.enumName(i));
                }
                rejected.insert(rejected.end(), {std::string(var.enumName(0)) + "x", std::to_string(0)});
                break;
        }
        for (const std::string& value : accepted) {
            loomzero::PracticeSettings s;
            if (!loomzero::SetDevVar(s, var.name, value, err)) {
                reason = std::string(var.name) + " = " + value + " 이 거절됐다: " + err;
                return false;
            }
            // 받은 값을 적은 표기를 다시 넣으면 같은 값이다(Bool 의 1·0 은 true·false 로 적힌다)
            loomzero::PracticeSettings again;
            if (!loomzero::SetDevVar(again, var.name, loomzero::FormatDevVar(s, var), err) || DevVarSnapshot(again) != DevVarSnapshot(s)) {
                reason = std::string(var.name) + " = " + value + " 을 적은 표기를 다시 읽으면 값이 다르다";
                return false;
            }
        }
        for (const std::string& value : rejected) {
            loomzero::PracticeSettings s;
            if (!loomzero::SetDevVar(s, var.name, OtherDevValue(var), err)) {
                reason = err;
                return false;
            }
            const std::vector<std::string> before = DevVarSnapshot(s);
            err.clear();
            if (loomzero::SetDevVar(s, var.name, value, err) || err.empty() || DevVarSnapshot(s) != before) {
                reason = std::string(var.name) + " = '" + value + "' 이 거절되지 않았거나 값을 건드렸다";
                return false;
            }
        }
    }
    // Bool 의 1·0 과 Enum 이름이 실제 값으로 들어간다
    loomzero::PracticeSettings s;
    if (!loomzero::SetDevVar(s, "godMode", "1", err) || !s.godMode || !loomzero::SetDevVar(s, "godMode", "0", err) || s.godMode ||
        !loomzero::SetDevVar(s, "dummyFire", loomzero::DummyFireName(DummyFire::Spread), err) || s.dummyFire != DummyFire::Spread ||
        !loomzero::SetDevVar(s, "dummyShotKind", loomzero::ShotKindName(loomzero::ShotKind::Hard), err) ||
        s.dummyShotKind != loomzero::ShotKind::Hard) {
        reason = "Bool 1·0 이나 Enum 이름이 값으로 들어가지 않았다";
        return false;
    }
    const std::vector<std::string> before = DevVarSnapshot(s);
    if (loomzero::SetDevVar(s, "nope", "1", err) || err.find("nope") == std::string::npos || DevVarSnapshot(s) != before) {
        reason = "모르는 이름이 거절되지 않았거나 값을 건드렸다";
        return false;
    }
    // 한 마디 적용: 이름·값 둘레 공백은 무시하고 = 이 없으면 거절한다
    const loomzero::DevVar& hp = *loomzero::FindDevVar("dummyHp");
    const int hpValue = static_cast<int>(hp.max);
    if (!loomzero::ApplyDevAssignment("  dummyHp =  " + std::to_string(hpValue) + " ", s, err) || s.dummyHp != hpValue ||
        loomzero::ApplyDevAssignment("dummyHp", s, err) || s.dummyHp != hpValue) {
        reason = "ApplyDevAssignment 가 공백·= 규칙을 지키지 않는다";
        return false;
    }
    return true;
}

// 설정 파일: 주석·빈 줄을 건너뛰고, 잘못된 줄은 줄 번호를 붙인 오류로 모으고 나머지 줄은 적용한다. BOM 과 CRLF 줄 끝을 받는다
bool RunDevConfigTest(std::string& reason) {
    const loomzero::DevVar& hp = *loomzero::FindDevVar("dummyHp");
    const loomzero::DevVar& deg = *loomzero::FindDevVar("dummySpreadDeg");
    loomzero::PracticeSettings degValue;
    degValue.*deg.floatMember = static_cast<float>(deg.max);
    const std::string text = "# 개발 변수\n"                                                      // 1
                             "godMode = true   # 무적\n"                                          // 2
                             "\n"                                                                  // 3
                             "dummyFire=" + std::string(loomzero::DummyFireName(DummyFire::Aimed)) + "\n"  // 4
                             "  dummyHp = " + std::to_string(static_cast<int>(hp.min) - 1) + "\n"   // 5 범위 밖
                             "nope = 1\n"                                                          // 6 모르는 이름
                             "dummyShotKind\n"                                                     // 7 = 이 없다
                             "dummySpreadDeg = " + loomzero::FormatDevVar(degValue, deg);           // 8 끝 줄바꿈 없음
    loomzero::PracticeSettings s;
    std::vector<std::string> errors;
    if (loomzero::ApplyDevConfig(text, s, errors) || errors.size() != 3) {
        reason = "잘못된 줄 셋을 오류로 모으지 않았다(" + std::to_string(errors.size()) + "개)";
        return false;
    }
    const char* lines[] = {"5번째 줄: ", "6번째 줄: ", "7번째 줄: "};
    for (size_t i = 0; i < errors.size(); ++i) {
        if (errors[i].rfind(lines[i], 0) != 0) {
            reason = "오류에 줄 번호가 맞게 붙지 않았다: " + errors[i];
            return false;
        }
    }
    const loomzero::PracticeSettings defaults;
    if (!s.godMode || s.dummyFire != DummyFire::Aimed || s.dummyHp != defaults.dummyHp ||
        s.dummySpreadDeg != degValue.dummySpreadDeg || s.mobsInvincible != defaults.mobsInvincible) {
        reason = "잘못된 줄을 빼고 나머지 줄이 적용되지 않았다";
        return false;
    }
    // 오류 목록은 덧붙인다. BOM·CRLF·주석만 있는 파일은 오류가 없다
    loomzero::PracticeSettings t;
    if (!loomzero::ApplyDevConfig("\xEF\xBB\xBFgodMode = 1\r\nmobsInvincible = true\r\n\r\n# 끝\r\n", t, errors) || errors.size() != 3 ||
        !t.godMode || !t.mobsInvincible) {
        reason = "BOM·CRLF 파일을 오류 없이 적용하지 않았거나 오류 목록을 비웠다";
        return false;
    }
    loomzero::PracticeSettings u;
    if (!loomzero::ApplyDevConfig("", u, errors) || !loomzero::ApplyDevConfig("# only\n\n", u, errors) || DevVarSnapshot(u) != DevVarSnapshot(defaults)) {
        reason = "빈 파일이나 주석만 있는 파일이 값을 바꿨다";
        return false;
    }
    return true;
}

// 개발 전용 방: LDtk 레벨 필드 Dev 가 참인 레벨은 넣을 때만 방이 된다. 실제 방 묶음에서 Practice·Outdoor·Arena 가 그렇고, 건너뛰어도 나머지 방과 문 연결은 그대로다
bool RunDevRoomsTest(std::string& reason) {
    std::string err;
    // 만든 프로젝트: Dev 참인 레벨만 건너뛰고, Bool 이 아닌 Dev 는 실패한다
    LdtkLevel normal = LdtkLevelFromText("A", kFlatRoom);
    LdtkLevel dev = LdtkLevelFromText("B", kFlatRoom);
    dev.fields.push_back("{\"__identifier\":\"Dev\",\"__type\":\"Bool\",\"__value\":true}");
    LdtkLevel notDev = LdtkLevelFromText("C", kFlatRoom);
    notDev.fields.push_back("{\"__identifier\":\"Dev\",\"__type\":\"Bool\",\"__value\":false}");
    std::vector<loomzero::Room> all;
    std::vector<loomzero::Room> shipped;
    if (!loomzero::AppendLdtkRooms("test.ldtk", LdtkProjectJson({normal, dev, notDev}), all, err, true) ||
        !loomzero::AppendLdtkRooms("test.ldtk", LdtkProjectJson({normal, dev, notDev}), shipped, err, false)) {
        reason = err;
        return false;
    }
    if (all.size() != 3 || shipped.size() != 2 || shipped[0].name != "A" || shipped[1].name != "C") {
        reason = "Dev 레벨만 건너뛰지 않았다";
        return false;
    }
    LdtkLevel bad = LdtkLevelFromText("D", kFlatRoom);
    bad.fields.push_back(LdtkStringField("Dev", "String", "true"));
    std::vector<loomzero::Room> rooms;
    if (loomzero::AppendLdtkRooms("test.ldtk", LdtkProjectJson({bad}), rooms, err) || err.find("Dev") == std::string::npos || !rooms.empty()) {
        reason = "Bool 이 아닌 Dev 필드가 실패하지 않았다";
        return false;
    }

    // 실제 방 묶음. Dev 레벨 이름은 프로젝트 파일에서 읽는다
    std::ifstream file(fs::path(LOOM_LOOMZERO_DIR) / "Rooms" / "LoomZero.ldtk", std::ios::binary);
    const std::string json{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    framework::ldtk::Project project;
    if (!framework::ldtk::ParseProject(json, project, err)) {
        reason = err;
        return false;
    }
    std::set<std::string> devNames;
    for (const framework::ldtk::Level& level : project.levels) {
        const framework::ldtk::Field* field = framework::ldtk::FindField(level.fields, loomzero::kLdtkDevField);
        if (field != nullptr && field->value.AsBool()) {
            devNames.insert(level.identifier);
        }
    }
    if (devNames != std::set<std::string>{"Practice", "Outdoor", "Arena", "Lift"}) {
        reason = "LoomZero.ldtk 의 Dev 레벨이 Practice·Outdoor·Arena·Lift 가 아니다";
        return false;
    }
    loomzero::World withDev;
    loomzero::World withoutDev;
    withoutDev.SetIncludeDevRooms(false);
    for (loomzero::World* world : {&withDev, &withoutDev}) {
        if (!world->LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) ||
            !world->LoadRoomDirectory(fs::path(LOOM_LOOMZERO_DIR) / "Rooms", err)) {
            reason = err;
            return false;
        }
    }
    for (const std::string& name : devNames) {
        if (withDev.FindRoomIndex(name) < 0 || withoutDev.FindRoomIndex(name) >= 0) {
            reason = name + " 이 넣을 때 있고 건너뛸 때 없어야 한다";
            return false;
        }
    }
    // 건너뛴 묶음은 넣은 묶음에서 Dev 방만 뺀 것과 순서·내용이 같고, 문은 같은 이름의 방을 가리킨다
    std::vector<loomzero::Room> expected;
    for (const loomzero::Room& room : withDev.Rooms()) {
        if (devNames.count(room.name) == 0) {
            expected.push_back(room);
        }
    }
    const std::vector<loomzero::Room>& got = withoutDev.Rooms();
    if (got.size() != expected.size() || withoutDev.CurrentRoom().name != withDev.CurrentRoom().name) {
        reason = "건너뛴 묶음의 방 수나 시작 방이 다르다";
        return false;
    }
    for (size_t i = 0; i < got.size(); ++i) {
        loomzero::Room a = got[i];
        loomzero::Room b = expected[i];
        for (loomzero::Door& door : a.doors) {
            if (door.targetRoom < 0 || got[static_cast<size_t>(door.targetRoom)].name != door.target) {
                reason = a.name + " 의 문이 " + door.target + " 방을 가리키지 않는다";
                return false;
            }
            door.targetRoom = -1;
        }
        for (loomzero::Door& door : b.doors) {
            door.targetRoom = -1;
        }
        if (!(a == b)) {
            reason = a.name + " 방이 건너뛸 때와 넣을 때 다르다";
            return false;
        }
    }
    return NoRuntimeErrors(withoutDev.RuntimeErrors(), reason);
}

}  // namespace

void RunLoomZeroPracticeTests(int& passed, int& failed) {
    RunTest("LoomZero/tuning_storage", RunTuningStorageTest, passed, failed);
    RunTest("LoomZero/ability_defaults", RunAbilityDefaultsTest, passed, failed);
    RunTest("LoomZero/ability_dash", RunAbilityDashTest, passed, failed);
    RunTest("LoomZero/ability_wall_jump", RunAbilityWallJumpTest, passed, failed);
    RunTest("LoomZero/ability_shot", RunAbilityShotTest, passed, failed);
    RunTest("LoomZero/ability_saber", RunAbilitySaberTest, passed, failed);
    RunTest("LoomZero/god_mode", RunGodModeTest, passed, failed);
    RunTest("LoomZero/mobs_invincible", RunMobsInvincibleTest, passed, failed);
    RunTest("LoomZero/kill_mob_at", RunKillMobAtTest, passed, failed);
    RunTest("LoomZero/damage_log", RunDamageLogTest, passed, failed);
    RunTest("LoomZero/spawn_debug_mob", RunSpawnDebugMobTest, passed, failed);
    RunTest("LoomZero/mob_control", RunMobControlTest, passed, failed);
    RunTest("LoomZero/kill_boss", RunKillBossTest, passed, failed);
    RunTest("LoomZero/player_hp_respawn_here", RunPlayerHpAndRespawnHereTest, passed, failed);
    RunTest("LoomZero/warp_to_room", RunWarpToRoomTest, passed, failed);
    RunTest("LoomZero/entry_parse", RunEntryParseTest, passed, failed);
    RunTest("LoomZero/practice_room_project", RunPracticeRoomProjectTest, passed, failed);
    RunTest("LoomZero/dummy_fire_modes", RunDummyFireModesTest, passed, failed);
    RunTest("LoomZero/dummy_settings_live", RunDummySettingsLiveTest, passed, failed);
    RunTest("LoomZero/dev_var_table", RunDevVarTableTest, passed, failed);
    RunTest("LoomZero/dev_var_set", RunDevVarSetTest, passed, failed);
    RunTest("LoomZero/dev_config", RunDevConfigTest, passed, failed);
    RunTest("LoomZero/dev_rooms", RunDevRoomsTest, passed, failed);
}
