#include "Room.h"

#include <array>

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

const char* SideName(int side) { return side < 0 ? "왼쪽" : "오른쪽"; }
const char* SideKey(int side) { return side < 0 ? "left" : "right"; }

std::string_view Trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) {
        s.remove_suffix(1);
    }
    return s;
}

// 끝 열(column)의 문 글자를 세로로 이어진 한 덩어리로 묶어 side 쪽 문으로 더한다. 문 글자가 없으면 아무것도 하지 않는다
bool CollectDoor(const std::vector<std::string_view>& map, int column, int side, const std::string& where, Room& room,
                 std::string& error) {
    int first = -1;
    int last = -1;
    for (int ty = 0; ty < kRoomHeight; ++ty) {
        if (map[static_cast<size_t>(ty)][static_cast<size_t>(column)] != '|') {
            continue;
        }
        if (first >= 0 && last != ty - 1) {
            error = where + SideName(side) + " 문 '|' 은 세로로 끊기지 않게 하나만 둔다";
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
                if (tx != 0 && tx != room.width - 1) {
                    error = where + std::to_string(ty + 1) + "번째 줄: 문 '|' 은 왼쪽·오른쪽 끝 열에만 둘 수 있다";
                    return false;
                }
                tile = Tile::Door;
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
    if (!CollectDoor(map, 0, -1, where, room, error) || !CollectDoor(map, room.width - 1, 1, where, room, error)) {
        return false;
    }

    // 지도 뒤의 연결 줄. 문이 있는 쪽에만 적고, 문마다 꼭 적는다. 'ability = 이름' 은 보스를 쓰러뜨리면 얻는 어빌리티다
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
            if (room.reward) {
                error = where + lineNo + "ability 줄이 두 번 있다";
                return false;
            }
            room.reward = ability;
            continue;
        }
        const int side = key == "left" ? -1 : (key == "right" ? 1 : 0);
        if (side == 0 || value.empty()) {
            error = where + lineNo + "지도 " + std::to_string(kRoomHeight) +
                    "줄 뒤에는 빈 줄과 'left = 방이름'·'right = 방이름'·'ability = 어빌리티' 줄만 올 수 있다";
            return false;
        }
        Door* door = nullptr;
        for (Door& d : room.doors) {
            if (d.side == side) {
                door = &d;
            }
        }
        if (!door) {
            error = where + lineNo + SideName(side) + " 끝 열에 문 '|' 이 없는데 " + SideKey(side) + " 연결이 있다";
            return false;
        }
        if (!door->target.empty()) {
            error = where + lineNo + SideKey(side) + " 연결이 두 번 있다";
            return false;
        }
        door->target = std::string(value);
    }
    for (const Door& door : room.doors) {
        if (door.target.empty()) {
            error = where + SideName(door.side) + " 문의 연결 줄('" + SideKey(door.side) + " = 방이름')이 없다";
            return false;
        }
    }
    if (room.reward && room.bossSpawn < 0) {
        error = where + "ability 줄은 보스 스폰 'B' 가 있는 방에만 적는다";
        return false;
    }
    out = std::move(room);
    return true;
}

bool LinkRooms(std::vector<Room>& rooms, int& start, std::string& error) {
    start = -1;
    for (size_t i = 0; i < rooms.size(); ++i) {
        if (!rooms[i].hasStart) {
            continue;
        }
        if (start >= 0) {
            error = "플레이어 시작점 'P' 가 " + rooms[static_cast<size_t>(start)].name + ", " + rooms[i].name + " 두 방에 있다";
            return false;
        }
        start = static_cast<int>(i);
    }
    if (start < 0) {
        error = "플레이어 시작점 'P' 가 있는 방이 없다";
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
