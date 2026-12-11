#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Framework/WorldSpace.h"
#include "Loom/RuntimeTools.h"

namespace game {

// 기본 방 크기(칸)와 칸 크기(월드 픽셀). 월드 좌표는 방 왼쪽 위가 원점인 월드 픽셀이다(Docs/framework.md "월드 좌표와 틱")
inline constexpr int kRoomWidth = 20;
inline constexpr int kRoomHeight = 10;
inline constexpr int kTileSize = 16;

// 칸 번호와 월드 픽셀 사이 변환. framework 도우미에 탑다운 칸 크기를 묶은 것이다
constexpr float TileOrigin(int tile) { return framework::TileOrigin(tile, kTileSize); }
constexpr float TileCenter(int tile) { return framework::TileCenter(tile, kTileSize); }
inline int WorldToTile(float world) { return framework::WorldToTile(world, kTileSize); }

enum class Direction : uint8_t { North = 0, South = 1, West = 2, East = 3 };

// 값은 호스트 enum RoomKind 와 같다. 새 유형은 끝에 붙인다
enum class RoomType : uint8_t { Start, Combat, Treasure, Boss, Shop };
inline constexpr size_t kRoomTypeCount = 5;
inline constexpr size_t kMaxShopShelves = 3;

enum class FloorTheme : uint8_t { Crypt = 0, Cavern = 1, Sanctum = 2 };

// Pot('u' 항아리)·Bones('%' 해골 더미)는 기둥처럼 막지만 부서지면 그 칸이 Floor 가 된다
enum class TileKind : uint8_t { Floor, Wall, Pillar, Door, Spike, Water, Lava, Pot, Bones };

constexpr bool IsBreakableTile(TileKind tile) { return tile == TileKind::Pot || tile == TileKind::Bones; }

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
    float playerSpawnX = 160.0f;  // '@' 칸 가운데(월드 픽셀)
    float playerSpawnY = 80.0f;
    std::vector<TileCoord> enemySpawns;
    std::vector<TileCoord> bossSpawns;
    std::vector<TileCoord> pedestals;
    std::vector<TileCoord> spikes;
    std::vector<TileCoord> npcSpawns;    // 'N'. 상점 방에 정확히 하나
    std::vector<TileCoord> shopShelves;  // '$'. 상점 방에 1~3개, 읽는 순서(위→아래, 왼→오)가 진열대 번호다
};

struct RoomTemplateUnit {
    std::string_view name;
    std::string_view text;
};

// ASCII 방 템플릿 묶음을 검증하고 유형별로 보관한다. 상점 템플릿만 없어도 되고(층에 상점을 두지 않는다) 나머지 유형은 하나 이상 있어야 한다
class RoomTemplateSet {
public:
    static RoomTemplateSet CreateDefault();

    // dir 의 *.txt 를 read 로 파일 이름 순서대로 읽어 LoadUnits 한다
    bool LoadDirectory(const std::filesystem::path& dir, std::string& error,
                       loom::FolderReader read = loom::ReadFolderFiles);
    bool LoadUnits(std::span<const RoomTemplateUnit> units, std::string& error);

    const std::vector<RoomTemplate>& Templates(RoomType type) const;
    const RoomTemplate* FindByName(std::string_view name) const;
    size_t TotalCount() const;

private:
    std::array<std::vector<RoomTemplate>, kRoomTypeCount> byType_;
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
    float playerSpawnX = 160.0f;  // 월드 픽셀
    float playerSpawnY = 80.0f;
    std::vector<TileCoord> enemySpawns;
    std::vector<TileCoord> bossSpawns;
    std::vector<TileCoord> pedestals;
    std::vector<TileCoord> spikes;
    std::vector<TileCoord> npcSpawns;
    std::vector<TileCoord> shopShelves;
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
    int shopRoom = -1;
    int minGx = 0;
    int maxGx = 0;
    int minGy = 0;
    int maxGy = 0;
};

Direction Opposite(Direction dir);
std::pair<int, int> DirectionDelta(Direction dir);
std::string_view RoomTypeName(RoomType type);

// 시드 기반 결정적 던전 트리 생성. 시작 방, 전투 방, 막다른 보물 방, 가장 먼 보스 방, (상점 템플릿이 있으면) 상점 방 하나로 구성한다
DungeonFloor GenerateDungeonFloor(uint64_t seed, const RoomTemplateSet& templates, int floorNumber = 1);
// 생성된 방 배치에 템플릿 타일·스폰 지점을 다시 입힌다(핫 리로드용). 배치와 방 유형은 바꾸지 않는다
void ApplyTemplatesToFloor(DungeonFloor& floor, const RoomTemplateSet& templates);

}  // namespace game
