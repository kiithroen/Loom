#pragma once

// 화면 가상 스틱(헤더만, raylib 없음). 앱 루프(Framework/App.cpp)가 프레임마다 지금 닿아 있는 터치 점을 넘겨 이동 축을 받고,
// 받침·손잡이 자리를 읽어 그린다. 좌표는 창 픽셀이다. 자리와 크기는 ComputeTouchLayout 이 정한다

#include <array>
#include <cmath>
#include <span>

namespace framework {

// 스틱이 기운 방향을 이동 축(InputState::moveX·moveY)으로 바꾸는 방식
enum class TouchStickMode {
    // 45도 칸 여덟 개. 축마다 -1·0·1 이라 키보드 방향키와 같다
    EightWay,
    // 기운 방향의 단위 벡터. 데드존을 넘으면 기운 정도와 상관없이 크기가 1 이다
    Analog,
    // 좌우 우선. 수평에서 60도 안이면 좌우만, 그 밖이면 위아래만 켠다. 대각이 없어서 달리다 손가락이 조금 내려가도 아래가 들어가지 않는다
    Horizontal,
};

struct TouchVec {
    float x = 0.0f;
    float y = 0.0f;
};

struct TouchRect {
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;

    // 왼쪽·위 끝은 안, 오른쪽·아래 끝은 밖이다
    constexpr bool Contains(TouchVec p) const { return p.x >= x && p.x < x + width && p.y >= y && p.y < y + height; }
};

// 터치 점 하나. id 는 손가락이 닿아 있는 동안 바뀌지 않는다
struct TouchPoint {
    int id = 0;
    TouchVec pos;
};

struct TouchStickGeometry {
    TouchVec rest;        // 쉬고 있을 때의 받침 가운데
    float radius = 0.0f;  // 받침 반지름. 손가락이 받침에서 이보다 멀어지면 받침이 따라온다
    float deadZone = 0.0f;  // 받침 가운데에서 이 거리까지는 기울이지 않은 것으로 본다
    TouchRect zone;       // 이 안에서 닿기 시작한 손가락만 잡는다
};

// offset(받침 가운데에서 손가락까지)을 mode 대로 이동 축으로 바꾼다. 데드존 안이면 0 이다
inline TouchVec TouchStickAxes(TouchVec offset, float deadZone, TouchStickMode mode) {
    const float len = std::sqrt(offset.x * offset.x + offset.y * offset.y);
    if (!(len > deadZone) || !(len > 0.0f)) {
        return {};
    }
    const float ux = offset.x / len;
    const float uy = offset.y / len;
    auto sign = [](float v) { return v > 0.0f ? 1.0f : -1.0f; };
    switch (mode) {
    case TouchStickMode::Analog:
        return {ux, uy};
    case TouchStickMode::Horizontal:
        // |ux| >= cos 60도 면 수평에서 60도 안이다
        if (std::abs(ux) >= 0.5f) {
            return {sign(ux), 0.0f};
        }
        return {0.0f, sign(uy)};
    case TouchStickMode::EightWay:
    default: {
        // 축과 67.5도 안이면(|성분| > sin 22.5도) 그 축을 켠다. 두 축이 다 켜지는 칸이 대각이다
        constexpr float kSin22_5 = 0.38268343f;
        return {std::abs(ux) > kSin22_5 ? sign(ux) : 0.0f, std::abs(uy) > kSin22_5 ? sign(uy) : 0.0f};
    }
    }
}

// 손가락 하나를 잡아 두는 가상 스틱. 잡은 손가락은 떼기 전까지 zone 밖으로 나가도 계속 스틱을 움직인다
class TouchStick {
public:
    // 한 프레임에 보는 터치 점의 최대 수. 넘는 점은 없는 것으로 본다
    static constexpr int kMaxPoints = 10;

