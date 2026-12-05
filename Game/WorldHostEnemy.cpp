// 적 호스트 바인딩. 적 이동·공격과 이동·돌진 대기를 등록한다

#include "WorldInternal.h"

#include <algorithm>
#include <cmath>

namespace game {
using namespace detail;

// 적 이동·예고·공격·사망, 가시 함정 상태
void World::RegisterEnemyHost() {
    auto& host = runtime_.Host();

    // 시야가 가려지면 플레이어 BFS 거리장에서 더 가까운 이웃 타일로 향해 모서리를 우회한다.
    // 대각 이동은 인접한 두 직교 타일이 모두 막히지 않은 경우에만 후보로 삼는다
    host.Bind("MoveTowardPlayer", [this](loom::HostSelf self, double speed) {
        Enemy* enemy = FindEnemyByInstance(self.id);
        if (!enemy || enemy->dead || enemy->stunTicks > 0 || speed <= 0.0) {
            return;
        }
        float dx = player_.x - enemy->x;
        float dy = player_.y - enemy->y;
        float dist = std::sqrt(dx * dx + dy * dy);
        if (dist <= 1e-4f) {
            return;
        }
        if (!HasLineOfSight(enemy->x, enemy->y, player_.x, player_.y, enemy->radius)) {
            if (playerDistFieldDirty_) {
                UpdatePlayerDistanceField();
            }
            const DungeonRoom& room = CurrentRoom();
            const int etx = std::clamp(static_cast<int>(std::floor(enemy->x)), 0, room.width - 1);
            const int ety = std::clamp(static_cast<int>(std::floor(enemy->y)), 0, room.height - 1);
            static constexpr std::array<std::pair<int, int>, 8> kDirs = {{
                {0, -1}, {0, 1}, {-1, 0}, {1, 0}, {-1, -1}, {1, -1}, {-1, 1}, {1, 1},
            }};
            int bestDist = 1'000'000;
            int bestTx = -1;
            int bestTy = -1;
            for (const auto& [ox, oy] : kDirs) {
                int ntx = etx + ox;
                int nty = ety + oy;
                if (ntx < 0 || ntx >= room.width || nty < 0 || nty >= room.height) {
                    continue;
                }
                if (ox != 0 && oy != 0) {
                    int d1 = playerDistField_[static_cast<size_t>(ety * room.width + (etx + ox))];
                    int d2 = playerDistField_[static_cast<size_t>((ety + oy) * room.width + etx)];
                    if (d1 < 0 || d2 < 0) {
                        continue;
                    }
                }
                int nd = playerDistField_[static_cast<size_t>(nty * room.width + ntx)];
                if (nd >= 0 && nd < bestDist) {
                    bestDist = nd;
                    bestTx = ntx;
                    bestTy = nty;
                }
            }
            if (bestTx >= 0) {
                float tx = static_cast<float>(bestTx) + 0.5f;
                float ty = static_cast<float>(bestTy) + 0.5f;
                float fdx = tx - enemy->x;
                float fdy = ty - enemy->y;
                float fdist = std::sqrt(fdx * fdx + fdy * fdy);
                if (fdist > 1e-4f) {
                    dx = fdx;
                    dy = fdy;
                    dist = fdist;
                }
            }
        }
        float v = static_cast<float>(speed);
        enemy->move.chaseVx = (dx / dist) * v;
        enemy->move.chaseVy = (dy / dist) * v;
    });

    host.Bind("MoveDir", [this](loom::HostSelf self, loom::Vec2 dir, double speed) {
        Actor* actor = FindActorByInstance(self.id);
        if (!actor || actor->dead || actor->stunTicks > 0 || speed <= 0.0) {
            return;
        }
        float len = std::sqrt(dir.x * dir.x + dir.y * dir.y);
        if (len <= 1e-4f) {
            return;
        }
        float v = static_cast<float>(speed);
        actor->move.chaseVx = (dir.x / len) * v;
        actor->move.chaseVy = (dir.y / len) * v;
    });

    host.Bind("StopMove", [this](loom::HostSelf self) {
        Actor* actor = FindActorByInstance(self.id);
        if (!actor) {
            return;
        }
        actor->move.hasTarget = false;
        actor->move.chaseVx = 0.0f;
        actor->move.chaseVy = 0.0f;
    });

    host.Enum("TelegraphKind", {
        {"None", TelegraphKind::None},
        {"Normal", TelegraphKind::Normal},
        {"Unparryable", TelegraphKind::Unparryable},
    });

    // ticks 는 예고 길이다. 종류가 바뀔 때만 진행 틱을 0 으로 되돌린다
    host.Bind("SetTelegraph", [this](loom::HostSelf self, int64_t kind, int64_t ticks) {
        if (Enemy* enemy = FindEnemyByInstance(self.id)) {
            TelegraphKind next = TelegraphKind::None;
            if (kind == static_cast<int64_t>(TelegraphKind::Normal)) {
                next = TelegraphKind::Normal;
            } else if (kind == static_cast<int64_t>(TelegraphKind::Unparryable)) {
                next = TelegraphKind::Unparryable;
            }
            if (enemy->telegraph != next) {
                if (next == TelegraphKind::Normal) {
                    EmitSfx(SfxId::TelegraphNormal);
                } else if (next == TelegraphKind::Unparryable) {
                    EmitSfx(SfxId::TelegraphUnparryable);
                }
                enemy->telegraphTicks = 0;
                enemy->telegraphTotalTicks = static_cast<int>(std::max<int64_t>(0, ticks));
            }
            enemy->telegraph = next;
        }
    });

    host.Bind("MeleeAttack", [this](loom::HostSelf self, double range, int64_t damage, bool unparryable) {
        Enemy* enemy = FindEnemyByInstance(self.id);
        if (!enemy || enemy->dead || enemy->stunTicks > 0 || damage <= 0) {
            return;
        }
        enemy->attackFlashTicks = kEnemyAttackFlashTicks;
        const float toX = player_.x - enemy->x;
        const float toY = player_.y - enemy->y;
        const float toLen = std::sqrt(toX * toX + toY * toY);
        enemy->strike.dirX = toLen > 1e-4f ? toX / toLen : 0.0f;
        enemy->strike.dirY = toLen > 1e-4f ? toY / toLen : 1.0f;
        enemy->strike.range = static_cast<float>(range);
        enemy->strike.unparryable = unparryable;
        if (Distance(enemy->x, enemy->y, player_.x, player_.y) <= static_cast<float>(range)) {
            float shieldDirX = enemy->x - player_.x;
            float shieldDirY = enemy->y - player_.y;
            float knockDirX = player_.x - enemy->x;
            float knockDirY = player_.y - enemy->y;
            ResolvePlayerIncomingHit(enemy, shieldDirX, shieldDirY, knockDirX, knockDirY, static_cast<int>(damage),
                                     unparryable);
        }
    });

    host.Bind("FireProjectile", [this](loom::HostSelf self, loom::Vec2 dir, double speed, int64_t damage) {
        Actor* actor = FindActorByInstance(self.id);
        if (!actor || actor->dead || actor->stunTicks > 0 || speed <= 0.0 || damage <= 0) {
            return;
        }
        float len = std::sqrt(dir.x * dir.x + dir.y * dir.y);
        if (len <= 1e-4f) {
            return;
        }
        float nx = dir.x / len;
        float ny = dir.y / len;
        ProjectileSpawnDesc desc;
        desc.faction = actor->faction == Faction::Player ? ProjectileFaction::Player : ProjectileFaction::Enemy;
        desc.kind = ProjectileKind::Arrow;
        if (actor->faction == Faction::Player) {
            desc.x = actor->x;
            desc.y = actor->y;
            desc.empowered = true;
            desc.maxDistance = 24.0f;
            desc.lifeTicks = 180;
        } else {
            float spawnX = actor->x + nx * (actor->radius + 0.18f);
            float spawnY = actor->y + ny * (actor->radius + 0.18f);
            if (CollidesCircleWithMap(spawnX, spawnY, 0.16f, true)) {
                spawnX = actor->x;
                spawnY = actor->y;
            }
            desc.x = spawnX;
            desc.y = spawnY;
            desc.sourceEnemyInstance = self.id;
        }
        desc.dirX = nx;
        desc.dirY = ny;
        desc.speed = static_cast<float>(speed);
        desc.damage = static_cast<int>(damage);
        SpawnProjectile(desc);
        EmitSfx(actor->faction == Faction::Player ? SfxId::SwordBeam : SfxId::EnemyShoot);
    });

    host.Bind("SetDead", [this](loom::HostSelf self) {
        Actor* actor = FindActorByInstance(self.id);
        if (!actor) {
            return;
        }
        const bool wasDead = actor->dead;
        actor->dead = true;
        actor->guard.active = false;
        actor->guard.parryTicks = 0;
        actor->telegraph = TelegraphKind::None;
        actor->stunTicks = 0;
        actor->move.hasTarget = false;
        actor->move.chaseVx = 0.0f;
        actor->move.chaseVy = 0.0f;
        actor->dash.active = false;
        actor->dash.vx = 0.0f;
        actor->dash.vy = 0.0f;
        actor->dash.ticks = 0;
        actor->knockback.vx = 0.0f;
        actor->knockback.vy = 0.0f;
        actor->knockback.ticks = 0;
        if (actor->faction == Faction::Enemy && !wasDead) {
            NotifyGameMode("EnemyDied");
        }
    });

    host.Enum("SpikeState", {
        {"Retracted", SpikePhase::Retracted},
        {"Warning", SpikePhase::Warning},
        {"Active", SpikePhase::Active},
    });

    host.Bind("SetSpikeState", [this](loom::HostSelf self, int64_t state) {
        SpikeTrap* trap = FindSpikeByInstance(self.id);
        if (!trap) {
            return;
        }
        if (state == static_cast<int64_t>(SpikePhase::Warning)) {
            trap->phase = SpikePhase::Warning;
        } else if (state == static_cast<int64_t>(SpikePhase::Active)) {
            trap->phase = SpikePhase::Active;
        } else {
            trap->phase = SpikePhase::Retracted;
        }
    });
}

// 적 이동·돌진 대기(Wait*)
void World::RegisterEnemyWaitHost() {
    auto& host = runtime_.Host();

    // 이동 대기. 도착하거나 대상이 사라지거나 죽으면 끝나고, 상태 전환 등으로 끊기면 취소 콜백이 이동 목표를 지운다
    host.BindWait("WaitMoveTo", [this](loom::HostSelf self, loom::Vec2 to, double speed) -> loom::WaitResult<> {
        Enemy* enemy = FindEnemyByInstance(self.id);
        if (!enemy) {
            return loom::WaitResult<>::Done();
        }
        float sp = static_cast<float>(speed);
        if (sp <= 0.0f || Distance(enemy->x, enemy->y, to.x, to.y) <= kArrivalEpsilon) {
            enemy->move.hasTarget = false;
            enemy->move.arrived = true;
            return loom::WaitResult<>::Done();
        }
        enemy->move.hasTarget = true;
        enemy->move.targetX = to.x;
        enemy->move.targetY = to.y;
        enemy->move.speed = sp;
        enemy->move.arrived = false;

        int id = self.id;
        return loom::WaitResult<>::Pending(
            [this, id]() {
                const Enemy* target = FindEnemyByInstance(id);
                return !target || target->dead || target->move.arrived;
            },
            [this, id]() {
                if (Enemy* target = FindEnemyByInstance(id)) {
                    target->move.hasTarget = false;
                }
            });
    });

    // 돌진 대기. 실제 이동과 플레이어 접촉 판정은 World::Step 의 적 이동 단계에서 처리한다.
    // 돌진이 끝나거나 사망·기절하면 끝나고, 도중에 끊기면 취소 콜백이 돌진 상태를 지운다
    host.BindWait("WaitDash", [this](loom::HostSelf self, loom::Vec2 dir, double speed, int64_t durationTicks,
                                     int64_t damage, bool unparryable) -> loom::WaitResult<> {
        Enemy* enemy = FindEnemyByInstance(self.id);
        if (!enemy || enemy->dead || enemy->stunTicks > 0 || durationTicks <= 0 || speed <= 0.0) {
            return loom::WaitResult<>::Done();
        }
        float len = std::sqrt(dir.x * dir.x + dir.y * dir.y);
        if (len <= 1e-4f) {
            return loom::WaitResult<>::Done();
        }
        float sp = static_cast<float>(speed);
        enemy->dash.active = true;
        enemy->dash.vx = (dir.x / len) * sp;
        enemy->dash.vy = (dir.y / len) * sp;
        enemy->dash.ticks = static_cast<int>(durationTicks);
        enemy->dash.damage = std::max(1, static_cast<int>(damage));
        enemy->dash.hitPlayer = false;
        enemy->dash.unparryable = unparryable;

        int id = self.id;
        return loom::WaitResult<>::Pending(
            [this, id]() {
                const Enemy* target = FindEnemyByInstance(id);
                return !target || target->dead || !target->dash.active || target->stunTicks > 0;
            },
            [this, id]() {
                if (Enemy* target = FindEnemyByInstance(id)) {
                    target->dash.active = false;
                    target->dash.vx = 0.0f;
                    target->dash.vy = 0.0f;
                    target->dash.ticks = 0;
                }
            });
    });
}

}  // namespace game
