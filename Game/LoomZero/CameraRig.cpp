#include "CameraRig.h"

#include <algorithm>

#include "Framework/WorldSpace.h"

namespace loomzero {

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

int CameraAxis(float center, float roomSize, float viewSize) {
    return framework::SnapToPixel(std::clamp(center - viewSize * 0.5f, 0.0f, std::max(0.0f, roomSize - viewSize)));
}

void CameraRig::Update(const Room& room, float targetX, float targetY) {
    x_ = CameraAxis(targetX, room.PixelWidth(), static_cast<float>(kVirtualWidth));
    y_ = CameraAxis(targetY, room.PixelHeight(), static_cast<float>(kViewHeight));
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
        // 축마다 방이 보이는 폭보다 넓으면 방 안으로 자르고, 좁으면 방을 가운데 둔다
        auto fit = [](float pos, float view, float room) {
            return room >= view ? std::clamp(pos, 0.0f, room - view) : (room - view) * 0.5f;
        };
        cam.x = fit(cam.x, cam.Width(), current.PixelWidth());
        cam.y = fit(cam.y, cam.Height(), current.PixelHeight());
    }
    return cam;
}

}  // namespace loomzero
