#include "Room.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <iterator>
#include <tuple>

#include "AtlasLayout.h"
#include "Backdrop.h"
#include "Framework/Ldtk.h"
#include "Framework/WorldSpace.h"

namespace loomzero {

namespace {

constexpr std::array<SpawnGlyph, 7> kSpawnGlyphs{{
    {'w', "Walker", false},
    {'t', "Turret", false},
    {'f', "Flyer", false},
    {'s', "ShieldGuard", false},
    {'B', "VoltHunter", true},
    {'C', "WallCannon", true},
    {'d', "Dummy", false, false},
}};

constexpr std::array<GimmickKind, 3> kGimmickKinds{{
    {"MovingPlatform", GimmickShape::OneWay, GimmickArt::Platform, true},
    {"CrumblePlatform", GimmickShape::OneWay, GimmickArt::CrumblePlatform, false},
    {"BreakableWall", GimmickShape::Solid, GimmickArt::BreakableWall, false},
}};

const SpawnGlyph* FindSpawnGlyph(char glyph) {
    for (const SpawnGlyph& entry : kSpawnGlyphs) {
        if (entry.glyph == glyph) {
            return &entry;
        }
    }
    return nullptr;
}

const char* SideName(int side) { return side < 0 ? "왼쪽" : "오른쪽"; }

// 방 원본마다 문 연결을 적는 키 이름(오류 문구에 쓴다)
struct LinkKeys {
    const char* left;
    const char* right;
};
constexpr LinkKeys kTextKeys{"left", "right"};
constexpr LinkKeys kLdtkKeys{"Left", "Right"};
constexpr const char* kLdtkBackdropField = "Backdrop";
constexpr const char* kLdtkCameraLockEntity = "CameraLock";
constexpr const char* kLdtkCheckpointEntity = "Checkpoint";
// 기믹 엔티티의 경로 끝 필드(Point, 경로 끝 사각형의 왼쪽 위 칸)
constexpr const char* kLdtkGimmickTargetField = "To";

// 원경 이름을 확인하고 방에 단다. Backdrops 표에 없는 이름이면 실패한다
bool SetBackdrop(Room& room, std::string_view name, const std::string& where, std::string& error) {
    if (!FindBackdrop(name)) {
        std::string known;
        for (const Backdrop& backdrop : Backdrops()) {
            known += (known.empty() ? "" : ", ") + std::string(backdrop.name);
        }
        error = where + "모르는 원경 '" + std::string(name) + "' 다(" + known + ")";
        return false;
    }
    room.backdrop = std::string(name);
    return true;
}

std::string_view Trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '	')) {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '	')) {
        s.remove_suffix(1);
    }
    return s;
}

// 경사 칸 타일의 방 텍스트 글자, LDtk Collision 값 이름(Tile 이름과 같다), 충돌 모양
struct SlopeTile {
    Tile tile;
    char glyph;
    std::string_view name;
    framework::TileShape shape;
};
constexpr std::array<SlopeTile, 7> kSlopeTiles = {{
    {Tile::SlopeUpRight, '/', "SlopeUpRight", framework::TileShape::SlopeUpRight},
    {Tile::SlopeUpLeft, '\\', "SlopeUpLeft", framework::TileShape::SlopeUpLeft},
    {Tile::GentleUpRightLow, 'r', "GentleUpRightLow", framework::TileShape::GentleUpRightLow},
    {Tile::GentleUpRightHigh, 'R', "GentleUpRightHigh", framework::TileShape::GentleUpRightHigh},
    {Tile::GentleUpLeftLow, 'l', "GentleUpLeftLow", framework::TileShape::GentleUpLeftLow},
    {Tile::GentleUpLeftHigh, 'L', "GentleUpLeftHigh", framework::TileShape::GentleUpLeftHigh},
    {Tile::HalfBlock, '_', "HalfBlock", framework::TileShape::HalfBlock},
}};

const SlopeTile* FindSlopeTile(char glyph) {
    for (const SlopeTile& slope : kSlopeTiles) {
        if (slope.glyph == glyph) {
            return &slope;
        }
    }
    return nullptr;
}

const SlopeTile* FindSlopeTile(std::string_view name) {
    for (const SlopeTile& slope : kSlopeTiles) {
        if (slope.name == name) {
            return &slope;
        }
    }
    return nullptr;
}

// 끝 열(column)의 문 타일을 세로로 이어진 한 덩어리로 묶어 side 쪽 문으로 더한다. 문 타일이 없으면 아무것도 하지 않는다
bool CollectDoor(int column, int side, const std::string& where, Room& room, std::string& error) {
    int first = -1;
    int last = -1;
    for (int ty = 0; ty < room.height; ++ty) {
        if (!room.IsDoor(column, ty)) {
            continue;
        }
        if (first >= 0 && last != ty - 1) {
            error = where + SideName(side) + " 문은 세로로 끊기지 않게 하나만 둔다";
            return false;
        }
        if (first < 0) {
            first = ty;
        }
        last = ty;
    }
    if (first < 0) {
        return true;
    }
    if (last - first + 1 < kMinDoorRows) {
        error = where + SideName(side) + " 문은 " + std::to_string(kMinDoorRows) + "줄 이상이어야 한다";
        return false;
    }
    room.doors.push_back({side, first, last, {}, -1});
    return true;
}

// 칸 단위 사각형(CameraLock·Checkpoint)을 오류 문구용 "(tx, ty, w, h)" 로 적는다
template <typename Rect>
std::string RectText(const Rect& r) {
    return "(" + std::to_string(r.tx) + ", " + std::to_string(r.ty) + ", " + std::to_string(r.w) + ", " + std::to_string(r.h) + ")";
}

std::string CellText(int tx, int ty) { return "(" + std::to_string(tx) + ", " + std::to_string(ty) + ")"; }

// 다시 시작한 몸통이 발을 디딜 수 있는 칸인지. 고체·원웨이·경사·반칸 블록이고, 가시·문(물리에서 고체다)과 빈칸·방 아래 바깥은 아니다
bool StandableCell(const Room& room, int tx, int ty) {
    if (room.IsSpike(tx, ty) || room.IsDoor(tx, ty)) {
        return false;
    }
    const framework::TileShape shape = room.ShapeAt(tx, ty);
    return shape == framework::TileShape::Solid || shape == framework::TileShape::OneWay || shape == framework::TileShape::HalfBlock ||
           framework::IsSlope(shape);
}

