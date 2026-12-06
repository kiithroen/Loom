#pragma once

#include <string>
#include <utility>
#include <vector>

#include "Art.h"
#include "Framework/Crt.h"
#include "Framework/OptionsMenu.h"
#include "World.h"

namespace game {

inline constexpr int kHudHeight = 20;
inline constexpr int kVirtualWidth = kMapWidth * kTileSize;
inline constexpr int kVirtualHeight = kHudHeight + kMapHeight * kTileSize;

struct RenderState {
    int playerWalkTicks = 0;
    bool paused = false;
    bool muted = false;
    bool debugHud = false;
    const std::string& loadError;
    const std::vector<std::string>& traceLogs;
    // 화면 터치 버튼을 쓰는 중이면 안내 문구를 키보드 키 대신 터치 버튼 이름으로 쓴다
    bool touchControls = false;
    // 일시정지 화면의 설정 줄과 그 값. 없으면 일시정지 화면에 설정 줄을 그리지 않는다
    const framework::OptionsMenu* optionsMenu = nullptr;
    framework::GameOptions options{};
};

// 20x10 타일 뷰포트가 focus(월드 픽셀)를 가운데에 두도록 카메라(캔버스 왼쪽 위에 오는 월드 정수 픽셀)를 구하고
// 방 경계 안으로 클램프한다. 방이 뷰포트보다 작으면 0 에 고정된다. 화면 좌표를 방 좌표로 되돌릴 때도 같은 값을 쓴다
std::pair<int, int> ComputeCameraOffset(const DungeonRoom& room, float focusX, float focusY);

// 가상 해상도 캔버스에 방·엔티티·이펙트·상단 HUD·디버그 오버레이를 순서대로 그린다
void RenderWorld(const SpriteAtlas& atlas, const World& world, int width, int height, const RenderState& state);

// 앱과 캡처 도구가 같이 쓰는 CRT 출력 설정
framework::CrtSettings CrtLook();

}  // namespace game
