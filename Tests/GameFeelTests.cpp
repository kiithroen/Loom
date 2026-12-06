// 타격감·조작감(Game Feel) 헤드리스 테스트. 시간은 틱으로 재고, 튜닝 값은 combat.json·World.h 에서 읽는다
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <format>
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
    world.SetPlayerPosition(160.0f, 80.0f);
    const int idx = world.SpawnEnemy({"Enemy", 177.6f, 80.0f, 3});
    world.Step({0.0f, 0.0f, true});
    if (world.EnemyState(static_cast<size_t>(idx)).hp >= 3) {
        reason = "근접 베기가 정면 적을 맞히지 못했다";
        return false;
    }
    if (world.Shake().ticks != game::kShakeLightTicks || world.Shake().magnitude != game::kShakeLightPx) {
        reason = "평타 명중에 약한 화면 흔들림이 걸리지 않았다";
        return false;
    }
    auto [ox, oy] = world.Shake().Offset();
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
    for (int i = 0; i < framework::kTickRate; ++i) {
        world.Step({});
    }
    auto [ex, ey] = world.Shake().Offset();
    if (world.LiveParticleCount() != 0 || world.Shake().ticks != 0 || ex != 0.0f || ey != 0.0f) {
        reason = "파티클·흔들림이 수명이 다한 뒤에도 남아 있다";
        return false;
    }
    world.SetGodMode(false);

    // 화살 패링: 금색 십자 섬광 + 강한 흔들림
    world.Reset();
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(160.0f, 80.0f);
    game::ProjectileSpawnDesc arrow;
    arrow.faction = game::ProjectileFaction::Enemy;
    arrow.kind = game::ProjectileKind::Arrow;
    arrow.x = 179.2f;
    arrow.y = 80.0f;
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
    world.SetPlayerPosition(160.0f, 80.0f);

    const int front = world.SpawnEnemy({"Enemy", 177.6f, 80.0f, hp});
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
    const int late = world.SpawnEnemy({"Enemy", 174.4f, 92.0f, hp});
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
    const int after = world.SpawnEnemy({"Enemy", px + 16.0f, py, hp});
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
    // 칼끝(기본 사거리)이 동쪽 외벽 칸(x 19) 안으로 들어가는 자리
    world.SetPlayerPosition(310.4f - world.PlayerState().attackRange, game::TileCenter(2));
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
    world.SetPlayerPosition(160.0f, 80.0f);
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
    world.SetPlayerPosition(160.0f, 80.0f);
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
    const float expected = c.playerSpeed * c.chargeMoveSpeedScale / static_cast<float>(framework::kTickRate);
    if (world.PlayerState().facing != game::Direction::East || std::abs(moved - expected) > 0.016f) {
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
    const int behind = world.SpawnEnemy({"Enemy", px - (c.spinRadius - 3.2f), py, hp});
    const int far = world.SpawnEnemy({"Enemy", px + c.spinRadius + 16.0f, py, hp});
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
    const float pillarTop = game::TileOrigin(2);
    const int walkTicks = framework::kTickRate;

    // 기둥 위 모서리에 걸림 깊이가 한도보다 얕게 걸치도록 서서 동쪽으로 걷는다
    const float shallowY = pillarTop - r + game::kCornerNudgeMax * 0.6f;
    world.SetPlayerPosition(game::TileOrigin(3), shallowY);
    for (int i = 0; i < walkTicks; ++i) {
        world.Step({1.0f, 0.0f});
    }
    if (world.PlayerState().x < game::TileOrigin(5) + r) {
        reason = "기둥 모서리에 살짝 걸렸는데 비켜 지나가지 못했다";
        return false;
    }

    // 한도보다 깊게 걸치면 비키지 않고 기둥 앞에서 멈춘다
    world.Reset();
    world.SetGodMode(true);
    const float deepY = pillarTop - r + game::kCornerNudgeMax + 2.4f;
    world.SetPlayerPosition(game::TileOrigin(3), deepY);
    for (int i = 0; i < walkTicks; ++i) {
        world.Step({1.0f, 0.0f});
    }
    if (world.PlayerState().x > game::TileOrigin(4) || std::abs(world.PlayerState().y - deepY) > 0.016f) {
        reason = "한도보다 깊게 걸렸는데 기둥을 비켜 갔다";
        return false;
    }

    // 문이 없는 줄의 동쪽 외벽에 부딪히면 옆으로 흐르지 않는다
    world.Reset();
    world.SetGodMode(true);
    world.SetPlayerPosition(game::TileCenter(17), game::TileCenter(2));
    for (int i = 0; i < walkTicks; ++i) {
        world.Step({1.0f, 0.0f});
    }
    if (std::abs(world.PlayerState().y - game::TileCenter(2)) > 0.016f) {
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
    world.SetPlayerPosition(144.0f, 80.0f);
    const int idx = world.SpawnEnemyById("SkeletonKnight", 166.4f, 80.0f);
    if (idx < 0) {
        reason = "해골 기사를 소환하지 못했다";
        return false;
    }
    auto enemy = [&]() -> const game::Enemy& { return world.EnemyState(static_cast<size_t>(idx)); };
    for (int i = 0; i < 10 * framework::kTickRate && enemy().telegraph == game::TelegraphKind::None; ++i) {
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

// 부서지는 타일: 베기(칼끝 튕김보다 먼저)·플레이어 투사체·구르기·벽꿍으로 부서져 바닥이 되고, 드랍은 게임 모드 스크립트가 정한다
bool TestFeelBreakables(std::string& reason) {
    game::World world;
    std::string err;
    if (!world.LoadScripts(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Scripts", err)) {
        reason = "스크립트 로드 실패: " + err;
        return false;
    }
    world.Reset();
    world.SetGodMode(true);
    world.SetPlayerHp(world.PlayerState().maxHp - 1);  // 검기를 빼고 근접 판정만 본다
    // 우연히 나온 하트를 주워 체력이 차면 검기가 나가므로 드랍은 5 단계 전까지 끈다
    if (!world.SetGameModeField("_breakHeartChance", loom::Value::Float(0.0)) ||
        !world.SetGameModeField("_breakGoldChance", loom::Value::Float(0.0))) {
        reason = "게임 모드에 드랍 확률 필드가 없다";
        return false;
    }
    world.Step({1.0f, 0.0f});
    auto tileIs = [&](int tx, int ty, game::TileKind kind) { return world.CurrentRoom().TileAt(tx, ty) == kind; };
    auto idle = [&](int ticks) {
        for (int i = 0; i < ticks; ++i) {
            world.Step({});
        }
    };

    // 1. 칼끝 자리의 항아리는 부서지고, 부서진 자리는 바닥이라 칼끝이 튕기지 않는다. 칼끝(기본 사거리)이 11 칸 가운데에 오게 선다
    world.SetPlayerPosition(game::TileCenter(11) - world.PlayerState().attackRange, game::TileCenter(5));
    world.SetTile(11, 5, game::TileKind::Pot);
    if (!tileIs(11, 5, game::TileKind::Pot) || !world.IsWall(11, 5)) {
        reason = "항아리 타일이 막는 타일로 놓이지 않았다";
        return false;
    }
    world.ConsumeSfxEvents();
    world.Step({0.0f, 0.0f, true});
    if (!tileIs(11, 5, game::TileKind::Floor) || CountSfx(world, game::SfxId::Shatter) != 1 ||
        !HasParticle(world, game::ParticleKind::Shard)) {
        reason = "베기 판정 안의 항아리가 부서지지 않았다";
        return false;
    }
    if (CountSfx(world, game::SfxId::Clank) != 0) {
        reason = "항아리를 부순 스윙에서 칼끝 튕김이 났다";
        return false;
    }
    idle(world.Combat().attackCooldownTicks + world.Combat().attackSweepTicks * (world.Combat().swordHitstopTicks + 1));

    // 2. 플레이어 투사체는 맞은 해골 더미를 부순다. 적 투사체는 부수지 못하고 막힌다
    world.SetTile(15, 3, game::TileKind::Bones);
    world.SetTile(15, 6, game::TileKind::Bones);
    world.SpawnProjectile({game::ProjectileFaction::Player, game::ProjectileKind::Arrow, game::TileCenter(13),
                           game::TileCenter(3), 1.0f, 0.0f, 128.0f, 2.56f, 1, 320.0f, 120, -1, 0});
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, game::TileCenter(13),
                           game::TileCenter(6), 1.0f, 0.0f, 128.0f, 2.56f, 1, 320.0f, 120, -1, 0});
    for (int i = 0; i < framework::kTickRate / 2 && !tileIs(15, 3, game::TileKind::Floor); ++i) {
        world.Step({});
    }
    if (!tileIs(15, 3, game::TileKind::Floor) || !HasParticle(world, game::ParticleKind::BoneChip)) {
        reason = "플레이어 투사체가 해골 더미를 부수지 못했다";
        return false;
    }
    idle(framework::kTickRate / 2);
    if (!tileIs(15, 6, game::TileKind::Bones) || !world.Projectiles().empty()) {
        reason = "적 투사체가 해골 더미를 부수거나 지나갔다";
        return false;
    }

    // 3. 구르기는 앞을 막은 항아리를 부수고 지나간다
    world.SetPlayerPosition(game::TileOrigin(6), game::TileCenter(2));
    world.SetTile(8, 2, game::TileKind::Pot);
    idle(world.Combat().rollCooldownTicks);
    game::Input roll{};
    roll.moveX = 1.0f;
    roll.roll = true;
    world.Step(roll);
    idle(world.Combat().rollDurationTicks);
    const float blockedX = game::TileOrigin(8) - world.PlayerState().radius;
    if (!tileIs(8, 2, game::TileKind::Floor) || world.PlayerState().x <= blockedX + 0.8f) {
        reason = std::format("구르기가 항아리를 부수고 지나가지 못했다 (x {:.1f})", world.PlayerState().x);
        return false;
    }

    // 4. 넉백으로 밀린 적이 부딪히면 부서지고, 적은 벽꿍 피해를 받는다. 공격 내딛기로 칼끝이 닿지 않게 투사체로 민다
    world.SetPlayerPosition(game::TileCenter(4), game::TileCenter(5));
    world.SetTile(12, 2, game::TileKind::Pot);
    const int hp = 9;
    const int target = world.SpawnEnemy({"Enemy", 177.6f, game::TileCenter(2), hp});
    const int shotDamage = 1;
    world.SpawnProjectile({game::ProjectileFaction::Player, game::ProjectileKind::Arrow, 163.2f,
                           game::TileCenter(2), 1.0f, 0.0f, 128.0f, 2.56f, shotDamage, 320.0f, 120, -1, 0});
    idle(world.Combat().knockbackTicks + world.Combat().swordHitstopTicks + 4);
    if (!tileIs(12, 2, game::TileKind::Floor)) {
        reason = "넉백으로 부딪힌 적이 항아리를 부수지 못했다";
        return false;
    }
    if (world.EnemyState(static_cast<size_t>(target)).hp != hp - shotDamage - 1) {
        reason = std::format("항아리에 부딪힌 적이 벽꿍 피해를 받지 않았다 (체력 {})",
                             world.EnemyState(static_cast<size_t>(target)).hp);
        return false;
    }
    world.KillAllEnemies();

    // 5. 드랍은 게임 모드 스크립트가 BreakableBroken 을 받아 정한다(확률을 0·1 로 덮어 확인한다)
    world.SetGameModeField("_breakGoldChance", loom::Value::Float(1.0));
    auto goldAt = [&](float x, float y) {
        for (const game::GoldPickup& g : world.GoldPickups()) {
            if (!g.taken && std::abs(g.x - x) < 0.16f && std::abs(g.y - y) < 0.16f) {
                return true;
            }
        }
        return false;
    };
    world.SetPlayerPosition(game::TileCenter(16), 80.0f);  // 드랍이 끌려오지 않게 멀리 둔다
    world.SetTile(3, 7, game::TileKind::Pot);
    if (!world.BreakTile(3, 7) || world.BreakTile(3, 7)) {
        reason = "항아리는 한 번만 부서져야 한다";
        return false;
    }
    idle(2);
    if (!goldAt(game::TileCenter(3), game::TileCenter(7))) {
        reason = "골드 확률 1 인데 부서진 항아리 자리에 골드가 나오지 않았다";
        return false;
    }
    world.SetGameModeField("_breakHeartChance", loom::Value::Float(1.0));
    const size_t heartsBefore = world.HeartPickups().size();
    world.SetTile(5, 7, game::TileKind::Bones);
    world.BreakTile(5, 7);
    idle(2);
    if (world.HeartPickups().size() != heartsBefore + 1 || goldAt(game::TileCenter(5), game::TileCenter(7))) {
        reason = "하트 확률 1 인데 부서진 해골 더미가 하트 하나만 떨어뜨리지 않았다";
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
    {"Game/breakables", TestFeelBreakables},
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
