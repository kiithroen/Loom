#pragma once

#include <cstdint>

namespace framework {

// 아틀라스 텍셀의 픽셀 단위 발광. 알파가 255 - n(n 은 1 ~ kGlowLevels)인 텍셀은 불투명 발광 텍셀이고, HDR 캔버스의
// 표준 스프라이트 셰이더가 그 텍셀의 알베도에 1 + n × kGlowStep 을 곱한다(머티리얼 밝기와도 곱한다). 1.0 을 넘는 픽셀만
// 블룸으로 번지므로 눈·불씨처럼 스프라이트의 일부만 빛나게 할 때 쓴다. 알파 0·255 와 이 범위 밖의 값은 보통 알파다.
// 이 범위의 알파는 발광 표시로 예약하므로 반투명 그림에 쓰지 않는다. 아틀라스 생성기는 이 헤더의 상수를 읽어 같은 규칙으로 쓴다.
// LDR 캔버스나 다른 셰이더로 그리면 발광 텍셀은 아주 조금 비치는 보통 픽셀이다
constexpr int kGlowLevels = 31;
constexpr float kGlowStep = 0.25f;

constexpr bool IsGlowAlpha(uint8_t alpha) { return alpha < 255 && alpha >= 255 - kGlowLevels; }

// 발광 단계 level(1 ~ kGlowLevels)을 나타내는 알파
constexpr uint8_t GlowAlpha(int level) { return static_cast<uint8_t>(255 - level); }

// 텍셀 알베도에 곱하는 배율. 발광 텍셀이 아니면 1 이다
constexpr float GlowMultiplier(uint8_t alpha) {
    return IsGlowAlpha(alpha) ? 1.0f + static_cast<float>(255 - alpha) * kGlowStep : 1.0f;
}

// 불투명도로 본 알파. 발광 텍셀은 255 다
constexpr uint8_t OpacityAlpha(uint8_t alpha) { return IsGlowAlpha(alpha) ? 255 : alpha; }

}  // namespace framework
