#pragma once

#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

#include "World.h"

// World*.cpp 분할 구현 파일 간 공유하는 내부 상수·기하 헬퍼
namespace game::detail {

inline constexpr float kDt = 1.0f / static_cast<float>(kTickRate);
inline constexpr float kArrivalEpsilon = 0.05f;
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

// SplitMix64 로 pool 을 피셔-예이츠 셔플한다. 같은 seed 면 언제나 같은 순서다
template <typename T>
void ShuffleDeterministic(std::vector<T>& pool, uint64_t seed) {
    if (pool.size() < 2) {
        return;
    }
    uint64_t state = seed;
    for (size_t i = pool.size() - 1; i > 0; --i) {
        state += 0x9E3779B97F4A7C15ULL;
        uint64_t z = state;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        z ^= (z >> 31);
        size_t j = static_cast<size_t>(z % (i + 1));
        std::swap(pool[i], pool[j]);
    }
}

inline void SetKnockback(float& outVx, float& outVy, int& outTicks, float dirX, float dirY, float fallbackX,
                         float fallbackY, float speed, int ticks) {
    float len = std::sqrt(dirX * dirX + dirY * dirY);
    float nx = len > 1e-4f ? dirX / len : fallbackX;
    float ny = len > 1e-4f ? dirY / len : fallbackY;
    outVx = nx * speed;
    outVy = ny * speed;
    outTicks = ticks;
}

}  // namespace game::detail
