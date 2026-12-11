#pragma once

// 타일 격자 충돌(헤드리스). 회전 없는 사각형 몸통을 칸 모양(꽉 찬 칸, 원웨이, 바닥 경사 칸) 격자에 맞대 옮기고 묻는다.
// 좌표는 WorldSpace.h 규약(월드 픽셀, +y 아래)이다. 상태를 갖지 않고, 몸통끼리 밀어내는 일(동역학)은 하지 않는다(Docs/framework.md "타일 충돌")

#include <cstdint>

namespace framework {

// 칸 하나의 충돌 모양. 경사 칸은 왼쪽·오른쪽 변의 높이(SlopeEdgesOf)를 잇는 빗면 아래가 고체이고, 두 변은 각자 그 높이까지 벽이다
// (천장 경사는 없다). 반칸 블록은 기울기 0 인 경사 칸으로 다룬다. 완만한 경사(2:1)는 아래 칸과 위 칸을 이어 한 칸을 오른다
enum class TileShape : uint8_t {
    Empty,
    Solid,
    OneWay,             // 윗면만 있다. 위에서 내려오는 발만 막는다
    SlopeUpRight,       // 45도. 왼쪽 0, 오른쪽 칸 높이 전체
    SlopeUpLeft,        // 45도. 왼쪽 칸 높이 전체, 오른쪽 0
    GentleUpRightLow,   // 오른쪽이 높은 완만한 경사의 아래 칸. 왼쪽 0, 오른쪽 반칸
    GentleUpRightHigh,  // 오른쪽이 높은 완만한 경사의 위 칸. 왼쪽 반칸, 오른쪽 칸 높이 전체
    GentleUpLeftLow,    // 왼쪽이 높은 완만한 경사의 아래 칸. 왼쪽 반칸, 오른쪽 0
    GentleUpLeftHigh,   // 왼쪽이 높은 완만한 경사의 위 칸. 왼쪽 칸 높이 전체, 오른쪽 반칸
    HalfBlock,          // 아래 반칸이 고체다. 양쪽 반칸
};

// 경사 칸 두 변의 높이. 칸 아랫변에서 잰 반칸 수(0 ~ 2)다
struct SlopeEdges {
    int left = 0;
    int right = 0;
};

// 경사 칸이면 두 변의 높이, 아니면 {0, 0}
constexpr SlopeEdges SlopeEdgesOf(TileShape shape) {
    switch (shape) {
        case TileShape::SlopeUpRight: return {0, 2};
        case TileShape::SlopeUpLeft: return {2, 0};
        case TileShape::GentleUpRightLow: return {0, 1};
        case TileShape::GentleUpRightHigh: return {1, 2};
        case TileShape::GentleUpLeftLow: return {1, 0};
        case TileShape::GentleUpLeftHigh: return {2, 1};
        case TileShape::HalfBlock: return {1, 1};
        default: return {};
    }
}

// 빗면 아래 일부만 고체인 바닥 경사 칸인지(45도, 완만한 경사, 반칸 블록)
constexpr bool IsSlope(TileShape shape) {
    const SlopeEdges e = SlopeEdgesOf(shape);
    return e.left > 0 || e.right > 0;
}

// 면에 붙였는지·칸 안인지 가를 때 쓰는 아주 작은 거리(픽셀). 큰 쪽 모서리에서 빼서 그 모서리가 경계에 딱 닿은 칸을 겹친 것으로 보지 않는다
inline constexpr float kTileEdge = 0.001f;

// 칸 모양을 알려 주는 타일 격자 보기. 게임이 맵 데이터로 만들고 맵 밖 칸을 무엇으로 볼지도 정한다. context 를 소유하지 않는다
class TileGrid {
public:
    using ShapeFn = TileShape (*)(const void* context, int tx, int ty);

    TileGrid(int tileSize, const void* context, ShapeFn shapeAt)
        : tileSize_(tileSize), context_(context), shapeAt_(shapeAt) {}

