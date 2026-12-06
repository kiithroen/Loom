#pragma once

#include <cmath>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

#include "Framework/WorldSpace.h"
#include "Loom/StdLib.h"
#include "World.h"

// World*.cpp 분할 구현 파일 간 공유하는 내부 상수·기하 헬퍼
namespace game::detail {

using framework::PerTick;

inline constexpr float kArrivalEpsilon = 0.8f;  // 목표 이동이 도착으로 보는 거리(월드 픽셀)
inline constexpr int kMaxParryDecayCount = 16;

inline float Distance(float ax, float ay, float bx, float by) {
    float dx = bx - ax;
    float dy = by - ay;
    return std::sqrt(dx * dx + dy * dy);
}

inline Direction SnapFacing(float mx, float my) {
    if (std::abs(mx) >= std::abs(my)) {
        return mx >= 0.0f ? Direction::East : Direction::West;
    }
    return my >= 0.0f ? Direction::South : Direction::North;
}

// seed 에서 시작한 난수로 pool 을 피셔-예이츠 셔플한다. 같은 seed 면 언제나 같은 순서다
template <typename T>
void ShuffleDeterministic(std::vector<T>& pool, uint64_t seed) {
    loom::StandardRandom rng(seed);
    loom::Shuffle(std::span<T>(pool), rng);
}

inline void SetKnockback(float& outVx, float& outVy, int& outTicks, float dirX, float dirY, float fallbackX,
                         float fallbackY, float speed, int ticks) {
    float len = std::sqrt(dirX * dirX + dirY * dirY);
    float nx = len > 1.6e-3f ? dirX / len : fallbackX;
    float ny = len > 1.6e-3f ? dirY / len : fallbackY;
    outVx = nx * speed;
    outVy = ny * speed;
    outTicks = ticks;
}

}  // namespace game::detail