// 체크포인트를 원본 순서와 상관없이 위에서 아래로, 줄마다 왼쪽에서 오른쪽(왼쪽 위 칸 기준) 순서로 두고, 크기가 1칸 이상인지, 방 안에 드는지,
// 서로 겹치지 않는지, 자리 칸(EntityCell 과 같은 아래 가운데 바로 위 픽셀의 칸)이 빈칸이고 그 아래 칸에 설 수 있는지 본다
bool FinishCheckpoints(Room& room, const std::string& where, std::string& error) {
    std::stable_sort(room.checkpoints.begin(), room.checkpoints.end(),
                     [](const Checkpoint& a, const Checkpoint& b) { return std::tie(a.ty, a.tx) < std::tie(b.ty, b.tx); });
    for (size_t i = 0; i < room.checkpoints.size(); ++i) {
        const Checkpoint& cp = room.checkpoints[i];
        const std::string what = where + "체크포인트 " + RectText(cp);
        if (cp.w < 1 || cp.h < 1) {
            error = what + ": 크기는 1칸 이상이어야 한다";
            return false;
        }
        if (cp.tx < 0 || cp.ty < 0 || cp.tx + cp.w > room.width || cp.ty + cp.h > room.height) {
            error = what + " 가 방 밖으로 나간다";
            return false;
        }
        for (size_t j = 0; j < i; ++j) {
            const Checkpoint& other = room.checkpoints[j];
            if (cp.tx < other.tx + other.w && other.tx < cp.tx + cp.w && cp.ty < other.ty + other.h && other.ty < cp.ty + cp.h) {
                error = where + "체크포인트 " + RectText(other) + " 와 " + RectText(cp) + " 가 겹친다";
                return false;
            }
        }
        // 아래 가운데 바로 위 픽셀은 x = (tx + w/2) 칸 면, y = 아랫변 - 1 이라 칸 (tx + w/2(내림), ty + h - 1) 에 든다.
        // 너비가 짝수면 spotTx - 1 과 spotTx 경계에 서므로 왼쪽 칸도 함께 빈칸·발밑 안전 여부를 본다
        const int spotTx = cp.tx + cp.w / 2;
        const int spotTy = cp.ty + cp.h - 1;
        const int firstSpotTx = cp.w % 2 == 0 ? spotTx - 1 : spotTx;
        for (int tx = firstSpotTx; tx <= spotTx; ++tx) {
            if (room.tiles[static_cast<size_t>(spotTy * room.width + tx)] != Tile::Empty) {
                error = what + " 의 자리 칸 " + CellText(tx, spotTy) + " 가 빈칸이 아니다";
                return false;
            }
            if (!StandableCell(room, tx, spotTy + 1)) {
                error = what + " 의 발밑 칸 " + CellText(tx, spotTy + 1) +
                        " 가 설 수 있는 칸(고체·원웨이·경사·반칸 블록)이 아니다(가시·문·빈칸·방 아래 바깥은 안 된다)";
                return false;
            }
        }
    }
    return true;
}

// 연결 줄 값을 공백으로 가른 정수들로 읽는다. 정수가 아닌 조각이 있거나 numbers 보다 많으면 false 다. 읽은 수를 count 에 돌려준다
template <size_t N>
bool ParseIntList(std::string_view value, std::array<int, N>& numbers, size_t& count) {
    count = 0;
    for (std::string_view rest = value; !rest.empty(); ++count) {
        const size_t end = std::min(rest.find_first_of(" \t"), rest.size());
        const std::string_view token = rest.substr(0, end);
        rest = Trim(rest.substr(end));
        int n = 0;
        const auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), n);
        if (count >= N || ec != std::errc{} || ptr != token.data() + token.size()) {
            return false;
        }
        numbers[count] = n;
    }
    return true;
}

// 연결 줄 값을 공백으로 가른 칸 단위 정수 넷(tx ty w h)으로 읽는다. 범위·겹침은 FinishRoom 이 본다
template <typename Rect>
bool ParseTileRect(std::string_view value, Rect& out) {
    std::array<int, 4> numbers{};
    size_t count = 0;
    if (!ParseIntList(value, numbers, count) || count != 4) {
        return false;
    }
    out.tx = numbers[0];
    out.ty = numbers[1];
    out.w = numbers[2];
    out.h = numbers[3];
    return true;
}

// 카메라 고정 구역을 원본 순서와 상관없이 위에서 아래로, 줄마다 왼쪽에서 오른쪽(왼쪽 위 칸 기준) 순서로 두고, 크기가 1칸 이상인지,
// 방 안에 드는지, 서로 겹치지 않는지 본다
bool FinishCameraLocks(Room& room, const std::string& where, std::string& error) {
    std::stable_sort(room.cameraLocks.begin(), room.cameraLocks.end(),
                     [](const CameraLock& a, const CameraLock& b) { return std::tie(a.ty, a.tx) < std::tie(b.ty, b.tx); });
    for (size_t i = 0; i < room.cameraLocks.size(); ++i) {
        const CameraLock& lock = room.cameraLocks[i];
        if (lock.w < 1 || lock.h < 1) {
            error = where + "카메라 고정 구역 " + RectText(lock) + ": 크기는 1칸 이상이어야 한다";
            return false;
        }
        if (lock.tx < 0 || lock.ty < 0 || lock.tx + lock.w > room.width || lock.ty + lock.h > room.height) {
            error = where + "카메라 고정 구역 " + RectText(lock) + " 가 방 밖으로 나간다";
            return false;
        }
        for (size_t j = 0; j < i; ++j) {
            const CameraLock& other = room.cameraLocks[j];
            if (lock.tx < other.tx + other.w && other.tx < lock.tx + lock.w && lock.ty < other.ty + other.h && other.ty < lock.ty + lock.h) {
                error = where + "카메라 고정 구역 " + RectText(other) + " 와 " + RectText(lock) + " 가 겹친다";
                return false;
            }
        }
    }
    return true;
}

// 기믹을 원본 순서와 상관없이 위에서 아래로, 줄마다 왼쪽에서 오른쪽(처음 자리 왼쪽 위 칸 기준) 순서로 두고, 크기가 1칸 이상인지,
// 처음 자리와 경로 끝 사각형이 방 안에 드는지, 띄울 때 Solid 인 종류의 처음 자리가 빈칸만 덮는지 본다. 스크립트 이름은 원본을 읽을 때
// GimmickKinds 표로 확인했다
bool FinishGimmicks(Room& room, const std::string& where, std::string& error) {
    std::stable_sort(room.gimmicks.begin(), room.gimmicks.end(),
                     [](const GimmickSpot& a, const GimmickSpot& b) { return std::tie(a.ty, a.tx) < std::tie(b.ty, b.tx); });
    for (const GimmickSpot& g : room.gimmicks) {
        const std::string what = where + "기믹 " + g.script + " " + RectText(g);
        if (g.w < 1 || g.h < 1) {
            error = what + ": 크기는 1칸 이상이어야 한다";
            return false;
        }
        if (g.tx < 0 || g.ty < 0 || g.tx + g.w > room.width || g.ty + g.h > room.height) {
            error = what + " 가 방 밖으로 나간다";
            return false;
        }
        if (g.toTx < 0 || g.toTy < 0 || g.toTx + g.w > room.width || g.toTy + g.h > room.height) {
            error = what + " 의 경로 끝 " + CellText(g.toTx, g.toTy) + " 사각형이 방 밖으로 나간다";
            return false;
        }
        // 덮어쓰기로 고체가 되는 칸은 방 데이터에서 빈칸이어야 부순 뒤 뒷벽이 보이는 빈칸으로 돌아간다
        const GimmickKind* kind = FindGimmickKind(g.script);
        if (kind != nullptr && kind->shape == GimmickShape::Solid) {
            for (int ty = g.ty; ty < g.ty + g.h; ++ty) {
                for (int tx = g.tx; tx < g.tx + g.w; ++tx) {
                    if (room.tiles[static_cast<size_t>(ty * room.width + tx)] != Tile::Empty) {
                        error = what + " 가 덮는 칸 " + CellText(tx, ty) + " 가 빈칸이 아니다";
                        return false;
                    }
                }
            }
        }
    }
    return true;
}

