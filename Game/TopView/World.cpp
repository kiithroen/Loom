#include "WorldInternal.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

#include "Framework/Profiler.h"
#include "Loom/Compiler.h"

namespace game {
using namespace detail;

World::World() : roomTemplates_(RoomTemplateSet::CreateDefault()) {
    RegisterHost();
    // Enemy 스크립트가 없는 모듈은 쓰지 않는다. 리로드가 실패하면 돌던 모듈·스케줄러를 그대로 둔다
    runtime_.SetModuleCheck([](const loom::Module& module) -> std::optional<std::string> {
        if (module.FindScript("Enemy") < 0) {
            return "Enemy 스크립트가 없다";
        }
        return std::nullopt;
    });
    NewRun(1);
}

bool World::LoadRooms(const std::filesystem::path& dir, std::string& error) {
    RoomTemplateSet next;
    if (!next.LoadDirectory(dir, error)) {
        return false;
    }
    roomTemplates_ = std::move(next);
    ApplyTemplatesToFloor(floor_, roomTemplates_);
    RefreshPedestals();
    RefreshShops();
    if (!unlockAltars_.empty()) {
        PopulateUnlockAltars();
    }
    EnsurePlayerOutsideWalls();
    return true;
}

bool World::LoadRoomUnits(std::span<const RoomTemplateUnit> units, std::string& error) {
    RoomTemplateSet next;
    if (!next.LoadUnits(units, error)) {
        return false;
    }
    roomTemplates_ = std::move(next);
    ApplyTemplatesToFloor(floor_, roomTemplates_);
    RefreshPedestals();
    RefreshShops();
    if (!unlockAltars_.empty()) {
        PopulateUnlockAltars();
    }
    EnsurePlayerOutsideWalls();
    return true;
}

bool World::HasScript(std::string_view name) const {
    const auto* mod = runtime_.Module();
    return mod && mod->FindScript(name) >= 0;
}

bool World::LoadData(const std::filesystem::path& dir, std::string& error) {
    GameData next = GameData::BuiltinDefaults();
    if (!next.LoadDirectory(dir, error)) {
        return false;
    }
    data_ = std::move(next);
    return true;
}

bool World::LoadDataUnits(std::span<const GameDataUnit> units, std::string& error) {
    GameData next = GameData::BuiltinDefaults();
    if (!next.LoadUnits(units, error)) {
        return false;
    }
    data_ = std::move(next);
    return true;
}

void World::SetGameMode(std::string scriptName) {
    gameModeScript_ = std::move(scriptName);
}

void World::SpawnGameMode() {
    auto* sched = runtime_.Scheduler();
    if (!sched || gameModeScript_.empty() || !HasScript(gameModeScript_)) {
        return;
    }
    if (gameModeInstance_ >= 0 && sched->IsAlive(gameModeInstance_)) {
        return;
    }
    loom::SpawnResult spawned = sched->SpawnScript(gameModeScript_, {});
    if (spawned.Ok()) {
        gameModeInstance_ = spawned.instance;
    }
}

// 게임 모드 스크립트 인스턴스가 살아 있을 때만 이벤트를 보낸다
void World::NotifyGameMode(std::string_view eventName, std::span<const loom::Value> args) {
    auto* sched = runtime_.Scheduler();
    if (!sched || gameModeInstance_ < 0 || !sched->IsAlive(gameModeInstance_)) {
        return;
    }
    sched->SendEvent(sched->HandleOf(gameModeInstance_), eventName, args);
}

bool World::SetGameModeField(std::string_view name, loom::Value value) {
    auto* sched = runtime_.Scheduler();
    if (!sched || gameModeInstance_ < 0 || !sched->IsAlive(gameModeInstance_)) {
        return false;
    }
    return sched->SetField(gameModeInstance_, name, value);
}

// 핫 리로드. 새 모듈 로드가 실패하면 돌던 상태를 그대로 두고, 성공하면 던전·플레이어 상태는 유지한 채
// 스크립트 인스턴스(적·유물·플레이어·게임 모드)만 새 모듈로 다시 만든다
bool World::ReloadScripts(const std::filesystem::path& dir, std::string& error) {
    if (!runtime_.LoadDirectory(dir, error, kTickRate)) {
        return false;
    }
    // 새 스케줄러는 인스턴스 번호를 처음부터 다시 매긴다. 옛 번호로 Despawn 하면 새로 띄운 인스턴스를 지우므로
    // 무엇이든 띄우기 전에 들고 있던 번호를 Despawn 없이 모두 버린다
    enemies_.Clear();
    spikeTraps_.Clear();
    npcs_.Clear();
    CloseDialogue();
    roomControllerInstance_ = -1;
    altarInstance_ = -1;
    ClearEnemies();
    gameModeInstance_ = -1;
    player_.instance = -1;
    relicInstances_.fill(-1);
    skillInstance_ = -1;
    lastAttackHitbox_ = {};
    RespawnRelicScripts();
    SpawnPlayerScript();
    SpawnGameMode();
    if (currentRoomIndex_ >= 0 && static_cast<size_t>(currentRoomIndex_) < floor_.rooms.size()) {
        floor_.rooms[static_cast<size_t>(currentRoomIndex_)].doorsLocked = false;
    }
    EnterCurrentRoom();
    return true;
}

bool World::LoadScript(const std::filesystem::path& path, std::string& error) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = "스크립트 파일을 열 수 없다: " + path.string();
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return LoadSource(ss.str(), error);
}

