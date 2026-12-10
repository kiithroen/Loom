// LoomZero 기믹 테스트: 방 데이터(방 텍스트·LDtk)의 기믹, 움직이는 발판의 오가기·태우기·올라서기·내려가기·벽 밀림, 무너지는 발판, 부서지는 벽(칸 덮어쓰기·막기·샷·베기),
// 다시 시작과 문 전환의 기믹 수명, 기믹 동사의 대상 검사, 플레이어가 놓이는 자리와 고체 기믹의 겹침 검사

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
    const std::string text =
        RoomWith(kFlatRoom, "gimmick = MovingPlatform 10 6 3 1 14 6\ngimmick = BreakableWall 16 7 1 2\ngimmick = MovingPlatform 2 3 2 1\n"
                            "gimmick = CrumblePlatform 5 4 2 1\n");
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
    const std::vector<loomzero::GimmickSpot> expected = {{"MovingPlatform", 2, 3, 2, 1, 2, 3},
                                                         {"CrumblePlatform", 5, 4, 2, 1, 5, 4},
                                                         {"MovingPlatform", 10, 6, 3, 1, 14, 6},
                                                         {"BreakableWall", 16, 7, 1, 2, 16, 7}};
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

// 잘못 적은 기믹(모르는 스크립트, 틀린 꼴, 크기 0, 방 밖, 경로 끝이 방 밖, 칸 격자에 어긋남, Point 가 아닌 To, 경로 끝을 받지 않는 종류의
// 경로 끝, 고체 기믹이 빈칸이 아닌 칸을 덮음)은 자리를 밝힌 오류로 거부한다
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
        {"gimmick = CrumblePlatform 2 3 2 1 4 3", "test: 12번째 줄: 기믹 CrumblePlatform 은 경로 끝을 받지 않는다"},
        {"gimmick = BreakableWall 2 3 1 2 4 3", "test: 12번째 줄: 기믹 BreakableWall 은 경로 끝을 받지 않는다"},
        {"gimmick = BreakableWall 3 8 1 2", "test: 기믹 BreakableWall (3, 8, 1, 2) 가 덮는 칸 (3, 9) 가 빈칸이 아니다"},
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
        {"경로 끝을 받지 않는 종류의 To",
         with({"CrumblePlatform", 2 * kTileSize, 3 * kTileSize, 0.0f, 0.0f, 2 * kTileSize, kTileSize, to("{\"cx\":4,\"cy\":3}")}),
         "test.ldtk: F: 엔티티 CrumblePlatform (px 32, 48) 는 필드 To 를 받지 않는다"},
        {"빈칸이 아닌 칸을 덮는 고체 기믹", with({"BreakableWall", 0, 3 * kTileSize, 0.0f, 0.0f, 2 * kTileSize, kTileSize}),
         "test.ldtk: F: 기믹 BreakableWall (0, 3, 2, 1) 가 덮는 칸 (0, 3) 가 빈칸이 아니다"},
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

// 가로 발판 위에 가만히 서 있는 동안 몸통 가운데와 발판 왼쪽 끝을 따로 화면 픽셀로 반올림한(ToScreen) 거리가 틱마다 같다(둘 중 하나가 떨리지
// 않는다). 소수 픽셀 자리에 내려앉았을 때와, 발판 위를 걷다가 소수 픽셀 자리에서 멈췄을 때 모두 본다
bool RunPlatformRidePixelLockTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, RoomWith(kHorizontalMap, kHorizontalLinks), reason)) {
        return false;
    }
    const loomzero::Body& b = world.PlayerState().body;
    PlaceAbove(world, *GimmickAt(world, 0), 4.0f);
    world.TeleportPlayer(b.x + 0.37f, b.y);
    if (!StepUntilGrounded(world, Hold(0)) || !StandsOn(world, 0)) {
        reason = "검사 배치가 틀렸다: 발판 윗면에 내려앉지 않았다";
        return false;
    }
    auto screenGap = [&]() { return framework::ToScreen(b.x, 0) - framework::ToScreen(Left(*GimmickAt(world, 0)), 0); };
    // ticks 틱 가만히 서 있는 동안 화면 거리가 처음과 같고, 그동안 발판이 가로로 움직였는지 본다
    auto holdsStill = [&](int ticks, const char* when) {
        const int gap = screenGap();
        float moved = 0.0f;
        for (int t = 0; t < ticks; ++t) {
            world.Step(Hold(0));
            moved += std::fabs(GimmickAt(world, 0)->dx);
            if (!StandsOn(world, 0) || screenGap() != gap) {
                reason = std::string(when) + " 발판에 선 몸통과 발판의 화면 거리가 바뀌었다(틱 " + std::to_string(t) + ")";
                return false;
            }
        }
        if (moved < static_cast<float>(kTileSize)) {
            reason = "검사 배치가 틀렸다: 발판이 충분히 움직이지 않았다";
            return false;
        }
        return true;
    };
    if (!holdsStill(150, "내려앉은 뒤")) {
        return false;
    }
    for (int t = 0; t < 3; ++t) {
        world.Step(Hold(1));
    }
    world.Step(Hold(0));
    if (!holdsStill(150, "걷다 멈춘 뒤")) {
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}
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

// --- 무너지는 발판 ---

// 평지 위 공중의 무너지는 발판 둘(3~5칸, 11~13칸, 5번째 줄). 발판 밑 바닥에 선 몸통의 머리는 발판 밑면보다 아래다
constexpr std::string_view kCrumbleLinks = "gimmick = CrumblePlatform 3 5 3 1\ngimmick = CrumblePlatform 11 5 3 1\n";

// 바닥 가운데에 구덩이(7~12칸)가 있고 그 위 공중에 무너지는 발판(8~10칸, 5번째 줄)이 있다
constexpr std::string_view kCrumblePitRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.P................#\n"
    "#######......#######\n"
    "\n"
    "gimmick = CrumblePlatform 8 5 3 1\n";

// 처음 상태(처음 자리에 원웨이로 보이고 흔들리지 않으며 움직이지 않음)인지
bool Untouched(const loomzero::Gimmick& g) {
    return g.x == g.homeX && g.y == g.homeY && g.vx == 0.0f && g.vy == 0.0f && g.shape == loomzero::GimmickShape::OneWay && g.visible &&
           g.look == loomzero::GimmickLook::Still;
}

// 기믹 index 위에서 떨어뜨려 윗면에 세운 뒤 땅 상태로 넘긴다
bool StandOn(loomzero::World& world, size_t index, std::string& reason) {
    PlaceAbove(world, *GimmickAt(world, index), 2.0f);
    if (!StepUntilGrounded(world, Hold(0)) || !StandsOn(world, index)) {
        reason = "검사 배치가 틀렸다: 무너지는 발판 " + std::to_string(index) + " 위에 서지 않았다";
        return false;
    }
    return true;
}

