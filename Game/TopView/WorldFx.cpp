#include "WorldInternal.h"

#include <algorithm>
#include <cmath>

// 화면 흔들림·픽셀 파티클 같은 연출 상태. 판정에는 쓰지 않고 렌더러만 읽는다
namespace game {
using namespace detail;

void World::AddShake(float magnitude, int ticks) {
    if (magnitude <= 0.0f || ticks <= 0) {
        return;
    }
    const float remaining =
        shake_.totalTicks > 0 ? shake_.magnitude * static_cast<float>(shake_.ticks) / static_cast<float>(shake_.totalTicks)
                              : 0.0f;
    if (magnitude >= remaining) {
        shake_ = {magnitude, ticks, ticks};
    }
}

std::pair<float, float> World::ShakeOffset() const {
    if (shake_.ticks <= 0 || shake_.totalTicks <= 0) {
        return {0.0f, 0.0f};
    }
    // 틱마다 좌우를 뒤집고 두 틱마다 위아래를 뒤집어 같은 남은 틱이면 언제나 같은 오프셋이 나온다
    const float amp = shake_.magnitude * static_cast<float>(shake_.ticks) / static_cast<float>(shake_.totalTicks);
    const float sx = (shake_.ticks % 2 == 0) ? 1.0f : -1.0f;
    const float sy = ((shake_.ticks / 2) % 2 == 0) ? 0.6f : -0.6f;
    return {amp * sx, amp * sy};
}

int World::LiveParticleCount() const {
    return static_cast<int>(
        std::count_if(particles_.begin(), particles_.end(), [](const Particle& p) { return p.life > 0; }));
}

float World::FxRandom01() {
    fxRng_ = fxRng_ * 1664525u + 1013904223u;
    return static_cast<float>(fxRng_ >> 8) / static_cast<float>(1u << 24);
}

void World::SpawnParticles(ParticleKind kind, float x, float y, int count, float dirX, float dirY, float spreadRad,
                           float speedMin, float speedMax, int life) {
    if (count <= 0 || life <= 0) {
        return;
    }
    const float len = std::sqrt(dirX * dirX + dirY * dirY);
    const bool radial = len <= 1.6e-3f;
    const float baseAngle = radial ? 0.0f : std::atan2(dirY, dirX);
    for (int i = 0; i < count; ++i) {
        // 사방으로 뿌릴 때는 고르게 나눈 각도에 흔들림만 더해 한쪽으로 몰리지 않게 한다
        const float jitter = FxRandom01() - 0.5f;
        const float angle = radial ? (6.2831853f * (static_cast<float>(i) + 0.5f + jitter * 0.6f) / static_cast<float>(count))
                                   : baseAngle + jitter * 2.0f * spreadRad;
        const float speed = speedMin + (speedMax - speedMin) * FxRandom01();
        Particle& p = particles_[nextParticle_];
        nextParticle_ = (nextParticle_ + 1) % particles_.size();
        p.kind = kind;
        p.x = x;
        p.y = y;
        p.vx = std::cos(angle) * speed;
        p.vy = std::sin(angle) * speed;
        p.maxLife = life + static_cast<int>(FxRandom01() * static_cast<float>(life) * 0.4f);
        p.life = p.maxLife;
    }
}

void World::FxEnemyHit(float x, float y, float dirX, float dirY, bool shake) {
    const int count = 5 + (FxRandom01() < 0.5f ? 1 : 0);
    SpawnParticles(ParticleKind::HitFlash, x, y, 1, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 6);
    SpawnParticles(ParticleKind::Spark, x, y, count, dirX, dirY, 1.0f, 80.0f, 176.0f, 9);
    if (shake) {
        AddShake(kShakeLightPx, kShakeLightTicks);
    }
}

void World::FxGuard(float x, float y, float dirX, float dirY) {
    SpawnParticles(ParticleKind::Spark, x, y, 4, dirX, dirY, 0.9f, 40.0f, 96.0f, 7);
    AddShake(kShakeMediumPx, kShakeMediumTicks);
}

void World::FxParry(float x, float y) {
    SpawnParticles(ParticleKind::ParryCross, x, y, 1, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 12);
    SpawnParticles(ParticleKind::GoldSpark, x, y, 10, 0.0f, 0.0f, 0.0f, 72.0f, 136.0f, 10);
    AddShake(kShakeHeavyPx, kShakeHeavyTicks);
}

void World::FxWallSlam(float x, float y) {
    SpawnParticles(ParticleKind::Debris, x, y, 5, 0.0f, 0.0f, 0.0f, 24.0f, 64.0f, 10);
    AddShake(kShakeHeavyPx, kShakeHeavyTicks);
}

void World::FxPillarCrash(float x, float y) {
    SpawnParticles(ParticleKind::Debris, x, y, 10, 0.0f, 0.0f, 0.0f, 32.0f, 96.0f, 14);
    SpawnParticles(ParticleKind::Dust, x, y, 4, 0.0f, 0.0f, 0.0f, 12.8f, 28.8f, 16);
    AddShake(kShakeHeavyPx, kShakeHeavyTicks);
}

void World::FxShatter(float x, float y, TileKind kind) {
    const ParticleKind chip = kind == TileKind::Bones ? ParticleKind::BoneChip : ParticleKind::Shard;
    SpawnParticles(chip, x, y, 9, 0.0f, 0.0f, 0.0f, 40.0f, 104.0f, 14);
    SpawnParticles(ParticleKind::Dust, x, y, 3, 0.0f, 0.0f, 0.0f, 9.6f, 25.6f, 14);
    AddShake(kShakeLightPx, kShakeLightTicks);
}

void World::FxRollDust(float x, float y, float dirX, float dirY) {
    const int count = 3 + (FxRandom01() < 0.5f ? 1 : 0);
    SpawnParticles(ParticleKind::Dust, x, y, count, -dirX, -dirY, 1.2f, 9.6f, 28.8f, 12);
}

void World::FxClank(float x, float y, float dirX, float dirY) {
    SpawnParticles(ParticleKind::Spark, x, y, 4, -dirX, -dirY, 1.1f, 48.0f, 104.0f, 7);
    SpawnParticles(ParticleKind::GoldSpark, x, y, 2, -dirX, -dirY, 0.8f, 32.0f, 64.0f, 6);
}

void World::FxSpin(float x, float y) {
    SpawnParticles(ParticleKind::Spark, x, y, 8, 0.0f, 0.0f, 0.0f, 80.0f, 144.0f, 9);
    AddShake(kShakeHeavyPx, kShakeHeavyTicks);
}

void World::StepParticles() {
    for (Particle& p : particles_) {
        if (p.life <= 0) {
            continue;
        }
        p.life--;
        p.x += PerTick(p.vx);
        p.y += PerTick(p.vy);
        // 먼지는 빠르게 멈추고 불꽃은 조금 더 날아간다
        const float drag = p.kind == ParticleKind::Dust ? 0.82f : 0.9f;
        p.vx *= drag;
        p.vy *= drag;
    }
}

}  // namespace game
