#include "Framework/TileCollision.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "Framework/WorldSpace.h"

namespace framework {

namespace {

int TileOf(const TileGrid& grid, float world) { return WorldToTile(world, grid.TileSize()); }
float Origin(const TileGrid& grid, int tile) { return TileOrigin(tile, grid.TileSize()); }

// 경사 빗면 높이. 칸 왼쪽 위가 (tileLeft, tileTop)이고 x 는 칸 안으로 자른다
float Surface(TileShape shape, float tileLeft, float tileTop, float size, float x) {
    const float u = std::clamp(x - tileLeft, 0.0f, size);
    return shape == TileShape::SlopeUpRight ? tileTop + size - u : tileTop + u;
}

// 경사 칸에서 가로 [left, right) 와 겹친 구간의 가장 높은 빗면 높이(높은 쪽 변에 가장 가까운 점)
float HighestSurface(TileShape shape, float tileLeft, float tileTop, float size, float left, float right) {
    const float x = shape == TileShape::SlopeUpRight ? std::min(right, tileLeft + size) : std::max(left, tileLeft);
    return Surface(shape, tileLeft, tileTop, size, x);
}

// 바닥 후보 중 가장 높은 것(가장 작은 y)
struct Highest {
    bool found = false;
    float y = 0.0f;
    void Offer(float candidate) {
        if (!found || candidate < y) {
            found = true;
            y = candidate;
        }
    }
};

// 바닥 후보가 [yMin, yMax] 에 드는지. 위 끝은 kTileEdge 만큼 안쪽이라 발이 윗면에 딱 닿기만 한 칸은 이번 이동에서 넘은 것으로 보지 않는다
bool InRange(float y, float yMin, float yMax) { return y >= yMin && y <= yMax - kTileEdge; }

// 발 가운데 x 아래 경사 빗면
void CenterSlopeFloor(const TileGrid& grid, float cx, float yMin, float yMax, Highest& best) {
    const int column = TileOf(grid, cx);
    const float size = static_cast<float>(grid.TileSize());
    for (int row = TileOf(grid, yMin); row <= TileOf(grid, yMax); ++row) {
        const TileShape shape = grid.ShapeAt(column, row);
        if (IsSlope(shape)) {
            const float s = Surface(shape, Origin(grid, column), Origin(grid, row), size, cx);
            if (InRange(s, yMin, yMax)) {
                best.Offer(s);
            }
        }
    }
}

// 가로 [left, right) 아래 꽉 찬 칸·원웨이 윗면. 원웨이는 윗면이 footStart 아래(같거나)일 때만 본다
void FlatFloors(const TileGrid& grid, float left, float right, float yMin, float yMax, float footStart, Highest& best) {
    const int c0 = TileOf(grid, left);
    const int c1 = TileOf(grid, right - kTileEdge);
    for (int row = TileOf(grid, yMin); row <= TileOf(grid, yMax); ++row) {
        const float top = Origin(grid, row);
        if (!InRange(top, yMin, yMax)) {
            continue;
        }
        for (int column = c0; column <= c1; ++column) {
            const TileShape shape = grid.ShapeAt(column, row);
            if (shape == TileShape::Solid || (shape == TileShape::OneWay && top >= footStart - kTileEdge)) {
                best.Offer(top);
            }
        }
    }
}

// 가로 [left, right) 와 겹친 경사 칸의 가장 높은 빗면 점
void SlopeEdgeFloors(const TileGrid& grid, float left, float right, float yMin, float yMax, Highest& best) {
    const int c0 = TileOf(grid, left);
    const int c1 = TileOf(grid, right - kTileEdge);
    const float size = static_cast<float>(grid.TileSize());
    for (int row = TileOf(grid, yMin); row <= TileOf(grid, yMax); ++row) {
        for (int column = c0; column <= c1; ++column) {
            const TileShape shape = grid.ShapeAt(column, row);
            if (IsSlope(shape)) {
                const float s = HighestSurface(shape, Origin(grid, column), Origin(grid, row), size, left, right);
                if (InRange(s, yMin, yMax)) {
                    best.Offer(s);
                }
            }
        }
    }
}

// 몸통 바닥(MoveBox 규칙): 발 가운데 아래 경사 → 몸통 아래 꽉 찬 칸·원웨이 → 걸친 경사 순으로 처음 찾은 무리의 가장 높은 것.
// 경사 위에서는 몸통 옆이 경사 끝과 이어진 칸에 걸쳐도 그 칸 윗면으로 튀어 오르지 않고, 평지에서는 걸친 경사가 몸통을 들어 올리지 않는다
bool BodyFloor(const TileGrid& grid, float left, float right, float cx, float yMin, float yMax, float footStart, float& out,
               bool& onSlope) {
    Highest best;
    CenterSlopeFloor(grid, cx, yMin, yMax, best);
    onSlope = best.found;
    if (!best.found) {
        FlatFloors(grid, left, right, yMin, yMax, footStart, best);
    }
    if (!best.found) {
        SlopeEdgeFloors(grid, left, right, yMin, yMax, best);
    }
    out = best.y;
    return best.found;
}

// 가로로 x 에서 nx 로 옮길 때 앞 모서리가 새로 들어간 칸 중 막는 칸이 있으면 가장 가까운 칸의 열 번호를 column 에 넣는다.
// 줄은 [top, bottomLimit) 를 본다
bool HorizontalBlock(const TileGrid& grid, float x, float nx, float halfW, float top, float bottomLimit, int& column) {
    if (bottomLimit <= top) {
        return false;
    }
    const int r0 = TileOf(grid, top);
    const int r1 = TileOf(grid, bottomLimit - kTileEdge);
    const bool right = nx > x;
    // 높은 쪽 변이 들어가는 쪽을 보는 경사가 벽이다
    const TileShape wallSlope = right ? TileShape::SlopeUpLeft : TileShape::SlopeUpRight;
    const int first = right ? TileOf(grid, x + halfW - kTileEdge) + 1 : TileOf(grid, x - halfW) - 1;
    const int last = right ? TileOf(grid, nx + halfW - kTileEdge) : TileOf(grid, nx - halfW);
    const int step = right ? 1 : -1;
    for (int c = first; right ? c <= last : c >= last; c += step) {
        for (int row = r0; row <= r1; ++row) {
            const TileShape shape = grid.ShapeAt(c, row);
            if (shape == TileShape::Solid || shape == wallSlope) {
                column = c;
                return true;
            }
        }
    }
    return false;
}

}  // namespace

float SlopeSurfaceY(const TileGrid& grid, TileShape shape, int tx, int ty, float x) {
    if (!IsSlope(shape)) {
        return Origin(grid, ty);
    }
    return Surface(shape, Origin(grid, tx), Origin(grid, ty), static_cast<float>(grid.TileSize()), x);
}

bool OverlapsSolid(const TileGrid& grid, float left, float top, float w, float h) {
    const float right = left + w;
    const float bottom = top + h;
    const float size = static_cast<float>(grid.TileSize());
    const int c0 = TileOf(grid, left);
    const int c1 = TileOf(grid, right - kTileEdge);
    const int r0 = TileOf(grid, top);
    const int r1 = TileOf(grid, bottom - kTileEdge);
    for (int row = r0; row <= r1; ++row) {
        for (int column = c0; column <= c1; ++column) {
            const TileShape shape = grid.ShapeAt(column, row);
            if (shape == TileShape::Solid) {
                return true;
            }
            if (IsSlope(shape) &&
                bottom > HighestSurface(shape, Origin(grid, column), Origin(grid, row), size, left, right) + kTileEdge) {
                return true;
            }
        }
    }
    return false;
}

bool FindFloorUnder(const TileGrid& grid, float left, float right, float yMin, float yMax, float& floorY) {
    Highest best;
    FlatFloors(grid, left, right, yMin, yMax, -std::numeric_limits<float>::infinity(), best);
    SlopeEdgeFloors(grid, left, right, yMin, yMax, best);
    floorY = best.y;
    return best.found;
}

bool StandingOnSlope(const TileGrid& grid, float x, float y, float /*w*/, float h) {
    const float bottom = y + h * 0.5f;
    Highest best;
    CenterSlopeFloor(grid, x, bottom - kTileEdge, bottom + 2.0f * kTileEdge, best);
    return best.found;
}

bool BoxFits(const TileGrid& grid, float x, float y, float w, float h) {
    const float halfW = w * 0.5f;
    const float skip = StandingOnSlope(grid, x, y, w, h) ? halfW : 0.0f;
    return !OverlapsSolid(grid, x - halfW, y - h * 0.5f, w, h - skip);
}

bool BlockedBeside(const TileGrid& grid, float x, float y, float w, float h, int side) {
    const float halfW = w * 0.5f;
    const float halfH = h * 0.5f;
    const float stepUp = StandingOnSlope(grid, x, y, w, h) ? halfW + 1.0f : 0.0f;
    int column = 0;
    return HorizontalBlock(grid, x, x + static_cast<float>(side), halfW, y - halfH, y + halfH - stepUp, column);
}

TileMove MoveBox(const TileGrid& grid, float& x, float& y, float w, float h, float dx, float dy, bool stickToFloor) {
    TileMove result;
    const float halfW = w * 0.5f;
    const float halfH = h * 0.5f;
    const float startX = x;
    if (dx != 0.0f) {
        const float nx = x + dx;
        // 앞 모서리가 칸 경계에 닿을 때 발 가운데는 옮기기 전보다 가로 이동만큼 더 올라가 있다
        const float stepUp = StandingOnSlope(grid, x, y, w, h) ? halfW + std::fabs(dx) : 0.0f;
        int column = 0;
        if (HorizontalBlock(grid, x, nx, halfW, y - halfH, y + halfH - stepUp, column)) {
            x = dx > 0.0f ? Origin(grid, column) - halfW : Origin(grid, column + 1) + halfW;
            result.hitWall = true;
        } else {
            x = nx;
        }
    }
    const float left = x - halfW;
    const float right = x + halfW;
    const float top = y - halfH;
    const float bottom = y + halfH;
    if (dy < 0.0f) {
        // 머리가 새로 들어간 줄만 본다. 경사 칸은 아랫변 전체가 고체다
        const int c0 = TileOf(grid, left);
        const int c1 = TileOf(grid, right - kTileEdge);
        const int last = TileOf(grid, top + dy);
        for (int row = TileOf(grid, top) - 1; row >= last; --row) {
            for (int column = c0; column <= c1; ++column) {
                const TileShape shape = grid.ShapeAt(column, row);
                if (shape == TileShape::Solid || IsSlope(shape)) {
                    y = Origin(grid, row + 1) + halfH;
                    result.hitCeiling = true;
                    return result;
                }
            }
        }
        y += dy;
        return result;
    }
    // 오르막에서는 가로로 옮긴 만큼 빗면이 발보다 높아질 수 있다
    const float moved = std::fabs(x - startX);
    const float yMin = bottom - moved - kTileEdge;
    // 45도 내리막은 가로로 옮긴 만큼 빗면이 내려간다. InRange 의 위 끝 여유를 넘게 조금 더 찾는다
    const float reach = stickToFloor ? std::max(dy, moved + 2.0f * kTileEdge) : dy;
    float floorY = 0.0f;
    bool onSlope = false;
    if (BodyFloor(grid, left, right, x, yMin, bottom + reach, bottom, floorY, onSlope)) {
        y = floorY - halfH;
        result.grounded = true;
        result.onSlope = onSlope;
    } else {
        y += dy;
    }
    return result;
}

}  // namespace framework