// 서지 않은 발판은 무너지지 않는다. 처음 자리에 머물고, 발판 밑에 서서 몸통이 사각형과 겹쳐도 그대로이며, 다른 발판에 서도 그 발판만 무너진다
bool RunCrumbleWaitsForRiderTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, RoomWith(kFlatRoom, kCrumbleLinks), reason)) {
        return false;
    }
    if (LiveGimmicks(world) != 2) {
        reason = "무너지는 발판 둘이 띄워지지 않았다";
        return false;
    }
    const loomzero::Gimmick& first = *GimmickAt(world, 0);
    const loomzero::Gimmick& second = *GimmickAt(world, 1);
    world.TeleportPlayer(first.x, kFloorTop - world.PlayerState().body.h * 0.5f);
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
        if (!Untouched(first) || !Untouched(second)) {
            reason = "아무도 서지 않은 발판이 처음 상태를 벗어났다(틱 " + std::to_string(t) + ")";
            return false;
        }
    }
    if (!StandOn(world, 1, reason)) {
        return false;
    }
    bool shook = false;
    for (int t = 0; t < kTickLimit && second.shape == loomzero::GimmickShape::OneWay; ++t) {
        world.Step(Hold(0));
        shook = shook || second.look == loomzero::GimmickLook::Shake;
        if (!Untouched(first)) {
            reason = "다른 발판에 섰는데 이 발판이 처음 상태를 벗어났다";
            return false;
        }
    }
    if (!shook || second.shape != loomzero::GimmickShape::None) {
        reason = "선 발판이 흔들리다 무너지지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 서면 흔들리는 동안 계속 서 있다가, 충돌이 꺼진 틱에 발판에서 떨어진다. 발판은 처음 자리 아래로 떨어지다 숨겨지고, 그동안 플레이어는
// 발판에 다시 서지 않고 바닥까지 떨어진다
bool RunCrumbleFallsWithRiderTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, RoomWith(kFlatRoom, kCrumbleLinks), reason) || !StandOn(world, 0, reason)) {
        return false;
    }
    const loomzero::Gimmick& g = *GimmickAt(world, 0);
    const loomzero::Player& p = world.PlayerState();
    bool shook = false;
    float yBefore = p.body.y;
    for (int t = 0; t < kTickLimit; ++t) {
        yBefore = p.body.y;
        world.Step(Hold(0));
        if (g.shape == loomzero::GimmickShape::None) {
            break;
        }
        shook = shook || g.look == loomzero::GimmickLook::Shake;
        if (!StandsOn(world, 0) || g.y != g.homeY) {
            reason = "충돌이 꺼지기 전에 발판이 움직였거나 플레이어가 떨어졌다(틱 " + std::to_string(t) + ")";
            return false;
        }
    }
    if (!shook || g.shape != loomzero::GimmickShape::None) {
        reason = "선 발판이 흔들리다 충돌을 끄지 않았다";
        return false;
    }
    if (p.gimmick != -1 || p.body.grounded) {
        reason = "충돌이 꺼진 틱에 플레이어가 발판에서 떨어지지 않았다";
        return false;
    }
    // 그 틱에는 멈춰 서 있던 몸통이 중력만으로 떨어진다(떨어지기 시작한 발판에 실려 내려가지 않는다)
    const float freeFall = PerTick(std::min(PerTick(kTuning.gravity), kTuning.maxFallSpeed));
    if (std::fabs((p.body.y - yBefore) - freeFall) > kEps) {
        reason = "충돌이 꺼진 틱에 플레이어가 중력만으로 떨어지지 않았다(발판에 실려 내려갔다)";
        return false;
    }
    bool fellBelowHome = false;
    float lastY = g.y;
    for (int t = 0; t < kTickLimit && g.visible; ++t) {
        world.Step(Hold(0));
        if (p.gimmick != -1 || g.y < lastY) {
            reason = "떨어지는 발판에 플레이어가 다시 섰거나 발판이 올라갔다";
            return false;
        }
        fellBelowHome = fellBelowHome || g.y > g.homeY;
        lastY = g.y;
    }
    if (g.visible || !fellBelowHome) {
        reason = "발판이 처음 자리 아래로 떨어진 뒤 숨겨지지 않았다";
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || p.gimmick != -1 || std::fabs(Bottom(p.body) - kFloorTop) > kEps) {
        reason = "발판에서 떨어진 플레이어가 바닥에 서지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 흔들리기 시작한 뒤 플레이어가 발판에서 내려가도(아래를 누른 점프) 흔들림이 이어져 충돌이 꺼지고 숨겨진다
bool RunCrumbleContinuesAfterLeavingTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, RoomWith(kFlatRoom, kCrumbleLinks), reason) || !StandOn(world, 0, reason)) {
        return false;
    }
    Settle(world);
    const loomzero::Gimmick& g = *GimmickAt(world, 0);
    if (g.look != loomzero::GimmickLook::Shake || g.shape != loomzero::GimmickShape::OneWay || !StandsOn(world, 0)) {
        reason = "검사 배치가 틀렸다: 선 뒤 땅 상태로 넘어간 틱에 발판이 흔들리는 중이 아니다";
        return false;
    }
    loomzero::Input drop = PressJump();
    drop.downHeld = true;
    world.Step(drop);
    if (world.PlayerState().gimmick != -1 || g.shape != loomzero::GimmickShape::OneWay) {
        reason = "검사 배치가 틀렸다: 흔들리는 동안 발판에서 내려가지 않았다";
        return false;
    }
    bool collapsed = false;
    for (int t = 0; t < kTickLimit && g.visible; ++t) {
        world.Step(Hold(0));
        if (world.PlayerState().gimmick != -1) {
            reason = "내려간 플레이어가 발판에 다시 섰다";
            return false;
        }
        if (g.shape == loomzero::GimmickShape::OneWay && g.look != loomzero::GimmickLook::Shake) {
            reason = "플레이어가 떠나자 흔들림이 멈췄다";
            return false;
        }
        collapsed = collapsed || g.shape == loomzero::GimmickShape::None;
    }
    if (!collapsed || g.visible) {
        reason = "플레이어가 떠난 발판이 무너져 숨겨지지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 숨겨진 동안은 충돌이 없어 위에서 떨어져도 서지 않는다. 다시 나타난 틱에 처음 자리·원웨이·보임·흔들림 없음으로 돌아오고, 다시 서면 또 무너진다
bool RunCrumbleRegrowsTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, RoomWith(kFlatRoom, kCrumbleLinks), reason) || !StandOn(world, 0, reason)) {
        return false;
    }
    const loomzero::Gimmick& g = *GimmickAt(world, 0);
    for (int t = 0; t < kTickLimit && g.visible; ++t) {
        world.Step(Hold(0));
    }
    if (g.visible) {
        reason = "선 발판이 숨겨지지 않았다";
        return false;
    }
    // 처음 자리 윗면 바로 위에서 떨어뜨린다
    world.TeleportPlayer(g.homeX, g.homeY - g.h * 0.5f - 2.0f - world.PlayerState().body.h * 0.5f);
    for (int t = 0; t < kTickLimit && !g.visible; ++t) {
        world.Step(Hold(0));
        if (g.visible) {
            break;
        }
        if (g.shape != loomzero::GimmickShape::None || world.PlayerState().gimmick != -1) {
            reason = "숨겨진 발판에 충돌이 있다";
            return false;
        }
    }
    if (!g.visible || !Untouched(g)) {
        reason = "숨겨진 발판이 처음 자리에 원웨이로 다시 나타나지 않았다";
        return false;
    }
    if (!StandOn(world, 0, reason)) {
        return false;
    }
    for (int t = 0; t < kTickLimit && g.look != loomzero::GimmickLook::Shake; ++t) {
        world.Step(Hold(0));
    }
    if (g.look != loomzero::GimmickLook::Shake) {
        reason = "다시 나타난 발판에 섰는데 흔들리지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 구덩이 위 발판이 무너져 떨어진 플레이어가 쓰러졌다 다시 시작하면 발판이 처음 상태로 다시 띄워지고, 서지 않는 동안 그대로 있다
bool RunCrumbleRespawnTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kCrumblePitRoom, reason) || !StandOn(world, 0, reason)) {
        return false;
    }
    bool died = false;
    for (int t = 0; t < kTickLimit; ++t) {
        const bool deadBefore = world.PlayerState().deadTicks > 0;
        const bool untouchedBefore = Untouched(*GimmickAt(world, 0));
        world.Step(Hold(0));
        died = died || world.PlayerState().deadTicks > 0;
        if (deadBefore && world.PlayerState().deadTicks == 0) {
            if (untouchedBefore) {
                reason = "검사 배치가 틀렸다: 다시 시작 직전에 발판이 처음 상태였다";
                return false;
            }
            const loomzero::Gimmick* g = GimmickAt(world, 0);
            if (LiveGimmicks(world) != 1 || g == nullptr || !Untouched(*g)) {
                reason = "다시 시작한 틱에 발판이 처음 상태가 아니다";
                return false;
            }
            for (int s = 0; s < kStayTicks; ++s) {
                world.Step(Hold(0));
                if (!Untouched(*GimmickAt(world, 0))) {
                    reason = "다시 시작한 뒤 아무도 서지 않은 발판이 처음 상태를 벗어났다";
                    return false;
                }
            }
            return NoRuntimeErrors(world.RuntimeErrors(), reason);
        }
    }
    reason = died ? "쓰러진 뒤 다시 시작하지 않았다" : "무너진 발판에서 구덩이로 떨어져 쓰러지지 않았다";
    return false;
}

