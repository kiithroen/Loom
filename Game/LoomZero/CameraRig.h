#pragma once

#include "Room.h"

namespace loomzero {

// 캔버스(16:9) 전체가 카메라가 방을 비추는 영역이고, HUD 는 UI 레이어가 그 위에 겹쳐 그린다. 세로 시야 kViewHeight 는 칸으로
// 나누어떨어지지 않는다. 시야보다 낮은 방은 방 아래끝을 화면 아래끝에 맞추고 위쪽 방 밖은 렌더러가 메운다
inline constexpr int kVirtualWidth = kViewTilesX * kTileSize;
inline constexpr int kVirtualHeight = kVirtualWidth * 9 / 16;
inline constexpr int kViewHeight = kVirtualHeight;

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

// 그리기 카메라. 월드 (x, y) 가 캔버스 왼쪽 위에 오고, 캔버스에 가로 Width(), 세로 Height() 월드 픽셀이 보인다.
// 연출 줌·초점이 꺼져 있으면 로직 카메라(World::CameraX·CameraY)와 같고 zoom 은 1 이다
struct RenderCamera {
    float x = 0.0f;
    float y = 0.0f;
    float zoom = 1.0f;

    float Width() const { return static_cast<float>(kVirtualWidth) / zoom; }
    float Height() const { return static_cast<float>(kViewHeight) / zoom; }
    // 캔버스 좌표(배율이 곱해진 픽셀)의 월드 좌표
    float WorldX(float areaX) const { return x + areaX / zoom; }
    float WorldY(float areaY) const { return y + areaY / zoom; }
};

// 로직 카메라 한 축의 방 자르기. 방이 시야 이상이면 pos 를 방 안으로 자르고, 시야보다 작으면(세로로 낮은 방) 방 아래끝을 화면 아래끝에
// 맞춘 자리(음수)다. 그래서 낮은 방은 위쪽 방 밖이 보이고 그 자리를 HUD 가 덮는다
float CameraRoomAxis(float pos, float roomSize, float viewSize);

// LoomZero 카메라. 로직 카메라(정수 픽셀. 잡몹이 사는 범위와 샷이 사라지는 화면을 정한다)와, 그리기만 바꾸는 연출 카메라(배율·초점 보간)를 갖는다.
// 로직 카메라의 목표는 몸통 가운데에 가로 선행 오프셋(Lead)을 더한 점을 화면 가운데에 두고, 몸통 가운데가 든 고정 구역(Room::cameraLocks)이 있으면
// 축마다 그 안으로 자른 뒤(구역이 화면보다 작은 축은 구역 가운데에 화면 가운데를 둔다) 방 밖을 비추지 않게 자른 자리다(방이 시야보다 낮으면
// 방 아래끝을 화면 아래끝에 맞춘다, CameraRoomAxis). 방과 문 전환 상태는 World 가 인자로 넘긴다
class CameraRig {
public:
    // 로직 카메라. 캔버스 왼쪽 끝·맨 위에 오는 월드 정수 픽셀이다
    int X() const { return x_; }
    int Y() const { return y_; }
    // 로직 카메라를 그대로 정한다(문 전환 스크롤). 고정 구역 상태는 건드리지 않는다
    void SetPosition(int x, int y);
    // 한 틱 따라간다. 몸통 가운데 (bodyX, bodyY) 가 든 고정 구역이 지난 틱과 다르면 그 순간 자리에서 시작해 cameraLockBlendTicks 틱 동안
    // 틱마다 새로 구한 목표로 smoothstep 으로 섞어 옮기고(섞는 중에 또 바뀌면 그 순간 자리에서 다시 시작한다), 다 섞이면 목표를 바로 따라간다.
    // 정수 픽셀 반올림은 섞은 뒤에 한다
    void Update(const Room& room, float bodyX, float bodyY);
    // 섞지 않고 목표에 바로 맞추고 고정 구역 상태를 지금 자리로 정한다(Reset·다시 시작·문 전환 시작)
    void Snap(const Room& room, float bodyX, float bodyY);
    // 가로 선행 오프셋(월드 픽셀). 목표 x 에 더한다
    float Lead() const { return lead_; }
    // 선행 방향을 facing 으로 두고 오프셋을 facing × cameraLead 로 바로 맞춘다(Reset·다시 시작)
    void ResetLead(int facing);
    // 선행 오프셋을 한 틱 옮긴다. moving 은 이번 틱 플레이어가 선행을 끄는 쪽(-1·1, 아니면 0)이다. 지금 선행 방향과 반대쪽이 cameraLeadTurnTicks 틱
    // 이어지면(0·1 이면 바로) 선행 방향을 바꾸고, 0 이거나 같은 쪽이면 세던 틱을 버린다. 오프셋은 방향 × cameraLead 로 틱마다 PerTick(cameraLeadSpeed)
    // 만큼까지 선형으로 다가간다
    void StepLead(int moving);
    // 지금 고정 구역(room.cameraLocks 인덱스, 없으면 -1)과 섞는 중인지
    int LockZone() const { return lockZone_; }
    bool LockBlending() const { return blendElapsed_ < blendTicks_; }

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
    // 좁으면 가로는 방을 가운데 두고 세로는 방 아래끝을 화면 아래끝에 맞춘다(배율 1 의 로직 카메라와 이어지게). 배율 1 이고 초점이 없으면
    // 로직 카메라 그대로다
    RenderCamera View(const Room& current, bool scrolling) const;

private:
    // 몸통 가운데 (bodyX, bodyY) 와 고정 구역 zone(-1 이면 없음)으로 정한 반올림 전 목표
    void Target(const Room& room, int zone, float bodyX, float bodyY, float& outX, float& outY) const;

    int x_ = 0;
    int y_ = 0;
    // 반올림 전 로직 카메라. 고정 구역이 바뀌면 이 자리에서 섞기 시작한다
    float posX_ = 0.0f;
    float posY_ = 0.0f;
    int lockZone_ = -1;
    // 고정 구역 섞기: blendFrom 에서 blendTicks_ 틱 동안. blendElapsed_ >= blendTicks_ 이면 섞지 않는다
    float blendFromX_ = 0.0f;
    float blendFromY_ = 0.0f;
    int blendTicks_ = 0;
    int blendElapsed_ = 0;
    float lead_ = 0.0f;
    int leadDir_ = 1;
    int turnTicks_ = 0;  // 선행 방향과 반대쪽으로 이어 움직인 틱
    // 연출 카메라. 그리기 가운데는 로직 카메라 가운데와 초점 (focusX_, focusY_) 를 focusWeight_(0 추적 ~ 1 초점) 로 섞은 점이다
    CameraTween zoom_{1.0f, 1.0f};
    CameraTween focusWeight_;
    CameraTween focusX_;
    CameraTween focusY_;
};

}  // namespace loomzero
