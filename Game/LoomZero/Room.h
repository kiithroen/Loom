#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Framework/TileCollision.h"

namespace framework::ldtk {
struct Project;
struct Level;
}  // namespace framework::ldtk

namespace loomzero {

inline constexpr int kTileSize = 16;
// 카메라가 한 화면에 비추는 가로 칸 수이자 방의 최소 너비(타일). 세로 시야는 칸으로 나누어떨어지지 않는다(CameraRig.h kViewHeight)
inline constexpr int kViewTilesX = 20;
// 방의 최소 높이(타일). 세로 시야보다 낮은 방은 화면 아래끝에 맞춰 그리고 위쪽 방 밖을 메운다(CameraRig)
inline constexpr int kMinRoomTilesY = 10;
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
    bool sheet = true;  // 캐릭터 시트(Assets/<script>.json)가 있는지. 없으면 판정 사각형으로 그린다
};
std::span<const SpawnGlyph> SpawnGlyphs();
// 스크립트 이름으로 SpawnGlyphs 표의 항목을 찾는다. 없으면 nullptr
const SpawnGlyph* FindSpawnScript(std::string_view script);

// 타일 종류. 원웨이는 위에서 내려오는 몸통만 받치는 발판이고, 옆이나 아래에서는 지나간다. 문은 물리에서 고체다.
// 경사 칸은 같은 이름의 framework::TileShape 이다: 45도 경사, 완만한 경사(2:1)의 아래·위 칸, 반칸 블록(Docs/tile_collision.md).
// 가시는 물리에서 꽉 찬 칸이고, 플레이어 몸통이 칸의 면에 닿으면 즉사시킨다(World::Step). 그림에서는 돌이 아닌 고체 칸이다
enum class Tile : uint8_t {
    Empty,
    Solid,
    OneWay,
    Door,
    SlopeUpRight,
    SlopeUpLeft,
    GentleUpRightLow,
    GentleUpRightHigh,
    GentleUpLeftLow,
    GentleUpLeftHigh,
    HalfBlock,
    Spike,
};

// 뒷벽에 걸린 횃불. 그림과 점광원만 있고 물리·스크립트와 상관없다(그 칸은 빈칸이다)
struct Torch {
    int tx = 0;
    int ty = 0;

    bool operator==(const Torch&) const = default;
};

// 방 왼쪽·오른쪽 끝 열의 셔터 문. 높이는 어디든 되고, 이어진 방의 반대쪽 문과 차지하는 칸 수가 같다(전환은 두 문 아래끝을 맞춘다)
struct Door {
    int side = 0;           // -1 왼쪽 끝 열, 1 오른쪽 끝 열
    int ty0 = 0;            // 문이 차지하는 첫 줄
    int ty1 = 0;            // 문이 차지하는 끝 줄(포함)
    std::string target;     // 이어지는 방 이름
    int targetRoom = -1;    // LinkRooms 가 채우는 이어지는 방의 인덱스

    bool operator==(const Door&) const = default;
};

// 카메라 고정 구역(칸 단위 사각형). 플레이어 몸통 가운데가 이 안에 들면 로직 카메라를 이 안으로 묶는다(CameraRig).
// 구역이 화면보다 작은 축은 구역 가운데에 화면 가운데를 두므로, 화면 크기 구역이면 카메라가 고정된다
struct CameraLock {
    int tx = 0;
    int ty = 0;
    int w = 0;
    int h = 0;

    bool operator==(const CameraLock&) const = default;
};

// 체크포인트(칸 단위 사각형). 사각형이 밟는 판정 구역이고, 아래 가운데(가운데 x, 아랫변)가 다시 시작 자리다.
// 살아 있는 플레이어의 지형 몸통이 구역에 겹치면 다시 시작 자리를 이 자리로 옮긴다(World::Step)
struct Checkpoint {
    int tx = 0;
    int ty = 0;
    int w = 0;
    int h = 0;

