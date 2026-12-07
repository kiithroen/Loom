#include "Room.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <tuple>

#include "Framework/Ldtk.h"

namespace sideview {

namespace {

constexpr std::array<SpawnGlyph, 3> kSpawnGlyphs{{
    {'w', "Walker", false},
    {'t', "Turret", false},
    {'B', "Boss", true},
}};

constexpr std::array<const char*, kAbilityCount> kAbilityNames{"Slide"};

const SpawnGlyph* FindSpawnGlyph(char glyph) {
    for (const SpawnGlyph& entry : kSpawnGlyphs) {
        if (entry.glyph == glyph) {
            return &entry;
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

const char* SideName(int side) { return side < 0 ? "왼쪽" : "오른쪽"; }

// 방 원본마다 문 연결·어빌리티를 적는 키 이름(오류 문구에 쓴다)
struct LinkKeys {
    const char* left;
    const char* right;
    const char* ability;
};
constexpr LinkKeys kTextKeys{"left", "right", "ability"};
constexpr LinkKeys kLdtkKeys{"Left", "Right", "Ability"};

std::string_view Trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '	')) {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '	')) {
        s.remove_suffix(1);
    }
    return s;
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

// 두 원본(방 텍스트·LDtk 레벨)이 타일·시작점·스폰·횃불을 채운 방을 같은 규칙으로 마무리한다. 문 타일은 끝 열에만 두고 쪽마다 한 덩어리이며,
// 문이 있는 쪽에만 연결(left·right, 이어지는 방 이름)이 꼭 있어야 하고, 어빌리티는 보스 스폰이 있는 방에만 둔다
bool FinishRoom(Room& room, const std::string& left, const std::string& right, std::optional<Ability> reward,
                const LinkKeys& keys, const std::string& where, std::string& error) {
    for (int ty = 0; ty < room.height; ++ty) {
        for (int tx = 1; tx < room.width - 1; ++tx) {
            if (room.IsDoor(tx, ty)) {
                error = where + "칸 (" + std::to_string(tx) + ", " + std::to_string(ty) +
                        "): 문은 왼쪽·오른쪽 끝 열에만 둘 수 있다";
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
    if (reward && room.bossSpawn < 0) {
        error = where + keys.ability + " 는 보스 스폰이 있는 방에만 둔다";
        return false;
    }
    room.reward = reward;
    return true;
}

}  // namespace

std::span<const SpawnGlyph> SpawnGlyphs() { return kSpawnGlyphs; }

const char* AbilityName(Ability ability) { return kAbilityNames[static_cast<size_t>(ability)]; }

bool ParseAbility(std::string_view name, Ability& out) {
    for (size_t i = 0; i < kAbilityNames.size(); ++i) {
        if (name == kAbilityNames[i]) {
            out = static_cast<Ability>(i);
            return true;
        }
    }
    return false;
}

bool Room::IsSolid(int tx, int ty) const {
    if (tx < 0 || tx >= width || ty >= height) {
        return true;
    }
    if (ty < 0) {
        return false;
    }
    const Tile tile = tiles[static_cast<size_t>(ty * width + tx)];
    return tile == Tile::Solid || tile == Tile::Door;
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

framework::TileShape Room::ShapeAt(int tx, int ty) const {
    if (tx < 0 || tx >= width || ty >= height) {
        return framework::TileShape::Solid;
    }
    if (ty < 0) {
        return framework::TileShape::Empty;
    }
    switch (tiles[static_cast<size_t>(ty * width + tx)]) {
        case Tile::Solid:
        case Tile::Door:
            return framework::TileShape::Solid;
        case Tile::OneWay:
            return framework::TileShape::OneWay;
        case Tile::SlopeUpRight:
            return framework::TileShape::SlopeUpRight;
        case Tile::SlopeUpLeft:
            return framework::TileShape::SlopeUpLeft;
        case Tile::Empty:
            break;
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

    const std::string where = std::string(name) + ": ";
    if (static_cast<int>(lines.size()) < kRoomHeight) {
        error = where + "방 지도는 " + std::to_string(kRoomHeight) + "줄이어야 한다";
        return false;
    }
    const std::vector<std::string_view> map(lines.begin(), lines.begin() + kRoomHeight);
    Room room;
    room.name = std::string(name);
    room.width = static_cast<int>(map.front().size());
    room.height = kRoomHeight;
    if (room.width < kViewTilesX) {
        error = where + "방 너비는 " + std::to_string(kViewTilesX) + "칸 이상이어야 한다";
        return false;
    }
    room.tiles.assign(static_cast<size_t>(room.width * room.height), Tile::Empty);
    for (int ty = 0; ty < room.height; ++ty) {
        const std::string_view line = map[static_cast<size_t>(ty)];
        if (static_cast<int>(line.size()) != room.width) {
            error = where + std::to_string(ty + 1) + "번째 줄의 길이가 첫 줄과 다르다";
            return false;
        }
        for (int tx = 0; tx < room.width; ++tx) {
            const char c = line[static_cast<size_t>(tx)];
            Tile& tile = room.tiles[static_cast<size_t>(ty * room.width + tx)];
            if (c == '#') {
                tile = Tile::Solid;
            } else if (c == '=') {
                tile = Tile::OneWay;
            } else if (c == '|') {
                tile = Tile::Door;
            } else if (c == '/') {
                tile = Tile::SlopeUpRight;
            } else if (c == '\\') {
                tile = Tile::SlopeUpLeft;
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
    // 지도 뒤의 연결 줄. 'left = 방이름'·'right = 방이름' 은 문이 이어지는 방, 'ability = 이름' 은 보스를 쓰러뜨리면 얻는 어빌리티다
    std::string links[2];
    std::optional<Ability> reward;
    for (size_t i = static_cast<size_t>(kRoomHeight); i < lines.size(); ++i) {
        const std::string_view line = Trim(lines[i]);
        if (line.empty()) {
            continue;
        }
        const std::string lineNo = std::to_string(i + 1) + "번째 줄: ";
        const size_t eq = line.find('=');
        const std::string_view key = eq == std::string_view::npos ? std::string_view{} : Trim(line.substr(0, eq));
        const std::string_view value = eq == std::string_view::npos ? std::string_view{} : Trim(line.substr(eq + 1));
        if (key == "ability" && !value.empty()) {
            Ability ability{};
            if (!ParseAbility(value, ability)) {
                error = where + lineNo + "모르는 어빌리티 '" + std::string(value) + "' 다";
                return false;
            }
            if (reward) {
                error = where + lineNo + "ability 줄이 두 번 있다";
                return false;
            }
            reward = ability;
            continue;
        }
        const int side = key == "left" ? -1 : (key == "right" ? 1 : 0);
        if (side == 0 || value.empty()) {
            error = where + lineNo + "지도 " + std::to_string(kRoomHeight) +
                    "줄 뒤에는 빈 줄과 'left = 방이름'·'right = 방이름'·'ability = 어빌리티' 줄만 올 수 있다";
            return false;
        }
        std::string& link = links[side < 0 ? 0 : 1];
        if (!link.empty()) {
            error = where + lineNo + std::string(key) + " 연결이 두 번 있다";
            return false;
        }
        link = std::string(value);
    }
    if (!FinishRoom(room, links[0], links[1], reward, kTextKeys, where, error)) {
        return false;
    }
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

// 엔티티 사각형 아래 가운데 바로 위 픽셀이 든 칸. 기준점(pivot)과 크기를 바꿔도 발이 놓인 칸이 그대로다
void EntityCell(const framework::ldtk::Entity& entity, int& tx, int& ty) {
    const float left = static_cast<float>(entity.pxX) - entity.pivotX * static_cast<float>(entity.width);
    const float top = static_cast<float>(entity.pxY) - entity.pivotY * static_cast<float>(entity.height);
    const float footX = left + static_cast<float>(entity.width) * 0.5f;
    const float footY = top + static_cast<float>(entity.height) - 1.0f;
    tx = static_cast<int>(std::floor(footX / static_cast<float>(kTileSize)));
    ty = static_cast<int>(std::floor(footY / static_cast<float>(kTileSize)));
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
    if (collision->cellHeight != kRoomHeight) {
        error = where + "방 높이는 " + std::to_string(kRoomHeight) + "칸이어야 한다";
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
        } else if (name == "SlopeUpRight") {
            room.tiles[i] = Tile::SlopeUpRight;
        } else if (name == "SlopeUpLeft") {
            room.tiles[i] = Tile::SlopeUpLeft;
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
    std::string abilityName;
    if (!ReadStringField(level, kLdtkKeys.left, where, left, error) ||
        !ReadStringField(level, kLdtkKeys.right, where, right, error) ||
        !ReadStringField(level, kLdtkKeys.ability, where, abilityName, error)) {
        return false;
    }
    std::optional<Ability> reward;
    if (!abilityName.empty()) {
        Ability ability{};
        if (!ParseAbility(abilityName, ability)) {
            error = where + "모르는 어빌리티 '" + abilityName + "' 다";
            return false;
        }
        reward = ability;
    }
    if (!FinishRoom(room, left, right, reward, kLdtkKeys, where, error)) {
        return false;
    }
    out = std::move(room);
    return true;
}

bool AppendLdtkRooms(std::string_view source, std::string_view json, std::vector<Room>& out, std::string& error) {
    const std::string where = std::string(source) + ": ";
    framework::ldtk::Project project;
    if (!framework::ldtk::ParseProject(json, project, error)) {
        error = where + error;
        return false;
    }
    std::vector<Room> rooms;
    rooms.reserve(project.levels.size());
    for (const framework::ldtk::Level& level : project.levels) {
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
            if (back->ty0 != door.ty0 || back->ty1 != door.ty1) {
                error = where + door.target + " 의 " + SideName(-door.side) + " 문과 차지하는 줄이 다르다";
                return false;
            }
            door.targetRoom = target;
        }
    }
    return true;
}

}  // namespace sideview
