#include "WorldInternal.h"

#include <algorithm>
#include <cmath>

namespace game {
using namespace detail;

AttackHitbox World::PlayerAttackHitbox() const {
    if (player_.attack.visualTicks > 0 && lastAttackHitbox_.maxX > lastAttackHitbox_.minX &&
        lastAttackHitbox_.maxY > lastAttackHitbox_.minY) {
        return lastAttackHitbox_;
    }
    auto [fx, fy] = DirectionDelta(player_.facing);
    const float start = kPlayerAttackForwardOffset;
    const float end = player_.attackRange;
    const float hw = kPlayerAttackHalfWidth;
    if (fx > 0) {
        return {player_.x + start, player_.y - hw, player_.x + end, player_.y + hw};
    }
    if (fx < 0) {
        return {player_.x - end, player_.y - hw, player_.x - start, player_.y + hw};
    }
    if (fy > 0) {
        return {player_.x - hw, player_.y + start, player_.x + hw, player_.y + end};
    }
    return {player_.x - hw, player_.y - end, player_.x + hw, player_.y - start};
}

void World::PerformPlayerAttack() {
    player_.attack.cooldownTicks = data_.combat.attackCooldownTicks;
    player_.attack.visualTicks = data_.combat.attackVisualTicks;
    // attackSerial을 증가시켜 같은 스윙에서 근접 적중 대상이 검기에 중복 피격되지 않게 한다
    player_.attack.serial++;
    EmitSfx(SfxId::SwordSwing);
    NotifyRelics("PlayerAttack");

    const bool counter = player_.parryCounterTicks > 0;
    player_.lastAttackWasCounter = counter;
    if (counter) {
        player_.parryCounterTicks = 0;
    }

    PlayerMeleeBox(kPlayerAttackForwardOffset, player_.attackRange, kPlayerAttackHalfWidth, 0, 1.0f,
                   kAttackLungeTicks, kAttackLungeSpeed);

    NotifyGameMode("PlayerAttack");
    if (!gameMode_.Holds() && (counter || (player_.hp >= player_.maxHp && player_.maxHp > 0))) {
        FirePlayerSwordBeam(counter);
    }
}

void World::PlayerMeleeBox(float forwardOffset, float range, float halfWidth, int damageBonus, float knockbackScale,
                           int lungeTicks, float lungeSpeed) {
    auto [fx, fy] = DirectionDelta(player_.facing);
    player_.attack.lungeTicks = lungeTicks;
    player_.attack.lungeVx = static_cast<float>(fx) * lungeSpeed;
    player_.attack.lungeVy = static_cast<float>(fy) * lungeSpeed;

    MeleeSweep& sweep = player_.sweep;
    sweep = {};
    sweep.ticks = sweep.totalTicks = std::max(1, data_.combat.attackSweepTicks);
    sweep.startTick = tick_;
    sweep.forwardOffset = forwardOffset;
    sweep.range = range;
    sweep.halfWidth = halfWidth;
    player_.attack.range = range;
    sweep.damage =
        PlayerAttackPower() + (player_.lastAttackWasCounter ? data_.combat.parryCounterDamageBonus : 0) + damageBonus;
    sweep.knockbackSpeed = data_.combat.swordKnockbackSpeed * knockbackScale;
    EvaluatePlayerMeleeSweep();
    sweep.ticks--;
}

void World::StartPlayerSpin() {
    const CombatConfig& c = data_.combat;
    player_.attack.serial++;
    player_.attack.visualTicks = 0;
    player_.attack.lungeTicks = 0;
    const WeaponDef* wdef = data_.FindWeapon(player_.equippedWeaponId);
    player_.attack.cooldownTicks = wdef && wdef->cooldownTicks > 0 ? wdef->cooldownTicks : c.attackCooldownTicks;

    MeleeSweep& sweep = player_.sweep;
    sweep = {};
    sweep.radial = true;
    sweep.radius = c.spinRadius;
    sweep.ticks = sweep.totalTicks = std::max(1, c.spinTicks);
    sweep.startTick = tick_;
    sweep.damage = PlayerAttackPower() * std::max(1, c.spinDamageScale);
    sweep.knockbackSpeed = c.swordKnockbackSpeed * c.spinKnockbackScale;
    sweep.clanked = true;  // 회전 베기는 벽 튕김을 내지 않는다
    EmitSfx(SfxId::SpinSlash);
    FxSpin(player_.x, player_.y);
    EvaluatePlayerMeleeSweep();
    sweep.ticks--;
}

void World::StepPlayerCharge() {
    ChargeState& charge = player_.charge;
    if (!charge.active) {
        return;
    }
    charge.ticks++;
    if (!charge.ready && charge.ticks >= data_.combat.chargeTicks) {
        charge.ready = true;
        EmitSfx(SfxId::ChargeReady);
        SpawnParticles(ParticleKind::GoldSpark, player_.x, player_.y, 8, 0.0f, 0.0f, 0.0f, 40.0f, 72.0f, 10);
    }
}

void World::StepPlayerMeleeSweep() {
    MeleeSweep& sweep = player_.sweep;
    if (sweep.ticks <= 0 || sweep.startTick == tick_) {
        return;
    }
    if (player_.hp <= 0 || player_.IsRolling()) {
        sweep.ticks = 0;
        return;
    }
    EvaluatePlayerMeleeSweep();
    sweep.ticks--;
}

void World::EvaluatePlayerMeleeSweep() {
    MeleeSweep& sweep = player_.sweep;
    auto [fx, fy] = DirectionDelta(player_.facing);
    const float fxf = static_cast<float>(fx);
    const float fyf = static_cast<float>(fy);
    const float forwardOffset = sweep.forwardOffset;
    const float range = sweep.range;
    const float halfWidth = sweep.halfWidth;

    AttackHitbox box;
    if (sweep.radial) {
        box = {player_.x - sweep.radius, player_.y - sweep.radius, player_.x + sweep.radius, player_.y + sweep.radius};
    } else if (fx > 0) {
        box = {player_.x + forwardOffset, player_.y - halfWidth, player_.x + range, player_.y + halfWidth};
    } else if (fx < 0) {
        box = {player_.x - range, player_.y - halfWidth, player_.x - forwardOffset, player_.y + halfWidth};
    } else if (fy > 0) {
        box = {player_.x - halfWidth, player_.y + forwardOffset, player_.x + halfWidth, player_.y + range};
    } else {
        box = {player_.x - halfWidth, player_.y - range, player_.x + halfWidth, player_.y - forwardOffset};
    }
    lastAttackHitbox_ = box;

    for (Enemy& enemy : enemies_) {
        if (enemy.dead || enemy.lastHitAttackId == player_.attack.serial) {
            continue;
        }
        float dx = enemy.x - player_.x;
        float dy = enemy.y - player_.y;
        float dist = std::sqrt(dx * dx + dy * dy);
        if (sweep.radial) {
            if (dist > sweep.radius + enemy.radius) {
                continue;
            }
        } else {
            float cx = std::clamp(enemy.x, box.minX, box.maxX);
            float cy = std::clamp(enemy.y, box.minY, box.maxY);
            float ox = enemy.x - cx;
            float oy = enemy.y - cy;
            if (ox * ox + oy * oy > enemy.radius * enemy.radius) {
                continue;
            }
        }
        enemy.lastHitAttackId = player_.attack.serial;
        float kdx = dist > 1.6e-3f ? dx : fxf;
        float kdy = dist > 1.6e-3f ? dy : fyf;
        DamageEnemy(enemy, sweep.damage, kdx, kdy, sweep.knockbackSpeed, data_.combat.swordHitstopTicks);
    }

    // 판정 안의 항아리·해골 더미를 먼저 부순다. 부서진 칸은 바닥이 되어 아래 칼끝 튕김 검사에 걸리지 않는다
    if (sweep.radial) {
        BreakTilesInCircle(player_.x, player_.y, sweep.radius);
    } else {
        BreakTilesInBox(box);
    }

    // 칼끝이 벽·기둥(잠긴 문 포함)에 닿으면 스윙마다 한 번 금속음과 불꽃을 낸다. 열린 문은 지나간다
    if (!sweep.clanked) {
        constexpr float kTipRadius = 2.88f;
        const float maxDist = std::max(kTipRadius, range - kTipRadius);
        const float startDist = std::min(maxDist, sweep.forwardOffset);
        for (float d = startDist;; d = std::min(maxDist, d + 5.6f)) {
            const float tipX = player_.x + fxf * d;
            const float tipY = player_.y + fyf * d;
            if (CollidesCircleWithMap(tipX, tipY, kTipRadius)) {
                sweep.clanked = true;
                EmitSfx(SfxId::Clank);
                FxClank(tipX, tipY, fxf, fyf);
                break;
            }
            if (d >= maxDist) {
                break;
            }
        }
    }
}

void World::FirePlayerSwordBeam(bool empowered) {
    auto [fx, fy] = DirectionDelta(player_.facing);
    const float fxf = static_cast<float>(fx);
    const float fyf = static_cast<float>(fy);
    ProjectileSpawnDesc beam;
    beam.faction = ProjectileFaction::Player;
    beam.kind = ProjectileKind::SwordBeam;
    beam.x = player_.x + fxf * (player_.radius + 4.48f);
    beam.y = player_.y + fyf * (player_.radius + 4.48f);
    beam.dirX = fxf;
    beam.dirY = fyf;
    beam.speed = data_.combat.beamSpeed;
    beam.radius = empowered ? (data_.combat.beamRadius * 1.2f) : data_.combat.beamRadius;
    beam.damage = PlayerAttackPower() + (empowered ? data_.combat.parryCounterDamageBonus : 0);
    beam.maxDistance = data_.combat.beamMaxDistance * (empowered ? data_.combat.parryCounterBeamRangeScale : 1.0f);
    beam.lifeTicks = 120;
    beam.ignorePlayerAttackId = player_.attack.serial;
    beam.empowered = empowered;
    if (!CollidesCircleWithMap(beam.x, beam.y, beam.radius, /*blockDoors=*/true)) {
        SpawnProjectile(beam);
        EmitSfx(SfxId::SwordBeam);
    }
}

void World::SpawnEnemyArrow(const Enemy& enemy, int sourceInstance, float dirX, float dirY, float speed,
                            int damage) {
    float spawnX = enemy.x + dirX * (enemy.radius + 2.88f);
    float spawnY = enemy.y + dirY * (enemy.radius + 2.88f);
    if (CollidesCircleWithMap(spawnX, spawnY, 2.56f, true)) {
        spawnX = enemy.x;
        spawnY = enemy.y;
    }
    ProjectileSpawnDesc desc;
    desc.faction = ProjectileFaction::Enemy;
    desc.kind = ProjectileKind::Arrow;
    desc.x = spawnX;
    desc.y = spawnY;
    desc.dirX = dirX;
    desc.dirY = dirY;
    desc.speed = speed;
    desc.damage = damage;
    desc.sourceEnemyInstance = sourceInstance;
    SpawnProjectile(desc);
}

void World::UpdateProjectiles() {
    for (size_t i = 0; i < projectiles_.size(); ++i) {
        Projectile& proj = projectiles_[i];
        if (!proj.alive) {
            continue;
        }
        if (proj.lifeTicks <= 0) {
            proj.alive = false;
            continue;
        }
        proj.lifeTicks--;

        // 고속 투사체의 벽·엔티티 터널링을 막기 위해 이동 거리를 서브스텝으로 쪼개 검사한다
        float stepX = PerTick(proj.vx);
        float stepY = PerTick(proj.vy);
        float stepLen = std::sqrt(stepX * stepX + stepY * stepY);
        int subSteps = std::max(1, static_cast<int>(std::ceil(stepLen / 2.4f)));
        float subDx = stepX / static_cast<float>(subSteps);
        float subDy = stepY / static_cast<float>(subSteps);
        float subDist = stepLen / static_cast<float>(subSteps);

        for (int s = 0; s < subSteps; ++s) {
            proj.x += subDx;
            proj.y += subDy;
            proj.distanceTraveled += subDist;
            if (proj.distanceTraveled >= proj.maxDistance) {
                proj.alive = false;
                break;
            }
            if (CollidesCircleWithMap(proj.x, proj.y, proj.radius, /*blockDoors=*/true)) {
                // 플레이어 투사체(검기·화살)는 맞은 항아리·해골 더미를 부수고 사라진다
                if (proj.faction == ProjectileFaction::Player) {
                    BreakTilesInCircle(proj.x, proj.y, proj.radius);
                }
                proj.alive = false;
                break;
            }

            if (proj.faction == ProjectileFaction::Enemy) {
                if (player_.hp > 0 &&
                    Distance(proj.x, proj.y, player_.x, player_.y) <= proj.radius + player_.radius) {
                    IncomingHitResult res = ResolvePlayerIncomingHit(nullptr, -proj.vx, -proj.vy, proj.vx, proj.vy,
                                                                     proj.damage);
                    if (res == IncomingHitResult::Parried) {
                        proj.faction = ProjectileFaction::Player;
                        proj.reflected = true;
                        proj.vx = -proj.vx * data_.combat.reflectedProjectileSpeedScale;
                        proj.vy = -proj.vy * data_.combat.reflectedProjectileSpeedScale;
                        proj.damage += data_.combat.reflectedProjectileDamageBonus;
                        proj.distanceTraveled = 0.0f;
                        proj.lifeTicks = std::max(proj.lifeTicks, 180);
                        const float speed = std::sqrt(proj.vx * proj.vx + proj.vy * proj.vy);
                        const float dirX = speed > 1.6e-3f ? proj.vx / speed : 1.0f;
                        const float dirY = speed > 1.6e-3f ? proj.vy / speed : 0.0f;
                        std::array<loom::Value, 4> evArgs = {{
                            loom::Value::Vec2({proj.x, proj.y}),
                            loom::Value::Vec2({dirX, dirY}),
                            loom::Value::Float(static_cast<double>(speed)),
                            loom::Value::Int(static_cast<int64_t>(proj.damage)),
                        }};
                        NotifyRelics("ProjectileParried", evArgs);
                        break;
                    }
                    if (res == IncomingHitResult::Guarded || res == IncomingHitResult::Hit) {
                        proj.alive = false;
                        break;
                    }
                }
            } else {
                for (Enemy& enemy : enemies_) {
                    if (enemy.dead) {
                        continue;
                    }
                    if (proj.ignorePlayerAttackId != 0 && enemy.lastHitAttackId == proj.ignorePlayerAttackId) {
                        continue;
                    }
                    if (Distance(proj.x, proj.y, enemy.x, enemy.y) <= proj.radius + enemy.radius) {
                        // 스윙과 함께 나간 검기에 맞은 적은 같은 스윙의 근접 스윕에 다시 맞지 않는다
                        if (proj.ignorePlayerAttackId != 0) {
                            enemy.lastHitAttackId = proj.ignorePlayerAttackId;
                        }
                        DamageEnemy(enemy, proj.damage, proj.vx, proj.vy, data_.combat.swordKnockbackSpeed, data_.combat.swordHitstopTicks);
                        if (proj.reflected && enemy.isBoss && !enemy.dead && enemy.hp > 0) {
                            enemy.stunTicks = std::max(enemy.stunTicks, ParryStunTicksOf(enemy));
                            enemy.telegraph = TelegraphKind::None;
                            enemy.move.hasTarget = false;
                            enemy.move.chaseVx = 0.0f;
                            enemy.move.chaseVy = 0.0f;
                            if (auto* sched = runtime_.Scheduler(); sched && enemy.instance >= 0) {
                                sched->SendEvent(enemy.instance, "Parried", {});
                            }
                        }
                        proj.alive = false;
                        break;
                    }
                }
                if (!proj.alive) {
                    break;
                }
            }
        }
    }

    std::erase_if(projectiles_, [](const Projectile& p) { return !p.alive; });
}

void World::DamageEnemy(Enemy& enemy, int damage, float knockDirX, float knockDirY, float knockSpeed,
                        int hitstopTicks) {
    if (enemy.dead || damage <= 0) {
        return;
    }
    const bool lethal = enemy.hp > 0 && enemy.hp <= damage;
    enemy.hp = std::max(0, enemy.hp - damage);
    enemy.hurtFlashTicks = kHurtFlashTicks;
    ApplyEnemyKnockback(enemy, knockDirX, knockDirY, knockSpeed);
    if (hitstopTicks > hitstopTicks_) {
        hitstopTicks_ = hitstopTicks;
    }
    {
        // 불꽃은 맞은 쪽 몸 가장자리(때린 방향의 반대편 둘레)에서 튄다
        const float len = std::sqrt(knockDirX * knockDirX + knockDirY * knockDirY);
        const float nx = len > 1.6e-3f ? knockDirX / len : 0.0f;
        const float ny = len > 1.6e-3f ? knockDirY / len : 0.0f;
        FxEnemyHit(enemy.x - nx * enemy.radius * 0.8f, enemy.y - ny * enemy.radius * 0.8f, knockDirX, knockDirY,
                   hitstopTicks > 0);
    }
    EmitSfx(lethal ? SfxId::EnemyDie : SfxId::EnemyHit);
    if (auto* sched = runtime_.Scheduler(); sched && enemy.instance >= 0) {
        // 체력을 0 으로 만드는 피격은 Hit 대신 Died 하나만 보낸다
        if (lethal) {
            runStats_.kills++;
            sched->SendEvent(enemy.instance, "Died", {});
        } else {
            std::array<loom::Value, 1> args = {loom::Value::Int(damage)};
            sched->SendEvent(enemy.instance, "Hit", args);
        }
    }
}

World::IncomingHitResult World::ResolvePlayerIncomingHit(Enemy* attacker, float shieldDirX, float shieldDirY,
                                                         float knockDirX, float knockDirY, int damage,
                                                         bool unparryable) {
    if (player_.hp <= 0 || godMode_) {
        return IncomingHitResult::Ignored;
    }
    if (player_.IsRollInvuln()) {
        if (!player_.roll.dodgeTriggered) {
            player_.roll.dodgeTriggered = true;
            NotifyRelics("RollDodge");
        }
        return IncomingHitResult::Ignored;
    }

    const bool frontal = IsFrontOfShield(shieldDirX, shieldDirY);
    if (!unparryable && player_.guard.parryTicks > 0 && frontal) {
        OnParrySuccess();
        if (attacker && !attacker->dead) {
            float awayX = attacker->x - player_.x;
            float awayY = attacker->y - player_.y;
            ApplyEnemyKnockback(*attacker, awayX, awayY, data_.combat.parryEnemyKnockbackSpeed, /*fromParry=*/true);
            attacker->stunTicks = std::max(attacker->stunTicks, ParryStunTicksOf(*attacker));
            attacker->telegraph = TelegraphKind::None;
            attacker->move.hasTarget = false;
            attacker->move.chaseVx = 0.0f;
            attacker->move.chaseVy = 0.0f;
            if (auto* sched = runtime_.Scheduler(); sched && attacker->instance >= 0) {
                sched->SendEvent(attacker->instance, "Parried", {});
            }
        }
        EmitSfx(SfxId::ParrySuccess);
        return IncomingHitResult::Parried;
    }

    if (!unparryable && player_.guard.active && frontal) {
        if (!noCooldown_) {
            player_.guard.stamina = std::max(0, player_.guard.stamina - 1);
            player_.guard.staminaRegenTicks = data_.combat.guardStaminaRegenDelayTicks;
        }
        if (player_.guard.stamina == 0) {
            player_.guard.breakTicks = data_.combat.guardBreakStunTicks;
            player_.guard.active = false;
            player_.guard.parryTicks = 0;
            // GuardBroken 이 Died 보다 먼저 가야 플레이어 스크립트가 GuardBreak 를 거쳐 Dead 로 간다
            SendPlayerEvent("GuardBroken");
            ApplyPlayerDamage(data_.combat.guardBreakDamage);
            ApplyPlayerKnockback(knockDirX, knockDirY, data_.combat.hurtKnockbackSpeed);
            hitstopTicks_ = std::max(hitstopTicks_, data_.combat.playerHurtHitstopTicks);
            EmitSfx(SfxId::GuardBreak);
            return IncomingHitResult::Hit;
        }
        player_.guard.flashTicks = kGuardFlashTicks;
        ApplyPlayerKnockback(knockDirX, knockDirY, data_.combat.guardKnockbackSpeed);
        EmitSfx(SfxId::ShieldGuard);
        {
            auto [fx, fy] = DirectionDelta(player_.facing);
            const float reach = player_.radius + 2.4f;
            FxGuard(player_.x + static_cast<float>(fx) * reach, player_.y + static_cast<float>(fy) * reach,
                    static_cast<float>(fx), static_cast<float>(fy));
        }
        return IncomingHitResult::Guarded;
    }

    if (player_.invulnTicks > 0 || damage <= 0) {
        return IncomingHitResult::Ignored;
    }

    ApplyPlayerDamage(damage);
    ApplyPlayerKnockback(knockDirX, knockDirY, data_.combat.hurtKnockbackSpeed);
    hitstopTicks_ = std::max(hitstopTicks_, data_.combat.playerHurtHitstopTicks);
    EmitSfx(SfxId::PlayerHurt);
    return IncomingHitResult::Hit;
}

bool World::ApplyPlayerDamage(int damage) {
    if (godMode_ || player_.hp <= 0 || damage <= 0) {
        return false;
    }
    // 파란 하트가 먼저 받고 남은 피해만 체력에서 뺀다. 방어막으로 막아도 피격 연출·무적·노히트 판정은 같다
    const int absorbed = std::min(player_.shield, damage);
    player_.shield -= absorbed;
    player_.hp = std::max(0, player_.hp - (damage - absorbed));
    player_.hurtFlashTicks = kHurtFlashTicks;
    player_.invulnTicks = kPlayerInvulnTicks;
    roomDamaged_ = true;
    shake_.Add(kShakeMediumPx, kShakeMediumTicks);
    NotifyGameMode("PlayerDamaged");
    NotifyRelics("PlayerDamaged");
    if (player_.hp == 0) {
        SendPlayerEvent("Died");
    }
    return true;
}

bool World::IsFrontOfShield(float towardSourceX, float towardSourceY) const {
    float len = std::sqrt(towardSourceX * towardSourceX + towardSourceY * towardSourceY);
    if (len <= 1.6e-3f) {
        return true;
    }
    auto [fx, fy] = DirectionDelta(player_.facing);
    float dot = (towardSourceX * static_cast<float>(fx) + towardSourceY * static_cast<float>(fy)) / len;
    return dot >= data_.combat.shieldFrontDotMin;
}

void World::OnParrySuccess() {
    runStats_.parries++;
    player_.guard.parryDecayCount = 0;
    player_.guard.parryRecoveryTicks = 0;
    player_.guard.parryFlashTicks = kParryFlashTicks;
    hitstopTicks_ = std::max(hitstopTicks_, data_.combat.parryHitstopTicks);
    {
        auto [fx, fy] = DirectionDelta(player_.facing);
        const float reach = player_.radius + 3.2f;
        FxParry(player_.x + static_cast<float>(fx) * reach, player_.y + static_cast<float>(fy) * reach);
    }
    NotifyGameMode("Parry");
    if (!gameMode_.Holds()) {
        RestoreGuardStamina(1);
        player_.parryCounterTicks = data_.combat.parryCounterTicks;
    }
    NotifyRelics("Parry");
}

void World::ApplyPlayerKnockback(float dirX, float dirY, float speed) {
    auto [fx, fy] = DirectionDelta(player_.facing);
    SetKnockback(player_.knockback.vx, player_.knockback.vy, player_.knockback.ticks, dirX, dirY, -static_cast<float>(fx),
                 -static_cast<float>(fy), speed, data_.combat.knockbackTicks);
}

void World::ApplyEnemyKnockback(Enemy& enemy, float dirX, float dirY, float speed, bool fromParry) {
    auto [fx, fy] = DirectionDelta(player_.facing);
    const float scaledSpeed = speed * (1.0f + player_.mods.knockbackScaleBonus);
    SetKnockback(enemy.knockback.vx, enemy.knockback.vy, enemy.knockback.ticks, dirX, dirY, static_cast<float>(fx),
                 static_cast<float>(fy), scaledSpeed, data_.combat.knockbackTicks);
    enemy.knockback.wallSlamTriggered = false;
    enemy.knockback.fromParry = fromParry;
}

int World::ParryStunTicksOf(const Enemy& enemy) const {
    const EnemyDef* def = data_.FindEnemy(enemy.defId);
    return def && def->parryStunTicks > 0 ? def->parryStunTicks : data_.combat.parryStunTicks;
}

void World::ApplyDirectEnemyDamage(Enemy& enemy, int damage) {
    if (enemy.dead || damage <= 0) {
        return;
    }
    const bool lethal = enemy.hp > 0 && enemy.hp <= damage;
    enemy.hp = std::max(0, enemy.hp - damage);
    enemy.hurtFlashTicks = kHurtFlashTicks;
    EmitSfx(lethal ? SfxId::EnemyDie : SfxId::EnemyHit);
    if (auto* sched = runtime_.Scheduler(); sched && enemy.instance >= 0) {
        if (lethal) {
            runStats_.kills++;
            sched->SendEvent(enemy.instance, "Died", {});
        } else {
            std::array<loom::Value, 1> args = {loom::Value::Int(damage)};
            sched->SendEvent(enemy.instance, "Hit", args);
        }
    }
}

void World::StepEnemyKnockback(Enemy& enemy) {
    if (enemy.knockback.ticks <= 0) {
        return;
    }
    // TryMove 와 같은 조각으로 나눠 움직인다. 처음 막힌 축은 거기서 멈추고, 이 틱에 막힌 축이 있으면 벽 충돌로 본다
    const float dx = PerTick(enemy.knockback.vx);
    const float dy = PerTick(enemy.knockback.vy);
    const int steps = MoveSubsteps(dx, dy, enemy.radius);
    const float sx = dx / static_cast<float>(steps);
    const float sy = dy / static_cast<float>(steps);
    bool hitX = false;
    bool hitY = false;
    float blockedX = enemy.x;
    float blockedY = enemy.y;
    for (int i = 0; i < steps && !(hitX && hitY); ++i) {
        if (sx != 0.0f && !hitX) {
            if (CollidesCircleWithMap(enemy.x + sx, enemy.y, enemy.radius, /*blockDoors=*/true)) {
                hitX = true;
                blockedX = enemy.x + sx;
            } else {
                enemy.x += sx;
            }
        }
        if (sy != 0.0f && !hitY) {
            if (CollidesCircleWithMap(enemy.x, enemy.y + sy, enemy.radius, /*blockDoors=*/true)) {
                hitY = true;
                blockedY = enemy.y + sy;
            } else {
                enemy.y += sy;
            }
        }
    }
    if ((hitX || hitY) && !enemy.knockback.wallSlamTriggered) {
        enemy.knockback.wallSlamTriggered = true;
        // 벽꿍 자리의 항아리·해골 더미는 부서진다. 적은 그대로 벽꿍 피해와 튕김을 받는다
        BreakTilesInCircle(hitX ? blockedX : enemy.x, hitY ? blockedY : enemy.y, enemy.radius);
        hitstopTicks_ = std::max(hitstopTicks_, 3);
        EmitSfx(SfxId::WallSlam);
        FxWallSlam(enemy.x, enemy.y);
        if (hitX) enemy.knockback.vx = -enemy.knockback.vx;
        if (hitY) enemy.knockback.vy = -enemy.knockback.vy;
        enemy.knockback.vx *= 0.35f;
        enemy.knockback.vy *= 0.35f;
        enemy.knockback.ticks = std::min(enemy.knockback.ticks, 5);
        // 패링 넉백이나 기절 중 넉백이 벽에 부딪히면 기절이 늘어난다. 스크립트 기절 상태는 늘어난 끝까지 기다린다
        if (enemy.knockback.fromParry || enemy.stunTicks > 0) {
            enemy.stunTicks += data_.combat.wallSlamStunTicks;
        }
        ApplyDirectEnemyDamage(enemy, 1 + player_.mods.wallSlamDamageBonus);
        return;
    }
    enemy.knockback.vx *= data_.combat.knockbackDecay;
    enemy.knockback.vy *= data_.combat.knockbackDecay;
    enemy.knockback.ticks--;
    if (enemy.knockback.ticks <= 0) {
        enemy.knockback.vx = 0.0f;
        enemy.knockback.vy = 0.0f;
    }
}


void World::StepKnockback(float& x, float& y, float radius, float& vx, float& vy, int& ticks,
                          bool blockDoors) const {
    if (ticks <= 0) {
        return;
    }
    TryMove(x, y, radius, PerTick(vx), PerTick(vy), blockDoors);
    vx *= data_.combat.knockbackDecay;
    vy *= data_.combat.knockbackDecay;
    ticks--;
    if (ticks <= 0) {
        vx = 0.0f;
        vy = 0.0f;
    }
}


}  // namespace game
