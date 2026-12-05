#pragma once

#include <string>

#include "World.h"

namespace survivor {

// 화면에 덧그리는 앱 상태
struct RenderOverlay {
    bool paused = false;
    std::string loadError;
};

// 가상 해상도(kVirtualWidth x kVirtualHeight) 렌더 타깃에 플레이어를 가운데 둔 필드와 HUD 를 그린다. 스프라이트 없이 도형만 쓴다
void RenderWorld(const World& world, const RenderOverlay& overlay);

}  // namespace survivor