// 두 원본(방 텍스트·LDtk 레벨)이 타일·시작점·스폰·횃불·카메라 고정 구역·체크포인트·기믹을 채운 방을 같은 규칙으로 마무리한다. 문 타일은 끝 열에만
// 두고 쪽마다 한 덩어리이며, 문이 있는 쪽에만 연결(left·right, 이어지는 방 이름)이 꼭 있어야 한다. 보스 방은 바닥 줄에 빈칸(구덩이)이 없어야 한다
// (보스가 떨어져 나가 잠긴 방을 풀 수 없게 되는 일을 막는다). 카메라 고정 구역은 FinishCameraLocks, 체크포인트는 FinishCheckpoints,
// 기믹은 FinishGimmicks 규칙을 따른다
bool FinishRoom(Room& room, const std::string& left, const std::string& right, const LinkKeys& keys, const std::string& where,
                std::string& error) {
    if (!FinishCameraLocks(room, where, error) || !FinishCheckpoints(room, where, error) || !FinishGimmicks(room, where, error)) {
        return false;
    }
    for (int ty = 0; ty < room.height; ++ty) {
        for (int tx = 1; tx < room.width - 1; ++tx) {
            if (room.IsDoor(tx, ty)) {
                error = where + "칸 (" + std::to_string(tx) + ", " + std::to_string(ty) +
                        "): 문은 왼쪽·오른쪽 끝 열에만 둘 수 있다";
                return false;
            }
        }
    }
    if (room.bossSpawn >= 0) {
        for (int tx = 0; tx < room.width; ++tx) {
            if (room.tiles[static_cast<size_t>((room.height - 1) * room.width + tx)] == Tile::Empty) {
                error = where + "보스 방의 바닥 줄 칸 (" + std::to_string(tx) + ", " + std::to_string(room.height - 1) +
                        ")가 빈칸이다: 보스 방에는 구덩이를 둘 수 없다";
                return false;
            }
        }
    }
    const framework::TileGrid grid = room.Grid();
    for (int ty = 0; ty < room.height; ++ty) {
        for (int tx = 0; tx < room.width; ++tx) {
            if (!framework::GentleSlopeJoined(grid, tx, ty)) {
                error = where + "칸 (" + std::to_string(tx) + ", " + std::to_string(ty) +
                        "): 완만한 경사의 반칸 변은 같은 높이 변(완만한 경사·반칸 블록)과 맞닿게 이어 놓는다";
                return false;
            }
        }
    }
    if (!CollectDoor(0, -1, where, room, error) || !CollectDoor(room.width - 1, 1, where, room, error)) {
        return false;
    }
    for (const int side : {-1, 1}) {
        const std::string& target = side < 0 ? left : right;
        const char* key = side < 0 ? keys.left : keys.right;
        Door* door = nullptr;
        for (Door& d : room.doors) {
            if (d.side == side) {
                door = &d;
            }
        }
        if (!door && !target.empty()) {
            error = where + SideName(side) + " 끝 열에 문이 없는데 " + key + " 연결이 있다";
            return false;
        }
        if (door && target.empty()) {
            error = where + SideName(side) + " 문이 이어지는 방(" + key + ")이 없다";
            return false;
        }
        if (door) {
            door->target = target;
        }
    }
    return true;
}

}  // namespace

std::span<const SpawnGlyph> SpawnGlyphs() { return kSpawnGlyphs; }

std::span<const GimmickKind> GimmickKinds() { return kGimmickKinds; }

const GimmickKind* FindGimmickKind(std::string_view script) {
    for (const GimmickKind& kind : kGimmickKinds) {
        if (script == kind.script) {
            return &kind;
        }
    }
    return nullptr;
}

const SpawnGlyph* FindSpawnScript(std::string_view script) {
    for (const SpawnGlyph& entry : kSpawnGlyphs) {
        if (script == entry.script) {
            return &entry;
        }
    }
    return nullptr;
}

bool Room::IsSolid(int tx, int ty) const {
    if (tx < 0 || tx >= width || ty >= height) {
        return true;
    }
    if (ty < 0) {
        return false;
    }
    const Tile tile = tiles[static_cast<size_t>(ty * width + tx)];
    return tile == Tile::Solid || tile == Tile::Door || tile == Tile::Spike;
}

bool Room::IsOneWay(int tx, int ty) const {
    if (tx < 0 || tx >= width || ty < 0 || ty >= height) {
        return false;
    }
    return tiles[static_cast<size_t>(ty * width + tx)] == Tile::OneWay;
}

bool Room::IsDoor(int tx, int ty) const {
    if (tx < 0 || tx >= width || ty < 0 || ty >= height) {
        return false;
    }
    return tiles[static_cast<size_t>(ty * width + tx)] == Tile::Door;
}

bool Room::IsSpike(int tx, int ty) const {
    if (tx < 0 || tx >= width || ty < 0 || ty >= height) {
        return false;
    }
    return tiles[static_cast<size_t>(ty * width + tx)] == Tile::Spike;
}

bool Room::WallExposed(int tx, int ty, int dx, int dy) const {
    const int nx = tx + dx;
    const int ny = ty + dy;
    if (ny < 0) {
        return false;
    }
    const framework::TileShape shape = ShapeAt(nx, ny);
    if (!framework::IsSlope(shape)) {
        return !IsWall(nx, ny) && !IsSpike(nx, ny);
    }
    // 이웃 경사 칸의 아랫변은 칸 높이 전체이고 윗쪽은 트였다. 옆으로 맞댄 변은 그 높이가 칸 높이 전체일 때만 막는다
    if (dy != 0) {
        return dy > 0;
    }
    const framework::SlopeEdges e = framework::SlopeEdgesOf(shape);
    return (dx > 0 ? e.left : e.right) < 2;
}

