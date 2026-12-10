// 타일 격자 충돌 헤드리스 테스트. 글자 지도로 만든 격자에서 framework::MoveBox 의 착지·벽·천장·원웨이, 45도·완만한 경사 오르내리기
// (발 가운데 높이, 경사 끝과 평지가 이어진 곳에서 튀지 않기, 내리막 붙여 두기), 노출된 경사 벽, 반칸 턱, 경사 아랫면 머리 막기와
// OverlapsSolid·FindFloorUnder·StandingOnSlope·BlockedBeside·GentleSlopeJoined 를 확인한다. 기대값은 칸 크기와 지도에서 계산한다

#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "Framework/TileCollision.h"
#include "TestSupport.h"

namespace {

using framework::TileGrid;
using framework::TileMove;
using framework::TileShape;

constexpr int kSize = 16;
constexpr float kS = static_cast<float>(kSize);
constexpr float kEps = 0.001f;
// 몸통 크기와 한 틱 이동(자리 잡기 값)
constexpr float kW = 12.0f;
constexpr float kH = 22.0f;
constexpr float kWalk = 1.5f;
constexpr float kFall = 0.25f;
// 기대 동작이 이 안에 끝나지 않으면 실패로 본다(자리 잡기 값)
constexpr int kTickLimit = 400;

// '#' 꽉 찬 칸, '=' 원웨이, '/' 오른쪽이 높은 경사, '\' 왼쪽이 높은 경사, 완만한 경사 'r' 오른쪽이 높은 아래 칸·'R' 위 칸·
// 'l' 왼쪽이 높은 아래 칸·'L' 위 칸, '_' 반칸 블록, 나머지와 지도 밖은 빈칸
struct AsciiGrid {
    std::vector<std::string_view> rows;

