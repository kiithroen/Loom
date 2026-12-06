// 적·투사체 스폰과 액터 조회. 인스턴스 번호·핸들로 적·가시 함정을 찾는다(번호 대응은 framework::ObjectTable 이 갖는다)

#include "WorldInternal.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace game {
using namespace detail;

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
    EnemySpawnDesc desc;  // scriptName 은 기본값으로 두어 SpawnEnemy 가 정의의 스크립트, 없으면 Enemy 를 고르게 한다
    desc.defId = def->id;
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

int World::SpawnStressEnemies(int count) {
    if (count <= 0 || transition_.active || currentRoomIndex_ < 0 ||
        static_cast<size_t>(currentRoomIndex_) >= floor_.rooms.size()) {
        return 0;
    }
    std::vector<const EnemyDef*> defs;
    for (const EnemyDef& def : data_.enemies) {
        if (!def.isBoss) {
            defs.push_back(&def);
        }
    }
    // 바닥 칸만 쓴다. 함정·물·용암·부서질 것과 문 칸, 플레이어 둘레는 뺀다
    const DungeonRoom& room = CurrentRoom();
    std::vector<std::pair<int, int>> cells;
    for (int ty = 0; ty < room.height; ++ty) {
        for (int tx = 0; tx < room.width; ++tx) {
            const float cx = static_cast<float>(tx) + 0.5f;
            const float cy = static_cast<float>(ty) + 0.5f;
            if (room.TileAt(tx, ty) == TileKind::Floor && Distance(cx, cy, player_.x, player_.y) >= kStressClearRadius) {
                cells.emplace_back(tx, ty);
            }
        }
    }
    if (defs.empty() || cells.empty()) {
        return 0;
    }
    // 칸을 한 바퀴 돌 때마다 칸 안에서 무리수 간격만큼 비켜 세운다. 몸이 칸 밖으로 나가지 않을 만큼만 움직인다
    int spawned = 0;
    for (int i = 0; i < count; ++i) {
        const auto [tx, ty] = cells[static_cast<size_t>(i) % cells.size()];
        const size_t lap = static_cast<size_t>(i) / cells.size();
        const EnemyDef& def = *defs[static_cast<size_t>(i) % defs.size()];
        const float slack = std::max(0.0f, 0.5f - def.radius);
        const float fx = std::fmod(static_cast<float>(lap) * 0.618034f, 1.0f) * 2.0f - 1.0f;
        const float fy = std::fmod(static_cast<float>(lap) * 0.414214f, 1.0f) * 2.0f - 1.0f;
        EnemySpawnDesc desc;
        desc.defId = def.id;
        desc.x = static_cast<float>(tx) + 0.5f + slack * fx;
        desc.y = static_cast<float>(ty) + 0.5f + slack * fy;
        if (SpawnEnemy(desc) < 0) {
            break;
        }
        ++spawned;
    }
    return spawned;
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

    auto* sched = runtime_.Scheduler();
    if (!sched) {
        return enemies_.Add(std::move(enemy));  // 스크립트를 읽지 않은 헤드리스 월드
    }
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
    return enemies_.Spawn(*sched, scriptToRun, combinedFields, std::move(enemy));
}

loom::ObjectHandle World::EnemyHandle(size_t index) const {
    const auto* sched = runtime_.Scheduler();
    if (!sched) {
        return {};
    }
    return enemies_.HandleOf(*sched, index);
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

Enemy* World::FindEnemyByInstance(int instance) { return enemies_.Find(instance); }

const Enemy* World::FindEnemyByInstance(int instance) const { return enemies_.Find(instance); }

SpikeTrap* World::FindSpikeByInstance(int instance) { return spikeTraps_.Find(instance); }

const SpikeTrap* World::FindSpikeByInstance(int instance) const { return spikeTraps_.Find(instance); }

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

std::string_view World::EnemyStateName(size_t index) const {
    const auto* sched = runtime_.Scheduler();
    if (!sched || !enemies_.IsLive(index) || enemies_[index].instance < 0) {
        return "-";
    }
    return sched->StateNameOf(enemies_[index].instance);
}

}  // namespace game
