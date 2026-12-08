#pragma once

#include "Room.h"

namespace loomzero {

// 캔버스는 위 kHudHeight 줄의 HUD 와 그 아래 카메라가 방을 비추는 kVirtualWidth x kViewHeight 영역이다
inline constexpr int kHudHeight = 20;
inline constexpr int kVirtualWidth = kViewTilesX * kTileSize;
inline constexpr int kViewHeight = kViewTilesY * kTileSize;
inline constexpr int kVirtualHeight = kHudHeight + kViewHeight;

// 연출 카메라의 배율 범위. 1 보다 크면 확대, 작으면 축소다
inline constexpr float kMinCameraZoom = 0.25f;
inline constexpr float kMaxCameraZoom = 4.0f;

// 틱 단위 연출 보간. Start 하면 지금 값에서 target 까지 durationTicks 틱 동안 smoothstep 으로 옮기고(0 이하면 바로 바꾼다),
// 끝나면 Value 는 정확히 target 이다
struct CameraTween {
    float from = 0.0f;
    float to = 0.0f;
    int ticks = 0;
    int elapsed = 0;

    float Value() const;
    bool Done() const { return elapsed >= ticks; }
    void Start(float target, int durationTicks);
    void Step() { elapsed = elapsed < ticks ? elapsed + 1 : elapsed; }
};

// 그리기 카메라. 월드 (x, y) 가 HUD 아래 방 영역의 왼쪽 위에 오고, 그 영역에 가로 Width(), 세로 Height() 월드 픽셀이 보인다.
// 연출 줌·초점이 꺼져 있으면 로직 카메라(World::CameraX·CameraY)와 같고 zoom 은 1 이다
struct RenderCamera {
    float x = 0.0f;
    float y = 0.0f;
    float zoom = 1.0f;

    float Width() const { return static_cast<float>(kVirtualWidth) / zoom; }
    float Height() const { return static_cast<float>(kViewHeight) / zoom; }
    // 방 영역 왼쪽 위에서 잰 캔버스 좌표(배율이 곱해진 픽셀)의 월드 좌표
    float WorldX(float areaX) const { return x + areaX / zoom; }
    float WorldY(float areaY) const { return y + areaY / zoom; }
};

// 카메라 한 축: 몸통 가운데를 화면 가운데에 두고 방 밖을 비추지 않게 자른 뒤 정수 픽셀로 반올림한다. 방이 화면만 하면 0 이다
int CameraAxis(float center, float roomSize, float viewSize);

// LoomZero 카메라. 로직 카메라(정수 픽셀. 잡몹이 사는 범위와 샷이 사라지는 화면을 정한다)와, 그리기만 바꾸는 연출 카메라(배율·초점 보간)를 갖는다.
// 방과 문 전환 상태는 World 가 인자로 넘긴다
class CameraRig {
public:
    // 로직 카메라. 캔버스 왼쪽 끝·방 영역 맨 위에 오는 월드 정수 픽셀이다
    int X() const { return x_; }
    int Y() const { return y_; }
    // 로직 카메라를 그대로 정한다(문 전환 스크롤)
    void SetPosition(int x, int y) {
        x_ = x;
        y_ = y;
    }
    // 로직 카메라를 (targetX, targetY) 가 화면 가운데에 오게 두되 room 밖을 비추지 않게 가로·세로를 따로 자르고 정수 픽셀로 반올림한다
    void Update(const Room& room, float targetX, float targetY);

    // 연출 보간을 한 틱 옮긴다. 이번 틱에 새로 건 보간은 다음 Step 부터 옮겨진다
    void Step();
    // 연출 카메라를 배율 1, 추적으로 되돌린다
    void ResetZoomFocus();
    // 배율을 kMinCameraZoom..kMaxCameraZoom 으로 잘라 ticks 틱 동안 옮긴다
    void Zoom(float zoom, int ticks);
    // 그리기 가운데를 월드 점 (x, y) 로 ticks 틱 동안 옮긴다. 이미 초점이 있으면 그 점에서 새 점으로 옮긴다
    void Focus(float x, float y, int ticks);
    // 그리기 가운데를 ticks 틱 동안 로직 카메라 가운데(추적)로 되돌린다
    void Follow(int ticks);
    // 마지막으로 정한 배율(보간이 끝나면 될 값)
    float ZoomTarget() const { return zoom_.to; }
    // 배율이나 초점이 옮겨지는 중인지
    bool Moving() const { return !zoom_.Done() || !focusWeight_.Done() || !focusX_.Done() || !focusY_.Done(); }
    // 지금 그리기 카메라. scrolling(문 전환 스크롤 중)이 아니면 축마다 지금 방 current 가 보이는 폭보다 넓으면 방 밖을 비추지 않게 자르고,
    // 좁으면 방을 가운데 둔다. 배율 1 이고 초점이 없으면 로직 카메라 그대로다
    RenderCamera View(const Room& current, bool scrolling) const;

private:
    int x_ = 0;
    int y_ = 0;
    // 연출 카메라. 그리기 가운데는 로직 카메라 가운데와 초점 (focusX_, focusY_) 를 focusWeight_(0 추적 ~ 1 초점) 로 섞은 점이다
    CameraTween zoom_{1.0f, 1.0f};
    CameraTween focusWeight_;
    CameraTween focusX_;
    CameraTween focusY_;
};

}  // namespace loomzero
