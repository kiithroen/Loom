#pragma once

#include <string>

#include "Art.h"
#include "World.h"

namespace sideview {

// 화면에 덧그리는 앱 상태
struct RenderOverlay {
    bool paused = false;
    std::string loadError;
};

// 가상 해상도(kVirtualWidth x kVirtualHeight) 렌더 타깃에 HUD 와 카메라가 비추는 방을 그린다.
// 아틀라스가 없으면(불러오기 실패) 판정 사각형을 도형으로 그린다
void RenderWorld(const World& world, const SpriteSheet& sheet, const RenderOverlay& overlay);

}  // namespace sideview
