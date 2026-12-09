// LoomZero 기믹 테스트: 방 데이터(방 텍스트·LDtk)의 기믹, 움직이는 발판의 오가기·태우기·올라서기·내려가기·벽 밀림, 다시 시작과 문 전환의 기믹 수명

#include "LoomZeroTestSupport.h"

using namespace loomzero_test;

namespace {

// 지도 뒤에 연결 줄(gimmick 등)을 붙인 방 텍스트
std::string RoomWith(std::string_view map, std::string_view links) { return std::string(map) + "\n" + std::string(links); }

// 지금 방 기믹 테이블의 index 칸. 살아 있지 않으면 nullptr
const loomzero::Gimmick* GimmickAt(const loomzero::World& world, size_t index) {
    return world.Gimmicks().IsLive(index) ? &world.Gimmicks()[index] : nullptr;
}

// 지금 방의 살아 있는 기믹을 테이블 순서로 옮겨 담는다
std::vector<loomzero::Gimmick> GimmickList(const loomzero::World& world) {
    std::vector<loomzero::Gimmick> out;
    for (const loomzero::Gimmick& g : world.Gimmicks()) {
        out.push_back(g);
    }
    return out;
}

size_t LiveGimmicks(const loomzero::World& world) {
    size_t n = 0;
    for (const loomzero::Gimmick& g : world.Gimmicks()) {
        (void)g;
        ++n;
    }
    return n;
}

// 발이 기믹 g 의 윗면 바로 위 lift 픽셀에 오고 몸통 가운데 x 가 기믹 가운데인 자리로 플레이어를 옮긴다
void PlaceAbove(loomzero::World& world, const loomzero::Gimmick& g, float lift) {
    const loomzero::Body& b = world.PlayerState().body;
    world.TeleportPlayer(g.x, Top(g) - lift - b.h * 0.5f);
}

// 내려선 틱에는 플레이어 스크립트가 아직 공중 상태라 몇 틱 서서 땅 상태로 넘긴다(누른 점프가 공중 상태에 들어가지 않게)
void Settle(loomzero::World& world) {
    for (int t = 0; t < 3; ++t) {
        world.Step(Hold(0));
    }
}

// 플레이어가 기믹 index 윗면에 서 있는지(땅에 있고, 선 기믹이 index 이고, 발이 윗면에 있다)
bool StandsOn(const loomzero::World& world, size_t index) {
    const loomzero::Player& p = world.PlayerState();
    const loomzero::Gimmick* g = GimmickAt(world, index);
    return g != nullptr && p.body.grounded && p.gimmick == static_cast<int>(index) && std::fabs(Bottom(p.body) - Top(*g)) < kEps;
}

// 공중의 가로 발판(3~5칸 → 12~14칸, 5번째 줄)과 그 아래 평지. 오른쪽 아래에 구덩이 하나
constexpr std::string_view kHorizontalMap =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.P................#\n"
    "#################.##\n";
constexpr std::string_view kHorizontalLinks = "gimmick = MovingPlatform 3 5 3 1 12 5\n";

// 바닥에 놓인 세로 발판(8~10칸, 8번째 줄 → 4번째 줄)
constexpr std::string_view kVerticalLinks = "gimmick = MovingPlatform 8 8 3 1 8 4\n";

// --- 방 데이터 ---

// 방 텍스트와 LDtk 레벨에 같은 기믹을 적으면 같은 방이 되고, 기믹은 처음 자리 왼쪽 위 칸의 읽기 순서로 놓인다. 경로 끝을 적지 않았거나
// LDtk To 필드가 null 이거나 없으면 경로 끝이 처음 자리다
bool RunGimmickParseTest(std::string& reason) {
    const std::string text = RoomWith(kFlatRoom, "gimmick = MovingPlatform 10 6 3 1 14 6\ngimmick = MovingPlatform 2 3 2 1\n");
    std::vector<loomzero::Room> fromText;
    std::vector<loomzero::Room> fromLdtk;
    std::string err;
    if (!ParseTextRooms({{"G", text}}, fromText, err) ||
        !loomzero::AppendLdtkRooms("test.ldtk", LdtkProjectJson({LdtkLevelFromText("G", text)}), fromLdtk, err)) {
        reason = err;
        return false;
    }
    if (fromText != fromLdtk) {
        reason = "방 텍스트와 LDtk 레벨에서 읽은 기믹 방이 다르다";
        return false;
    }
    const std::vector<loomzero::GimmickSpot> expected = {{"MovingPlatform", 2, 3, 2, 1, 2, 3}, {"MovingPlatform", 10, 6, 3, 1, 14, 6}};
    if (fromText.front().gimmicks != expected) {
        reason = "기믹 목록이 읽기 순서의 처음 자리·경로 끝이 아니다";
        return false;
    }
    // To 필드가 아예 없는 엔티티
    LdtkLevel bare = LdtkLevelFromText("F", kFlatRoom);
    bare.entities.push_back({"MovingPlatform", 4 * kTileSize, 2 * kTileSize, 0.0f, 0.0f, 3 * kTileSize, kTileSize});
    std::vector<loomzero::Room> rooms;
    if (!loomzero::AppendLdtkRooms("test.ldtk", LdtkProjectJson({bare}), rooms, err)) {
        reason = err;
        return false;
    }
    const std::vector<loomzero::GimmickSpot> bareExpected = {{"MovingPlatform", 4, 2, 3, 1, 4, 2}};
    if (rooms.front().gimmicks != bareExpected) {
        reason = "To 필드가 없는 기믹의 경로 끝이 처음 자리가 아니다";
        return false;
    }
    return true;
}

// 잘못 적은 기믹(모르는 스크립트, 틀린 꼴, 크기 0, 방 밖, 경로 끝이 방 밖, 칸 격자에 어긋남, Point 가 아닌 To)은 자리를 밝힌 오류로 거부한다
bool RunGimmickParseErrorsTest(std::string& reason) {
    struct TextCase {
        const char* line;
        const char* expect;
    };
    // 지도 10줄과 빈 줄 뒤라 연결 줄은 12번째 줄이다
    const TextCase textCases[] = {
        {"gimmick = Ghost 2 3 2 1", "test: 12번째 줄: 모르는 기믹 'Ghost'"},
        {"gimmick = MovingPlatform 2 3 2", "test: 12번째 줄: gimmick 은"},
        {"gimmick = MovingPlatform 2 3 2 1 5", "test: 12번째 줄: gimmick 은"},
        {"gimmick = MovingPlatform 2 3 2 x", "test: 12번째 줄: gimmick 은"},
        {"gimmick = MovingPlatform 2 3 0 1", "test: 기믹 MovingPlatform (2, 3, 0, 1): 크기는 1칸 이상"},
        {"gimmick = MovingPlatform 18 3 3 1", "test: 기믹 MovingPlatform (18, 3, 3, 1) 가 방 밖"},
        {"gimmick = MovingPlatform 2 3 3 1 18 3", "test: 기믹 MovingPlatform (2, 3, 3, 1) 의 경로 끝 (18, 3) 사각형이 방 밖"},
        {"gimmick = MovingPlatform 2 3 3 1 2 -1", "test: 기믹 MovingPlatform (2, 3, 3, 1) 의 경로 끝 (2, -1) 사각형이 방 밖"},
    };
    for (const TextCase& test : textCases) {
        loomzero::Room room;
        std::string err;
        if (loomzero::ParseRoom("test", RoomWith(kFlatRoom, std::string(test.line) + "\n"), room, err) ||
            err.rfind(test.expect, 0) != 0) {
            reason = std::string(test.line) + ": 받아들였거나 오류가 다르다(" + err + ")";
            return false;
        }
    }
    const LdtkLevel flat = LdtkLevelFromText("F", kFlatRoom);
    auto with = [&flat](loomzero_test::LdtkEntity entity) {
        LdtkLevel level = flat;
        level.entities.push_back(std::move(entity));
        return LdtkProjectJson({level});
    };
    auto to = [](std::string value) { return "{\"__identifier\":\"To\",\"__type\":\"Point\",\"__value\":" + value + "}"; };
    struct LdtkCase {
        const char* what;
        std::string json;
        const char* expect;
    };
    const LdtkCase ldtkCases[] = {
        {"칸 격자에 어긋난 위치", with({"MovingPlatform", 2 * kTileSize + 4, 3 * kTileSize, 0.0f, 0.0f, 3 * kTileSize, kTileSize}),
         "test.ldtk: F: 엔티티 MovingPlatform (px 36, 48) 의 위치·크기가 칸 격자"},
        {"칸 격자에 어긋난 크기", with({"MovingPlatform", 2 * kTileSize, 3 * kTileSize, 0.0f, 0.0f, 3 * kTileSize + 2, kTileSize}),
         "test.ldtk: F: 엔티티 MovingPlatform (px 32, 48) 의 위치·크기가 칸 격자"},
        {"방 밖", with({"MovingPlatform", 18 * kTileSize, 3 * kTileSize, 0.0f, 0.0f, 3 * kTileSize, kTileSize}),
         "test.ldtk: F: 기믹 MovingPlatform (18, 3, 3, 1) 가 방 밖"},
        {"경로 끝이 방 밖", with({"MovingPlatform", 2 * kTileSize, 3 * kTileSize, 0.0f, 0.0f, 3 * kTileSize, kTileSize, to("{\"cx\":2,\"cy\":10}")}),
         "test.ldtk: F: 기믹 MovingPlatform (2, 3, 3, 1) 의 경로 끝 (2, 10) 사각형이 방 밖"},
        {"Point 가 아닌 To", with({"MovingPlatform", 2 * kTileSize, 3 * kTileSize, 0.0f, 0.0f, 3 * kTileSize, kTileSize, to("\"5,3\"")}),
         "test.ldtk: F: 엔티티 MovingPlatform (px 32, 48) 의 필드 To 는 Point"},
    };
    for (const LdtkCase& test : ldtkCases) {
        std::vector<loomzero::Room> rooms;
        std::string err;
        if (loomzero::AppendLdtkRooms("test.ldtk", test.json, rooms, err) || err.rfind(test.expect, 0) != 0 || !rooms.empty()) {
            reason = std::string(test.what) + ": 받아들였거나 오류가 다르다(" + err + ")";
            return false;
        }
    }
    return true;
}

// --- 움직이는 발판 ---

// 발판은 처음 자리에서 경로 끝까지 갔다가 처음 자리로 돌아온다. 경로 밖으로 넘어가지 않고 양 끝에 딱 멈추며(속도 0), 멈춘 틱의 기믹 자리가
// 방 데이터의 처음 자리·경로 끝 사각형 가운데다
bool RunPlatformRoundTripTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, RoomWith(kHorizontalMap, kHorizontalLinks), reason)) {
        return false;
    }
    const loomzero::GimmickSpot& spot = world.CurrentRoom().gimmicks.front();
    if (LiveGimmicks(world) != 1 || GimmickAt(world, 0) == nullptr || GimmickAt(world, 0)->x != spot.HomeX() ||
        GimmickAt(world, 0)->y != spot.HomeY()) {
        reason = "방에 들어온 틱에 기믹이 처음 자리에 하나 있지 않다";
        return false;
    }
    const float lo = std::min(spot.HomeX(), spot.TargetX());
    const float hi = std::max(spot.HomeX(), spot.TargetX());
    bool reachedTarget = false;
    bool backHome = false;
    for (int t = 0; t < kTickLimit && !backHome; ++t) {
        world.Step(Hold(0));
        const loomzero::Gimmick* g = GimmickAt(world, 0);
        if (g == nullptr) {
            reason = "기믹이 사라졌다";
            return false;
        }
        if (g->x < lo || g->x > hi || g->y != spot.HomeY()) {
            reason = "기믹이 경로 밖으로 나갔다(x " + std::to_string(g->x) + ")";
            return false;
        }
        if (!reachedTarget && g->x == spot.TargetX()) {
            reachedTarget = true;
            if (g->vx != 0.0f || g->vy != 0.0f || g->move.active) {
                reason = "경로 끝에 닿은 틱에 속도가 0 이 아니다";
                return false;
            }
        }
        if (reachedTarget && g->x == spot.HomeX()) {
            backHome = true;
            if (g->vx != 0.0f || g->vy != 0.0f || g->move.active) {
                reason = "처음 자리로 돌아온 틱에 속도가 0 이 아니다";
                return false;
            }
        }
    }
    if (!reachedTarget || !backHome) {
        reason = reachedTarget ? "경로 끝에서 처음 자리로 돌아오지 않았다" : "경로 끝에 딱 닿지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 발판 위에 내려앉은 플레이어는 발판이 오가는 동안 입력 없이 서 있고, 틱마다 발판이 옮겨진 만큼 옮겨진다. vertical 이면 세로 발판이다
bool RideTest(std::string_view links, bool vertical, std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, RoomWith(kHorizontalMap, links), reason)) {
        return false;
    }
    PlaceAbove(world, *GimmickAt(world, 0), 4.0f);
    if (!StepUntilGrounded(world, Hold(0)) || !StandsOn(world, 0)) {
        reason = "위에서 떨어진 플레이어가 발판 윗면에 내려앉지 않았다";
        return false;
    }
    const loomzero::GimmickSpot& spot = world.CurrentRoom().gimmicks.front();
    const float travel = vertical ? std::fabs(spot.TargetY() - spot.HomeY()) : std::fabs(spot.TargetX() - spot.HomeX());
    float moved = 0.0f;
    bool reachedTarget = false;
    bool backHome = false;
    for (int t = 0; t < kTickLimit && !backHome; ++t) {
        const loomzero::Body before = world.PlayerState().body;
        world.Step(Hold(0));
        const loomzero::Gimmick& g = *GimmickAt(world, 0);
        const loomzero::Body& b = world.PlayerState().body;
        if (!StandsOn(world, 0)) {
            reason = "발판이 움직이는 동안 플레이어가 윗면에서 떨어졌다(틱 " + std::to_string(t) + ")";
            return false;
        }
        if (std::fabs((b.x - before.x) - g.dx) > kEps || std::fabs((b.y - before.y) - g.dy) > kEps) {
            reason = "플레이어가 발판이 옮겨진 만큼 옮겨지지 않았다(틱 " + std::to_string(t) + ")";
            return false;
        }
        moved += std::fabs(vertical ? g.dy : g.dx);
        reachedTarget = reachedTarget || (g.x == spot.TargetX() && g.y == spot.TargetY());
        backHome = reachedTarget && g.x == spot.HomeX() && g.y == spot.HomeY();
    }
    if (!backHome || std::fabs(moved - 2.0f * travel) > kEps) {
        reason = "발판이 한 번 오가는 동안 플레이어를 태우지 못했다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunPlatformRideHorizontalTest(std::string& reason) { return RideTest(kHorizontalLinks, false, reason); }
bool RunPlatformRideVerticalTest(std::string& reason) { return RideTest(kVerticalLinks, true, reason); }

// 끝까지 누른 점프가 닿는 높이 안에 놓은 멈춘 발판(경로 끝 없음, 8~10칸). 윗면 줄은 발 꼭대기(틱 적분 오차로 한 틱 이동만큼 낮춰 잡는다)보다
// 아래인 가장 높은 줄이다
std::string StaticPlatformRoom(int& row) {
    row = static_cast<int>(std::floor((kFloorTop - FullJumpRise() + PerTick(kTuning.jumpSpeed)) / static_cast<float>(kTileSize))) + 1;
    return RoomWith(kHorizontalMap, "gimmick = MovingPlatform 8 " + std::to_string(row) + " 3 1\n");
}

// 발판 아래 바닥에서 뛰면 발판을 아래에서 지나 올라가고, 내려오며 윗면에 선다
bool RunPlatformJumpThroughTest(std::string& reason) {
    int row = 0;
    loomzero::World world;
    if (!MakeWorld(world, StaticPlatformRoom(row), reason)) {
        return false;
    }
    const loomzero::Gimmick& g = *GimmickAt(world, 0);
    world.TeleportPlayer(g.x, kFloorTop - world.PlayerState().body.h * 0.5f);
    if (!StepUntilGrounded(world, Hold(0)) || world.PlayerState().gimmick != -1 || Bottom(world.PlayerState().body) <= Top(g) + kEps ||
        row >= 9) {
        reason = "검사 배치가 틀렸다: 발판 아래 바닥에 서지 않았다";
        return false;
    }
    Settle(world);
    world.Step(PressJump());
    bool above = false;
    for (int t = 0; t < kTickLimit; ++t) {
        world.Step(Hold(0, true));
        const loomzero::Body& b = world.PlayerState().body;
        above = above || Bottom(b) < Top(g);
        if (b.grounded) {
            break;
        }
    }
    if (!above || !StandsOn(world, 0)) {
        reason = "발판을 아래에서 지나 윗면에 서지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 발판 위에서 아래를 누른 채 뛰면 발판 아래로 떨어져 바닥에 선다
bool RunPlatformDropThroughTest(std::string& reason) {
    int row = 0;
    loomzero::World world;
    if (!MakeWorld(world, StaticPlatformRoom(row), reason)) {
        return false;
    }
    const loomzero::Gimmick& g = *GimmickAt(world, 0);
    PlaceAbove(world, g, 2.0f);
    if (!StepUntilGrounded(world, Hold(0)) || !StandsOn(world, 0)) {
        reason = "검사 배치가 틀렸다: 발판 위에 서지 않았다";
        return false;
    }
    Settle(world);
    if (!StandsOn(world, 0)) {
        reason = "멈춘 발판 위에 서 있는 동안 빠졌다";
        return false;
    }
    loomzero::Input drop = PressJump();
    drop.downHeld = true;
    world.Step(drop);
    const loomzero::Body& b = world.PlayerState().body;
    if (b.grounded || world.PlayerState().gimmick != -1 || Bottom(b) <= Top(g) || b.vy < 0.0f) {
        reason = "아래를 누른 점프에 발판 아래로 내려가지 않았다(뛰었거나 그대로 서 있다)";
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || world.PlayerState().gimmick != -1 || std::fabs(Bottom(b) - kFloorTop) > kEps) {
        reason = "내려간 플레이어가 바닥에 서지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 발판이 태운 플레이어를 벽 쪽으로 옮기면 벽에 막혀 밀려나고(벽을 파고들지 않는다), 발판이 빠져나가면 떨어져 바닥에 선다.
// 벽은 10번째 열 1~5번째 줄이고 아랫면이 발판 윗면 높이라 발판은 그 밑을 지난다
bool RunPlatformWallPushTest(std::string& reason) {
    const std::string map =
        "####################\n"
        "#.........#........#\n"
        "#.........#........#\n"
        "#.........#........#\n"
        "#.........#........#\n"
        "#.........#........#\n"
        "#..................#\n"
        "#..................#\n"
        "#.P................#\n"
        "####################\n";
    loomzero::World world;
    if (!MakeWorld(world, RoomWith(map, "gimmick = MovingPlatform 3 6 3 1 12 6\n"), reason)) {
        return false;
    }
    const float wallLeft = framework::TileOrigin(10, kTileSize);
    PlaceAbove(world, *GimmickAt(world, 0), 2.0f);
    if (!StepUntilGrounded(world, Hold(0)) || !StandsOn(world, 0)) {
        reason = "검사 배치가 틀렸다: 발판 위에 서지 않았다";
        return false;
    }
    bool pushed = false;
    bool fell = false;
    for (int t = 0; t < kTickLimit; ++t) {
        const float beforeX = world.PlayerState().body.x;
        world.Step(Hold(0));
        const loomzero::Body& b = world.PlayerState().body;
        const loomzero::Gimmick& g = *GimmickAt(world, 0);
        if (Right(b) > wallLeft + kEps && Top(b) < framework::TileOrigin(6, kTileSize)) {
            reason = "플레이어가 벽을 파고들었다";
            return false;
        }
        if (world.PlayerState().gimmick >= 0 && g.dx > 0.0f && std::fabs(Right(b) - wallLeft) < kEps && b.x == beforeX) {
            pushed = true;
        }
        if (pushed && !b.grounded && world.PlayerState().gimmick == -1) {
            fell = true;
        }
        if (fell && b.grounded) {
            break;
        }
    }
    const loomzero::Body& b = world.PlayerState().body;
    if (!pushed || !fell || !b.grounded || world.PlayerState().gimmick != -1 || std::fabs(Bottom(b) - kFloorTop) > kEps) {
        reason = pushed ? "벽에 밀린 플레이어가 발판에서 떨어져 바닥에 서지 않았다" : "발판이 옮기는 플레이어가 벽에 막히지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 쓰러졌다 다시 시작하면 발판이 처음 자리로 돌아가 새로 띄워진다(움직이던 이동이 남지 않는다)
bool RunPlatformRespawnTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, RoomWith(kHorizontalMap, kHorizontalLinks), reason)) {
        return false;
    }
    const loomzero::GimmickSpot& spot = world.CurrentRoom().gimmicks.front();
    for (int t = 0; t < kTickLimit && GimmickAt(world, 0)->x == spot.HomeX(); ++t) {
        world.Step(Hold(0));
    }
    // 바닥 줄의 구덩이(17칸)에 떨어뜨린다
    PlacePlayer(world, framework::TileOrigin(17, kTileSize) + 2.0f, kFloorTop);
    bool died = false;
    for (int t = 0; t < kTickLimit; ++t) {
        const bool deadBefore = world.PlayerState().deadTicks > 0;
        const float xBefore = GimmickAt(world, 0) != nullptr ? GimmickAt(world, 0)->x : spot.HomeX();
        world.Step(Hold(0));
        died = died || world.PlayerState().deadTicks > 0;
        if (deadBefore && world.PlayerState().deadTicks == 0) {
            if (xBefore == spot.HomeX()) {
                reason = "검사 배치가 틀렸다: 다시 시작 직전에 발판이 처음 자리에 있었다";
                return false;
            }
            const loomzero::Gimmick* g = GimmickAt(world, 0);
            if (LiveGimmicks(world) != 1 || g == nullptr || g->x != spot.HomeX() || g->y != spot.HomeY() || g->vx != 0.0f ||
                g->move.active) {
                reason = "다시 시작한 틱에 발판이 처음 자리에 멈춰 있지 않다";
                return false;
            }
            return NoRuntimeErrors(world.RuntimeErrors(), reason);
        }
    }
    reason = died ? "쓰러진 뒤 다시 시작하지 않았다" : "구덩이에 떨어져 쓰러지지 않았다";
    return false;
}

// 문 전환 스크롤이 시작되면 옛 방 기믹이 지워지고(마지막 모습은 Transition::prevGimmicks 에 남는다) 새 방 기믹이 처음 자리에 띄워진다.
// 전환 동안은 새 방 기믹이 움직이지 않고, 전환이 끝나면 움직인다
bool RunGimmickDoorTransitionTest(std::string& reason) {
    std::string a(kDoorRoomA);
    std::string b(kDoorRoomB);
    std::replace(a.begin(), a.end(), 'w', '.');
    std::replace(b.begin(), b.end(), 'w', '.');
    a += "gimmick = MovingPlatform 3 4 3 1 8 4\n";
    b += "gimmick = MovingPlatform 10 3 2 1 10 6\ngimmick = MovingPlatform 20 6 2 1\n";
    loomzero::World world;
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) ||
        !world.LoadRooms({{"A", a}, {"B", b}, {"C", std::string(kDoorRoomC)}}, err)) {
        reason = err;
        return false;
    }
    const loomzero::Room& roomA = *FindRoom(world, "A");
    const loomzero::Room& roomB = *FindRoom(world, "B");
    if (!StepUntilTransition(world, 1)) {
        reason = "문 전환이 시작되지 않았다";
        return false;
    }
    std::vector<loomzero::Gimmick> lastA;
    for (int t = 0; t < kTickLimit && Phase(world) != loomzero::TransitionPhase::Scrolling; ++t) {
        lastA = GimmickList(world);
        world.Step(Hold(1));
    }
    if (Phase(world) != loomzero::TransitionPhase::Scrolling || lastA.size() != roomA.gimmicks.size()) {
        reason = "스크롤 전까지 옛 방 기믹이 그대로 있지 않았다";
        return false;
    }
    const std::vector<loomzero::Gimmick>& prev = world.CurrentTransition().prevGimmicks;
    if (prev.size() != lastA.size() || prev.front().x != lastA.front().x || prev.front().y != lastA.front().y || prev.front().instance != -1) {
        reason = "옛 방 기믹의 마지막 모습이 전환에 남지 않았다";
        return false;
    }
    const std::vector<loomzero::Gimmick> spawned = GimmickList(world);
    if (spawned.size() != roomB.gimmicks.size() || world.PlayerState().gimmick != -1) {
        reason = "스크롤이 시작된 틱에 새 방 기믹만 남지 않았다";
        return false;
    }
    for (size_t i = 0; i < spawned.size(); ++i) {
        const loomzero::GimmickSpot& spot = roomB.gimmicks[i];
        if (spawned[i].x != spot.HomeX() || spawned[i].y != spot.HomeY() || spawned[i].spot != static_cast<int>(i) || spawned[i].instance < 0) {
            reason = "새 방 기믹 " + std::to_string(i) + " 이 처음 자리에 띄워지지 않았다";
            return false;
        }
    }
    for (int t = 0; t < kTickLimit && Phase(world) != loomzero::TransitionPhase::None; ++t) {
        world.Step(Hold(0));
        if (GimmickAt(world, 0) == nullptr || GimmickAt(world, 0)->x != spawned[0].x || GimmickAt(world, 0)->y != spawned[0].y) {
            reason = "전환 중에 새 방 기믹이 움직였다";
            return false;
        }
    }
    bool moved = false;
    for (int t = 0; t < kTickLimit && !moved; ++t) {
        world.Step(Hold(0));
        moved = GimmickAt(world, 0)->y != spawned[0].y;
    }
    if (!moved || world.CurrentRoom().name != "B") {
        reason = "전환이 끝난 뒤 새 방 기믹이 움직이지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

}  // namespace

void RunLoomZeroGimmickTests(int& passed, int& failed) {
    RunTest("LoomZero/gimmick_parse", RunGimmickParseTest, passed, failed);
    RunTest("LoomZero/gimmick_parse_errors", RunGimmickParseErrorsTest, passed, failed);
    RunTest("LoomZero/platform_round_trip", RunPlatformRoundTripTest, passed, failed);
    RunTest("LoomZero/platform_ride_horizontal", RunPlatformRideHorizontalTest, passed, failed);
    RunTest("LoomZero/platform_ride_vertical", RunPlatformRideVerticalTest, passed, failed);
    RunTest("LoomZero/platform_jump_through", RunPlatformJumpThroughTest, passed, failed);
    RunTest("LoomZero/platform_drop_through", RunPlatformDropThroughTest, passed, failed);
    RunTest("LoomZero/platform_wall_push", RunPlatformWallPushTest, passed, failed);
    RunTest("LoomZero/platform_respawn", RunPlatformRespawnTest, passed, failed);
    RunTest("LoomZero/gimmick_door_transition", RunGimmickDoorTransitionTest, passed, failed);
}
