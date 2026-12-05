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

struct FeelTest {
    const char* name;
    bool (*fn)(std::string&);
};

const FeelTest kFeelTests[] = {
    {"Game/feel_effects", TestFeelEffects},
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
