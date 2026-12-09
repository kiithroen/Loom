#include "CameraRig.h"

#include <algorithm>

#include "Framework/WorldSpace.h"
#include "Tuning.h"

namespace loomzero {

namespace {

// 로직 카메라 한 축의 반올림 전 목표. center 를 화면 가운데에 두고, 고정 구역 [lockMin, lockMin + lockSize) 가 있으면(lockSize > 0) 화면이 구역 안에
// 들게 자르되 구역이 화면보다 작으면 구역 가운데에 화면 가운데를 둔다. 그 뒤 CameraRoomAxis 로 방에 맞춘다. 방이 화면만 하면 0 이다
float AxisTarget(float center, float lockMin, float lockSize, float roomSize, float viewSize) {
    float pos = center - viewSize * 0.5f;
    if (lockSize > 0.0f) {
        pos = lockSize >= viewSize ? std::clamp(pos, lockMin, lockMin + lockSize - viewSize) : lockMin + (lockSize - viewSize) * 0.5f;
    }
    return CameraRoomAxis(pos, roomSize, viewSize);
}

}  // namespace

float CameraRoomAxis(float pos, float roomSize, float viewSize) {
    return roomSize >= viewSize ? std::clamp(pos, 0.0f, roomSize - viewSize) : roomSize - viewSize;
}

float CameraTween::Value() const {
    if (elapsed >= ticks) {
        return to;
    }
    const float t = static_cast<float>(elapsed) / static_cast<float>(ticks);
    return from + (to - from) * t * t * (3.0f - 2.0f * t);
}

void CameraTween::Start(float target, int durationTicks) {
    from = Value();
    to = target;
    ticks = std::max(0, durationTicks);
    elapsed = 0;
}

void CameraRig::SetPosition(int x, int y) {
    x_ = x;
    y_ = y;
    posX_ = static_cast<float>(x);
    posY_ = static_cast<float>(y);
}

void CameraRig::Target(const Room& room, int zone, float bodyX, float bodyY, float& outX, float& outY) const {
    float lockX = 0.0f;
    float lockW = 0.0f;
    float lockY = 0.0f;
    float lockH = 0.0f;
    if (zone >= 0) {
        const CameraLock& lock = room.cameraLocks[static_cast<size_t>(zone)];
        lockX = static_cast<float>(lock.tx * kTileSize);
        lockW = static_cast<float>(lock.w * kTileSize);
        lockY = static_cast<float>(lock.ty * kTileSize);
        lockH = static_cast<float>(lock.h * kTileSize);
    }
    outX = AxisTarget(bodyX + lead_, lockX, lockW, room.PixelWidth(), static_cast<float>(kVirtualWidth));
    outY = AxisTarget(bodyY, lockY, lockH, room.PixelHeight(), static_cast<float>(kViewHeight));
}

void CameraRig::Update(const Room& room, float bodyX, float bodyY) {
    const int zone = room.CameraLockAt(bodyX, bodyY);
    if (zone != lockZone_) {
        lockZone_ = zone;
        blendFromX_ = posX_;
        blendFromY_ = posY_;
        blendTicks_ = kTuning.cameraLockBlendTicks;
        blendElapsed_ = 0;
    }
    float targetX = 0.0f;
    float targetY = 0.0f;
    Target(room, zone, bodyX, bodyY, targetX, targetY);
    if (blendElapsed_ < blendTicks_) {
        // 바뀐 틱이 섞기의 첫 틱이다. blendTicks_ 번째 틱에 비율이 1 이 되어 목표와 같아진다
        ++blendElapsed_;
        const float t = static_cast<float>(blendElapsed_) / static_cast<float>(blendTicks_);
        const float s = t * t * (3.0f - 2.0f * t);
        targetX = blendFromX_ + (targetX - blendFromX_) * s;
        targetY = blendFromY_ + (targetY - blendFromY_) * s;
    }
    posX_ = targetX;
    posY_ = targetY;
    x_ = framework::SnapToPixel(posX_);
    y_ = framework::SnapToPixel(posY_);
}

void CameraRig::Snap(const Room& room, float bodyX, float bodyY) {
    lockZone_ = room.CameraLockAt(bodyX, bodyY);
    blendTicks_ = 0;
    blendElapsed_ = 0;
    Target(room, lockZone_, bodyX, bodyY, posX_, posY_);
    x_ = framework::SnapToPixel(posX_);
    y_ = framework::SnapToPixel(posY_);
}

void CameraRig::ResetLead(int facing) {
    leadDir_ = facing < 0 ? -1 : 1;
    turnTicks_ = 0;
    lead_ = static_cast<float>(leadDir_) * kTuning.cameraLead;
}

void CameraRig::StepLead(int moving) {
    if (moving != 0 && moving != leadDir_) {
        if (++turnTicks_ >= kTuning.cameraLeadTurnTicks) {
            leadDir_ = moving < 0 ? -1 : 1;
            turnTicks_ = 0;
        }
    } else {
        turnTicks_ = 0;
    }
    const float target = static_cast<float>(leadDir_) * kTuning.cameraLead;
    const float step = framework::PerTick(kTuning.cameraLeadSpeed);
    lead_ = lead_ < target ? std::min(target, lead_ + step) : std::max(target, lead_ - step);
}

void CameraRig::Step() {
    zoom_.Step();
    focusWeight_.Step();
    focusX_.Step();
    focusY_.Step();
}

void CameraRig::ResetZoomFocus() {
    zoom_ = {1.0f, 1.0f};
    focusWeight_ = {};
    focusX_ = {};
    focusY_ = {};
}

void CameraRig::Zoom(float zoom, int ticks) {
    zoom_.Start(std::clamp(zoom, kMinCameraZoom, kMaxCameraZoom), ticks);
}

void CameraRig::Focus(float x, float y, int ticks) {
    // 추적 중이었으면 초점 점을 바로 두고 섞는 비율만 옮긴다. 초점이 있었으면 그 점에서 새 점으로 옮긴다
    if (focusWeight_.to == 0.0f && focusWeight_.Done()) {
        focusX_.Start(x, 0);
        focusY_.Start(y, 0);
    } else {
        focusX_.Start(x, ticks);
        focusY_.Start(y, ticks);
    }
    focusWeight_.Start(1.0f, ticks);
}

void CameraRig::Follow(int ticks) { focusWeight_.Start(0.0f, ticks); }

RenderCamera CameraRig::View(const Room& current, bool scrolling) const {
    const float weight = focusWeight_.Value();
    const float zoom = zoom_.Value();
    if (zoom == 1.0f && weight == 0.0f) {
        return {static_cast<float>(x_), static_cast<float>(y_), 1.0f};
    }
    RenderCamera cam;
    cam.zoom = zoom;
    const float logicX = static_cast<float>(x_) + static_cast<float>(kVirtualWidth) * 0.5f;
    const float logicY = static_cast<float>(y_) + static_cast<float>(kViewHeight) * 0.5f;
    cam.x = logicX + (focusX_.Value() - logicX) * weight - cam.Width() * 0.5f;
    cam.y = logicY + (focusY_.Value() - logicY) * weight - cam.Height() * 0.5f;
    if (!scrolling) {
        // 축마다 방이 보이는 폭보다 넓으면 방 안으로 자른다. 좁으면 가로는 방을 가운데 두고, 세로는 로직 카메라처럼 방 아래끝을
        // 화면 아래끝에 맞춘다(배율 1 근처에서 로직 카메라와 이어진다)
        const float roomW = current.PixelWidth();
        cam.x = roomW >= cam.Width() ? std::clamp(cam.x, 0.0f, roomW - cam.Width()) : (roomW - cam.Width()) * 0.5f;
        cam.y = CameraRoomAxis(cam.y, current.PixelHeight(), cam.Height());
    }
    return cam;
}

}  // namespace loomzero