bool World::LoadScripts(const std::filesystem::path& dir, std::string& error) {
    if (!runtime_.LoadDirectory(dir, error, kTickRate)) {
        return false;
    }
    Reset();
    return true;
}

bool World::LoadUnits(std::span<const loom::SourceUnit> units, std::string& error) {
    if (!runtime_.LoadUnits(units, error, kTickRate)) {
        return false;
    }
    Reset();
    return true;
}

bool World::LoadSource(std::string_view source, std::string& error) {
    if (!runtime_.LoadSource(source, error, kTickRate)) {
        return false;
    }
    Reset();
    return true;
}

bool World::LoadBytecode(std::span<const uint8_t> bytes, std::string& error) {
    if (!runtime_.LoadBytecode(bytes, error)) {
        return false;
    }
    Reset();
    return true;
}

void World::PushLog(std::string line) {
    logs_.push_back(std::move(line));
    if (logs_.size() > 8) {
        logs_.erase(logs_.begin());
    }
}

// 고정 틱 한 번의 시뮬레이션. 순서가 결정성과 직결되므로 바꾸지 않는다.
//  1) 방 전환 슬라이드 중이면 전환만 진행한다
//  2) 히트스톱 중이면 입력 에지만 버퍼에 쌓고 틱을 소모한다
//  3) 쿨타임·플래시 타이머 감소 후 플레이어 입력 이벤트를 스크립트로 보내고 물리를 적용한다
//  4) 방 전환 시작 판정, 투사체 갱신, 스크립트 틱(적 AI 포함) 순으로 진행한다
//  5) 적 넉백·돌진·이동 적용, 가시/지형 피해, 하트 회수, 사망 판정을 마지막에 처리한다
void World::Step(const Input& input) {
    if (runState_ == RunState::Playing) {
        runStats_.ticks++;
    }
    // 흔들림은 히트스톱·방 전환 중에도 줄어든다. 파티클은 히트스톱 동안 함께 멈춘다
    if (shake_.ticks > 0) {
        shake_.ticks--;
    }
    if (transition_.active) {
        LOOM_PROFILE_SCOPE("Transition");
        transition_.tick++;
        if (transition_.tick >= transition_.durationTicks) {
            transition_.active = false;
            player_.x = transition_.toX;
            player_.y = transition_.toY;
            EnterCurrentRoom();
        }
        tick_++;
        return;
    }

    if (runState_ != RunState::Playing) {
        runEndTicks_++;
    }

    // 대화창이 열려 있으면 입력은 대화창이 받고 플레이어는 빈 입력으로 멈춘다(누르고 있던 가드는 뗀 것이 된다)
    const bool inDialogue = dialogue_.active;
    if (inDialogue) {
        StepDialogueInput(input);
    }
    const Input activeInput = (runState_ == RunState::Dead || inDialogue) ? Input{} : input;
    const bool prevGuardHeld = player_.prevGuardInput;
    bool risingGuardFromInput = (activeInput.guard && !prevGuardHeld) || activeInput.guardPressed;
    player_.prevGuardInput = activeInput.guard;

    if (hitstopTicks_ > 0) {
        if (activeInput.attack) {
            bufferedAttack_ = true;
        }
        if (risingGuardFromInput) {
            bufferedGuardPress_ = true;
        }
        if (activeInput.roll) {
            bufferedRoll_ = true;
        }
        if (activeInput.skill) {
            bufferedSkill_ = true;
        }
        hitstopTicks_--;
        tick_++;
        return;
    }
    StepParticles();

    bool attackPressed = activeInput.attack || bufferedAttack_;
    bool guardRisingEdge = risingGuardFromInput || bufferedGuardPress_;
    bool rollPressed = activeInput.roll || bufferedRoll_;
    bool skillPressed = activeInput.skill || bufferedSkill_;
    bufferedAttack_ = false;
    bufferedGuardPress_ = false;
    bufferedRoll_ = false;
    bufferedSkill_ = false;

    if (player_.attack.cooldownTicks > 0) player_.attack.cooldownTicks--;
    if (player_.attack.visualTicks > 0) player_.attack.visualTicks--;
    if (noCooldown_) {
        player_.skillCooldownTicks = 0;
        player_.roll.cooldownTicks = 0;
        player_.guard.stamina = player_.guard.maxStamina;
        player_.guard.breakTicks = 0;
    } else {
        if (player_.skillCooldownTicks > 0) player_.skillCooldownTicks--;
        if (player_.roll.cooldownTicks > 0) player_.roll.cooldownTicks--;
    }
    if (player_.skillVisualTicks > 0) player_.skillVisualTicks--;
    if (player_.hurtFlashTicks > 0) player_.hurtFlashTicks--;
    if (player_.guard.flashTicks > 0) player_.guard.flashTicks--;
    if (player_.guard.parryFlashTicks > 0) player_.guard.parryFlashTicks--;
    if (player_.invulnTicks > 0) player_.invulnTicks--;
    if (player_.guard.parryTicks > 0) player_.guard.parryTicks--;
    if (player_.parryCounterTicks > 0) player_.parryCounterTicks--;
    if (player_.guard.breakTicks > 0) {
        player_.guard.breakTicks--;
        if (player_.guard.breakTicks == 0) {
            player_.guard.stamina = player_.guard.maxStamina;
            player_.guard.staminaRegenTicks = 0;
        }
    }
    if (player_.guard.parryRecoveryTicks > 0) {
        player_.guard.parryRecoveryTicks--;
        if (player_.guard.parryRecoveryTicks == 0) {
            player_.guard.parryDecayCount = 0;
        }
    }
    for (Enemy& enemy : enemies_) {
        if (enemy.hurtFlashTicks > 0) enemy.hurtFlashTicks--;
        if (enemy.attackFlashTicks > 0) enemy.attackFlashTicks--;
        if (enemy.telegraph != TelegraphKind::None) enemy.telegraphTicks++;
        if (enemy.stunTicks > 0) enemy.stunTicks--;
        if (enemy.spikeInvulnTicks > 0) enemy.spikeInvulnTicks--;
    }

    float mx = activeInput.moveX;
    float my = activeInput.moveY;
    float len = std::sqrt(mx * mx + my * my);

    auto* sched = runtime_.Scheduler();
    {
        LOOM_PROFILE_SCOPE("Player");
        if (sched && player_.instance >= 0 && sched->IsAlive(player_.instance)) {
            currentInput_ = activeInput;
            if (rollPressed) {
                SendPlayerEvent("Roll");
            }
            if (skillPressed) {
                SendPlayerEvent("Skill");
            }
            if (attackPressed) {
                SendPlayerEvent("Attack");
            }
            if (guardRisingEdge) {
                SendPlayerEvent("GuardDown");
            }
            if (!activeInput.guard && prevGuardHeld) {
                SendPlayerEvent("GuardUp");
            }
            sched->FlushEvents();
            StepPlayerPhysics(activeInput, mx, my, len);
        } else {
            StepPlayerLegacy(activeInput, attackPressed, guardRisingEdge, rollPressed, skillPressed, mx, my, len);
        }
        ResolveNpcOverlap();

        // 근접 스윕 판정은 이동(전진 스텝)을 반영한 위치에서 본다
        StepPlayerMeleeSweep();
        StepPlayerCharge();
    }

    // 2. 열린 문 진입 시 슬라이드 방 전환 시작
    TryStartRoomTransition();
    if (transition_.active) {
        tick_++;
        return;
    }

    // 3. 투사체 이동 및 충돌/반사 처리
    {
        LOOM_PROFILE_SCOPE("Projectiles");
        UpdateProjectiles();
    }

    // 4. 스크립트 틱 실행 (플레이어 + 적 + 유물 + 게임모드)
    {
        LOOM_PROFILE_SCOPE("Script");
        playerDistFieldDirty_ = true;
        for (Enemy& enemy : enemies_) {
            enemy.move.chaseVx = 0.0f;
            enemy.move.chaseVy = 0.0f;
        }
        runtime_.Tick();
        CloseAnsweredDialogue();
    }

    // 6. 적 넉백 및 이동 적용
    {
        LOOM_PROFILE_SCOPE("EnemyMove");
        MoveEnemies();
    }

    // 7. 가시 함정 피격 판정
    {
        LOOM_PROFILE_SCOPE("Hazards");
        UpdateSpikeTraps();
        UpdateHazardTiles();
    }

    // 8. 방 단위 하트 픽업 회수
    {
        LOOM_PROFILE_SCOPE("Pickups");
        if (player_.hp > 0 && player_.hp < player_.maxHp) {
            for (HeartPickup& pickup : heartPickups_) {
                if (pickup.taken || pickup.roomIndex != currentRoomIndex_) {
                    continue;
                }
                if (Distance(player_.x, player_.y, pickup.x, pickup.y) <= 0.7f) {
                    pickup.taken = true;
                    player_.hp = std::min(player_.maxHp, player_.hp + 1);
                    EmitSfx(SfxId::RelicPickup);
                    break;
                }
            }
        }
        UpdateGoldPickups();
        UpdateDropPickups();
    }

    if (attackBufferTicks_ > 0) attackBufferTicks_--;
    if (rollBufferTicks_ > 0) rollBufferTicks_--;
    if (guardBufferTicks_ > 0) guardBufferTicks_--;

    if (player_.hp <= 0 && runState_ == RunState::Playing) {
        runState_ = RunState::Dead;
        runEndTicks_ = 0;
        SendPlayerEvent("Died");
        PushLog("You died.");
        EmitSfx(SfxId::GameOver);
        AwardRunShards();
    }

    tick_++;
}

