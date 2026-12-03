#include "World.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <sstream>

#include "Loom/Compiler.h"
#include "Loom/StdLib.h"

namespace game {

namespace {

constexpr float kDt = 1.0f / static_cast<float>(kTickRate);
constexpr float kArrivalEpsilon = 0.05f;
constexpr int kMaxParryDecayCount = 16;

float Distance(float ax, float ay, float bx, float by) {
    float dx = bx - ax;
    float dy = by - ay;
    return std::sqrt(dx * dx + dy * dy);
}

Direction SnapFacing(float mx, float my) {
    if (std::abs(mx) >= std::abs(my)) {
        return mx >= 0.0f ? Direction::East : Direction::West;
    }
    return my >= 0.0f ? Direction::South : Direction::North;
}

void SetKnockback(float& outVx, float& outVy, int& outTicks, float dirX, float dirY, float fallbackX, float fallbackY,
                  float speed) {
    float len = std::sqrt(dirX * dirX + dirY * dirY);
    float nx = len > 1e-4f ? dirX / len : fallbackX;
    float ny = len > 1e-4f ? dirY / len : fallbackY;
    outVx = nx * speed;
    outVy = ny * speed;
    outTicks = kKnockbackTicks;
}

}  // namespace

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

void World::RegisterHost() {
    auto& host = runtime_.Host();
    random_ = loom::AddStandardLibrary(host);

    {
        loom::HostFunction posFn{
            "Pos",
            {loom::HostType::Object},
            false,
            loom::HostType::Vec2,
            [this](loom::HostCall& call) -> std::optional<std::string> {
                loom::ObjectHandle target =
                    call.args[0].type == loom::ValueType::Handle ? call.args[0].handle : loom::ObjectHandle::Null();
                const Enemy* enemy = FindEnemyByHandle(target);
                if (!enemy) {
                    return std::string("유효하지 않은 object 핸들의 Pos 에 접근했다");
                }
                call.result = loom::Value::Vec2({enemy->x, enemy->y});
                return std::nullopt;
            },
        };
        posFn.objectMember = true;
        posFn.property = true;
        host.Add(std::move(posFn));
    }
    {
        loom::HostFunction hpFn{
            "Hp",
            {loom::HostType::Object},
            false,
            loom::HostType::Int,
            [this](loom::HostCall& call) -> std::optional<std::string> {
                loom::ObjectHandle target =
                    call.args[0].type == loom::ValueType::Handle ? call.args[0].handle : loom::ObjectHandle::Null();
                const Enemy* enemy = FindEnemyByHandle(target);
                if (!enemy) {
                    return std::string("유효하지 않은 object 핸들의 Hp 에 접근했다");
                }
                call.result = loom::Value::Int(enemy->hp);
                return std::nullopt;
            },
        };
        hpFn.objectMember = true;
        hpFn.property = true;
        host.Add(std::move(hpFn));
    }
    host.ObjectProperty("IsAlive", [this](loom::ObjectHandle target) -> bool {
        auto* sched = runtime_.Scheduler();
        return sched && sched->IsAlive(target);
    });
    host.Bind("PlayerPos", [this]() -> loom::Vec2 { return {player_.x, player_.y}; });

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
            const int etx = std::clamp(static_cast<int>(std::floor(enemy->x)), 0, kRoomWidth - 1);
            const int ety = std::clamp(static_cast<int>(std::floor(enemy->y)), 0, kRoomHeight - 1);
            static constexpr std::array<std::pair<int, int>, 8> kDirs = {{
                {0, -1}, {0, 1}, {-1, 0}, {1, 0}, {-1, -1}, {1, -1}, {-1, 1}, {1, 1},
            }};
            int bestDist = 1'000'000;
            int bestTx = -1;
            int bestTy = -1;
            for (const auto& [ox, oy] : kDirs) {
                int ntx = etx + ox;
                int nty = ety + oy;
                if (ntx < 0 || ntx >= kRoomWidth || nty < 0 || nty >= kRoomHeight) {
                    continue;
                }
                if (ox != 0 && oy != 0) {
                    int d1 = playerDistField_[static_cast<size_t>(ety * kRoomWidth + (etx + ox))];
                    int d2 = playerDistField_[static_cast<size_t>((ety + oy) * kRoomWidth + etx)];
                    if (d1 < 0 || d2 < 0) {
                        continue;
                    }
                }
                int nd = playerDistField_[static_cast<size_t>(nty * kRoomWidth + ntx)];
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
        enemy->chaseVx = (dx / dist) * v;
        enemy->chaseVy = (dy / dist) * v;
    });

    host.Bind("MoveDir", [this](loom::HostSelf self, loom::Vec2 dir, double speed) {
        Enemy* enemy = FindEnemyByInstance(self.id);
        if (!enemy || enemy->dead || enemy->stunTicks > 0 || speed <= 0.0) {
            return;
        }
        float len = std::sqrt(dir.x * dir.x + dir.y * dir.y);
        if (len <= 1e-4f) {
            return;
        }
        float v = static_cast<float>(speed);
        enemy->chaseVx = (dir.x / len) * v;
        enemy->chaseVy = (dir.y / len) * v;
    });

    host.Bind("StopMove", [this](loom::HostSelf self) {
        Enemy* enemy = FindEnemyByInstance(self.id);
        if (!enemy) {
            return;
        }
        enemy->hasMoveTarget = false;
        enemy->chaseVx = 0.0f;
        enemy->chaseVy = 0.0f;
    });

    host.Enum("TelegraphKind", {
        {"None", TelegraphKind::None},
        {"Normal", TelegraphKind::Normal},
        {"Unparryable", TelegraphKind::Unparryable},
    });

    host.Bind("SetTelegraph", [this](loom::HostSelf self, int64_t kind) {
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
        Enemy* enemy = FindEnemyByInstance(self.id);
        if (!enemy || enemy->dead || enemy->stunTicks > 0 || speed <= 0.0 || damage <= 0) {
            return;
        }
        float len = std::sqrt(dir.x * dir.x + dir.y * dir.y);
        if (len <= 1e-4f) {
            return;
        }
        float nx = dir.x / len;
        float ny = dir.y / len;
        float spawnX = enemy->x + nx * (enemy->radius + 0.18f);
        float spawnY = enemy->y + ny * (enemy->radius + 0.18f);
        if (CollidesCircleWithMap(spawnX, spawnY, 0.16f, true)) {
            spawnX = enemy->x;
            spawnY = enemy->y;
        }
        ProjectileSpawnDesc desc;
        desc.faction = ProjectileFaction::Enemy;
        desc.kind = ProjectileKind::Arrow;
        desc.x = spawnX;
        desc.y = spawnY;
        desc.dirX = nx;
        desc.dirY = ny;
        desc.speed = static_cast<float>(speed);
        desc.damage = static_cast<int>(damage);
        desc.sourceEnemyInstance = self.id;
        SpawnProjectile(desc);
        EmitSfx(SfxId::EnemyShoot);
    });

