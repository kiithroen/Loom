#include "WorldInternal.h"

#include <algorithm>
#include <cmath>

#include "Loom/StdLib.h"

namespace game {
using namespace detail;

// 스크립트에 노출하는 호스트 함수·속성·enum을 모두 등록한다. 등록 순서가 호스트 시그니처 순서이므로
// 바꾸면 컴파일된 바이트코드와 호스트가 어긋나 로드가 거부된다. 구성은 위에서부터
// 오브젝트 속성, 적 이동·공격, 방 연출·스폰, 플레이어 스탯·유물·스킬, 로그, 대기(Wait*) 함수, 플레이어 동작 순이다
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
                const Actor* actor = FindActorByHandle(target);
                if (!actor) {
                    return std::string("유효하지 않은 object 핸들의 Pos 에 접근했다");
                }
                call.result = loom::Value::Vec2({actor->x, actor->y});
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
                const Actor* actor = FindActorByHandle(target);
                if (!actor) {
                    return std::string("유효하지 않은 object 핸들의 Hp 에 접근했다");
                }
                call.result = loom::Value::Int(actor->hp);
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
    host.ObjectProperty("MaxHp", [this](loom::ObjectHandle target) -> int64_t {
        const Actor* actor = FindActorByHandle(target);
        return actor ? static_cast<int64_t>(actor->maxHp) : 0;
    });
    host.ObjectProperty("Speed", [this](loom::ObjectHandle target) -> double {
        const Actor* actor = FindActorByHandle(target);
        return actor ? static_cast<double>(actor->speed) : 0.0;
    });
    host.ObjectProperty("Damage", [this](loom::ObjectHandle target) -> int64_t {
        const Actor* actor = FindActorByHandle(target);
        return actor ? static_cast<int64_t>(actor->damage) : 0;
    });
    host.ObjectProperty("Facing", [this](loom::ObjectHandle target) -> loom::Vec2 {
        const Actor* actor = FindActorByHandle(target);
        if (!actor) {
            return {0.0f, 1.0f};
        }
        auto [fx, fy] = DirectionDelta(actor->facing);
        return {static_cast<float>(fx), static_cast<float>(fy)};
    });
    host.Bind("PlayerPos", [this]() -> loom::Vec2 { return {player_.x, player_.y}; });
    host.Bind("PlayerHp", [this]() -> int64_t { return player_.hp; });
    host.Bind("PlayerMaxHp", [this]() -> int64_t { return player_.maxHp; });
    host.Bind("PlayerAttackDamage", [this]() -> int64_t { return player_.damage; });
    host.Bind("LastAttackWasCounter", [this]() -> bool { return player_.lastAttackWasCounter; });
    host.Bind("FireSwordBeam", [this](bool empowered) { FirePlayerSwordBeam(empowered); });

