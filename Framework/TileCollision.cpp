#include "Framework/TileCollision.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>

#include "Framework/WorldSpace.h"

namespace framework {

namespace {

int TileOf(const TileGrid& grid, float world) { return WorldToTile(world, grid.TileSize()); }
float Origin(const TileGrid& grid, int tile) { return TileOrigin(tile, grid.TileSize()); }

// 경사 칸 빗면 높이(월드 y). 칸 왼쪽 위가 (tileLeft, tileTop)이고 x 는 칸 안으로 자른다.
// 칸 윗변에서 왼쪽 변 빗면까지 내려온 뒤 가로 1픽셀마다 (왼쪽 변 - 오른쪽 변) / 2 픽셀 내려간다(변 높이가 반칸 단위라 45도는 u 그대로다)
float Surface(TileShape shape, float tileLeft, float tileTop, float size, float x) {
    const SlopeEdges e = SlopeEdgesOf(shape);
    const float u = std::clamp(x - tileLeft, 0.0f, size);
    const float drop = static_cast<float>(2 - e.left) * size * 0.5f;
    return tileTop + drop + static_cast<float>(e.left - e.right) * u * 0.5f;
}

// 경사 칸에서 가로 [left, right) 와 겹친 구간의 가장 높은 빗면 높이(높은 쪽 변에 가장 가까운 점, 평평하면 아무 점)
float HighestSurface(TileShape shape, float tileLeft, float tileTop, float size, float left, float right) {
    const SlopeEdges e = SlopeEdgesOf(shape);
    const float x = e.right > e.left ? std::min(right, tileLeft + size) : std::max(left, tileLeft);
    return Surface(shape, tileLeft, tileTop, size, x);
}

// 경사 칸 빗면이 가로 1픽셀에 오르내리는 픽셀(45도 1, 완만한 경사 1/2, 반칸 블록 0)
float Grade(TileShape shape) {
    const SlopeEdges e = SlopeEdgesOf(shape);
    return static_cast<float>(std::abs(e.right - e.left)) * 0.5f;
}

// 점 (px, py) 에서 선분 (ax, ay) - (bx, by) 까지 거리의 제곱
float SegmentDistanceSq(float px, float py, float ax, float ay, float bx, float by) {
    const float vx = bx - ax;
    const float vy = by - ay;
    const float len = vx * vx + vy * vy;
    const float t = len > 0.0f ? std::clamp(((px - ax) * vx + (py - ay) * vy) / len, 0.0f, 1.0f) : 0.0f;
    const float dx = px - (ax + vx * t);
    const float dy = py - (ay + vy * t);
    return dx * dx + dy * dy;
}

// 바닥 후보 중 가장 높은 것(가장 작은 y)과 그 칸 모양
struct Highest {
    bool found = false;
    float y = 0.0f;
    TileShape shape = TileShape::Empty;
    void Offer(float candidate, TileShape from) {
        if (!found || candidate < y) {
            found = true;
            y = candidate;
            shape = from;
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
                best.Offer(s, shape);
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
                best.Offer(top, shape);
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
                    best.Offer(s, shape);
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

// 발 가운데가 서 있는 경사 칸의 기울기(Grade). 경사에 서 있지 않으면 음수
float StandingGrade(const TileGrid& grid, float x, float y, float h) {
    const float bottom = y + h * 0.5f;
    Highest best;
    CenterSlopeFloor(grid, x, bottom - kTileEdge, bottom + 2.0f * kTileEdge, best);
    return best.found ? Grade(best.shape) : -1.0f;
}

// 경사에 선 몸통이 가로로 reach 만큼 앞 모서리를 내밀 때 빗면에 묻히는 깊이. 몸통 높이를 넘지 않는다(그러면 아무 줄도 보지 않는다)
float BuriedDepth(float grade, float reach, float h) {
    const float raw = grade > 0.0f ? grade * reach : 0.0f;
    return h > kTileEdge ? std::min(raw, h - kTileEdge) : 0.0f;
}

// 가로로 x 에서 nx 로 옮길 때 앞 모서리가 새로 들어간 칸 중 막는 칸이 있으면 가장 가까운 칸의 열 번호를 column 에 넣는다.
// 몸통 세로 구간은 [top, bottomLimit) 다. 꽉 찬 칸은 칸 높이 전체, 경사 칸은 들어가는 쪽 변의 높이까지가 벽이다
bool HorizontalBlock(const TileGrid& grid, float x, float nx, float halfW, float top, float bottomLimit, int& column) {
    if (bottomLimit <= top) {
        return false;
    }
    const float half = static_cast<float>(grid.TileSize()) * 0.5f;
    const int r0 = TileOf(grid, top);
    const int r1 = TileOf(grid, bottomLimit - kTileEdge);
    const bool right = nx > x;
    const int first = right ? TileOf(grid, x + halfW - kTileEdge) + 1 : TileOf(grid, x - halfW) - 1;
    const int last = right ? TileOf(grid, nx + halfW - kTileEdge) : TileOf(grid, nx - halfW);
    const int step = right ? 1 : -1;
    for (int c = first; right ? c <= last : c >= last; c += step) {
        for (int row = r0; row <= r1; ++row) {
            const TileShape shape = grid.ShapeAt(c, row);
            const SlopeEdges e = SlopeEdgesOf(shape);
            const int edge = shape == TileShape::Solid ? 2 : (right ? e.left : e.right);  // 들어가는 쪽 변 높이(반칸 수)
            if (edge > 0 && bottomLimit - kTileEdge >= Origin(grid, row + 1) - static_cast<float>(edge) * half) {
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
    if (!(w > 0.0f && h > 0.0f)) {
        return false;
    }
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

bool OverlapsSolidCircle(const TileGrid& grid, float cx, float cy, float r) {
    if (!(r > 0.0f)) {
        return false;
    }
    const float size = static_cast<float>(grid.TileSize());
    const float rr = r * r;
    for (int row = TileOf(grid, cy - r); row <= TileOf(grid, cy + r); ++row) {
        for (int column = TileOf(grid, cx - r); column <= TileOf(grid, cx + r); ++column) {
            const TileShape shape = grid.ShapeAt(column, row);
            if (shape != TileShape::Solid && !IsSlope(shape)) {
                continue;
            }
            const float left = Origin(grid, column);
            const float top = Origin(grid, row);
            const float right = left + size;
            const float bottom = top + size;
            if (shape == TileShape::Solid) {
                const float dx = cx - std::clamp(cx, left, right);
                const float dy = cy - std::clamp(cy, top, bottom);
                if (dx * dx + dy * dy < rr) {
                    return true;
                }
                continue;
            }
            // 경사 칸 고체(빗면 아래 다각형): 가운데가 빗면 아래(칸 안)면 겹치고, 아니면 아랫변·높이가 있는 옆 변·빗면 중
            // 가장 가까운 변까지 거리를 본다
            const bool inCell = cx > left && cx < right && cy > top && cy < bottom;
            if (inCell && cy > Surface(shape, left, top, size, cx)) {
                return true;
            }
            const SlopeEdges e = SlopeEdgesOf(shape);
            const float leftY = bottom - static_cast<float>(e.left) * size * 0.5f;
            const float rightY = bottom - static_cast<float>(e.right) * size * 0.5f;
            if (SegmentDistanceSq(cx, cy, left, bottom, right, bottom) < rr ||
                (e.left > 0 && SegmentDistanceSq(cx, cy, left, leftY, left, bottom) < rr) ||
                (e.right > 0 && SegmentDistanceSq(cx, cy, right, rightY, right, bottom) < rr) ||
                SegmentDistanceSq(cx, cy, left, leftY, right, rightY) < rr) {
                return true;
            }
        }
    }
    return false;
}

bool RaycastSolid(const TileGrid& grid, float x0, float y0, float x1, float y1, TileRayHit& hit) {
    if (!std::isfinite(x0) || !std::isfinite(y0) || !std::isfinite(x1) || !std::isfinite(y1)) {
        return false;
    }
    const float size = static_cast<float>(grid.TileSize());
    const float dx = x1 - x0;
    const float dy = y1 - y0;
    const double inf = std::numeric_limits<double>::infinity();
    int column = TileOf(grid, x0);
    int row = TileOf(grid, y0);
    const int stepX = dx > 0.0f ? 1 : (dx < 0.0f ? -1 : 0);
    const int stepY = dy > 0.0f ? 1 : (dy < 0.0f ? -1 : 0);
    // 칸 경계선 위를 따라가는 축 정렬 선분은 어느 칸 안으로도 들어가지 않는다(스치기)
    if ((stepX == 0 && x0 == Origin(grid, column)) || (stepY == 0 && y0 == Origin(grid, row))) {
        return false;
    }
    // 지금 칸에서 다음 세로·가로 칸 경계를 지나는 t. 칸 하나만큼의 t 를 더해 가지 않고 칸 번호에서 매번 다시 계산한다. 더해 가면
    // 오차가 쌓여, 끝점이 정확히 칸 경계인 선분의 마지막 경계 t 가 1 보다 작아져 그 너머 칸에 들어간다. 분모는 float 차를
    // double 로 다시 빼 정확히 구하므로 끝점의 경계는 t = 1 이 된다
    const double spanX = static_cast<double>(x1) - static_cast<double>(x0);
    const double spanY = static_cast<double>(y1) - static_cast<double>(y0);
    const auto boundaryX = [&] {
        return stepX == 0 ? inf : (static_cast<double>(Origin(grid, stepX > 0 ? column + 1 : column)) - x0) / spanX;
    };
    const auto boundaryY = [&] {
        return stepY == 0 ? inf : (static_cast<double>(Origin(grid, stepY > 0 ? row + 1 : row)) - y0) / spanY;
    };
    double nextX = boundaryX();
    double nextY = boundaryY();
    double enter = 0.0;
    int enteredAxis = -1;  // 이 칸에 들어온 경계: -1 시작 칸, 0 세로 경계(x), 1 가로 경계(y)
    const auto finish = [&](float t, float nx, float ny, TileShape shape) {
        hit = {t, x0 + dx * t, y0 + dy * t, nx, ny, column, row, shape};
        return true;
    };
    while (enter <= 1.0) {
        const double exit = std::min({nextX, nextY, 1.0});
        // 칸을 넓이 없이 지나는 경우(모서리를 정확히 지날 때 들르는 옆 칸)는 보지 않는다
        if (exit > enter) {
            const TileShape shape = grid.ShapeAt(column, row);
            const float boundaryNx = enteredAxis == 0 ? static_cast<float>(-stepX) : 0.0f;
            const float boundaryNy = enteredAxis == 1 ? static_cast<float>(-stepY) : 0.0f;
            if (shape == TileShape::Solid) {
                return finish(static_cast<float>(enter), boundaryNx, boundaryNy, shape);
            }
            if (IsSlope(shape)) {
                // 빗면 아래로 들어간 깊이 f = y - 빗면(x) 는 칸 안에서 t 에 대해 일차식이다. 들어온 곳에서 이미 아래면 그 경계에서,
                // 나가는 곳에서 아래면 빗면을 지나는 곳에서 닿는다
                const float left = Origin(grid, column);
                const float top = Origin(grid, row);
                const auto depth = [&](float t) { return y0 + dy * t - Surface(shape, left, top, size, x0 + dx * t); };
                const float fEnter = depth(static_cast<float>(enter));
                if (fEnter > 0.0f) {
                    return finish(static_cast<float>(enter), boundaryNx, boundaryNy, shape);
                }
                const float fExit = depth(static_cast<float>(exit));
                if (fExit > 0.0f) {
                    // 빗면 기울기 dy/dx 는 -(오른쪽 변 - 왼쪽 변) / 2 이고, 바깥쪽(위쪽) 법선은 (기울기, -1) 을 정규화한 것이다
                    const SlopeEdges e = SlopeEdgesOf(shape);
                    const float slope = -static_cast<float>(e.right - e.left) * 0.5f;
                    const float len = std::sqrt(slope * slope + 1.0f);
                    const float t = static_cast<float>(enter + (exit - enter) * (-fEnter / (fExit - fEnter)));
                    return finish(t, slope / len, -1.0f / len, shape);
                }
            }
        }
        if (exit >= 1.0) {
            break;
        }
        if (nextX < nextY) {
            enter = nextX;
            column += stepX;
            nextX = boundaryX();
            enteredAxis = 0;
        } else {
            enter = nextY;
            row += stepY;
            nextY = boundaryY();
            enteredAxis = 1;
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

bool StandingOnSlope(const TileGrid& grid, float x, float y, float /*w*/, float h) { return StandingGrade(grid, x, y, h) >= 0.0f; }

float StandingSlopeDy(const TileGrid& grid, float x, float y, float /*w*/, float h) {
    const float bottom = y + h * 0.5f;
    Highest best;
    CenterSlopeFloor(grid, x, bottom - kTileEdge, bottom + 2.0f * kTileEdge, best);
    if (!best.found) {
        return 0.0f;
    }
    // 빗면은 칸 너비 동안 (오른쪽 변 - 왼쪽 변) 반칸만큼 오른다. 위가 -y 다
    const SlopeEdges e = SlopeEdgesOf(best.shape);
    return -static_cast<float>(e.right - e.left) * 0.5f;
}

bool BoxFits(const TileGrid& grid, float x, float y, float w, float h) {
    const float halfW = w * 0.5f;
    const float skip = BuriedDepth(StandingGrade(grid, x, y, h), halfW, h);
    return !OverlapsSolid(grid, x - halfW, y - h * 0.5f, w, h - skip);
}

bool BlockedBeside(const TileGrid& grid, float x, float y, float w, float h, int side) {
    const float halfW = w * 0.5f;
    const float halfH = h * 0.5f;
    const float slopeDy = StandingSlopeDy(grid, x, y, w, h);
    const float stepUp = static_cast<float>(side) * slopeDy < 0.0f ? BuriedDepth(std::fabs(slopeDy), halfW + 1.0f, h) : 0.0f;
    int column = 0;
    return HorizontalBlock(grid, x, x + static_cast<float>(side), halfW, y - halfH, y + halfH - stepUp, column);
}

bool GentleSlopeJoined(const TileGrid& grid, int tx, int ty) {
    const TileShape shape = grid.ShapeAt(tx, ty);
    if (shape == TileShape::HalfBlock) {
        return true;
    }
    const SlopeEdges e = SlopeEdgesOf(shape);
    if (e.left == 1 && SlopeEdgesOf(grid.ShapeAt(tx - 1, ty)).right != 1) {
        return false;
    }
    return e.right != 1 || SlopeEdgesOf(grid.ShapeAt(tx + 1, ty)).left == 1;
}

TileMove MoveBox(const TileGrid& grid, float& x, float& y, float w, float h, float dx, float dy, bool stickToFloor) {
    TileMove result;
    const float halfW = w * 0.5f;
    const float halfH = h * 0.5f;
    const float startX = x;
    if (dx != 0.0f) {
        const float nx = x + dx;
        // 앞 모서리가 칸 경계에 닿을 때 발 가운데는 옮기기 전보다 가로 이동만큼 더 나아가 있어, 앞 모서리는 그만큼 더 묻힌다. 오르막일 때만 턱을 넘긴다
        const float slopeDy = StandingSlopeDy(grid, x, y, w, h);
        const float stepUp = dx * slopeDy < 0.0f ? BuriedDepth(std::fabs(slopeDy), halfW + std::fabs(dx), h) : 0.0f;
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
    // 내리막 빗면은 가로로 옮긴 만큼까지 내려간다(45도가 가장 가파르다). InRange 의 위 끝 여유를 넘게 조금 더 찾는다
    const float reach = stickToFloor ? std::max(dy, moved + 2.0f * kTileEdge) : dy;
    float floorY = 0.0f;
    bool onSlope = false;
    if (BodyFloor(grid, left, right, x, yMin, bottom + reach, bottom, floorY, onSlope)) {
        const float nextY = floorY - halfH;
        if (nextY < y) {
            const int c0 = TileOf(grid, left);
            const int c1 = TileOf(grid, right - kTileEdge);
            const int last = TileOf(grid, nextY - halfH);
            for (int row = TileOf(grid, top) - 1; row >= last; --row) {
                for (int column = c0; column <= c1; ++column) {
                    const TileShape shape = grid.ShapeAt(column, row);
                    if (shape == TileShape::Solid || IsSlope(shape)) {
                        y = Origin(grid, row + 1) + halfH;
                        result.hitCeiling = true;
                        result.grounded = true;
                        result.onSlope = onSlope;
                        return result;
                    }
                }
            }
        }
        y = nextY;
        result.grounded = true;
        result.onSlope = onSlope;
    } else {
        y += dy;
    }
    return result;
}

}  // namespace framework