// 플레이어 스크립트가 틱마다 기믹 동사를 하나씩 부르고, 샷을 누르면 WaitMoveTo 를 부른다. 기믹 스크립트는 띄워질 때 플레이어·잡몹 동사를 부른다
constexpr std::string_view kGimmickVerbTargetScript = R"(
script Player
{
    int _n = 0;

    on ShotPressed
    {
        WaitMoveTo(vec2(0.0, 0.0), 10.0);
    }

    initial state Idle
    {
        update
        {
            _n = _n + 1;
            if (_n == 1)
            {
                bool onTop = PlayerOnTop();
            }
            else if (_n == 2)
            {
                SetShape(GimmickShape.None);
            }
            else if (_n == 3)
            {
                SetVisible(false);
            }
            else if (_n == 4)
            {
                SetLook(GimmickLook.Shake);
            }
            else if (_n == 5)
            {
                WarpHome();
            }
            else if (_n == 6)
            {
                SetVelocity(vec2(1.0, 0.0));
            }
            else if (_n == 7)
            {
                Explode();
            }
        }
    }
}

script CrumblePlatform
{
    initial state Idle
    {
        enter
        {
            Jump();
            Walk(10.0);
            SetHp(1);
        }
    }
}

script MovingPlatform
{
    initial state Idle
    {
    }
}

script BreakableWall
{
    initial state Idle
    {
    }
}
)";

// 기믹이 아닌 스크립트(플레이어)가 기믹 동사를 부르면 동사 이름을 담은 런타임 오류가 하나씩 나고 기믹은 그대로다. 기믹이 플레이어·잡몹 동사를
// 부르면 다른 self 동사처럼 아무것도 하지 않는다(오류도 없다)
bool RunGimmickVerbTargetsTest(std::string& reason) {
    std::string module(kGimmickVerbTargetScript);
    for (const loomzero::SpawnGlyph& glyph : loomzero::SpawnGlyphs()) {
        module += "script " + std::string(glyph.script) + " { initial state Idle { } }\n";
    }
    loomzero::World world;
    std::string err;
    if (!world.LoadSource(module, err) || !world.LoadRoomText("test", RoomWith(kFlatRoom, "gimmick = CrumblePlatform 8 5 3 1\n"), err)) {
        reason = err;
        return false;
    }
    if (!world.RuntimeErrors().empty() || world.PlayerState().body.vy < 0.0f) {
        reason = "기믹이 부른 플레이어·잡몹 동사가 오류를 냈거나 플레이어를 띄웠다";
        return false;
    }
    // 갱신 블록이 처음 일곱 번 돌 때 동사를 하나씩 부르므로 몇 틱 넉넉히 돌린 뒤 오류 순서를 보고, 이어 샷을 눌러 WaitMoveTo 를 부른다
    const char* verbs[] = {"PlayerOnTop", "SetShape", "SetVisible", "SetLook", "WarpHome", "SetVelocity", "Explode", "WaitMoveTo"};
    for (int t = 0; t < 10; ++t) {
        world.Step(Hold(0));
    }
    world.Step(PressShot());
    world.Step(Hold(0));
    const auto& errors = world.RuntimeErrors();
    if (errors.size() != std::size(verbs)) {
        reason = "기믹 동사 " + std::to_string(std::size(verbs)) + "개가 오류를 하나씩 내지 않았다(오류 " + std::to_string(errors.size()) + "개)";
        return false;
    }
    for (size_t i = 0; i < std::size(verbs); ++i) {
        if (errors[i].message.find(std::string(verbs[i]) + " 는 기믹 스크립트에서만") == std::string::npos) {
            reason = std::string("플레이어가 부른 ") + verbs[i] + " 의 런타임 오류가 동사 이름을 담지 않았다(" + errors[i].message + ")";
            return false;
        }
    }
    if (!Untouched(*GimmickAt(world, 0))) {
        reason = "기믹이 아닌 스크립트의 기믹 동사가 기믹을 바꿨다";
        return false;
    }
    return true;
}

// --- 부서지는 벽 ---

