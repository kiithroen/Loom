#pragma once

#include <string>

#include "World.h"

namespace sideview {

// 화면에 덧그리는 앱 상태
struct RenderOverlay {
    bool paused = false;
    std::string loadError;
};

// 가상 해상도(kVirtualWidth x kVirtualHeight) 렌더 타깃에 HUD 와 카메라가 비추는 방을 그린다. 아직 스프라이트 없이 도형만 쓴다
void RenderWorld(const World& world, const RenderOverlay& overlay);

}  // namespace sideview
