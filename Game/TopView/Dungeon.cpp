#include "Dungeon.h"

#include <algorithm>
#include <cctype>
#include <format>
#include <fstream>
#include <optional>
#include <queue>
#include <sstream>

namespace game {

namespace {

// 결정적 64비트 난수 생성기 (SplitMix64)
class DeterministicRng {
public:
    explicit DeterministicRng(uint64_t seed) : state_(seed) {}

    uint64_t NextU64() {
        state_ += 0x9E3779B97F4A7C15ULL;
        uint64_t z = state_;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31);
    }

    size_t NextIndex(size_t bound) {
        return bound <= 1 ? 0 : static_cast<size_t>(NextU64() % bound);
    }

private:
    uint64_t state_;
};

std::string ToLowerAscii(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char ch : s) {
        out.push_back(static_cast<char>(std::tolower(ch)));
    }
    return out;
}

std::optional<RoomType> ClassifyTemplateName(std::string_view name) {
    std::string file = std::filesystem::path(name).filename().string();
    std::string lower = ToLowerAscii(file);
    std::string_view view(lower);
    if (view.starts_with("f2_") || view.starts_with("f3_")) {
        view.remove_prefix(3);
    }
    if (view.starts_with("start")) {
        return RoomType::Start;
    }
    if (view.starts_with("combat")) {
        return RoomType::Combat;
    }
    if (view.starts_with("treasure")) {
        return RoomType::Treasure;
    }
    if (view.starts_with("boss")) {
        return RoomType::Boss;
    }
    if (view.starts_with("shop")) {
        return RoomType::Shop;
    }
    return std::nullopt;
}

int ClassifyTemplateFloorMask(std::string_view name, RoomType type) {
    std::string file = std::filesystem::path(name).filename().string();
    std::string lower = ToLowerAscii(file);
    if (lower.starts_with("f2_")) {
        return 1 << 1;
    }
    if (lower.starts_with("f3_")) {
        return 1 << 2;
    }
    if (type == RoomType::Combat || type == RoomType::Boss) {
        return 1 << 0;
    }
    return 0;  // start, treasure, shop 은 전 층 공용
}

// 문 바로 안쪽 통로 타일인지 판정한다. 템플릿 검증에서 이 칸에 벽·기둥을 허용하지 않는다
bool IsDoorEntryTile(int tx, int ty, int width, int height) {
    // 상/하/좌/우 중앙 2타일 문 바로 안쪽 통로
    const int dx0 = width / 2 - 1;
    const int dx1 = width / 2;
    const int dy0 = height / 2 - 1;
    const int dy1 = height / 2;
    if ((tx == dx0 || tx == dx1) && (ty == 1 || ty == height - 2)) {
        return true;
    }
    if ((ty == dy0 || ty == dy1) && (tx == 1 || tx == width - 2)) {
        return true;
    }
    return false;
}