// 평지 가운데를 바닥부터 천장까지 막는 벽(10번째 열, 1~8번째 줄). 뛰어넘을 수 없다
constexpr std::string_view kWallLinks = "gimmick = BreakableWall 10 1 1 8\n";

// 벽 왼쪽에 플레이어, 오른쪽에 걷는 잡몹(14번째 열)과 연습 표적(17번째 열)
constexpr std::string_view kWallMobRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.P...........w..d.#\n"
    "####################\n"
    "\n"
    "gimmick = BreakableWall 10 1 1 8\n";

// 바닥에 놓인 두 칸 높이 벽(5번째 열, 7~8번째 줄) 오른쪽에 구덩이(9~13번째 열)
constexpr std::string_view kWallPitRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.P................#\n"
    "#########.....######\n"
    "\n"
    "gimmick = BreakableWall 5 7 1 2\n";

// 벽 기믹 index 가 덮는 칸이 지형 격자(칸 덮어쓰기 포함)에서 모두 shape 인지
bool WallCellsAre(const loomzero::World& world, size_t index, framework::TileShape shape) {
    const loomzero::GimmickSpot& spot = world.CurrentRoom().gimmicks[index];
    const framework::TileGrid grid = world.Grid();
    for (int ty = spot.ty; ty < spot.ty + spot.h; ++ty) {
        for (int tx = spot.tx; tx < spot.tx + spot.w; ++tx) {
            if (grid.ShapeAt(tx, ty) != shape) {
                return false;
            }
        }
    }
    return true;
}

// 서 있는 벽: 처음 자리에 Solid 로 보이고 덮는 칸이 모두 고체다
bool WallStanding(const loomzero::World& world, size_t index) {
    const loomzero::Gimmick* g = GimmickAt(world, index);
    return g != nullptr && g->x == g->homeX && g->y == g->homeY && g->shape == loomzero::GimmickShape::Solid && g->visible &&
           WallCellsAre(world, index, framework::TileShape::Solid);
}

// 부서진 벽: 충돌이 없고 숨겨졌으며 덮던 칸이 방 칸(빈칸)으로 돌아왔다
bool WallBroken(const loomzero::World& world, size_t index) {
    const loomzero::Gimmick* g = GimmickAt(world, index);
    return g != nullptr && g->shape == loomzero::GimmickShape::None && !g->visible && WallCellsAre(world, index, framework::TileShape::Empty);
}

// 몸통 오른쪽이 벽 기믹 index 의 왼쪽 면 gap 픽셀 앞에 오게 바닥에 세운다(오른쪽을 본다)
bool StandBeforeWall(loomzero::World& world, size_t index, float gap, std::string& reason) {
    const loomzero::Gimmick& g = *GimmickAt(world, index);
    const loomzero::Body& b = world.PlayerState().body;
    PlacePlayer(world, Left(g) - gap - b.w, Bottom(g) - b.h);
    if (!StepUntilGrounded(world, Hold(0)) || b.facing != 1 || std::fabs(Right(b) - (Left(g) - gap)) > kEps) {
        reason = "검사 배치가 틀렸다: 벽 앞 바닥에 오른쪽을 보고 서지 않았다";
        return false;
    }
    Settle(world);
    return true;
}

// 벽이 부서질 때까지 손을 떼고 돌린다. 부서진 틱에 벽이 덮던 칸마다 폭발이 생겼는지도 본다
bool StepUntilWallBroken(loomzero::World& world, size_t index, std::string& reason) {
    const loomzero::GimmickSpot& spot = world.CurrentRoom().gimmicks[index];
    for (int t = 0; t < kTickLimit; ++t) {
        const size_t explosionsBefore = world.Explosions().size();
        world.Step(Hold(0));
        if (WallBroken(world, index)) {
            if (world.Explosions().size() < explosionsBefore + static_cast<size_t>(spot.w * spot.h)) {
                reason = "벽이 부서진 틱에 덮던 칸마다 폭발이 생기지 않았다";
                return false;
            }
            return true;
        }
    }
    reason = "벽이 부서지지 않았다";
    return false;
}

// 오른쪽으로 걸어 몸통 왼쪽이 벽 기믹 index 의 오른쪽 면을 지날 때까지 돌린다(부서진 벽을 지나간다)
bool WalkPastWall(loomzero::World& world, size_t index) {
    const float wallRight = Right(*GimmickAt(world, index));
    for (int t = 0; t < kTickLimit; ++t) {
        world.Step(Hold(1));
        if (Left(world.PlayerState().body) > wallRight) {
            return true;
        }
    }
    return false;
}

