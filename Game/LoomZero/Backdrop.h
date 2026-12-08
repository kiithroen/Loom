#pragma once

#include <cmath>
#include <span>
#include <string_view>

#include "AtlasLayout.h"

namespace loomzero {

// 원경 레이어 하나. 그림은 가로로 끝없이 반복하고, 맨 아래 줄은 화면 아래끝까지 늘여 채운다(그래서 맨 아래 줄은 불투명해야 한다)
struct BackdropLayer {
    const char* image;  // Assets/ 바로 아래 PNG 파일 이름(안드로이드 에셋 동기화가 하위 폴더를 따라가지 않는다)
    // 깊이 계수. 카메라 이동과 배율에 같은 계수를 건다: 0 이면 화면에 붙어 움직이지 않고(무한히 멀다), 1 이면 방 타일과 똑같이 움직인다
    float depth;
    // 그리기 카메라가 배율 1 로 방 맨 아래에 있을 때 레이어 아래끝과 방 영역 아래끝 사이(캔버스 픽셀)
    float bottomGap;
};

// 야외 방의 원경. 방 영역(HUD 아래)에 하늘 그라데이션을 깔고 레이어를 먼 것부터 그린다
struct Backdrop {
    const char* name;  // 방이 고르는 이름(방 텍스트 'backdrop = 이름', LDtk 레벨 필드 "Backdrop")
    atlas::Rgba skyTop;
    atlas::Rgba skyBottom;
    std::span<const BackdropLayer> layers;  // 먼 것부터
};

// 레이어 그림 원본은 Backdrops/<그림 이름>.aseprite 이고 Tools/export_aseprite.py --image 로 Assets/ 에 내보낸다
inline constexpr BackdropLayer kHillsLayers[] = {
    {"backdrop_hills_far.png", 0.12f, 60.0f},
    {"backdrop_hills_mid.png", 0.3f, 44.0f},
    {"backdrop_hills_near.png", 0.55f, 36.0f},
};
inline constexpr Backdrop kBackdrops[] = {
    {"Hills", {40, 64, 124, 255}, {156, 190, 220, 255}, kHillsLayers},
};

inline std::span<const Backdrop> Backdrops() { return kBackdrops; }

// 이름으로 원경을 찾는다. 없으면 nullptr
inline const Backdrop* FindBackdrop(std::string_view name) {
    for (const Backdrop& backdrop : kBackdrops) {
        if (name == backdrop.name) {
            return &backdrop;
        }
    }
    return nullptr;
}

// 레이어 그림 픽셀 (u, v) 가 방 영역(HUD 아래, 왼쪽 위 기준 캔버스 픽셀)의 (originX + u·scale, originY + v·scale) 에 온다
struct BackdropPlacement {
    float scale = 1.0f;
    float originX = 0.0f;
    float originY = 0.0f;
};

// 그리기 카메라 하나에 대한 레이어 배치. cameraX·cameraY 는 그리기 카메라가 비추는 월드 영역의 왼쪽 위, zoom 은 배율,
// viewW·viewH 는 방 영역 크기(배율 1 의 캔버스 픽셀), roomHeight 는 방 높이(월드 픽셀), imageHeight 는 레이어 그림 높이다.
// 배율 scale = 1 + (zoom - 1)·depth 이고, 화면 가운데에 오는 레이어 점은 카메라 가운데 × depth 를 따라간다.
// 그래서 depth 1 은 월드 좌표와 똑같이 옮겨지고(레이어 아래끝이 월드 y = roomHeight - bottomGap), depth 0 은 카메라와 상관없다.
// 배율이 1 이면 원점을 정수 픽셀로 내려 도트가 흔들리지 않게 한다(연출 줌 중에는 내리지 않는다)
inline BackdropPlacement PlaceBackdropLayer(const BackdropLayer& layer, float imageHeight, float cameraX, float cameraY, float zoom,
                                            float viewW, float viewH, float roomHeight) {
    const float f = layer.depth;
    const float centerX = cameraX + viewW * 0.5f / zoom;
    const float centerY = cameraY + viewH * 0.5f / zoom;
    // 카메라 가운데가 방 맨 아래 화면의 가운데(배율 1)일 때 레이어 아래끝이 방 영역 아래끝에서 bottomGap 위에 오게 하는 레이어 좌표
    const float bottom = (roomHeight - viewH * 0.5f) * f + viewH * 0.5f - layer.bottomGap;
    BackdropPlacement p;
    p.scale = 1.0f + (zoom - 1.0f) * f;
    p.originX = viewW * 0.5f - centerX * f * p.scale;
    p.originY = viewH * 0.5f + (bottom - imageHeight - centerY * f) * p.scale;
    if (p.scale == 1.0f) {
        p.originX = std::floor(p.originX);
        p.originY = std::floor(p.originY);
    }
    return p;
}

}  // namespace loomzero