    host.Bind("SetDead", [this](loom::HostSelf self) {
        Enemy* enemy = FindEnemyByInstance(self.id);
        if (!enemy) {
            return;
        }
        const bool wasDead = enemy->dead;
        enemy->dead = true;
        enemy->telegraph = TelegraphKind::None;
        enemy->stunTicks = 0;
        enemy->hasMoveTarget = false;
        enemy->chaseVx = 0.0f;
        enemy->chaseVy = 0.0f;
        enemy->dashing = false;
        enemy->dashVx = 0.0f;
        enemy->dashVy = 0.0f;
        enemy->dashTicks = 0;
        enemy->knockbackVx = 0.0f;
        enemy->knockbackVy = 0.0f;
        enemy->knockbackTicks = 0;
        if (!wasDead) {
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
        std::vector<std::string> chosen = data_.PickEncounter(tier, count, variant);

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

    host.Bind("SpawnRoomReward", [this]() {
        if (currentRoomIndex_ < 0 || static_cast<size_t>(currentRoomIndex_) >= floor_.rooms.size()) {
            return;
        }
        DungeonRoom& room = floor_.rooms[static_cast<size_t>(currentRoomIndex_)];
        auto findFloorSpot = [&](int startX, int startY, const std::vector<TileCoord>& avoid) -> TileCoord {
            for (int r = 0; r <= 4; ++r) {
                for (int dy = -r; dy <= r; ++dy) {
                    for (int dx = -r; dx <= r; ++dx) {
                        int tx = std::clamp(startX + dx, 2, kRoomWidth - 3);
                        int ty = std::clamp(startY + dy, 2, kRoomHeight - 3);
                        if (room.TileAt(tx, ty) != TileKind::Floor) {
                            continue;
                        }
                        bool blocked = false;
                        for (const TileCoord& a : avoid) {
                            if (a.x == tx && a.y == ty) {
                                blocked = true;
                                break;
                            }
                        }
                        if (!blocked) {
                            return {tx, ty};
                        }
                    }
                }
            }
            return {startX, startY};
        };

        if (room.rewardCombat) {
            std::vector<std::string> pool;
            for (const RelicDef& r : data_.relics) {
                if (!HasRelic(r.id)) {
                    pool.push_back(r.id);
                }
            }
            if (pool.size() < 2) {
                for (const RelicDef& r : data_.relics) {
                    if (std::find(pool.begin(), pool.end(), r.id) == pool.end()) {
                        pool.push_back(r.id);
                    }
                }
            }
            if (pool.size() < 2) {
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
            std::vector<TileCoord> placed;
            TileCoord p1 = findFloorSpot(8, 5, placed);
            placed.push_back(p1);
            TileCoord p2 = findFloorSpot(11, 5, placed);
            room.pedestals.push_back(p1);
            room.pedestals.push_back(p2);
            pedestals_.push_back({room.index, p1.x, p1.y, pool[0], false});
            pedestals_.push_back({room.index, p2.x, p2.y, pool[1], false});
            EmitSfx(SfxId::RelicPickup);
        } else {
            const bool drop = !roomDamaged_ || ((seed_ + static_cast<uint64_t>(currentRoomIndex_)) % 2ULL == 0ULL);
            if (drop) {
                TileCoord spot = findFloorSpot(kRoomWidth / 2, kRoomHeight / 2, {});
                heartPickups_.push_back(
                    {room.index, static_cast<float>(spot.x) + 0.5f, static_cast<float>(spot.y) + 0.5f, false});
            }
        }
    });

    host.Bind("AliveEnemyCount", [this]() -> int64_t { return static_cast<int64_t>(AliveEnemyCount()); });

    host.Bind("SpawnRoomBoss", [this]() {
        if (currentRoomIndex_ < 0 || static_cast<size_t>(currentRoomIndex_) >= floor_.rooms.size()) {
            return;
        }
        const DungeonRoom& room = floor_.rooms[static_cast<size_t>(currentRoomIndex_)];
        if (room.bossSpawns.empty()) {
            EnemySpawnDesc desc;
            desc.defId = "CryptGuardian";
            desc.x = static_cast<float>(kRoomWidth) * 0.5f;
            desc.y = static_cast<float>(kRoomHeight) * 0.35f;
            SpawnEnemy(desc);
            return;
        }
        for (const TileCoord& pos : room.bossSpawns) {
            EnemySpawnDesc desc;
            desc.defId = "CryptGuardian";
            desc.x = static_cast<float>(pos.x) + 0.5f;
            desc.y = static_cast<float>(pos.y) + 0.5f;
            SpawnEnemy(desc);
        }
    });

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
                      float nx = std::cos(angle);
                      float ny = std::sin(angle);
                      float spawnX = enemy->x + nx * (enemy->radius + 0.18f);
                      float spawnY = enemy->y + ny * (enemy->radius + 0.18f);
                      if (CollidesCircleWithMap(spawnX, spawnY, 0.16f, true)) {
                          spawnX = enemy->x;
                          spawnY = enemy->y;
                      }
                      ProjectileSpawnDesc desc;
                      desc.faction = ProjectileFaction::Enemy;
                      desc.kind = ProjectileKind::Arrow;
                      desc.x = spawnX;
                      desc.y = spawnY;
                      desc.dirX = nx;
                      desc.dirY = ny;
                      desc.speed = static_cast<float>(speed);
                      desc.damage = static_cast<int>(damage);
                      desc.sourceEnemyInstance = self.id;
                      SpawnProjectile(desc);
                  }
                  EmitSfx(SfxId::EnemyShoot);
              });

    host.Bind("MarkFloorCleared", [this]() {
        if (runState_ == RunState::Playing) {
            runState_ = RunState::Victory;
            runEndTicks_ = 0;
            logs_.push_back("Floor 1 cleared!");
            EmitSfx(SfxId::Victory);
        }
    });

    static_assert(static_cast<int>(RoomType::Start) == 0);
    static_assert(static_cast<int>(RoomType::Combat) == 1);
    static_assert(static_cast<int>(RoomType::Treasure) == 2);
    static_assert(static_cast<int>(RoomType::Boss) == 3);
    host.Enum("RoomKind", {{"Start", 0}, {"Combat", 1}, {"Treasure", 2}, {"Boss", 3}});

    host.Bind("SpawnEnemy", [this](std::string_view id, loom::Vec2 pos) -> loom::ObjectHandle {
        if (!data_.FindEnemy(id)) {
            return loom::ObjectHandle::Null();
        }
        EnemySpawnDesc desc;
        desc.defId = std::string(id);
        desc.x = pos.x;
        desc.y = pos.y;
        int idx = SpawnEnemy(desc);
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

    host.Bind("RoomSpawnPos", [this](int64_t index) -> loom::Vec2 {
        if (currentRoomIndex_ < 0 || static_cast<size_t>(currentRoomIndex_) >= floor_.rooms.size()) {
            return {static_cast<float>(kRoomWidth) * 0.5f, static_cast<float>(kRoomHeight) * 0.5f};
        }
        const auto& spawns = floor_.rooms[static_cast<size_t>(currentRoomIndex_)].enemySpawns;
        if (index < 0 || static_cast<size_t>(index) >= spawns.size()) {
            return {static_cast<float>(kRoomWidth) * 0.5f, static_cast<float>(kRoomHeight) * 0.5f};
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
        const auto& spawns = floor_.rooms[static_cast<size_t>(currentRoomIndex_)].bossSpawns;
        if (index < 0 || static_cast<size_t>(index) >= spawns.size()) {
            return {static_cast<float>(kRoomWidth) * 0.5f, static_cast<float>(kRoomHeight) * 0.35f};
        }
        const TileCoord& c = spawns[static_cast<size_t>(index)];
        return {static_cast<float>(c.x) + 0.5f, static_cast<float>(c.y) + 0.5f};
    });

    host.Bind("SetPlayerStats", [this](int64_t maxHp, int64_t hp, int64_t attackDamage, double speed) {
        if (maxHp > 0) {
            player_.maxHp = static_cast<int>(maxHp);
        }
        if (hp > 0) {
            player_.hp = std::min(player_.maxHp, static_cast<int>(hp));
        }
        if (attackDamage > 0) {
            player_.attackDamage = static_cast<int>(attackDamage);
        }
        if (speed > 0.0) {
            player_.speed = static_cast<float>(speed);
        }
    });

    host.Bind("GrantRelicById", [this](std::string_view id) -> bool {
        return GrantRelic(id);
    });

    host.Enum("PlayerFlag", {{"SpikeImmune", 0}});
    host.Enum("PlayerMod", {{"EnemySpikeDamageBonus", 0}, {"KnockbackScaleBonus", 1}, {"WallSlamDamageBonus", 2}});

    host.Bind("SetPlayerFlag", [this](int64_t flag, bool enabled) {
        if (flag == 0) {
            player_.flagSpikeImmune = enabled;
        }
    });

    host.Bind("AddPlayerMod", [this](int64_t mod, double delta) {
        if (mod == 0) {
            player_.modEnemySpikeDamageBonus += static_cast<int>(std::lround(delta));
        } else if (mod == 1) {
            player_.modKnockbackScaleBonus += static_cast<float>(delta);
        } else if (mod == 2) {
            player_.modWallSlamDamageBonus += static_cast<int>(std::lround(delta));
        }
    });

    host.Bind("PlayerFacing", [this]() -> loom::Vec2 {
        auto [fx, fy] = DirectionDelta(player_.facing);
        return {static_cast<float>(fx), static_cast<float>(fy)};
    });

    host.Bind("HealPlayer", [this](int64_t amount) {
        if (player_.hp > 0 && amount > 0) {
            player_.hp = std::min(player_.maxHp, player_.hp + static_cast<int>(amount));
        }
    });

    host.Bind("GrantParryCounter", [this]() {
        player_.parryCounterTicks = std::max(player_.parryCounterTicks, data_.combat.parryCounterTicks);
    });

    host.Bind("PlayerShockwave", [this](double radius, int64_t damage, double knockbackSpeed) {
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
                float nx = dist > 1e-4f ? dx / dist : 1.0f;
                float ny = dist > 1e-4f ? dy / dist : 0.0f;
                if (kb > 0.0f) {
                    ApplyEnemyKnockback(enemy, nx, ny, kb);
                }
                ApplyDirectEnemyDamage(enemy, dmg);
            }
        }
        player_.skillVisualTicks = 10;
        EmitSfx(SfxId::SwordSwing);
    });

    host.Bind("FirePlayerProjectile", [this](loom::Vec2 pos, loom::Vec2 dir, double speed, int64_t damage) {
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
        desc.radius = 0.16f;
        desc.damage = static_cast<int>(damage);
        desc.maxDistance = 24.0f;
        desc.lifeTicks = 180;
        desc.empowered = true;
        SpawnProjectile(desc);
        EmitSfx(SfxId::SwordBeam);
    });

    host.Bind("DashPlayer", [this](loom::Vec2 dir, double distance) {
        float len = std::sqrt(dir.x * dir.x + dir.y * dir.y);
        if (len <= 1e-4f || distance <= 0.0) {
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

    host.Bind("EquipSkill", [this](std::string_view id) -> bool {
        return EquipSkill(id);
    });

    host.Bind("SpawnHeart", [this](loom::Vec2 pos) {
        if (currentRoomIndex_ >= 0 && static_cast<size_t>(currentRoomIndex_) < floor_.rooms.size()) {
            heartPickups_.push_back({currentRoomIndex_, pos.x, pos.y, false});
        }
    });

    loom::HostFunction sendFn{
        "Send",
        {loom::HostType::Object, loom::HostType::String, loom::HostType::Any},
        true,
        loom::HostType::Bool,
        [this](loom::HostCall& call) -> std::optional<std::string> {
            loom::ObjectHandle target =
                call.args[0].type == loom::ValueType::Handle ? call.args[0].handle : loom::ObjectHandle::Null();
            auto* sched = runtime_.Scheduler();
            if (!sched || !sched->IsAlive(target)) {
                call.result = loom::Value::Bool(false);
                return std::nullopt;
            }
            loom::SendResult result =
                sched->SendEvent(target, call.strings.Get(call.args[1].stringId), call.args.subspan(2));
            if (result.status == loom::SendStatus::Error) {
                return result.error;
            }
            call.result = loom::Value::Bool(result.status == loom::SendStatus::Queued);
            return std::nullopt;
        },
    };
    sendFn.objectMember = true;
    host.Add(std::move(sendFn));

    loom::HostFunction logFn{
        "Log",
        {loom::HostType::String, loom::HostType::Any},
        true,
        std::nullopt,
        [this](loom::HostCall& call) -> std::optional<std::string> {
            std::string out;
            if (auto err = loom::FormatValues(call.strings.Get(call.args[0].stringId), call.args.subspan(1),
                                              call.strings, out)) {
                return err;
            }
            logs_.push_back(std::move(out));
            if (logs_.size() > 8) {
                logs_.erase(logs_.begin());
            }
            return std::nullopt;
        },
    };
    logFn.formatParam = 0;
    host.Add(std::move(logFn));

    host.BindWait("WaitMoveTo", [this](loom::HostSelf self, loom::Vec2 to, double speed) -> loom::WaitResult<> {
        Enemy* enemy = FindEnemyByInstance(self.id);
        if (!enemy) {
            return loom::WaitResult<>::Done();
        }
        float sp = static_cast<float>(speed);
        if (sp <= 0.0f || Distance(enemy->x, enemy->y, to.x, to.y) <= kArrivalEpsilon) {
            enemy->hasMoveTarget = false;
            enemy->arrived = true;
            return loom::WaitResult<>::Done();
        }
        enemy->hasMoveTarget = true;
        enemy->targetX = to.x;
        enemy->targetY = to.y;
        enemy->moveSpeed = sp;
        enemy->arrived = false;

        int id = self.id;
        return loom::WaitResult<>::Pending(
            [this, id]() {
                const Enemy* target = FindEnemyByInstance(id);
                return !target || target->arrived;
            },
            [this, id]() {
                if (Enemy* target = FindEnemyByInstance(id)) {
                    target->hasMoveTarget = false;
                }
            });
    });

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
        enemy->dashing = true;
        enemy->dashVx = (dir.x / len) * sp;
        enemy->dashVy = (dir.y / len) * sp;
        enemy->dashTicks = static_cast<int>(durationTicks);
        enemy->dashDamage = std::max(1, static_cast<int>(damage));
        enemy->dashHitPlayer = false;
        enemy->dashUnparryable = unparryable;

        int id = self.id;
        return loom::WaitResult<>::Pending(
            [this, id]() {
                const Enemy* target = FindEnemyByInstance(id);
                return !target || target->dead || !target->dashing || target->stunTicks > 0;
            },
            [this, id]() {
                if (Enemy* target = FindEnemyByInstance(id)) {
                    target->dashing = false;
                    target->dashVx = 0.0f;
                    target->dashVy = 0.0f;
                    target->dashTicks = 0;
                }
            });
    });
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

void World::NotifyGameMode(std::string_view eventName) {
    auto* sched = runtime_.Scheduler();
    if (!sched || gameModeInstance_ < 0 || !sched->IsAlive(gameModeInstance_)) {
        return;
    }
    sched->SendEvent(sched->HandleOf(gameModeInstance_), eventName, {});
}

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

bool World::ReloadScripts(const std::filesystem::path& dir, std::string& error) {
    if (!runtime_.LoadDirectory(dir, error, kTickRate)) {
        return false;
    }
    ClearEnemies();
    gameModeInstance_ = -1;
    relicInstances_.clear();
    skillInstance_ = -1;
    player_.flagSpikeImmune = false;
    player_.modEnemySpikeDamageBonus = 0;
    player_.modKnockbackScaleBonus = 0.0f;
    player_.modWallSlamDamageBonus = 0;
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
    random_->Reset();  // 같은 입력이면 리셋 뒤에도 같은 수열이 나와야 한다
    for (std::string& slot : relicSlots_) {
        slot.clear();
    }
    relicInstances_.clear();
    skillInstance_ = -1;
    heartPickups_.clear();
    roomDamaged_ = false;
    runState_ = RunState::Playing;
    runEndTicks_ = 0;

    floor_ = GenerateDungeonFloor(seed_, roomTemplates_);
    PopulatePedestals();
    currentRoomIndex_ = floor_.startRoom;
    transition_ = {};
    player_ = Player{};
    player_.hp = data_.combat.playerMaxHp;
    player_.maxHp = data_.combat.playerMaxHp;
    player_.speed = data_.combat.playerSpeed;
    player_.radius = data_.combat.playerRadius;
    player_.attackDamage = data_.combat.playerAttackDamage;
    player_.attackRange = data_.combat.playerAttackRange;
    player_.guardStamina = data_.combat.playerGuardStamina;
    player_.maxGuardStamina = data_.combat.playerGuardStamina;
    player_.rollDurationTicks = data_.combat.rollDurationTicks;
    player_.rollIFrameTicks = data_.combat.rollIFrameTicks;
    EquipSkill(data_.combat.defaultSkill);
    ApplyCurrentRoomSpawn();

    std::string err;
    runtime_.ResetScheduler(&err);
    gameModeInstance_ = -1;
    SpawnGameMode();
    EnterCurrentRoom();
}

void World::ApplyCurrentRoomSpawn() {
    const DungeonRoom& room = CurrentRoom();
    if (room.hasPlayerSpawn) {
        player_.x = room.playerSpawnX;
        player_.y = room.playerSpawnY;
    } else {
        player_.x = static_cast<float>(kRoomWidth) * 0.5f;
        player_.y = static_cast<float>(kRoomHeight) * 0.5f;
    }
    EnsurePlayerOutsideWalls();
}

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
            pool.push_back(r.id);
        }
        uint64_t state = seed_ ^ (static_cast<uint64_t>(room.index + 1) * 0x9E3779B97F4A7C15ULL);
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
    player_.attackDamage += def->attackDamageBonus;
    player_.speed *= def->speedScale;
    player_.parryWindowBonusTicks += def->parryWindowBonusTicks;
    player_.maxGuardStamina += def->guardStaminaBonus;
    player_.guardStamina += def->guardStaminaBonus;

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
    player_.attackCooldownTicks = 12;
    EmitSfx(SfxId::RelicPickup);
    return true;
}

void World::SetPlayerPosition(float x, float y) {
    player_.x = x;
    player_.y = y;
}

void World::SetPlayerHp(int hp) {
    player_.hp = std::clamp(hp, 0, player_.maxHp);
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
        loom::SpawnResult spawned = sched->SpawnScript(scriptToRun, desc.fields);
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
    bool risingGuardFromInput = (activeInput.guard && !player_.prevGuardInput) || activeInput.guardPressed;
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

    if (player_.attackCooldownTicks > 0) player_.attackCooldownTicks--;
    if (player_.attackVisualTicks > 0) player_.attackVisualTicks--;
    if (player_.skillCooldownTicks > 0) player_.skillCooldownTicks--;
    if (player_.skillVisualTicks > 0) player_.skillVisualTicks--;
    if (player_.hurtFlashTicks > 0) player_.hurtFlashTicks--;
    if (player_.guardFlashTicks > 0) player_.guardFlashTicks--;
    if (player_.parryFlashTicks > 0) player_.parryFlashTicks--;
    if (player_.invulnTicks > 0) player_.invulnTicks--;
    if (player_.parryTicks > 0) player_.parryTicks--;
    if (player_.rollCooldownTicks > 0) player_.rollCooldownTicks--;
    if (player_.parryCounterTicks > 0) player_.parryCounterTicks--;
    if (player_.guardBreakTicks > 0) {
        player_.guardBreakTicks--;
        if (player_.guardBreakTicks == 0) {
            player_.guardStamina = player_.maxGuardStamina;
            player_.guardStaminaRegenTicks = 0;
        }
    }
    if (player_.parryRecoveryTicks > 0) {
        player_.parryRecoveryTicks--;
        if (player_.parryRecoveryTicks == 0) {
            player_.parryDecayCount = 0;
        }
    }
    for (Enemy& enemy : enemies_) {
        if (enemy.hurtFlashTicks > 0) enemy.hurtFlashTicks--;
        if (enemy.attackFlashTicks > 0) enemy.attackFlashTicks--;
        if (enemy.stunTicks > 0) enemy.stunTicks--;
        if (enemy.spikeInvulnTicks > 0) enemy.spikeInvulnTicks--;
    }

    const bool playerAlive = player_.hp > 0;
    const bool guardBroken = player_.guardBreakTicks > 0;
    float mx = activeInput.moveX;
    float my = activeInput.moveY;
    float len = std::sqrt(mx * mx + my * my);

    if (playerAlive && !guardBroken && rollPressed && !player_.IsRolling() && player_.rollCooldownTicks == 0 &&
        player_.knockbackTicks == 0 && player_.attackVisualTicks == 0) {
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
        player_.rollDirX = rdx;
        player_.rollDirY = rdy;
        player_.rollTicks = kRollDurationTicks;
        player_.rollDodgeTriggered = false;
        player_.guarding = false;
        player_.parryTicks = 0;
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
                player_.skillCooldownTicks = sdef->cooldownTicks;
                player_.skillMaxCooldownTicks = sdef->cooldownTicks;
            }
        }
    }

