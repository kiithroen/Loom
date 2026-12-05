// 적·투사체 스폰과 액터 조회. 인스턴스 번호·핸들로 적·가시 함정을 찾는다

#include "WorldInternal.h"

#include <cmath>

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

std::string_view World::EnemyStateName(size_t index) const {
    const auto* sched = runtime_.Scheduler();
    if (!sched || index >= enemies_.size() || enemies_[index].instance < 0) {
        return "-";
    }
    return sched->StateNameOf(enemies_[index].instance);
}

}  // namespace game
