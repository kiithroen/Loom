// 타격감·조작감(Game Feel) 헤드리스 테스트. 시간은 틱으로 재고, 튜닝 값은 combat.json·World.h 에서 읽는다
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>

#include "World.h"

namespace {

bool LoadGameWorld(game::World& world, std::string& reason) {
    std::string err;
    const std::filesystem::path dir(LOOM_GAME_DIR);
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
    if (!world.LoadScripts(std::filesystem::path(LOOM_GAME_DIR) / "Scripts", err)) {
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

struct FeelTest {
    const char* name;
    bool (*fn)(std::string&);
};

const FeelTest kFeelTests[] = {
    {"Game/feel_effects", TestFeelEffects},
    {"Game/feel_sweep", TestFeelSweep},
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