// 벽은 플레이어와 걷는 잡몹의 길을 막고(플레이어는 벽 면에 닿고 잡몹은 벽 앞에서 돌아서며 둘 다 넘지 못한다) 적 탄을 지운다(벽 너머 플레이어를
// 맞히지 못한다). 시야도 가린다
bool RunBreakableBlocksTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kWallMobRoom, reason)) {
        return false;
    }
    world.MutablePractice().dummyFire = loomzero::DummyFire::Straight;
    const loomzero::Gimmick& wall = *GimmickAt(world, 0);
    if (!WallStanding(world, 0)) {
        reason = "벽이 처음 자리에 고체로 서지 않았다";
        return false;
    }
    const loomzero::Player& p = world.PlayerState();
    const int hp = p.hp;
    bool playerTouched = false;
    bool walkerTouched = false;
    bool sawShot = false;
    bool shotsCleared = false;  // 적 탄이 줄어든 틱이 있었는지. 방 전체가 화면 안이라 적 탄은 벽에 닿아야만 지워진다
    for (int t = 0; t < kTickLimit && !(playerTouched && walkerTouched && shotsCleared); ++t) {
        const size_t shotsBefore = world.EnemyShots().size();
        world.Step(Hold(1));
        if (Right(p.body) > Left(wall) + kEps) {
            reason = "플레이어가 벽을 넘었다";
            return false;
        }
        playerTouched = playerTouched || std::fabs(Right(p.body) - Left(wall)) < kEps;
        for (const loomzero::Mob& mob : world.Mobs()) {
            if (world.MobScript(mob) != "Walker") {
                continue;
            }
            if (Left(mob.body) < Right(wall) - kEps) {
                reason = "걷는 잡몹이 벽을 넘었다";
                return false;
            }
            // 걷는 잡몹은 앞이 1픽셀 안에서 막히면(BlockedAhead) 돌아서므로 벽 면 1픽셀 안까지 온 것을 닿은 것으로 본다
            walkerTouched = walkerTouched || Left(mob.body) - Right(wall) <= 1.0f + kEps;
        }
        for (const loomzero::EnemyShot& shot : world.EnemyShots()) {
            if (shot.x - shot.radius < Right(wall) - kEps) {
                reason = "적 탄이 벽에 들어가고도 지워지지 않았다";
                return false;
            }
        }
        sawShot = sawShot || !world.EnemyShots().empty();
        shotsCleared = shotsCleared || world.EnemyShots().size() < shotsBefore;
    }
    if (!playerTouched || !walkerTouched || !shotsCleared) {
        reason = std::string("검사 배치가 틀렸다: 플레이어·걷는 잡몹이 벽에 닿지 않았거나 적 탄이 벽까지 오지 않았다(플레이어 ") +
                 (playerTouched ? "닿음" : "안 닿음") + ", 잡몹 " + (walkerTouched ? "닿음" : "안 닿음") + ", 적 탄 " + (sawShot ? "봄" : "못 봄") + ")";
        return false;
    }
    if (p.hp != hp) {
        reason = "벽 너머의 플레이어가 맞았다";
        return false;
    }
    // 시선은 칸 경계를 스치기만 하면 가리지 않으므로 칸 줄 경계를 비켜 긋는다
    if (framework::LineOfSight(world.Grid(), Left(wall) - 8.0f, wall.y + 3.0f, Right(wall) + 8.0f, wall.y + 3.0f)) {
        reason = "벽이 시야를 가리지 않는다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 일반 샷은 벽에 막혀 사라지고(벽 면 너머로 한 틱 이동보다 더 들어가지 않는다) 튕김 불꽃을 남기며, 벽은 부서지지 않는다
bool RunBreakableShotBlockedTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, RoomWith(kFlatRoom, kWallLinks), reason) || !StepUntilGrounded(world, Hold(0))) {
        reason = reason.empty() ? "검사 배치가 틀렸다: 바닥에 서지 않았다" : reason;
        return false;
    }
    const loomzero::Gimmick& wall = *GimmickAt(world, 0);
    world.Step(PressShot());
    world.Step(Hold(0));
    if (world.Shots().size() != 1 || world.Shots().front().charged) {
        reason = "검사 배치가 틀렸다: 일반 샷 한 발이 나가지 않았다";
        return false;
    }
    float lastX = world.Shots().front().x;
    const float radius = world.Shots().front().radius;
    for (int t = 0; t < kTickLimit && !world.Shots().empty(); ++t) {
        lastX = world.Shots().front().x;
        world.Step(Hold(0));
    }
    if (!world.Shots().empty() || lastX + radius > Left(wall) + PerTick(kTuning.shotSpeed) + kEps) {
        reason = "일반 샷이 벽에 막혀 사라지지 않았다";
        return false;
    }
    const bool deflectSpark = std::any_of(world.HitSparks().begin(), world.HitSparks().end(),
                                          [](const loomzero::HitSpark& s) { return s.kind == loomzero::HitSparkKind::Deflect; });
    if (!deflectSpark) {
        reason = "벽에 막힌 일반 샷이 튕김 불꽃을 남기지 않았다";
        return false;
    }
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
        if (!WallStanding(world, 0)) {
            reason = "일반 샷에 맞은 벽이 부서졌다";
            return false;
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 다 모은 차지샷은 벽을 부순다. 부서진 벽은 충돌이 없고 숨겨지며 덮던 칸이 빈칸으로 돌아와 시야가 트이고 플레이어가 지나간다.
// 모으기 시작할 때 나간 일반 샷은 먼저 벽에 막히고 벽은 그대로다
bool RunBreakableChargedShotTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, RoomWith(kFlatRoom, kWallLinks), reason) || !StepUntilGrounded(world, Hold(0))) {
        reason = reason.empty() ? "검사 배치가 틀렸다: 바닥에 서지 않았다" : reason;
        return false;
    }
    const loomzero::Gimmick& wall = *GimmickAt(world, 0);
    world.Step(PressShot());
    for (int t = 0; t < kTickLimit && world.PlayerState().charge != loomzero::ChargeLevel::Full; ++t) {
        world.Step(HoldShot());
    }
    if (world.PlayerState().charge != loomzero::ChargeLevel::Full || !WallStanding(world, 0)) {
        reason = "다 모으기 전에 벽이 부서졌거나 충전이 다 차지 않았다";
        return false;
    }
    world.Step(Hold(0));
    if (ChargedShots(world) != 1) {
        reason = "검사 배치가 틀렸다: 차지샷이 나가지 않았다";
        return false;
    }
    if (!StepUntilWallBroken(world, 0, reason)) {
        return false;
    }
    if (ChargedShots(world) != 0) {
        reason = "벽을 부순 차지샷이 사라지지 않았다";
        return false;
    }
    if (!framework::LineOfSight(world.Grid(), Left(wall) - 8.0f, wall.y + 3.0f, Right(wall) + 8.0f, wall.y + 3.0f)) {
        reason = "부서진 벽이 아직 시야를 가린다";
        return false;
    }
    if (!WalkPastWall(world, 0)) {
        reason = "부서진 벽을 지나가지 못했다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 벽에 붙어 쏜 샷은 몸통 끝과 버스터 끝 사이 틈을 지나며 벽에 막힌다. 일반 샷은 그 틱에 벽 안 버스터 높이에 튕김 불꽃을 남기고 사라지며
// 벽은 그대로다. 다 모은 차지샷도 그 틱에 막혀 남지 않고 벽에 Struck 이 가서 벽이 부서진다
bool RunBreakablePointBlankTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, RoomWith(kFlatRoom, kWallLinks), reason) || !StandBeforeWall(world, 0, 0.0f, reason)) {
        return false;
    }
    const loomzero::Gimmick& wall = *GimmickAt(world, 0);
    const loomzero::Player& player = world.PlayerState();
    world.Step(PressShot());
    const float busterY = loomzero::BusterY(player.body);
    const bool deflect = std::any_of(world.HitSparks().begin(), world.HitSparks().end(), [&](const loomzero::HitSpark& s) {
        return s.kind == loomzero::HitSparkKind::Deflect && s.ticks == kTuning.hitSparkTicks && s.x >= Left(wall) && s.x <= Right(wall) &&
               std::fabs(s.y - busterY) < kEps;
    });
    if (!world.Shots().empty() || !deflect) {
        reason = "벽에 붙어 쏜 일반 샷이 그 틱에 벽에 막혀 벽 안에 튕김 불꽃을 남기지 않았다";
        return false;
    }
    for (int t = 0; t < kTickLimit && player.charge != loomzero::ChargeLevel::Full; ++t) {
        world.Step(HoldShot());
    }
    if (player.charge != loomzero::ChargeLevel::Full || !WallStanding(world, 0)) {
        reason = "다 모으기 전에 벽이 부서졌거나 충전이 다 차지 않았다";
        return false;
    }
    world.Step(Hold(0));
    if (!world.Shots().empty() || player.muzzleTick != world.TickCount() || !player.muzzleCharged) {
        reason = "벽에 붙어 뗀 차지샷이 그 틱에 막히지 않고 남았거나 차지샷 머즐 플래시로 적히지 않았다";
        return false;
    }
    if (!StepUntilWallBroken(world, 0, reason)) {
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 벽 바로 앞에서 벤 베기는 벽을 부수고, 플레이어가 지나간다
bool RunBreakableSlashTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, RoomWith(kFlatRoom, kWallLinks), reason) || !StandBeforeWall(world, 0, 2.0f, reason)) {
        return false;
    }
    world.Step(PressAttack());
    if (!StepUntilWallBroken(world, 0, reason)) {
        return false;
    }
    if (!WalkPastWall(world, 0)) {
        reason = "부서진 벽을 지나가지 못했다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 받은 Struck 을 세기만 하고 부서지지 않는 벽 스크립트
constexpr std::string_view kCountingWallScript = R"(
script BreakableWall
{
    int strikes = 0;
    int lastKind = -1;

    on Struck(int kind)
    {
        strikes = strikes + 1;
        lastKind = kind;
    }

    initial state Standing
    {
    }
}
)";

