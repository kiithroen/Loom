#pragma once

// 화면 연출(흔들림·색수차 같은 것)의 세기 상태. 세기는 남은 틱에 비례해 선형으로 줄고, 난수를 쓰지 않아 같은 틱 순서면 늘 같은 값이 나온다.
// 세기 프리셋, 거는 사건, 지우는 시점, 화면에 적용하는 곳은 게임이 정한다. raylib 이 없어 헤드리스 테스트가 같이 쓴다

namespace framework {

// 시작 세기에서 남은 틱에 비례해 0 까지 줄어드는 세기. 세기 단위는 쓰는 쪽이 정한다(흔들림·색수차는 캔버스 픽셀)
struct FxPulse {
    float magnitude = 0.0f;  // 시작할 때의 세기
    int ticks = 0;           // 남은 틱
    int totalTicks = 0;      // 시작할 때의 틱

    bool Active() const { return ticks > 0 && totalTicks > 0; }

    // 지금 남은 세기
    float Amplitude() const {
        return Active() ? magnitude * static_cast<float>(ticks) / static_cast<float>(totalTicks) : 0.0f;
    }

    // 새 세기가 지금 남은 세기 이상이면 처음부터 다시 시작하고, 약하면 버린다. 세기나 틱이 0 이하면 아무것도 하지 않는다
    void Add(float newMagnitude, int newTicks) {
        if (newMagnitude <= 0.0f || newTicks <= 0) {
            return;
        }
        if (newMagnitude >= Amplitude()) {
            magnitude = newMagnitude;
            ticks = newTicks;
            totalTicks = newTicks;
        }
    }

    // 게임 틱마다 한 번 부른다. 남은 틱을 하나 줄인다
    void Step() {
        if (ticks > 0) {
            --ticks;
        }
    }

    void Clear() { *this = {}; }
};

// 흔들림 오프셋(캔버스 픽셀). 구조화 바인딩으로 받을 수 있다
struct ShakeOffset {
    float x = 0.0f;
    float y = 0.0f;
};

// 화면 흔들림. 세기(px)는 FxPulse 규칙을 따르고, 오프셋은 남은 틱 수만으로 정해진다.
// 오프셋을 더할 곳(카메라 원점, HUD 는 빼기)과 정수 픽셀 맞춤은 게임이 정한다
struct ScreenShake : FxPulse {
    // 세로 흔들림은 가로의 이 비율이다
    static constexpr float kVerticalRatio = 0.6f;

    // 이번 틱의 오프셋. 남은 틱이 바뀔 때마다 좌우를, 두 틱마다 위아래를 뒤집는다
    ShakeOffset Offset() const {
        if (!Active()) {
            return {};
        }
        const float amp = Amplitude();
        const float sx = (ticks % 2 == 0) ? 1.0f : -1.0f;
        const float sy = ((ticks / 2) % 2 == 0) ? kVerticalRatio : -kVerticalRatio;
        return {amp * sx, amp * sy};
    }
};

}  // namespace framework
