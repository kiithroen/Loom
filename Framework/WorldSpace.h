#pragma once

// 게임 월드 좌표·시간 규약(Docs/framework.md "월드 좌표와 틱"). 모든 게임이 이 규약과 도우미를 쓴다. 헤더만이라 헤드리스 시뮬레이션도 쓴다.
//  - 위치: 월드 픽셀(float). 1 이 가상 해상도 캔버스의 1 픽셀이다. 원점은 게임이 정한 월드(방·필드)의 왼쪽 위다
//  - 축: +x 오른쪽, +y 아래. 각도는 라디안이고 0 이 +x 방향, 화면에서 시계 방향이 양수다
//  - 기준점: 오브젝트 위치는 충돌 모양(원·사각형)의 가운데다. 모서리는 MinEdge·MaxEdge, 사각형 값은 Left·Right·Top·Bottom 으로 구한다
//  - 비율: 속도 px/s, 가속도 px/s², 각속도 rad/s. 한 틱에 더할 양은 PerTick 으로 바꾼다(v += PerTick(a); x += PerTick(v))
//  - 시간 길이: 틱(int). 초로 적힌 값은 SecondsToTicks 로 바꾼다
//  - 타일: 맵 데이터의 정수 칸 번호다. 월드 좌표와는 TileOrigin·TileCenter·WorldToTile 로 오간다
//  - 화면: 카메라는 정수 픽셀이고, 그릴 자리는 ToScreen(월드, 카메라)다. 월드 좌표를 먼저 반올림하므로 카메라가 움직여도 오브젝트끼리의 간격이 흔들리지 않는다.
//    경사 바닥에 선 오브젝트의 발 높이는 SnapFootY 로 그린 x 에 맞춰 반올림한다

#include <cmath>

namespace framework {

// 고정 틱 레이트. 앱 루프(AppConfig::tickRate)와 시뮬레이션이 같이 쓴다
inline constexpr int kTickRate = 60;
inline constexpr float kTickSeconds = 1.0f / static_cast<float>(kTickRate);

// 초당 값(속도 px/s, 가속도 px/s², 각속도 rad/s)을 한 틱에 더할 양으로 바꾼다. 나눗셈 한 번이라 90 px/s 는 정확히 1.5 다
constexpr float PerTick(float perSecond) { return perSecond / static_cast<float>(kTickRate); }

// 초를 가장 가까운 틱 수로 바꾼다(0.5 는 0 에서 먼 쪽으로)
constexpr int SecondsToTicks(float seconds) {
    const float ticks = seconds * static_cast<float>(kTickRate);
    return static_cast<int>(ticks >= 0.0f ? ticks + 0.5f : ticks - 0.5f);
}

// 월드 픽셀을 정수 픽셀로 반올림한다. floor(v + 0.5) 라 음수 좌표에서도 반올림 방향이 같다
inline int SnapToPixel(float v) { return static_cast<int>(std::floor(v + 0.5f)); }

// 월드 좌표를 캔버스 좌표로 바꾼다. camera 는 캔버스 왼쪽 위에 오는 월드 정수 픽셀이다
inline int ToScreen(float world, int camera) { return SnapToPixel(world) - camera; }

// 기울기 slopeDy(가로 1픽셀에 바뀌는 y)인 바닥에 발 (x, footY)로 선 오브젝트를 그릴 발의 월드 정수 y. 발을 반올림한 x 까지 바닥을 따라
// 옮긴 뒤 반올림하므로 그린 발 높이가 그린 x 로만 정해진다. 두 축을 따로 반올림하면 경사를 지날 때 두 축이 서로 다른 틱에 한 칸씩
// 움직여 발이 바닥에서 1픽셀씩 떴다 앉는다(떨림)
inline int SnapFootY(float x, float footY, float slopeDy) {
    return SnapToPixel(footY + (static_cast<float>(SnapToPixel(x)) - x) * slopeDy);
}

// 가운데 기준 크기 size 인 모양의 작은 쪽·큰 쪽 모서리와, 모서리로부터의 가운데(면에 붙일 때 쓴다)
constexpr float MinEdge(float center, float size) { return center - size * 0.5f; }
constexpr float MaxEdge(float center, float size) { return center + size * 0.5f; }
constexpr float CenterFromMinEdge(float minEdge, float size) { return minEdge + size * 0.5f; }
constexpr float CenterFromMaxEdge(float maxEdge, float size) { return maxEdge - size * 0.5f; }

// 가운데 기준 사각형: x, y 가 가운데, w, h 가 크기인 값(몸통·탄 같은 게임 구조체)
template <typename T>
concept CenterBox = requires(const T& b) {
    static_cast<float>(b.x);
    static_cast<float>(b.y);
    static_cast<float>(b.w);
    static_cast<float>(b.h);
};

template <CenterBox Box>
constexpr float Left(const Box& b) { return MinEdge(static_cast<float>(b.x), static_cast<float>(b.w)); }
template <CenterBox Box>
constexpr float Right(const Box& b) { return MaxEdge(static_cast<float>(b.x), static_cast<float>(b.w)); }
template <CenterBox Box>
constexpr float Top(const Box& b) { return MinEdge(static_cast<float>(b.y), static_cast<float>(b.h)); }
template <CenterBox Box>
constexpr float Bottom(const Box& b) { return MaxEdge(static_cast<float>(b.y), static_cast<float>(b.h)); }
// 두 사각형이 넓이가 있게 겹치는지. 변끼리 맞닿기만 하면 겹치지 않는다
template <CenterBox A, CenterBox B>
constexpr bool BoxesOverlap(const A& a, const B& b) {
    return Left(a) < Right(b) && Right(a) > Left(b) && Top(a) < Bottom(b) && Bottom(a) > Top(b);
}

// 칸 번호와 월드 좌표. tileSize 는 게임 맵의 칸 크기(픽셀)다
constexpr float TileOrigin(int tile, int tileSize) { return static_cast<float>(tile * tileSize); }
constexpr float TileCenter(int tile, int tileSize) {
    return (static_cast<float>(tile) + 0.5f) * static_cast<float>(tileSize);
}
// 월드 좌표가 든 칸 번호. 음수 좌표도 아래로 내린다(-0.1 은 -1 칸)
inline int WorldToTile(float world, int tileSize) {
    return static_cast<int>(std::floor(world / static_cast<float>(tileSize)));
}

}  // namespace framework
