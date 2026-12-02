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
constexpr int kPlayerAttackCooldownTicks = 24;
constexpr int kPlayerAttackVisualTicks = 10;
constexpr int kHurtFlashTicks = 8;
constexpr int kEnemyAttackFlashTicks = 10;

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

    host.ObjectProperty("Pos", [this](loom::ObjectHandle target) -> loom::Vec2 {
        const Enemy* enemy = FindEnemyByHandle(target);
        return enemy ? loom::Vec2{enemy->x, enemy->y} : loom::Vec2{};
    });
    host.ObjectProperty("Hp", [this](loom::ObjectHandle target) -> int64_t {
        const Enemy* enemy = FindEnemyByHandle(target);
        return enemy ? static_cast<int64_t>(enemy->hp) : 0;
    });
    host.ObjectProperty("IsAlive", [this](loom::ObjectHandle target) -> bool {
        auto* sched = runtime_.Scheduler();
        return sched && sched->IsAlive(target);
    });
    host.Bind("PlayerPos", [this]() -> loom::Vec2 { return {player_.x, player_.y}; });

    host.Bind("MoveTowardPlayer", [this](loom::HostSelf self, double speed) {
        Enemy* enemy = FindEnemyByInstance(self.id);
        if (!enemy || enemy->dead || speed <= 0.0) {
            return;
        }
        float dx = player_.x - enemy->x;
        float dy = player_.y - enemy->y;
        float dist = std::sqrt(dx * dx + dy * dy);
        if (dist <= 1e-4f) {
            return;
        }
        float v = static_cast<float>(speed);
        enemy->chaseVx = (dx / dist) * v;
        enemy->chaseVy = (dy / dist) * v;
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

    host.Bind("SetTelegraph", [this](loom::HostSelf self, bool on) {
        if (Enemy* enemy = FindEnemyByInstance(self.id)) {
            enemy->telegraph = on;
        }
    });

    host.Bind("MeleeAttack", [this](loom::HostSelf self, double range, int64_t damage) {
        Enemy* enemy = FindEnemyByInstance(self.id);
        if (!enemy || enemy->dead || damage <= 0) {
            return;
        }
        enemy->attackFlashTicks = kEnemyAttackFlashTicks;
        if (Distance(enemy->x, enemy->y, player_.x, player_.y) <= static_cast<float>(range)) {
            player_.hp = std::max(0, player_.hp - static_cast<int>(damage));
            player_.hurtFlashTicks = kHurtFlashTicks;
        }
    });

    host.Bind("SetDead", [this](loom::HostSelf self) {
        Enemy* enemy = FindEnemyByInstance(self.id);
        if (!enemy) {
            return;
        }
        enemy->dead = true;
        enemy->telegraph = false;
        enemy->hasMoveTarget = false;
        enemy->chaseVx = 0.0f;
        enemy->chaseVy = 0.0f;
    });

    loom::HostFunction sendFn{
        "Send",
        {loom::HostType::Object, loom::HostType::String, loom::HostType::Any},
        true,
        loom::HostType::Bool,
        [this](loom::HostCall& call) -> std::optional<std::string> {
            loom::ObjectHandle target = call.args[0].handle;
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
}

bool World::LoadRooms(const std::filesystem::path& dir, std::string& error) {
    RoomTemplateSet next;
    if (!next.LoadDirectory(dir, error)) {
        return false;
    }
    roomTemplates_ = std::move(next);
    ApplyTemplatesToFloor(floor_, roomTemplates_);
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
    EnsurePlayerOutsideWalls();
    return true;
}

bool World::ReloadScripts(const std::filesystem::path& dir, std::string& error) {
    if (!runtime_.LoadDirectory(dir, error, kTickRate)) {
        return false;
    }
    ClearEnemies();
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
    tick_ = 0;
    random_->Reset();  // 같은 입력이면 리셋 뒤에도 같은 수열이 나와야 한다
    relicSlots_.fill(0);

    floor_ = GenerateDungeonFloor(seed_, roomTemplates_);
    currentRoomIndex_ = floor_.startRoom;
    transition_ = {};
    player_ = Player{};
    ApplyCurrentRoomSpawn();

    std::string err;
    runtime_.ResetScheduler(&err);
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

void World::ClearEnemies() {
    if (auto* sched = runtime_.Scheduler()) {
        for (const Enemy& enemy : enemies_) {
            if (enemy.instance >= 0 && sched->IsAlive(enemy.instance)) {
                sched->Despawn(enemy.instance);
            }
        }
    }
    enemies_.clear();
    instanceToEnemy_.clear();
}

void World::SetPlayerPosition(float x, float y) {
    player_.x = x;
    player_.y = y;
}

int World::SpawnEnemy(const EnemySpawnDesc& desc) {
    Enemy enemy;
    enemy.x = desc.x;
    enemy.y = desc.y;
    enemy.hp = desc.hp;
    enemy.maxHp = desc.hp;

    if (auto* sched = runtime_.Scheduler()) {
        loom::SpawnResult spawned = sched->SpawnScript(desc.scriptName, desc.fields);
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
        }
        tick_++;
        return;
    }

    if (player_.attackCooldownTicks > 0) player_.attackCooldownTicks--;
    if (player_.attackVisualTicks > 0) player_.attackVisualTicks--;
    if (player_.hurtFlashTicks > 0) player_.hurtFlashTicks--;
    for (Enemy& enemy : enemies_) {
        if (enemy.hurtFlashTicks > 0) enemy.hurtFlashTicks--;
        if (enemy.attackFlashTicks > 0) enemy.attackFlashTicks--;
    }

    // 1. 플레이어 이동 및 4방향 바라보기 스냅
    float mx = input.moveX;
    float my = input.moveY;
    float len = std::sqrt(mx * mx + my * my);
    if (len > 1e-4f) {
        player_.facing = SnapFacing(mx, my);
        if (len > 1.0f) {
            mx /= len;
            my /= len;
        }
        TryMove(player_.x, player_.y, player_.radius, mx * player_.speed * kDt, my * player_.speed * kDt);
    }

    // 2. 열린 문 진입 시 슬라이드 방 전환 시작
    TryStartRoomTransition();
    if (transition_.active) {
        tick_++;
        return;
    }

    // 3. 플레이어 공격
    if (input.attack && player_.attackCooldownTicks == 0) {
        player_.attackCooldownTicks = kPlayerAttackCooldownTicks;
        player_.attackVisualTicks = kPlayerAttackVisualTicks;
        for (Enemy& enemy : enemies_) {
            if (!enemy.dead && Distance(player_.x, player_.y, enemy.x, enemy.y) <= player_.attackRange) {
                enemy.hp = std::max(0, enemy.hp - 1);
                enemy.hurtFlashTicks = kHurtFlashTicks;
                if (auto* sched = runtime_.Scheduler(); sched && enemy.instance >= 0) {
                    std::array<loom::Value, 1> args = {loom::Value::Int(1)};
                    sched->SendEvent(enemy.instance, "Hit", args);
                }
            }
        }
    }

    // 4. 스크립트 틱 실행
    for (Enemy& enemy : enemies_) {
        enemy.chaseVx = 0.0f;
        enemy.chaseVy = 0.0f;
    }
    runtime_.Tick();

    // 5. 적 이동 적용
    for (Enemy& enemy : enemies_) {
        if (enemy.dead) {
            continue;
        }
        if (enemy.hasMoveTarget) {
            float dx = enemy.targetX - enemy.x;
            float dy = enemy.targetY - enemy.y;
            float dist = std::sqrt(dx * dx + dy * dy);
            float step = enemy.moveSpeed * kDt;
            if (dist <= std::max(kArrivalEpsilon, step)) {
                TryMove(enemy.x, enemy.y, enemy.radius, dx, dy);
                enemy.hasMoveTarget = false;
                enemy.arrived = true;
            } else {
                float prevX = enemy.x;
                float prevY = enemy.y;
                TryMove(enemy.x, enemy.y, enemy.radius, (dx / dist) * step, (dy / dist) * step);
                if (Distance(prevX, prevY, enemy.x, enemy.y) < 1e-4f) {
                    enemy.hasMoveTarget = false;
                    enemy.arrived = true;
                }
            }
        } else if (std::abs(enemy.chaseVx) > 1e-4f || std::abs(enemy.chaseVy) > 1e-4f) {
            TryMove(enemy.x, enemy.y, enemy.radius, enemy.chaseVx * kDt, enemy.chaseVy * kDt);
        }
    }

    tick_++;
}

void World::TryStartRoomTransition() {
    const DungeonRoom& room = CurrentRoom();
    if (!room.cleared) {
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

    ClearEnemies();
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
        return !room.cleared;
    }
    return room.IsWall(tx, ty);
}

void World::TryMove(float& x, float& y, float radius, float dx, float dy) const {
    if (dx != 0.0f && !CollidesCircleWithMap(x + dx, y, radius)) {
        x += dx;
    }
    if (dy != 0.0f && !CollidesCircleWithMap(x, y + dy, radius)) {
        y += dy;
    }
}

bool World::CollidesCircleWithMap(float cx, float cy, float radius) const {
    int minTx = static_cast<int>(std::floor(cx - radius));
    int maxTx = static_cast<int>(std::floor(cx + radius));
    int minTy = static_cast<int>(std::floor(cy - radius));
    int maxTy = static_cast<int>(std::floor(cy + radius));

    for (int ty = minTy; ty <= maxTy; ++ty) {
        for (int tx = minTx; tx <= maxTx; ++tx) {
            if (!IsWall(tx, ty)) {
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

}  // namespace game
