// 플레이어 호스트 바인딩. 스탯·유물·장비 조작과 플레이어 동작·대기를 등록한다

#include "WorldInternal.h"

#include <algorithm>
#include <cmath>

namespace game {
using namespace detail;

// 플레이어 스탯·플래그·보정치, 유물·스킬·무기 장착, 플레이어 공격 보조
void World::RegisterPlayerStatHost() {
    auto& host = runtime_.Host();

    host.Bind("SetPlayerStats(maxHp, hp, attackDamage, speed)", [this](int64_t maxHp, int64_t hp, int64_t attackDamage, double speed) {
        if (maxHp > 0) {
            player_.maxHp = static_cast<int>(maxHp);
        }
        if (hp > 0) {
            player_.hp = std::min(player_.maxHp, static_cast<int>(hp));
        }
        if (attackDamage > 0) {
            player_.damage = static_cast<int>(attackDamage);
        }
        if (speed > 0.0) {
            player_.speed = static_cast<float>(speed);
        }
    });

    host.Bind("GrantRelicById(id)", [this](std::string_view id) -> bool {
        return GrantRelic(id);
    });

    host.Enum("PlayerFlag", {{"SpikeImmune", 0}, {"WaterImmune", 1}, {"LavaImmune", 2}});
    host.Enum("PlayerMod", {{"EnemySpikeDamageBonus", 0},
                            {"KnockbackScaleBonus", 1},
                            {"WallSlamDamageBonus", 2},
                            {"RollCooldownScale", 3},
                            {"SkillCooldownScale", 4}});

    host.Bind("SetPlayerFlag(flag, enabled)", [this](int64_t flag, bool enabled) {
        if (flag == 0) {
            player_.mods.spikeImmune = enabled;
        } else if (flag == 1) {
            player_.mods.waterImmune = enabled;
        } else if (flag == 2) {
            player_.mods.lavaImmune = enabled;
        }
    });

    host.Bind("AddPlayerMod(mod, delta)", [this](int64_t mod, double delta) {
        if (mod == 0) {
            player_.mods.enemySpikeDamageBonus += static_cast<int>(std::lround(delta));
        } else if (mod == 1) {
            player_.mods.knockbackScaleBonus += static_cast<float>(delta);
        } else if (mod == 2) {
            player_.mods.wallSlamDamageBonus += static_cast<int>(std::lround(delta));
        } else if (mod == 3) {
            player_.mods.rollCooldownScale += static_cast<float>(delta);
        } else if (mod == 4) {
            player_.mods.skillCooldownScale += static_cast<float>(delta);
        }
    });

    host.Bind("PlayerFacing", [this]() -> loom::Vec2 {
        auto [fx, fy] = DirectionDelta(player_.facing);
        return {static_cast<float>(fx), static_cast<float>(fy)};
    });

    host.Bind("RotateVec2(vec, deg)", [](loom::Vec2 v, double deg) -> loom::Vec2 {
        float rad = static_cast<float>(deg) * (3.14159265f / 180.0f);
        float c = std::cos(rad);
        float s = std::sin(rad);
        return {v.x * c - v.y * s, v.x * s + v.y * c};
    });

    host.Bind("HealPlayer(amount)", [this](int64_t amount) {
        if (player_.hp > 0 && amount > 0) {
            player_.hp = std::min(player_.maxHp, player_.hp + static_cast<int>(amount));
        }
    });

    host.Bind("GrantParryCounter", [this]() { GrantParryCounter(); });

    host.Bind("PlayerShockwave(radius, damage, knockbackSpeed)", [this](double radius, int64_t damage, double knockbackSpeed) {
        if (radius <= 0.0 || damage <= 0) {
            return;
        }
        const float r = static_cast<float>(radius);
        const int dmg = static_cast<int>(damage);
        const float kb = static_cast<float>(knockbackSpeed);
        for (Enemy& enemy : enemies_) {
            if (enemy.dead) {
                continue;
            }
            const float dx = enemy.x - player_.x;
            const float dy = enemy.y - player_.y;
            const float dist = std::sqrt(dx * dx + dy * dy);
            if (dist <= r + enemy.radius) {
                float nx = dist > 1.6e-3f ? dx / dist : 1.0f;
                float ny = dist > 1.6e-3f ? dy / dist : 0.0f;
                if (kb > 0.0f) {
                    ApplyEnemyKnockback(enemy, nx, ny, kb);
                }
                ApplyDirectEnemyDamage(enemy, dmg);
            }
        }
        player_.skillVisualTicks = 10;
        EmitSfx(SfxId::SwordSwing);
    });

    host.Bind("FirePlayerProjectile(pos, dir, speed, damage)", [this](loom::Vec2 pos, loom::Vec2 dir, double speed, int64_t damage) {
        if (speed <= 0.0 || damage <= 0) {
            return;
        }
        ProjectileSpawnDesc desc;
        desc.faction = ProjectileFaction::Player;
        desc.kind = ProjectileKind::Arrow;
        desc.x = pos.x;
        desc.y = pos.y;
        desc.dirX = dir.x;
        desc.dirY = dir.y;
        desc.speed = static_cast<float>(speed);
        desc.radius = 2.56f;
        desc.damage = static_cast<int>(damage);
        desc.maxDistance = 384.0f;
        desc.lifeTicks = 180;
        desc.empowered = true;
        SpawnProjectile(desc);
        EmitSfx(SfxId::SwordBeam);
    });

    host.Bind("DashPlayer(dir, distance)", [this](loom::Vec2 dir, double distance) {
        float len = std::sqrt(dir.x * dir.x + dir.y * dir.y);
        if (len <= 1.6e-3f || distance <= 0.0) {
            return;
        }
        float nx = dir.x / len;
        float ny = dir.y / len;
        constexpr int kSteps = 8;
        float stepDist = static_cast<float>(distance) / static_cast<float>(kSteps);
        for (int i = 0; i < kSteps; ++i) {
            TryMove(player_.x, player_.y, player_.radius, nx * stepDist, ny * stepDist, /*blockDoors=*/false);
        }
    });

    host.Bind("EquipSkill(id)", [this](std::string_view id) -> bool {
        return EquipSkill(id);
    });
    host.Bind("EquipWeapon(id)", [this](std::string_view id) -> bool {
        return EquipWeapon(id);
    });
    host.Bind("PlayerMeleeBox(forwardOffset, range, halfWidth, damageBonus, knockbackScale, lungeTicks, lungeSpeed)",
              [this](double forwardOffset, double range, double halfWidth, int64_t damageBonus,
                     double knockbackScale, int64_t lungeTicks, double lungeSpeed) {
                  PlayerMeleeBox(static_cast<float>(forwardOffset), static_cast<float>(range),
                                 static_cast<float>(halfWidth), static_cast<int>(damageBonus),
                                 static_cast<float>(knockbackScale), static_cast<int>(lungeTicks),
                                 static_cast<float>(lungeSpeed));
              });

    host.Bind("SpawnHeart(pos)", [this](loom::Vec2 pos) {
        if (CurrentRoomOrNull()) {
            heartPickups_.push_back({currentRoomIndex_, pos.x, pos.y, false});
        }
    });
    host.Enum("DropKind", {
        {"ShieldHeart", DropKind::ShieldHeart},
        {"AttackOrb", DropKind::AttackOrb},
        {"SpeedOrb", DropKind::SpeedOrb},
    });
    host.Bind("SpawnDrop(kind, pos)", [this](int64_t kind, loom::Vec2 pos) {
        if (kind < 0 || kind > static_cast<int64_t>(DropKind::SpeedOrb)) {
            return;
        }
        SpawnDrop(static_cast<DropKind>(kind), pos.x, pos.y);
    });
    host.Bind("PlayerShield", [this]() -> int64_t { return player_.shield; });
}

// 플레이어 동작(공격·가드·구르기·차지·스킬)과 그 대기(Wait*)
void World::RegisterPlayerActionHost() {
    auto& host = runtime_.Host();
    auto actors = [this](int instance) { return FindActorByInstance(instance); };

    framework::BindSelf(host, "CanAttack", actors, [](const Actor& actor) -> bool {
        return actor.hp > 0 && actor.attack.cooldownTicks == 0;
    });
    framework::BindSelf(host, "CanRoll", actors, [](const Actor& actor) -> bool {
        return actor.hp > 0 && actor.roll.cooldownTicks == 0 && actor.knockback.ticks == 0 &&
               !actor.IsRolling();
    });
    host.Bind("CanPlayerSkill", [this]() -> bool {
        return player_.hp > 0 && player_.skillCooldownTicks == 0 &&
               data_.FindSkill(player_.equippedSkillId) != nullptr;
    });
    framework::BindSelf(host, "CanGuardCancel", actors, [](const Actor& actor) -> bool {
        return actor.attack.visualTicks <= 5;
    });
    host.Bind("TryPlayerInteract", [this]() -> bool {
        return TryPickupNearbyReward() || TryUseStairs() || TryShopInteract();
    });
    framework::BindSelf(host, "SetMoveScale(scale)", actors, [](Actor& actor, double scale) {
        actor.move.scale = static_cast<float>(scale);
    });
    framework::BindSelf(host, "SetLockFacing(locked)", actors, [](Actor& actor, bool locked) {
        actor.move.lockFacing = locked;
    });
    // 장착 무기의 공격 쿨타임(weapons.json cooldownTicks). 무기 정의가 없으면 combat.json 기본값이다
    host.Bind("WeaponCooldownTicks", [this]() -> int64_t {
        const WeaponDef* wdef = data_.FindWeapon(player_.equippedWeaponId);
        return wdef && wdef->cooldownTicks > 0 ? wdef->cooldownTicks : data_.combat.attackCooldownTicks;
    });
    host.Bind("PlayerBeginAttack(cooldownTicks, visualTicks)", [this](int64_t cooldownTicks, int64_t visualTicks) {
        player_.attack.cooldownTicks =
            cooldownTicks > 0 ? static_cast<int>(cooldownTicks) : data_.combat.attackCooldownTicks;
        player_.attack.visualTicks =
            visualTicks > 0 ? static_cast<int>(visualTicks) : data_.combat.attackVisualTicks;
        player_.attack.serial++;
        EmitSfx(SfxId::SwordSwing);
        NotifyRelics("PlayerAttack");

        const bool counter = player_.parryCounterTicks > 0;
        player_.lastAttackWasCounter = counter;
        if (counter) {
            player_.parryCounterTicks = 0;
        }
        NotifyGameMode("PlayerAttack");
        if (!gameMode_.Holds() && (counter || (player_.hp >= player_.maxHp && player_.maxHp > 0))) {
            FirePlayerSwordBeam(counter);
        }
    });
    // 가드 시작. 연속 입력할수록 패링 창이 줄고(감쇠 횟수는 상한까지), 복구 타이머가 감쇠 횟수를 되돌린다
    framework::BindSelf(host, "BeginGuard", actors, [this](Actor& actor) {
        actor.attack.visualTicks = 0;
        actor.attack.lungeTicks = 0;
        if (&actor == &player_) {
            player_.sweep.ticks = 0;
        }
        actor.guard.parryTicks = ParryWindowForDecay(actor.guard.parryDecayCount, data_.combat) +
                                 (&actor == &player_ ? PlayerParryBonusTicks() : actor.guard.parryWindowBonusTicks);
        actor.guard.parryDecayCount = std::min(actor.guard.parryDecayCount + 1, kMaxParryDecayCount);
        actor.guard.parryRecoveryTicks = data_.combat.parryRecoveryTicks;
        actor.guard.active = true;
        actor.guard.justStarted = true;
    });
    framework::BindSelf(host, "EndGuard", actors, [](Actor& actor) {
        actor.guard.active = false;
        actor.guard.parryTicks = 0;
        actor.guard.justStarted = false;
    });
    // 가드 중에는 회복 대기 시간을 다시 채우고, 가드를 풀고 브레이크 상태가 아닐 때만 대기가 끝날 때마다 한 칸씩 회복한다
    framework::BindSelf(host, "RegenGuardStamina", actors, [this](Actor& actor) {
        if (actor.guard.active) {
            if (actor.guard.stamina < actor.guard.maxStamina) {
                actor.guard.staminaRegenTicks = data_.combat.guardStaminaRegenDelayTicks;
            }
        } else if (actor.guard.breakTicks == 0 && actor.guard.stamina < actor.guard.maxStamina) {
            if (actor.guard.staminaRegenTicks > 0) {
                actor.guard.staminaRegenTicks--;
            }
            if (actor.guard.staminaRegenTicks == 0) {
                actor.guard.stamina++;
                if (actor.guard.stamina < actor.guard.maxStamina) {
                    actor.guard.staminaRegenTicks = data_.combat.guardStaminaRegenDelayTicks;
                }
            }
        }
    });
    // 구르기 시작. 플레이어는 입력 방향, 적은 추적 속도 방향으로 구르고 방향이 없으면 바라보는 방향으로 구른다
    framework::BindSelf(host, "BeginRoll", actors, [this](Actor& actor) {
        actor.attack.visualTicks = 0;
        actor.attack.lungeTicks = 0;
        if (&actor == &player_) {
            player_.sweep.ticks = 0;
        }
        float mx = actor.faction == Faction::Player ? currentInput_.moveX : actor.move.chaseVx;
        float my = actor.faction == Faction::Player ? currentInput_.moveY : actor.move.chaseVy;
        float len = std::sqrt(mx * mx + my * my);
        float rdx = mx;
        float rdy = my;
        if (len > 1e-4f) {
            rdx /= len;
            rdy /= len;
            actor.facing = SnapFacing(rdx, rdy);
        } else {
            auto [fx, fy] = DirectionDelta(actor.facing);
            rdx = static_cast<float>(fx);
            rdy = static_cast<float>(fy);
        }
        actor.roll.dirX = rdx;
        actor.roll.dirY = rdy;
        actor.roll.ticks = actor.roll.durationTicks;
        actor.roll.dodgeTriggered = false;
        actor.guard.active = false;
        actor.guard.parryTicks = 0;
        EmitSfx(SfxId::Roll);
        FxRollDust(actor.x, actor.y + actor.radius * 0.6f, rdx, rdy);
    });
    framework::BindSelf(host, "EndRoll", actors, [this](Actor& actor) {
        CancelRoll(actor);
    });
    host.BindWait("WaitRoll", [this](loom::HostSelf self) -> loom::WaitResult<> {
        const Actor* actor = FindActorByInstance(self.id);
        if (!actor || !actor->IsRolling()) {
            return loom::WaitResult<>::Done();
        }
        int id = self.id;
        return loom::WaitResult<>::Pending(
            [this, id]() {
                const Actor* target = FindActorByInstance(id);
                return !target || !target->IsRolling();
            },
            [this, id]() {
                if (Actor* target = FindActorByInstance(id)) {
                    CancelRoll(*target);
                }
            });
    });
    host.Bind("PlayerCastSkill", [this]() { CastEquippedSkill(); });
    host.Bind("IsAttackHeld", [this]() -> bool { return currentInput_.attackHeld; });
    // 차지 시작. 이동을 combat.chargeMoveSpeedScale 배로 늦추고 바라보기를 고정한다(게걸음)
    host.Bind("BeginCharge", [this]() {
        player_.charge = {true, false, 0};
        player_.move.scale = data_.combat.chargeMoveSpeedScale;
        player_.move.lockFacing = true;
    });
    host.Bind("EndCharge", [this]() { player_.charge = {}; });
    host.Bind("IsChargeReady", [this]() -> bool { return player_.charge.active && player_.charge.ready; });
    // 회전 베기를 열고 판정이 끝날 때까지 기다린다. 도중에 끊기면 판정도 끝낸다
    host.BindWait("WaitSpinAttack", [this]() -> loom::WaitResult<> {
        if (player_.hp <= 0) {
            return loom::WaitResult<>::Done();
        }
        StartPlayerSpin();
        return loom::WaitResult<>::Pending(
            [this]() { return !player_.sweep.radial || player_.sweep.ticks <= 0; },
            [this]() {
                if (player_.sweep.radial) {
                    player_.sweep.ticks = 0;
                }
            });
    });
    host.BindWait("WaitGuardBreak", [this](loom::HostSelf self) -> loom::WaitResult<> {
        const Actor* actor = FindActorByInstance(self.id);
        if (!actor || actor->guard.breakTicks <= 0) {
            return loom::WaitResult<>::Done();
        }
        int id = self.id;
        return loom::WaitResult<>::Pending(
            [this, id]() {
                const Actor* target = FindActorByInstance(id);
                return !target || target->guard.breakTicks <= 0;
            },
            nullptr);
    });
}

}  // namespace game