    // 시야가 가려지면 플레이어 BFS 거리장에서 더 가까운 이웃 타일로 향해 모서리를 우회한다.
    // 대각 이동은 인접한 두 직교 타일이 모두 막히지 않은 경우에만 후보로 삼는다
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
            const DungeonRoom& room = CurrentRoom();
            const int etx = std::clamp(static_cast<int>(std::floor(enemy->x)), 0, room.width - 1);
            const int ety = std::clamp(static_cast<int>(std::floor(enemy->y)), 0, room.height - 1);
            static constexpr std::array<std::pair<int, int>, 8> kDirs = {{
                {0, -1}, {0, 1}, {-1, 0}, {1, 0}, {-1, -1}, {1, -1}, {-1, 1}, {1, 1},
            }};
            int bestDist = 1'000'000;
            int bestTx = -1;
            int bestTy = -1;
            for (const auto& [ox, oy] : kDirs) {
                int ntx = etx + ox;
                int nty = ety + oy;
                if (ntx < 0 || ntx >= room.width || nty < 0 || nty >= room.height) {
                    continue;
                }
                if (ox != 0 && oy != 0) {
                    int d1 = playerDistField_[static_cast<size_t>(ety * room.width + (etx + ox))];
                    int d2 = playerDistField_[static_cast<size_t>((ety + oy) * room.width + etx)];
                    if (d1 < 0 || d2 < 0) {
                        continue;
                    }
                }
                int nd = playerDistField_[static_cast<size_t>(nty * room.width + ntx)];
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
        enemy->move.chaseVx = (dx / dist) * v;
        enemy->move.chaseVy = (dy / dist) * v;
    });

    host.Bind("MoveDir", [this](loom::HostSelf self, loom::Vec2 dir, double speed) {
        Actor* actor = FindActorByInstance(self.id);
        if (!actor || actor->dead || actor->stunTicks > 0 || speed <= 0.0) {
            return;
        }
        float len = std::sqrt(dir.x * dir.x + dir.y * dir.y);
        if (len <= 1e-4f) {
            return;
        }
        float v = static_cast<float>(speed);
        actor->move.chaseVx = (dir.x / len) * v;
        actor->move.chaseVy = (dir.y / len) * v;
    });

    host.Bind("StopMove", [this](loom::HostSelf self) {
        Actor* actor = FindActorByInstance(self.id);
        if (!actor) {
            return;
        }
        actor->move.hasTarget = false;
        actor->move.chaseVx = 0.0f;
        actor->move.chaseVy = 0.0f;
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
        Actor* actor = FindActorByInstance(self.id);
        if (!actor || actor->dead || actor->stunTicks > 0 || speed <= 0.0 || damage <= 0) {
            return;
        }
        float len = std::sqrt(dir.x * dir.x + dir.y * dir.y);
        if (len <= 1e-4f) {
            return;
        }
        float nx = dir.x / len;
        float ny = dir.y / len;
        ProjectileSpawnDesc desc;
        desc.faction = actor->faction == Faction::Player ? ProjectileFaction::Player : ProjectileFaction::Enemy;
        desc.kind = ProjectileKind::Arrow;
        if (actor->faction == Faction::Player) {
            desc.x = actor->x;
            desc.y = actor->y;
            desc.empowered = true;
            desc.maxDistance = 24.0f;
            desc.lifeTicks = 180;
        } else {
            float spawnX = actor->x + nx * (actor->radius + 0.18f);
            float spawnY = actor->y + ny * (actor->radius + 0.18f);
            if (CollidesCircleWithMap(spawnX, spawnY, 0.16f, true)) {
                spawnX = actor->x;
                spawnY = actor->y;
            }
            desc.x = spawnX;
            desc.y = spawnY;
            desc.sourceEnemyInstance = self.id;
        }
        desc.dirX = nx;
        desc.dirY = ny;
        desc.speed = static_cast<float>(speed);
        desc.damage = static_cast<int>(damage);
        SpawnProjectile(desc);
        EmitSfx(actor->faction == Faction::Player ? SfxId::SwordBeam : SfxId::EnemyShoot);
    });

    host.Bind("SetDead", [this](loom::HostSelf self) {
        Actor* actor = FindActorByInstance(self.id);
        if (!actor) {
            return;
        }
        const bool wasDead = actor->dead;
        actor->dead = true;
        actor->guard.active = false;
        actor->guard.parryTicks = 0;
        actor->telegraph = TelegraphKind::None;
        actor->stunTicks = 0;
        actor->move.hasTarget = false;
        actor->move.chaseVx = 0.0f;
        actor->move.chaseVy = 0.0f;
        actor->dash.active = false;
        actor->dash.vx = 0.0f;
        actor->dash.vy = 0.0f;
        actor->dash.ticks = 0;
        actor->knockback.vx = 0.0f;
        actor->knockback.vy = 0.0f;
        actor->knockback.ticks = 0;
        if (actor->faction == Faction::Enemy && !wasDead) {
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
                        int tx = std::clamp(startX + dx, 2, room.width - 3);
                        int ty = std::clamp(startY + dy, 2, room.height - 3);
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
                TileCoord spot = findFloorSpot(room.width / 2, room.height / 2, {});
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
        const char* bossId =
            floor_.floorNumber == 1 ? "CryptGuardian" : (floor_.floorNumber == 2 ? "MireHydra" : "AbyssalLord");
        const DungeonRoom& room = floor_.rooms[static_cast<size_t>(currentRoomIndex_)];
        if (room.bossSpawns.empty()) {
            EnemySpawnDesc desc;
            desc.defId = bossId;
            desc.x = static_cast<float>(room.width) * 0.5f;
            desc.y = static_cast<float>(room.height) * 0.35f;
            SpawnEnemy(desc);
            return;
        }
        for (const TileCoord& pos : room.bossSpawns) {
            EnemySpawnDesc desc;
            desc.defId = bossId;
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
            return {static_cast<float>(CurrentRoom().width) * 0.5f, static_cast<float>(CurrentRoom().height) * 0.5f};
        }
        const auto& spawns = floor_.rooms[static_cast<size_t>(currentRoomIndex_)].enemySpawns;
        if (index < 0 || static_cast<size_t>(index) >= spawns.size()) {
            return {static_cast<float>(CurrentRoom().width) * 0.5f, static_cast<float>(CurrentRoom().height) * 0.5f};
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
            return {static_cast<float>(CurrentRoom().width) * 0.5f, static_cast<float>(CurrentRoom().height) * 0.35f};
        }
        const auto& spawns = floor_.rooms[static_cast<size_t>(currentRoomIndex_)].bossSpawns;
        if (index < 0 || static_cast<size_t>(index) >= spawns.size()) {
            return {static_cast<float>(CurrentRoom().width) * 0.5f, static_cast<float>(CurrentRoom().height) * 0.35f};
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
            player_.damage = static_cast<int>(attackDamage);
        }
        if (speed > 0.0) {
            player_.speed = static_cast<float>(speed);
        }
    });

    host.Bind("GrantRelicById", [this](std::string_view id) -> bool {
        return GrantRelic(id);
    });

    host.Enum("PlayerFlag", {{"SpikeImmune", 0}, {"WaterImmune", 1}, {"LavaImmune", 2}});
    host.Enum("PlayerMod", {{"EnemySpikeDamageBonus", 0},
                            {"KnockbackScaleBonus", 1},
                            {"WallSlamDamageBonus", 2},
                            {"RollCooldownScale", 3},
                            {"SkillCooldownScale", 4}});

    host.Bind("SetPlayerFlag", [this](int64_t flag, bool enabled) {
        if (flag == 0) {
            player_.mods.spikeImmune = enabled;
        } else if (flag == 1) {
            player_.mods.waterImmune = enabled;
        } else if (flag == 2) {
            player_.mods.lavaImmune = enabled;
        }
    });

    host.Bind("AddPlayerMod", [this](int64_t mod, double delta) {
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

    host.Bind("RotateVec2", [](loom::Vec2 v, double deg) -> loom::Vec2 {
        float rad = static_cast<float>(deg) * (3.14159265f / 180.0f);
        float c = std::cos(rad);
        float s = std::sin(rad);
        return {v.x * c - v.y * s, v.x * s + v.y * c};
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
    host.Bind("EquipWeapon", [this](std::string_view id) -> bool {
        return EquipWeapon(id);
    });
    host.Bind("PlayerMeleeBox",
              [this](double forwardOffset, double range, double halfWidth, int64_t damageBonus,
                     double knockbackScale, int64_t lungeTicks, double lungeSpeed) {
                  PlayerMeleeBox(static_cast<float>(forwardOffset), static_cast<float>(range),
                                 static_cast<float>(halfWidth), static_cast<int>(damageBonus),
                                 static_cast<float>(knockbackScale), static_cast<int>(lungeTicks),
                                 static_cast<float>(lungeSpeed));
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

    // 이동 대기. 도착하거나 대상이 사라지면 끝나고, 상태 전환 등으로 끊기면 취소 콜백이 이동 목표를 지운다
    host.BindWait("WaitMoveTo", [this](loom::HostSelf self, loom::Vec2 to, double speed) -> loom::WaitResult<> {
        Enemy* enemy = FindEnemyByInstance(self.id);
        if (!enemy) {
            return loom::WaitResult<>::Done();
        }
        float sp = static_cast<float>(speed);
        if (sp <= 0.0f || Distance(enemy->x, enemy->y, to.x, to.y) <= kArrivalEpsilon) {
            enemy->move.hasTarget = false;
            enemy->move.arrived = true;
            return loom::WaitResult<>::Done();
        }
        enemy->move.hasTarget = true;
        enemy->move.targetX = to.x;
        enemy->move.targetY = to.y;
        enemy->move.speed = sp;
        enemy->move.arrived = false;

        int id = self.id;
        return loom::WaitResult<>::Pending(
            [this, id]() {
                const Enemy* target = FindEnemyByInstance(id);
                return !target || target->move.arrived;
            },
            [this, id]() {
                if (Enemy* target = FindEnemyByInstance(id)) {
                    target->move.hasTarget = false;
                }
            });
    });

    // 돌진 대기. 실제 이동과 플레이어 접촉 판정은 World::Step 의 적 이동 단계에서 처리한다.
    // 돌진이 끝나거나 사망·기절하면 끝나고, 도중에 끊기면 취소 콜백이 돌진 상태를 지운다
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
        enemy->dash.active = true;
        enemy->dash.vx = (dir.x / len) * sp;
        enemy->dash.vy = (dir.y / len) * sp;
        enemy->dash.ticks = static_cast<int>(durationTicks);
        enemy->dash.damage = std::max(1, static_cast<int>(damage));
        enemy->dash.hitPlayer = false;
        enemy->dash.unparryable = unparryable;

        int id = self.id;
        return loom::WaitResult<>::Pending(
            [this, id]() {
                const Enemy* target = FindEnemyByInstance(id);
                return !target || target->dead || !target->dash.active || target->stunTicks > 0;
            },
            [this, id]() {
                if (Enemy* target = FindEnemyByInstance(id)) {
                    target->dash.active = false;
                    target->dash.vx = 0.0f;
                    target->dash.vy = 0.0f;
                    target->dash.ticks = 0;
                }
            });
    });

    host.Bind("CanAttack", [this](loom::HostSelf self) -> bool {
        const Actor* actor = FindActorByInstance(self.id);
        return actor && actor->hp > 0 && actor->attack.cooldownTicks == 0;
    });
    host.Bind("CanRoll", [this](loom::HostSelf self) -> bool {
        const Actor* actor = FindActorByInstance(self.id);
        return actor && actor->hp > 0 && actor->roll.cooldownTicks == 0 && actor->knockback.ticks == 0 &&
               !actor->IsRolling();
    });
    host.Bind("CanPlayerSkill", [this]() -> bool {
        return player_.hp > 0 && player_.skillCooldownTicks == 0 &&
               data_.FindSkill(player_.equippedSkillId) != nullptr;
    });
    host.Bind("CanGuardCancel", [this](loom::HostSelf self) -> bool {
        const Actor* actor = FindActorByInstance(self.id);
        return actor && actor->attack.visualTicks <= 5;
    });
    host.Bind("TryPlayerInteract", [this]() -> bool {
        return TryPickupNearbyRelic() || TryPickupNearbySkill() || TryPickupNearbyWeapon() || TryUseStairs();
    });
    host.Bind("SetMoveScale", [this](loom::HostSelf self, double scale) {
        if (Actor* actor = FindActorByInstance(self.id)) {
            actor->move.scale = static_cast<float>(scale);
        }
    });
    host.Bind("SetLockFacing", [this](loom::HostSelf self, bool locked) {
        if (Actor* actor = FindActorByInstance(self.id)) {
            actor->move.lockFacing = locked;
        }
    });
    host.Bind("PlayerBeginAttack", [this](int64_t cooldownTicks, int64_t visualTicks) {
        player_.attack.cooldownTicks =
            cooldownTicks > 0 ? static_cast<int>(cooldownTicks) : kPlayerAttackCooldownTicks;
        player_.attack.visualTicks =
            visualTicks > 0 ? static_cast<int>(visualTicks) : kPlayerAttackVisualTicks;
        player_.attack.serial++;
        EmitSfx(SfxId::SwordSwing);
        NotifyRelics("PlayerAttack");

        const bool counter = player_.parryCounterTicks > 0;
        player_.lastAttackWasCounter = counter;
        if (counter) {
            player_.parryCounterTicks = 0;
        }
        NotifyGameMode("PlayerAttack");
        if (gameModeInstance_ < 0 && (counter || (player_.hp >= player_.maxHp && player_.maxHp > 0))) {
            FirePlayerSwordBeam(counter);
        }
    });
    // 가드 시작. 연속 입력할수록 패링 창이 줄고(감쇠 횟수는 상한까지), 복구 타이머가 감쇠 횟수를 되돌린다
    host.Bind("BeginGuard", [this](loom::HostSelf self) {
        Actor* actor = FindActorByInstance(self.id);
        if (!actor) {
            return;
        }
        actor->attack.visualTicks = 0;
        actor->attack.lungeTicks = 0;
        actor->guard.parryTicks = ParryWindowForDecay(actor->guard.parryDecayCount) + actor->guard.parryWindowBonusTicks;
        actor->guard.parryDecayCount = std::min(actor->guard.parryDecayCount + 1, kMaxParryDecayCount);
        actor->guard.parryRecoveryTicks = kParryRecoveryTicks;
        actor->guard.active = true;
        actor->guard.justStarted = true;
    });
    host.Bind("EndGuard", [this](loom::HostSelf self) {
        if (Actor* actor = FindActorByInstance(self.id)) {
            actor->guard.active = false;
            actor->guard.parryTicks = 0;
            actor->guard.justStarted = false;
        }
    });
    // 가드 중에는 회복 대기 시간을 다시 채우고, 가드를 풀고 브레이크 상태가 아닐 때만 대기가 끝날 때마다 한 칸씩 회복한다
    host.Bind("RegenGuardStamina", [this](loom::HostSelf self) {
        Actor* actor = FindActorByInstance(self.id);
        if (!actor) {
            return;
        }
        if (actor->guard.active) {
            if (actor->guard.stamina < actor->guard.maxStamina) {
                actor->guard.staminaRegenTicks = kGuardStaminaRegenDelayTicks;
            }
        } else if (actor->guard.breakTicks == 0 && actor->guard.stamina < actor->guard.maxStamina) {
            if (actor->guard.staminaRegenTicks > 0) {
                actor->guard.staminaRegenTicks--;
            }
            if (actor->guard.staminaRegenTicks == 0) {
                actor->guard.stamina++;
                if (actor->guard.stamina < actor->guard.maxStamina) {
                    actor->guard.staminaRegenTicks = kGuardStaminaRegenDelayTicks;
                }
            }
        }
    });
    // 구르기 시작. 플레이어는 입력 방향, 적은 추적 속도 방향으로 구르고 방향이 없으면 바라보는 방향으로 구른다
    host.Bind("BeginRoll", [this](loom::HostSelf self) {
        Actor* actor = FindActorByInstance(self.id);
        if (!actor) {
            return;
        }
        actor->attack.visualTicks = 0;
        actor->attack.lungeTicks = 0;
        float mx = actor->faction == Faction::Player ? currentInput_.moveX : actor->move.chaseVx;
        float my = actor->faction == Faction::Player ? currentInput_.moveY : actor->move.chaseVy;
        float len = std::sqrt(mx * mx + my * my);
        float rdx = mx;
        float rdy = my;
        if (len > 1e-4f) {
            rdx /= len;
            rdy /= len;
            actor->facing = SnapFacing(rdx, rdy);
        } else {
            auto [fx, fy] = DirectionDelta(actor->facing);
            rdx = static_cast<float>(fx);
            rdy = static_cast<float>(fy);
        }
        actor->roll.dirX = rdx;
        actor->roll.dirY = rdy;
        actor->roll.ticks = actor->roll.durationTicks;
        actor->roll.dodgeTriggered = false;
        actor->guard.active = false;
        actor->guard.parryTicks = 0;
        EmitSfx(SfxId::Roll);
    });
    host.Bind("EndRoll", [this](loom::HostSelf self) {
        if (Actor* actor = FindActorByInstance(self.id)) {
            actor->roll.ticks = 0;
        }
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
                    target->roll.ticks = 0;
                }
            });
    });
    // 장착 스킬 스크립트를 새로 띄운다(돌던 스킬 인스턴스는 먼저 없앤다). 쿨타임은 유물 보정 배율을 반영하되 하한이 있다
    host.Bind("PlayerCastSkill", [this]() {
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
