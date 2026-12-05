#pragma once

namespace framework {

// 디버그 UI 가 조절하는 시뮬레이션 일시정지·1틱 걸음·배속. 게임은 프레임마다 ConsumeSteps 로 돌릴 틱 수를 받는다
struct DebugTimeControl {
    bool paused = false;
    int pendingStepTicks = 0;
    float timeScale = 1.0f;
    float accum = 0.0f;

    // 이번 프레임에 돌릴 틱 수. 멈춰 있으면 밀린 1틱 걸음을 하나만 쓰고, 아니면 배속을 쌓아 1 이 찰 때마다 한 틱이다
    int ConsumeSteps() {
        if (paused) {
            if (pendingStepTicks > 0) {
                pendingStepTicks--;
                return 1;
            }
            return 0;
        }
        int steps = 0;
        accum += timeScale;
        while (accum >= 1.0f) {
            steps++;
            accum -= 1.0f;
        }
        return steps;
    }
};

}  // namespace framework
