#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace game {

// 기본 방 타일 크기(가상 해상도 320x160 영역 기준 16px 타일)
inline constexpr int kRoomWidth = 20;
inline constexpr int kRoomHeight = 10;

enum class Direction : uint8_t { North = 0, South = 1, West = 2, East = 3 };

enum class RoomType : uint8_t { Start, Combat, Treasure, Boss };

enum class FloorTheme : uint8_t { Crypt = 0, Cavern = 1, Sanctum = 2 };

enum class TileKind : uint8_t { Floor, Wall, Pillar, Door, Spike, Water, Lava };

struct TileCoord {
    int x = 0;
    int y = 0;
};

struct RoomTemplate {
    std::string name;
    RoomType type = RoomType::Combat;
    int floorMask = 0;  // 0 = 전 층 공용, bit 0/1/2 = 1/2/3층
    int width = kRoomWidth;
    int height = kRoomHeight;
    std::vector<TileKind> tiles;
    bool hasPlayerSpawn = false;
    float playerSpawnX = 10.0f;
    float playerSpawnY = 5.0f;
    std::vector<TileCoord> enemySpawns;
    std::vector<TileCoord> bossSpawns;
    std::vector<TileCoord> pedestals;
    std::vector<TileCoord> spikes;
};

struct RoomTemplateUnit {
    std::string_view name;
    std::string_view text;
};

// 20x10 ASCII 방 템플릿 묶음을 검증하고 유형별로 보관한다
class RoomTemplateSet {
public:
    static RoomTemplateSet CreateDefault();

    bool LoadDirectory(const std::filesystem::path& dir, std::string& error);
    bool LoadUnits(std::span<const RoomTemplateUnit> units, std::string& error);

    const std::vector<RoomTemplate>& Templates(RoomType type) const;
    const RoomTemplate* FindByName(std::string_view name) const;
    size_t TotalCount() const;

private:
    std::array<std::vector<RoomTemplate>, 4> byType_;
};

struct DungeonRoom {
    int index = 0;
    int gx = 0;
    int gy = 0;
    int depth = 0;
    RoomType type = RoomType::Combat;
    std::array<int, 4> neighbors = {-1, -1, -1, -1};
    std::string templateName;
    int width = kRoomWidth;
    int height = kRoomHeight;
    std::vector<TileKind> tiles;
    bool hasPlayerSpawn = false;
    float playerSpawnX = 10.0f;
    float playerSpawnY = 5.0f;
    std::vector<TileCoord> enemySpawns;
    std::vector<TileCoord> bossSpawns;
    std::vector<TileCoord> pedestals;
    std::vector<TileCoord> spikes;
    bool visited = false;
    bool discovered = false;
    bool cleared = true;
    bool doorsLocked = false;
    bool rewardCombat = false;

    TileKind TileAt(int tx, int ty) const;
    int DoorX0() const { return width / 2 - 1; }
    int DoorX1() const { return width / 2; }
    int DoorY0() const { return height / 2 - 1; }
    int DoorY1() const { return height / 2; }
    bool HasDoor(Direction dir) const { return neighbors[static_cast<size_t>(dir)] >= 0; }
    bool IsWall(int tx, int ty) const;
};

struct DungeonFloor {
    uint64_t seed = 0;
    int floorNumber = 1;
    FloorTheme theme = FloorTheme::Crypt;
    std::vector<DungeonRoom> rooms;
    int startRoom = 0;
    int treasureRoom = -1;
    int bossRoom = -1;
    int rewardCombatRoom = -1;
    int minGx = 0;
    int maxGx = 0;
    int minGy = 0;
    int maxGy = 0;
};

Direction Opposite(Direction dir);
std::pair<int, int> DirectionDelta(Direction dir);
std::string_view RoomTypeName(RoomType type);

// 시드 기반 결정적 던전 트리 생성. 시작 방, 전투 방, 막다른 보물 방, 가장 먼 보스 방으로 구성한다
DungeonFloor GenerateDungeonFloor(uint64_t seed, const RoomTemplateSet& templates, int floorNumber = 1);
// 생성된 방 배치에 템플릿 타일·스폰 지점을 다시 입힌다(핫 리로드용). 배치와 방 유형은 바꾸지 않는다
void ApplyTemplatesToFloor(DungeonFloor& floor, const RoomTemplateSet& templates);

}  // namespace game
