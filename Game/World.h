#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Dungeon.h"
#include "Framework/ScriptRuntime.h"
#include "Loom/Diagnostic.h"
#include "Loom/StdLib.h"
#include "Loom/Value.h"

namespace game {

inline constexpr int kTickRate = 60;
inline constexpr int kMapWidth = kRoomWidth;
inline constexpr int kMapHeight = kRoomHeight;
inline constexpr int kRoomSlideTicks = 20;
inline constexpr size_t kMaxRelicSlots = 5;

struct Input {
    float moveX = 0.0f;
    float moveY = 0.0f;
    bool attack = false;
};

struct Player {
    float x = 10.0f;
    float y = 5.5f;
    float radius = 0.35f;
    float speed = 5.0f;  // 타일/초
    Direction facing = Direction::South;
    int hp = 5;
    int maxHp = 5;
    int attackCooldownTicks = 0;
    float attackRange = 1.6f;
    int attackVisualTicks = 0;
    int hurtFlashTicks = 0;
};

struct Enemy {
    int instance = -1;
    float x = 11.5f;
    float y = 6.5f;
    float radius = 0.38f;
    int hp = 3;
    int maxHp = 3;
    bool dead = false;
    bool telegraph = false;
    int hurtFlashTicks = 0;
    int attackFlashTicks = 0;

    bool hasMoveTarget = false;
    float targetX = 0.0f;
    float targetY = 0.0f;
    float moveSpeed = 0.0f;
    bool arrived = false;

    float chaseVx = 0.0f;
    float chaseVy = 0.0f;
};

struct EnemySpawnDesc {
    std::string scriptName = "Enemy";
    float x = 11.5f;
    float y = 6.5f;
    int hp = 3;
    std::vector<loom::FieldInit> fields;
};

struct RoomTransition {
    bool active = false;
    int fromRoom = -1;
    int toRoom = -1;
    Direction direction = Direction::North;
    int tick = 0;
    int durationTicks = kRoomSlideTicks;
    float fromX = 0.0f;
    float fromY = 0.0f;
    float toX = 0.0f;
    float toY = 0.0f;
};

// raylib과 독립된 헤드리스 탑다운 던전 시뮬레이션. 창 루프와 결정적 틱 테스트가 공유한다
class World {
public:
    World();

    bool LoadRooms(const std::filesystem::path& dir, std::string& error);
    bool LoadRoomUnits(std::span<const RoomTemplateUnit> units, std::string& error);

    bool ReloadScripts(const std::filesystem::path& dir, std::string& error);
    bool LoadScript(const std::filesystem::path& path, std::string& error);
    bool LoadScripts(const std::filesystem::path& dir, std::string& error);
    bool LoadUnits(std::span<const loom::SourceUnit> units, std::string& error);
    bool LoadSource(std::string_view source, std::string& error);
    bool LoadBytecode(std::span<const uint8_t> bytes, std::string& error);

    void NewRun(uint64_t seed);
    void Reset();
    void Step(const Input& input);

    void SetPlayerPosition(float x, float y);
    int SpawnEnemy(const EnemySpawnDesc& desc);
    loom::ObjectHandle EnemyHandle(size_t index) const;

    uint64_t Seed() const { return seed_; }
    const RoomTemplateSet& RoomTemplates() const { return roomTemplates_; }
    const DungeonFloor& Floor() const { return floor_; }
    const DungeonRoom& CurrentRoom() const { return floor_.rooms.at(static_cast<size_t>(currentRoomIndex_)); }
    int CurrentRoomIndex() const { return currentRoomIndex_; }
    const RoomTransition& Transition() const { return transition_; }
    const std::array<int, kMaxRelicSlots>& Relics() const { return relicSlots_; }

    const Player& PlayerState() const { return player_; }
    const std::vector<Enemy>& Enemies() const { return enemies_; }
    const Enemy& EnemyState(size_t index = 0) const { return enemies_.at(index); }
    std::string_view EnemyStateName(size_t index = 0) const;
    bool IsWall(int tx, int ty) const;
    bool IsRoomWall(int roomIndex, int tx, int ty) const;
    int64_t TickCount() const { return tick_; }
    const std::vector<std::string>& Logs() const { return logs_; }
    const std::vector<loom::Diagnostic>& RuntimeErrors() const { return runtime_.RuntimeErrors(); }

private:
    void RegisterHost();
    void ApplyCurrentRoomSpawn();
    void ClearEnemies();
    void TryStartRoomTransition();
    void StartTransition(Direction dir, float toX, float toY);
    void EnsurePlayerOutsideWalls();
    Enemy* FindEnemyByInstance(int instance);
    const Enemy* FindEnemyByInstance(int instance) const;
    Enemy* FindEnemyByHandle(loom::ObjectHandle handle);
    const Enemy* FindEnemyByHandle(loom::ObjectHandle handle) const;
    void TryMove(float& x, float& y, float radius, float dx, float dy) const;
    bool CollidesCircleWithMap(float cx, float cy, float radius) const;

    framework::ScriptRuntime runtime_;
    std::shared_ptr<loom::StandardRandom> random_;
    RoomTemplateSet roomTemplates_;
    DungeonFloor floor_;
    uint64_t seed_ = 1;
    int currentRoomIndex_ = 0;
    RoomTransition transition_{};
    std::array<int, kMaxRelicSlots> relicSlots_{};

    Player player_;
    std::vector<Enemy> enemies_;
    std::vector<int> instanceToEnemy_;
    int64_t tick_ = 0;
    std::vector<std::string> logs_;
};

}  // namespace game