    // 다시 시작 자리의 몸통 가운데 x 와 발 높이(월드 픽셀)
    float SpotX() const { return (static_cast<float>(tx) + static_cast<float>(w) * 0.5f) * static_cast<float>(kTileSize); }
    float SpotFeetY() const { return static_cast<float>((ty + h) * kTileSize); }
    bool operator==(const Checkpoint&) const = default;
};

// 기믹의 충돌 모양. OneWay 는 위에서 내려오는 플레이어 몸통만 윗면에 받치는 발판이고(옆·아래에서는 지나간다), None 은 아무것과도
// 부딪지 않는다. Solid 는 사각형이 덮는 칸을 고체 칸으로 덮어써(World::Grid) 지형을 보는 모든 판정(몸통·적 탄·시야)이 고체로 보고,
// 플레이어 샷과 베기 상자는 이 사각형에 닿으면 기믹 스크립트에 Struck 이벤트를 보낸다. Solid 는 칸 격자에 맞고 멈춘 기믹만 쓴다.
// 잡몹은 원웨이 기믹을 보지 않는다
enum class GimmickShape : uint8_t { None, OneWay, Solid };

// 기믹을 그리는 그림 종류. Platform 은 타일셋의 원웨이 발판 타일, CrumblePlatform 은 아틀라스의 금 간 판자, BreakableWall 은 칸마다
// 그리는 아틀라스의 금 간 돌 블록이다
enum class GimmickArt : uint8_t { Platform, CrumblePlatform, BreakableWall };

// 방에 놓는 기믹 종류. 스크립트 이름이 방 텍스트 gimmick 줄의 이름이자 LDtk 엔티티 이름이고, 그 스크립트가 기믹의 움직임을 정한다.
// shape 는 띄울 때의 충돌 모양, art 는 그림, path 는 경로 끝(방 텍스트 toTx toTy, LDtk 필드 To)을 받는지다. 받지 않는 종류에 경로 끝을
// 적으면 읽기가 실패한다. 띄울 때 Solid 인 종류는 처음 자리가 덮는 칸이 모두 빈칸이어야 한다(아니면 읽기가 실패한다)
struct GimmickKind {
    const char* script;
    GimmickShape shape;
    GimmickArt art;
    bool path;
};
std::span<const GimmickKind> GimmickKinds();
// 스크립트 이름으로 GimmickKinds 표의 항목을 찾는다. 없으면 nullptr
const GimmickKind* FindGimmickKind(std::string_view script);

// 방에 놓인 기믹(칸 단위). (tx, ty, w, h) 가 처음 자리 사각형(왼쪽 위 칸과 크기)이고, (toTx, toTy) 는 크기가 같은 경로 끝 사각형의
// 왼쪽 위 칸이다. 경로 끝을 적지 않았으면 처음 자리와 같다. 두 사각형 모두 방 안에 든다
struct GimmickSpot {
    std::string script;  // GimmickKinds 표의 스크립트 이름
    int tx = 0;
    int ty = 0;
    int w = 0;
    int h = 0;
    int toTx = 0;
    int toTy = 0;

    // 처음 자리·경로 끝 사각형의 가운데(월드 픽셀)
    float HomeX() const { return (static_cast<float>(tx) + static_cast<float>(w) * 0.5f) * static_cast<float>(kTileSize); }
    float HomeY() const { return (static_cast<float>(ty) + static_cast<float>(h) * 0.5f) * static_cast<float>(kTileSize); }
    float TargetX() const { return (static_cast<float>(toTx) + static_cast<float>(w) * 0.5f) * static_cast<float>(kTileSize); }
    float TargetY() const { return (static_cast<float>(toTy) + static_cast<float>(h) * 0.5f) * static_cast<float>(kTileSize); }
    bool operator==(const GimmickSpot&) const = default;
};

// 방에 까는 타일셋(Assets/tileset.png) 타일 하나. (x, y) 는 방 왼쪽 위 기준 그림 왼쪽 위(월드 픽셀)이고 그림은 칸 한 개 크기다.
// id 는 LDtk 타일 번호(AtlasLayout.h 의 tileset::Tile::id)다
struct RoomTile {
    int x = 0;
    int y = 0;
    int id = 0;
    bool flipX = false;
    bool flipY = false;