// ASCII 템플릿 한 장을 검증하며 파싱한다. 크기(짝수, 기본~최대), 외곽 벽, 문 앞 통로, 시작 지점 단일성,
// 유형별 필수 마커(보물 방 받침대, 보스 방 스폰, 상점 방 상인·진열대)를 확인하고 오류에는 파일명:줄:칸을 붙인다
bool ParseRoomTemplate(std::string_view name, std::string_view text, RoomTemplate& out, std::string& error) {
    std::optional<RoomType> type = ClassifyTemplateName(name);
    if (!type) {
        error = std::format("{}: 알 수 없는 방 템플릿 이름(start/combat/treasure/boss/shop 접두사 필요)", name);
        return false;
    }

    std::vector<std::string> lines;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string_view::npos) {
            std::string line(text.substr(pos));
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            if (!line.empty()) {
                lines.push_back(std::move(line));
            }
            break;
        }
        std::string line(text.substr(pos, end - pos));
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        lines.push_back(std::move(line));
        pos = end + 1;
    }
    while (!lines.empty() && lines.back().empty()) {
        lines.pop_back();
    }

    const int parsedHeight = static_cast<int>(lines.size());
    const int parsedWidth = lines.empty() ? 0 : static_cast<int>(lines[0].size());
    if (parsedHeight < kRoomHeight || parsedHeight > 20 || (parsedHeight % 2 != 0)) {
        error = std::format("{}: 높이는 {}~20 사이의 짝수여야 한다 (현재 {}줄)", name, kRoomHeight, lines.size());
        return false;
    }
    if (parsedWidth < kRoomWidth || parsedWidth > 40 || (parsedWidth % 2 != 0)) {
        error = std::format("{}: 가로 길이는 {}~40 사이의 짝수여야 한다 (현재 {}칸)", name, kRoomWidth, parsedWidth);
        return false;
    }

    RoomTemplate parsed;
    parsed.name = std::string(name);
    parsed.type = *type;
    parsed.floorMask = ClassifyTemplateFloorMask(name, *type);
    parsed.width = parsedWidth;
    parsed.height = parsedHeight;
    parsed.tiles.resize(static_cast<size_t>(parsedWidth * parsedHeight), TileKind::Floor);

    for (int ty = 0; ty < parsedHeight; ++ty) {
        const std::string& line = lines[static_cast<size_t>(ty)];
        if (static_cast<int>(line.size()) != parsedWidth) {
            error = std::format("{}:{}: 가로 길이는 {}칸이어야 한다 (현재 {}칸)", name, ty + 1, parsedWidth,
                                line.size());
            return false;
        }
        const bool isBorder = (ty == 0 || ty == parsedHeight - 1);
        for (int tx = 0; tx < parsedWidth; ++tx) {
            char ch = line[static_cast<size_t>(tx)];
            const bool cellBorder = isBorder || tx == 0 || tx == parsedWidth - 1;
            if (cellBorder && ch != '#') {
                error = std::format("{}:{}:{}: 외곽 테두리는 '#' 벽이어야 한다", name, ty + 1, tx + 1);
                return false;
            }

            TileKind tile = TileKind::Floor;
            switch (ch) {
                case '.':
                    tile = TileKind::Floor;
                    break;
                case '#':
                    tile = TileKind::Wall;
                    break;
                case 'O':
                    tile = TileKind::Pillar;
                    break;
                case '^':
                    tile = TileKind::Spike;
                    parsed.spikes.push_back({tx, ty});
                    break;
                case '~':
                    tile = TileKind::Water;
                    break;
                case '*':
                    tile = TileKind::Lava;
                    break;
                case 'u':
                    tile = TileKind::Pot;
                    break;
                case '%':
                    tile = TileKind::Bones;
                    break;
                case '@':
                    if (parsed.hasPlayerSpawn) {
                        error = std::format("{}:{}:{}: '@' 시작 지점은 방당 하나만 둘 수 있다", name, ty + 1,
                                            tx + 1);
                        return false;
                    }
                    parsed.hasPlayerSpawn = true;
                    parsed.playerSpawnX = static_cast<float>(tx) + 0.5f;
                    parsed.playerSpawnY = static_cast<float>(ty) + 0.5f;
                    break;
                case 'E':
                    parsed.enemySpawns.push_back({tx, ty});
                    break;
                case 'B':
                    parsed.bossSpawns.push_back({tx, ty});
                    break;
                case 'P':
                    parsed.pedestals.push_back({tx, ty});
                    break;
                case 'N':
                case '$':
                    if (parsed.type != RoomType::Shop) {
                        error = std::format("{}:{}:{}: '{}' 는 상점 방(shop)에서만 쓸 수 있다", name, ty + 1, tx + 1, ch);
                        return false;
                    }
                    (ch == 'N' ? parsed.npcSpawns : parsed.shopShelves).push_back({tx, ty});
                    break;
                default:
                    error = std::format("{}:{}:{}: 알 수 없는 타일 문자 '{}'", name, ty + 1, tx + 1, ch);
                    return false;
            }

            if (IsDoorEntryTile(tx, ty, parsedWidth, parsedHeight) &&
                (tile == TileKind::Wall || tile == TileKind::Pillar || IsBreakableTile(tile))) {
                error = std::format("{}:{}:{}: 문 앞 통로는 비워야 한다", name, ty + 1, tx + 1);
                return false;
            }
            parsed.tiles[static_cast<size_t>(ty * parsedWidth + tx)] = tile;
        }
    }

    if (parsed.type == RoomType::Treasure && parsed.pedestals.empty()) {
        error = std::format("{}: 보물 방에는 'P' 받침대가 최소 1개 필요하다", name);
        return false;
    }
    if (parsed.type == RoomType::Boss && parsed.bossSpawns.empty()) {
        error = std::format("{}: 보스 방에는 'B' 스폰 지점이 최소 1개 필요하다", name);
        return false;
    }
    if (parsed.type == RoomType::Shop && parsed.npcSpawns.size() != 1) {
        error = std::format("{}: 상점 방에는 'N' 상인 자리가 정확히 1개 있어야 한다 (현재 {}개)", name,
                            parsed.npcSpawns.size());
        return false;
    }
    if (parsed.type == RoomType::Shop && (parsed.shopShelves.empty() || parsed.shopShelves.size() > kMaxShopShelves)) {
        error = std::format("{}: 상점 방에는 '$' 진열대가 1~{}개 있어야 한다 (현재 {}개)", name, kMaxShopShelves,
                            parsed.shopShelves.size());
        return false;
    }

    out = std::move(parsed);
    return true;
}

