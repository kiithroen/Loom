// 받침대·보상·유물. 유물·무기·스킬 받침대 배치와 줍기, 보상 생성, 유물 장착·제거와 유물 스크립트 수명,
// 메타 성장(해금 제단·영혼 조각)을 맡는다. 보상 풀은 모두 IsUnlocked 를 거른다

#include "WorldInternal.h"

#include <algorithm>
#include <array>

namespace game {
using namespace detail;

namespace {

// roomIndex 방에서 아직 집지 않았고 hasItem 이 참인 받침대 가운데 (px, py) 에서 kRelicPickupRange 안의 가장 가까운 것.
// 거리가 같으면 목록 앞의 것이다
template <typename Pedestal, typename HasItem>
const Pedestal* NearestPedestal(const std::vector<Pedestal>& list, int roomIndex, float px, float py, HasItem hasItem) {
    const Pedestal* best = nullptr;
    float bestDist = kRelicPickupRange;
    for (const Pedestal& p : list) {
        if (p.roomIndex != roomIndex || p.taken || !hasItem(p)) {
            continue;
        }
        const float d = Distance(px, py, static_cast<float>(p.tx) + 0.5f, static_cast<float>(p.ty) + 0.5f);
        if (d <= bestDist) {
            bestDist = d;
            best = &p;
        }
    }
    return best;
}

}  // namespace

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
            if (!HasRelic(r.id) && IsUnlocked(r.id)) {
                pool.push_back(r.id);
            }
        }
        if (pool.empty()) {
            for (const RelicDef& r : data_.relics) {
                if (IsUnlocked(r.id)) {
                    pool.push_back(r.id);
                }
            }
        }
        if (pool.empty()) {
            continue;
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

int World::PlayerParryBonusTicks() const {
    const WeaponDef* wdef = data_.FindWeapon(player_.equippedWeaponId);
    return player_.guard.parryWindowBonusTicks + (wdef ? wdef->parryWindowBonusTicks : 0);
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
    return NearestPedestal(pedestals_, currentRoomIndex_, player_.x, player_.y,
                           [](const RelicPedestal& p) { return !p.relicId.empty(); });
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
        if (w.id != player_.equippedWeaponId && IsUnlocked(w.id)) {
            others.push_back(w.id);
        }
    }
    // 해금한 무기가 거치대 수보다 많으면 층 시드로 섞은 순서의 앞에서 고른다
    detail::ShuffleDeterministic(others, floor_.seed ^ 0x9E6C63D0676A9A99ULL);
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
    return NearestPedestal(weaponPedestals_, currentRoomIndex_, player_.x, player_.y,
                           [](const WeaponPedestal& p) { return !p.weaponId.empty(); });
}

bool World::TryPickupNearbyWeapon() {
    const WeaponPedestal* nearby = NearbyWeaponPedestal();
    if (!nearby) {
        return false;
    }
    std::string prevWeapon = player_.equippedWeaponId;
    if (!EquipWeapon(nearby->weaponId)) {
        return false;
    }
    WeaponPedestal& picked = weaponPedestals_[static_cast<size_t>(nearby - weaponPedestals_.data())];
    picked.weaponId = prevWeapon;
    ResolveChoiceGroup(picked.choiceGroup, &picked);
    player_.attack.cooldownTicks = 12;
    EmitSfx(SfxId::RelicPickup);
    return true;
}