    const bool startedAttackThisTick =
        playerAlive && !guardBroken && !player_.IsRolling() && attackPressed && player_.attackCooldownTicks == 0;
    const bool wasGuarding = player_.guarding;

    if (playerAlive && !guardBroken && !player_.IsRolling() && !startedAttackThisTick && player_.attackVisualTicks == 0) {
        if (guardRisingEdge) {
            player_.parryTicks = ParryWindowForDecay(player_.parryDecayCount) + player_.parryWindowBonusTicks;
            player_.parryDecayCount = std::min(player_.parryDecayCount + 1, kMaxParryDecayCount);
            player_.parryRecoveryTicks = kParryRecoveryTicks;
        }
        player_.guarding = activeInput.guard;
    } else {
        player_.guarding = false;
        if (startedAttackThisTick || player_.IsRolling() || guardBroken) {
            player_.parryTicks = 0;
        }
    }

    if (player_.guarding) {
        if (player_.guardStamina < player_.maxGuardStamina) {
            player_.guardStaminaRegenTicks = kGuardStaminaRegenDelayTicks;
        }
    } else if (!guardBroken && player_.guardStamina < player_.maxGuardStamina) {
        if (player_.guardStaminaRegenTicks > 0) {
            player_.guardStaminaRegenTicks--;
        }
        if (player_.guardStaminaRegenTicks == 0) {
            player_.guardStamina++;
            if (player_.guardStamina < player_.maxGuardStamina) {
                player_.guardStaminaRegenTicks = kGuardStaminaRegenDelayTicks;
            }
        }
    }

