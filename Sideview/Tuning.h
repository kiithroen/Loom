#pragma once

namespace sideview {

// 횡스크롤 물리 튜닝 값. 길이는 픽셀, 속도는 틱당 픽셀, 가속도는 틱마다 속도에 더하는 픽셀이다.
// 테스트는 이 값을 읽어 기대를 계산한다
struct Tuning {
    float gravity = 0.25f;
    float maxFallSpeed = 5.0f;
    float runSpeed = 1.5f;
    // 점프를 시작할 때의 위쪽 속도
    float jumpSpeed = 5.0f;
    // 오르는 중에 점프 키를 떼면 위쪽 속도를 이 값까지 줄인다
    float jumpCutSpeed = 1.5f;
    float playerWidth = 12.0f;
    float playerHeight = 22.0f;
    float mobWidth = 14.0f;
    float mobHeight = 14.0f;
    // 화면 좌우로 이만큼 넓힌 범위가 잡몹이 사는 범위다. 밖으로 나간 잡몹을 지우고, 안으로 들어온 스폰 지점에서 띄운다
    float cullMargin = 16.0f;
};

inline constexpr Tuning kTuning{};

}  // namespace sideview
