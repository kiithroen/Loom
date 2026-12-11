#pragma once

// 판정 모양(헤더만, raylib 없음). 가운데 기준 사각형(WorldSpace.h 의 CenterBox)과 원끼리 겹치는지, 선분이 처음 닿는 곳이 어디인지 묻는다.
// 공격·탄·접촉 판정에 쓰고 밀어내지는 않는다. 칸 격자와의 판정은 TileCollision.h 다(Docs/framework.md "타일 충돌")

#include <algorithm>
#include <cmath>

#include "Framework/WorldSpace.h"

namespace framework {

// 가운데 기준 원: x, y 가 가운데, radius 가 반지름인 값(탄·히트박스 같은 게임 구조체)
template <typename T>
concept CenterCircle = requires(const T& c) {
    static_cast<float>(c.x);
    static_cast<float>(c.y);
    static_cast<float>(c.radius);
};

// 두 원이 넓이가 있게 겹치는지. 맞닿기만 하면 겹치지 않는다
template <CenterCircle A, CenterCircle B>
constexpr bool CirclesOverlap(const A& a, const B& b) {
    const float r0 = static_cast<float>(a.radius);
    const float r1 = static_cast<float>(b.radius);
    if (!(r0 > 0.0f && r1 > 0.0f)) {
        return false;
    }
    const float dx = static_cast<float>(a.x) - static_cast<float>(b.x);
    const float dy = static_cast<float>(a.y) - static_cast<float>(b.y);
    const float r = r0 + r1;
    return dx * dx + dy * dy < r * r;
}

// 원과 사각형이 넓이가 있게 겹치는지. 원 가운데에서 사각형의 가장 가까운 점까지가 반지름보다 짧아야 한다(모서리 바깥 대각선은 겹치지 않는다)
template <CenterCircle C, CenterBox B>
constexpr bool CircleBoxOverlap(const C& c, const B& b) {
    const float cx = static_cast<float>(c.x);
    const float cy = static_cast<float>(c.y);
    const float r = static_cast<float>(c.radius);
    if (!(r > 0.0f)) {
        return false;
    }
    const float dx = cx - std::clamp(cx, Left(b), Right(b));
    const float dy = cy - std::clamp(cy, Top(b), Bottom(b));
    return dx * dx + dy * dy < r * r;
}

// 선분 (x0, y0) → (x1, y1) 이 사각형 안으로 처음 들어가는 곳의 비율 t(0 ~ 1)를 넣는다. 들어가지 않으면 false 이고, 변이나 모서리를 스치기만
// 해도 false 다. 시작점이 사각형 안이면 t 는 0 이다. 레이저·히트스캔을 몸통에 맞댈 때 쓴다(벽에 막히는 길이는 RaycastSolid 로 먼저 자른다)
template <CenterBox B>
bool SegmentHitsBox(float x0, float y0, float x1, float y1, const B& b, float& t) {
    // 축마다 사각형 두 변 사이에 드는 t 구간을 구해 겹친 구간의 시작을 고른다
    const float origin[2] = {x0, y0};
    const float delta[2] = {x1 - x0, y1 - y0};
    const float lo[2] = {Left(b), Top(b)};
    const float hi[2] = {Right(b), Bottom(b)};
    float enter = 0.0f;
    float exit = 1.0f;
    for (int axis = 0; axis < 2; ++axis) {
        if (delta[axis] == 0.0f) {
            if (origin[axis] <= lo[axis] || origin[axis] >= hi[axis]) {
                return false;
            }
            continue;
        }
        float t0 = (lo[axis] - origin[axis]) / delta[axis];
        float t1 = (hi[axis] - origin[axis]) / delta[axis];
        if (t0 > t1) {
            std::swap(t0, t1);
        }
        if (!(t0 <= t1)) {
            return false;
        }
        enter = std::max(enter, t0);
        exit = std::min(exit, t1);
    }
    if (enter >= exit) {
        return false;
    }
    t = enter;
    return true;
}

// 선분 (x0, y0) → (x1, y1) 이 원 안으로 처음 들어가는 곳의 비율 t(0 ~ 1)를 넣는다. 들어가지 않거나 스치기만 하면 false 다.
// 시작점이 원 안이면 t 는 0 이다. 굵기가 w 인 선분은 반지름에 w 를 더한 원으로 묻는다
template <CenterCircle C>
bool SegmentHitsCircle(float x0, float y0, float x1, float y1, const C& c, float& t) {
    const float r = static_cast<float>(c.radius);
    const float fx = x0 - static_cast<float>(c.x);
    const float fy = y0 - static_cast<float>(c.y);
    const float startInside = fx * fx + fy * fy - r * r;
    if (startInside < 0.0f) {
        t = 0.0f;
        return true;
    }
    const float dx = x1 - x0;
    const float dy = y1 - y0;
    const float a = dx * dx + dy * dy;
    if (a == 0.0f) {
        return false;
    }
    // |f + t d|^2 = r^2 의 작은 근. 시작점이 밖이면 두 근의 부호가 같아서, 작은 근이 0 ~ 1 일 때만 이번 선분에서 들어간다
    const float halfB = fx * dx + fy * dy;
    const float disc = halfB * halfB - a * startInside;
    if (!(disc > 0.0f)) {
        return false;
    }
    const float hit = (-halfB - std::sqrt(disc)) / a;
    if (!(hit >= 0.0f && hit < 1.0f)) {
        return false;
    }
    t = hit;
    return true;
}

}  // namespace framework