// 템플릿을 방에 복사하고, 이웃이 있는 방향의 외벽 중앙 2타일을 문 타일로 바꾼다
void ApplyTemplateAndDoors(DungeonRoom& room, const RoomTemplate& tpl) {
    room.templateName = tpl.name;
    room.width = tpl.width;
    room.height = tpl.height;
    room.tiles = tpl.tiles;
    room.hasPlayerSpawn = tpl.hasPlayerSpawn;
    room.playerSpawnX = tpl.playerSpawnX;
    room.playerSpawnY = tpl.playerSpawnY;
    room.enemySpawns = tpl.enemySpawns;
    room.bossSpawns = tpl.bossSpawns;
    room.pedestals = tpl.pedestals;
    room.spikes = tpl.spikes;
    room.npcSpawns = tpl.npcSpawns;
    room.shopShelves = tpl.shopShelves;

    auto openDoor = [&](int tx, int ty) {
        room.tiles[static_cast<size_t>(ty * room.width + tx)] = TileKind::Door;
    };
    const int dx0 = room.DoorX0();
    const int dx1 = room.DoorX1();
    const int dy0 = room.DoorY0();
    const int dy1 = room.DoorY1();
    if (room.HasDoor(Direction::North)) {
        openDoor(dx0, 0);
        openDoor(dx1, 0);
    }
    if (room.HasDoor(Direction::South)) {
        openDoor(dx0, room.height - 1);
        openDoor(dx1, room.height - 1);
    }
    if (room.HasDoor(Direction::West)) {
        openDoor(0, dy0);
        openDoor(0, dy1);
    }
    if (room.HasDoor(Direction::East)) {
        openDoor(room.width - 1, dy0);
        openDoor(room.width - 1, dy1);
    }
}

int FindRoomAt(const std::vector<DungeonRoom>& rooms, int gx, int gy) {
    for (const DungeonRoom& r : rooms) {
        if (r.gx == gx && r.gy == gy) {
            return r.index;
        }
    }
    return -1;
}

int CountAdjacentOccupied(const std::vector<DungeonRoom>& rooms, int gx, int gy) {
    int count = 0;
    for (int d = 0; d < 4; ++d) {
        auto [dx, dy] = DirectionDelta(static_cast<Direction>(d));
        if (FindRoomAt(rooms, gx + dx, gy + dy) >= 0) {
            count++;
        }
    }
    return count;
}

int DegreeOf(const DungeonRoom& room) {
    int deg = 0;
    for (int n : room.neighbors) {
        if (n >= 0) {
            deg++;
        }
    }
    return deg;
}

void UpdateBounds(DungeonFloor& floor) {
    if (floor.rooms.empty()) {
        floor.minGx = floor.maxGx = floor.minGy = floor.maxGy = 0;
        return;
    }
    floor.minGx = floor.maxGx = floor.rooms[0].gx;
    floor.minGy = floor.maxGy = floor.rooms[0].gy;
    for (const DungeonRoom& r : floor.rooms) {
        floor.minGx = std::min(floor.minGx, r.gx);
        floor.maxGx = std::max(floor.maxGx, r.gx);
        floor.minGy = std::min(floor.minGy, r.gy);
        floor.maxGy = std::max(floor.maxGy, r.gy);
    }
}

// 시작 방에서 인접 방을 따라 너비 우선으로 깊이(방 개수 거리)를 채운다. 닿지 않는 방은 -1로 남는다
void ComputeDepths(std::vector<DungeonRoom>& rooms, int startIndex) {
    for (DungeonRoom& r : rooms) {
        r.depth = -1;
    }
    std::queue<int> q;
    rooms[static_cast<size_t>(startIndex)].depth = 0;
    q.push(startIndex);
    while (!q.empty()) {
        int cur = q.front();
        q.pop();
        int curDepth = rooms[static_cast<size_t>(cur)].depth;
        for (int next : rooms[static_cast<size_t>(cur)].neighbors) {
            if (next >= 0 && rooms[static_cast<size_t>(next)].depth < 0) {
                rooms[static_cast<size_t>(next)].depth = curDepth + 1;
                q.push(next);
            }
        }
    }
}