// 적 넉백 및 이동 적용. 우선순위는 넉백, 기절, 돌진, 목표 이동, 추적 속도 순이다.
// 스크립트 틱 뒤에 불러 이번 틱 스크립트가 정한 돌진·목표·추적 속도를 반영한다
void World::MoveEnemies() {
    auto* sched = runtime_.Scheduler();
    for (Enemy& enemy : enemies_) {
        if (enemy.dead) {
            continue;
        }
        if (enemy.knockback.ticks > 0) {
            enemy.dash.active = false;
            enemy.dash.ticks = 0;
            StepEnemyKnockback(enemy);
            continue;
        }
        if (enemy.stunTicks > 0) {
            enemy.dash.active = false;
            enemy.dash.ticks = 0;
            continue;
        }
        if (enemy.dash.active) {
            float prevX = enemy.x;
            float prevY = enemy.y;
            float nextX = enemy.x + enemy.dash.vx * kDt;
            float nextY = enemy.y + enemy.dash.vy * kDt;
            int pillarTx = -1;
            int pillarTy = -1;
            // 돌진하는 보스가 기둥에 부딪히면 기둥을 바닥으로 바꾸고 피해·대그로기를 준다.
            // 체력이 낮아 치명적이면 사망 처리만 하고 PillarCrash 이벤트는 보내지 않는다
            if (enemy.isBoss &&
                FindCollidingPillar(nextX, nextY, enemy.radius, pillarTx, pillarTy)) {
                if (currentRoomIndex_ >= 0 && static_cast<size_t>(currentRoomIndex_) < floor_.rooms.size()) {
                    floor_.rooms[static_cast<size_t>(currentRoomIndex_)]
                        .tiles[static_cast<size_t>(pillarTy * CurrentRoom().width + pillarTx)] = TileKind::Floor;
                }
                enemy.dash.active = false;
                enemy.dash.ticks = 0;
                enemy.telegraph = TelegraphKind::None;
                enemy.move.hasTarget = false;
                enemy.move.chaseVx = 0.0f;
                enemy.move.chaseVy = 0.0f;
                hitstopTicks_ = std::max(hitstopTicks_, data_.combat.parryHitstopTicks);
                EmitSfx(SfxId::PillarCrash);
                FxPillarCrash(static_cast<float>(pillarTx) + 0.5f, static_cast<float>(pillarTy) + 0.5f);
                const bool lethal = enemy.hp > 0 && enemy.hp <= 2;
                ApplyDirectEnemyDamage(enemy, 2);
                if (!lethal && !enemy.dead) {
                    enemy.stunTicks = std::max(enemy.stunTicks, 132);
                    if (sched && enemy.instance >= 0) {
                        sched->SendEvent(enemy.instance, "PillarCrash", {});
                    }
                }
                continue;
            }
            TryMove(enemy.x, enemy.y, enemy.radius, enemy.dash.vx * kDt, enemy.dash.vy * kDt, /*blockDoors=*/true);
            if (!enemy.dash.hitPlayer && player_.hp > 0 &&
                Distance(enemy.x, enemy.y, player_.x, player_.y) <= enemy.radius + player_.radius + 0.1f) {
                IncomingHitResult res =
                    ResolvePlayerIncomingHit(&enemy, enemy.x - player_.x, enemy.y - player_.y, enemy.dash.vx,
                                             enemy.dash.vy, enemy.dash.damage, enemy.dash.unparryable);
                if (res == IncomingHitResult::Parried || res == IncomingHitResult::Hit ||
                    res == IncomingHitResult::Guarded) {
                    enemy.dash.hitPlayer = true;
                    enemy.dash.active = false;
                    enemy.dash.ticks = 0;
                }
            }
            if (enemy.dash.active) {
                enemy.dash.ticks--;
                if (enemy.dash.ticks <= 0 || Distance(prevX, prevY, enemy.x, enemy.y) < 1e-4f) {
                    enemy.dash.active = false;
                    enemy.dash.ticks = 0;
                }
            }
            continue;
        }
        float enemySpeedScale = 1.0f;
        TileKind underEnemy = CurrentRoom().TileAt(static_cast<int>(std::floor(enemy.x)),
                                                     static_cast<int>(std::floor(enemy.y)));
        if (underEnemy == TileKind::Water) {
            const EnemyDef* edef = data_.FindEnemy(enemy.defId);
            if (!edef || !edef->ignoresWater) {
                enemySpeedScale = 0.65f;
            }
        }
        if (enemy.move.hasTarget) {
            float dx = enemy.move.targetX - enemy.x;
            float dy = enemy.move.targetY - enemy.y;
            float dist = std::sqrt(dx * dx + dy * dy);
            float step = enemy.move.speed * enemySpeedScale * kDt;
            if (dist <= std::max(kArrivalEpsilon, step)) {
                TryMove(enemy.x, enemy.y, enemy.radius, dx, dy, /*blockDoors=*/true);
                enemy.move.hasTarget = false;
                enemy.move.arrived = true;
            } else {
                float prevX = enemy.x;
                float prevY = enemy.y;
                TryMove(enemy.x, enemy.y, enemy.radius, (dx / dist) * step, (dy / dist) * step, /*blockDoors=*/true);
                if (Distance(prevX, prevY, enemy.x, enemy.y) < 1e-4f) {
                    enemy.move.hasTarget = false;
                    enemy.move.arrived = true;
                }
            }
        } else if (std::abs(enemy.move.chaseVx) > 1e-4f || std::abs(enemy.move.chaseVy) > 1e-4f) {
            TryMove(enemy.x, enemy.y, enemy.radius, enemy.move.chaseVx * enemySpeedScale * kDt,
                    enemy.move.chaseVy * enemySpeedScale * kDt, /*blockDoors=*/true);
        }
    }
}

