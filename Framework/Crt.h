#pragma once

#include "raylib.h"

namespace framework {

// LDR 캔버스의 CRT 출력 설정. 화면 해상도에서 한 번 그리는 패스라 도트 하나가 화면 픽셀 여러 개로 늘어날 때 보인다.
// scanline 은 캔버스 한 줄을 가우스 빔으로 그려 줄 사이를 어둡게 하는 세기(0 ~ 1)이고, 밝은 색일수록 빔이 굵어 줄 사이를
// 더 채운다. scanlineGain 은 그만큼 어두워진 빔 쪽에 곱하는 보정이다. mask 는 화면 픽셀 세 칸 주기의 세로 RGB 줄(어퍼처
// 그릴) 세기(0 ~ 1)이고 평균 밝기는 지킨다. 스캔라인과 마스크는 화면 배율이 2 ~ 3 배 사이에서 서서히 켜진다(그보다 작으면
// 줄무늬가 깨진다). curvature 는 화면 휨(0 이면 평면)이고 휜 만큼 모서리를 둥글게 깎는다. vignette 는 모서리 어둡기(0 ~ 1),
// sharpness 는 가로 도트 경계의 선명도(1 이면 이웃 텍셀과 선형으로 섞고 클수록 각지다)다
struct CrtSettings {
    bool enabled = false;
    float scanline = 0.6f;
    float scanlineGain = 1.25f;
    float mask = 0.3f;
    float curvature = 0.03f;
    float vignette = 0.3f;
    float sharpness = 3.0f;
};

// 출력 사각형 안 위치 uv(0 ~ 1)에 보이는 캔버스 위치(0 ~ 1). 범위 밖이면 휜 화면 바깥(검정)이다. 셰이더의 warp 와 같은 식이다
Vector2 CrtWarp(Vector2 uv, float curvature);

// CRT 출력 패스. LDR 캔버스(sRGB 8비트)를 선형으로 바꿔 빔·마스크를 계산하고 sRGB 로 되돌린다. 메인 스레드에서만 쓴다
class CrtFilter {
public:
    CrtFilter();
    ~CrtFilter();
    CrtFilter(const CrtFilter&) = delete;
    CrtFilter& operator=(const CrtFilter&) = delete;

    // 지금 그리는 대상의 dst 사각형에 canvas 전체를 CRT 화면으로 그린다. canvas 는 렌더 텍스처 색 버퍼(GL 원점이 아래)다
    void Draw(const Texture2D& canvas, Rectangle dst, const CrtSettings& settings) const;

private:
    Shader shader_{};
    int sourceSizeLoc_ = -1;
    int outputSizeLoc_ = -1;
    int scanlineLoc_ = -1;
    int scanlineGainLoc_ = -1;
    int maskLoc_ = -1;
    int curvatureLoc_ = -1;
    int vignetteLoc_ = -1;
    int sharpnessLoc_ = -1;
};

}  // namespace framework