// 층 번호에 허용된 템플릿(floorMask) 중 시드와 방 번호로 하나를 결정적으로 고른다.
// 허용 템플릿이 없으면 유형 전체에서 고른다
const RoomTemplate& PickTemplate(const RoomTemplateSet& templates, RoomType type, uint64_t seed, int roomIndex,
                                 int floorNumber = 1) {
    const std::vector<RoomTemplate>& list = templates.Templates(type);
    const int floorBit = 1 << (std::clamp(floorNumber, 1, 3) - 1);
    std::vector<const RoomTemplate*> filtered;
    filtered.reserve(list.size());
    for (const RoomTemplate& tpl : list) {
        if (tpl.floorMask == 0 || (tpl.floorMask & floorBit) != 0) {
            filtered.push_back(&tpl);
        }
    }
    DeterministicRng rng(seed ^ (static_cast<uint64_t>(roomIndex + 1) * 0x9E3779B97F4A7C15ULL));
    if (!filtered.empty()) {
        return *filtered[rng.NextIndex(filtered.size())];
    }
    size_t idx = rng.NextIndex(list.size());
    return list[idx];
}

}  // namespace

Direction Opposite(Direction dir) {
    switch (dir) {
        case Direction::North:
            return Direction::South;
        case Direction::South:
            return Direction::North;
        case Direction::West:
            return Direction::East;
        case Direction::East:
            return Direction::West;
    }
    return Direction::North;
}

std::pair<int, int> DirectionDelta(Direction dir) {
    switch (dir) {
        case Direction::North:
            return {0, -1};
        case Direction::South:
            return {0, 1};
        case Direction::West:
            return {-1, 0};
        case Direction::East:
            return {1, 0};
    }
    return {0, 0};
}

std::string_view RoomTypeName(RoomType type) {
    switch (type) {
        case RoomType::Start:
            return "START";
        case RoomType::Combat:
            return "COMBAT";
        case RoomType::Treasure:
            return "TREAS";
        case RoomType::Boss:
            return "BOSS";
        case RoomType::Shop:
            return "SHOP";
    }
    return "-";
}

RoomTemplateSet RoomTemplateSet::CreateDefault() {
    static constexpr const char* kDefaultStart =
        "####################\n"
        "#..................#\n"
        "#...O..........O...#\n"
        "#..................#\n"
        "#..................#\n"
        "#.........@........#\n"
        "#..................#\n"
        "#...O..........O...#\n"
        "#..................#\n"
        "####################\n";

    static constexpr const char* kDefaultCombat =
        "####################\n"
        "#..................#\n"
        "#....O........O....#\n"
        "#........^^........#\n"
        "#......E....E......#\n"
        "#..................#\n"
        "#........^^........#\n"
        "#....O........O....#\n"
        "#..................#\n"
        "####################\n";

    static constexpr const char* kDefaultTreasure =
        "####################\n"
        "#..................#\n"
        "#.....O......O.....#\n"
        "#..................#\n"
        "#.......P..P.......#\n"
        "#..................#\n"
        "#..................#\n"
        "#.....O......O.....#\n"
        "#..................#\n"
        "####################\n";

    static constexpr const char* kDefaultBoss =
        "####################\n"
        "#..................#\n"
        "#..O............O..#\n"
        "#.........B........#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..O............O..#\n"
        "#..................#\n"
        "####################\n";

    static constexpr const char* kDefaultShop =
        "####################\n"
        "#..................#\n"
        "#.....O......O.....#\n"
        "#.........N........#\n"
        "#..................#\n"
        "#......$..$..$.....#\n"
        "#..................#\n"
        "#.....O......O.....#\n"
        "#..................#\n"
        "####################\n";

    const RoomTemplateUnit units[] = {
        {"start_default.txt", kDefaultStart},
        {"combat_default.txt", kDefaultCombat},
        {"treasure_default.txt", kDefaultTreasure},
        {"boss_default.txt", kDefaultBoss},
        {"shop_default.txt", kDefaultShop},
    };
    RoomTemplateSet set;
    std::string ignored;
    set.LoadUnits(units, ignored);
    return set;
}