uint32_t CellHash(int tx, int ty) {
    uint32_t h = static_cast<uint32_t>(tx) * 374761393u + static_cast<uint32_t>(ty) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

int AutoBackTileId(int tx, int ty) {
    const uint32_t h = CellHash(tx, ty);
    return tileset::kBack[h % 89 == 0 ? 2 : (h % 9 == 0 ? 1 : 0)].id;
}

int AutoStoneTileId(int tx, int ty, int exposedMask) {
    const int variant = CellHash(tx, ty) % 6 == 0 ? 1 : 0;
    return tileset::kStone[variant * 16 + exposedMask].id;
}

void AutoBackTiles(const Room& room, std::vector<RoomTile>& out) {
    out.clear();
    for (int ty = 0; ty < room.height; ++ty) {
        for (int tx = 0; tx < room.width; ++tx) {
            if (room.IsWall(tx, ty)) {
                continue;
            }
            out.push_back({tx * kTileSize, ty * kTileSize, AutoBackTileId(tx, ty)});
            if (room.IsWall(tx, ty - 1)) {
                out.push_back({tx * kTileSize, ty * kTileSize, tileset::kBackShadow.id});
            }
        }
    }
}

namespace {

// 칸 (tx, ty) 쪽으로 이웃 칸 (nx, ty) 가 맞댄 변의 높이(반칸 수). 고체는 칸 높이 전체다
int FacingEdge(const Room& room, int nx, int ty, int side) {
    if (room.IsWall(nx, ty)) {
        return 2;
    }
    const framework::TileShape shape = room.ShapeAt(nx, ty);
    const framework::SlopeEdges e = framework::SlopeEdgesOf(shape);
    return side > 0 ? e.left : e.right;
}

// 경사 칸의 타일. 반칸 블록은 옆 칸이 맞댄 변의 높이가 0 인 쪽을 트인 쪽으로 본 변형(왼쪽 1, 오른쪽 2)이다
int SlopeTileId(const Room& room, int tx, int ty, framework::TileShape shape) {
    switch (shape) {
        case framework::TileShape::SlopeUpRight: return tileset::kSlopeUpRight.id;
        case framework::TileShape::SlopeUpLeft: return tileset::kSlopeUpLeft.id;
        case framework::TileShape::GentleUpRightLow: return tileset::kGentleUpRightLow.id;
        case framework::TileShape::GentleUpRightHigh: return tileset::kGentleUpRightHigh.id;
        case framework::TileShape::GentleUpLeftLow: return tileset::kGentleUpLeftLow.id;
        case framework::TileShape::GentleUpLeftHigh: return tileset::kGentleUpLeftHigh.id;
        default: break;
    }
    const int open = (FacingEdge(room, tx - 1, ty, -1) == 0 ? 1 : 0) | (FacingEdge(room, tx + 1, ty, 1) == 0 ? 2 : 0);
    return tileset::kHalfBlock[open].id;
}

}  // namespace

int SpikeOrientation(const Room& room, int tx, int ty) {
    const auto solid = [&](int x, int y) { return room.IsSolid(x, y) && !room.IsSpike(x, y); };
    if (solid(tx, ty + 1)) {
        return 0;
    }
    // 방 위쪽 바깥은 IsSolid 가 빈칸으로 보지만 천장 너머라 막힌 것으로 본다(WallExposed 와 같다)
    if (ty == 0 || solid(tx, ty - 1)) {
        return 1;
    }
    if (solid(tx - 1, ty)) {
        return 3;
    }
    if (solid(tx + 1, ty)) {
        return 2;
    }
    return 0;
}

void AutoFrontTiles(const Room& room, std::vector<RoomTile>& out) {
    out.clear();
    for (int ty = 0; ty < room.height; ++ty) {
        for (int tx = 0; tx < room.width; ++tx) {
            const int x = tx * kTileSize;
            const int y = ty * kTileSize;
            if (room.IsWall(tx, ty)) {
                const int mask = (room.WallExposed(tx, ty, 0, -1) ? 1 : 0) | (room.WallExposed(tx, ty, 1, 0) ? 2 : 0) |
                                 (room.WallExposed(tx, ty, 0, 1) ? 4 : 0) | (room.WallExposed(tx, ty, -1, 0) ? 8 : 0);
                out.push_back({x, y, AutoStoneTileId(tx, ty, mask)});
                continue;
            }
            if (const framework::TileShape shape = room.ShapeAt(tx, ty); framework::IsSlope(shape)) {
                out.push_back({x, y, SlopeTileId(room, tx, ty, shape)});
                continue;
            }
            if (room.IsSpike(tx, ty)) {
                out.push_back({x, y, tileset::kSpike[SpikeOrientation(room, tx, ty)].id});
                continue;
            }
            if (room.IsOneWay(tx, ty)) {
                const bool leftEnd = !room.IsOneWay(tx - 1, ty);
                const bool rightEnd = !room.IsOneWay(tx + 1, ty);
                out.push_back({x, y, (leftEnd ? tileset::kPlatformLeft : (rightEnd ? tileset::kPlatformRight : tileset::kPlatformMid)).id});
            }
        }
    }
}

framework::TileShape Room::ShapeAt(int tx, int ty) const {
    // 왼쪽·오른쪽 바깥은 위아래 끝까지 벽이다. 아래 바깥은 IsSolid(그림)와 달리 빈칸이라 몸통이 구덩이로 떨어져 나간다
    if (tx < 0 || tx >= width) {
        return framework::TileShape::Solid;
    }
    if (ty < 0 || ty >= height) {
        return framework::TileShape::Empty;
    }
    switch (tiles[static_cast<size_t>(ty * width + tx)]) {
        case Tile::Solid:
        case Tile::Door:
        case Tile::Spike:
            return framework::TileShape::Solid;
        case Tile::OneWay:
            return framework::TileShape::OneWay;
        case Tile::Empty:
            return framework::TileShape::Empty;
        default:
            break;
    }
    for (const SlopeTile& slope : kSlopeTiles) {
        if (slope.tile == tiles[static_cast<size_t>(ty * width + tx)]) {
            return slope.shape;
        }
    }
    return framework::TileShape::Empty;
}

framework::TileGrid Room::Grid() const {
    return framework::TileGrid(kTileSize, this, [](const void* room, int tx, int ty) {
        return static_cast<const Room*>(room)->ShapeAt(tx, ty);
    });
}

const Door* Room::DoorOn(int side) const {
    for (const Door& door : doors) {
        if (door.side == side) {
            return &door;
        }
    }
    return nullptr;
}

float Room::DoorEntryX(int side, float bodyW) const {
    return side < 0 ? framework::CenterFromMinEdge(framework::TileOrigin(1, kTileSize), bodyW)
                    : framework::CenterFromMaxEdge(framework::TileOrigin(width - 1, kTileSize), bodyW);
}

int Room::CameraLockAt(float x, float y) const {
    for (size_t i = 0; i < cameraLocks.size(); ++i) {
        const CameraLock& lock = cameraLocks[i];
        const auto left = static_cast<float>(lock.tx * kTileSize);
        const auto top = static_cast<float>(lock.ty * kTileSize);
        if (x >= left && x < left + static_cast<float>(lock.w * kTileSize) && y >= top && y < top + static_cast<float>(lock.h * kTileSize)) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool ParseRoom(std::string_view name, std::string_view text, Room& out, std::string& error) {
    std::vector<std::string_view> lines;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        std::string_view line = text.substr(pos, end - pos);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        lines.push_back(line);
        pos = end + 1;
    }
    while (!lines.empty() && lines.back().empty()) {
        lines.pop_back();
    }

    // 지도는 첫 빈 줄까지다. 지도 글자 '=' 가 원웨이 발판이라 연결 줄과 섞이지 않게 빈 줄로 가른다
    const std::string where = std::string(name) + ": ";
    const size_t mapRows = static_cast<size_t>(std::find(lines.begin(), lines.end(), std::string_view{}) - lines.begin());
    if (static_cast<int>(mapRows) < kMinRoomTilesY) {
        error = where + "방 높이는 " + std::to_string(kMinRoomTilesY) + "줄 이상이어야 한다(지도는 첫 빈 줄까지다)";
        return false;
    }
    const std::vector<std::string_view> map(lines.begin(), lines.begin() + static_cast<std::ptrdiff_t>(mapRows));
    Room room;
    room.name = std::string(name);
    room.width = static_cast<int>(map.front().size());
    room.height = static_cast<int>(mapRows);
    if (room.width < kViewTilesX) {
        error = where + "방 너비는 " + std::to_string(kViewTilesX) + "칸 이상이어야 한다";
        return false;
    }
    room.tiles.assign(static_cast<size_t>(room.width * room.height), Tile::Empty);
    for (int ty = 0; ty < room.height; ++ty) {
        const std::string_view line = map[static_cast<size_t>(ty)];
        if (static_cast<int>(line.size()) != room.width) {
            error = where + std::to_string(ty + 1) + "번째 줄의 길이가 첫 줄과 다르다" +
                    (line.find(" = ") != std::string_view::npos ? "(연결 줄은 지도 뒤에 빈 줄을 두고 적는다)" : "");
            return false;
        }
        for (int tx = 0; tx < room.width; ++tx) {
            const char c = line[static_cast<size_t>(tx)];
            Tile& tile = room.tiles[static_cast<size_t>(ty * room.width + tx)];
            if (c == '#') {
                tile = Tile::Solid;
            } else if (c == '=') {
                tile = Tile::OneWay;
            } else if (c == '^') {
                tile = Tile::Spike;
            } else if (c == '|') {
                tile = Tile::Door;
            } else if (const SlopeTile* slope = FindSlopeTile(c)) {
                tile = slope->tile;
            } else if (c == '*') {
                room.torches.push_back({tx, ty});
            } else if (c == 'P') {
                if (room.hasStart) {
                    error = where + "플레이어 시작점 'P' 는 한 개까지다";
                    return false;
                }
                room.hasStart = true;
                room.playerTx = tx;
                room.playerTy = ty;
            } else if (c == 'E') {
                if (room.entryTx >= 0) {
                    error = where + "디버그 워프 진입점 'E' 는 한 개까지다";
                    return false;
                }
                room.entryTx = tx;
                room.entryTy = ty;
            } else if (const SpawnGlyph* glyph = FindSpawnGlyph(c)) {
                if (glyph->boss) {
                    if (room.bossSpawn >= 0) {
                        error = where + "보스 스폰은 한 개까지다";
                        return false;
                    }
                    room.bossSpawn = static_cast<int>(room.spawns.size());
                }
                room.spawns.push_back({tx, ty, glyph->script, glyph->boss});
            } else if (c != '.') {
                error = where + std::to_string(ty + 1) + "번째 줄에 모르는 글자 '" + std::string(1, c) + "' 가 있다";
                return false;
            }
        }
    }
    // 지도 뒤의 연결 줄. 'left = 방이름'·'right = 방이름' 은 문이 이어지는 방, 'backdrop = 원경이름' 은 야외 방의 원경,
    // 'lock = tx ty w h' 는 카메라 고정 구역, 'checkpoint = tx ty w h' 는 체크포인트, 'gimmick = 스크립트이름 tx ty w h [toTx toTy]' 는 기믹이다
    std::string links[2];
    bool hasBackdrop = false;
    for (size_t i = mapRows; i < lines.size(); ++i) {
        const std::string_view line = Trim(lines[i]);
        if (line.empty()) {
            continue;
        }
        const std::string lineNo = std::to_string(i + 1) + "번째 줄: ";
        const size_t eq = line.find('=');
        const std::string_view key = eq == std::string_view::npos ? std::string_view{} : Trim(line.substr(0, eq));
        const std::string_view value = eq == std::string_view::npos ? std::string_view{} : Trim(line.substr(eq + 1));
        if (key == "lock") {
            CameraLock lock;
            if (!ParseTileRect(value, lock)) {
                error = where + lineNo + "lock 은 'lock = tx ty w h'(칸 단위 정수 넷)로 적는다";
                return false;
            }
            room.cameraLocks.push_back(lock);
            continue;
        }
        if (key == "checkpoint") {
            Checkpoint checkpoint;
            if (!ParseTileRect(value, checkpoint)) {
                error = where + lineNo + "checkpoint 는 'checkpoint = tx ty w h'(칸 단위 정수 넷)로 적는다";
                return false;
            }
            room.checkpoints.push_back(checkpoint);
            continue;
        }
        if (key == "gimmick") {
            const size_t nameEnd = std::min(value.find_first_of(" \t"), value.size());
            const std::string_view script = value.substr(0, nameEnd);
            std::array<int, 6> numbers{};
            size_t count = 0;
            if (!ParseIntList(Trim(value.substr(nameEnd)), numbers, count) || (count != 4 && count != 6)) {
                error = where + lineNo + "gimmick 은 'gimmick = 스크립트이름 tx ty w h [toTx toTy]'(칸 단위 정수 넷이나 여섯)로 적는다";
                return false;
            }
            const GimmickKind* kind = FindGimmickKind(script);
            if (kind == nullptr) {
                std::string known;
                for (const GimmickKind& k : kGimmickKinds) {
                    known += (known.empty() ? "" : ", ") + std::string(k.script);
                }
                error = where + lineNo + "모르는 기믹 '" + std::string(script) + "' 다(" + known + ")";
                return false;
            }
            if (count == 6 && !kind->path) {
                error = where + lineNo + "기믹 " + std::string(script) + " 은 경로 끝을 받지 않는다('gimmick = " + std::string(script) +
                        " tx ty w h')";
                return false;
            }
            GimmickSpot spot{kind->script, numbers[0], numbers[1], numbers[2], numbers[3], numbers[0], numbers[1]};
            if (count == 6) {
                spot.toTx = numbers[4];
                spot.toTy = numbers[5];
            }
            room.gimmicks.push_back(std::move(spot));
            continue;
        }
        if (key == "backdrop" && !value.empty()) {
            if (hasBackdrop) {
                error = where + lineNo + "backdrop 이 두 번 있다";
                return false;
            }
            hasBackdrop = true;
            if (!SetBackdrop(room, value, where, error)) {
                return false;
            }
            continue;
        }
        const int side = key == "left" ? -1 : (key == "right" ? 1 : 0);
        if (side == 0 || value.empty()) {
            error = where + lineNo +
                    "지도 뒤에는 빈 줄과 'left = 방이름'·'right = 방이름'·'backdrop = 원경이름'·'lock = tx ty w h'·'checkpoint = tx ty w h'·"
                    "'gimmick = 스크립트이름 tx ty w h [toTx toTy]' 줄만 올 수 있다";
            return false;
        }
        std::string& link = links[side < 0 ? 0 : 1];
        if (!link.empty()) {
            error = where + lineNo + std::string(key) + " 연결이 두 번 있다";
            return false;
        }
        link = std::string(value);
    }
    if (!FinishRoom(room, links[0], links[1], kTextKeys, where, error)) {
        return false;
    }
    if (room.backdrop.empty()) {
        AutoBackTiles(room, room.backTiles);
    }
    AutoFrontTiles(room, room.frontTiles);
    out = std::move(room);
    return true;
}

namespace {

// 레벨 필드 key 의 문자열 값. 없거나 null 이면 빈 문자열이고, 문자열이 아니면 실패한다
bool ReadStringField(const framework::ldtk::Level& level, const char* key, const std::string& where, std::string& out,
                     std::string& error) {
    out.clear();
    const framework::ldtk::Field* field = framework::ldtk::FindField(level.fields, key);
    if (!field || field->value.IsNull()) {
        return true;
    }
    if (!field->value.IsString()) {
        error = where + "레벨 필드 " + key + " 는 문자열(String·enum)이어야 한다";
        return false;
    }
    out = field->value.AsString();
    return true;
}

// 레벨 필드 key 의 Bool 값. 없거나 null 이면 거짓이고, Bool 이 아니면 실패한다
bool ReadBoolField(const framework::ldtk::Level& level, const char* key, const std::string& where, bool& out, std::string& error) {
    out = false;
    const framework::ldtk::Field* field = framework::ldtk::FindField(level.fields, key);
    if (!field || field->value.IsNull()) {
        return true;
    }
    if (!field->value.IsBool()) {
        error = where + "레벨 필드 " + key + " 는 Bool 이어야 한다";
        return false;
    }
    out = field->value.AsBool();
    return true;
}

// 사각형 엔티티(CameraLock·Checkpoint)를 칸 단위 사각형으로 옮긴다. 왼쪽 위와 크기가 칸 격자에 맞아야 한다(범위·겹침·칸 검사는 FinishRoom 이 본다)
template <typename Rect>
bool LdtkTileRect(const framework::ldtk::Entity& entity, const std::string& where, Rect& out, std::string& error) {
    const float left = static_cast<float>(entity.pxX) - entity.pivotX * static_cast<float>(entity.width);
    const float top = static_cast<float>(entity.pxY) - entity.pivotY * static_cast<float>(entity.height);
    const auto onGrid = [](float v) {
        const float cells = v / static_cast<float>(kTileSize);
        return std::fabs(cells - std::round(cells)) < 1.0e-4f;
    };
    if (!onGrid(left) || !onGrid(top) || entity.width % kTileSize != 0 || entity.height % kTileSize != 0) {
        error = where + "엔티티 " + entity.identifier + " (px " + std::to_string(entity.pxX) + ", " + std::to_string(entity.pxY) +
                ") 의 위치·크기가 칸 격자(" + std::to_string(kTileSize) + "px)에 맞지 않는다";
        return false;
    }
    out.tx = static_cast<int>(std::round(left / static_cast<float>(kTileSize)));
    out.ty = static_cast<int>(std::round(top / static_cast<float>(kTileSize)));
    out.w = entity.width / kTileSize;
    out.h = entity.height / kTileSize;
    return true;
}

// 기믹 엔티티의 경로 끝(Point 필드 kLdtkGimmickTargetField 의 칸 cx, cy)을 spot.toTx·toTy 에 넣는다. 필드가 없거나 null 이면 처음 자리다.
// 경로 끝을 받지 않는 종류(GimmickKind::path 가 거짓)는 필드가 null 이 아니면 실패한다
bool LdtkGimmickTarget(const framework::ldtk::Entity& entity, const GimmickKind& kind, const std::string& where, GimmickSpot& spot,
                       std::string& error) {
    spot.toTx = spot.tx;
    spot.toTy = spot.ty;
    const framework::ldtk::Field* field = framework::ldtk::FindField(entity.fields, kLdtkGimmickTargetField);
    if (field == nullptr || field->value.IsNull()) {
        return true;
    }
    if (!kind.path) {
        error = where + "엔티티 " + entity.identifier + " (px " + std::to_string(entity.pxX) + ", " + std::to_string(entity.pxY) + ") 는 필드 " +
                kLdtkGimmickTargetField + " 를 받지 않는다";
        return false;
    }
    const loom::JsonValue* cx = field->value.IsObject() ? field->value.Find("cx") : nullptr;
    const loom::JsonValue* cy = field->value.IsObject() ? field->value.Find("cy") : nullptr;
    if (cx == nullptr || cy == nullptr || !cx->GetInt(spot.toTx) || !cy->GetInt(spot.toTy)) {
        error = where + "엔티티 " + entity.identifier + " (px " + std::to_string(entity.pxX) + ", " + std::to_string(entity.pxY) + ") 의 필드 " +
                kLdtkGimmickTargetField + " 는 Point(칸 cx, cy)여야 한다";
        return false;
    }
    return true;
}

// 엔티티 사각형 아래 가운데 바로 위 픽셀이 든 칸. 기준점(pivot)과 크기를 바꿔도 발이 놓인 칸이 그대로다
void EntityCell(const framework::ldtk::Entity& entity, int& tx, int& ty) {
    const float left = static_cast<float>(entity.pxX) - entity.pivotX * static_cast<float>(entity.width);
    const float top = static_cast<float>(entity.pxY) - entity.pivotY * static_cast<float>(entity.height);
    const float footX = left + static_cast<float>(entity.width) * 0.5f;
    const float footY = top + static_cast<float>(entity.height) - 1.0f;
    tx = static_cast<int>(std::floor(footX / static_cast<float>(kTileSize)));
    ty = static_cast<int>(std::floor(footY / static_cast<float>(kTileSize)));
}

// 타일셋(Assets/tileset.png)의 칸 수. 행 수는 그림 높이에서 여백을 빼고 간격 하나를 더한 것을 칸 + 간격으로 나눈 값이다
constexpr int kTilesetCount =
    tileset::kColumns * ((tileset::kHeight - 2 * tileset::kPadding + tileset::kSpacing) / (tileset::kTileSize + tileset::kSpacing));

// LDtk 레벨의 타일 레이어(타일셋이 있는 레이어)를 room 의 뒷벽·칸 패스 타일로 옮긴다. 레이어는 아래 것(파일의 뒤)부터, 타일은 레이어 안의
// 파일 순서로 붙인다. 각 패스에 타일 레이어가 하나라도 있었는지 hasBack·hasFront 에 알린다
bool CollectLdtkTiles(const framework::ldtk::Project& project, const framework::ldtk::Level& level, const std::string& where, Room& room,
                      bool& hasBack, bool& hasFront, std::string& error) {
    hasBack = false;
    hasFront = false;
    for (auto layer = level.layers.rbegin(); layer != level.layers.rend(); ++layer) {
        if (layer->tilesetDefUid < 0) {
            continue;
        }
        const std::string at = where + "레이어 " + layer->identifier + ": ";
        const framework::ldtk::TilesetDef* tileset = project.FindTilesetDef(layer->tilesetDefUid);
        if (tileset == nullptr || tileset->gridSize != tileset::kTileSize || tileset->padding != tileset::kPadding ||
            tileset->spacing != tileset::kSpacing || tileset->pxWidth != tileset::kWidth || tileset->pxHeight != tileset::kHeight) {
            error = at + "타일셋이 게임 타일셋(Assets/tileset.png)과 격자·여백·간격·크기가 다르다";
            return false;
        }
        const bool back = layer->identifier == kBackTileLayer;
        std::vector<RoomTile>& out = back ? room.backTiles : room.frontTiles;
        (back ? hasBack : hasFront) = true;
        for (const framework::ldtk::TileInstance& tile : layer->tiles) {
            const std::string cell = at + "타일 (" + std::to_string(tile.pxX) + ", " + std::to_string(tile.pxY) + "): ";
            if (tile.id < 0 || tile.id >= kTilesetCount) {
                error = cell + "타일 번호 " + std::to_string(tile.id) + " 이 타일셋 밖이다";
                return false;
            }
            const int srcX = tileset::kPadding + (tile.id % tileset::kColumns) * (tileset::kTileSize + tileset::kSpacing);
            const int srcY = tileset::kPadding + (tile.id / tileset::kColumns) * (tileset::kTileSize + tileset::kSpacing);
            if (tile.srcX != srcX || tile.srcY != srcY) {
                error = cell + "그림 위치(src)가 타일 번호 " + std::to_string(tile.id) + " 의 칸과 다르다";
                return false;
            }
            if (tile.pxX <= -kTileSize || tile.pxX >= room.width * kTileSize || tile.pxY <= -kTileSize || tile.pxY >= room.height * kTileSize) {
                error = cell + "방과 겹치지 않는다";
                return false;
            }
            out.push_back({tile.pxX, tile.pxY, tile.id, tile.flipX, tile.flipY});
        }
    }
    return true;
}

}  // namespace

bool RoomFromLdtk(const framework::ldtk::Project& project, const framework::ldtk::Level& level, Room& out,
                  std::string& error) {
    using framework::ldtk::LayerType;
    const std::string where = level.identifier + ": ";
    const framework::ldtk::Layer* collision = level.FindLayer("Collision");
    if (!collision || collision->type != LayerType::IntGrid) {
        error = where + "IntGrid 레이어 Collision 이 없다";
        return false;
    }
    if (collision->gridSize != kTileSize) {
        error = where + "Collision 레이어의 칸 크기는 " + std::to_string(kTileSize) + "px 이어야 한다";
        return false;
    }
    if (collision->cellHeight < kMinRoomTilesY) {
        error = where + "방 높이는 " + std::to_string(kMinRoomTilesY) + "칸 이상이어야 한다";
        return false;
    }
    if (collision->cellWidth < kViewTilesX) {
        error = where + "방 너비는 " + std::to_string(kViewTilesX) + "칸 이상이어야 한다";
        return false;
    }
    Room room;
    room.name = level.identifier;
    room.width = collision->cellWidth;
    room.height = collision->cellHeight;
    room.tiles.assign(static_cast<size_t>(room.width * room.height), Tile::Empty);
    for (size_t i = 0; i < room.tiles.size(); ++i) {
        const int value = collision->intGrid[i];
        if (value == 0) {
            continue;
        }
        const std::string_view name = project.IntGridName(*collision, value);
        if (name == "Solid") {
            room.tiles[i] = Tile::Solid;
        } else if (name == "OneWay") {
            room.tiles[i] = Tile::OneWay;
        } else if (name == "Door") {
            room.tiles[i] = Tile::Door;
        } else if (name == "Spike") {
            room.tiles[i] = Tile::Spike;
        } else if (const SlopeTile* slope = FindSlopeTile(name)) {
            room.tiles[i] = slope->tile;
        } else {
            error = where + "칸 (" + std::to_string(static_cast<int>(i) % room.width) + ", " +
                    std::to_string(static_cast<int>(i) / room.width) + "): 모르는 Collision 값 " + std::to_string(value) +
                    (name.empty() ? std::string() : " '" + std::string(name) + "'") + " 이다";
            return false;
        }
    }

    if (const framework::ldtk::Layer* entities = level.FindLayer("Entities")) {
        if (entities->type != LayerType::Entities) {
            error = where + "Entities 레이어가 엔티티 레이어가 아니다";
            return false;
        }
        for (const framework::ldtk::Entity& entity : entities->entities) {
            if (entity.identifier == kLdtkCameraLockEntity) {
                CameraLock lock;
                if (!LdtkTileRect(entity, where, lock, error)) {
                    return false;
                }
                room.cameraLocks.push_back(lock);
                continue;
            }
            if (entity.identifier == kLdtkCheckpointEntity) {
                Checkpoint checkpoint;
                if (!LdtkTileRect(entity, where, checkpoint, error)) {
                    return false;
                }
                room.checkpoints.push_back(checkpoint);
                continue;
            }
            if (const GimmickKind* kind = FindGimmickKind(entity.identifier)) {
                GimmickSpot spot;
                spot.script = kind->script;
                if (!LdtkTileRect(entity, where, spot, error) || !LdtkGimmickTarget(entity, *kind, where, spot, error)) {
                    return false;
                }
                room.gimmicks.push_back(std::move(spot));
                continue;
            }
            int tx = 0;
            int ty = 0;
            EntityCell(entity, tx, ty);
            const std::string what = "엔티티 " + entity.identifier + " (" + std::to_string(tx) + ", " + std::to_string(ty) + ")";
            if (tx < 0 || tx >= room.width || ty < 0 || ty >= room.height) {
                error = where + what + " 가 방 밖에 있다";
                return false;
            }
            if (room.tiles[static_cast<size_t>(ty * room.width + tx)] != Tile::Empty) {
                error = where + what + " 가 빈칸이 아닌 칸에 있다";
                return false;
            }
            if (entity.identifier == "Player") {
                if (room.hasStart) {
                    error = where + "Player 엔티티는 한 개까지다";
                    return false;
                }
                room.hasStart = true;
                room.playerTx = tx;
                room.playerTy = ty;
            } else if (entity.identifier == "Entry") {
                if (room.entryTx >= 0) {
                    error = where + "Entry 엔티티는 한 개까지다";
                    return false;
                }
                room.entryTx = tx;
                room.entryTy = ty;
            } else if (entity.identifier == "Torch") {
                room.torches.push_back({tx, ty});
            } else if (const SpawnGlyph* spawn = FindSpawnScript(entity.identifier)) {
                room.spawns.push_back({tx, ty, spawn->script, spawn->boss});
            } else {
                error = where + "모르는 엔티티 " + entity.identifier + " 다";
                return false;
            }
        }
    }
    // 에디터에 놓은 순서가 아니라 방 텍스트와 같은 읽기 순서로 둔다. 스폰 순서가 같은 틱에 띄우는 순서다
    const auto readingOrder = [](const auto& a, const auto& b) { return std::tie(a.ty, a.tx) < std::tie(b.ty, b.tx); };
    std::stable_sort(room.spawns.begin(), room.spawns.end(), readingOrder);
    std::stable_sort(room.torches.begin(), room.torches.end(), readingOrder);
    for (size_t i = 0; i < room.spawns.size(); ++i) {
        if (!room.spawns[i].boss) {
            continue;
        }
        if (room.bossSpawn >= 0) {
            error = where + "보스 스폰은 한 개까지다";
            return false;
        }
        room.bossSpawn = static_cast<int>(i);
    }

    std::string left;
    std::string right;
    std::string backdrop;
    if (!ReadStringField(level, kLdtkKeys.left, where, left, error) ||
        !ReadStringField(level, kLdtkKeys.right, where, right, error) ||
        !ReadStringField(level, kLdtkBackdropField, where, backdrop, error)) {
        return false;
    }
    if (!backdrop.empty() && !SetBackdrop(room, backdrop, where, error)) {
        return false;
    }
    if (!FinishRoom(room, left, right, kLdtkKeys, where, error)) {
        return false;
    }
    bool hasBack = false;
    bool hasFront = false;
    if (!CollectLdtkTiles(project, level, where, room, hasBack, hasFront, error)) {
        return false;
    }
    if (!hasBack && room.backdrop.empty()) {
        AutoBackTiles(room, room.backTiles);
    }
    if (!hasFront) {
        AutoFrontTiles(room, room.frontTiles);
    }
    out = std::move(room);
    return true;
}

bool AppendLdtkRooms(std::string_view source, std::string_view json, std::vector<Room>& out, std::string& error, bool includeDevRooms) {
    const std::string where = std::string(source) + ": ";
    framework::ldtk::Project project;
    if (!framework::ldtk::ParseProject(json, project, error)) {
        error = where + error;
        return false;
    }
    std::vector<Room> rooms;
    rooms.reserve(project.levels.size());
    for (const framework::ldtk::Level& level : project.levels) {
        // 건너뛰는 개발 전용 방은 방 검사도 하지 않는다
        bool dev = false;
        if (!ReadBoolField(level, kLdtkDevField, level.identifier + ": ", dev, error)) {
            error = where + error;
            return false;
        }
        if (dev && !includeDevRooms) {
            continue;
        }
        Room room;
        if (!RoomFromLdtk(project, level, room, error)) {
            error = where + error;
            return false;
        }
        rooms.push_back(std::move(room));
    }
    out.insert(out.end(), std::make_move_iterator(rooms.begin()), std::make_move_iterator(rooms.end()));
    return true;
}

bool LinkRooms(std::vector<Room>& rooms, int& start, std::string& error) {
    for (size_t i = 0; i < rooms.size(); ++i) {
        for (size_t j = i + 1; j < rooms.size(); ++j) {
            if (rooms[i].name == rooms[j].name) {
                error = "방 이름이 겹친다: " + rooms[i].name;
                return false;
            }
        }
    }
    start = -1;
    for (size_t i = 0; i < rooms.size(); ++i) {
        if (!rooms[i].hasStart) {
            continue;
        }
        if (start >= 0) {
            error = "플레이어 시작점이 " + rooms[static_cast<size_t>(start)].name + ", " + rooms[i].name + " 두 방에 있다";
            return false;
        }
        start = static_cast<int>(i);
    }
    if (start < 0) {
        error = "플레이어 시작점이 있는 방이 없다";
        return false;
    }
    for (Room& room : rooms) {
        for (Door& door : room.doors) {
            const std::string where = room.name + ": " + SideName(door.side) + " 문이 ";
            int target = -1;
            for (size_t i = 0; i < rooms.size(); ++i) {
                if (rooms[i].name == door.target) {
                    target = static_cast<int>(i);
                    break;
                }
            }
            if (target < 0) {
                error = where + "가리키는 방 '" + door.target + "' 를 찾을 수 없다";
                return false;
            }
            const Room& other = rooms[static_cast<size_t>(target)];
            const Door* back = other.DoorOn(-door.side);
            if (!back || back->target != room.name) {
                error = where + door.target + " 로 이어지는데, " + door.target + " 의 " + SideName(-door.side) + " 문이 이 방으로 이어지지 않는다";
                return false;
            }
            // 높이는 달라도 된다. 전환이 두 문 아래끝을 맞춰 플레이어를 옮기므로 칸 수가 같아야 몸통이 새 문 높이 안에 든다
            if (back->ty1 - back->ty0 != door.ty1 - door.ty0) {
                error = where + door.target + " 의 " + SideName(-door.side) + " 문과 칸 수가 다르다";
                return false;
            }
            door.targetRoom = target;
        }
    }
    return true;
}

bool CheckSpawnSpotsClear(const std::vector<Room>& rooms, float bodyW, float bodyH, std::string& error) {
    // 자리 하나: 오류 문구용 이름과 몸통이 차지할 수 있는 세로 구간(발은 bottom)
    struct Spot {
        std::string what;
        float x = 0.0f;
        float top = 0.0f;
        float bottom = 0.0f;
    };
    const auto origin = [](int tile) { return framework::TileOrigin(tile, kTileSize); };
    for (const Room& room : rooms) {
        std::vector<Spot> spots;
        if (room.hasStart) {
            const float feet = origin(room.playerTy + 1);
            spots.push_back({"시작점 " + CellText(room.playerTx, room.playerTy), framework::TileCenter(room.playerTx, kTileSize), feet - bodyH, feet});
        }
        if (room.entryTx >= 0) {
            const float feet = origin(room.entryTy + 1);
            spots.push_back({"진입점 " + CellText(room.entryTx, room.entryTy), framework::TileCenter(room.entryTx, kTileSize), feet - bodyH, feet});
        }
        for (const Checkpoint& cp : room.checkpoints) {
            spots.push_back({"체크포인트 " + RectText(cp) + " 의 다시 시작 자리", cp.SpotX(), cp.SpotFeetY() - bodyH, cp.SpotFeetY()});
        }
        for (const Door& door : room.doors) {
            const float feet = origin(door.ty1 + 1);
            spots.push_back({std::string(SideName(door.side)) + " 문으로 들어와 멈추는 자리", room.DoorEntryX(door.side, bodyW),
                             std::min(origin(door.ty0), feet - bodyH), feet});
        }
        for (const Spot& spot : spots) {
            const float left = spot.x - bodyW * 0.5f;
            const float right = spot.x + bodyW * 0.5f;
            for (size_t i = 0; i < room.gimmicks.size(); ++i) {
                const GimmickSpot& g = room.gimmicks[i];
                const GimmickKind* kind = FindGimmickKind(g.script);
                if (kind == nullptr || kind->shape != GimmickShape::Solid) {
                    continue;
                }
                // 맞닿기만 한 것은 겹침이 아니다(넓이가 있어야 한다)
                if (left < origin(g.tx + g.w) && origin(g.tx) < right && spot.top < origin(g.ty + g.h) && origin(g.ty) < spot.bottom) {
                    error = room.name + ": " + spot.what + " 에 선 플레이어 몸통이 기믹 " + std::to_string(i) + " " + g.script + " " + RectText(g) +
                            " 와 겹친다";
                    return false;
                }
            }
        }
    }
    return true;
}

}  // namespace loomzero
