#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "Framework/ScriptRuntime.h"
#include "Loom/Diagnostic.h"
#include "Loom/StdLib.h"
#include "Loom/Value.h"

namespace game {

inline constexpr int kTickRate = 60;
inline constexpr int kMapWidth = 16;
inline constexpr int kMapHeight = 12;

struct Input {
    float moveX = 0.0f;
    float moveY = 0.0f;
    bool attack = false;
};

struct Player {
    float x = 3.5f;
    float y = 6.5f;
    float radius = 0.35f;
    float speed = 5.0f;  // 타일/초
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

// raylib과 독립된 헤드리스 탑다운 시뮬레이션. 창 루프와 결정적 틱 테스트가 공유한다
class World {
public:
    World();

    bool LoadScript(const std::filesystem::path& path, std::string& error);
    bool LoadScripts(const std::filesystem::path& dir, std::string& error);
    bool LoadUnits(std::span<const loom::SourceUnit> units, std::string& error);
    bool LoadSource(std::string_view source, std::string& error);
    bool LoadBytecode(std::span<const uint8_t> bytes, std::string& error);
    void Reset();
    void Step(const Input& input);

    const Player& PlayerState() const { return player_; }
    const std::vector<Enemy>& Enemies() const { return enemies_; }
    const Enemy& EnemyState(size_t index = 0) const { return enemies_.at(index); }
    std::string_view EnemyStateName(size_t index = 0) const;
    bool IsWall(int tx, int ty) const;
    int64_t TickCount() const { return tick_; }
    const std::vector<std::string>& Logs() const { return logs_; }
    const std::vector<loom::Diagnostic>& RuntimeErrors() const { return runtime_.RuntimeErrors(); }

private:
    void RegisterHost();
    void ResetEntities();
    Enemy* FindEnemyByInstance(int instance);
    const Enemy* FindEnemyByInstance(int instance) const;
    Enemy* FindEnemyByHandle(loom::ObjectHandle handle);
    const Enemy* FindEnemyByHandle(loom::ObjectHandle handle) const;
    void TryMove(float& x, float& y, float radius, float dx, float dy) const;
    bool CollidesCircleWithMap(float cx, float cy, float radius) const;

    framework::ScriptRuntime runtime_;
    std::shared_ptr<loom::StandardRandom> random_;

    Player player_;
    std::vector<Enemy> enemies_;
    int64_t tick_ = 0;
    std::vector<std::string> logs_;
};

}  // namespace game