bool RoomTemplateSet::LoadDirectory(const std::filesystem::path& dir, std::string& error) {
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec) || !std::filesystem::is_directory(dir, ec)) {
        error = "방 템플릿 디렉터리를 열 수 없다: " + dir.string();
        return false;
    }

    // 순회·파일 검사 오류를 예외 대신 error_code 로 받는다
    std::vector<std::filesystem::path> paths;
    std::filesystem::directory_iterator it(dir, ec);
    for (; !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
        std::error_code fileEc;
        if (it->is_regular_file(fileEc) && it->path().extension() == ".txt") {
            paths.push_back(it->path());
        }
    }
    if (ec) {
        error = "방 템플릿 디렉터리 순회 실패: " + dir.string();
        return false;
    }
    std::sort(paths.begin(), paths.end(), [](const std::filesystem::path& a, const std::filesystem::path& b) {
        return a.filename().string() < b.filename().string();
    });
    if (paths.empty()) {
        error = "방 템플릿 파일이 없다: " + dir.string();
        return false;
    }

    std::vector<std::string> names;
    std::vector<std::string> contents;
    names.reserve(paths.size());
    contents.reserve(paths.size());
    for (const std::filesystem::path& path : paths) {
        std::ifstream in(path, std::ios::binary);
        if (!in) {
            error = "방 템플릿 파일을 열 수 없다: " + path.string();
            return false;
        }
        std::ostringstream ss;
        ss << in.rdbuf();
        names.push_back(path.filename().string());
        contents.push_back(ss.str());
    }

    std::vector<RoomTemplateUnit> units;
    units.reserve(paths.size());
    for (size_t i = 0; i < paths.size(); ++i) {
        units.push_back({names[i], contents[i]});
    }
    return LoadUnits(units, error);
}

bool RoomTemplateSet::LoadUnits(std::span<const RoomTemplateUnit> units, std::string& error) {
    if (units.empty()) {
        error = "방 템플릿이 비어 있다";
        return false;
    }

    std::array<std::vector<RoomTemplate>, kRoomTypeCount> nextByType;
    std::vector<std::string> seenNames;
    seenNames.reserve(units.size());

    for (const RoomTemplateUnit& unit : units) {
        RoomTemplate parsed;
        if (!ParseRoomTemplate(unit.name, unit.text, parsed, error)) {
            return false;
        }
        if (std::find(seenNames.begin(), seenNames.end(), parsed.name) != seenNames.end()) {
            error = std::format("{}: 중복된 방 템플릿 이름", parsed.name);
            return false;
        }
        seenNames.push_back(parsed.name);
        nextByType[static_cast<size_t>(parsed.type)].push_back(std::move(parsed));
    }

    // 상점 템플릿은 없어도 된다. 그러면 층에 상점을 두지 않는다
    constexpr std::array<std::pair<RoomType, const char*>, 4> kRequired = {{
        {RoomType::Start, "start"},
        {RoomType::Combat, "combat"},
        {RoomType::Treasure, "treasure"},
        {RoomType::Boss, "boss"},
    }};
    for (const auto& [type, prefix] : kRequired) {
        if (nextByType[static_cast<size_t>(type)].empty()) {
            error = std::format("{} 유형의 방 템플릿이 최소 1개 필요하다", prefix);
            return false;
        }
    }

    for (auto& list : nextByType) {
        std::sort(list.begin(), list.end(),
                  [](const RoomTemplate& a, const RoomTemplate& b) { return a.name < b.name; });
    }
    byType_ = std::move(nextByType);
    return true;
}

const std::vector<RoomTemplate>& RoomTemplateSet::Templates(RoomType type) const {
    return byType_[static_cast<size_t>(type)];
}

const RoomTemplate* RoomTemplateSet::FindByName(std::string_view name) const {
    for (const auto& list : byType_) {
        for (const RoomTemplate& tpl : list) {
            if (tpl.name == name) {
                return &tpl;
            }
        }
    }
    return nullptr;
}

size_t RoomTemplateSet::TotalCount() const {
    size_t count = 0;
    for (const auto& list : byType_) {
        count += list.size();
    }
    return count;
}

TileKind DungeonRoom::TileAt(int tx, int ty) const {
    if (tx < 0 || ty < 0 || tx >= width || ty >= height || tiles.empty()) {
        return TileKind::Wall;
    }
    return tiles[static_cast<size_t>(ty * width + tx)];
}

