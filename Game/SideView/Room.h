#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Framework/TileCollision.h"

namespace framework::ldtk {
struct Project;
struct Level;
}  // namespace framework::ldtk

namespace sideview {

inline constexpr int kTileSize = 16;
// 방 높이는 화면 한 장이다. 너비는 화면 너비 이상에서 방마다 다르다(타일)
inline constexpr int kRoomHeight = 10;
inline constexpr int kViewTilesX = 20;
// 문은 이만큼 이상의 줄을 차지해야 한다(플레이어 키보다 커야 몸통이 문 높이 안에 든다)
inline constexpr int kMinDoorRows = 2;

// 적 스폰 지점. 카메라 범위 밖에 있던 지점이 범위 안으로 들어오면 script 인스턴스를 하나 띄운다
struct SpawnPoint {
    int tx = 0;
    int ty = 0;
    std::string script;
    bool boss = false;  // 보스 스폰. 보스가 살아 있는 방은 문이 잠기고, 쓰러뜨린 보스는 다시 나오지 않는다

    bool operator==(const SpawnPoint&) const = default;
};

// 방 텍스트의 스폰 글자와 띄울 스크립트. LDtk 레벨에서는 스크립트 이름이 엔티티 이름이다
struct SpawnGlyph {
    char glyph;
    const char* script;
    bool boss;
};
std::span<const SpawnGlyph> SpawnGlyphs();

// 보스를 쓰러뜨려 얻는 어빌리티. 값은 스크립트 enum Ability 의 멤버 값이다
enum class Ability : int { Slide };
inline constexpr int kAbilityCount = 1;
// 방 텍스트와 스크립트에 쓰는 이름
const char* AbilityName(Ability ability);
// 모르는 이름이면 false
bool ParseAbility(std::string_view name, Ability& out);

// 타일 종류. 원웨이는 위에서 내려오는 몸통만 받치는 발판이고, 옆이나 아래에서는 지나간다. 문은 물리에서 고체다.
// 경사는 45도 바닥 경사이고(SlopeUpRight 는 오른쪽, SlopeUpLeft 는 왼쪽이 높다) 빗면 아래 삼각형이 고체다(Docs/tile_collision.md)
enum class Tile : uint8_t { Empty, Solid, OneWay, Door, SlopeUpRight, SlopeUpLeft };

// 뒷벽에 걸린 횃불. 그림과 점광원만 있고 물리·스크립트와 상관없다(그 칸은 빈칸이다)
struct Torch {
    int tx = 0;
    int ty = 0;

    bool operator==(const Torch&) const = default;
};

// 방 왼쪽·오른쪽 끝 열의 셔터 문. 이어진 방의 반대쪽 문과 같은 줄을 차지한다
struct Door {
    int side = 0;           // -1 왼쪽 끝 열, 1 오른쪽 끝 열
    int ty0 = 0;            // 문이 차지하는 첫 줄
    int ty1 = 0;            // 문이 차지하는 끝 줄(포함)
    std::string target;     // 이어지는 방 이름
    int targetRoom = -1;    // LinkRooms 가 채우는 이어지는 방의 인덱스

    bool operator==(const Door&) const = default;
};

struct Room {
    std::string name;
    int width = 0;
    int height = 0;
    std::vector<Tile> tiles;  // 행 우선
    bool hasStart = false;    // 플레이어 시작점 'P' 가 있는지. 방 묶음에서 한 방만 갖는다
    int playerTx = 0;
    int playerTy = 0;
    std::vector<SpawnPoint> spawns;  // 방 텍스트를 위에서 아래로, 줄마다 왼쪽에서 오른쪽으로 읽은 순서
    int bossSpawn = -1;              // spawns 안의 보스 스폰 인덱스. 방마다 하나까지
    std::optional<Ability> reward;   // 이 방 보스를 쓰러뜨리면 얻는 어빌리티. 보스가 있는 방에만 둔다
    std::vector<Door> doors;         // 왼쪽 문, 오른쪽 문 순서. 쪽마다 하나까지
    std::vector<Torch> torches;      // 방 텍스트를 위에서 아래로, 줄마다 왼쪽에서 오른쪽으로 읽은 순서