    bool operator==(const RoomTile&) const = default;
};

// 칸마다 정해진 해시. 칸 그림 변형(돌 무늬·뒷벽 덩굴)과 횃불 불꽃 박자를 고른다
uint32_t CellHash(int tx, int ty);

struct Room {
    std::string name;
    int width = 0;
    int height = 0;
    std::vector<Tile> tiles;  // 행 우선
    bool hasStart = false;    // 플레이어 시작점 'P' 가 있는지. 방 묶음에서 한 방만 갖는다
    int playerTx = 0;
    int playerTy = 0;
    std::vector<SpawnPoint> spawns;  // 방 텍스트를 위에서 아래로, 줄마다 왼쪽에서 오른쪽으로 읽은 순서
    int bossSpawn = -1;              // spawns 안의 보스 스폰 인덱스. 방마다 하나까지이고, 보스 방에는 구덩이(바닥 줄의 빈칸)가 없다
    std::vector<Door> doors;         // 왼쪽 문, 오른쪽 문 순서. 쪽마다 하나까지
    std::vector<Torch> torches;      // 방 텍스트를 위에서 아래로, 줄마다 왼쪽에서 오른쪽으로 읽은 순서
    // 디버그 워프 진입점 'E'(Entry 엔티티). 방마다 하나까지이고 없으면 -1 이다. 일반 플레이는 보지 않는다
    int entryTx = -1;
    int entryTy = -1;
    // 그리는 타일. 뒷벽 패스는 어둡게 깔고 횃불 뒤에, 칸 패스는 림 라이트를 켜고 그 위에 그린다. 앞의 타일이 아래다.
    // LDtk 타일 레이어가 있으면 그것을, 없으면 코드 오토타일(AutoBackTiles·AutoFrontTiles)을 패스마다 따로 쓴다
    std::vector<RoomTile> backTiles;
    std::vector<RoomTile> frontTiles;
    // 원경 이름(Backdrops 표). 비어 있지 않으면 야외 방이다: 뒷벽 오토타일을 깔지 않아 빈칸 너머로 원경이 비친다
    std::string backdrop;
    // 카메라 고정 구역. 방 안에 들고 서로 겹치지 않으며, 위에서 아래로, 줄마다 왼쪽에서 오른쪽 순서다(왼쪽 위 칸 기준)
    std::vector<CameraLock> cameraLocks;
    // 체크포인트. 방 안에 들고 서로 겹치지 않으며, 자리 칸(아래 가운데 바로 위 픽셀이 든 칸)은 빈칸이고 그 아래 칸은 설 수 있는 칸
    // (고체·원웨이·경사·반칸 블록, 가시·문은 아니다)이다. 위에서 아래로, 줄마다 왼쪽에서 오른쪽 순서다(왼쪽 위 칸 기준)
    std::vector<Checkpoint> checkpoints;
    // 기믹. 처음 자리 왼쪽 위 칸 기준으로 위에서 아래로, 줄마다 왼쪽에서 오른쪽 순서다. 방에 들어오면 모두 띄우고 나가면 모두 지운다(World).
    // 칸과 겹쳐도 되고 서로 겹쳐도 된다(기믹은 타일과 부딪지 않는다)
    std::vector<GimmickSpot> gimmicks;