    // 1. 플레이어 이동 및 4방향 바라보기 스냅 (구르기·가드 유지·베기 중에는 바라보기 고정)
    if (playerAlive) {
        if (player_.IsRolling()) {
            float rollSpeed = player_.speed * (player_.IsRollInvuln() ? kRollSpeedScale : kRollRecoverySpeedScale);
            TryMove(player_.x, player_.y, player_.radius, player_.rollDirX * rollSpeed * kDt,
                    player_.rollDirY * rollSpeed * kDt);
            player_.rollTicks--;
            if (player_.rollTicks == 0) {
                player_.rollCooldownTicks = kRollCooldownTicks;
            }
        } else {
            const bool lockFacing = (!startedAttackThisTick && player_.attackVisualTicks > 0) ||
                                    (player_.guarding && wasGuarding && !guardRisingEdge);
            if (!lockFacing && len > 1e-4f) {
                player_.facing = SnapFacing(mx, my);
            }
            if (player_.knockbackTicks > 0) {
                StepKnockback(player_.x, player_.y, player_.radius, player_.knockbackVx, player_.knockbackVy,
                              player_.knockbackTicks);
            } else if (!guardBroken && len > 1e-4f) {
                if (len > 1.0f) {
                    mx /= len;
                    my /= len;
                }
                float moveSpeed = player_.speed * (player_.guarding ? kGuardMoveSpeedScale : 1.0f);
                TryMove(player_.x, player_.y, player_.radius, mx * moveSpeed * kDt, my * moveSpeed * kDt);
            }
        }
    } else if (player_.knockbackTicks > 0) {
        StepKnockback(player_.x, player_.y, player_.radius, player_.knockbackVx, player_.knockbackVy,
                      player_.knockbackTicks);
    }