    static TileShape Shape(const void* context, int tx, int ty) {
        const AsciiGrid& g = *static_cast<const AsciiGrid*>(context);
        if (ty < 0 || ty >= static_cast<int>(g.rows.size()) || tx < 0 || tx >= static_cast<int>(g.rows[ty].size())) {
            return TileShape::Empty;
        }
        switch (g.rows[ty][tx]) {
            case '#': return TileShape::Solid;
            case '=': return TileShape::OneWay;
            case '/': return TileShape::SlopeUpRight;
            case '\\': return TileShape::SlopeUpLeft;
            case 'r': return TileShape::GentleUpRightLow;
            case 'R': return TileShape::GentleUpRightHigh;
            case 'l': return TileShape::GentleUpLeftLow;
            case 'L': return TileShape::GentleUpLeftHigh;
            case '_': return TileShape::HalfBlock;
            default: return TileShape::Empty;
        }
    }
    TileGrid View() const { return TileGrid(kSize, this, &Shape); }
};

struct Body {
    float x = 0.0f;
    float y = 0.0f;
    float Bottom() const { return y + kH * 0.5f; }
    float Top() const { return y - kH * 0.5f; }
};

Body FeetAt(float x, float bottom) { return {x, bottom - kH * 0.5f}; }

TileMove Move(const TileGrid& grid, Body& b, float dx, float dy, bool stick = false) {
    return framework::MoveBox(grid, b.x, b.y, kW, kH, dx, dy, stick);
}

bool Near(float a, float b) { return std::fabs(a - b) < kEps; }

std::string Num(float v) { return std::to_string(v); }

bool RunFlatMoveTest(std::string& reason) {
    // 떨어지면 바닥 윗면에 서고, 벽에 막히면 면에 붙고, 오르다 천장에 막히면 아랫면에 붙는다
    const AsciiGrid map{{
        "........",
        "...#....",
        "........",
        "........",
        "........",
        "#......#",
        "########",
    }};
    const TileGrid grid = map.View();
    const float floorTop = 6 * kS;
    Body b = FeetAt(1.5f * kS, floorTop - 26.0f);
    TileMove m;
    for (int t = 0; t < kTickLimit && !m.grounded; ++t) {
        m = Move(grid, b, 0.0f, 2.0f);
    }
    if (!m.grounded || !Near(b.Bottom(), floorTop)) {
        reason = "떨어진 몸통이 바닥 윗면에 서지 않았다: 발 " + Num(b.Bottom());
        return false;
    }
    bool hit = false;
    for (int t = 0; t < kTickLimit && !hit; ++t) {
        m = Move(grid, b, -kWalk, kFall, true);
        hit = m.hitWall;
        if (!m.grounded) {
            reason = "평지를 걷다 바닥을 놓쳤다";
            return false;
        }
    }
    if (!hit || !Near(b.x, kS + kW * 0.5f)) {
        reason = "왼쪽 벽에 막혀 면에 붙지 않았다: x " + Num(b.x);
        return false;
    }
    if (!framework::BlockedBeside(grid, b.x, b.y, kW, kH, -1) || framework::BlockedBeside(grid, b.x, b.y, kW, kH, 1)) {
        reason = "벽에 붙은 몸통의 BlockedBeside 가 틀렸다";
        return false;
    }
    b = FeetAt(3.5f * kS, floorTop);
    m = {};
    for (int t = 0; t < kTickLimit && !m.hitCeiling; ++t) {
        m = Move(grid, b, 0.0f, -3.0f);
    }
    if (!m.hitCeiling || !Near(b.Top(), 2 * kS)) {
        reason = "오르다 막힌 머리가 천장 아랫면에 붙지 않았다: 머리 " + Num(b.Top());
        return false;
    }
    return true;
}

bool RunOneWayTest(std::string& reason) {
    // 원웨이는 아래에서 오르는 몸통을 지나 보내고, 위에서 내려오는 발을 세운다. 발이 윗면보다 아래에서 출발하면(내려가기) 지나간다
    const AsciiGrid map{{
        "........",
        "........",
        "..===...",
        "........",
        "........",
        "########",
    }};
    const TileGrid grid = map.View();
    const float platformTop = 2 * kS;
    Body b = FeetAt(3.5f * kS, 5 * kS);
    for (int t = 0; t < kTickLimit && b.Bottom() > platformTop - 4.0f; ++t) {
        if (Move(grid, b, 0.0f, -3.0f).hitCeiling) {
            reason = "아래에서 오르는 몸통을 원웨이가 막았다";
            return false;
        }
    }
    TileMove m;
    for (int t = 0; t < kTickLimit && !m.grounded; ++t) {
        m = Move(grid, b, 0.0f, 2.0f);
    }
    if (!m.grounded || !Near(b.Bottom(), platformTop)) {
        reason = "위에서 내려온 발이 원웨이 윗면에 서지 않았다: 발 " + Num(b.Bottom());
        return false;
    }
    // 걸으며 내려가면 가로로 옮긴 거리가 발과 윗면 사이보다 커도 다시 올라서지 않는다
    b.y += 1.0f;
    m = {};
    for (int t = 0; t < kTickLimit && !m.grounded; ++t) {
        const float before = b.Bottom();
        m = Move(grid, b, kWalk, 2.0f);
        if (b.Bottom() < before) {
            reason = "내려가던 발이 원웨이 윗면으로 다시 올라섰다: 발 " + Num(b.Bottom());
            return false;
        }
    }
    if (!Near(b.Bottom(), 5 * kS)) {
        reason = "윗면 아래에서 출발한 발이 원웨이를 지나 바닥까지 내려가지 않았다: 발 " + Num(b.Bottom());
        return false;
    }
    return true;
}

// 두 칸 높이 오르막: 바닥(4줄 윗면) → 경사 (4,3) → 경사 (5,2) → 윗단(2줄 윗면)
const AsciiGrid kHill{{
    "..........",
    "..........",
    "...../####",
    "..../#####",
    "##########",
}};

// kHill 에서 발 가운데 x 아래 바닥 높이
float HillFloor(float x) {
    if (x <= 4 * kS) {
        return 4 * kS;
    }
    if (x >= 6 * kS) {
        return 2 * kS;
    }
    return 8 * kS - x;
}

bool RunSlopeWalkTest(std::string& reason) {
    // 경사에서는 발 가운데가 빗면에 붙는다. 오르막 끝에서 윗단 칸에 몸통이 걸쳐도 튀어 오르거나 막히지 않고,
    // 내리막은 직전에 서 있었으면 붙여 두어 틱마다 바닥에 선다
    const TileGrid grid = kHill.View();
    Body b = FeetAt(2.5f * kS, 4 * kS);
    for (int dir : {1, -1}) {
        for (int t = 0; t < kTickLimit; ++t) {
            const float before = b.Bottom();
            const TileMove m = Move(grid, b, kWalk * static_cast<float>(dir), kFall, true);
            const std::string at = (dir > 0 ? "오르막 " : "내리막 ") + std::string("x ") + Num(b.x) + ": ";
            if (m.hitWall || !m.grounded) {
                reason = at + "막혔거나 바닥을 놓쳤다";
                return false;
            }
            if (!Near(b.Bottom(), HillFloor(b.x))) {
                reason = at + "발 " + Num(b.Bottom()) + " (기대 " + Num(HillFloor(b.x)) + ")";
                return false;
            }
            if (std::fabs(b.Bottom() - before) > kWalk + kEps) {
                reason = at + "한 틱에 발이 가로 이동보다 많이 움직였다";
                return false;
            }
            const int column = static_cast<int>(std::floor(b.x / kS));
            const bool slope = column == 4 || column == 5;
            if (m.onSlope != slope || framework::StandingOnSlope(grid, b.x, b.y, kW, kH) != slope) {
                reason = at + "경사 위에 섰는지 틀렸다";
                return false;
            }
            if (dir > 0 ? b.x > 8 * kS : b.x < 2 * kS) {
                break;
            }
        }
    }
    // 발 가운데가 경사에 서 있으면 오르내리는 쪽 모두 벽이 아니다
    b = FeetAt(5.75f * kS, HillFloor(5.75f * kS));
    if (framework::BlockedBeside(grid, b.x, b.y, kW, kH, 1) || framework::BlockedBeside(grid, b.x, b.y, kW, kH, -1)) {
        reason = "경사에 선 몸통 옆을 벽으로 보았다";
        return false;
    }
    // 오르막 끝에서 뛰면 걸쳐 있던 윗단 칸에 밀려나지 않는다
    const float startX = b.x;
    const TileMove jump = Move(grid, b, kWalk, -3.0f);
    if (jump.hitWall || jump.hitCeiling || !Near(b.x, startX + kWalk)) {
        reason = "오르막 끝에서 뛴 몸통이 걸쳐 있던 칸에 막혔다";
        return false;
    }
    return true;
}

bool RunSlopePeakTest(std::string& reason) {
    // 봉우리(오르막 다음 내리막)를 넘는 동안 틱마다 바닥에 서고 발 가운데가 빗면을 따른다
    const AsciiGrid map{{
        "......",
        "......",
        "......",
        "../\\..",
        "######",
    }};
    const TileGrid grid = map.View();
    auto floorAt = [](float x) {
        if (x <= 2 * kS || x >= 4 * kS) {
            return 4 * kS;
        }
        return x <= 3 * kS ? 6 * kS - x : x;
    };
    Body b = FeetAt(1.0f * kS, 4 * kS);
    for (int t = 0; t < kTickLimit && b.x < 5 * kS; ++t) {
        const TileMove m = Move(grid, b, kWalk, kFall, true);
        if (!m.grounded || m.hitWall || !Near(b.Bottom(), floorAt(b.x))) {
            reason = "봉우리 x " + Num(b.x) + " 에서 발 " + Num(b.Bottom()) + " (기대 " + Num(floorAt(b.x)) + ")";
            return false;
        }
    }
    return true;
}

bool RunSlopeWallTest(std::string& reason) {
    // 경사의 높은 쪽 변은 그보다 낮은 몸통에게 벽이다. 높은 쪽 변과 같은 높이에 선 몸통은 경사로 넘어간다
    const AsciiGrid map{{
        "......",
        "......",
        "......",
        "../...",
        "######",
    }};
    const TileGrid grid = map.View();
    Body b = FeetAt(4.5f * kS, 4 * kS);
    bool hit = false;
    for (int t = 0; t < kTickLimit && !hit; ++t) {
        hit = Move(grid, b, -kWalk, kFall, true).hitWall;
    }
    if (!hit || !Near(b.x, 3 * kS + kW * 0.5f) || !framework::BlockedBeside(grid, b.x, b.y, kW, kH, -1)) {
        reason = "경사의 높은 쪽 변에 막혀 면에 붙지 않았다: x " + Num(b.x);
        return false;
    }
    const AsciiGrid ledge{{
        "......",
        "......",
        "......",
        "../##.",
        "######",
    }};
    const TileGrid ledgeGrid = ledge.View();
    b = FeetAt(4.0f * kS, 3 * kS);
    for (int t = 0; t < kTickLimit && b.x > 2.5f * kS; ++t) {
        const TileMove m = Move(ledgeGrid, b, -kWalk, kFall, true);
        if (m.hitWall || !m.grounded) {
            reason = "높은 쪽 변과 같은 높이에서 경사로 넘어가다 막혔거나 바닥을 놓쳤다: x " + Num(b.x);
            return false;
        }
    }
    if (!Near(b.Bottom(), 6 * kS - b.x)) {
        reason = "경사로 넘어간 뒤 발이 빗면에 있지 않다: 발 " + Num(b.Bottom());
        return false;
    }
    return true;
}

bool RunSlopeCeilingTest(std::string& reason) {
    // 경사 칸의 아랫변은 아래에서 오르는 머리를 막는다
    const AsciiGrid map{{
        "......",
        "../...",
        "......",
        "......",
        "######",
    }};
    const TileGrid grid = map.View();
    Body b = FeetAt(2.5f * kS, 4 * kS);
    TileMove m;
    for (int t = 0; t < kTickLimit && !m.hitCeiling; ++t) {
        m = Move(grid, b, 0.0f, -3.0f);
    }
    if (!m.hitCeiling || !Near(b.Top(), 2 * kS)) {
        reason = "경사 칸 아랫변이 머리를 막지 않았다: 머리 " + Num(b.Top());
        return false;
    }
    return true;
}

bool RunShapeQueryTest(std::string& reason) {
    // OverlapsSolid 는 경사의 고체 삼각형만 고체로 보고, FindFloorUnder 는 구간 아래 가장 높은 바닥을 준다
    const AsciiGrid map{{
        "......",
        "......",
        "......",
        "../#=.",
        "###...",
    }};
    const TileGrid grid = map.View();
    struct Case {
        float left, top, w, h;
        bool expect;
        const char* what;
    };
    // 경사 (2,3): 칸 x 32..48, y 48..64, 빗면 y = 96 - x
    const Case cases[] = {
        {33.0f, 40.0f, 4.0f, 8.0f, false, "빗면 위 빈 곳"},
        {44.0f, 46.0f, 4.0f, 6.0f, true, "빗면 아래 고체 삼각형"},
        {33.0f, 49.0f, 2.0f, 2.0f, false, "경사 칸 왼쪽 위 빈 삼각형"},
        {50.0f, 50.0f, 4.0f, 4.0f, true, "꽉 찬 칸"},
        {66.0f, 50.0f, 4.0f, 4.0f, false, "원웨이"},
    };
    for (const Case& c : cases) {
        if (framework::OverlapsSolid(grid, c.left, c.top, c.w, c.h) != c.expect) {
            reason = std::string("OverlapsSolid 가 틀렸다: ") + c.what;
            return false;
        }
    }
    float floorY = 0.0f;
    if (!framework::FindFloorUnder(grid, 40.0f, 41.0f, 50.0f, 60.0f, floorY) || !Near(floorY, 96.0f - 41.0f)) {
        reason = "FindFloorUnder 가 경사 구간의 가장 높은 빗면 점을 주지 않았다";
        return false;
    }
    if (!framework::FindFloorUnder(grid, 66.0f, 67.0f, 40.0f, 50.0f, floorY) || !Near(floorY, 3 * kS)) {
        reason = "FindFloorUnder 가 원웨이 윗면을 주지 않았다";
        return false;
    }
    if (framework::FindFloorUnder(grid, 82.0f, 83.0f, 40.0f, 60.0f, floorY)) {
        reason = "바닥이 없는 구간에서 FindFloorUnder 가 바닥을 찾았다";
        return false;
    }
    // BoxFits: 경사에 선 몸통은 아래 모서리가 빗면에 묻혀도 들어가고, 빗면이나 바닥 아래로 내려간 몸통은 들어가지 않는다
    const Body onSlope = FeetAt(40.0f, 96.0f - 40.0f);
    const Body sunk = FeetAt(40.0f, 96.0f - 40.0f + 2.0f);
    const Body onFloor = FeetAt(12.0f, 4 * kS);
    const Body inFloor = FeetAt(12.0f, 4 * kS + 2.0f);
    if (!framework::BoxFits(grid, onSlope.x, onSlope.y, kW, kH) || framework::BoxFits(grid, sunk.x, sunk.y, kW, kH) ||
        !framework::BoxFits(grid, onFloor.x, onFloor.y, kW, kH) || framework::BoxFits(grid, inFloor.x, inFloor.y, kW, kH)) {
        reason = "BoxFits 가 틀렸다";
        return false;
    }
    return true;
}

// 원 탄 판정: 꽉 찬 칸은 가장 가까운 점, 경사는 빗면까지의 수직 거리로 본다. 원웨이와 맞닿기만 한 원은 겹치지 않는다
bool RunCircleOverlapTest(std::string& reason) {
    const AsciiGrid map{{
        "......",
        "......",
        "......",
        "../#=.",
        "###...",
    }};
    const TileGrid grid = map.View();
    // 경사 (2,3): 칸 x 32..48, y 48..64, 빗면 x + y = 96. 꽉 찬 칸 (3,3) 의 오른쪽 위 모서리는 (64, 48)
    const float slopeGap = 4.0f / std::sqrt(2.0f);  // (40, 52) 에서 빗면까지 수직 거리
    struct Case {
        float cx, cy, r;
        bool expect;
        const char* what;
    };
    const Case cases[] = {
        {40.0f, 52.0f, slopeGap - 0.2f, false, "빗면 위 빈 곳의 원"},
        {40.0f, 52.0f, slopeGap + 0.2f, true, "빗면에 걸친 원"},
        {44.0f, 60.0f, 0.5f, true, "고체 삼각형 안의 원"},
        {34.0f, 50.0f, 1.0f, false, "경사 칸 왼쪽 위 빈 삼각형의 원"},
        {66.5f, 45.5f, 3.0f, false, "꽉 찬 칸 모서리 바깥 대각선의 원"},
        {65.5f, 46.5f, 3.0f, true, "꽉 찬 칸 모서리에 걸친 원"},
        {72.0f, 50.0f, 3.0f, false, "원웨이 위의 원"},
        {8.0f, 61.0f, 3.0f, false, "바닥에 맞닿은 원"},
        {8.0f, 62.0f, 3.0f, true, "바닥에 걸친 원"},
    };
    for (const Case& c : cases) {
        if (framework::OverlapsSolidCircle(grid, c.cx, c.cy, c.r) != c.expect) {
            reason = std::string("OverlapsSolidCircle 이 틀렸다: ") + c.what;
            return false;
        }
    }
    return true;
}

// 레이캐스트 지도. (7,1) 꽉 찬 칸, (3,3) 원웨이, (4,4) 오른쪽이 높은 경사, (5,4) 왼쪽이 높은 경사, (9,4) 꽉 찬 칸, 5줄 바닥
const AsciiGrid kRayMap{{
    "..........",
    ".......#..",
    "..........",
    "...=......",
    "..../\\...#",
    "##########",
}};

// 점이 고체 안(꽉 찬 칸, 경사 칸 빗면 아래)인지. 경사 칸은 두 변 높이(반칸 수)를 이은 직선으로 따로 계산해 레이캐스트와 견준다
bool InsideSolid(const AsciiGrid& map, float x, float y) {
    const int tx = static_cast<int>(std::floor(x / kS));
    const int ty = static_cast<int>(std::floor(y / kS));
    const TileShape shape = AsciiGrid::Shape(&map, tx, ty);
    if (shape == TileShape::Solid) {
        return true;
    }
    if (!framework::IsSlope(shape)) {
        return false;
    }
    const framework::SlopeEdges e = framework::SlopeEdgesOf(shape);
    const float u = (x - static_cast<float>(tx) * kS) / kS;
    const float height = (static_cast<float>(e.left) + static_cast<float>(e.right - e.left) * u) * kS * 0.5f;
    return y > static_cast<float>(ty + 1) * kS - height;
}

// 정해진 순서의 의사 난수 선분을 촘촘한 점 표본과 견준다. 표본이 처음 고체 안에 든 곳과 레이캐스트가 닿은 곳이 표본 간격 안에서 같아야 한다
bool RaysMatchSamples(const AsciiGrid& map, float width, float height, std::string& reason) {
    const TileGrid grid = map.View();
    uint32_t seed = 12345u;
    const auto next = [&seed](float range) {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<float>(seed >> 8) / static_cast<float>(1u << 24) * range;
    };
    constexpr int kRays = 300;      // 자리 잡기 값
    constexpr int kSamples = 20000;  // 자리 잡기 값
    for (int i = 0; i < kRays; ++i) {
        const float x0 = next(width);
        const float y0 = next(height);
        const float x1 = next(width);
        const float y1 = next(height);
        float sampled = -1.0f;
        for (int s = 0; s <= kSamples && sampled < 0.0f; ++s) {
            const float t = static_cast<float>(s) / static_cast<float>(kSamples);
            if (InsideSolid(map, x0 + (x1 - x0) * t, y0 + (y1 - y0) * t)) {
                sampled = t;
            }
        }
        framework::TileRayHit hit;
        const bool got = framework::RaycastSolid(grid, x0, y0, x1, y1, hit);
        const float step = 1.0f / static_cast<float>(kSamples);
        if (got != (sampled >= 0.0f) || (got && !(hit.t <= sampled + 1e-4f && hit.t >= sampled - step - 1e-4f))) {
            reason = "RaycastSolid 가 점 표본과 다르다: (" + Num(x0) + ", " + Num(y0) + ") -> (" + Num(x1) + ", " + Num(y1) +
                     ") 레이캐스트 " + (got ? Num(hit.t) : std::string("없음")) + ", 표본 " + Num(sampled);
            return false;
        }
    }
    return true;
}

bool RunRaycastTest(std::string& reason) {
    const TileGrid grid = kRayMap.View();
    constexpr float kD = 0.70710678f;
    struct Case {
        float x0, y0, x1, y1;
        bool expect;
        float hx, hy, nx, ny;
        const char* what;
    };
    const Case cases[] = {
        {8, 24, 150, 24, true, 112, 24, -1, 0, "오른쪽으로 가다 꽉 찬 칸 왼쪽 면"},
        {150, 24, 8, 24, true, 128, 24, 1, 0, "왼쪽으로 가다 꽉 찬 칸 오른쪽 면"},
        {8, 8, 8, 150, true, 8, 80, 0, -1, "아래로 가다 바닥"},
        {56, 8, 56, 150, true, 56, 80, 0, -1, "원웨이를 지나 바닥"},
        {68, 8, 68, 150, true, 68, 76, -kD, -kD, "아래로 가다 오른쪽이 높은 경사 빗면"},
        {84, 8, 84, 150, true, 84, 68, kD, -kD, "아래로 가다 왼쪽이 높은 경사 빗면"},
        {8, 72, 150, 72, true, 72, 72, -kD, -kD, "오른쪽으로 가다 경사 낮은 쪽에서 빗면"},
        {140, 72, 8, 72, true, 88, 72, kD, -kD, "왼쪽으로 가다 경사 낮은 쪽에서 빗면"},
        {70, 40, 90, 80, true, 84, 68, kD, -kD, "비스듬히 내려가다 왼쪽이 높은 경사 빗면"},
        {150, 72, 8, 72, true, 150, 72, 0, 0, "꽉 찬 칸 안에서 시작"},
        {78, 78, 8, 78, true, 78, 78, 0, 0, "경사 고체 삼각형 안에서 시작"},
        {8, 8, 40, 40, false, 0, 0, 0, 0, "빈칸만 지나는 대각선"},
        {8, 24, 112, 24, false, 0, 0, 0, 0, "꽉 찬 칸 면에서 끝나는 선분"},
        {8, 80, 150, 80, false, 0, 0, 0, 0, "바닥 윗면을 따라가는 선분"},
        {112, 8, 112, 40, false, 0, 0, 0, 0, "꽉 찬 칸 옆면을 따라가는 선분"},
    };
    for (const Case& c : cases) {
        framework::TileRayHit hit;
        const bool got = framework::RaycastSolid(grid, c.x0, c.y0, c.x1, c.y1, hit);
        if (got != c.expect) {
            reason = std::string("RaycastSolid 가 ") + (got ? "닿았다고 했다: " : "닿지 않았다고 했다: ") + c.what;
            return false;
        }
        if (got && (!Near(hit.x, c.hx) || !Near(hit.y, c.hy) || !Near(hit.normalX, c.nx) || !Near(hit.normalY, c.ny) ||
                    !Near(hit.x, c.x0 + (c.x1 - c.x0) * hit.t) || !Near(hit.y, c.y0 + (c.y1 - c.y0) * hit.t))) {
            reason = std::string("RaycastSolid 결과가 틀렸다: ") + c.what + " (" + Num(hit.x) + ", " + Num(hit.y) + ") 면 (" +
                     Num(hit.normalX) + ", " + Num(hit.normalY) + ")";
            return false;
        }
    }
    if (!RaysMatchSamples(kRayMap, 10.0f * kS, 6.0f * kS, reason)) {
        return false;
    }
    if (!framework::LineOfSight(grid, 8.0f, 40.0f, 150.0f, 40.0f) || framework::LineOfSight(grid, 8.0f, 24.0f, 150.0f, 24.0f)) {
        reason = "LineOfSight 가 틀렸다";
        return false;
    }
    return true;
}

// [left, right) × [top, bottom) 칸만 비어 있고 나머지는 모두 꽉 찬 칸인 방
struct OpenBox {
    int left, right, top, bottom;