    // 그림이 보는 고체 칸(오토타일·트임·도형 그리기). 방 왼쪽·오른쪽·아래 바깥은 고체로 본다(벽과 바닥). 위쪽 바깥은 빈칸이다.
    // 문·가시 타일도 고체이고 경사는 아니다. 물리는 ShapeAt 을 보며 아래 바깥이 빈칸이라 둘은 방 아래에서만 다르다
    bool IsSolid(int tx, int ty) const;
    // 방 바깥은 원웨이가 아니다
    bool IsOneWay(int tx, int ty) const;
    bool IsDoor(int tx, int ty) const;
    // 방 바깥은 가시가 아니다
    bool IsSpike(int tx, int ty) const;
    // 문·가시가 아닌 고체 칸(바깥 포함). 그림에서 돌로 칠하는 칸이다
    bool IsWall(int tx, int ty) const { return IsSolid(tx, ty) && !IsDoor(tx, ty) && !IsSpike(tx, ty); }
    // 벽 칸 (tx, ty) 의 (dx, dy) 쪽 이웃이 트여 보이는지. 방 위쪽 바깥은 천장 너머라 막힌 것으로 본다.
    // 경사 칸 이웃은 이 칸에 맞댄 변이 칸 높이 전체일 때만 막혔다(아랫변은 늘 전체다). 가시 이웃은 돌에 붙어 서므로 막혔다
    bool WallExposed(int tx, int ty, int dx, int dy) const;
    // 충돌 모양(물리·잡몹 낭떠러지 판정). 방 왼쪽·오른쪽 바깥은 꽉 찬 칸, 위·아래 바깥은 빈칸이라 바닥 줄의 빈칸은 낙사 구덩이다.
    // 문·가시는 꽉 찬 칸이다
    framework::TileShape ShapeAt(int tx, int ty) const;
    // 충돌 모듈에 넘기는 ShapeAt 격자 보기. 방을 소유하지 않으므로 방보다 오래 두지 않는다
    framework::TileGrid Grid() const;
    // side 쪽 문. 없으면 nullptr
    const Door* DoorOn(int side) const;
    // side 쪽 문으로 들어온 너비 bodyW 몸통이 걸어 들어와 멈추는 몸통 가운데 x. 몸통 왼쪽이 왼쪽 문 칸의 오른쪽 면에, 또는 몸통 오른쪽이
    // 오른쪽 문 칸의 왼쪽 면에 닿는 자리다. 문 전환·문 앞 워프·다시 시작 자리 검사가 함께 쓴다
    float DoorEntryX(int side, float bodyW) const;
    // 월드 점 (x, y) 가 든 카메라 고정 구역의 인덱스. 구역은 [왼쪽, 오른쪽)·[위, 아래) 라 맞닿은 구역에도 한 점은 하나에만 든다. 없으면 -1
    int CameraLockAt(float x, float y) const;
    float PixelWidth() const { return static_cast<float>(width * kTileSize); }
    float PixelHeight() const { return static_cast<float>(height * kTileSize); }

    bool operator==(const Room&) const = default;
};

// 방 텍스트(테스트 고정 데이터 형식)는 지도와 그 뒤의 연결 줄이다. 지도는 첫 빈 줄(없으면 끝)까지의 줄이고 kMinRoomTilesY 줄 이상이며,
// 연결 줄은 그 빈 줄 뒤에 둔다. 끝의 빈 줄은 무시한다.
// 지도 글자는 '#' 고체, '=' 원웨이 발판, '/' 오른쪽이 높은 경사, '\' 왼쪽이 높은 경사, 완만한 경사 'r' 오른쪽이 높은 아래 칸·'R' 위 칸·
// 'l' 왼쪽이 높은 아래 칸·'L' 위 칸, '_' 반칸 블록, '^' 가시, '|' 문, '.' 빈칸, '*' 뒷벽 횃불(빈칸이다), 'P' 플레이어 시작(한 개까지), 'E' 디버그 워프 진입점(한 개까지, 빈칸이다), 그 밖은 SpawnGlyphs 표의
// 스폰 지점이다. 완만한 경사 칸의 반칸 변은 같은 높이 변(완만한 경사·반칸 블록)과 맞닿아야 한다(framework::GentleSlopeJoined).
// 모든 지도 줄의 길이가 같아야 하고 너비는 kViewTilesX 이상이다. 문은 왼쪽·오른쪽 끝 열의 아무 높이에 kMinDoorRows 줄 이상 세로로 이어
// 둔다(쪽마다 하나). 연결 줄은 빈 줄이거나 'left = 방이름'·'right = 방이름'·'backdrop = 원경이름'·'lock = tx ty w h'·'checkpoint = tx ty w h'·
// 'gimmick = 스크립트이름 tx ty w h [toTx toTy]' 이다(경로 끝은 GimmickKind::path 인 종류만).
// left·right 는 문이 있는 쪽에만, 꼭 적고, backdrop(한 번까지)은 Backdrops 표의 이름이며 적으면 야외 방이다. lock 은 카메라 고정 구역,
// checkpoint 는 체크포인트(둘 다 칸 단위 왼쪽 위와 크기)이고 여러 번 적을 수 있다. gimmick 은 GimmickKinds 표의 기믹(Room::gimmicks)이고
// 여러 번 적을 수 있으며, toTx toTy(경로 끝 왼쪽 위 칸)는 함께 적거나 함께 뺀다
bool ParseRoom(std::string_view name, std::string_view text, Room& out, std::string& error);

