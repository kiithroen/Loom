// 방 호스트 바인딩. 방 연출·스폰·보상과 방 정보 조회를 등록한다

#include "WorldInternal.h"

#include <cmath>

namespace game {
using namespace detail;

// 방 연출(문 잠금·적 스폰·보스 페이즈·층 클리어·보상 생성)과 방 정보 조회, 보스 탄막
void World::RegisterRoomHost() {
    auto& host = runtime_.Host();

    host.Bind("LockDoors", [this]() {
        if (currentRoomIndex_ >= 0 && static_cast<size_t>(currentRoomIndex_) < floor_.rooms.size()) {
            DungeonRoom& room = floor_.rooms[static_cast<size_t>(currentRoomIndex_)];
            if (!room.doorsLocked) {
                room.doorsLocked = true;
                EmitSfx(SfxId::DoorLock);
            }
        }
    });

    host.Bind("UnlockDoors", [this]() {
        if (currentRoomIndex_ >= 0 && static_cast<size_t>(currentRoomIndex_) < floor_.rooms.size()) {
            DungeonRoom& room = floor_.rooms[static_cast<size_t>(currentRoomIndex_)];
            const bool wasCleared = room.cleared;
            if (room.doorsLocked) {
                EmitSfx(SfxId::DoorUnlock);
            }
            room.doorsLocked = false;
            room.cleared = true;
            if (!wasCleared) {
                NotifyGameMode("RoomCleared");
            }
        }
    });

    host.Bind("SpawnRoomEnemies", [this]() {
        if (currentRoomIndex_ < 0 || static_cast<size_t>(currentRoomIndex_) >= floor_.rooms.size()) {
            return;
        }
        const DungeonRoom& room = floor_.rooms[static_cast<size_t>(currentRoomIndex_)];
        if (room.enemySpawns.empty()) {
            return;
        }
        const uint64_t variant = (seed_ + static_cast<uint64_t>(currentRoomIndex_) * 7ULL) % 2ULL;
        const size_t count = room.enemySpawns.size();
        const bool isDeep = room.depth >= 3 || room.rewardCombat;
        std::string_view tier = (room.depth <= 1) ? "early" : (isDeep ? "deep" : "mid");
        std::vector<std::string> chosen = data_.PickEncounter(floor_.floorNumber, tier, count, variant);

        std::vector<int> knightIndices;
        std::vector<int> archerIndices;
        for (size_t i = 0; i < count; ++i) {
            const TileCoord& pos = room.enemySpawns[i];
            const std::string& defId = chosen[i];
            EnemySpawnDesc desc;
            desc.defId = defId;
            desc.x = static_cast<float>(pos.x) + 0.5f;
            desc.y = static_cast<float>(pos.y) + 0.5f;
            int idx = SpawnEnemy(desc);
            if (idx < 0) {
                continue;
            }
            if (defId == "SkeletonKnight") {
                knightIndices.push_back(idx);
            } else if (defId == "SkeletonArcher") {
                archerIndices.push_back(idx);
            }
        }
        if (auto* sched = runtime_.Scheduler(); sched && !knightIndices.empty() && !archerIndices.empty()) {
            loom::ObjectHandle ally = EnemyHandle(static_cast<size_t>(archerIndices[0]));
            for (int kIdx : knightIndices) {
                int inst = enemies_[static_cast<size_t>(kIdx)].instance;
                if (inst >= 0) {
                    sched->SetField(inst, "_ally", loom::Value::Handle(ally));
                }
            }
        }
    });

    host.Bind("AliveEnemyCount", [this]() -> int64_t { return static_cast<int64_t>(AliveEnemyCount()); });

    host.Bind("SetBossPhase", [this](loom::HostSelf self, int64_t phase) {
        if (Enemy* enemy = FindEnemyByInstance(self.id)) {
            int nextPhase = static_cast<int>(phase);
            if (nextPhase >= 2 && enemy->phase < nextPhase) {
                EmitSfx(SfxId::BossPhase2);
            }
            enemy->phase = nextPhase;
        }
    });

    host.Bind("FireSpread",
              [this](loom::HostSelf self, loom::Vec2 dir, int64_t count, double spreadDeg, double speed,
                     int64_t damage) {
                  Enemy* enemy = FindEnemyByInstance(self.id);
                  if (!enemy || enemy->dead || enemy->stunTicks > 0 || count <= 0 || speed <= 0.0 || damage <= 0) {
                      return;
                  }
                  float len = std::sqrt(dir.x * dir.x + dir.y * dir.y);
                  if (len <= 1e-4f) {
                      return;
                  }
                  const float baseAngle = std::atan2(dir.y, dir.x);
                  const float stepRad = static_cast<float>(spreadDeg) * (3.14159265f / 180.0f);
                  const float halfSpan = stepRad * 0.5f * static_cast<float>(count - 1);
                  for (int64_t i = 0; i < count; ++i) {
                      float angle = baseAngle - halfSpan + stepRad * static_cast<float>(i);
                      SpawnEnemyArrow(*enemy, self.id, std::cos(angle), std::sin(angle), static_cast<float>(speed),
                                      static_cast<int>(damage));
                  }
                  EmitSfx(SfxId::EnemyShoot);
              });

    host.Bind("MarkFloorCleared", [this]() {
        if (runState_ == RunState::Playing) {
            OnBossFloorCleared();
        }
    });

    host.Bind("FloorNumber", [this]() -> int64_t { return floorNumber_; });
    host.Bind("MaxFloors", []() -> int64_t { return kMaxFloors; });
    host.Bind("RoomCenter", [this]() -> loom::Vec2 {
        const DungeonRoom& room = CurrentRoom();
        return {static_cast<float>(room.width) * 0.5f, static_cast<float>(room.height) * 0.5f};
    });
    host.Bind("WasRoomDamaged", [this]() -> bool { return roomDamaged_; });
    host.Bind("OpenFloorStairs", [this]() { OpenFloorStairs(); });
    host.Bind("SpawnSkillReward", [this]() { SpawnSkillReward(); });
    host.Bind("SpawnWeaponReward", [this]() { SpawnWeaponReward(); });
    host.Bind("SpawnRelicChoice", [this](int64_t count) { SpawnRelicChoice(static_cast<int>(count)); });
    host.Bind("TriggerVictory", [this]() { TriggerVictory(); });
    host.Bind("RestoreGuardStamina", [this](int64_t amount) { RestoreGuardStamina(static_cast<int>(amount)); });

    host.Bind("FireRing",
              [this](loom::HostSelf self, int64_t count, double speed, int64_t damage, double angleOffsetDeg) {
                  Enemy* enemy = FindEnemyByInstance(self.id);
                  if (!enemy || enemy->dead || enemy->stunTicks > 0 || count <= 0 || speed <= 0.0 || damage <= 0) {
                      return;
                  }
                  const float stepRad = (2.0f * 3.14159265f) / static_cast<float>(count);
                  const float baseRad = static_cast<float>(angleOffsetDeg) * (3.14159265f / 180.0f);
                  for (int64_t i = 0; i < count; ++i) {
                      float angle = baseRad + stepRad * static_cast<float>(i);
                      SpawnEnemyArrow(*enemy, self.id, std::cos(angle), std::sin(angle), static_cast<float>(speed),
                                      static_cast<int>(damage));
                  }
                  EmitSfx(SfxId::EnemyShoot);
              });

    host.Bind("TeleportNearPlayer", [this](loom::HostSelf self, double minDist, double maxDist) -> bool {
        Enemy* enemy = FindEnemyByInstance(self.id);
        if (!enemy || enemy->dead || enemy->stunTicks > 0) {
            return false;
        }
        const EnemyDef* edef = data_.FindEnemy(enemy->defId);
        const bool allowLava = edef && edef->ignoresLava;
        const DungeonRoom& room = CurrentRoom();
        std::vector<TileCoord> candidates;
        for (int ty = 1; ty < room.height - 1; ++ty) {
            for (int tx = 1; tx < room.width - 1; ++tx) {
                TileKind t = room.TileAt(tx, ty);
                if (t != TileKind::Floor && t != TileKind::Water && !(allowLava && t == TileKind::Lava)) {
                    continue;
                }
                float cx = static_cast<float>(tx) + 0.5f;
                float cy = static_cast<float>(ty) + 0.5f;
                float d = Distance(cx, cy, player_.x, player_.y);
                if (d >= static_cast<float>(minDist) && d <= static_cast<float>(maxDist) &&
                    !CollidesCircleWithMap(cx, cy, enemy->radius, true)) {
                    candidates.push_back({tx, ty});
                }
            }
        }
        if (candidates.empty()) {
            return false;
        }
        size_t pick = static_cast<size_t>(random_->Next() % candidates.size());
        const TileCoord& chosen = candidates[pick];
        enemy->x = static_cast<float>(chosen.x) + 0.5f;
        enemy->y = static_cast<float>(chosen.y) + 0.5f;
        enemy->move.hasTarget = false;
        enemy->move.chaseVx = 0.0f;
        enemy->move.chaseVy = 0.0f;
        return true;
    });

    static_assert(static_cast<int>(RoomType::Start) == 0);
    static_assert(static_cast<int>(RoomType::Combat) == 1);
    static_assert(static_cast<int>(RoomType::Treasure) == 2);
    static_assert(static_cast<int>(RoomType::Boss) == 3);
    host.Enum("RoomKind", {{"Start", 0}, {"Combat", 1}, {"Treasure", 2}, {"Boss", 3}});

    // 벽 안 좌표면 SpawnEnemyById 가 가까운 빈 칸으로 옮겨 스폰한다
    host.Bind("SpawnEnemy", [this](std::string_view id, loom::Vec2 pos) -> loom::ObjectHandle {
        int idx = SpawnEnemyById(id, pos.x, pos.y);
        return idx >= 0 ? EnemyHandle(static_cast<size_t>(idx)) : loom::ObjectHandle::Null();
    });

    host.Bind("RoomKindCurrent", [this]() -> int64_t {
        if (currentRoomIndex_ < 0 || static_cast<size_t>(currentRoomIndex_) >= floor_.rooms.size()) {
            return 0;
        }
        return static_cast<int64_t>(floor_.rooms[static_cast<size_t>(currentRoomIndex_)].type);
    });

    host.Bind("RoomDepth", [this]() -> int64_t {
        if (currentRoomIndex_ < 0 || static_cast<size_t>(currentRoomIndex_) >= floor_.rooms.size()) {
            return 0;
        }
        return static_cast<int64_t>(floor_.rooms[static_cast<size_t>(currentRoomIndex_)].depth);
    });

    host.Bind("IsRewardRoom", [this]() -> bool {
        if (currentRoomIndex_ < 0 || static_cast<size_t>(currentRoomIndex_) >= floor_.rooms.size()) {
            return false;
        }
        return floor_.rooms[static_cast<size_t>(currentRoomIndex_)].rewardCombat;
    });

    host.Bind("RoomSpawnCount", [this]() -> int64_t {
        if (currentRoomIndex_ < 0 || static_cast<size_t>(currentRoomIndex_) >= floor_.rooms.size()) {
            return 0;
        }
        return static_cast<int64_t>(floor_.rooms[static_cast<size_t>(currentRoomIndex_)].enemySpawns.size());
    });

    // 방 번호나 슬롯 번호가 범위 밖이면 방 가운데를 돌려준다. 방이 없으면 기본 방 크기로 잡는다
    host.Bind("RoomSpawnPos", [this](int64_t index) -> loom::Vec2 {
        if (currentRoomIndex_ < 0 || static_cast<size_t>(currentRoomIndex_) >= floor_.rooms.size()) {
            return {static_cast<float>(kRoomWidth) * 0.5f, static_cast<float>(kRoomHeight) * 0.5f};
        }
        const DungeonRoom& room = floor_.rooms[static_cast<size_t>(currentRoomIndex_)];
        const auto& spawns = room.enemySpawns;
        if (index < 0 || static_cast<size_t>(index) >= spawns.size()) {
            return {static_cast<float>(room.width) * 0.5f, static_cast<float>(room.height) * 0.5f};
        }
        const TileCoord& c = spawns[static_cast<size_t>(index)];
        return {static_cast<float>(c.x) + 0.5f, static_cast<float>(c.y) + 0.5f};
    });

    host.Bind("RoomBossSpawnCount", [this]() -> int64_t {
        if (currentRoomIndex_ < 0 || static_cast<size_t>(currentRoomIndex_) >= floor_.rooms.size()) {
            return 0;
        }
        return static_cast<int64_t>(floor_.rooms[static_cast<size_t>(currentRoomIndex_)].bossSpawns.size());
    });

    host.Bind("RoomBossSpawnPos", [this](int64_t index) -> loom::Vec2 {
        if (currentRoomIndex_ < 0 || static_cast<size_t>(currentRoomIndex_) >= floor_.rooms.size()) {
            return {static_cast<float>(kRoomWidth) * 0.5f, static_cast<float>(kRoomHeight) * 0.35f};
        }
        const DungeonRoom& room = floor_.rooms[static_cast<size_t>(currentRoomIndex_)];
        const auto& spawns = room.bossSpawns;
        if (index < 0 || static_cast<size_t>(index) >= spawns.size()) {
            return {static_cast<float>(room.width) * 0.5f, static_cast<float>(room.height) * 0.35f};
        }
        const TileCoord& c = spawns[static_cast<size_t>(index)];
        return {static_cast<float>(c.x) + 0.5f, static_cast<float>(c.y) + 0.5f};
    });
}

}  // namespace game