    // 칸 전체가 고체인지. 방 왼쪽·오른쪽·아래 바깥은 고체로 본다(벽과 바닥). 위쪽 바깥은 빈칸이다. 문 타일도 고체이고 경사는 아니다
    bool IsSolid(int tx, int ty) const;
    // 방 바깥은 원웨이가 아니다
    bool IsOneWay(int tx, int ty) const;
    bool IsDoor(int tx, int ty) const;
    // 충돌 모양. 바깥은 IsSolid 와 같고(왼쪽·오른쪽·아래는 꽉 찬 칸, 위는 빈칸) 문은 꽉 찬 칸이다
    framework::TileShape ShapeAt(int tx, int ty) const;
    // 충돌 모듈에 넘기는 ShapeAt 격자 보기. 방을 소유하지 않으므로 방보다 오래 두지 않는다
    framework::TileGrid Grid() const;
    // side 쪽 문. 없으면 nullptr
    const Door* DoorOn(int side) const;
    float PixelWidth() const { return static_cast<float>(width * kTileSize); }

    bool operator==(const Room&) const = default;
};

// 방 텍스트(테스트 고정 데이터 형식)는 kRoomHeight 줄의 지도와 그 뒤의 연결 줄이다. 끝의 빈 줄은 무시한다.
// 지도 글자는 '#' 고체, '=' 원웨이 발판, '/' 오른쪽이 높은 경사, '\' 왼쪽이 높은 경사, '|' 문, '.' 빈칸, '*' 뒷벽 횃불(빈칸이다), 'P' 플레이어 시작(한 개까지), 그 밖은 SpawnGlyphs 표의
// 스폰 지점이다(보스는 한 개까지).
// 모든 지도 줄의 길이가 같아야 하고 너비는 kViewTilesX 이상이다. 문은 왼쪽·오른쪽 끝 열에 kMinDoorRows 줄 이상 세로로 이어 둔다(쪽마다 하나).
// 연결 줄은 빈 줄이거나 'left = 방이름'·'right = 방이름' 이고, 문이 있는 쪽에만, 꼭 적는다.
// 'ability = 어빌리티이름' 줄은 보스가 있는 방에 한 번까지 적고, 그 보스를 쓰러뜨리면 얻는 어빌리티다
bool ParseRoom(std::string_view name, std::string_view text, Room& out, std::string& error);

// LDtk 레벨 하나를 방으로 읽는다. 방 이름은 레벨 이름이고, 칸 크기는 kTileSize, 높이는 kRoomHeight 칸, 너비는 kViewTilesX 칸 이상이다.
// IntGrid 레이어 "Collision" 의 값 이름 "Solid"·"OneWay"·"Door"·"SlopeUpRight"·"SlopeUpLeft" 가 타일이고(0 은 빈칸), Entities 레이어 "Entities"(없어도 된다)의
// "Player"(한 개까지)·"Torch"·SpawnGlyphs 표의 스크립트 이름 엔티티가 시작점·횃불·스폰 지점이다. 엔티티의 칸은 사각형 아래 가운데
// 바로 위 픽셀이 든 칸이고 빈칸이어야 한다. 스폰·횃불은 위에서 아래로, 줄마다 왼쪽에서 오른쪽 순서로 둔다.
// 레벨 필드 "Left"·"Right"(String)는 문이 이어지는 방 이름, "Ability"(어빌리티 enum)는 보스를 쓰러뜨리면 얻는 어빌리티다.
// 문·연결·어빌리티 규칙은 방 텍스트와 같다. 다른 레이어와 필드는 읽지 않는다
bool RoomFromLdtk(const framework::ldtk::Project& project, const framework::ldtk::Level& level, Room& out, std::string& error);
// LDtk 프로젝트 JSON 의 레벨을 파일 순서대로 방으로 읽어 out 뒤에 붙인다. 오류 앞에 source(파일 이름)를 붙인다. 실패하면 out 을 그대로 둔다
bool AppendLdtkRooms(std::string_view source, std::string_view json, std::vector<Room>& out, std::string& error);

// 방 묶음의 문 연결을 확인하고 targetRoom 을 채운다. 시작점이 있는 방은 정확히 하나여야 하고, 문이 가리키는 방은 묶음에 있어야 하며,
// 그 방의 반대쪽 문이 같은 줄을 차지하고 이 방을 가리켜야 한다. start 에 시작 방 인덱스를 돌려준다
bool LinkRooms(std::vector<Room>& rooms, int& start, std::string& error);

}  // namespace sideview
