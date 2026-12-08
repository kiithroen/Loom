#pragma once

#include "Framework/TileCollision.h"
#include "Framework/WorldSpace.h"
#include "Room.h"

// World*.cpp 분할 구현 파일이 함께 쓰는 내부 상수·타일 좌표 도우미
namespace loomzero::detail {

// 몸통 오른쪽·아래 모서리를 타일 칸으로 바꿀 때 빼는 값. 모서리가 타일 경계에 딱 붙어 있으면 다음 칸과 겹치지 않는다
inline constexpr float kEdge = framework::kTileEdge;

inline int TileOf(float px) { return framework::WorldToTile(px, kTileSize); }
inline float TileOrigin(int tile) { return framework::TileOrigin(tile, kTileSize); }

}  // namespace loomzero::detail
