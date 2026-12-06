#pragma once

#include <string>

#include "World.h"

namespace survivor {

// 화면에 덧그리는 앱 상태
struct RenderOverlay {
    bool paused = false;
    std::string loadError;
};

class SpriteSheet;

// 가상 해상도(kVirtualWidth x kVirtualHeight) 렌더 타깃에 플레이어를 가운데 둔 필드와 HUD 를 그린다.
// 필드는 아틀라스 스프라이트로, 크기가 바뀌는 범위 효과는 작은 조각 스프라이트를 늘어놓아 그린다
void RenderWorld(const World& world, const SpriteSheet& art, const RenderOverlay& overlay);

}  // namespace survivor
