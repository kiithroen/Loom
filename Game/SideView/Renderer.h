#pragma once

#include <string>

#include "Art.h"
#include "Framework/PostFx.h"
#include "World.h"

namespace sideview {

// 화면에 덧그리는 앱 상태
struct RenderOverlay {
    bool paused = false;
    bool hitBoxes = false;  // 판정(플레이어·잡몹 몸통, 잡몹의 켜진 공격 상자)을 테두리로 덧그린다
    std::string loadError;
};

// 가상 해상도(kVirtualWidth x kVirtualHeight) HDR 캔버스에 HUD 와 카메라가 비추는 방을 그린다. 캐릭터(플레이어·잡몹·보스)는
// 뒷벽 횃불과 폭발의 점광원 근처에서만 림 라이트를 받고, 어둡게 깐 뒷벽과 타일은 같은 빛을 확산으로 받는다. 아틀라스가 없으면(불러오기 실패) 판정 사각형을 도형으로 그린다
void RenderWorld(const World& world, const SpriteSheet& sheet, const RenderOverlay& overlay);

// 앱과 캡처 도구가 같이 쓰는 블룸 설정
framework::PostFxSettings BloomSettings();

}  // namespace sideview