    static TileShape Shape(const void* context, int tx, int ty) {
        const OpenBox& b = *static_cast<const OpenBox*>(context);
        return tx >= b.left && tx < b.right && ty >= b.top && ty < b.bottom ? TileShape::Empty : TileShape::Solid;
    }
    TileGrid View() const { return TileGrid(kSize, this, &Shape); }
};

// 칸 경계에 정확히 끝나는 선분은 길이·시작점·방향과 상관없이 그 너머 꽉 찬 칸에 닿지 않고, 조금 더 뻗으면 그 면에서 닿는다.
// 지나는 칸이 많아도 다음 경계의 t 가 끝점(t = 1)을 앞질러 옆 칸으로 넘어가지 않아야 한다
bool RunRaycastBoundaryEndTest(std::string& reason) {
    constexpr int kSpans[] = {6, 17, 40, 97, 250};  // 방의 빈 칸 수(자리 잡기 값)
    constexpr int kStarts = 64;
    constexpr float kPast = 0.01f;
    const auto check = [&](const TileGrid& grid, float x0, float y0, float x1, float y1, bool expect, float hx, float hy, float nx,
                           float ny, const char* what) {
        framework::TileRayHit hit;
        const bool got = framework::RaycastSolid(grid, x0, y0, x1, y1, hit);
        if (got == expect && (!got || (Near(hit.x, hx) && Near(hit.y, hy) && hit.normalX == nx && hit.normalY == ny))) {
            return true;
        }
        reason = std::string(what) + ": (" + Num(x0) + ", " + Num(y0) + ") -> (" + Num(x1) + ", " + Num(y1) + ") 가 " +
                 (got ? "(" + Num(hit.x) + ", " + Num(hit.y) + ") 에서 닿았다" : std::string("닿지 않았다"));
        return false;
    };
    for (int span : kSpans) {
        const OpenBox box{1, 1 + span, 1, 1 + span};
        const TileGrid grid = box.View();
        const float lo = static_cast<float>(box.left) * kS;
        const float hi = static_cast<float>(box.right) * kS;
        for (int i = 0; i < kStarts; ++i) {
            // 시작점은 방 안쪽 두 칸 안의 여러 소수 자리이고, 가로 선분의 높이·세로 선분의 x 는 칸 경계가 아니다
            const float a = lo + 0.37f + 0.4931f * static_cast<float>(i);
            const float b = hi - 0.37f - 0.4931f * static_cast<float>(i);
            const float m = lo + 5.3f + 0.1f * static_cast<float>(i);
            const float mid = (lo + hi) * 0.5f + 0.3f;
            if (!check(grid, a, m, hi, m, false, 0, 0, 0, 0, "오른쪽 면에서 끝나는 선분") ||
                !check(grid, a, m, hi + kPast, m, true, hi, m, -1, 0, "오른쪽 면을 조금 넘는 선분") ||
                !check(grid, b, m, lo, m, false, 0, 0, 0, 0, "왼쪽 면에서 끝나는 선분") ||
                !check(grid, b, m, lo - kPast, m, true, lo, m, 1, 0, "왼쪽 면을 조금 넘는 선분") ||
                !check(grid, m, a, m, hi, false, 0, 0, 0, 0, "바닥 면에서 끝나는 선분") ||
                !check(grid, m, a, m, hi + kPast, true, m, hi, 0, -1, "바닥 면을 조금 넘는 선분") ||
                !check(grid, m, b, m, lo, false, 0, 0, 0, 0, "천장 면에서 끝나는 선분") ||
                !check(grid, m, b, m, lo - kPast, true, m, lo, 0, 1, "천장 면을 조금 넘는 선분") ||
                !check(grid, a, m, hi, mid, false, 0, 0, 0, 0, "오른쪽 면에서 끝나는 비스듬한 선분") ||
                !check(grid, m, b, mid, lo, false, 0, 0, 0, 0, "천장 면에서 끝나는 비스듬한 선분")) {
                return false;
            }
        }
    }
    return true;
}

// 완만한 경사 언덕: 바닥(4줄 윗면) → (3,3) 아래 칸 → (4,3) 반칸 블록 → (5,3) 위 칸 → (6,2) 아래 칸 → (7,2) 위 칸 → 윗단(2줄 윗면)
const AsciiGrid kGentleHill{{
    "............",
    "............",
    "......rR####",
    "...r_R######",
    "############",
}};

// kGentleHill 에서 발 가운데 x 아래 바닥 높이. 완만한 경사는 가로 2픽셀에 1픽셀 오른다
float GentleHillFloor(float x) {
    if (x <= 3 * kS) {
        return 4 * kS;
    }
    if (x <= 4 * kS) {
        return 4 * kS - (x - 3 * kS) * 0.5f;
    }
    if (x <= 5 * kS) {
        return 3.5f * kS;
    }
    if (x <= 8 * kS) {
        return 3.5f * kS - (x - 5 * kS) * 0.5f;
    }
    return 2 * kS;
}

bool RunGentleSlopeWalkTest(std::string& reason) {
    // 완만한 경사와 반칸 블록으로 이은 언덕을 오르내리는 동안 막히지 않고 틱마다 바닥에 서며, 발 가운데가 빗면(반칸 윗면)을 따른다.
    // 반칸 변끼리 맞닿은 곳과 위 칸에서 윗단으로 넘어가는 곳에서 걸리지 않는다
    const TileGrid grid = kGentleHill.View();
    Body b = FeetAt(1.5f * kS, 4 * kS);
    for (int dir : {1, -1}) {
        for (int t = 0; t < kTickLimit; ++t) {
            const float before = b.Bottom();
            const TileMove m = Move(grid, b, kWalk * static_cast<float>(dir), kFall, true);
            const std::string at = (dir > 0 ? "오르막 " : "내리막 ") + std::string("x ") + Num(b.x) + ": ";
            if (m.hitWall || !m.grounded) {
                reason = at + "막혔거나 바닥을 놓쳤다";
                return false;
            }
            if (!Near(b.Bottom(), GentleHillFloor(b.x))) {
                reason = at + "발 " + Num(b.Bottom()) + " (기대 " + Num(GentleHillFloor(b.x)) + ")";
                return false;
            }
            if (std::fabs(b.Bottom() - before) > kWalk * 0.5f + kEps) {
                reason = at + "한 틱에 발이 가로 이동의 반보다 많이 움직였다";
                return false;
            }
            const int column = static_cast<int>(std::floor(b.x / kS));
            const bool slope = column >= 3 && column <= 7;
            if (m.onSlope != slope || framework::StandingOnSlope(grid, b.x, b.y, kW, kH) != slope) {
                reason = at + "경사 위에 섰는지 틀렸다";
                return false;
            }
            if (dir > 0 ? b.x > 10 * kS : b.x < 1.5f * kS) {
                break;
            }
        }
    }
    // 완만한 경사에 선 몸통 옆은 오르내리는 쪽 모두 벽이 아니다
    b = FeetAt(7.75f * kS, GentleHillFloor(7.75f * kS));
    if (framework::BlockedBeside(grid, b.x, b.y, kW, kH, 1) || framework::BlockedBeside(grid, b.x, b.y, kW, kH, -1)) {
        reason = "완만한 경사에 선 몸통 옆을 벽으로 보았다";
        return false;
    }
    return true;
}

bool RunHalfBlockTest(std::string& reason) {
    // 반칸 블록의 옆면(반칸 턱)은 바닥에 선 몸통을 막는다. 위로 떨어진 몸통은 반칸 윗면에 서고, 걸어 나가면 바닥으로 떨어진다
    const AsciiGrid map{{
        "......",
        "......",
        "......",
        ".._...",
        "######",
    }};
    const TileGrid grid = map.View();
    for (int dir : {-1, 1}) {
        Body b = FeetAt(dir < 0 ? 4.5f * kS : 0.5f * kS, 4 * kS);
        bool hit = false;
        for (int t = 0; t < kTickLimit && !hit; ++t) {
            hit = Move(grid, b, kWalk * static_cast<float>(dir), kFall, true).hitWall;
        }
        const float faceX = dir < 0 ? 3 * kS + kW * 0.5f : 2 * kS - kW * 0.5f;
        if (!hit || !Near(b.x, faceX) || !framework::BlockedBeside(grid, b.x, b.y, kW, kH, dir) ||
            !Near(b.Bottom(), 4 * kS)) {
            reason = std::string(dir < 0 ? "오른쪽" : "왼쪽") + "에서 반칸 턱에 막혀 면에 붙지 않았다: x " + Num(b.x);
            return false;
        }
    }
    Body b = FeetAt(2.5f * kS, 2 * kS);
    TileMove m;
    for (int t = 0; t < kTickLimit && !m.grounded; ++t) {
        m = Move(grid, b, 0.0f, 2.0f);
    }
    if (!m.grounded || !m.onSlope || !Near(b.Bottom(), 3.5f * kS) ||
        !framework::StandingOnSlope(grid, b.x, b.y, kW, kH)) {
        reason = "떨어진 몸통이 반칸 윗면에 서지 않았다: 발 " + Num(b.Bottom());
        return false;
    }
    if (framework::BlockedBeside(grid, b.x, b.y, kW, kH, 1) || framework::BlockedBeside(grid, b.x, b.y, kW, kH, -1) ||
        !framework::BoxFits(grid, b.x, b.y, kW, kH)) {
        reason = "반칸 윗면에 선 몸통 옆을 벽으로 보았거나 그 자리에 들어가지 않는다고 했다";
        return false;
    }
    for (int t = 0; t < kTickLimit && b.x < 4.5f * kS; ++t) {
        m = Move(grid, b, kWalk, kFall, true);
        if (m.hitWall) {
            reason = "반칸 윗면에서 걸어 나가다 막혔다";
            return false;
        }
    }
    for (int t = 0; t < kTickLimit && !m.grounded; ++t) {
        m = Move(grid, b, 0.0f, 2.0f);
    }
    if (!Near(b.Bottom(), 4 * kS)) {
        reason = "반칸 윗면에서 걸어 나간 몸통이 바닥에 서지 않았다: 발 " + Num(b.Bottom());
        return false;
    }
    return true;
}

bool RunGentleEdgeWallTest(std::string& reason) {
    // 완만한 경사 칸의 변은 그 높이까지 벽이다: 아래 칸의 반칸 변은 바닥에 선 몸통을 막고, 위 칸의 높은 쪽 변은 칸 높이 전체가 막는다
    const AsciiGrid map{{
        "........",
        "........",
        "........",
        "..r..R..",
        "########",
    }};
    const TileGrid grid = map.View();
    Body b = FeetAt(4.0f * kS, 4 * kS);
    bool hit = false;
    for (int t = 0; t < kTickLimit && !hit; ++t) {
        hit = Move(grid, b, -kWalk, kFall, true).hitWall;
    }
    if (!hit || !Near(b.x, 3 * kS + kW * 0.5f)) {
        reason = "아래 칸의 반칸 변에 막혀 면에 붙지 않았다: x " + Num(b.x);
        return false;
    }
    b = FeetAt(7.0f * kS, 4 * kS);
    hit = false;
    for (int t = 0; t < kTickLimit && !hit; ++t) {
        hit = Move(grid, b, -kWalk, kFall, true).hitWall;
    }
    if (!hit || !Near(b.x, 6 * kS + kW * 0.5f)) {
        reason = "위 칸의 높은 쪽 변에 막혀 면에 붙지 않았다: x " + Num(b.x);
        return false;
    }
    return true;
}

bool RunGentleJoinedTest(std::string& reason) {
    // 완만한 경사 칸의 반칸 변은 같은 높이 변과 맞닿아야 한다. 반칸 블록은 혼자 놓아도 되고, 다른 모양은 늘 참이다
    const AsciiGrid map{{"rR.r_R.Ll.r..R.lL._.#R"}};
    const TileGrid grid = map.View();
    const std::string_view expect = "yyyyyyyyyynyynynnyyyyn";
    for (int tx = 0; tx < static_cast<int>(expect.size()); ++tx) {
        if (framework::GentleSlopeJoined(grid, tx, 0) != (expect[static_cast<size_t>(tx)] == 'y')) {
            reason = "GentleSlopeJoined 가 " + std::to_string(tx) + "번 칸 '" + std::string(1, map.rows[0][static_cast<size_t>(tx)]) +
                     "' 에서 틀렸다";
            return false;
        }
    }
    return true;
}

bool RunStandingSlopeDyTest(std::string& reason) {
    // 발 가운데가 선 빗면의 기울기는 그 빗면을 가로 1픽셀 옮겼을 때 바뀌는 높이와 같다. 평지·반칸 블록 위와 공중은 0 이다
    const AsciiGrid map{{
        "..........",
        "/\\rRLl_#..",
        "##########",
    }};
    const TileGrid grid = map.View();
    for (int tx = 0; tx < 8; ++tx) {
        const TileShape shape = map.Shape(&map, tx, 1);
        for (const float u : {3.25f, 8.0f, 12.5f}) {
            const float x = static_cast<float>(tx * kSize) + u;
            const float surface = shape == TileShape::Solid ? static_cast<float>(kSize)
                                                            : framework::SlopeSurfaceY(grid, shape, tx, 1, x);
            const float expect = shape == TileShape::Solid ? 0.0f
                                                           : framework::SlopeSurfaceY(grid, shape, tx, 1, x + 1.0f) - surface;
            const Body b = FeetAt(x, surface);
            if (!Near(framework::StandingSlopeDy(grid, b.x, b.y, kW, kH), expect)) {
                reason = "칸 " + std::to_string(tx) + " 위 x " + Num(x) + " 의 기울기가 " +
                         Num(framework::StandingSlopeDy(grid, b.x, b.y, kW, kH)) + " 이다(기대 " + Num(expect) + ")";
                return false;
            }
            const Body air = FeetAt(x, surface - 3.0f);
            if (framework::StandingSlopeDy(grid, air.x, air.y, kW, kH) != 0.0f) {
                reason = "빗면 위 공중의 기울기가 0 이 아니다: 칸 " + std::to_string(tx);
                return false;
            }
        }
    }
    return true;
}

bool RunGentleShapeQueryTest(std::string& reason) {
    // 완만한 경사와 반칸 블록의 고체는 빗면(윗면) 아래다. 사각형·원 겹침, 바닥 찾기, 레이캐스트 법선을 본다
    const AsciiGrid map{{
        "..........",
        "....._....",
        "..........",
        "..rR..Ll..",
        "..........",
        "##########",
    }};
    const TileGrid grid = map.View();
    // 아래 칸 (2,3): 칸 x 32..48, y 48..64, 빗면 y = 64 - (x - 32) / 2. 반칸 블록 (5,1): 칸 x 80..96, 윗면 y 24
    struct RectCase {
        float left, top, w, h;
        bool expect;
        const char* what;
    };
    const RectCase rects[] = {
        {40.0f, 54.0f, 2.0f, 2.0f, false, "완만한 경사 빗면 위"},
        {40.0f, 60.0f, 2.0f, 2.0f, true, "완만한 경사 빗면 아래"},
        {82.0f, 20.0f, 4.0f, 3.9f, false, "반칸 블록 윗면 위"},
        {82.0f, 20.0f, 4.0f, 4.1f, true, "반칸 블록 윗면에 걸친 사각형"},
    };
    for (const RectCase& c : rects) {
        if (framework::OverlapsSolid(grid, c.left, c.top, c.w, c.h) != c.expect) {
            reason = std::string("OverlapsSolid 가 틀렸다: ") + c.what;
            return false;
        }
    }
    const float slopeGap = 4.0f / std::sqrt(1.25f);  // (40, 56) 에서 완만한 빗면까지 수직 거리
    struct CircleCase {
        float cx, cy, r;
        bool expect;
        const char* what;
    };
    const CircleCase circles[] = {
        {40.0f, 56.0f, slopeGap - 0.2f, false, "완만한 빗면 위의 원"},
        {40.0f, 56.0f, slopeGap + 0.2f, true, "완만한 빗면에 걸친 원"},
        {88.0f, 21.0f, 2.9f, false, "반칸 윗면 위의 원"},
        {88.0f, 21.0f, 3.1f, true, "반칸 윗면에 걸친 원"},
        {77.0f, 28.0f, 2.9f, false, "반칸 옆면 바깥의 원"},
        {77.0f, 28.0f, 3.1f, true, "반칸 옆면에 걸친 원"},
        {77.0f, 21.0f, 4.1f, false, "반칸 모서리 바깥 대각선의 원"},
        {77.0f, 21.0f, 4.4f, true, "반칸 모서리에 걸친 원"},
    };
    for (const CircleCase& c : circles) {
        if (framework::OverlapsSolidCircle(grid, c.cx, c.cy, c.r) != c.expect) {
            reason = std::string("OverlapsSolidCircle 이 틀렸다: ") + c.what;
            return false;
        }
    }
    float floorY = 0.0f;
    if (!framework::FindFloorUnder(grid, 40.0f, 41.0f, 50.0f, 62.0f, floorY) || !Near(floorY, 64.0f - 4.5f)) {
        reason = "FindFloorUnder 가 완만한 경사 구간의 가장 높은 빗면 점을 주지 않았다";
        return false;
    }
    // BoxFits: 완만한 경사에 선 몸통은 아래 모서리가 기울기만큼 묻혀도 들어가고, 더 내려가면 들어가지 않는다
    const Body onSlope = FeetAt(40.0f, 60.0f);
    const Body sunk = FeetAt(40.0f, 61.0f);
    if (!framework::BoxFits(grid, onSlope.x, onSlope.y, kW, kH) || framework::BoxFits(grid, sunk.x, sunk.y, kW, kH)) {
        reason = "완만한 경사에서 BoxFits 가 틀렸다";
        return false;
    }
    const float n = 1.0f / std::sqrt(1.25f);
    struct RayCase {
        float x0, y0, x1, y1;
        float hx, hy, nx, ny;
        const char* what;
    };
    const RayCase rays[] = {
        {40, 8, 40, 150, 40, 60, -0.5f * n, -n, "아래로 가다 오른쪽이 높은 완만한 빗면"},
        {120, 8, 120, 150, 120, 60, 0.5f * n, -n, "아래로 가다 왼쪽이 높은 완만한 빗면"},
        {88, 2, 88, 150, 88, 24, 0, -1, "아래로 가다 반칸 윗면"},
        {8, 28, 150, 28, 80, 28, -1, 0, "오른쪽으로 가다 반칸 옆면"},
    };
    for (const RayCase& c : rays) {
        framework::TileRayHit hit;
        if (!framework::RaycastSolid(grid, c.x0, c.y0, c.x1, c.y1, hit) || !Near(hit.x, c.hx) || !Near(hit.y, c.hy) ||
            !Near(hit.normalX, c.nx) || !Near(hit.normalY, c.ny)) {
            reason = std::string("RaycastSolid 결과가 틀렸다: ") + c.what;
            return false;
        }
    }
    framework::TileRayHit hit;
    if (framework::RaycastSolid(grid, 8.0f, 20.0f, 150.0f, 20.0f, hit)) {
        reason = "반칸 블록 윗면 위를 지나는 선분이 닿았다";
        return false;
    }
    return RaysMatchSamples(map, 10.0f * kS, 6.0f * kS, reason);
}

// 내리막길 아래에 반칸 블록(_)이나 1칸 벽(#)이 있을 때 뚫고 지나가지 않고 벽에 막혀야 한다
bool RunDownhillFootWallTest(std::string& reason) {
    const auto check = [&](const AsciiGrid& map, float dx, const char* what) {
        const TileGrid grid = map.View();
        float x = 5.0f * kS + 6.5f;
        float y = 2.0f * kS - 6.5f - kH * 0.5f;
        for (int t = 0; t < 12; ++t) {
            const framework::TileMove move = framework::MoveBox(grid, x, y, kW, kH, dx, 2.0f, true);
            if (x < 5.0f * kS + kW * 0.5f - 1e-3f) {
                reason = std::string(what) + ": 내리막 아래 벽을 뚫고 들어갔다 (x=" + Num(x) + ")";
                return false;
            }
            if (move.hitWall) {
                return true;
            }
        }
        reason = std::string(what) + ": 벽에 닿지 않았다 (x=" + Num(x) + ")";
        return false;
    };
    const AsciiGrid halfMap{{"........", "...._/..", "########"}};
    const AsciiGrid solidMap{{"........", "....#/..", "########"}};
    if (!check(halfMap, -1.5f, "걷기+반칸 블록") || !check(solidMap, -3.0f, "대시+1칸 벽")) {
        return false;
    }
    if (!framework::BlockedBeside(halfMap.View(), 5.0f * kS + kW * 0.5f, 2.0f * kS - 1.5f - kH * 0.5f, kW, kH, -1)) {
        reason = "BlockedBeside 가 내리막 아래 반칸 블록을 막지 못했다";
        return false;
    }
    return true;
}

}  // namespace

