#include "WorldInternal.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <sstream>

#include "Loom/Compiler.h"
#include "Loom/StdLib.h"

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
void World::NotifyGameMode(std::string_view eventName) {
    auto* sched = runtime_.Scheduler();
    if (!sched || gameModeInstance_ < 0 || !sched->IsAlive(gameModeInstance_)) {
        return;
    }
    sched->SendEvent(sched->HandleOf(gameModeInstance_), eventName, {});
}

// 장착한 유물 스크립트 인스턴스 전체에 같은 이벤트를 슬롯 순서대로 보낸다
void World::NotifyRelics(std::string_view eventName, std::span<const loom::Value> args) {
    auto* sched = runtime_.Scheduler();
    if (!sched) {
        return;
    }
    for (int inst : relicInstances_) {
        if (inst >= 0 && sched->IsAlive(inst)) {
            sched->SendEvent(sched->HandleOf(inst), eventName, args);
        }
    }
}

// 핫 리로드. 새 모듈 로드가 실패하면 돌던 상태를 그대로 두고, 성공하면 던전·플레이어 상태는 유지한 채
// 스크립트 인스턴스(적·유물·플레이어·게임 모드)만 새 모듈로 다시 만든다
bool World::ReloadScripts(const std::filesystem::path& dir, std::string& error) {
    if (!runtime_.LoadDirectory(dir, error, kTickRate)) {
        return false;
    }
    ClearEnemies();
    gameModeInstance_ = -1;
    relicInstances_.clear();
    skillInstance_ = -1;
    lastAttackHitbox_ = {};
    player_.mods.spikeImmune = false;
    player_.mods.enemySpikeDamageBonus = 0;
    player_.mods.knockbackScaleBonus = 0.0f;
    player_.mods.wallSlamDamageBonus = 0;
    if (auto* sched = runtime_.Scheduler()) {
        for (const std::string& rid : relicSlots_) {
            if (rid.empty()) {
                continue;
            }
            if (const RelicDef* def = data_.FindRelic(rid); def && !def->script.empty() && HasScript(def->script)) {
                loom::SpawnResult spawned = sched->SpawnScript(def->script, {});
                if (spawned.Ok()) {
                    relicInstances_.push_back(spawned.instance);
                }
            }
        }
    }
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
    relicInstances_.clear();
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
    PopulateStartWeapons();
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

void World::PopulatePedestals() {
    pedestals_.clear();
    if (data_.relics.empty()) {
        return;
    }
    for (const DungeonRoom& room : floor_.rooms) {
        if (room.pedestals.empty()) {
            continue;
        }
        std::vector<std::string> pool;
        pool.reserve(data_.relics.size());
        for (const RelicDef& r : data_.relics) {
            if (!HasRelic(r.id)) {
                pool.push_back(r.id);
            }
        }
        if (pool.empty()) {
            for (const RelicDef& r : data_.relics) {
                pool.push_back(r.id);
            }
        }
        uint64_t state = floor_.seed ^ (static_cast<uint64_t>(room.index + 1) * 0x9E3779B97F4A7C15ULL);
        for (size_t i = pool.size() - 1; i > 0; --i) {
            state += 0x9E3779B97F4A7C15ULL;
            uint64_t z = state;
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
            z ^= (z >> 31);
            size_t j = static_cast<size_t>(z % (i + 1));
            std::swap(pool[i], pool[j]);
        }
        for (size_t i = 0; i < room.pedestals.size(); ++i) {
            const std::string& chosen = pool[i % pool.size()];
            pedestals_.push_back({room.index, room.pedestals[i].x, room.pedestals[i].y, chosen, false});
        }
    }
}

// 템플릿을 바꾼 뒤 받침대를 새 위치로 다시 만든다. 이미 유물을 집은 방은 집은 상태를 그대로 둔다
void World::RefreshPedestals() {
    std::vector<int> takenRooms;
    for (const RelicPedestal& p : pedestals_) {
        if (p.taken) {
            takenRooms.push_back(p.roomIndex);
        }
    }
    PopulatePedestals();
    for (RelicPedestal& p : pedestals_) {
        if (std::find(takenRooms.begin(), takenRooms.end(), p.roomIndex) != takenRooms.end()) {
            p.taken = true;
        }
    }
}

bool World::HasRelic(std::string_view relicId) const {
    if (relicId.empty()) {
        return false;
    }
    for (const std::string& slot : relicSlots_) {
        if (slot == relicId) {
            return true;
        }
    }
    return false;
}

int World::RelicCount() const {
    int count = 0;
    for (const std::string& slot : relicSlots_) {
        if (!slot.empty()) {
            count++;
        }
    }
    return count;
}

bool World::EquipSkill(std::string_view skillId) {
    const SkillDef* def = data_.FindSkill(skillId);
    if (!def) {
        return false;
    }
    player_.equippedSkillId = def->id;
    player_.skillMaxCooldownTicks = def->cooldownTicks;
    player_.skillCooldownTicks = 0;
    return true;
}

bool World::EquipWeapon(std::string_view weaponId) {
    const WeaponDef* wdef = data_.FindWeapon(weaponId);
    if (!wdef) {
        return false;
    }
    player_.equippedWeaponId = wdef->id;
    SpawnPlayerScript();
    return true;
}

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

bool World::GrantRelic(std::string_view relicId) {
    if (relicId.empty() || HasRelic(relicId)) {
        return false;
    }
    const RelicDef* def = data_.FindRelic(relicId);
    if (!def) {
        return false;
    }
    size_t targetSlot = kMaxRelicSlots;
    for (size_t i = 0; i < kMaxRelicSlots; ++i) {
        if (relicSlots_[i].empty()) {
            targetSlot = i;
            break;
        }
    }
    if (targetSlot == kMaxRelicSlots) {
        return false;
    }
    relicSlots_[targetSlot] = def->id;
    player_.maxHp += def->maxHpBonus;
    if (def->healOnPickup > 0) {
        player_.hp = std::min(player_.maxHp, player_.hp + def->healOnPickup);
    }
    player_.damage += def->attackDamageBonus;
    player_.speed *= def->speedScale;
    player_.guard.parryWindowBonusTicks += def->parryWindowBonusTicks;
    player_.guard.maxStamina += def->guardStaminaBonus;
    player_.guard.stamina += def->guardStaminaBonus;

    if (!def->script.empty() && HasScript(def->script)) {
        if (auto* sched = runtime_.Scheduler()) {
            loom::SpawnResult spawned = sched->SpawnScript(def->script, {});
            if (spawned.Ok()) {
                relicInstances_.push_back(spawned.instance);
            }
        }
    }
    logs_.push_back("Relic: " + def->name);
    if (logs_.size() > 8) {
        logs_.erase(logs_.begin());
    }
    return true;
}

const RelicPedestal* World::PedestalAt(int roomIndex, int tx, int ty) const {
    for (const RelicPedestal& p : pedestals_) {
        if (p.roomIndex == roomIndex && p.tx == tx && p.ty == ty) {
            return &p;
        }
    }
    return nullptr;
}

const RelicPedestal* World::NearbyPedestal() const {
    const RelicPedestal* best = nullptr;
    float bestDist = kRelicPickupRange;
    for (const RelicPedestal& p : pedestals_) {
        if (p.roomIndex != currentRoomIndex_ || p.taken || p.relicId.empty()) {
            continue;
        }
        float d = Distance(player_.x, player_.y, static_cast<float>(p.tx) + 0.5f, static_cast<float>(p.ty) + 0.5f);
        if (d <= bestDist) {
            bestDist = d;
            best = &p;
        }
    }
    return best;
}

bool World::TryPickupNearbyRelic() {
    const RelicPedestal* nearby = NearbyPedestal();
    if (!nearby) {
        return false;
    }
    std::string chosen = nearby->relicId;
    if (!GrantRelic(chosen)) {
        return false;
    }
    for (RelicPedestal& p : pedestals_) {
        if (p.roomIndex == currentRoomIndex_) {
            p.taken = true;
        }
    }
    player_.attack.cooldownTicks = 12;
    EmitSfx(SfxId::RelicPickup);
    return true;
}

void World::PopulateStartWeapons() {
    if (floor_.startRoom < 0 || static_cast<size_t>(floor_.startRoom) >= floor_.rooms.size()) {
        return;
    }
    const DungeonRoom& room = floor_.rooms[static_cast<size_t>(floor_.startRoom)];
    std::vector<std::string> others;
    for (const WeaponDef& w : data_.weapons) {
        if (w.id != player_.equippedWeaponId) {
            others.push_back(w.id);
        }
    }
    static constexpr std::array<std::pair<int, int>, 2> kSpots = {{{6, 2}, {13, 2}}};
    for (size_t i = 0; i < others.size() && i < kSpots.size(); ++i) {
        int tx = std::clamp(kSpots[i].first, 2, room.width - 3);
        int ty = std::clamp(kSpots[i].second, 2, room.height - 3);
        if (room.TileAt(tx, ty) == TileKind::Floor) {
            weaponPedestals_.push_back({floor_.startRoom, tx, ty, others[i], false});
        }
    }
}

const WeaponPedestal* World::NearbyWeaponPedestal() const {
    const WeaponPedestal* best = nullptr;
    float bestDist = kRelicPickupRange;
    for (const WeaponPedestal& p : weaponPedestals_) {
        if (p.roomIndex != currentRoomIndex_ || p.taken || p.weaponId.empty()) {
            continue;
        }
        float d = Distance(player_.x, player_.y, static_cast<float>(p.tx) + 0.5f, static_cast<float>(p.ty) + 0.5f);
        if (d <= bestDist) {
            bestDist = d;
            best = &p;
        }
    }
    return best;
}

bool World::TryPickupNearbyWeapon() {
    const WeaponPedestal* nearby = NearbyWeaponPedestal();
    if (!nearby) {
        return false;
    }
    std::string nextWeapon = nearby->weaponId;
    std::string prevWeapon = player_.equippedWeaponId;
    if (!EquipWeapon(nextWeapon)) {
        return false;
    }
    for (WeaponPedestal& p : weaponPedestals_) {
        if (p.roomIndex == currentRoomIndex_ && p.tx == nearby->tx && p.ty == nearby->ty) {
            p.weaponId = prevWeapon;
            break;
        }
    }
    player_.attack.cooldownTicks = 12;
    EmitSfx(SfxId::RelicPickup);
    return true;
}

void World::SpawnWeaponReward() {
    const DungeonRoom& room = CurrentRoom();
    std::vector<std::string> candidates;
    for (const WeaponDef& w : data_.weapons) {
        if (w.id != player_.equippedWeaponId) {
            candidates.push_back(w.id);
        }
    }
    if (candidates.empty()) {
        return;
    }
    size_t idx = static_cast<size_t>((seed_ + static_cast<uint64_t>(floorNumber_) * 3ULL) % candidates.size());
    int baseTx = stairs_.active ? stairs_.tx : (room.width / 2);
    int baseTy = stairs_.active ? stairs_.ty : (room.height / 2 - 1);
    int pedTx = std::clamp(baseTx + 2, 2, room.width - 3);
    int pedTy = baseTy;
    TileKind t = room.TileAt(pedTx, pedTy);
    if (t != TileKind::Floor && t != TileKind::Water) {
        pedTx = std::clamp(baseTx + 1, 2, room.width - 3);
        pedTy = std::clamp(baseTy + 1, 2, room.height - 3);
    }
    weaponPedestals_.push_back({currentRoomIndex_, pedTx, pedTy, candidates[idx], false});
}

const SkillPedestal* World::NearbySkillPedestal() const {
    const SkillPedestal* best = nullptr;
    float bestDist = kRelicPickupRange;
    for (const SkillPedestal& p : skillPedestals_) {
        if (p.roomIndex != currentRoomIndex_ || p.taken || p.skillId.empty()) {
            continue;
        }
        float d = Distance(player_.x, player_.y, static_cast<float>(p.tx) + 0.5f, static_cast<float>(p.ty) + 0.5f);
        if (d <= bestDist) {
            bestDist = d;
            best = &p;
        }
    }
    return best;
}

bool World::IsNearStairs() const {
    if (!stairs_.active || stairs_.roomIndex != currentRoomIndex_) {
        return false;
    }
    float d = Distance(player_.x, player_.y, static_cast<float>(stairs_.tx) + 0.5f,
                       static_cast<float>(stairs_.ty) + 0.5f);
    return d <= kRelicPickupRange;
}

bool World::TryPickupNearbySkill() {
    const SkillPedestal* nearby = NearbySkillPedestal();
    if (!nearby) {
        return false;
    }
    std::string chosen = nearby->skillId;
    if (!EquipSkill(chosen)) {
        return false;
    }
    for (SkillPedestal& p : skillPedestals_) {
        if (p.roomIndex == currentRoomIndex_ && p.tx == nearby->tx && p.ty == nearby->ty) {
            p.taken = true;
        }
    }
    player_.attack.cooldownTicks = 12;
    EmitSfx(SfxId::RelicPickup);
    return true;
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
    floorNumber_++;
    ClearEnemies();
    projectiles_.clear();
    pedestals_.clear();
    skillPedestals_.clear();
    weaponPedestals_.clear();
    heartPickups_.clear();
    stairs_ = {};
    hitstopTicks_ = 0;
    transition_ = {};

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

void World::RestoreGuardStamina(int amount) {
    if (amount > 0) {
        player_.guard.stamina = std::min(player_.guard.maxStamina, player_.guard.stamina + amount);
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
    logs_.push_back("Floor cleared! Stairs opened.");
}

void World::SpawnSkillReward() {
    const DungeonRoom& room = CurrentRoom();
    std::vector<std::string> candidates;
    for (const SkillDef& s : data_.skills) {
        if (s.id != player_.equippedSkillId) {
            candidates.push_back(s.id);
        }
    }
    if (candidates.empty()) {
        return;
    }
    size_t idx = static_cast<size_t>((seed_ + static_cast<uint64_t>(floorNumber_)) % candidates.size());
    int baseTx = stairs_.active ? stairs_.tx : (room.width / 2);
    int baseTy = stairs_.active ? stairs_.ty : (room.height / 2 - 1);
    int pedTx = std::clamp(baseTx - 2, 2, room.width - 3);
    int pedTy = baseTy;
    TileKind t = room.TileAt(pedTx, pedTy);
    if (t != TileKind::Floor && t != TileKind::Water) {
        pedTx = baseTx;
        pedTy = std::clamp(baseTy + 1, 2, room.height - 3);
    }
    skillPedestals_.push_back({currentRoomIndex_, pedTx, pedTy, candidates[idx], false});
}

void World::SpawnRelicChoice(int count) {
    if (currentRoomIndex_ < 0 || static_cast<size_t>(currentRoomIndex_) >= floor_.rooms.size() || count <= 0) {
        return;
    }
    DungeonRoom& room = floor_.rooms[static_cast<size_t>(currentRoomIndex_)];
    std::vector<std::string> pool;
    for (const RelicDef& r : data_.relics) {
        if (!HasRelic(r.id)) {
            pool.push_back(r.id);
        }
    }
    if (pool.size() < static_cast<size_t>(count)) {
        for (const RelicDef& r : data_.relics) {
            if (std::find(pool.begin(), pool.end(), r.id) == pool.end()) {
                pool.push_back(r.id);
            }
        }
    }
    if (pool.empty()) {
        return;
    }
    uint64_t state = seed_ ^ (static_cast<uint64_t>(room.index + 17) * 0x9E3779B97F4A7C15ULL);
    for (size_t i = pool.size() - 1; i > 0; --i) {
        state += 0x9E3779B97F4A7C15ULL;
        uint64_t z = state;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        z ^= (z >> 31);
        size_t j = static_cast<size_t>(z % (i + 1));
        std::swap(pool[i], pool[j]);
    }
    for (int i = 0; i < count; ++i) {
        int tx = std::clamp(room.width / 2 - 2 + i * 3, 2, room.width - 3);
        int ty = room.height / 2;
        room.pedestals.push_back({tx, ty});
        pedestals_.push_back({room.index, tx, ty, pool[static_cast<size_t>(i) % pool.size()], false});
    }
    EmitSfx(SfxId::RelicPickup);
}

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

void World::GrantParryCounter() {
    player_.parryCounterTicks = data_.combat.parryCounterTicks;
}

bool World::RemoveRelic(std::string_view relicId) {
    if (relicId.empty()) {
        return false;
    }
    for (size_t i = 0; i < kMaxRelicSlots; ++i) {
        if (relicSlots_[i] == relicId) {
            if (const RelicDef* def = data_.FindRelic(relicId)) {
                player_.maxHp = std::max(1, player_.maxHp - def->maxHpBonus);
                player_.hp = std::min(player_.hp, player_.maxHp);
                player_.damage = std::max(1, player_.damage - def->attackDamageBonus);
                if (def->speedScale > 0.0f) {
                    player_.speed /= def->speedScale;
                }
                player_.guard.parryWindowBonusTicks = std::max(0, player_.guard.parryWindowBonusTicks - def->parryWindowBonusTicks);
                player_.guard.maxStamina = std::max(1, player_.guard.maxStamina - def->guardStaminaBonus);
                player_.guard.stamina = std::min(player_.guard.stamina, player_.guard.maxStamina);
            }
            relicSlots_[i].clear();
            return true;
        }
    }
    return false;
}

void World::ClearRelics() {
    for (size_t i = 0; i < kMaxRelicSlots; ++i) {
        if (!relicSlots_[i].empty()) {
            std::string id = relicSlots_[i];
            RemoveRelic(id);
        }
    }
    if (auto* sched = runtime_.Scheduler()) {
        for (int inst : relicInstances_) {
            if (inst >= 0 && sched->IsAlive(inst)) {
                sched->Despawn(inst);
            }
        }
    }
    relicInstances_.clear();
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

void World::ForceClearRoom() {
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
    floorNumber_ = floorNumber;
    ClearEnemies();
    projectiles_.clear();
    pedestals_.clear();
    skillPedestals_.clear();
    weaponPedestals_.clear();
    heartPickups_.clear();
    stairs_ = {};
    hitstopTicks_ = 0;
    transition_ = {};

    uint64_t nextSeed = seed_ ^ (0x9E3779B97F4A7C15ULL * static_cast<uint64_t>(floorNumber_));
    floor_ = GenerateDungeonFloor(nextSeed, roomTemplates_, floorNumber_);
    PopulatePedestals();
    currentRoomIndex_ = floor_.startRoom;
    ApplyCurrentRoomSpawn();
    EnterCurrentRoom();
    return true;
}

int World::SpawnEnemyById(std::string_view enemyId, float x, float y) {
    const EnemyDef* def = data_.FindEnemy(enemyId);
    if (!def) {
        return -1;
    }
    float spawnX = x;
    float spawnY = y;
    const float r = def->radius;
    if (CollidesCircleWithMap(spawnX, spawnY, r, false)) {
        bool found = false;
        const int baseTx = static_cast<int>(std::floor(x));
        const int baseTy = static_cast<int>(std::floor(y));
        for (int radius = 1; radius <= 4 && !found; ++radius) {
            for (int dy = -radius; dy <= radius && !found; ++dy) {
                for (int dx = -radius; dx <= radius && !found; ++dx) {
                    float cx = static_cast<float>(baseTx + dx) + 0.5f;
                    float cy = static_cast<float>(baseTy + dy) + 0.5f;
                    if (!CollidesCircleWithMap(cx, cy, r, false)) {
                        spawnX = cx;
                        spawnY = cy;
                        found = true;
                    }
                }
            }
        }
    }
    EnemySpawnDesc desc;
    desc.defId = def->id;
    desc.scriptName = def->script.empty() ? "Enemy" : def->script;
    desc.x = spawnX;
    desc.y = spawnY;
    desc.hp = def->hp;
    return SpawnEnemy(desc);
}

int World::SpawnEnemyNearPlayer(std::string_view enemyId) {
    auto [fx, fy] = DirectionDelta(player_.facing);
    float tx = player_.x + static_cast<float>(fx) * 2.0f;
    float ty = player_.y + static_cast<float>(fy) * 2.0f;
    return SpawnEnemyById(enemyId, tx, ty);
}

int World::SpawnProjectile(const ProjectileSpawnDesc& desc) {
    float len = std::sqrt(desc.dirX * desc.dirX + desc.dirY * desc.dirY);
    float nx = len > 1e-4f ? desc.dirX / len : 1.0f;
    float ny = len > 1e-4f ? desc.dirY / len : 0.0f;

    Projectile proj;
    proj.faction = desc.faction;
    proj.kind = desc.kind;
    proj.x = desc.x;
    proj.y = desc.y;
    proj.vx = nx * desc.speed;
    proj.vy = ny * desc.speed;
    proj.radius = desc.radius;
    proj.damage = desc.damage;
    proj.maxDistance = desc.maxDistance;
    proj.lifeTicks = desc.lifeTicks;
    proj.sourceEnemyInstance = desc.sourceEnemyInstance;
    proj.ignorePlayerAttackId = desc.ignorePlayerAttackId;
    proj.empowered = desc.empowered;
    proj.alive = true;

    int index = static_cast<int>(projectiles_.size());
    projectiles_.push_back(proj);
    return index;
}

int World::SpawnEnemy(const EnemySpawnDesc& desc) {
    Enemy enemy;
    enemy.x = desc.x;
    enemy.y = desc.y;

    const std::string& lookupKey = !desc.defId.empty() ? desc.defId : desc.scriptName;
    const EnemyDef* def = data_.FindEnemy(lookupKey);
    std::string scriptToRun = desc.scriptName;
    if (def) {
        enemy.defId = def->id;
        enemy.radius = def->radius;
        enemy.isBoss = def->isBoss;
        enemy.speed = def->speed;
        enemy.damage = def->damage;
        enemy.hp = desc.hp > 0 ? desc.hp : def->hp;
        if (desc.scriptName == "Enemy" || desc.scriptName.empty()) {
            scriptToRun = HasScript(def->script) ? def->script : "Enemy";
        }
    } else {
        enemy.defId = lookupKey;
        enemy.hp = desc.hp > 0 ? desc.hp : 3;
        enemy.radius = 0.38f;
    }
    enemy.maxHp = enemy.hp;

    if (enemy.isBoss) {
        enemy.phase = 1;
    }

    if (auto* sched = runtime_.Scheduler()) {
        std::vector<loom::FieldInit> combinedFields;
        if (def && !def->fields.empty()) {
            combinedFields.reserve(def->fields.size() + desc.fields.size());
            for (const EnemyFieldOverride& ov : def->fields) {
                if (ov.kind == EnemyFieldOverride::Kind::Float) {
                    combinedFields.push_back({ov.name, loom::Value::Float(ov.floatValue)});
                } else if (ov.kind == EnemyFieldOverride::Kind::Bool) {
                    combinedFields.push_back({ov.name, loom::Value::Bool(ov.boolValue)});
                } else {
                    combinedFields.push_back({ov.name, loom::Value::Int(ov.intValue)});
                }
            }
        }
        for (const loom::FieldInit& fi : desc.fields) {
            combinedFields.push_back(fi);
        }
        loom::SpawnResult spawned = sched->SpawnScript(scriptToRun, combinedFields);
        if (spawned.Ok()) {
            enemy.instance = spawned.instance;
        }
    }
    int enemyIndex = static_cast<int>(enemies_.size());
    if (enemy.instance >= 0) {
        size_t inst = static_cast<size_t>(enemy.instance);
        if (inst >= instanceToEnemy_.size()) {
            instanceToEnemy_.resize(inst + 1, -1);
        }
        instanceToEnemy_[inst] = enemyIndex;
    }
    enemies_.push_back(std::move(enemy));
    return enemyIndex;
}

loom::ObjectHandle World::EnemyHandle(size_t index) const {
    const auto* sched = runtime_.Scheduler();
    if (!sched || index >= enemies_.size() || enemies_[index].instance < 0) {
        return {};
    }
    return sched->HandleOf(enemies_[index].instance);
}

Actor* World::FindActorByInstance(int instance) {
    if (instance < 0) {
        return nullptr;
    }
    if (instance == player_.instance) {
        return &player_;
    }
    return FindEnemyByInstance(instance);
}

const Actor* World::FindActorByInstance(int instance) const {
    if (instance < 0) {
        return nullptr;
    }
    if (instance == player_.instance) {
        return &player_;
    }
    return FindEnemyByInstance(instance);
}

Actor* World::FindActorByHandle(loom::ObjectHandle handle) {
    auto* sched = runtime_.Scheduler();
    if (!sched) {
        return nullptr;
    }
    return FindActorByInstance(sched->ResolveHandle(handle));
}

const Actor* World::FindActorByHandle(loom::ObjectHandle handle) const {
    const auto* sched = runtime_.Scheduler();
    if (!sched) {
        return nullptr;
    }
    return FindActorByInstance(sched->ResolveHandle(handle));
}

Enemy* World::FindEnemyByInstance(int instance) {
    if (instance < 0) {
        return nullptr;
    }
    size_t inst = static_cast<size_t>(instance);
    if (inst >= instanceToEnemy_.size()) {
        return nullptr;
    }
    int index = instanceToEnemy_[inst];
    if (index < 0 || static_cast<size_t>(index) >= enemies_.size()) {
        return nullptr;
    }
    return &enemies_[static_cast<size_t>(index)];
}

const Enemy* World::FindEnemyByInstance(int instance) const {
    if (instance < 0) {
        return nullptr;
    }
    size_t inst = static_cast<size_t>(instance);
    if (inst >= instanceToEnemy_.size()) {
        return nullptr;
    }
    int index = instanceToEnemy_[inst];
    if (index < 0 || static_cast<size_t>(index) >= enemies_.size()) {
        return nullptr;
    }
    return &enemies_[static_cast<size_t>(index)];
}

SpikeTrap* World::FindSpikeByInstance(int instance) {
    if (instance < 0) {
        return nullptr;
    }
    size_t inst = static_cast<size_t>(instance);
    if (inst >= instanceToSpike_.size()) {
        return nullptr;
    }
    int index = instanceToSpike_[inst];
    if (index < 0 || static_cast<size_t>(index) >= spikeTraps_.size()) {
        return nullptr;
    }
    return &spikeTraps_[static_cast<size_t>(index)];
}

const SpikeTrap* World::FindSpikeByInstance(int instance) const {
    if (instance < 0) {
        return nullptr;
    }
    size_t inst = static_cast<size_t>(instance);
    if (inst >= instanceToSpike_.size()) {
        return nullptr;
    }
    int index = instanceToSpike_[inst];
    if (index < 0 || static_cast<size_t>(index) >= spikeTraps_.size()) {
        return nullptr;
    }
    return &spikeTraps_[static_cast<size_t>(index)];
}

SpikePhase World::SpikePhaseAt(int tx, int ty) const {
    for (const SpikeTrap& trap : spikeTraps_) {
        if (trap.tx == tx && trap.ty == ty) {
            return trap.phase;
        }
    }
    return SpikePhase::Retracted;
}

int World::AliveEnemyCount() const {
    int count = 0;
    for (const Enemy& enemy : enemies_) {
        if (!enemy.dead) {
            count++;
        }
    }
    return count;
}

Enemy* World::FindEnemyByHandle(loom::ObjectHandle handle) {
    auto* sched = runtime_.Scheduler();
    if (!sched) {
        return nullptr;
    }
    return FindEnemyByInstance(sched->ResolveHandle(handle));
}

const Enemy* World::FindEnemyByHandle(loom::ObjectHandle handle) const {
    const auto* sched = runtime_.Scheduler();
    if (!sched) {
        return nullptr;
    }
    return FindEnemyByInstance(sched->ResolveHandle(handle));
}

// 고정 틱 한 번의 시뮬레이션. 순서가 결정성과 직결되므로 바꾸지 않는다.
//  1) 방 전환 슬라이드 중이면 전환만 진행한다
//  2) 히트스톱 중이면 입력 에지만 버퍼에 쌓고 틱을 소모한다
//  3) 쿨타임·플래시 타이머 감소 후 플레이어 입력 이벤트를 스크립트로 보내고 물리를 적용한다
//  4) 방 전환 시작 판정, 투사체 갱신, 스크립트 틱(적 AI 포함) 순으로 진행한다
//  5) 적 넉백·돌진·이동 적용, 가시/지형 피해, 하트 회수, 사망 판정을 마지막에 처리한다
void World::Step(const Input& input) {
    if (transition_.active) {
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

    const Input activeInput = (runState_ == RunState::Dead) ? Input{} : input;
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
        if (enemy.stunTicks > 0) enemy.stunTicks--;
        if (enemy.spikeInvulnTicks > 0) enemy.spikeInvulnTicks--;
    }

    float mx = activeInput.moveX;
    float my = activeInput.moveY;
    float len = std::sqrt(mx * mx + my * my);

    auto* sched = runtime_.Scheduler();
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
        if (risingGuardFromInput) {
            SendPlayerEvent("GuardDown");
        }
        if (!activeInput.guard && prevGuardHeld) {
            SendPlayerEvent("GuardUp");
        }
        sched->FlushEvents();
        StepPlayerPhysics(activeInput, mx, my, len);

        // 2. 열린 문 진입 시 슬라이드 방 전환 시작
        TryStartRoomTransition();
        if (transition_.active) {
            tick_++;
            return;
        }

        // 3. 투사체 이동 및 충돌/반사 처리
        UpdateProjectiles();

        // 4. 스크립트 틱 실행 (플레이어 + 적 + 유물 + 게임모드)
        playerDistFieldDirty_ = true;
        for (Enemy& enemy : enemies_) {
            enemy.move.chaseVx = 0.0f;
            enemy.move.chaseVy = 0.0f;
        }
        runtime_.Tick();
    } else {
        StepPlayerLegacy(activeInput, attackPressed, guardRisingEdge, rollPressed, skillPressed, mx, my, len);

        // 2. 열린 문 진입 시 슬라이드 방 전환 시작
        TryStartRoomTransition();
        if (transition_.active) {
            tick_++;
            return;
        }

        // 3. 투사체 이동 및 충돌/반사 처리
        UpdateProjectiles();

        // 4. 스크립트 틱 실행
        playerDistFieldDirty_ = true;
        for (Enemy& enemy : enemies_) {
            enemy.move.chaseVx = 0.0f;
            enemy.move.chaseVy = 0.0f;
        }
        runtime_.Tick();
    }

    // 6. 적 넉백 및 이동 적용. 우선순위는 넉백, 기절, 돌진, 목표 이동, 추적 속도 순이다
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
                hitstopTicks_ = std::max(hitstopTicks_, kParryHitstopTicks);
                EmitSfx(SfxId::PillarCrash);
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

    // 7. 가시 함정 피격 판정
    UpdateSpikeTraps();
    UpdateHazardTiles();

    // 8. 방 단위 하트 픽업 회수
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

    if (attackBufferTicks_ > 0) attackBufferTicks_--;
    if (rollBufferTicks_ > 0) rollBufferTicks_--;
    if (guardBufferTicks_ > 0) guardBufferTicks_--;

    if (player_.hp <= 0 && runState_ == RunState::Playing) {
        runState_ = RunState::Dead;
        runEndTicks_ = 0;
        SendPlayerEvent("Died");
        logs_.push_back("You died.");
        if (logs_.size() > 8) {
            logs_.erase(logs_.begin());
        }
        EmitSfx(SfxId::GameOver);
    }

    tick_++;
}

void World::UpdateHazardTiles() {
    const DungeonRoom& room = CurrentRoom();
    if (player_.hp > 0 && !player_.IsRollInvuln() && player_.invulnTicks <= 0 && !player_.mods.lavaImmune) {
        int ptx = static_cast<int>(std::floor(player_.x));
        int pty = static_cast<int>(std::floor(player_.y));
        if (room.TileAt(ptx, pty) == TileKind::Lava) {
            player_.hp = std::max(0, player_.hp - 1);
            player_.hurtFlashTicks = kHurtFlashTicks;
            player_.invulnTicks = kPlayerInvulnTicks;
            roomDamaged_ = true;
            EmitSfx(SfxId::PlayerHurt);
            NotifyRelics("PlayerDamaged");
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
    if (player_.hp > 0 && player_.invulnTicks == 0 && !player_.IsRollInvuln() && !player_.mods.spikeImmune) {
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
                player_.hp = std::max(0, player_.hp - 1);
                player_.hurtFlashTicks = kHurtFlashTicks;
                player_.invulnTicks = kPlayerInvulnTicks;
                roomDamaged_ = true;
                ApplyPlayerKnockback(dx, dy, kHurtKnockbackSpeed * 0.7f);
                hitstopTicks_ = std::max(hitstopTicks_, kPlayerHurtHitstopTicks);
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
                DamageEnemy(enemy, enemySpikeDmg, dx, dy, kSwordKnockbackSpeed * 0.5f, 0);
                break;
            }
        }
    }
}


std::string_view World::EnemyStateName(size_t index) const {
    const auto* sched = runtime_.Scheduler();
    if (!sched || index >= enemies_.size() || enemies_[index].instance < 0) {
        return "-";
    }
    return sched->StateNameOf(enemies_[index].instance);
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
            float rollSpeed = player_.speed * (player_.IsRollInvuln() ? kRollSpeedScale : kRollRecoverySpeedScale);
            TryMove(player_.x, player_.y, player_.radius, player_.roll.dirX * rollSpeed * kDt,
                    player_.roll.dirY * rollSpeed * kDt);
            player_.roll.ticks--;
            if (player_.roll.ticks == 0) {
                float rollScale = std::max(0.3f, 1.0f + player_.mods.rollCooldownScale);
                player_.roll.cooldownTicks =
                    std::max(1, static_cast<int>(std::lround(static_cast<float>(kRollCooldownTicks) * rollScale)));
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
                TryMove(player_.x, player_.y, player_.radius, mx * moveSpeed * kDt, my * moveSpeed * kDt);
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
        player_.roll.ticks = kRollDurationTicks;
        player_.roll.dodgeTriggered = false;
        player_.guard.active = false;
        player_.guard.parryTicks = 0;
        EmitSfx(SfxId::Roll);
    }

    if (skillPressed && playerAlive && !guardBroken && !player_.IsRolling() && player_.skillCooldownTicks == 0) {
        if (const SkillDef* sdef = data_.FindSkill(player_.equippedSkillId); sdef && HasScript(sdef->script)) {
            if (auto* sched = runtime_.Scheduler()) {
                if (skillInstance_ >= 0 && sched->IsAlive(skillInstance_)) {
                    sched->Despawn(skillInstance_);
                }
                loom::SpawnResult spawned = sched->SpawnScript(sdef->script, {});
                if (spawned.Ok()) {
                    skillInstance_ = spawned.instance;
                }
                float skillScale = std::max(0.3f, 1.0f + player_.mods.skillCooldownScale);
                player_.skillCooldownTicks =
                    std::max(1, static_cast<int>(std::lround(static_cast<float>(sdef->cooldownTicks) * skillScale)));
                player_.skillMaxCooldownTicks = sdef->cooldownTicks;
            }
        }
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
            player_.guard.parryTicks = ParryWindowForDecay(player_.guard.parryDecayCount) + player_.guard.parryWindowBonusTicks;
            player_.guard.parryDecayCount = std::min(player_.guard.parryDecayCount + 1, kMaxParryDecayCount);
            player_.guard.parryRecoveryTicks = kParryRecoveryTicks;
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
            player_.guard.staminaRegenTicks = kGuardStaminaRegenDelayTicks;
        }
    } else if (!guardBroken && player_.guard.stamina < player_.guard.maxStamina) {
        if (player_.guard.staminaRegenTicks > 0) {
            player_.guard.staminaRegenTicks--;
        }
        if (player_.guard.staminaRegenTicks == 0) {
            player_.guard.stamina++;
            if (player_.guard.stamina < player_.guard.maxStamina) {
                player_.guard.staminaRegenTicks = kGuardStaminaRegenDelayTicks;
            }
        }
    }

    if (playerAlive) {
        if (player_.IsRolling()) {
            float rollSpeed = player_.speed * (player_.IsRollInvuln() ? kRollSpeedScale : kRollRecoverySpeedScale);
            TryMove(player_.x, player_.y, player_.radius, player_.roll.dirX * rollSpeed * kDt,
                    player_.roll.dirY * rollSpeed * kDt);
            player_.roll.ticks--;
            if (player_.roll.ticks == 0) {
                float rollScale = std::max(0.3f, 1.0f + player_.mods.rollCooldownScale);
                player_.roll.cooldownTicks =
                    std::max(1, static_cast<int>(std::lround(static_cast<float>(kRollCooldownTicks) * rollScale)));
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
                float moveSpeed = player_.speed * (player_.guard.active ? kGuardMoveSpeedScale : 1.0f);
                TileKind underPlayer = CurrentRoom().TileAt(static_cast<int>(std::floor(player_.x)),
                                                              static_cast<int>(std::floor(player_.y)));
                if (underPlayer == TileKind::Water && !player_.mods.waterImmune) {
                    moveSpeed *= 0.55f;
                }
                TryMove(player_.x, player_.y, player_.radius, mx * moveSpeed * kDt, my * moveSpeed * kDt);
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


void World::EmitSfx(SfxId sfx) { sfxEvents_.push_back(sfx); }

std::vector<SfxId> World::ConsumeSfxEvents() {
    std::vector<SfxId> out;
    out.swap(sfxEvents_);
    return out;
}

}  // namespace game