    TileShape ShapeAt(int tx, int ty) const { return shapeAt_(context_, tx, ty); }
    int TileSize() const { return tileSize_; }

private:
    int tileSize_;
    const void* context_;
    ShapeFn shapeAt_;
};

// 경사 칸 (tx, ty) 빗면의 월드 x 에서의 높이(월드 y). x 는 칸 안으로 자른다. 경사가 아닌 모양이면 칸 윗면이다
float SlopeSurfaceY(const TileGrid& grid, TileShape shape, int tx, int ty, float x);

// 사각형(왼쪽 위 모서리와 크기)이 고체와 넓이 있게 겹치는지. 꽉 찬 칸과 경사의 고체 삼각형을 보고 원웨이는 보지 않는다.
// 사각형 탄·히트박스처럼 모양 그대로 맞대는 판정에 쓴다
bool OverlapsSolid(const TileGrid& grid, float left, float top, float w, float h);

// 원(가운데 (cx, cy), 반지름 r)이 고체와 넓이 있게 겹치는지. 꽉 찬 칸과 경사의 고체 삼각형을 보고 원웨이는 보지 않는다. 원 탄 판정에 쓴다
bool OverlapsSolidCircle(const TileGrid& grid, float cx, float cy, float r);

// RaycastSolid 결과
struct TileRayHit {
    float t = 0.0f;        // 선분에서 처음 닿은 곳의 비율(0 ~ 1)
    float x = 0.0f;        // 닿은 점(월드 픽셀)
    float y = 0.0f;
    float normalX = 0.0f;  // 닿은 면의 바깥쪽 단위 벡터. 시작점이 이미 고체 안이면 (0, 0)
    float normalY = 0.0f;
    int tx = 0;            // 닿은 칸
    int ty = 0;
    TileShape shape = TileShape::Empty;
};

// 선분 (x0, y0) → (x1, y1) 이 꽉 찬 칸이나 경사의 고체 삼각형에 처음 닿는 곳을 hit 에 넣는다. 닿지 않으면 false. 원웨이는 지나간다.
// 선분이 지나는 칸을 순서대로 본다(격자 순회). 칸 경계나 모서리를 스치기만 하는 것과 끝점이 칸 경계에 정확히 있는 것은 그 너머 칸에
// 닿은 것이 아니다(선분 길이와 상관없다). 시야·레이저 길이·빠른 탄의 벽 판정에 쓴다
bool RaycastSolid(const TileGrid& grid, float x0, float y0, float x1, float y1, TileRayHit& hit);

// 두 점 사이를 가리는 고체(꽉 찬 칸·경사)가 없는지. 원웨이는 가리지 않는다
inline bool LineOfSight(const TileGrid& grid, float x0, float y0, float x1, float y1) {
    TileRayHit hit;
    return !RaycastSolid(grid, x0, y0, x1, y1, hit);
}

// 가로 [left, right) 아래 바닥 중 [yMin, yMax] 에 든 가장 높은 것(가장 작은 y)을 floorY 에 넣는다. 없으면 false.
// 꽉 찬 칸·원웨이는 윗면, 경사는 구간 안에서 가장 높은 빗면 점이다(낭떠러지 탐침처럼 모양 그대로 보는 질의)
bool FindFloorUnder(const TileGrid& grid, float left, float right, float yMin, float yMax, float& floorY);

// 발 가운데(몸통 아래 변의 가운데)가 경사 칸 빗면(반칸 블록 윗면 포함)에 닿아 있는지. 가운데 (x, y), 크기 (w, h) 인 몸통이다
bool StandingOnSlope(const TileGrid& grid, float x, float y, float w, float h);

// 발 가운데가 선 경사 칸 빗면의 기울기(가로 1픽셀에 바뀌는 월드 y. 오른쪽이 높으면 음수). 경사에 서 있지 않거나 반칸 블록 위면 0 이다.
// 가운데 (x, y), 크기 (w, h) 인 몸통이다. 그릴 발 높이를 그린 x 에 맞출 때(SnapFootY) 쓴다
float StandingSlopeDy(const TileGrid& grid, float x, float y, float w, float h);

// 가운데 (x, y), 크기 (w, h) 인 몸통이 그 자리에 고체와 겹치지 않고 들어가는지. 발 가운데가 경사에 서 있으면 MoveBox 처럼
// 몸통 아래 (기울기 × w/2) 는 보지 않는다(경사에 선 몸통은 한쪽 아래 모서리가 빗면에 묻힌다). 웅크렸다 일어설 자리를 볼 때 쓴다
bool BoxFits(const TileGrid& grid, float x, float y, float w, float h);

// 몸통이 side 쪽(-1 왼쪽, 1 오른쪽)으로 1픽셀 옮기려 하면 MoveBox 의 가로 판정에 막히는지(벽에 붙어 있는지)
bool BlockedBeside(const TileGrid& grid, float x, float y, float w, float h, int side);

// 칸 (tx, ty) 가 완만한 경사 칸이면 반칸 높이 변마다 옆 칸이 같은 높이 변(완만한 경사나 반칸 블록)으로 맞닿는지. 다른 모양이면 참이다.
// 끊긴 경사의 반칸 턱은 걷는 몸통을 막으므로(MoveBox) 게임이 맵을 읽을 때 확인한다. 반칸 블록은 혼자 놓아도 된다(옆이 반칸 턱이다)
bool GentleSlopeJoined(const TileGrid& grid, int tx, int ty);

// MoveBox 결과
struct TileMove {
    bool hitWall = false;     // 가로가 막혀 면에 붙었다
    bool hitCeiling = false;  // 오르다 머리가 막혀 아랫면에 붙었다
    bool grounded = false;    // 내려가거나 멈춘 채 바닥에 섰다
    bool onSlope = false;     // 선 바닥이 발 가운데 아래 경사의 빗면이다
};

// 가운데 (x, y), 크기 (w, h) 인 몸통을 (dx, dy) 만큼 옮기고 막히면 그 축의 면에 붙인다. 두 축 모두 한 번에 칸 한 칸보다 짧게 옮겨야 한다.
// 가로를 먼저 옮기고 세로를 옮긴다(축을 나눠야 바닥을 달리다 모서리에 걸리지 않는다).
//  - 가로: 앞 모서리가 새로 들어간 칸만 본다(이미 겹친 칸은 막지 않는다). 꽉 찬 칸은 칸 높이 전체가, 경사 칸은 들어가는 쪽 변의
//    높이까지가 벽이다. 발 가운데가 경사에 서 있으면 몸통 아래 (기울기 × (w/2 + |dx|)) 는 보지 않는다. 기울기는 선 경사 칸이
//    가로 1픽셀에 오르는 픽셀(45도 1, 완만한 경사 1/2, 반칸 블록 0)이고, 경사 끝과 같은 높이로 이어진 칸 모서리에 걸리지 않게 하려는 것이다
//  - 세로(dy < 0): 머리가 새로 들어간 줄의 꽉 찬 칸과 경사 칸(칸 아랫변)이 막는다
//  - 세로(dy >= 0): 발 아래 바닥을 [발 - 가로로 옮긴 거리, 발 + dy] 에서 찾아 그 위에 세운다. stickToFloor 면 발 + 가로로 옮긴 거리까지
//    찾아서 직전에 서 있던 몸통이 내리막에서 떨어지지 않게 한다. 바닥은 발 가운데 아래 경사 빗면, 없으면 몸통 아래 꽉 찬 칸·원웨이
//    윗면 중 가장 높은 것, 그것도 없으면 걸친 경사의 가장 높은 점 순으로 고른다. 원웨이는 옮기기 전 발이 윗면 위에 있었을 때만 바닥이다
TileMove MoveBox(const TileGrid& grid, float& x, float& y, float w, float h, float dx, float dy, bool stickToFloor = false);

}  // namespace framework
