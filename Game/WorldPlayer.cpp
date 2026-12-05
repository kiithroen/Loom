// 플레이어 틱. 플레이어 스크립트 수명과 이벤트, 이동·구르기 물리, 스킬 시전, 플레이어 상태 조작을 맡는다

#include "WorldInternal.h"

#include <algorithm>
#include <cmath>

namespace game {
using namespace detail;

void World::SpawnPlayerScript() {
    auto* sched = runtime_.Scheduler();
    if (!sched) {
        return;
    }
    if (player_.instance >= 0 && sched->IsAlive(player_.instance)) {
        sched->Despawn(player_.instance);
    }
    player_.instance = -1;

    std::string_view scriptName;
    if (const WeaponDef* wdef = data_.FindWeapon(player_.equippedWeaponId); wdef && HasScript(wdef->script)) {
        scriptName = wdef->script;
    } else if (HasScript("Player")) {
        scriptName = "Player";
    }
    if (scriptName.empty()) {
        return;
    }
    loom::SpawnResult spawned = sched->SpawnScript(scriptName, {});
    if (spawned.Ok()) {
        player_.instance = spawned.instance;
    }
}

void World::SendPlayerEvent(std::string_view eventName) {
    if (auto* sched = runtime_.Scheduler(); sched && player_.instance >= 0 && sched->IsAlive(player_.instance)) {
        sched->SendEvent(player_.instance, eventName, {});
    }
}

void World::RestoreGuardStamina(int amount) {
    if (amount > 0) {
        player_.guard.stamina = std::min(player_.guard.maxStamina, player_.guard.stamina + amount);
    }
}

void World::SetPlayerPosition(float x, float y) {
    player_.x = x;
    player_.y = y;
}

void World::SetPlayerHp(int hp) {
    player_.hp = std::clamp(hp, 0, player_.maxHp);
}

void World::SetPlayerMaxHp(int maxHp) {
    player_.maxHp = std::max(1, maxHp);
    if (player_.hp > player_.maxHp) {
        player_.hp = player_.maxHp;
    }
}

void World::SetNoCooldown(bool enabled) {
    noCooldown_ = enabled;
    if (enabled) {
        player_.skillCooldownTicks = 0;
        player_.roll.cooldownTicks = 0;
        player_.guard.stamina = player_.guard.maxStamina;
        player_.guard.breakTicks = 0;
    }
}

// 이미 더 긴 반격 창이 열려 있으면 줄이지 않는다
void World::GrantParryCounter() {
    player_.parryCounterTicks = std::max(player_.parryCounterTicks, data_.combat.parryCounterTicks);
}

std::string_view World::PlayerStateName() const {
    const auto* sched = runtime_.Scheduler();
    if (!sched || player_.instance < 0 || !sched->IsAlive(player_.instance)) {
        return "-";
    }
    return sched->StateNameOf(player_.instance);
}

std::string_view World::PlayerScriptName() const {
    const auto* sched = runtime_.Scheduler();
    if (!sched || player_.instance < 0 || !sched->IsAlive(player_.instance)) {
        return "-";
    }
    return sched->ScriptNameOf(player_.instance);
}

loom::ObjectHandle World::PlayerHandle() const {
    const auto* sched = runtime_.Scheduler();
    if (!sched || player_.instance < 0 || !sched->IsAlive(player_.instance)) {
        return {};
    }
    return sched->HandleOf(player_.instance);
}

void World::StepPlayerPhysics(const Input& /*activeInput*/, float mx, float my, float len) {
    const bool playerAlive = player_.hp > 0;
    const bool guardBroken = player_.guard.breakTicks > 0;
    if (playerAlive) {
        if (player_.IsRolling()) {
            float rollSpeed = player_.speed * (player_.IsRollInvuln() ? data_.combat.rollSpeedScale : data_.combat.rollRecoverySpeedScale);
            MovePlayer(player_.roll.dirX * rollSpeed * kDt, player_.roll.dirY * rollSpeed * kDt);
            player_.roll.ticks--;
            if (player_.roll.ticks == 0) {
                FinishPlayerRoll();
            }
        } else {
            const bool lockFacing = player_.move.lockFacing && !player_.guard.justStarted;
            player_.guard.justStarted = false;
            if (!lockFacing && len > 1e-4f) {
                player_.facing = SnapFacing(mx, my);
            }
            if (player_.knockback.ticks > 0) {
                player_.attack.lungeTicks = 0;
                StepKnockback(player_.x, player_.y, player_.radius, player_.knockback.vx, player_.knockback.vy,
                              player_.knockback.ticks);
            } else if (player_.attack.lungeTicks > 0) {
                TryMove(player_.x, player_.y, player_.radius, player_.attack.lungeVx * kDt,
                        player_.attack.lungeVy * kDt);
                player_.attack.lungeTicks--;
            } else if (!guardBroken && player_.move.scale > 0.0f && len > 1e-4f) {
                if (len > 1.0f) {
                    mx /= len;
                    my /= len;
                }
                float moveSpeed = player_.speed * player_.move.scale;
                TileKind underPlayer = CurrentRoom().TileAt(static_cast<int>(std::floor(player_.x)),
                                                              static_cast<int>(std::floor(player_.y)));
                if (underPlayer == TileKind::Water && !player_.mods.waterImmune) {
                    moveSpeed *= 0.55f;
                }
                MovePlayer(mx * moveSpeed * kDt, my * moveSpeed * kDt);
            }
        }
    } else if (player_.knockback.ticks > 0) {
        StepKnockback(player_.x, player_.y, player_.radius, player_.knockback.vx, player_.knockback.vy,
                      player_.knockback.ticks);
    }
}

void World::StepPlayerLegacy(const Input& activeInput, bool attackPressed, bool guardRisingEdge, bool rollPressed,
                             bool skillPressed, float mx, float my, float len) {
    const bool playerAlive = player_.hp > 0;
    const bool guardBroken = player_.guard.breakTicks > 0;

    if (attackPressed) {
        attackBufferTicks_ = kInputBufferTicks;
    }
    if (rollPressed) {
        rollBufferTicks_ = kInputBufferTicks;
    }
    if (guardRisingEdge) {
        guardBufferTicks_ = kInputBufferTicks;
    }

    const bool wantRoll = rollPressed || rollBufferTicks_ > 0;
    if (playerAlive && !guardBroken && wantRoll && !player_.IsRolling() && player_.roll.cooldownTicks == 0 &&
        player_.knockback.ticks == 0) {
        rollBufferTicks_ = 0;
        player_.attack.visualTicks = 0;
        player_.attack.lungeTicks = 0;
        player_.sweep.ticks = 0;
        float rdx = mx;
        float rdy = my;
        if (len > 1e-4f) {
            rdx /= len;
            rdy /= len;
            player_.facing = SnapFacing(rdx, rdy);
        } else {
            auto [fx, fy] = DirectionDelta(player_.facing);
            rdx = static_cast<float>(fx);
            rdy = static_cast<float>(fy);
        }
        player_.roll.dirX = rdx;
        player_.roll.dirY = rdy;
        player_.roll.ticks = player_.roll.durationTicks;
        player_.roll.dodgeTriggered = false;
        player_.guard.active = false;
        player_.guard.parryTicks = 0;
        EmitSfx(SfxId::Roll);
        FxRollDust(player_.x, player_.y + player_.radius * 0.6f, rdx, rdy);
    }

    if (skillPressed && playerAlive && !guardBroken && !player_.IsRolling() && player_.skillCooldownTicks == 0) {
        CastEquippedSkill();
    }

    const bool wantAttack = attackPressed || attackBufferTicks_ > 0;
    const bool startedAttackThisTick =
        playerAlive && !guardBroken && !player_.IsRolling() && wantAttack && player_.attack.cooldownTicks == 0;
    if (startedAttackThisTick) {
        attackBufferTicks_ = 0;
    }
    const bool wasGuarding = player_.guard.active;

    const bool wantGuardEdge = guardRisingEdge || (guardBufferTicks_ > 0 && activeInput.guard);
    if (playerAlive && !guardBroken && !player_.IsRolling() && !startedAttackThisTick &&
        player_.attack.visualTicks <= 5) {
        if (wantGuardEdge) {
            guardBufferTicks_ = 0;
            player_.attack.visualTicks = 0;
            player_.attack.lungeTicks = 0;
            player_.sweep.ticks = 0;
            player_.guard.parryTicks =
                ParryWindowForDecay(player_.guard.parryDecayCount, data_.combat) + player_.guard.parryWindowBonusTicks;
            player_.guard.parryDecayCount = std::min(player_.guard.parryDecayCount + 1, kMaxParryDecayCount);
            player_.guard.parryRecoveryTicks = data_.combat.parryRecoveryTicks;
        }
        player_.guard.active = activeInput.guard;
    } else {
        player_.guard.active = false;
        if (startedAttackThisTick || player_.IsRolling() || guardBroken) {
            player_.guard.parryTicks = 0;
        }
    }

    if (player_.guard.active) {
        if (player_.guard.stamina < player_.guard.maxStamina) {
            player_.guard.staminaRegenTicks = data_.combat.guardStaminaRegenDelayTicks;
        }
    } else if (!guardBroken && player_.guard.stamina < player_.guard.maxStamina) {
        if (player_.guard.staminaRegenTicks > 0) {
            player_.guard.staminaRegenTicks--;
        }
        if (player_.guard.staminaRegenTicks == 0) {
            player_.guard.stamina++;
            if (player_.guard.stamina < player_.guard.maxStamina) {
                player_.guard.staminaRegenTicks = data_.combat.guardStaminaRegenDelayTicks;
            }
        }
    }

    if (playerAlive) {
        if (player_.IsRolling()) {
            float rollSpeed = player_.speed * (player_.IsRollInvuln() ? data_.combat.rollSpeedScale : data_.combat.rollRecoverySpeedScale);
            MovePlayer(player_.roll.dirX * rollSpeed * kDt, player_.roll.dirY * rollSpeed * kDt);
            player_.roll.ticks--;
            if (player_.roll.ticks == 0) {
                FinishPlayerRoll();
            }
        } else {
            const bool lockFacing = (!startedAttackThisTick && player_.attack.visualTicks > 0) ||
                                    (player_.guard.active && wasGuarding && !guardRisingEdge);
            if (!lockFacing && len > 1e-4f) {
                player_.facing = SnapFacing(mx, my);
            }
            if (player_.knockback.ticks > 0) {
                player_.attack.lungeTicks = 0;
                StepKnockback(player_.x, player_.y, player_.radius, player_.knockback.vx, player_.knockback.vy,
                              player_.knockback.ticks);
            } else if (player_.attack.lungeTicks > 0) {
                TryMove(player_.x, player_.y, player_.radius, player_.attack.lungeVx * kDt,
                        player_.attack.lungeVy * kDt);
                player_.attack.lungeTicks--;
            } else if (!guardBroken && len > 1e-4f) {
                if (len > 1.0f) {
                    mx /= len;
                    my /= len;
                }
                float moveSpeed = player_.speed * (player_.guard.active ? data_.combat.guardMoveSpeedScale : 1.0f);
                TileKind underPlayer = CurrentRoom().TileAt(static_cast<int>(std::floor(player_.x)),
                                                              static_cast<int>(std::floor(player_.y)));
                if (underPlayer == TileKind::Water && !player_.mods.waterImmune) {
                    moveSpeed *= 0.55f;
                }
                MovePlayer(mx * moveSpeed * kDt, my * moveSpeed * kDt);
            }
        }
    } else if (player_.knockback.ticks > 0) {
        StepKnockback(player_.x, player_.y, player_.radius, player_.knockback.vx, player_.knockback.vy,
                      player_.knockback.ticks);
    }

    if (startedAttackThisTick) {
        if (!TryPickupNearbyRelic() && !TryPickupNearbySkill() && !TryPickupNearbyWeapon() && !TryUseStairs()) {
            PerformPlayerAttack();
        }
    }
}

void World::FinishPlayerRoll() {
    player_.roll.ticks = 0;
    const float rollScale = std::max(0.3f, 1.0f + player_.mods.rollCooldownScale);
    player_.roll.cooldownTicks =
        std::max(1, static_cast<int>(std::lround(static_cast<float>(data_.combat.rollCooldownTicks) * rollScale)));
}

void World::CancelRoll(Actor& actor) {
    if (!actor.IsRolling()) {
        return;
    }
    if (&actor == &player_) {
        FinishPlayerRoll();
    } else {
        actor.roll.ticks = 0;
    }
}

void World::CastEquippedSkill() {
    const SkillDef* sdef = data_.FindSkill(player_.equippedSkillId);
    auto* sched = runtime_.Scheduler();
    if (!sdef || !HasScript(sdef->script) || !sched) {
        return;
    }
    if (skillInstance_ >= 0 && sched->IsAlive(skillInstance_)) {
        sched->Despawn(skillInstance_);
    }
    loom::SpawnResult spawned = sched->SpawnScript(sdef->script, {});
    if (spawned.Ok()) {
        skillInstance_ = spawned.instance;
    }
    const float skillScale = std::max(0.3f, 1.0f + player_.mods.skillCooldownScale);
    player_.skillCooldownTicks =
        std::max(1, static_cast<int>(std::lround(static_cast<float>(sdef->cooldownTicks) * skillScale)));
    // HUD 의 쿨타임 비율이 1 을 넘지 않도록 보정된 쿨타임을 최대값으로 둔다
    player_.skillMaxCooldownTicks = player_.skillCooldownTicks;
}

}  // namespace game