// 벽 스크립트 정수 필드
int64_t WallField(loomzero::World& world, std::string_view name) {
    const std::optional<loom::Value> value = world.ScriptScheduler()->GetField(GimmickAt(world, 0)->instance, name);
    return value ? value->integer : -1;
}

// 공격 상자가 여러 틱 벽에 겹쳐도 한 베기는 Struck(Slash)를 한 번만 보낸다. 다음 베기는 또 한 번 보내고, 일반 샷은 Struck(Shot)을 보낸다
bool RunBreakableSlashOnceTest(std::string& reason) {
    std::ifstream file(fs::path(LOOM_LOOMZERO_DIR) / "Scripts" / "Player" / "Player.loom", std::ios::binary);
    if (!file) {
        reason = "Player.loom 을 열지 못했다";
        return false;
    }
    std::string module((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    module += kDummyWalkerScript;
    module += kDummyTurretScript;
    module += kDummyFlyerScript;
    module += kDummyShieldGuardScript;
    module += kDummyWallCannonScript;
    module += kDummyBossScript;
    module += kDummyPracticeScript;
    for (const loomzero::GimmickKind& kind : loomzero::GimmickKinds()) {
        if (std::string_view(kind.script) != "BreakableWall") {
            module += "\nscript " + std::string(kind.script) + " { initial state Idle { } }\n";
        }
    }
    module += kCountingWallScript;
    loomzero::World world;
    std::string err;
    if (!world.LoadSource(module, err) || !world.LoadRoomText("test", RoomWith(kFlatRoom, kWallLinks), err) ||
        !world.LoadSprites(LoomZeroAssets(), err)) {
        reason = err;
        return false;
    }
    if (!StandBeforeWall(world, 0, 2.0f, reason)) {
        return false;
    }
    const loomzero::Gimmick& wall = *GimmickAt(world, 0);
    for (int swing = 1; swing <= 2; ++swing) {
        world.Step(PressAttack());
        int overlapTicks = 0;
        for (int t = 0; t < kTickLimit && world.IsSwinging(); ++t) {
            loomzero::HitBox box;
            overlapTicks += world.PlayerAttackBox(box) && BoxesOverlap(box, wall) ? 1 : 0;
            world.Step(Hold(0));
        }
        // 이벤트는 다음 틱 스크립트 단계에서 처리된다
        world.Step(Hold(0));
        if (overlapTicks < 2) {
            reason = "검사 배치가 틀렸다: 공격 상자가 두 틱 넘게 벽에 겹치지 않았다";
            return false;
        }
        if (WallField(world, "strikes") != swing || WallField(world, "lastKind") != static_cast<int64_t>(loomzero::StrikeKind::Slash)) {
            reason = std::to_string(swing) + "번째 베기 뒤 받은 Struck(Slash) 수가 베기 수와 다르다(" + std::to_string(WallField(world, "strikes")) + ")";
            return false;
        }
    }
    world.Step(PressShot());
    for (int t = 0; t < kTickLimit && !world.Shots().empty(); ++t) {
        world.Step(Hold(0));
    }
    world.Step(Hold(0));
    if (WallField(world, "strikes") != 3 || WallField(world, "lastKind") != static_cast<int64_t>(loomzero::StrikeKind::Shot)) {
        reason = "일반 샷이 Struck(Shot)을 한 번 보내지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 벽을 부수고 구덩이에 떨어져 쓰러진 뒤 다시 시작하면 벽이 처음 상태로 돌아와 다시 길을 막는다
bool RunBreakableRespawnTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kWallPitRoom, reason) || !StandBeforeWall(world, 0, 2.0f, reason)) {
        return false;
    }
    world.Step(PressAttack());
    if (!StepUntilWallBroken(world, 0, reason)) {
        return false;
    }
    bool died = false;
    for (int t = 0; t < kTickLimit; ++t) {
        const bool deadBefore = world.PlayerState().deadTicks > 0;
        world.Step(Hold(died ? 0 : 1));
        died = died || world.PlayerState().deadTicks > 0;
        if (deadBefore && world.PlayerState().deadTicks == 0) {
            if (!WallStanding(world, 0)) {
                reason = "다시 시작한 틱에 벽이 처음 상태로 돌아오지 않았다";
                return false;
            }
            for (int s = 0; s < kStayTicks; ++s) {
                world.Step(Hold(1));
                if (Right(world.PlayerState().body) > Left(*GimmickAt(world, 0)) + kEps) {
                    reason = "다시 시작한 뒤 돌아온 벽이 길을 막지 않는다";
                    return false;
                }
            }
            return NoRuntimeErrors(world.RuntimeErrors(), reason);
        }
    }
    reason = died ? "쓰러진 뒤 다시 시작하지 않았다" : "부서진 벽을 지나 구덩이에 떨어져 쓰러지지 않았다";
    return false;
}

// 벽을 부순 방을 문으로 나갔다가 다시 들어오면 벽이 처음 상태로 새로 띄워진다. 옆 방에 있는 동안은 덮어쓰기가 옛 방 칸에 남지 않는다
bool RunBreakableDoorReentryTest(std::string& reason) {
    const std::string a = "####################\n"
                          "#..................#\n"
                          "#..................#\n"
                          "#..................#\n"
                          "#..................#\n"
                          "#..................|\n"
                          "#..................|\n"
                          "#..................|\n"
                          "#.P................|\n"
                          "####################\n"
                          "\n"
                          "right = B\n"
                          "gimmick = BreakableWall 5 7 1 2\n";
    const std::string b = "####################\n"
                          "#..................#\n"
                          "#..................#\n"
                          "#..................#\n"
                          "#..................#\n"
                          "|..................#\n"
                          "|..................#\n"
                          "|..................#\n"
                          "|..................#\n"
                          "####################\n"
                          "\n"
                          "left = A\n";
    loomzero::World world;
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) || !world.LoadRooms({{"A", a}, {"B", b}}, err) ||
        !world.LoadSprites(LoomZeroAssets(), err)) {
        reason = err;
        return false;
    }
    if (!StandBeforeWall(world, 0, 2.0f, reason)) {
        return false;
    }
    world.Step(PressAttack());
    if (!StepUntilWallBroken(world, 0, reason)) {
        return false;
    }
    const loomzero::GimmickSpot spot = world.CurrentRoom().gimmicks.front();
    for (int side : {1, -1}) {
        if (!StepUntilTransition(world, side)) {
            reason = "문 전환이 시작되지 않았다";
            return false;
        }
        for (int t = 0; t < kTickLimit && Phase(world) != loomzero::TransitionPhase::None; ++t) {
            world.Step(Hold(side));
        }
        if (Phase(world) != loomzero::TransitionPhase::None) {
            reason = "문 전환이 끝나지 않았다";
            return false;
        }
        if (side > 0) {
            const framework::TileGrid grid = world.Grid();
            if (world.CurrentRoom().name != "B" || LiveGimmicks(world) != 0 ||
                grid.ShapeAt(spot.tx, spot.ty) != world.CurrentRoom().ShapeAt(spot.tx, spot.ty)) {
                reason = "옆 방에 옛 방 벽이나 그 덮어쓰기가 남았다";
                return false;
            }
        }
    }
    if (world.CurrentRoom().name != "A" || !WallStanding(world, 0)) {
        reason = "다시 들어온 방의 벽이 처음 상태로 돌아오지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// Solid 는 칸 격자에 맞고 멈춘 기믹만 될 수 있고, Solid 인 기믹은 움직일 수 없다. 갱신마다 하나씩 해 보고 막힌 것마다 런타임 오류가 하나씩 난다
constexpr std::string_view kSolidRulesScript = R"(
script Player
{
    initial state Idle
    {
    }
}

script MovingPlatform
{
    int _n = 0;

    initial state Idle
    {
        update
        {
            _n = _n + 1;
            if (_n == 1)
            {
                SetVelocity(vec2(30.0, 0.0));
                SetShape(GimmickShape.Solid);
            }
            else if (_n == 2)
            {
                SetVelocity(vec2(0.0, 0.0));
                SetShape(GimmickShape.Solid);
            }
            else if (_n == 3)
            {
                WarpHome();
                SetShape(GimmickShape.Solid);
            }
            else if (_n == 4)
            {
                SetVelocity(vec2(30.0, 0.0));
            }
            else if (_n == 5)
            {
                go Mover;
            }
        }
    }

    state Mover
    {
        enter
        {
            WaitMoveTo(vec2(0.0, 0.0), 30.0);
        }
    }
}

script CrumblePlatform
{
    initial state Idle
    {
    }
}

script BreakableWall
{
    initial state Idle
    {
    }
}
)";