    // 지금 닿아 있는 터치 점 전부로 스틱을 갱신하고 이동 축을 돌려준다.
    // 잡은 손가락이 있으면 어디로 가든 따라가고, 떼면 놓는다. 잡은 손가락이 없으면 zone 안에서 닿기 시작해 지금도 zone 안에 있는
    // 첫 점을 잡는다(zone 밖에서 닿아 미끄러져 들어온 손가락은 잡지 않는다). 잡을 때 손가락이 쉬는 받침 원 안이면 받침을 그 자리에
    // 두고, 밖이면 받침을 손가락 아래로 옮긴다. 손가락이 받침에서 radius 보다 멀어지면 받침을 끌어 radius 를 지킨다(돌아서기가 짧다).
    // capture 가 false 면 잡은 손가락을 놓고 이 프레임에는 잡지 않는다. 점마다 zone 안에서 닿기 시작했는지는 그래도 기억한다
    TouchVec Update(const TouchStickGeometry& g, std::span<const TouchPoint> points, TouchStickMode mode,
                    bool capture = true) {
        if (points.size() > static_cast<size_t>(kMaxPoints)) {
            points = points.first(static_cast<size_t>(kMaxPoints));
        }
        RememberStarts(g, points);
        if (!capture) {
            held_ = false;
            return {};
        }
        const TouchPoint* finger = held_ ? Find(points, heldId_) : nullptr;
        if (finger == nullptr) {
            held_ = false;
            for (const TouchPoint& p : points) {
                if (StartedInZone(p.id) && g.zone.Contains(p.pos)) {
                    finger = &p;
                    held_ = true;
                    heldId_ = p.id;
                    base_ = Distance(p.pos, g.rest) <= g.radius ? g.rest : p.pos;
                    break;
                }
            }
        }
        if (finger == nullptr) {
            return {};
        }
        finger_ = finger->pos;
        TouchVec offset{finger_.x - base_.x, finger_.y - base_.y};
        const float len = std::sqrt(offset.x * offset.x + offset.y * offset.y);
        if (len > g.radius && g.radius > 0.0f) {
            const float pull = (len - g.radius) / len;
            base_.x += offset.x * pull;
            base_.y += offset.y * pull;
            offset = {finger_.x - base_.x, finger_.y - base_.y};
        }
        return TouchStickAxes(offset, g.deadZone, mode);
    }

    void Reset() {
        held_ = false;
        startCount_ = 0;
    }

    bool Held() const { return held_; }
    // 잡은 손가락의 id. Held() 일 때만 뜻이 있다
    int HeldId() const { return heldId_; }
    // 받침 가운데와 손잡이 가운데(손가락 자리, 받침에서 radius 안). Held() 일 때만 뜻이 있다
    TouchVec Base() const { return base_; }
    TouchVec Knob() const { return finger_; }

private:
    struct Start {
        int id = 0;
        bool inZone = false;
    };

    static float Distance(TouchVec a, TouchVec b) { return std::hypot(a.x - b.x, a.y - b.y); }

    static const TouchPoint* Find(std::span<const TouchPoint> points, int id) {
        for (const TouchPoint& p : points) {
            if (p.id == id) {
                return &p;
            }
        }
        return nullptr;
    }

    bool StartedInZone(int id) const {
        for (int i = 0; i < startCount_; ++i) {
            if (starts_[static_cast<size_t>(i)].id == id) {
                return starts_[static_cast<size_t>(i)].inZone;
            }
        }
        return false;
    }

    // 지난 프레임에도 있던 점은 닿기 시작한 자리를 이어받고, 새 점은 지금 자리로 정한다. 뗀 점은 잊는다
    void RememberStarts(const TouchStickGeometry& g, std::span<const TouchPoint> points) {
        std::array<Start, kMaxPoints> next{};
        int count = 0;
        for (const TouchPoint& p : points) {
            bool inZone = g.zone.Contains(p.pos);
            for (int i = 0; i < startCount_; ++i) {
                if (starts_[static_cast<size_t>(i)].id == p.id) {
                    inZone = starts_[static_cast<size_t>(i)].inZone;
                    break;
                }
            }
            next[static_cast<size_t>(count++)] = {p.id, inZone};
        }
        starts_ = next;
        startCount_ = count;
    }

    bool held_ = false;
    int heldId_ = 0;
    TouchVec base_;
    TouchVec finger_;
    std::array<Start, kMaxPoints> starts_{};
    int startCount_ = 0;
};

}  // namespace framework