    // 2. 열린 문 진입 시 슬라이드 방 전환 시작
    TryStartRoomTransition();
    if (transition_.active) {
        tick_++;
        return;
    }

    // 3. 유물 받침대 줍기 또는 플레이어 근접 베기·풀피 검기
    if (startedAttackThisTick) {
        if (!TryPickupNearbyRelic()) {
            PerformPlayerAttack();
        }
    }

    // 4. 투사체 이동 및 충돌/반사 처리
    UpdateProjectiles();

    // 5. 스크립트 틱 실행
    playerDistFieldDirty_ = true;
    for (Enemy& enemy : enemies_) {
        enemy.chaseVx = 0.0f;
        enemy.chaseVy = 0.0f;
    }
    runtime_.Tick();

    // 6. 적 넉백 및 이동 적용
    for (Enemy& enemy : enemies_) {
        if (enemy.dead) {
            continue;
        }
        if (enemy.knockbackTicks > 0) {
            enemy.dashing = false;
            enemy.dashTicks = 0;
            StepEnemyKnockback(enemy);
            continue;
        }
        if (enemy.stunTicks > 0) {
            enemy.dashing = false;
            enemy.dashTicks = 0;
            continue;
        }
        if (enemy.dashing) {
            float prevX = enemy.x;
            float prevY = enemy.y;
            float nextX = enemy.x + enemy.dashVx * kDt;
            float nextY = enemy.y + enemy.dashVy * kDt;
            int pillarTx = -1;
            int pillarTy = -1;
            if (enemy.isBoss &&
                FindCollidingPillar(nextX, nextY, enemy.radius, pillarTx, pillarTy)) {
                if (currentRoomIndex_ >= 0 && static_cast<size_t>(currentRoomIndex_) < floor_.rooms.size()) {
                    floor_.rooms[static_cast<size_t>(currentRoomIndex_)]
                        .tiles[static_cast<size_t>(pillarTy * kRoomWidth + pillarTx)] = TileKind::Floor;
                }
                enemy.dashing = false;
                enemy.dashTicks = 0;
                enemy.telegraph = TelegraphKind::None;
                enemy.hasMoveTarget = false;
                enemy.chaseVx = 0.0f;
                enemy.chaseVy = 0.0f;
                hitstopTicks_ = std::max(hitstopTicks_, kParryHitstopTicks);
                EmitSfx(SfxId::PillarCrash);
                const bool lethal = enemy.hp > 0 && enemy.hp <= 2;
                ApplyDirectEnemyDamage(enemy, 2);
                if (!lethal && !enemy.dead) {
                    enemy.stunTicks = std::max(enemy.stunTicks, 132);
                    if (auto* sched = runtime_.Scheduler(); sched && enemy.instance >= 0) {
                        sched->SendEvent(enemy.instance, "PillarCrash", {});
                    }
                }
                continue;
            }
            TryMove(enemy.x, enemy.y, enemy.radius, enemy.dashVx * kDt, enemy.dashVy * kDt, /*blockDoors=*/true);
            if (!enemy.dashHitPlayer && player_.hp > 0 &&
                Distance(enemy.x, enemy.y, player_.x, player_.y) <= enemy.radius + player_.radius + 0.1f) {
                IncomingHitResult res =
                    ResolvePlayerIncomingHit(&enemy, enemy.x - player_.x, enemy.y - player_.y, enemy.dashVx,
                                             enemy.dashVy, enemy.dashDamage, enemy.dashUnparryable);
                if (res == IncomingHitResult::Parried || res == IncomingHitResult::Hit ||
                    res == IncomingHitResult::Guarded) {
                    enemy.dashHitPlayer = true;
                    enemy.dashing = false;
                    enemy.dashTicks = 0;
                }
            }
            if (enemy.dashing) {
                enemy.dashTicks--;
                if (enemy.dashTicks <= 0 || Distance(prevX, prevY, enemy.x, enemy.y) < 1e-4f) {
                    enemy.dashing = false;
                    enemy.dashTicks = 0;
                }
            }
            continue;
        }
        if (enemy.hasMoveTarget) {
            float dx = enemy.targetX - enemy.x;
            float dy = enemy.targetY - enemy.y;
            float dist = std::sqrt(dx * dx + dy * dy);
            float step = enemy.moveSpeed * kDt;
            if (dist <= std::max(kArrivalEpsilon, step)) {
                TryMove(enemy.x, enemy.y, enemy.radius, dx, dy, /*blockDoors=*/true);
                enemy.hasMoveTarget = false;
                enemy.arrived = true;
            } else {
                float prevX = enemy.x;
                float prevY = enemy.y;
                TryMove(enemy.x, enemy.y, enemy.radius, (dx / dist) * step, (dy / dist) * step, /*blockDoors=*/true);
                if (Distance(prevX, prevY, enemy.x, enemy.y) < 1e-4f) {
                    enemy.hasMoveTarget = false;
                    enemy.arrived = true;
                }
            }
        } else if (std::abs(enemy.chaseVx) > 1e-4f || std::abs(enemy.chaseVy) > 1e-4f) {
            TryMove(enemy.x, enemy.y, enemy.radius, enemy.chaseVx * kDt, enemy.chaseVy * kDt, /*blockDoors=*/true);
        }
    }

    // 7. 가시 함정 피격 판정
    UpdateSpikeTraps();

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

    if (player_.hp <= 0 && runState_ == RunState::Playing) {
        runState_ = RunState::Dead;
        runEndTicks_ = 0;
        logs_.push_back("You died.");
        if (logs_.size() > 8) {
            logs_.erase(logs_.begin());
        }
        EmitSfx(SfxId::GameOver);
    }

