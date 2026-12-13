#pragma once

#include <algorithm>

#include "Loom/Builtins.h"

namespace loom {

// 프레임 델타 시간을 모아 고정 틱 간격으로 시뮬레이션을 진행한다. 스크립트의 시간은 틱이므로(초 리터럴은 컴파일 때 tickRate 로 틱이 된다)
// 호스트는 컴파일에 준 tickRate 로 이 루프를 돌린다. 프레임이 튀면 누적을 maxSubSteps 틱어치로 잘라 따라잡기를 멈춘다
class FixedLoop {
public:
    explicit FixedLoop(int tickRate = kDefaultTickRate, int maxSubSteps = 5)
        : tickRate_(tickRate > 0 ? tickRate : kDefaultTickRate),
          maxSubSteps_(maxSubSteps > 0 ? maxSubSteps : 1),
          fixedDt_(1.0f / static_cast<float>(tickRate_)) {}

    template <typename Fn>
    int Advance(float dt, Fn&& step) {
        if (dt < 0.0f) {
            dt = 0.0f;
        }
        // 프레임 스파이크 시 스파이럴 오브 데스를 막기 위해 누적 시간을 상한으로 클램프한다
        const float maxDt = fixedDt_ * static_cast<float>(maxSubSteps_);
        accumulator_ = std::min(accumulator_ + dt, maxDt);
        int steps = 0;
        while (accumulator_ >= fixedDt_ && steps < maxSubSteps_) {
            step();
            accumulator_ -= fixedDt_;
            steps++;
        }
        return steps;
    }

    // 마지막 틱 뒤로 남은 누적 시간을 틱 길이에 대한 비율로 돌려준다(0 이상 1 이하). 화면이 지난 틱과 이번 틱 사이를 채우는 보간 비율이다
    float Alpha() const { return std::clamp(accumulator_ / fixedDt_, 0.0f, 1.0f); }

    void Reset() { accumulator_ = 0.0f; }
    int TickRate() const { return tickRate_; }
    float FixedDt() const { return fixedDt_; }

private:
    int tickRate_;
    int maxSubSteps_;
    float fixedDt_;
    float accumulator_ = 0.0f;
};

}  // namespace loom
