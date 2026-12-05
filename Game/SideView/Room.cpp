#include "Room.h"

#include <array>

namespace sideview {

namespace {

constexpr std::array<SpawnGlyph, 1> kSpawnGlyphs{{
    {'w', "Walker"},
}};

const char* FindSpawnScript(char glyph) {
    for (const SpawnGlyph& entry : kSpawnGlyphs) {
        if (entry.glyph == glyph) {
            return entry.script;
        }
    }
    return nullptr;
}

}  // namespace

std::span<const SpawnGlyph> SpawnGlyphs() { return kSpawnGlyphs; }

bool Room::IsSolid(int tx, int ty) const {
    if (tx < 0 || tx >= width || ty >= height) {
        return true;
    }
    if (ty < 0) {
        return false;
    }
    return tiles[static_cast<size_t>(ty * width + tx)] == Tile::Solid;
}

bool Room::IsOneWay(int tx, int ty) const {
    if (tx < 0 || tx >= width || ty < 0 || ty >= height) {
        return false;
    }
    return tiles[static_cast<size_t>(ty * width + tx)] == Tile::OneWay;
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
    if (static_cast<int>(lines.size()) != kRoomHeight) {
        error = where + "방은 " + std::to_string(kRoomHeight) + "줄이어야 한다";
        return false;
    }
    Room room;
    room.name = std::string(name);
    room.width = static_cast<int>(lines.front().size());
    room.height = kRoomHeight;
    if (room.width < kViewTilesX) {
        error = where + "방 너비는 " + std::to_string(kViewTilesX) + "칸 이상이어야 한다";
        return false;
    }
    room.tiles.assign(static_cast<size_t>(room.width * room.height), Tile::Empty);
    int players = 0;
    for (int ty = 0; ty < room.height; ++ty) {
        const std::string_view line = lines[static_cast<size_t>(ty)];
        if (static_cast<int>(line.size()) != room.width) {
            error = where + std::to_string(ty + 1) + "번째 줄의 길이가 첫 줄과 다르다";
            return false;
        }
        for (int tx = 0; tx < room.width; ++tx) {
            const char c = line[static_cast<size_t>(tx)];
            if (c == '#') {
                room.tiles[static_cast<size_t>(ty * room.width + tx)] = Tile::Solid;
            } else if (c == '=') {
                room.tiles[static_cast<size_t>(ty * room.width + tx)] = Tile::OneWay;
            } else if (c == 'P') {
                room.playerTx = tx;
                room.playerTy = ty;
                players++;
            } else if (const char* script = FindSpawnScript(c)) {
                room.spawns.push_back({tx, ty, script});
            } else if (c != '.') {
                error = where + std::to_string(ty + 1) + "번째 줄에 모르는 글자 '" + std::string(1, c) + "' 가 있다";
                return false;
            }
        }
    }
    if (players != 1) {
        error = where + "플레이어 시작점 'P' 는 한 개여야 한다";
        return false;
    }
    out = std::move(room);
    return true;
}

}  // namespace sideview