    tick_++;
}

void World::UpdateSpikeTraps() {
    if (player_.hp > 0 && player_.invulnTicks == 0 && !player_.IsRollInvuln() && !player_.flagSpikeImmune) {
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

    const int enemySpikeDmg = 1 + player_.modEnemySpikeDamageBonus;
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

void World::PerformPlayerAttack() {
    player_.attackCooldownTicks = kPlayerAttackCooldownTicks;
    player_.attackVisualTicks = kPlayerAttackVisualTicks;
    player_.attackSerial++;
    EmitSfx(SfxId::SwordSwing);

    const bool counter = player_.parryCounterTicks > 0;
    if (counter) {
        player_.parryCounterTicks = 0;
    }
    const int meleeDamage = player_.attackDamage + (counter ? kParryCounterDamageBonus : 0);

    auto [fx, fy] = DirectionDelta(player_.facing);
    const float fxf = static_cast<float>(fx);
    const float fyf = static_cast<float>(fy);

    for (Enemy& enemy : enemies_) {
        if (enemy.dead) {
            continue;
        }
        float dx = enemy.x - player_.x;
        float dy = enemy.y - player_.y;
        float dist = std::sqrt(dx * dx + dy * dy);
        if (dist > player_.attackRange + enemy.radius * 0.5f) {
            continue;
        }
        if (dist > 0.25f) {
            float dot = (dx * fxf + dy * fyf) / dist;
            if (dot < kPlayerAttackArcCos) {
                continue;
            }
        }
        enemy.lastHitAttackId = player_.attackSerial;
        float kdx = dist > 1e-4f ? dx : fxf;
        float kdy = dist > 1e-4f ? dy : fyf;
        DamageEnemy(enemy, meleeDamage, kdx, kdy, kSwordKnockbackSpeed, kSwordHitstopTicks);
    }

    if (counter || (player_.hp >= player_.maxHp && player_.maxHp > 0)) {
        ProjectileSpawnDesc beam;
        beam.faction = ProjectileFaction::Player;
        beam.kind = ProjectileKind::SwordBeam;
        beam.x = player_.x + fxf * (player_.radius + 0.22f);
        beam.y = player_.y + fyf * (player_.radius + 0.22f);
        beam.dirX = fxf;
        beam.dirY = fyf;
        beam.speed = kPlayerBeamSpeed;
        beam.radius = kPlayerBeamRadius;
        beam.damage = meleeDamage;
        beam.maxDistance = kPlayerBeamMaxDistance * (counter ? kParryCounterBeamRangeScale : 1.0f);
        beam.lifeTicks = 120;
        beam.ignorePlayerAttackId = player_.attackSerial;
        beam.empowered = counter;
        if (!CollidesCircleWithMap(beam.x, beam.y, beam.radius, /*blockDoors=*/true)) {
            SpawnProjectile(beam);
            EmitSfx(SfxId::SwordBeam);
        }
    }
}

void World::UpdateProjectiles() {
    std::vector<ProjectileSpawnDesc> pendingSplits;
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

        float stepX = proj.vx * kDt;
        float stepY = proj.vy * kDt;
        float stepLen = std::sqrt(stepX * stepX + stepY * stepY);
        int subSteps = std::max(1, static_cast<int>(std::ceil(stepLen / 0.15f)));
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
                        proj.vx = -proj.vx * kReflectedProjectileSpeedScale;
                        proj.vy = -proj.vy * kReflectedProjectileSpeedScale;
                        proj.damage += kReflectedProjectileDamageBonus;
                        proj.distanceTraveled = 0.0f;
                        proj.lifeTicks = std::max(proj.lifeTicks, 180);
                        const float speed = std::sqrt(proj.vx * proj.vx + proj.vy * proj.vy);
                        const float dirX = speed > 1e-4f ? proj.vx / speed : 1.0f;
                        const float dirY = speed > 1e-4f ? proj.vy / speed : 0.0f;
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
                        DamageEnemy(enemy, proj.damage, proj.vx, proj.vy, kSwordKnockbackSpeed, kSwordHitstopTicks);
                        if (proj.reflected && enemy.isBoss && !enemy.dead) {
                            enemy.stunTicks = std::max(enemy.stunTicks, kParryStunTicks);
                            enemy.telegraph = TelegraphKind::None;
                            enemy.hasMoveTarget = false;
                            enemy.chaseVx = 0.0f;
                            enemy.chaseVy = 0.0f;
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
    for (const ProjectileSpawnDesc& split : pendingSplits) {
        int idx = SpawnProjectile(split);
        projectiles_[static_cast<size_t>(idx)].reflected = true;
    }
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
    EmitSfx(lethal ? SfxId::EnemyDie : SfxId::EnemyHit);
    if (auto* sched = runtime_.Scheduler(); sched && enemy.instance >= 0) {
        // 체력을 0 으로 만드는 피격은 Hit 대신 Died 하나만 보낸다
        if (lethal) {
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
    if (player_.hp <= 0) {
        return IncomingHitResult::Ignored;
    }
    if (player_.IsRollInvuln()) {
        if (!player_.rollDodgeTriggered) {
            player_.rollDodgeTriggered = true;
            NotifyRelics("RollDodge");
        }
        return IncomingHitResult::Ignored;
    }

    const bool frontal = IsFrontOfShield(shieldDirX, shieldDirY);
    if (!unparryable && player_.parryTicks > 0 && frontal) {
        OnParrySuccess();
        if (attacker && !attacker->dead) {
            float awayX = attacker->x - player_.x;
            float awayY = attacker->y - player_.y;
            ApplyEnemyKnockback(*attacker, awayX, awayY, kParryEnemyKnockbackSpeed, /*fromParry=*/true);
            attacker->stunTicks = std::max(attacker->stunTicks, kParryStunTicks);
            attacker->telegraph = TelegraphKind::None;
            attacker->hasMoveTarget = false;
            attacker->chaseVx = 0.0f;
            attacker->chaseVy = 0.0f;
            if (auto* sched = runtime_.Scheduler(); sched && attacker->instance >= 0) {
                sched->SendEvent(attacker->instance, "Parried", {});
            }
        }
        EmitSfx(SfxId::ParrySuccess);
        return IncomingHitResult::Parried;
    }

    if (!unparryable && player_.guarding && frontal) {
        player_.guardStamina = std::max(0, player_.guardStamina - 1);
        player_.guardStaminaRegenTicks = kGuardStaminaRegenDelayTicks;
        if (player_.guardStamina == 0) {
            player_.guardBreakTicks = kGuardBreakStunTicks;
            player_.guarding = false;
            player_.parryTicks = 0;
            player_.hp = std::max(0, player_.hp - kGuardBreakDamage);
            player_.hurtFlashTicks = kHurtFlashTicks;
            player_.invulnTicks = kPlayerInvulnTicks;
            roomDamaged_ = true;
            ApplyPlayerKnockback(knockDirX, knockDirY, kHurtKnockbackSpeed);
            hitstopTicks_ = std::max(hitstopTicks_, kPlayerHurtHitstopTicks);
            EmitSfx(SfxId::GuardBreak);
            return IncomingHitResult::Hit;
        }
        player_.guardFlashTicks = kGuardFlashTicks;
        ApplyPlayerKnockback(knockDirX, knockDirY, kGuardKnockbackSpeed);
        EmitSfx(SfxId::ShieldGuard);
        return IncomingHitResult::Guarded;
    }

    if (player_.invulnTicks > 0 || damage <= 0) {
        return IncomingHitResult::Ignored;
    }

    player_.hp = std::max(0, player_.hp - damage);
    player_.hurtFlashTicks = kHurtFlashTicks;
    player_.invulnTicks = kPlayerInvulnTicks;
    roomDamaged_ = true;
    ApplyPlayerKnockback(knockDirX, knockDirY, kHurtKnockbackSpeed);
    hitstopTicks_ = std::max(hitstopTicks_, kPlayerHurtHitstopTicks);
    EmitSfx(SfxId::PlayerHurt);
    NotifyGameMode("PlayerDamaged");
    return IncomingHitResult::Hit;
}

bool World::IsFrontOfShield(float towardSourceX, float towardSourceY) const {
    float len = std::sqrt(towardSourceX * towardSourceX + towardSourceY * towardSourceY);
    if (len <= 1e-4f) {
        return true;
    }
    auto [fx, fy] = DirectionDelta(player_.facing);
    float dot = (towardSourceX * static_cast<float>(fx) + towardSourceY * static_cast<float>(fy)) / len;
    return dot >= kShieldFrontDotMin;
}

void World::OnParrySuccess() {
    player_.parryDecayCount = 0;
    player_.parryRecoveryTicks = 0;
    player_.parryFlashTicks = kParryFlashTicks;
    player_.guardStamina = std::min(player_.maxGuardStamina, player_.guardStamina + 1);
    player_.parryCounterTicks = kParryCounterTicks;
    hitstopTicks_ = std::max(hitstopTicks_, data_.combat.parryHitstopTicks);
    NotifyRelics("Parry");
}

void World::ApplyPlayerKnockback(float dirX, float dirY, float speed) {
    auto [fx, fy] = DirectionDelta(player_.facing);
    SetKnockback(player_.knockbackVx, player_.knockbackVy, player_.knockbackTicks, dirX, dirY, -static_cast<float>(fx),
                 -static_cast<float>(fy), speed);
}

void World::ApplyEnemyKnockback(Enemy& enemy, float dirX, float dirY, float speed, bool fromParry) {
    auto [fx, fy] = DirectionDelta(player_.facing);
    const float scaledSpeed = speed * (1.0f + player_.modKnockbackScaleBonus);
    SetKnockback(enemy.knockbackVx, enemy.knockbackVy, enemy.knockbackTicks, dirX, dirY, static_cast<float>(fx),
                 static_cast<float>(fy), scaledSpeed);
    enemy.wallSlamTriggered = false;
    enemy.knockbackFromParry = fromParry;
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
            sched->SendEvent(enemy.instance, "Died", {});
        } else {
            std::array<loom::Value, 1> args = {loom::Value::Int(damage)};
            sched->SendEvent(enemy.instance, "Hit", args);
        }
    }
}

void World::StepEnemyKnockback(Enemy& enemy) {
    if (enemy.knockbackTicks <= 0) {
        return;
    }
    float dx = enemy.knockbackVx * kDt;
    float dy = enemy.knockbackVy * kDt;
    bool hitX = dx != 0.0f && CollidesCircleWithMap(enemy.x + dx, enemy.y, enemy.radius, /*blockDoors=*/true);
    bool hitY = dy != 0.0f && CollidesCircleWithMap(enemy.x, enemy.y + dy, enemy.radius, /*blockDoors=*/true);
    if (!hitX) {
        enemy.x += dx;
    }
    if (!hitY) {
        enemy.y += dy;
    }
    if ((hitX || hitY) && !enemy.wallSlamTriggered) {
        enemy.wallSlamTriggered = true;
        hitstopTicks_ = std::max(hitstopTicks_, 3);
        EmitSfx(SfxId::WallSlam);
        if (hitX) enemy.knockbackVx = -enemy.knockbackVx;
        if (hitY) enemy.knockbackVy = -enemy.knockbackVy;
        enemy.knockbackVx *= 0.35f;
        enemy.knockbackVy *= 0.35f;
        enemy.knockbackTicks = std::min(enemy.knockbackTicks, 5);
        if (enemy.knockbackFromParry || enemy.stunTicks > 0) {
            enemy.stunTicks += 30;
        }
        ApplyDirectEnemyDamage(enemy, 1 + player_.modWallSlamDamageBonus);
        return;
    }
    enemy.knockbackVx *= kKnockbackDecay;
    enemy.knockbackVy *= kKnockbackDecay;
    enemy.knockbackTicks--;
    if (enemy.knockbackTicks <= 0) {
        enemy.knockbackVx = 0.0f;
        enemy.knockbackVy = 0.0f;
    }
}

bool World::FindCollidingPillar(float cx, float cy, float radius, int& outTx, int& outTy) const {
    int minTx = static_cast<int>(std::floor(cx - radius));
    int maxTx = static_cast<int>(std::floor(cx + radius));
    int minTy = static_cast<int>(std::floor(cy - radius));
    int maxTy = static_cast<int>(std::floor(cy + radius));
    const DungeonRoom& room = CurrentRoom();
    for (int ty = minTy; ty <= maxTy; ++ty) {
        for (int tx = minTx; tx <= maxTx; ++tx) {
            if (room.TileAt(tx, ty) != TileKind::Pillar) {
                continue;
            }
            float closestX = std::clamp(cx, static_cast<float>(tx), static_cast<float>(tx + 1));
            float closestY = std::clamp(cy, static_cast<float>(ty), static_cast<float>(ty + 1));
            float dx = cx - closestX;
            float dy = cy - closestY;
            if (dx * dx + dy * dy < radius * radius) {
                outTx = tx;
                outTy = ty;
                return true;
            }
        }
    }
    return false;
}

void World::UpdatePlayerDistanceField() {
    playerDistField_.fill(-1);
    const DungeonRoom& room = CurrentRoom();
    const int ptx = std::clamp(static_cast<int>(std::floor(player_.x)), 0, kRoomWidth - 1);
    const int pty = std::clamp(static_cast<int>(std::floor(player_.y)), 0, kRoomHeight - 1);
    const int startIdx = pty * kRoomWidth + ptx;

    std::array<int, kRoomWidth * kRoomHeight> queue{};
    int head = 0;
    int tail = 0;
    playerDistField_[static_cast<size_t>(startIdx)] = 0;
    queue[static_cast<size_t>(tail++)] = startIdx;

    static constexpr std::array<std::pair<int, int>, 4> kDirs = {{{0, -1}, {0, 1}, {-1, 0}, {1, 0}}};
    while (head < tail) {
        int cur = queue[static_cast<size_t>(head++)];
        int cx = cur % kRoomWidth;
        int cy = cur / kRoomWidth;
        int nextDist = playerDistField_[static_cast<size_t>(cur)] + 1;
        for (const auto& [ox, oy] : kDirs) {
            int nx = cx + ox;
            int ny = cy + oy;
            if (nx < 0 || nx >= kRoomWidth || ny < 0 || ny >= kRoomHeight) {
                continue;
            }
            int nIdx = ny * kRoomWidth + nx;
            if (playerDistField_[static_cast<size_t>(nIdx)] >= 0) {
                continue;
            }
            if (IsWall(nx, ny) || room.TileAt(nx, ny) == TileKind::Door) {
                continue;
            }
            playerDistField_[static_cast<size_t>(nIdx)] = nextDist;
            queue[static_cast<size_t>(tail++)] = nIdx;
        }
    }
    playerDistFieldDirty_ = false;
}

bool World::HasLineOfSight(float ax, float ay, float bx, float by, float radius) const {
    float dx = bx - ax;
    float dy = by - ay;
    float dist = std::sqrt(dx * dx + dy * dy);
    if (dist <= 1e-4f) {
        return true;
    }
    int steps = std::max(1, static_cast<int>(std::ceil(dist / 0.25f)));
    float probeRadius = radius * 0.85f;
    for (int i = 1; i < steps; ++i) {
        float t = static_cast<float>(i) / static_cast<float>(steps);
        if (CollidesCircleWithMap(ax + dx * t, ay + dy * t, probeRadius, /*blockDoors=*/true)) {
            return false;
        }
    }
    return true;
}

void World::StepKnockback(float& x, float& y, float radius, float& vx, float& vy, int& ticks,
                          bool blockDoors) const {
    if (ticks <= 0) {
        return;
    }
    TryMove(x, y, radius, vx * kDt, vy * kDt, blockDoors);
    vx *= kKnockbackDecay;
    vy *= kKnockbackDecay;
    ticks--;
    if (ticks <= 0) {
        vx = 0.0f;
        vy = 0.0f;
    }
}

void World::TryStartRoomTransition() {
    const DungeonRoom& room = CurrentRoom();
    if (room.doorsLocked) {
        return;
    }

    // 2타일 중앙 문 내부로 진입하면 반대편 문 안쪽으로 슬라이드 전환한다
    if (room.HasDoor(Direction::North) && player_.y <= 0.60f && player_.x >= 9.0f && player_.x <= 11.0f) {
        StartTransition(Direction::North, std::clamp(player_.x, 9.45f, 10.55f), 8.45f);
        return;
    }
    if (room.HasDoor(Direction::South) && player_.y >= 9.40f && player_.x >= 9.0f && player_.x <= 11.0f) {
        StartTransition(Direction::South, std::clamp(player_.x, 9.45f, 10.55f), 1.55f);
        return;
    }
    if (room.HasDoor(Direction::West) && player_.x <= 0.60f && player_.y >= 4.0f && player_.y <= 6.0f) {
        StartTransition(Direction::West, 18.45f, std::clamp(player_.y, 4.45f, 5.55f));
        return;
    }
    if (room.HasDoor(Direction::East) && player_.x >= 19.40f && player_.y >= 4.0f && player_.y <= 6.0f) {
        StartTransition(Direction::East, 1.55f, std::clamp(player_.y, 4.45f, 5.55f));
        return;
    }
}

void World::StartTransition(Direction dir, float toX, float toY) {
    int targetRoom = CurrentRoom().neighbors[static_cast<size_t>(dir)];
    if (targetRoom < 0) {
        return;
    }

    EmitSfx(SfxId::RoomTransition);
    ClearEnemies();
    bufferedAttack_ = false;
    bufferedGuardPress_ = false;
    bufferedRoll_ = false;
    player_.guarding = false;
    player_.parryTicks = 0;
    player_.rollTicks = 0;
    player_.rollCooldownTicks = 0;
    player_.attackVisualTicks = 0;
    player_.knockbackVx = 0.0f;
    player_.knockbackVy = 0.0f;
    player_.knockbackTicks = 0;
    transition_.active = true;
    transition_.fromRoom = currentRoomIndex_;
    transition_.toRoom = targetRoom;
    transition_.direction = dir;
    transition_.tick = 0;
    transition_.durationTicks = kRoomSlideTicks;
    transition_.fromX = player_.x;
    transition_.fromY = player_.y;
    transition_.toX = toX;
    transition_.toY = toY;
    player_.facing = dir;

    currentRoomIndex_ = targetRoom;
    DungeonRoom& nextRoom = floor_.rooms[static_cast<size_t>(targetRoom)];
    nextRoom.visited = true;
    nextRoom.discovered = true;
    for (int neighbor : nextRoom.neighbors) {
        if (neighbor >= 0) {
            floor_.rooms[static_cast<size_t>(neighbor)].discovered = true;
        }
    }
}

void World::EnsurePlayerOutsideWalls() {
    if (!CollidesCircleWithMap(player_.x, player_.y, player_.radius)) {
        return;
    }
    float bestDist = 1e9f;
    float bestX = player_.x;
    float bestY = player_.y;
    bool found = false;
    for (int ty = 1; ty < kMapHeight - 1; ++ty) {
        for (int tx = 1; tx < kMapWidth - 1; ++tx) {
            if (IsWall(tx, ty)) {
                continue;
            }
            float cx = static_cast<float>(tx) + 0.5f;
            float cy = static_cast<float>(ty) + 0.5f;
            if (CollidesCircleWithMap(cx, cy, player_.radius)) {
                continue;
            }
            float d = Distance(player_.x, player_.y, cx, cy);
            if (!found || d < bestDist) {
                found = true;
                bestDist = d;
                bestX = cx;
                bestY = cy;
            }
        }
    }
    if (found) {
        player_.x = bestX;
        player_.y = bestY;
    }
}

std::string_view World::EnemyStateName(size_t index) const {
    const auto* sched = runtime_.Scheduler();
    if (!sched || index >= enemies_.size() || enemies_[index].instance < 0) {
        return "-";
    }
    return sched->StateNameOf(enemies_[index].instance);
}

bool World::IsWall(int tx, int ty) const { return IsRoomWall(currentRoomIndex_, tx, ty); }

bool World::IsRoomWall(int roomIndex, int tx, int ty) const {
    if (roomIndex < 0 || static_cast<size_t>(roomIndex) >= floor_.rooms.size()) {
        return true;
    }
    const DungeonRoom& room = floor_.rooms[static_cast<size_t>(roomIndex)];
    if (room.TileAt(tx, ty) == TileKind::Door) {
        return room.doorsLocked;
    }
    return room.IsWall(tx, ty);
}

void World::TryMove(float& x, float& y, float radius, float dx, float dy, bool blockDoors) const {
    if (dx != 0.0f && !CollidesCircleWithMap(x + dx, y, radius, blockDoors)) {
        x += dx;
    }
    if (dy != 0.0f && !CollidesCircleWithMap(x, y + dy, radius, blockDoors)) {
        y += dy;
    }
}

bool World::CollidesCircleWithMap(float cx, float cy, float radius, bool blockDoors) const {
    int minTx = static_cast<int>(std::floor(cx - radius));
    int maxTx = static_cast<int>(std::floor(cx + radius));
    int minTy = static_cast<int>(std::floor(cy - radius));
    int maxTy = static_cast<int>(std::floor(cy + radius));

    const DungeonRoom& room = CurrentRoom();
    for (int ty = minTy; ty <= maxTy; ++ty) {
        for (int tx = minTx; tx <= maxTx; ++tx) {
            bool blocked = IsWall(tx, ty) || (blockDoors && room.TileAt(tx, ty) == TileKind::Door);
            if (!blocked) {
                continue;
            }
            float closestX = std::clamp(cx, static_cast<float>(tx), static_cast<float>(tx + 1));
            float closestY = std::clamp(cy, static_cast<float>(ty), static_cast<float>(ty + 1));
            float dx = cx - closestX;
            float dy = cy - closestY;
            if (dx * dx + dy * dy < radius * radius) {
                return true;
            }
        }
    }
    return false;
}

void World::EmitSfx(SfxId sfx) { sfxEvents_.push_back(sfx); }

std::vector<SfxId> World::ConsumeSfxEvents() {
    std::vector<SfxId> out;
    out.swap(sfxEvents_);
    return out;
}

}  // namespace game
