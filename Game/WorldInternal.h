#pragma once

#include <cmath>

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