bool DungeonRoom::IsWall(int tx, int ty) const {
    TileKind tile = TileAt(tx, ty);
    return tile == TileKind::Wall || tile == TileKind::Pillar || IsBreakableTile(tile);
}

// 격자 위에 방을 하나씩 붙여 트리를 만든다. 후보 탐색은 좁은 범위(단일 인접)에서 시작해 막히면 범위를 넓히고,
// 시작 방 외 막다른 방이 2개 미만이면 분기를 우선해 보물 방과 보스 방 자리를 보장한다.
// 같은 시드와 템플릿 집합이면 항상 같은 층이 나온다
DungeonFloor GenerateDungeonFloor(uint64_t seed, const RoomTemplateSet& templates, int floorNumber) {
    floorNumber = std::clamp(floorNumber, 1, 3);
    DeterministicRng rng(seed);
    const int baseRooms = floorNumber == 1 ? 7 : (floorNumber == 2 ? 8 : 9);
    const int targetCount = baseRooms + static_cast<int>(rng.NextIndex(3));  // 1층 7~9, 2층 8~10, 3층 9~11

    DungeonFloor floor;
    floor.seed = seed;
    floor.floorNumber = floorNumber;
    floor.theme = floorNumber == 1 ? FloorTheme::Crypt
                                   : (floorNumber == 2 ? FloorTheme::Cavern : FloorTheme::Sanctum);
    floor.rooms.reserve(static_cast<size_t>(targetCount) + 1);

    DungeonRoom start;
    start.index = 0;
    start.gx = 0;
    start.gy = 0;
    start.depth = 0;
    start.type = RoomType::Start;
    start.visited = true;
    start.discovered = true;
    start.cleared = true;
    floor.rooms.push_back(std::move(start));

    struct Candidate {
        int parent;
        Direction dir;
        int nx;
        int ny;
        bool createsNewBranch;
    };

    auto collectCandidates = [&](int maxWidth, int maxHeight, bool requireSingleNeighbor) {
        int curMinX = floor.rooms[0].gx;
        int curMaxX = floor.rooms[0].gx;
        int curMinY = floor.rooms[0].gy;
        int curMaxY = floor.rooms[0].gy;
        for (const DungeonRoom& r : floor.rooms) {
            curMinX = std::min(curMinX, r.gx);
            curMaxX = std::max(curMaxX, r.gx);
            curMinY = std::min(curMinY, r.gy);
            curMaxY = std::max(curMaxY, r.gy);
        }

        std::vector<Candidate> list;
        for (const DungeonRoom& parent : floor.rooms) {
            const int parentDeg = DegreeOf(parent);
            for (int d = 0; d < 4; ++d) {
                Direction dir = static_cast<Direction>(d);
                if (parent.neighbors[static_cast<size_t>(d)] >= 0) {
                    continue;
                }
                auto [dx, dy] = DirectionDelta(dir);
                int nx = parent.gx + dx;
                int ny = parent.gy + dy;
                if (FindRoomAt(floor.rooms, nx, ny) >= 0) {
                    continue;
                }
                int nextW = std::max(curMaxX, nx) - std::min(curMinX, nx) + 1;
                int nextH = std::max(curMaxY, ny) - std::min(curMinY, ny) + 1;
                if (nextW > maxWidth || nextH > maxHeight) {
                    continue;
                }
                if (requireSingleNeighbor && CountAdjacentOccupied(floor.rooms, nx, ny) != 1) {
                    continue;
                }
                // 시작 방이 아니면서 이미 연결이 1개 이상인 방(기존 가지의 끝이 아님) 또는 시작 방에서 새 가지가 뻗는다
                bool createsBranch = (parent.index == 0 && parentDeg >= 1) || (parent.index != 0 && parentDeg >= 2);
                list.push_back({parent.index, dir, nx, ny, createsBranch});
            }
        }
        return list;
    };

    auto countNonStartLeaves = [&]() {
        int leaves = 0;
        for (const DungeonRoom& r : floor.rooms) {
            if (r.index != 0 && DegreeOf(r) == 1) {
                leaves++;
            }
        }
        return leaves;
    };

    auto addRoomFrom = [&](const Candidate& c) {
        int newIdx = static_cast<int>(floor.rooms.size());
        DungeonRoom child;
        child.index = newIdx;
        child.gx = c.nx;
        child.gy = c.ny;
        child.cleared = true;
        child.neighbors[static_cast<size_t>(Opposite(c.dir))] = c.parent;
        floor.rooms[static_cast<size_t>(c.parent)].neighbors[static_cast<size_t>(c.dir)] = newIdx;
        floor.rooms.push_back(std::move(child));
    };

    while (static_cast<int>(floor.rooms.size()) < targetCount) {
        std::vector<Candidate> candidates = collectCandidates(9, 4, true);
        if (candidates.empty()) {
            candidates = collectCandidates(11, 5, true);
        }
        if (candidates.empty()) {
            candidates = collectCandidates(15, 9, false);
        }
        if (candidates.empty()) {
            break;
        }

        // 막다른 방(리프)이 2개 이상 되도록, 끝부분에서 분기가 부족하면 분기 후보를 우선한다
        if (static_cast<int>(floor.rooms.size()) >= targetCount - 2 && countNonStartLeaves() < 2) {
            std::vector<Candidate> branchCandidates;
            for (const Candidate& c : candidates) {
                if (c.createsNewBranch) {
                    branchCandidates.push_back(c);
                }
            }
            if (!branchCandidates.empty()) {
                candidates = std::move(branchCandidates);
            }
        }

        const Candidate chosen = candidates[rng.NextIndex(candidates.size())];
        addRoomFrom(chosen);
    }

    // 안전장치: 어떤 시드에서도 시작 방 외 막다른 방이 최소 2개(보물 방 + 보스 방)가 되게 보장한다
    if (countNonStartLeaves() < 2) {
        std::vector<Candidate> fallback = collectCandidates(15, 9, true);
        if (fallback.empty()) {
            fallback = collectCandidates(15, 9, false);
        }
        std::vector<Candidate> branchFallback;
        for (const Candidate& c : fallback) {
            if (c.createsNewBranch) {
                branchFallback.push_back(c);
            }
        }
        const std::vector<Candidate>& pool = branchFallback.empty() ? fallback : branchFallback;
        if (!pool.empty()) {
            addRoomFrom(pool[rng.NextIndex(pool.size())]);
        }
    }

    ComputeDepths(floor.rooms, 0);
    UpdateBounds(floor);

    // 분기를 붙일 자리가 없어 막다른 방이 모자라면 시작 방(과 exclude)을 뺀 방 가운데 가장 깊은 방들로 넓혀 고른다
    auto deepestRooms = [&](int exclude) {
        std::vector<int> out;
        int bestDepth = -1;
        for (const DungeonRoom& r : floor.rooms) {
            if (r.index == 0 || r.index == exclude) {
                continue;
            }
            if (r.depth > bestDepth) {
                bestDepth = r.depth;
                out.clear();
                out.push_back(r.index);
            } else if (r.depth == bestDepth) {
                out.push_back(r.index);
            }
        }
        return out;
    };

    // 가장 먼 막다른 방 -> 보스 방
    int maxDepth = -1;
    std::vector<int> bossCandidates;
    for (const DungeonRoom& r : floor.rooms) {
        if (r.index == 0 || DegreeOf(r) != 1) {
            continue;
        }
        if (r.depth > maxDepth) {
            maxDepth = r.depth;
            bossCandidates.clear();
            bossCandidates.push_back(r.index);
        } else if (r.depth == maxDepth) {
            bossCandidates.push_back(r.index);
        }
    }
    if (bossCandidates.empty()) {
        bossCandidates = deepestRooms(-1);
    }
    floor.bossRoom = bossCandidates.empty() ? -1 : bossCandidates[rng.NextIndex(bossCandidates.size())];

    // 보스 방과 시작 방을 제외한 막다른 방 -> 보물 방
    std::vector<int> deepLeaves;
    std::vector<int> allLeaves;
    for (const DungeonRoom& r : floor.rooms) {
        if (r.index == 0 || r.index == floor.bossRoom || DegreeOf(r) != 1) {
            continue;
        }
        allLeaves.push_back(r.index);
        if (r.depth >= 2) {
            deepLeaves.push_back(r.index);
        }
    }
    std::vector<int> treasurePool = deepLeaves.empty() ? allLeaves : deepLeaves;
    if (treasurePool.empty()) {
        treasurePool = deepestRooms(floor.bossRoom);
    }
    floor.treasureRoom = treasurePool.empty() ? -1 : treasurePool[rng.NextIndex(treasurePool.size())];

    floor.startRoom = 0;
    for (DungeonRoom& r : floor.rooms) {
        if (r.index == floor.startRoom) {
            r.type = RoomType::Start;
            r.cleared = true;
        } else if (r.index == floor.bossRoom) {
            r.type = RoomType::Boss;
            r.cleared = false;
        } else if (r.index == floor.treasureRoom) {
            r.type = RoomType::Treasure;
            r.cleared = true;
        } else {
            r.type = RoomType::Combat;
            r.cleared = false;
        }
        r.doorsLocked = false;
        const RoomTemplate& tpl = PickTemplate(templates, r.type, seed, r.index, floorNumber);
        ApplyTemplateAndDoors(r, tpl);
    }

    // 시작 방과 그 이웃은 미니맵에 처음부터 드러난다
    for (int neighbor : floor.rooms[0].neighbors) {
        if (neighbor >= 0) {
            floor.rooms[static_cast<size_t>(neighbor)].discovered = true;
        }
    }

    // 전투 방 중 가장 깊은 방(동률 시 보스 방 인접 우선) 1곳을 보상 전투 방으로 지정한다
    int bestRewardIdx = -1;
    int bestRewardDepth = -1;
    bool bestAdjBoss = false;
    for (const DungeonRoom& r : floor.rooms) {
        if (r.type != RoomType::Combat) {
            continue;
        }
        bool adjBoss = false;
        for (int nb : r.neighbors) {
            if (nb == floor.bossRoom) {
                adjBoss = true;
                break;
            }
        }
        if (bestRewardIdx < 0 || r.depth > bestRewardDepth ||
            (r.depth == bestRewardDepth && adjBoss && !bestAdjBoss) ||
            (r.depth == bestRewardDepth && adjBoss == bestAdjBoss && r.index > bestRewardIdx)) {
            bestRewardIdx = r.index;
            bestRewardDepth = r.depth;
            bestAdjBoss = adjBoss;
        }
    }
    if (bestRewardIdx >= 0) {
        floor.rewardCombatRoom = bestRewardIdx;
        floor.rooms[static_cast<size_t>(bestRewardIdx)].rewardCombat = true;
    }

    // 보상 방이 아닌 전투 방 하나를 상점 방으로 바꾼다. 들르기 전에 골드를 모을 수 있게 깊이 2 이상을 먼저 고른다.
    // 보스·보물·보상 방을 다 정한 뒤 같은 난수열의 다음 값을 쓰므로 그 결과는 상점 유무와 상관없이 같다
    if (!templates.Templates(RoomType::Shop).empty()) {
        std::vector<int> deepCombat;
        std::vector<int> anyCombat;
        for (const DungeonRoom& r : floor.rooms) {
            if (r.type != RoomType::Combat || r.rewardCombat) {
                continue;
            }
            anyCombat.push_back(r.index);
            if (r.depth >= 2) {
                deepCombat.push_back(r.index);
            }
        }
        const std::vector<int>& shopPool = deepCombat.empty() ? anyCombat : deepCombat;
        if (!shopPool.empty()) {
            floor.shopRoom = shopPool[rng.NextIndex(shopPool.size())];
            DungeonRoom& shop = floor.rooms[static_cast<size_t>(floor.shopRoom)];
            shop.type = RoomType::Shop;
            shop.cleared = true;
            ApplyTemplateAndDoors(shop, PickTemplate(templates, RoomType::Shop, seed, shop.index, floorNumber));
        }
    }

    return floor;
}

// 핫 리로드 뒤 기존 방 배치를 유지한 채 템플릿 타일만 다시 입힌다. 같은 이름의 템플릿이 아직 있으면 그대로
// 쓰고, 없어졌거나 유형이 바뀌었으면 시드 기반으로 다시 고른다. 상점 템플릿이 모두 사라졌으면 상점 방에는
// 표시 없는 시작 방 템플릿을 입힌다(상인·진열대가 없는 빈 방이 된다)
void ApplyTemplatesToFloor(DungeonFloor& floor, const RoomTemplateSet& templates) {
    for (DungeonRoom& r : floor.rooms) {
        const RoomTemplate* match = templates.FindByName(r.templateName);
        if (match && match->type == r.type) {
            ApplyTemplateAndDoors(r, *match);
        } else {
            const RoomType tplType =
                (r.type == RoomType::Shop && templates.Templates(RoomType::Shop).empty()) ? RoomType::Start : r.type;
            const RoomTemplate& picked = PickTemplate(templates, tplType, floor.seed, r.index, floor.floorNumber);
            ApplyTemplateAndDoors(r, picked);
        }
    }
}

}  // namespace game
