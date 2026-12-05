// 런·층·방 진행. 새 런 초기화, 방 입장과 정리, 계단·층 전환, 보스 층 클리어, 디버그용 방·층 이동을 맡는다

#include "WorldInternal.h"

#include <array>

namespace game {
using namespace detail;

void World::NewRun(uint64_t seed) {
    seed_ = seed;
    Reset();
}

// 시드로 1층부터 런을 다시 시작한다. 스크립트 모듈은 유지하고 스케줄러와 모든 런 상태를 초기화한다
void World::Reset() {
    ClearEnemies();
    logs_.clear();
    sfxEvents_.clear();
    tick_ = 0;
    hitstopTicks_ = 0;
    shake_ = {};
    particles_ = {};
    nextParticle_ = 0;
    fxRng_ = 1;
    bufferedAttack_ = false;
    bufferedGuardPress_ = false;
    bufferedRoll_ = false;
    bufferedSkill_ = false;
    attackBufferTicks_ = 0;
    rollBufferTicks_ = 0;
    guardBufferTicks_ = 0;
    random_->Reset();  // 같은 입력이면 리셋 뒤에도 같은 수열이 나와야 한다
    for (std::string& slot : relicSlots_) {
        slot.clear();
    }
    relicInstances_.fill(-1);
    skillInstance_ = -1;
    lastAttackHitbox_ = {};
    heartPickups_.clear();
    skillPedestals_.clear();
    weaponPedestals_.clear();
    stairs_ = {};
    floorNumber_ = 1;
    roomDamaged_ = false;
    runState_ = RunState::Playing;
    runEndTicks_ = 0;

    floor_ = GenerateDungeonFloor(seed_, roomTemplates_, floorNumber_);
    PopulatePedestals();
    currentRoomIndex_ = floor_.startRoom;
    transition_ = {};
    player_ = Player{};
    player_.hp = data_.combat.playerMaxHp;
    player_.maxHp = data_.combat.playerMaxHp;
    player_.speed = data_.combat.playerSpeed;
    player_.radius = data_.combat.playerRadius;
    player_.damage = data_.combat.playerAttackDamage;
    player_.attackRange = data_.combat.playerAttackRange;
    player_.guard.stamina = data_.combat.playerGuardStamina;
    player_.guard.maxStamina = data_.combat.playerGuardStamina;
    player_.roll.durationTicks = data_.combat.rollDurationTicks;
    player_.roll.iFrameTicks = data_.combat.rollIFrameTicks;
    EquipSkill(data_.combat.defaultSkill);
    ApplyCurrentRoomSpawn();

    std::string err;
    runtime_.ResetScheduler(&err);
    gameModeInstance_ = -1;
    EquipWeapon(data_.combat.defaultWeapon);
    PopulateStartWeapons();  // 장착한 기본 무기를 빼고 놓아야 하므로 EquipWeapon 뒤에 둔다
    SpawnGameMode();
    EnterCurrentRoom();
}

void World::ApplyCurrentRoomSpawn() {
    const DungeonRoom& room = CurrentRoom();
    if (room.hasPlayerSpawn) {
        player_.x = room.playerSpawnX;
        player_.y = room.playerSpawnY;
    } else {
        player_.x = static_cast<float>(room.width) * 0.5f;
        player_.y = static_cast<float>(room.height) * 0.5f;
    }
    EnsurePlayerOutsideWalls();
}

// 현재 방 진입 시 가시 함정과 방 연출(CombatRoom/BossRoom) 스크립트 인스턴스를 만든다.
// 가시는 홀짝 순서로 반 초 어긋나게 시작해 한꺼번에 솟지 않게 한다
void World::EnterCurrentRoom() {
    roomDamaged_ = false;
    auto* sched = runtime_.Scheduler();
    if (!sched || currentRoomIndex_ < 0 || static_cast<size_t>(currentRoomIndex_) >= floor_.rooms.size()) {
        return;
    }
    const DungeonRoom& room = floor_.rooms[static_cast<size_t>(currentRoomIndex_)];

    if (!room.spikes.empty() && HasScript("SpikeTrap")) {
        for (size_t i = 0; i < room.spikes.size(); ++i) {
            const TileCoord& coord = room.spikes[i];
            int delayTicks = static_cast<int>((i % 2) * (kTickRate / 2));
            std::array<loom::FieldInit, 1> fields = {{{"_initialDelayTicks", loom::Value::Int(delayTicks)}}};
            loom::SpawnResult spawned = sched->SpawnScript("SpikeTrap", fields);
            if (!spawned.Ok()) {
                continue;
            }
            int spikeIndex = static_cast<int>(spikeTraps_.size());
            size_t inst = static_cast<size_t>(spawned.instance);
            if (inst >= instanceToSpike_.size()) {
                instanceToSpike_.resize(inst + 1, -1);
            }
            instanceToSpike_[inst] = spikeIndex;
            spikeTraps_.push_back({spawned.instance, coord.x, coord.y, SpikePhase::Retracted});
        }
    }

    if (room.type == RoomType::Combat && !room.cleared && HasScript("CombatRoom")) {
        loom::SpawnResult spawned = sched->SpawnScript("CombatRoom", {});
        if (spawned.Ok()) {
            roomControllerInstance_ = spawned.instance;
        }
    } else if (room.type == RoomType::Boss && !room.cleared && HasScript("BossRoom")) {
        loom::SpawnResult spawned = sched->SpawnScript("BossRoom", {});
        if (spawned.Ok()) {
            roomControllerInstance_ = spawned.instance;
        }
    }
    NotifyGameMode("RoomEntered");
}

void World::ClearEnemies() {
    if (auto* sched = runtime_.Scheduler()) {
        for (const Enemy& enemy : enemies_) {
            if (enemy.instance >= 0 && sched->IsAlive(enemy.instance)) {
                sched->Despawn(enemy.instance);
            }
        }
        for (const SpikeTrap& trap : spikeTraps_) {
            if (trap.instance >= 0 && sched->IsAlive(trap.instance)) {
                sched->Despawn(trap.instance);
            }
        }
        if (roomControllerInstance_ >= 0 && sched->IsAlive(roomControllerInstance_)) {
            sched->Despawn(roomControllerInstance_);
        }
    }
    enemies_.clear();
    instanceToEnemy_.clear();
    spikeTraps_.clear();
    instanceToSpike_.clear();
    roomControllerInstance_ = -1;
    projectiles_.clear();
    hitstopTicks_ = 0;
}

bool World::IsNearStairs() const {
    if (!stairs_.active || stairs_.roomIndex != currentRoomIndex_) {
        return false;
    }
    float d = Distance(player_.x, player_.y, static_cast<float>(stairs_.tx) + 0.5f,
                       static_cast<float>(stairs_.ty) + 0.5f);
    return d <= kRelicPickupRange;
}

bool World::TryUseStairs() {
    if (!IsNearStairs()) {
        return false;
    }
    AdvanceToNextFloor();
    player_.attack.cooldownTicks = 12;
    EmitSfx(SfxId::RoomTransition);
    return true;
}

void World::AdvanceToNextFloor() {
    if (floorNumber_ >= kMaxFloors) {
        return;
    }
    EnterFloor(floorNumber_ + 1);
}

void World::EnterFloor(int floorNumber) {
    floorNumber_ = floorNumber;
    ClearEnemies();
    projectiles_.clear();
    pedestals_.clear();
    skillPedestals_.clear();
    weaponPedestals_.clear();
    heartPickups_.clear();
    stairs_ = {};
    hitstopTicks_ = 0;
    particles_ = {};
    shake_ = {};
    transition_ = {};
    ResetPlayerTransientState();
    if (player_.guard.breakTicks > 0) {
        player_.guard.breakTicks = 0;
        player_.guard.stamina = player_.guard.maxStamina;
        player_.guard.staminaRegenTicks = 0;
    }
    runState_ = RunState::Playing;
    runEndTicks_ = 0;

    uint64_t nextSeed = seed_ ^ (0x9E3779B97F4A7C15ULL * static_cast<uint64_t>(floorNumber_));
    floor_ = GenerateDungeonFloor(nextSeed, roomTemplates_, floorNumber_);
    PopulatePedestals();
    currentRoomIndex_ = floor_.startRoom;
    ApplyCurrentRoomSpawn();
    EnterCurrentRoom();
}

void World::TriggerVictory() {
    if (runState_ == RunState::Playing) {
        runState_ = RunState::Victory;
        runEndTicks_ = 0;
        EmitSfx(SfxId::Victory);
    }
}

void World::OpenFloorStairs() {
    const DungeonRoom& room = CurrentRoom();
    auto isClearFloor = [&](int tx, int ty) {
        if (tx <= 1 || tx >= room.width - 2 || ty <= 1 || ty >= room.height - 2) {
            return false;
        }
        TileKind t = room.TileAt(tx, ty);
        return t == TileKind::Floor || t == TileKind::Water;
    };

    int stairsTx = room.width / 2;
    int stairsTy = room.height / 2 - 1;
    if (!isClearFloor(stairsTx, stairsTy)) {
        for (int ty = 2; ty < room.height - 2; ++ty) {
            for (int tx = 2; tx < room.width - 2; ++tx) {
                if (isClearFloor(tx, ty)) {
                    stairsTx = tx;
                    stairsTy = ty;
                    ty = room.height;
                    break;
                }
            }
        }
    }
    stairs_ = {currentRoomIndex_, stairsTx, stairsTy, true};
    PushLog("Floor cleared! Stairs opened.");
}

// 보스 층 클리어의 유일한 보상 경로다. BossRoom 스크립트(MarkFloorCleared)와 디버그 강제 클리어가 함께 쓴다
void World::OnBossFloorCleared() {
    if (floorNumber_ >= kMaxFloors) {
        TriggerVictory();
        return;
    }
    OpenFloorStairs();
    heartPickups_.push_back({currentRoomIndex_, static_cast<float>(stairs_.tx) - 1.0f + 0.5f,
                             static_cast<float>(stairs_.ty) + 1.5f, false});
    heartPickups_.push_back({currentRoomIndex_, static_cast<float>(stairs_.tx) + 1.0f + 0.5f,
                             static_cast<float>(stairs_.ty) + 1.5f, false});
    SpawnSkillReward();
    SpawnWeaponReward();
}

void World::KillAllEnemies() {
    for (Enemy& enemy : enemies_) {
        if (!enemy.dead) {
            enemy.hp = 0;
            enemy.dead = true;
            if (auto* sched = runtime_.Scheduler(); sched && enemy.instance >= 0 && sched->IsAlive(enemy.instance)) {
                sched->Despawn(enemy.instance);
            }
        }
    }
}

void World::SetDoorsLocked(bool locked) {
    if (currentRoomIndex_ >= 0 && static_cast<size_t>(currentRoomIndex_) < floor_.rooms.size()) {
        floor_.rooms[static_cast<size_t>(currentRoomIndex_)].doorsLocked = locked;
    }
}

// 방을 즉시 클리어한다. 방 컨트롤러 스크립트를 먼저 없애 컨트롤러가 전멸을 보고 보상을 한 번 더 만들거나
// 막 들어온 방에 적을 스폰하지 않게 한다
void World::ForceClearRoom() {
    if (auto* sched = runtime_.Scheduler(); sched && roomControllerInstance_ >= 0 && sched->IsAlive(roomControllerInstance_)) {
        sched->Despawn(roomControllerInstance_);
    }
    roomControllerInstance_ = -1;
    KillAllEnemies();
    if (currentRoomIndex_ >= 0 && static_cast<size_t>(currentRoomIndex_) < floor_.rooms.size()) {
        DungeonRoom& room = floor_.rooms[static_cast<size_t>(currentRoomIndex_)];
        room.cleared = true;
        room.doorsLocked = false;
        if (room.type == RoomType::Boss) {
            OnBossFloorCleared();
        }
    }
}

bool World::TeleportToRoom(int roomIndex) {
    if (roomIndex < 0 || static_cast<size_t>(roomIndex) >= floor_.rooms.size()) {
        return false;
    }
    ClearEnemies();
    projectiles_.clear();
    hitstopTicks_ = 0;
    transition_ = {};
    currentRoomIndex_ = roomIndex;
    ApplyCurrentRoomSpawn();
    EnterCurrentRoom();
    return true;
}

bool World::JumpToFloor(int floorNumber) {
    if (floorNumber < 1 || floorNumber > kMaxFloors) {
        return false;
    }
    EnterFloor(floorNumber);
    return true;
}

}  // namespace game