bool RunSolidShapeRulesTest(std::string& reason) {
    std::string module(kSolidRulesScript);
    for (const loomzero::SpawnGlyph& glyph : loomzero::SpawnGlyphs()) {
        module += "script " + std::string(glyph.script) + " { initial state Idle { } }\n";
    }
    loomzero::World world;
    std::string err;
    if (!world.LoadSource(module, err) || !world.LoadRoomText("test", RoomWith(kFlatRoom, "gimmick = MovingPlatform 8 5 3 1 12 5\n"), err)) {
        reason = err;
        return false;
    }
    for (int t = 0; t < 10; ++t) {
        world.Step(Hold(0));
    }
    const char* expected[] = {"SetShape: Solid 는 칸 격자에 맞고 멈춘", "SetShape: Solid 는 칸 격자에 맞고 멈춘", "SetVelocity: Solid 기믹은 움직일 수 없다",
                              "WaitMoveTo: Solid 기믹은 움직일 수 없다"};
    const auto& errors = world.RuntimeErrors();
    if (errors.size() != std::size(expected)) {
        reason = "막힌 Solid 동작마다 런타임 오류가 하나씩 나지 않았다(오류 " + std::to_string(errors.size()) + "개)";
        return false;
    }
    for (size_t i = 0; i < std::size(expected); ++i) {
        if (errors[i].message.find(expected[i]) == std::string::npos) {
            reason = std::string("런타임 오류 ") + std::to_string(i) + " 이 '" + expected[i] + "' 가 아니다(" + errors[i].message + ")";
            return false;
        }
    }
    // 처음 자리에서 Solid 가 된 발판은 그대로 처음 자리에 멈춰 칸을 고체로 덮고 있다
    const loomzero::Gimmick& g = *GimmickAt(world, 0);
    if (g.shape != loomzero::GimmickShape::Solid || g.x != g.homeX || g.y != g.homeY || g.vx != 0.0f || g.vy != 0.0f ||
        !WallCellsAre(world, 0, framework::TileShape::Solid)) {
        reason = "처음 자리에서 Solid 가 된 기믹이 멈춘 채 칸을 고체로 덮지 않았다";
        return false;
    }
    return true;
}

// --- 다시 시작 자리와 고체 기믹 ---

// 시작점(2번째 열)·진입점(12번째 열)·체크포인트(7번째 열)·오른쪽 문(5~8번째 줄)이 있는 방 A 와 그 문으로 이어진 방 B
constexpr std::string_view kSpotRoomA =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................|\n"
    "#..................|\n"
    "#..................|\n"
    "#.P.........E......|\n"
    "####################\n"
    "\n"
    "right = B\n"
    "checkpoint = 7 5 1 4\n";
constexpr std::string_view kSpotRoomB =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "|..................#\n"
    "|..................#\n"
    "|..................#\n"
    "|..................#\n"
    "####################\n"
    "\n"
    "left = A\n";

// 방 A 의 (tx, ty) 칸 하나를 덮는 부서지는 벽 줄
std::string SpotWall(int tx, int ty) { return "gimmick = BreakableWall " + std::to_string(tx) + " " + std::to_string(ty) + " 1 1\n"; }

// 다시 시작 자리 검사를 지나는 World 읽기. 방 텍스트 묶음(ldtk 가 참이면 같은 방을 LDtk 프로젝트로 옮긴 것)을 읽어 본다
bool LoadSpotRooms(const std::string& a, bool ldtk, std::string& err) {
    loomzero::World world;
    err.clear();
    if (ldtk) {
        return world.LoadLdtkRooms("test.ldtk", LdtkProjectJson({LdtkLevelFromText("A", a), LdtkLevelFromText("B", kSpotRoomB)}), err);
    }
    return world.LoadRooms({{"A", a}, {"B", std::string(kSpotRoomB)}}, err);
}