void RunTileCollisionTests(int& passed, int& failed) {
    RunTest("TileCollision/flat_move", RunFlatMoveTest, passed, failed);
    RunTest("TileCollision/one_way", RunOneWayTest, passed, failed);
    RunTest("TileCollision/slope_walk", RunSlopeWalkTest, passed, failed);
    RunTest("TileCollision/slope_peak", RunSlopePeakTest, passed, failed);
    RunTest("TileCollision/slope_wall", RunSlopeWallTest, passed, failed);
    RunTest("TileCollision/slope_ceiling", RunSlopeCeilingTest, passed, failed);
    RunTest("TileCollision/shape_query", RunShapeQueryTest, passed, failed);
    RunTest("TileCollision/circle_overlap", RunCircleOverlapTest, passed, failed);
    RunTest("TileCollision/raycast", RunRaycastTest, passed, failed);
    RunTest("TileCollision/raycast_boundary_end", RunRaycastBoundaryEndTest, passed, failed);
    RunTest("TileCollision/gentle_slope_walk", RunGentleSlopeWalkTest, passed, failed);
    RunTest("TileCollision/half_block", RunHalfBlockTest, passed, failed);
    RunTest("TileCollision/gentle_edge_wall", RunGentleEdgeWallTest, passed, failed);
    RunTest("TileCollision/gentle_joined", RunGentleJoinedTest, passed, failed);
    RunTest("TileCollision/gentle_shape_query", RunGentleShapeQueryTest, passed, failed);
    RunTest("TileCollision/standing_slope_dy", RunStandingSlopeDyTest, passed, failed);
    RunTest("TileCollision/downhill_foot_wall", RunDownhillFootWallTest, passed, failed);
}
