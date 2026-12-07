// 타일 격자 충돌 헤드리스 테스트. 글자 지도로 만든 격자에서 framework::MoveBox 의 착지·벽·천장·원웨이, 45도 경사 오르내리기
// (발 가운데 높이, 경사 끝과 평지가 이어진 곳에서 튀지 않기, 내리막 붙여 두기), 노출된 경사 벽, 경사 아랫면 머리 막기와
// OverlapsSolid·FindFloorUnder·StandingOnSlope·BlockedBeside 를 확인한다. 기대값은 칸 크기와 지도에서 계산한다

#include <cmath>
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

// '#' 꽉 찬 칸, '=' 원웨이, '/' 오른쪽이 높은 경사, '\' 왼쪽이 높은 경사, 나머지와 지도 밖은 빈칸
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

}  // namespace

void RunTileCollisionTests(int& passed, int& failed) {
    RunTest("TileCollision/flat_move", RunFlatMoveTest, passed, failed);
    RunTest("TileCollision/one_way", RunOneWayTest, passed, failed);
    RunTest("TileCollision/slope_walk", RunSlopeWalkTest, passed, failed);
    RunTest("TileCollision/slope_peak", RunSlopePeakTest, passed, failed);
    RunTest("TileCollision/slope_wall", RunSlopeWallTest, passed, failed);
    RunTest("TileCollision/slope_ceiling", RunSlopeCeilingTest, passed, failed);
    RunTest("TileCollision/shape_query", RunShapeQueryTest, passed, failed);
}