// 플레이어가 놓이는 자리(시작점·진입점·체크포인트 다시 시작 자리·문으로 들어와 멈추는 자리)에 선 몸통과 고체 기믹이 겹치는 방은 자리를 밝힌
// 오류로 읽지 않는다(방 텍스트와 LDtk 가 같다). 벽을 몸통이 닿지 않는 옆 칸(튜닝 플레이어 너비로 정한다)으로 비키면 읽는다.
// 문으로는 문 높이 안 어디로든 들어오므로 문 첫 줄의 벽도 거절한다
bool RunSpawnSpotSolidTest(std::string& reason) {
    loomzero::Room a;
    std::string err;
    if (!loomzero::ParseRoom("A", kSpotRoomA, a, err) || a.checkpoints.size() != 1 || a.DoorOn(1) == nullptr || a.entryTx < 0) {
        reason = "검사 배치가 틀렸다: 방 A 를 읽지 못했거나 체크포인트·오른쪽 문·진입점이 없다(" + err + ")";
        return false;
    }
    const float w = kTuning.playerWidth;
    const loomzero::Checkpoint& cp = a.checkpoints.front();
    const loomzero::Door& door = *a.DoorOn(1);
    const float doorX = a.DoorEntryX(door.side, w);
    const auto cell = [](int tx, int ty) { return "(" + std::to_string(tx) + ", " + std::to_string(ty) + ")"; };
    // 자리 몸통 가운데 x, 벽을 놓을 줄, 오류 문구의 자리 이름, 비킬 쪽(1 오른쪽, -1 왼쪽)
    struct Case {
        float x;
        int row;
        std::string what;
        int clearSide;
    };
    const Case cases[] = {
        {framework::TileCenter(a.playerTx, kTileSize), a.playerTy, "시작점 " + cell(a.playerTx, a.playerTy), 1},
        {framework::TileCenter(a.entryTx, kTileSize), a.entryTy, "진입점 " + cell(a.entryTx, a.entryTy), 1},
        {cp.SpotX(), cp.ty + cp.h - 1,
         "체크포인트 (" + std::to_string(cp.tx) + ", " + std::to_string(cp.ty) + ", " + std::to_string(cp.w) + ", " + std::to_string(cp.h) + ") 의 다시 시작 자리",
         1},
        {doorX, door.ty1, "오른쪽 문으로 들어와 멈추는 자리", -1},
        {doorX, door.ty0, "오른쪽 문으로 들어와 멈추는 자리", -1},
    };
    for (const Case& c : cases) {
        // 자리 x 가 든 칸은 발 바로 위 줄이든 문 첫 줄이든 몸통과 넓이 있게 겹친다
        const int tx = static_cast<int>(std::floor(c.x / static_cast<float>(kTileSize)));
        const std::string expected =
            "A: " + c.what + " 에 선 플레이어 몸통이 기믹 0 BreakableWall (" + std::to_string(tx) + ", " + std::to_string(c.row) + ", 1, 1) 와 겹친다";
        for (bool ldtk : {false, true}) {
            if (LoadSpotRooms(std::string(kSpotRoomA) + SpotWall(tx, c.row), ldtk, err) || err != expected) {
                reason = std::string(ldtk ? "LDtk" : "방 텍스트") + ": " + c.what + " 에 겹친 벽을 받아들였거나 오류가 다르다(" + err + ")";
                return false;
            }
        }
        // 몸통 옆면에 닿거나 떨어진 첫 칸
        const int clearTx = c.clearSide > 0 ? static_cast<int>(std::ceil((c.x + w * 0.5f) / static_cast<float>(kTileSize)))
                                            : static_cast<int>(std::floor((c.x - w * 0.5f) / static_cast<float>(kTileSize))) - 1;
        if (!LoadSpotRooms(std::string(kSpotRoomA) + SpotWall(clearTx, c.row), false, err)) {
            reason = c.what + " 옆 칸 " + cell(clearTx, c.row) + " 으로 비킨 벽을 거절했다(" + err + ")";
            return false;
        }
    }
    return true;
}

}  // namespace

void RunLoomZeroGimmickTests(int& passed, int& failed) {
    RunTest("LoomZero/gimmick_parse", RunGimmickParseTest, passed, failed);
    RunTest("LoomZero/gimmick_parse_errors", RunGimmickParseErrorsTest, passed, failed);
    RunTest("LoomZero/platform_round_trip", RunPlatformRoundTripTest, passed, failed);
    RunTest("LoomZero/platform_ride_horizontal", RunPlatformRideHorizontalTest, passed, failed);
    RunTest("LoomZero/platform_ride_pixel_lock", RunPlatformRidePixelLockTest, passed, failed);
    RunTest("LoomZero/platform_ride_vertical", RunPlatformRideVerticalTest, passed, failed);
    RunTest("LoomZero/platform_jump_through", RunPlatformJumpThroughTest, passed, failed);
    RunTest("LoomZero/platform_drop_through", RunPlatformDropThroughTest, passed, failed);
    RunTest("LoomZero/platform_wall_push", RunPlatformWallPushTest, passed, failed);
    RunTest("LoomZero/platform_respawn", RunPlatformRespawnTest, passed, failed);
    RunTest("LoomZero/gimmick_door_transition", RunGimmickDoorTransitionTest, passed, failed);
    RunTest("LoomZero/crumble_waits_for_rider", RunCrumbleWaitsForRiderTest, passed, failed);
    RunTest("LoomZero/crumble_falls_with_rider", RunCrumbleFallsWithRiderTest, passed, failed);
    RunTest("LoomZero/crumble_continues_after_leaving", RunCrumbleContinuesAfterLeavingTest, passed, failed);
    RunTest("LoomZero/crumble_regrows", RunCrumbleRegrowsTest, passed, failed);
    RunTest("LoomZero/crumble_respawn", RunCrumbleRespawnTest, passed, failed);
    RunTest("LoomZero/gimmick_verb_targets", RunGimmickVerbTargetsTest, passed, failed);
    RunTest("LoomZero/breakable_blocks", RunBreakableBlocksTest, passed, failed);
    RunTest("LoomZero/breakable_shot_blocked", RunBreakableShotBlockedTest, passed, failed);
    RunTest("LoomZero/breakable_charged_shot", RunBreakableChargedShotTest, passed, failed);
    RunTest("LoomZero/breakable_point_blank", RunBreakablePointBlankTest, passed, failed);
    RunTest("LoomZero/breakable_slash", RunBreakableSlashTest, passed, failed);
    RunTest("LoomZero/breakable_slash_once", RunBreakableSlashOnceTest, passed, failed);
    RunTest("LoomZero/breakable_respawn", RunBreakableRespawnTest, passed, failed);
    RunTest("LoomZero/breakable_door_reentry", RunBreakableDoorReentryTest, passed, failed);
    RunTest("LoomZero/solid_shape_rules", RunSolidShapeRulesTest, passed, failed);
    RunTest("LoomZero/spawn_spot_solid", RunSpawnSpotSolidTest, passed, failed);
}