// LDtk 레벨 하나를 방으로 읽는다. 방 이름은 레벨 이름이고, 칸 크기는 kTileSize, 너비·높이는 kViewTilesX·kMinRoomTilesY 칸 이상이다.
// IntGrid 레이어 "Collision" 의 값 이름 "Solid"·"OneWay"·"Door" 와 경사 칸 Tile 이름("SlopeUpRight"·"GentleUpRightLow"·"HalfBlock" 등)와 "Spike" 가
// 타일이고(0 은 빈칸), Entities 레이어 "Entities"(없어도 된다)의
// "Player"(한 개까지)·"Entry"(한 개까지)·"Torch"·SpawnGlyphs 표의 스크립트 이름 엔티티가 시작점·횃불·스폰 지점이다. 엔티티의 칸은 사각형 아래 가운데
// 바로 위 픽셀이 든 칸이고 빈칸이어야 한다. 스폰·횃불은 위에서 아래로, 줄마다 왼쪽에서 오른쪽 순서로 둔다.
// "CameraLock" 엔티티는 사각형 자체가 카메라 고정 구역이다(칸 격자에 맞춘 위치·크기, 칸이 비었는지는 보지 않는다).
// "Checkpoint" 엔티티도 사각형 자체가 체크포인트다(칸 격자에 맞춘 위치·크기, 자리 칸과 그 아래 칸 검사는 Room::checkpoints 규칙).
// GimmickKinds 표의 스크립트 이름 엔티티는 사각형 자체가 기믹의 처음 자리이고(칸 격자에 맞춘 위치·크기), Point 필드 "To" 가 경로 끝 사각형의
// 왼쪽 위 칸이다(없거나 null 이면 처음 자리). 범위 검사는 Room::gimmicks 규칙이다.
// 레벨 필드 "Left"·"Right"(String)는 문이 이어지는 방 이름이다. 문·연결 규칙은 방 텍스트와 같다. 레벨 필드 "Backdrop"(String)은 원경 이름이다.
// 레벨 필드 "Dev"(Bool)는 개발 전용 방 표시이고 AppendLdtkRooms 가 본다.
// 타일셋이 있는 레이어(타일 레이어·자동 레이어, 규칙을 단 IntGrid 포함)는 그리는 타일이다. kBackTileLayer 이름의 레이어는 뒷벽 패스, 나머지는 칸 패스이고
// 아래 레이어부터 레이어 안의 순서대로 쌓는다. 타일셋은 게임 타일셋과 격자·여백·간격·크기가 같아야 하고, 타일 번호는 타일셋 안이며 그림 위치가
// 번호와 맞아야 하고, 타일은 방과 겹쳐야 한다. 그 패스에 타일 레이어가 없으면 코드 오토타일을 쓴다(야외 방의 뒷벽 패스는 비워 둔다).
// 다른 레이어와 필드는 읽지 않는다
inline constexpr const char* kBackTileLayer = "Back";
bool RoomFromLdtk(const framework::ldtk::Project& project, const framework::ldtk::Level& level, Room& out, std::string& error);
// 개발 전용 방을 표시하는 LDtk 레벨 필드(Bool) 이름
inline constexpr const char* kLdtkDevField = "Dev";
// LDtk 프로젝트 JSON 의 레벨을 파일 순서대로 방으로 읽어 out 뒤에 붙인다. 오류 앞에 source(파일 이름)를 붙인다. 실패하면 out 을 그대로 둔다.
// 레벨 필드 kLdtkDevField(없거나 null 이면 거짓)가 참인 레벨은 개발 전용 방이다. includeDevRooms 가 거짓이면 그 레벨은 방으로 읽지 않고 건너뛴다
// (그 필드가 Bool 이 아니면 실패한다). World 는 출시 구성에서 건너뛴다
bool AppendLdtkRooms(std::string_view source, std::string_view json, std::vector<Room>& out, std::string& error,
                     bool includeDevRooms = true);