void World::SpawnWeaponReward(int choiceGroup) {
    const DungeonRoom& room = CurrentRoom();
    std::vector<std::string> candidates;
    for (const WeaponDef& w : data_.weapons) {
        if (w.id != player_.equippedWeaponId && IsUnlocked(w.id)) {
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
    weaponPedestals_.push_back({currentRoomIndex_, pedTx, pedTy, candidates[idx], false, choiceGroup});
}

const SkillPedestal* World::NearbySkillPedestal() const {
    return NearestPedestal(skillPedestals_, currentRoomIndex_, player_.x, player_.y,
                           [](const SkillPedestal& p) { return !p.skillId.empty(); });
}

bool World::TryPickupNearbySkill() {
    const SkillPedestal* nearby = NearbySkillPedestal();
    if (!nearby || !EquipSkill(nearby->skillId)) {
        return false;
    }
    SkillPedestal& picked = skillPedestals_[static_cast<size_t>(nearby - skillPedestals_.data())];
    picked.taken = true;
    ResolveChoiceGroup(picked.choiceGroup);
    player_.attack.cooldownTicks = 12;
    EmitSfx(SfxId::RelicPickup);
    return true;
}

void World::SpawnSkillReward(int choiceGroup) {
    const DungeonRoom& room = CurrentRoom();
    std::vector<std::string> candidates;
    for (const SkillDef& s : data_.skills) {
        if (s.id != player_.equippedSkillId && IsUnlocked(s.id)) {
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
    skillPedestals_.push_back({currentRoomIndex_, pedTx, pedTy, candidates[idx], false, choiceGroup});
}

const UpgradePedestal* World::NearbyUpgradePedestal() const {
    return NearestPedestal(upgradePedestals_, currentRoomIndex_, player_.x, player_.y,
                           [](const UpgradePedestal& p) { return !p.upgradeId.empty(); });
}

bool World::ApplyUpgrade(std::string_view upgradeId) {
    const UpgradeDef* def = data_.FindUpgrade(upgradeId);
    if (!def) {
        return false;
    }
    player_.damage += def->attackDamage;
    player_.maxHp += def->maxHp;
    player_.hp = std::min(player_.maxHp, player_.hp + def->heal);
    player_.guard.maxStamina += def->guardStamina;
    player_.guard.stamina += def->guardStamina;
    player_.rollCooldownScale *= def->rollCooldownScale;
    PushLog("Upgrade: " + def->name);
    return true;
}

bool World::TryPickupNearbyUpgrade() {
    const UpgradePedestal* nearby = NearbyUpgradePedestal();
    if (!nearby || !ApplyUpgrade(nearby->upgradeId)) {
        return false;
    }
    UpgradePedestal& picked = upgradePedestals_[static_cast<size_t>(nearby - upgradePedestals_.data())];
    picked.taken = true;
    ResolveChoiceGroup(picked.choiceGroup);
    player_.attack.cooldownTicks = 12;
    EmitSfx(SfxId::RelicPickup);
    return true;
}

// 체급 종류는 시드와 층으로 하나 고른다. 계단 바로 아래 두 칸(막혔으면 위 두 칸, 그다음 아래 한 칸)에 놓는다
void World::SpawnUpgradeReward(int choiceGroup) {
    if (data_.upgrades.empty()) {
        return;
    }
    const DungeonRoom& room = CurrentRoom();
    const size_t idx = static_cast<size_t>((seed_ + static_cast<uint64_t>(floorNumber_) * 5ULL) % data_.upgrades.size());
    const int baseTx = stairs_.active ? stairs_.tx : (room.width / 2);
    const int baseTy = stairs_.active ? stairs_.ty : (room.height / 2 - 1);
    int pedTy = std::clamp(baseTy + 2, 2, room.height - 3);
    for (int dy : {2, -2, 1}) {
        const int ty = baseTy + dy;
        if (ty < 2 || ty > room.height - 3) {
            continue;
        }
        const TileKind t = room.TileAt(baseTx, ty);
        if (t == TileKind::Floor || t == TileKind::Water) {
            pedTy = ty;
            break;
        }
    }
    upgradePedestals_.push_back({currentRoomIndex_, baseTx, pedTy, data_.upgrades[idx].id, false, choiceGroup});
}

void World::ResolveChoiceGroup(int group, const WeaponPedestal* keep) {
    if (group < 0) {
        return;
    }
    for (SkillPedestal& p : skillPedestals_) {
        if (p.choiceGroup == group) {
            p.taken = true;
        }
    }
    for (WeaponPedestal& p : weaponPedestals_) {
        if (p.choiceGroup == group && &p != keep) {
            p.taken = true;
        }
    }
    for (UpgradePedestal& p : upgradePedestals_) {
        if (p.choiceGroup == group) {
            p.taken = true;
        }
    }
}

void World::SpawnDrop(DropKind kind, float x, float y) {
    if (currentRoomIndex_ < 0 || static_cast<size_t>(currentRoomIndex_) >= floor_.rooms.size()) {
        return;
    }
    dropPickups_.push_back({currentRoomIndex_, x, y, kind, false});
}

int World::PlayerAttackPower() const {
    const bool attackOrb = player_.orb.active && player_.orb.kind == DropKind::AttackOrb;
    return player_.damage + (attackOrb ? data_.combat.orbAttackBonus : 0);
}

float World::PlayerMoveSpeed() const {
    const bool speedOrb = player_.orb.active && player_.orb.kind == DropKind::SpeedOrb;
    return player_.speed * (speedOrb ? data_.combat.orbSpeedScale : 1.0f);
}

// 골드와 같은 끌림 거리·속도·줍는 거리를 쓴다
void World::UpdateDropPickups() {
    if (player_.hp <= 0) {
        return;
    }
    for (DropPickup& drop : dropPickups_) {
        if (drop.taken || drop.roomIndex != currentRoomIndex_) {
            continue;
        }
        if (drop.kind == DropKind::ShieldHeart && player_.shield >= data_.combat.maxShield) {
            continue;
        }
        const float d = Distance(drop.x, drop.y, player_.x, player_.y);
        if (d <= kGoldPickupRange) {
            drop.taken = true;
            ApplyDrop(drop.kind);
        } else if (d <= kGoldMagnetRange) {
            const float step = std::min(d, kGoldMagnetSpeed * kDt);
            drop.x += (player_.x - drop.x) / d * step;
            drop.y += (player_.y - drop.y) / d * step;
        }
    }
}

void World::ApplyDrop(DropKind kind) {
    if (kind == DropKind::ShieldHeart) {
        player_.shield = std::min(data_.combat.maxShield, player_.shield + 1);
        PushLog("Shield Heart");
    } else {
        player_.orb = {true, kind, currentRoomIndex_};
        PushLog(kind == DropKind::AttackOrb ? "Power Orb: ATK up" : "Power Orb: Speed up");
    }
    EmitSfx(SfxId::RelicPickup);
}

void World::OnRoomCleared() {
    if (CurrentRoom().type == RoomType::Combat) {
        runRoomsCleared_++;
    }
    NotifyGameMode("RoomCleared");
    if (player_.orb.active && player_.orb.pickupRoom != currentRoomIndex_) {
        player_.orb.active = false;
        PushLog("Power Orb faded");
    }
}

bool World::TryPickupNearbyReward() {
    return TryPickupNearbyRelic() || TryPickupNearbySkill() || TryPickupNearbyWeapon() || TryPickupNearbyUpgrade() ||
           TryUnlockNearbyAltar() || TryCurseNearbyAltar();
}

void World::PopulateCurseAltar() {
    curseAltar_ = {};
    if (floorNumber_ < 2 || data_.curse.relics.empty() || floor_.startRoom < 0 ||
        static_cast<size_t>(floor_.startRoom) >= floor_.rooms.size()) {
        return;
    }
    const DungeonRoom& room = floor_.rooms[static_cast<size_t>(floor_.startRoom)];
    // 1층 무기 거치대 왼쪽 자리. 2층부터는 시작 방에 거치대가 없다
    const int tx = std::clamp(6, 2, room.width - 3);
    const int ty = std::clamp(2, 2, room.height - 3);
    if (room.TileAt(tx, ty) != TileKind::Floor) {
        return;
    }
    curseAltar_.roomIndex = floor_.startRoom;
    curseAltar_.tx = tx;
    curseAltar_.ty = ty;
    curseAltar_.relicOrder = data_.curse.relics;
    detail::ShuffleDeterministic(curseAltar_.relicOrder, floor_.seed ^ 0xC3A5C85C97CB3127ULL);
}

bool World::NearCurseAltar() const {
    if (curseAltar_.roomIndex < 0 || curseAltar_.used || curseAltar_.roomIndex != currentRoomIndex_) {
        return false;
    }
    return Distance(player_.x, player_.y, static_cast<float>(curseAltar_.tx) + 0.5f, static_cast<float>(curseAltar_.ty) + 0.5f) <=
           kRelicPickupRange;
}

std::string World::CurseRelicOffer() const {
    if (curseAltar_.roomIndex < 0 || curseAltar_.used) {
        return {};
    }
    for (const std::string& id : curseAltar_.relicOrder) {
        if (!HasRelic(id) && IsUnlocked(id)) {
            return id;
        }
    }
    return {};
}

RoomLeftovers World::LeftoversInRoom(int roomIndex) const {
    RoomLeftovers out;
    for (const HeartPickup& h : heartPickups_) {
        out.heart = out.heart || (h.roomIndex == roomIndex && !h.taken);
    }
    for (const DropPickup& d : dropPickups_) {
        out.heart = out.heart || (d.roomIndex == roomIndex && !d.taken && d.kind == DropKind::ShieldHeart);
    }
    for (const GoldPickup& g : goldPickups_) {
        out.gold = out.gold || (g.roomIndex == roomIndex && !g.taken);
    }
    return out;
}

int World::CurseGoldOffer() const {
    if (curseAltar_.roomIndex < 0 || curseAltar_.used || data_.curse.gold <= 0) {
        return 0;
    }
    return ShopPriceOnFloor(data_.shop, data_.curse.gold, floorNumber_);
}

CurseResult World::AcceptCurse(CurseChoice choice) {
    const std::string relic = choice == CurseChoice::Relic ? CurseRelicOffer() : std::string();
    const int gold = choice == CurseChoice::Gold ? CurseGoldOffer() : 0;
    if (relic.empty() && gold <= 0) {
        return CurseResult::Unavailable;
    }
    if (player_.maxHp <= data_.curse.hpCost) {
        return CurseResult::TooWeak;
    }
    if (!relic.empty() && RelicCount() >= static_cast<int>(kMaxRelicSlots)) {
        return CurseResult::CannotCarry;
    }
    // 체력을 먼저 바친다. 받은 유물이 최대 체력을 올려도(HeartVessel 같은) 값이 섞이지 않는다
    player_.maxHp -= data_.curse.hpCost;
    player_.hp = std::min(player_.hp, player_.maxHp);
    curseAltar_.used = true;
    if (!relic.empty()) {
        GrantRelic(relic);
    } else {
        player_.gold += gold;
        PushLog("The altar gives " + std::to_string(gold) + " gold");
    }
    EmitSfx(SfxId::PlayerHurt);
    EmitSfx(SfxId::RelicPickup);
    return CurseResult::Accepted;
}

bool World::TryCurseNearbyAltar() {
    auto* sched = runtime_.Scheduler();
    if (!sched || !NearCurseAltar() || dialogue_.active || altarInstance_ < 0 || !sched->IsAlive(altarInstance_)) {
        return false;
    }
    if (sched->SendEvent(sched->HandleOf(altarInstance_), "Offer", {}).status != loom::SendStatus::Queued) {
        return false;
    }
    player_.attack.cooldownTicks = 12;
    return true;
}

bool World::ConsumeMetaChanged() {
    const bool changed = metaChanged_;
    metaChanged_ = false;
    return changed;
}

bool World::IsUnlocked(std::string_view id) const {
    return data_.FindUnlock(id) == nullptr || std::find(runUnlocks_.begin(), runUnlocks_.end(), id) != runUnlocks_.end();
}

int World::RunShards() const {
    return runRoomsCleared_ * data_.meta.shardsPerRoom + runBossesKilled_ * data_.meta.shardsPerBoss;
}

void World::AwardRunShards() {
    if (runShardsAwarded_) {
        return;
    }
    runShardsAwarded_ = true;
    const int earned = RunShards();
    if (earned > 0) {
        const int maxInt = std::numeric_limits<int>::max();
        meta_.shards = (earned > maxInt - meta_.shards) ? maxInt : (meta_.shards + earned);
        metaChanged_ = true;
        PushLog("Soul shards +" + std::to_string(earned));
    }
}

void World::PopulateUnlockAltars() {
    unlockAltars_.clear();
    if (replay_ || floorNumber_ != 1 || floor_.startRoom < 0 || currentRoomIndex_ != floor_.startRoom ||
        static_cast<size_t>(floor_.startRoom) >= floor_.rooms.size()) {
        return;
    }
    const DungeonRoom& room = floor_.rooms[static_cast<size_t>(floor_.startRoom)];
    // 무기 거치대(위쪽 두 자리) 아래에 같은 열로 둔다
    static constexpr std::array<std::pair<int, int>, 2> kAltarSpots = {{{6, 7}, {13, 7}}};
    const std::vector<UnlockDef>& unlocks = data_.meta.unlocks;
    size_t next = 0;
    for (const auto& [spotX, spotY] : kAltarSpots) {
        while (next < unlocks.size() && meta_.HasUnlocked(unlocks[next].id)) {
            ++next;
        }
        if (next >= unlocks.size()) {
            break;
        }
        const int tx = std::clamp(spotX, 2, room.width - 3);
        const int ty = std::clamp(spotY, 2, room.height - 3);
        if (room.TileAt(tx, ty) != TileKind::Floor) {
            continue;
        }
        unlockAltars_.push_back({floor_.startRoom, tx, ty, unlocks[next].id});
        ++next;
    }
}

const UnlockAltar* World::NearbyUnlockAltar() const {
    const UnlockAltar* best = nullptr;
    float bestDist = kRelicPickupRange;
    for (const UnlockAltar& altar : unlockAltars_) {
        if (altar.roomIndex != currentRoomIndex_) {
            continue;
        }
        const float d = Distance(player_.x, player_.y, static_cast<float>(altar.tx) + 0.5f, static_cast<float>(altar.ty) + 0.5f);
        if (d <= bestDist) {
            bestDist = d;
            best = &altar;
        }
    }
    return best;
}

UnlockResult World::UnlockAtAltar(const UnlockAltar& altar) {
    const UnlockDef* def = data_.FindUnlock(altar.unlockId);
    if (!def || meta_.HasUnlocked(def->id)) {
        return UnlockResult::NotAvailable;
    }
    if (meta_.shards < def->cost) {
        return UnlockResult::NotEnoughShards;
    }
    meta_.shards -= def->cost;
    meta_.unlocked.push_back(def->id);
    runUnlocks_.push_back(def->id);
    metaChanged_ = true;
    PushLog("Unlocked: " + std::string(data_.UnlockName(*def)));
    EmitSfx(SfxId::RelicPickup);
    // altar 는 unlockAltars_ 안을 가리키므로 여기부터는 쓰지 않는다
    PopulatePedestals();
    PopulateShops();
    std::erase_if(weaponPedestals_, [&](const WeaponPedestal& p) { return p.roomIndex == floor_.startRoom && p.choiceGroup < 0; });
    PopulateStartWeapons();
    PopulateUnlockAltars();
    return UnlockResult::Unlocked;
}

bool World::TryUnlockNearbyAltar() {
    auto* sched = runtime_.Scheduler();
    const UnlockAltar* altar = NearbyUnlockAltar();
    if (!sched || !altar || dialogue_.active || altarInstance_ < 0 || !sched->IsAlive(altarInstance_)) {
        return false;
    }
    const loom::Value index = loom::Value::Int(static_cast<int64_t>(altar - unlockAltars_.data()));
    if (sched->SendEvent(sched->HandleOf(altarInstance_), "Offer", std::span(&index, 1)).status != loom::SendStatus::Queued) {
        return false;
    }
    player_.attack.cooldownTicks = 12;
    return true;
}

void World::SpawnAltarScript() {
    auto* sched = runtime_.Scheduler();
    if (!sched || (altarInstance_ >= 0 && sched->IsAlive(altarInstance_))) {
        return;
    }
    const bool curseHere = curseAltar_.roomIndex >= 0 && curseAltar_.roomIndex == currentRoomIndex_;
    const char* script = !unlockAltars_.empty() ? "Altar" : (curseHere ? "CurseAltar" : nullptr);
    if (!script || !HasScript(script)) {
        return;
    }
    loom::SpawnResult spawned = sched->SpawnScript(script, {});
    altarInstance_ = spawned.Ok() ? spawned.instance : -1;
}

void World::SpawnRelicChoice(int count) {
    if (currentRoomIndex_ < 0 || static_cast<size_t>(currentRoomIndex_) >= floor_.rooms.size() || count <= 0) {
        return;
    }
    DungeonRoom& room = floor_.rooms[static_cast<size_t>(currentRoomIndex_)];
    std::vector<std::string> pool;
    for (const RelicDef& r : data_.relics) {
        if (!HasRelic(r.id) && IsUnlocked(r.id)) {
            pool.push_back(r.id);
        }
    }
    if (pool.size() < static_cast<size_t>(count)) {
        for (const RelicDef& r : data_.relics) {
            if (IsUnlocked(r.id) && std::find(pool.begin(), pool.end(), r.id) == pool.end()) {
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
