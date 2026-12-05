// 받침대·보상·유물. 유물·무기·스킬 받침대 배치와 줍기, 보상 생성, 유물 장착·제거와 유물 스크립트 수명을 맡는다

#include "WorldInternal.h"

#include <algorithm>
#include <array>

namespace game {
using namespace detail;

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
        const uint64_t shuffleSeed = floor_.seed ^ (static_cast<uint64_t>(room.index + 1) * 0x9E3779B97F4A7C15ULL);
        detail::ShuffleDeterministic(pool, shuffleSeed);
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

void World::SpawnRelicScript(size_t slot) {
    auto* sched = runtime_.Scheduler();
    if (!sched || slot >= kMaxRelicSlots) {
        return;
    }
    int& inst = relicInstances_[slot];
    if (inst >= 0 && sched->IsAlive(inst)) {
        sched->Despawn(inst);
    }
    inst = -1;
    const RelicDef* def = relicSlots_[slot].empty() ? nullptr : data_.FindRelic(relicSlots_[slot]);
    if (def && !def->script.empty() && HasScript(def->script)) {
        loom::SpawnResult spawned = sched->SpawnScript(def->script, {});
        if (spawned.Ok()) {
            inst = spawned.instance;
        }
    }
}

void World::RespawnRelicScripts() {
    player_.mods = PlayerMods{};
    for (size_t i = 0; i < kMaxRelicSlots; ++i) {
        SpawnRelicScript(i);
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

    SpawnRelicScript(targetSlot);
    PushLog("Relic: " + def->name);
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
    const uint64_t shuffleSeed = seed_ ^ (static_cast<uint64_t>(room.index + 17) * 0x9E3779B97F4A7C15ULL);
    detail::ShuffleDeterministic(pool, shuffleSeed);
    for (int i = 0; i < count; ++i) {
        int tx = std::clamp(room.width / 2 - 2 + i * 3, 2, room.width - 3);
        int ty = room.height / 2;
        room.pedestals.push_back({tx, ty});
        pedestals_.push_back({room.index, tx, ty, pool[static_cast<size_t>(i) % pool.size()], false});
    }
    EmitSfx(SfxId::RelicPickup);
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
            // mods 는 유물마다 따로 되돌릴 수 없으니 비우고 남은 유물 스크립트를 다시 띄워 enter 로 다시 걸게 한다
            RespawnRelicScripts();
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
}

}  // namespace game
