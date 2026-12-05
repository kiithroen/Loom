// 타격감·조작감(Game Feel) 헤드리스 테스트. 시간은 틱으로 재고, 튜닝 값은 combat.json·World.h 에서 읽는다
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>

#include "World.h"

namespace {

bool LoadGameWorld(game::World& world, std::string& reason) {
    std::string err;
    const std::filesystem::path dir(LOOM_TOPVIEW_DIR);
    if (!world.LoadRooms(dir / "Rooms", err) || !world.LoadData(dir / "Data", err) ||
        !world.LoadScripts(dir / "Scripts", err)) {
        reason = "게임 리소스 로드 실패: " + err;
        return false;
    }
    world.NewRun(1);
    return true;
}

bool HasParticle(const game::World& world, game::ParticleKind kind) {
    for (const game::Particle& p : world.Particles()) {
        if (p.life > 0 && p.kind == kind) {
            return true;
        }
    }
    return false;
}

// 명중 불꽃·약한 흔들림, 히트스톱 중 파티클 정지, 수명 만료, 패링 십자 섬광·강한 흔들림
bool TestFeelEffects(std::string& reason) {
    game::World world;
    if (!LoadGameWorld(world, reason)) {
        return false;
    }
    world.SetPlayerHp(world.PlayerState().maxHp - 1);  // 검기를 빼고 근접 판정만 본다
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(10.0f, 5.0f);
    const int idx = world.SpawnEnemy({"Enemy", 11.1f, 5.0f, 3});
    world.Step({0.0f, 0.0f, true});
    if (world.EnemyState(static_cast<size_t>(idx)).hp >= 3) {
        reason = "근접 베기가 정면 적을 맞히지 못했다";
        return false;
    }
    if (world.Shake().ticks != game::kShakeLightTicks || world.Shake().magnitude != game::kShakeLightPx) {
        reason = "평타 명중에 약한 화면 흔들림이 걸리지 않았다";
        return false;
    }
    auto [ox, oy] = world.ShakeOffset();
    if (ox == 0.0f && oy == 0.0f) {
        reason = "흔들림 오프셋이 0 이다";
        return false;
    }
    if (world.LiveParticleCount() < 5 || !HasParticle(world, game::ParticleKind::Spark)) {
        reason = "평타 명중 불꽃 파티클이 생기지 않았다";
        return false;
    }

    // 히트스톱 동안 파티클은 멈추고 흔들림은 줄어든다
    float firstX = 0.0f;
    for (const game::Particle& p : world.Particles()) {
        if (p.life > 0) {
            firstX = p.x;
            break;
        }
    }
    if (world.HitstopTicks() <= 0) {
        reason = "근접 명중 뒤 히트스톱이 없다";
        return false;
    }
    world.Step({});
    float frozenX = 0.0f;
    for (const game::Particle& p : world.Particles()) {
        if (p.life > 0) {
            frozenX = p.x;
            break;
        }
    }
    if (frozenX != firstX || world.Shake().ticks != game::kShakeLightTicks - 1) {
        reason = "히트스톱 중 파티클이 움직였거나 흔들림이 줄지 않았다";
        return false;
    }

    world.SetGodMode(true);
    for (int i = 0; i < game::kTickRate; ++i) {
        world.Step({});
    }
    auto [ex, ey] = world.ShakeOffset();
    if (world.LiveParticleCount() != 0 || world.Shake().ticks != 0 || ex != 0.0f || ey != 0.0f) {
        reason = "파티클·흔들림이 수명이 다한 뒤에도 남아 있다";
        return false;
    }
    world.SetGodMode(false);

    // 화살 패링: 금색 십자 섬광 + 강한 흔들림
    world.Reset();
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(10.0f, 5.0f);
    game::ProjectileSpawnDesc arrow;
    arrow.faction = game::ProjectileFaction::Enemy;
    arrow.kind = game::ProjectileKind::Arrow;
    arrow.x = 11.2f;
    arrow.y = 5.0f;
    arrow.dirX = -1.0f;
    arrow.dirY = 0.0f;
    world.SpawnProjectile(arrow);
    game::Input guardInput{};
    guardInput.guard = true;
    guardInput.guardPressed = true;
    bool parried = false;
    for (int i = 0; i < world.Combat().baseParryWindowTicks && !parried; ++i) {
        world.Step(guardInput);
        guardInput.guardPressed = false;
        parried = !world.Projectiles().empty() && world.Projectiles()[0].reflected;
    }
    if (!parried) {
        reason = "패링 창 안에 화살이 반사되지 않았다";
        return false;
    }
    if (world.Shake().magnitude != game::kShakeHeavyPx || !HasParticle(world, game::ParticleKind::ParryCross) ||
        !HasParticle(world, game::ParticleKind::GoldSpark)) {
        reason = "패링에 십자 섬광·금색 불꽃·강한 흔들림이 걸리지 않았다";
        return false;
    }
    return true;
}

int CountSfx(const game::World& world, game::SfxId id) {
    int n = 0;
    for (game::SfxId s : world.PendingSfxEvents()) {
        n += s == id ? 1 : 0;
    }
    return n;
}

// 근접 스윕: 연 틱에 맞히고, 스윙 도중 상자에 들어온 적도 맞히며, 같은 스윙에는 두 번 맞히지 않고, 창이 끝나면 맞히지 않는다.
// 칼끝이 벽에 닿으면 스윙마다 한 번만 튕긴다
bool TestFeelSweep(std::string& reason) {
    game::World world;
    std::string err;
    if (!world.LoadScripts(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Scripts", err)) {
        reason = "스크립트 로드 실패: " + err;
        return false;
    }
    world.NewRun(1);
    world.SetGodMode(true);  // 적 반격으로 플레이어가 밀려 상자가 움직이지 않게 한다
    world.SetPlayerHp(world.PlayerState().maxHp - 1);  // 검기를 빼고 근접 판정만 본다
    const int damage = world.PlayerState().damage;
    const int hp = 6;
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(10.0f, 5.0f);

    const int front = world.SpawnEnemy({"Enemy", 11.1f, 5.0f, hp});
    world.Step({0.0f, 0.0f, true});
    if (world.EnemyState(static_cast<size_t>(front)).hp != hp - damage) {
        reason = "정면 적이 스윙 첫 틱에 맞지 않았다";
        return false;
    }
    if (world.PlayerState().sweep.ticks != world.Combat().attackSweepTicks - 1) {
        reason = "스윕 판정 창이 데이터 길이로 열리지 않았다";
        return false;
    }

    // 히트스톱 동안 상자 안에 새 적을 넣으면 스윕이 이어질 때 맞는다
    const int late = world.SpawnEnemy({"Enemy", 10.9f, 5.75f, hp});
    const int windowBudget = world.Combat().attackSweepTicks * (world.Combat().swordHitstopTicks + 1) + 2;
    for (int i = 0; i < windowBudget; ++i) {
        world.Step({});
    }
    if (world.EnemyState(static_cast<size_t>(late)).hp != hp - damage) {
        reason = "스윙 도중 판정 상자에 들어온 적이 정확히 한 번 맞지 않았다";
        return false;
    }
    if (world.EnemyState(static_cast<size_t>(front)).hp != hp - damage) {
        reason = "같은 스윙에 정면 적이 두 번 맞았다";
        return false;
    }
    if (world.PlayerState().sweep.ticks != 0) {
        reason = "스윕 판정 창이 끝나지 않았다";
        return false;
    }

    // 창이 끝난 뒤 상자 자리에 들어온 적은 맞지 않는다
    const float px = world.PlayerState().x;
    const float py = world.PlayerState().y;
    const int after = world.SpawnEnemy({"Enemy", px + 1.0f, py, hp});
    world.Step({});
    world.Step({});
    if (world.EnemyState(static_cast<size_t>(after)).hp != hp) {
        reason = "스윕 창이 끝난 뒤에도 근접 판정이 남았다";
        return false;
    }

    // 칼끝이 동쪽 외벽(문이 없는 줄)에 닿으면 스윙 동안 한 번만 튕긴다
    world.Reset();
    world.SetGodMode(true);
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(17.6f, 2.5f);
    world.ConsumeSfxEvents();
    world.Step({0.0f, 0.0f, true});
    if (CountSfx(world, game::SfxId::Clank) != 1 || !HasParticle(world, game::ParticleKind::Spark)) {
        reason = "칼끝이 벽에 닿은 첫 틱에 칼 튕김 소리·불꽃이 나지 않았다";
        return false;
    }
    for (int i = 0; i < world.Combat().attackSweepTicks + 2; ++i) {
        world.Step({});
    }
    if (CountSfx(world, game::SfxId::Clank) != 1) {
        reason = "한 스윙에서 칼 튕김이 두 번 이상 났다";
        return false;
    }

    // 트인 곳에서 휘두르면 튕기지 않는다
    world.Reset();
    world.SetGodMode(true);
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(10.0f, 5.0f);
    world.ConsumeSfxEvents();
    world.Step({0.0f, 0.0f, true});
    for (int i = 0; i < world.Combat().attackSweepTicks + 2; ++i) {
        world.Step({});
    }
    if (CountSfx(world, game::SfxId::Clank) != 0) {
        reason = "트인 곳에서 휘둘렀는데 칼 튕김이 났다";
        return false;
    }
    return true;
}

// A 홀드 차지와 회전 베기: 휘두른 뒤 누르고 있으면 차지(바라보기 고정·느린 이동), 다 차면 알림, 떼면 사방 회전 베기.
// 덜 찬 채로 떼거나 짧게 누르면 회전 베기가 나가지 않는다
bool TestFeelChargeSpin(std::string& reason) {
    game::World world;
    std::string err;
    if (!world.LoadScripts(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Scripts", err)) {
        reason = "스크립트 로드 실패: " + err;
        return false;
    }
    world.NewRun(1);
    world.SetGodMode(true);
    const game::CombatConfig& c = world.Combat();
    const int visualTicks = c.attackVisualTicks;

    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(10.0f, 5.0f);
    game::Input press{};
    press.attack = true;
    press.attackHeld = true;
    world.Step(press);
    game::Input hold{};
    hold.attackHeld = true;
    for (int i = 0; i < visualTicks + 1; ++i) {
        world.Step(hold);
    }
    if (world.PlayerStateName() != "Charge" || !world.PlayerState().charge.active) {
        reason = "휘두른 뒤 A 를 누르고 있었는데 차지로 가지 않았다: " + std::string(world.PlayerStateName());
        return false;
    }

    // 게걸음: 반대쪽으로 움직여도 바라보기는 그대로이고 이동은 차지 배율만큼 느리다
    hold.moveX = -1.0f;
    const float beforeX = world.PlayerState().x;
    world.Step(hold);
    const float moved = beforeX - world.PlayerState().x;
    const float expected = c.playerSpeed * c.chargeMoveSpeedScale / static_cast<float>(game::kTickRate);
    if (world.PlayerState().facing != game::Direction::East || std::abs(moved - expected) > 1e-3f) {
        reason = "차지 중 게걸음(바라보기 고정·감속 이동)이 맞지 않다";
        return false;
    }
    hold.moveX = 0.0f;

    world.ConsumeSfxEvents();
    for (int i = 0; i < c.chargeTicks && !world.PlayerState().charge.ready; ++i) {
        world.Step(hold);
    }
    if (!world.PlayerState().charge.ready || CountSfx(world, game::SfxId::ChargeReady) != 1) {
        reason = "차지 시간이 지났는데 차지 완료(알림음)가 되지 않았다";
        return false;
    }

    // 떼는 틱에 사방 회전 베기: 뒤쪽 반경 안 적은 맞고 반경 밖 적은 맞지 않는다
    const float px = world.PlayerState().x;
    const float py = world.PlayerState().y;
    const int hp = 10;
    const int behind = world.SpawnEnemy({"Enemy", px - (c.spinRadius - 0.2f), py, hp});
    const int far = world.SpawnEnemy({"Enemy", px + c.spinRadius + 1.0f, py, hp});
    world.ConsumeSfxEvents();
    world.Step({});
    if (world.PlayerStateName() != "SpinAttack" || !world.PlayerState().sweep.radial) {
        reason = "차지 완료 뒤 A 를 뗐는데 회전 베기로 가지 않았다";
        return false;
    }
    const int spinDamage = world.PlayerState().damage * c.spinDamageScale;
    if (world.EnemyState(static_cast<size_t>(behind)).hp != hp - spinDamage) {
        reason = "회전 베기가 뒤쪽 반경 안 적에게 배율 피해를 주지 않았다";
        return false;
    }
    if (world.EnemyState(static_cast<size_t>(far)).hp != hp) {
        reason = "회전 베기가 반경 밖 적을 맞혔다";
        return false;
    }
    if (CountSfx(world, game::SfxId::SpinSlash) != 1 || world.Shake().magnitude != game::kShakeHeavyPx) {
        reason = "회전 베기 효과음·강한 흔들림이 없다";
        return false;
    }
    const int spinBudget = c.spinTicks * (c.swordHitstopTicks + 1) + 2;
    for (int i = 0; i < spinBudget && world.PlayerStateName() == "SpinAttack"; ++i) {
        world.Step({});
    }
    if (world.PlayerStateName() != "Idle" || world.EnemyState(static_cast<size_t>(behind)).hp != hp - spinDamage) {
        reason = "회전 베기가 끝나고 Idle 로 돌아가지 않았거나 같은 적을 두 번 맞혔다";
        return false;
    }

    // 덜 찬 채로 떼면 회전 베기 없이 끝난다
    world.Reset();
    world.SetGodMode(true);
    world.Step(press);
    for (int i = 0; i < visualTicks + 2; ++i) {
        world.Step(hold);
    }
    world.ConsumeSfxEvents();
    world.Step({});
    if (world.PlayerStateName() == "SpinAttack" || CountSfx(world, game::SfxId::SpinSlash) != 0) {
        reason = "차지가 덜 찼는데 회전 베기가 나갔다";
        return false;
    }

    // 짧게 누르면 차지로 가지 않는다
    world.Reset();
    world.SetGodMode(true);
    world.Step({0.0f, 0.0f, true});
    for (int i = 0; i < visualTicks + 2; ++i) {
        world.Step({});
    }
    if (world.PlayerStateName() == "Charge" || world.PlayerState().charge.active) {
        reason = "짧게 눌렀는데 차지로 갔다";
        return false;
    }
    return true;
}

// 코너 슬라이딩: 기둥 모서리에 살짝 걸리면 열린 쪽으로 비켜 지나가고, 평평한 벽에는 옆으로 흐르지 않으며,
// kCornerNudgeMax 보다 깊이 걸리면 비키지 않는다. 기본 시작 방의 (4,2) 기둥을 쓴다
bool TestFeelCornerNudge(std::string& reason) {
    game::World world;
    std::string err;
    if (!world.LoadScripts(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Scripts", err)) {
        reason = "스크립트 로드 실패: " + err;
        return false;
    }
    world.NewRun(1);
    world.SetGodMode(true);
    if (!world.IsWall(4, 2) || world.IsWall(4, 1)) {
        reason = "기본 시작 방 (4,2) 기둥 배치가 테스트 가정과 다르다";
        return false;
    }
    const float r = world.PlayerState().radius;
    const float pillarTop = 2.0f;
    const int walkTicks = game::kTickRate;

    // 기둥 위 모서리에 걸림 깊이가 한도보다 얕게 걸치도록 서서 동쪽으로 걷는다
    const float shallowY = pillarTop - r + game::kCornerNudgeMax * 0.6f;
    world.SetPlayerPosition(3.0f, shallowY);
    for (int i = 0; i < walkTicks; ++i) {
        world.Step({1.0f, 0.0f});
    }
    if (world.PlayerState().x < 5.0f + r) {
        reason = "기둥 모서리에 살짝 걸렸는데 비켜 지나가지 못했다";
        return false;
    }

    // 한도보다 깊게 걸치면 비키지 않고 기둥 앞에서 멈춘다
    world.Reset();
    world.SetGodMode(true);
    const float deepY = pillarTop - r + game::kCornerNudgeMax + 0.15f;
    world.SetPlayerPosition(3.0f, deepY);
    for (int i = 0; i < walkTicks; ++i) {
        world.Step({1.0f, 0.0f});
    }
    if (world.PlayerState().x > 4.0f || std::abs(world.PlayerState().y - deepY) > 1e-3f) {
        reason = "한도보다 깊게 걸렸는데 기둥을 비켜 갔다";
        return false;
    }

    // 문이 없는 줄의 동쪽 외벽에 부딪히면 옆으로 흐르지 않는다
    world.Reset();
    world.SetGodMode(true);
    world.SetPlayerPosition(17.5f, 2.5f);
    for (int i = 0; i < walkTicks; ++i) {
        world.Step({1.0f, 0.0f});
    }
    if (std::abs(world.PlayerState().y - 2.5f) > 1e-3f) {
        reason = "평평한 벽에 부딪혔는데 옆으로 미끄러졌다";
        return false;
    }
    return true;
}

// 적 예고 진행 틱이 스크립트가 알린 예고 길이까지 한 틱씩 차고, 이어지는 MeleeAttack 이
// 런지·베기 호용 방향(플레이어 쪽 단위 벡터)·사거리·패링 가능 여부를 남긴다
bool TestFeelTelegraph(std::string& reason) {
    game::World world;
    if (!LoadGameWorld(world, reason)) {
        return false;
    }
    world.SetGodMode(true);
    world.Step({-1.0f, 0.0f});
    world.SetPlayerPosition(9.0f, 5.0f);
    const int idx = world.SpawnEnemyById("SkeletonKnight", 10.4f, 5.0f);
    if (idx < 0) {
        reason = "해골 기사를 소환하지 못했다";
        return false;
    }
    auto enemy = [&]() -> const game::Enemy& { return world.EnemyState(static_cast<size_t>(idx)); };
    for (int i = 0; i < 10 * game::kTickRate && enemy().telegraph == game::TelegraphKind::None; ++i) {
        world.Step({});
    }
    if (enemy().telegraph == game::TelegraphKind::None) {
        reason = "해골 기사가 공격 예고를 켜지 않았다";
        return false;
    }
    const bool unparryable = enemy().telegraph == game::TelegraphKind::Unparryable;
    const int total = enemy().telegraphTotalTicks;
    if (total <= 0) {
        reason = "스크립트가 예고 길이를 알리지 않았다";
        return false;
    }
    if (enemy().telegraphTicks != 0) {
        reason = "예고를 켠 틱의 진행 틱이 0 이 아니다";
        return false;
    }
    int elapsed = 0;
    while (enemy().telegraph != game::TelegraphKind::None && elapsed <= total) {
        world.Step({});
        elapsed++;
        if (enemy().telegraph != game::TelegraphKind::None && enemy().telegraphTicks != elapsed) {
            reason = "예고 진행 틱이 한 틱에 하나씩 늘지 않았다";
            return false;
        }
    }
    if (elapsed != total) {
        reason = "예고가 알린 길이(" + std::to_string(total) + ")가 아니라 " + std::to_string(elapsed) + " 틱 만에 끝났다";
        return false;
    }
    const game::Enemy& e = enemy();
    if (e.attackFlashTicks != game::kEnemyAttackFlashTicks) {
        reason = "예고가 끝난 틱에 MeleeAttack 이 나가지 않았다";
        return false;
    }
    const float dirLen = std::sqrt(e.strike.dirX * e.strike.dirX + e.strike.dirY * e.strike.dirY);
    if (std::abs(dirLen - 1.0f) > 1e-3f || e.strike.dirX > -0.9f) {
        reason = "공격 방향이 서쪽의 플레이어를 가리키는 단위 벡터가 아니다";
        return false;
    }
    if (e.strike.range <= 0.0f || e.strike.unparryable != unparryable) {
        reason = "공격 사거리·패링 가능 여부가 기록되지 않았다";
        return false;
    }
    return true;
}

struct FeelTest {
    const char* name;
    bool (*fn)(std::string&);
};

const FeelTest kFeelTests[] = {
    {"Game/feel_effects", TestFeelEffects},
    {"Game/feel_sweep", TestFeelSweep},
    {"Game/feel_charge_spin", TestFeelChargeSpin},
    {"Game/feel_corner_nudge", TestFeelCornerNudge},
    {"Game/feel_telegraph", TestFeelTelegraph},
};

}  // namespace

void RunGameFeelTests(int& passed, int& failed) {
    for (const FeelTest& t : kFeelTests) {
        std::string reason;
        if (t.fn(reason)) {
            std::printf("PASS   %s\n", t.name);
            passed++;
        } else {
            std::printf("FAIL   %s (%s)\n", t.name, reason.c_str());
            failed++;
        }
    }
}