void World::UpdateHazardTiles() {
    const DungeonRoom& room = CurrentRoom();
    if (!godMode_ && player_.hp > 0 && !player_.IsRollInvuln() && player_.invulnTicks <= 0 && !player_.mods.lavaImmune) {
        int ptx = static_cast<int>(std::floor(player_.x));
        int pty = static_cast<int>(std::floor(player_.y));
        if (room.TileAt(ptx, pty) == TileKind::Lava) {
            ApplyPlayerDamage(1);
            EmitSfx(SfxId::PlayerHurt);
        }
    }

    for (Enemy& enemy : enemies_) {
        if (enemy.dead || enemy.spikeInvulnTicks > 0) {
            continue;
        }
        const EnemyDef* edef = data_.FindEnemy(enemy.defId);
        if (edef && edef->ignoresLava) {
            continue;
        }
        int etx = static_cast<int>(std::floor(enemy.x));
        int ety = static_cast<int>(std::floor(enemy.y));
        if (room.TileAt(etx, ety) == TileKind::Lava) {
            enemy.spikeInvulnTicks = 45;
            ApplyDirectEnemyDamage(enemy, 1);
        }
    }
}

void World::UpdateSpikeTraps() {
    if (!godMode_ && player_.hp > 0 && player_.invulnTicks == 0 && !player_.IsRollInvuln() && !player_.mods.spikeImmune) {
        for (const SpikeTrap& trap : spikeTraps_) {
            if (trap.phase != SpikePhase::Active) {
                continue;
            }
            float minX = static_cast<float>(trap.tx) + 0.15f;
            float maxX = static_cast<float>(trap.tx) + 0.85f;
            float minY = static_cast<float>(trap.ty) + 0.15f;
            float maxY = static_cast<float>(trap.ty) + 0.85f;
            float closestX = std::clamp(player_.x, minX, maxX);
            float closestY = std::clamp(player_.y, minY, maxY);
            float dx = player_.x - closestX;
            float dy = player_.y - closestY;
            if (dx * dx + dy * dy < player_.radius * player_.radius) {
                ApplyPlayerDamage(1);
                ApplyPlayerKnockback(dx, dy, data_.combat.hurtKnockbackSpeed * 0.7f);
                hitstopTicks_ = std::max(hitstopTicks_, data_.combat.playerHurtHitstopTicks);
                EmitSfx(SfxId::PlayerHurt);
                break;
            }
        }
    }

    const int enemySpikeDmg = 1 + player_.mods.enemySpikeDamageBonus;
    for (Enemy& enemy : enemies_) {
        if (enemy.dead || enemy.spikeInvulnTicks > 0) {
            continue;
        }
        for (const SpikeTrap& trap : spikeTraps_) {
            if (trap.phase != SpikePhase::Active) {
                continue;
            }
            float minX = static_cast<float>(trap.tx) + 0.15f;
            float maxX = static_cast<float>(trap.tx) + 0.85f;
            float minY = static_cast<float>(trap.ty) + 0.15f;
            float maxY = static_cast<float>(trap.ty) + 0.85f;
            float closestX = std::clamp(enemy.x, minX, maxX);
            float closestY = std::clamp(enemy.y, minY, maxY);
            float dx = enemy.x - closestX;
            float dy = enemy.y - closestY;
            if (dx * dx + dy * dy < enemy.radius * enemy.radius) {
                enemy.spikeInvulnTicks = 30;
                DamageEnemy(enemy, enemySpikeDmg, dx, dy, data_.combat.swordKnockbackSpeed * 0.5f, 0);
                break;
            }
        }
    }
}

void World::EmitSfx(SfxId sfx) { sfxEvents_.push_back(sfx); }

std::vector<SfxId> World::ConsumeSfxEvents() {
    std::vector<SfxId> out;
    out.swap(sfxEvents_);
    return out;
}

}  // namespace game