// 코드 오토타일. 뒷벽 패스: 벽이 아닌 칸마다 뒷벽(해시로 가끔 덩굴·아치 창)을 깔고, 바로 위가 벽이면 그 위에 그림자를 얹는다.
// 칸 패스: 벽은 트인 쪽 4방향 마스크(위 1, 오른쪽 2, 아래 4, 왼쪽 8)와 해시 무늬로 고른 돌, 경사 칸은 모양 타일(반칸 블록은 옆 칸이 맞댄 변의
// 높이가 0 인 쪽을 트인 쪽으로 본 변형), 원웨이는 끝 조각(왼쪽 끝·가운데·오른쪽 끝), 가시는 돌(문 아님)에 붙은 반대쪽을 가리키는 가시
// (SpikeOrientation)다. 뒷벽 패스는 가시 칸에도 뒷벽을 깐다.
// 위에서 아래로, 줄마다 왼쪽에서 오른쪽 순서로 out 을 채운다
void AutoBackTiles(const Room& room, std::vector<RoomTile>& out);
void AutoFrontTiles(const Room& room, std::vector<RoomTile>& out);
// 오토타일이 칸 (tx, ty) 에 고르는 뒷벽 타일과, 트인 쪽 마스크가 exposedMask 인 돌 타일의 번호. 방 밖 칸을 같은 규칙으로 이어 그릴 때도 쓴다
int AutoBackTileId(int tx, int ty);
int AutoStoneTileId(int tx, int ty, int exposedMask);
// 가시 칸의 뿔 방향. 가시가 아닌 고체(문과 방 위쪽 바깥 포함)가 아래면 위, 위면 아래, 왼쪽이면 오른쪽, 오른쪽이면 왼쪽을 가리키고
// 이 차례로 먼저 맞는 것을 고른다. 맞는 것이 없으면 위다. 반환값은 tileset::kSpike 의 인덱스(0 위, 1 아래, 2 왼쪽, 3 오른쪽을 가리킴)다
int SpikeOrientation(const Room& room, int tx, int ty);

// 방 묶음의 문 연결을 확인하고 targetRoom 을 채운다. 시작점이 있는 방은 정확히 하나여야 하고(시작점이 없는 방은 문이 없으면 어느 방과도 이어지지 않아도 된다), 문이 가리키는 방은 묶음에 있어야 하며,
// 그 방의 반대쪽 문이 같은 칸 수를 차지하고(높이는 달라도 된다) 이 방을 가리켜야 한다. start 에 시작 방 인덱스를 돌려준다
bool LinkRooms(std::vector<Room>& rooms, int& start, std::string& error);

// 플레이어가 놓일 수 있는 자리마다 그 자리에 선 지형 몸통(너비 bodyW, 높이 bodyH, 몸통 가운데가 자리 x, 발이 자리 높이)이 띄울 때 Solid 인
// 기믹 종류의 처음 자리 사각형과 넓이 있게 겹치면 방 이름·자리·기믹 번호를 밝힌 오류로 실패한다. 자리는 시작점, 디버그 진입점,
// 체크포인트의 다시 시작 자리(SpotX·SpotFeetY), 문으로 들어와 멈추는 자리(DoorEntryX, 발은 문 아래끝)다. 문으로는 문 높이 안 어디로든
// 들어오므로 문 자리는 문 첫 줄 위(몸통이 더 길면 몸통 머리)부터 문 아래끝까지를 세로로 본다. World 가 방 묶음을 받을 때 부른다
bool CheckSpawnSpotsClear(const std::vector<Room>& rooms, float bodyW, float bodyH, std::string& error);

}  // namespace loomzero
