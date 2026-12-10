#pragma once

#include <string>

#include "Art.h"
#include "Framework/PostFx.h"
#include "World.h"

namespace loomzero {

// 화면에 덧그리는 앱 상태
struct RenderOverlay {
    bool paused = false;
    bool hitBoxes = false;  // 판정(플레이어·잡몹 몸통, 피격 판정, 켜진 베기·공격 상자, 적 탄, 충돌 모양이 있는 기믹 사각형)을 테두리로 덧그린다
    // 그리기 카메라가 로직 카메라와 다를 때(연출 줌·초점) 로직 화면을 테두리로 덧그린다. 개발 구성에서는 지금 방의 카메라 고정 구역도 늘 덧그린다
    bool logicFrame = false;
    std::string loadError;
};

// UI 레이어 배율(framework::AppConfig::uiScale). HUD·띠·글자는 가상 해상도의 이 배수 레이어에 그린다
inline constexpr int kUiScale = 2;

// 가상 해상도(kVirtualWidth x kVirtualHeight) HDR 캔버스 전체에 그리기 카메라(World::ViewCamera)가 비추는 방을 그린다(HUD 는 UI 레이어가
// 그 위에 겹쳐 그린다). 연출 줌·초점이 없으면 그리기 카메라는 로직 카메라와 같고 픽셀이 1:1 이다.
// 줌 아웃이나 시야보다 낮은 방으로 방 밖이 보이면 방 밖 칸은 가장 가까운 방 칸이 고체인지 이어 받아 메운다.
// 야외 방(Room::backdrop)은 방보다 먼저 원경(하늘 그라데이션과 깊이 계수 레이어, Backdrop.h)을 깔고, 뒷벽이 없는 빈칸으로 원경이 비친다.
// 캐릭터(플레이어·잡몹)는 뒷벽 횃불과 폭발의 점광원 근처에서만 림 라이트를 받고, 어둡게 깐 뒷벽과 타일은 같은 빛을 확산으로 받는다.
// 아틀라스가 없으면(불러오기 실패) 판정 사각형을 도형으로 그린다
void RenderWorld(const World& world, const SpriteSheet& sheet, const RenderOverlay& overlay);

// UI 레이어(가상 해상도 × kUiScale, Canvas::BeginUi 안)에 HUD(세로 체력 게이지와 그 아래 끼운 속성 칩 아이콘, 개발 구성의 방 이름. 띠 없이 방 위에 겹친다),
// 일시정지, 오류 띠를 그린다. 글자는 한글 글꼴(framework::DrawDebugText)이고 칩 아이콘은 sheet 의 아틀라스에서 kUiScale 배로 그린다
void RenderUi(const World& world, const SpriteSheet& sheet, const RenderOverlay& overlay);

// 앱과 캡처 도구가 같이 쓰는 블룸 설정
framework::PostFxSettings BloomSettings();

}  // namespace loomzero
