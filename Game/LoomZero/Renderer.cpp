#include "Renderer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "Backdrop.h"
#include "Framework/App.h"
#include "Framework/DevBuild.h"
#include "Framework/ErrorStrip.h"
#include "Framework/Profiler.h"
#include "Framework/SceneShader.h"
#include "Tuning.h"
#include "raylib.h"

namespace loomzero {

namespace {

namespace pal = atlas::palette;

constexpr Color kSky = ToColor(pal::kNight);
constexpr Color kHudBack{10, 10, 18, 255};
// 방 위에 겹친 HUD 의 글자 그림자와 체력 칸 받침
constexpr Color kHudShade{10, 10, 18, 170};
constexpr Color kHudText{220, 220, 236, 255};
constexpr Color kError{255, 96, 96, 255};
constexpr Color kHpFull{252, 216, 120, 255};
constexpr Color kHpEmpty{60, 60, 84, 255};
constexpr Color kBossHp{236, 120, 255, 255};
// 보스 체력 칸 아래 브레이크 게이지 막대: 남은 게이지, 브레이크 중 남은 브레이크 틱
constexpr Color kPoise{255, 186, 92, 255};
constexpr Color kBreakLeft{150, 236, 255, 255};

// 아틀라스가 없을 때 판정 사각형을 칠하는 색
constexpr Color kWall{78, 84, 120, 255};
constexpr Color kWallTop{136, 146, 196, 255};
constexpr Color kSpikeShape{214, 220, 236, 255};
constexpr Color kOneWay{170, 132, 92, 255};
constexpr Color kCrumble{224, 120, 47, 255};
constexpr Color kBreakable{120, 120, 156, 255};
constexpr Color kBreakableCrack{28, 26, 46, 255};
constexpr Color kDoorPost{52, 56, 84, 255};
constexpr Color kShutter{196, 176, 96, 255};
constexpr Color kShutterLocked{200, 72, 72, 255};
constexpr Color kPlayer{84, 196, 255, 255};
constexpr Color kPlayerDash{196, 240, 255, 255};
constexpr Color kMob{236, 128, 64, 255};
constexpr Color kBoss{200, 84, 220, 255};
constexpr Color kExplosion{255, 196, 96, 255};
constexpr Color kShot{255, 228, 96, 255};
constexpr Color kChargedShot{120, 255, 200, 255};
constexpr Color kEnemyShot{255, 92, 140, 255};
constexpr Color kHardShot{192, 102, 224, 255};
// 브레이크 중인 잡몹에 곱하는 색(기운이 빠진 푸른 기). 예고 구간에는 이 색과 흰 실루엣을 번갈아 그린다
constexpr Color kBrokenTint{150, 160, 230, 255};
// 확정 딜 타임(숨 고르기) 중인 잡몹에 곱하는 색. 브레이크의 푸른 기와 헷갈리지 않게 색은 빼지 않고 밝기만 낮춘다
constexpr Color kPunishTint{150, 144, 138, 255};
// 판정 테두리(RenderOverlay::hitBoxes): 지형 몸통, 피격 판정(잡몹은 몸통과 다를 때만), 켜진 베기·공격 상자, 기믹 사각형
constexpr Color kHitBody{120, 255, 160, 255};
constexpr Color kHitHurt{255, 200, 64, 255};
constexpr Color kHitAttack{255, 64, 64, 255};
// 적 탄 판정 원은 분홍 탄 빛에 묻히지 않게 보색으로 그린다
constexpr Color kHitEnemyShot{64, 232, 255, 255};
// 기믹 사각형 테두리
constexpr Color kHitGimmick{255, 140, 220, 255};
// 로직 화면 테두리(RenderOverlay::logicFrame)와, 함께 켜지는 카메라 고정 구역 테두리(개발 구성)
constexpr Color kLogicFrame{255, 236, 96, 255};
constexpr Color kCameraLockFrame{255, 120, 220, 255};
// 판정 테두리와 함께 켜지는 체크포인트 판정 구역 테두리(개발 구성)
constexpr Color kCheckpointFrame{176, 132, 255, 255};

// 체크포인트 임시 그림: 다시 시작 자리(아래 가운데)에 선 기둥과 그 위의 등(월드 픽셀). 꺼진 등은 어둡고, 켜진 등은 밝기 배율로 블룸이 번지게
// 밝히고 점광원 하나를 단다. 기둥은 칸 패스와 같은 재질로 횃불 빛을 받는다
constexpr Color kCheckpointPost{92, 98, 132, 255};
constexpr Color kCheckpointLampOff{44, 52, 72, 255};
constexpr Color kCheckpointLampOn{120, 240, 220, 255};
constexpr float kCheckpointLampBrightness = 3.0f;
constexpr int kCheckpointPostW = 4;
constexpr int kCheckpointPostH = 20;
constexpr int kCheckpointBaseW = 10;
constexpr int kCheckpointBaseH = 3;
constexpr int kCheckpointLampW = 8;
constexpr int kCheckpointLampH = 6;
constexpr int kCheckpointCapH = 2;
constexpr Color kCheckpointLightColor{120, 240, 220, 255};
constexpr float kCheckpointLightIntensity = 1.6f;
constexpr float kCheckpointLightRadius = 60.0f;

// 월드의 빛은 뒷벽 횃불마다 하나인 점광원뿐이다. 뒷벽·타일은 확산으로, 캐릭터는 림 라이트로 받는다. 깜빡임은 세기에 곱하는 배율의 진폭이다
constexpr Color kTorchLightColor{255, 150, 70, 255};
constexpr float kTorchLightIntensity = 2.0f;
constexpr float kTorchLightRadius = 72.0f;
constexpr float kTorchFlicker = 0.12f;
// 횃불 스프라이트 안의 불꽃 가운데 높이(픽셀). 점광원을 여기에 둔다
constexpr float kTorchFlameY = 4.5f;
// 폭발 점광원. 생길 때 가장 밝고 남은 틱 비율의 제곱으로 줄어 연기로 바뀔 때쯤 꺼진다.
// 점광원은 폭발처럼 크고 드문 효과에만 붙이고, 탄·불꽃 같은 자잘한 효과는 발광 텍셀과 블룸으로만 빛낸다
constexpr Color kExplosionLightColor{255, 190, 100, 255};
constexpr float kExplosionLightIntensity = 3.0f;
constexpr float kExplosionLightRadius = 64.0f;
// 같은 틱에 이 거리(화면 픽셀) 안에 생긴 폭발은 점광원 하나로 합친다
constexpr float kExplosionMergeDistance = 64.0f;
// 차지샷 머즐 플래시 점광원. 쏜 틱에 가장 밝고 남은 틱 비율의 제곱으로 준다. 일반 샷 플래시는 자잘하므로 발광 텍셀로만 빛낸다
constexpr Color kMuzzleLightColor{138, 230, 224, 255};
constexpr Color kVoltMuzzleLightColor{255, 228, 130, 255};  // Volt 속성 차지샷의 노란 빛
constexpr float kMuzzleLightIntensity = 2.0f;
constexpr float kMuzzleLightRadius = 56.0f;
// 캐릭터(플레이어·잡몹) 스프라이트의 림 라이트 세기와 안쪽으로 번지는 띠 폭. 덧그리는 잔상은 받지 않는다
constexpr float kCharacterRim = 1.0f;
constexpr float kCharacterRimWidth = 1.5f;
// 뒷벽(빈칸·원웨이·문 뒤) 밝기 배율과 횃불 빛 확산 세기. 어둡게 깔고 횃불 근처만 밝힌다
constexpr float kBackWallBrightness = 0.45f;
constexpr float kBackWallDiffuse = 1.0f;
// 고체·발판·문 밝기 배율과 횃불 빛 확산 세기. 뒷벽보다 밝게 두되 횃불 근처에서 뒷벽처럼 밝아지게 한다
constexpr float kTileBrightness = 0.65f;
constexpr float kTileDiffuse = 1.3f;
// 고체·발판의 림 라이트 세기와 띠 폭. 아틀라스의 타일 둘레 띠가 이어지는 쪽을 채워 두므로 덩어리 바깥 윤곽만 받는다(문은 받지 않는다)
constexpr float kTileRim = 1.0f;
constexpr float kTileRimWidth = 1.5f;

// HUD 세로 체력 게이지 칸(게임 픽셀). 칸은 아래부터 쌓는다. 플레이어는 칸 하나가 체력 1 이라 최대 체력이 늘면 게이지가 길어지고,
// 보스는 칸 수를 kBossHpPips 로 정해 두고 남은 체력 비율로 채운다(BossHpPipsFilled)
constexpr int kHpPipW = 6;
constexpr int kHpPipH = 3;
constexpr int kHpPipGap = 1;
constexpr int kBossHpPips = 16;
// 보스 게이지 안쪽 옆에 붙는 세로 브레이크 게이지 막대의 폭과 게이지와의 틈(게임 픽셀)
constexpr int kPoiseBarW = 2;
constexpr int kPoiseBarGap = 2;
// 브레이크 예고 깜빡임 주기(남은 브레이크 틱). 반 주기마다 흰 실루엣과 브레이크 색을 바꾼다
constexpr int kBreakBlinkTicks = 6;
// 숨 고르기 김(atlas::kSteam). kSteamIntervalTicks 마다 kSteamPerBurst 덩이씩 김 자리(World::SteamSourceOf)에서 피어올라
// kSteamLifeTicks 동안 커지며 옅어진다. 수명은 punishWarnTicks 를 넘지 않게 잘라, 예고 구간에 새 덩이를 멈추면 창이 닫히기 전에 김이 다 사라진다
constexpr int kSteamIntervalTicks = 4;
constexpr int kSteamPerBurst = 2;
constexpr int kSteamLifeTicks = 18;
constexpr float kSteamRisePerTick = 0.8f;

// 그리기 좌표의 원점. x·y 는 캔버스 왼쪽 위에 오는 월드 정수 픽셀이고, 그리기 좌표는 배율 1 의 캔버스 픽셀이다. w·h 는 캔버스에 걸치는
// 월드 픽셀 폭·높이다. 그리기 카메라에 배율이나 소수 원점이 있으면 그리기 좌표 p 를 캔버스 (p - (fracX, fracY)) * zoom 으로
// 옮긴다(BeginWorldTransform). 배율 1 이고 원점이 정수면 그리기 좌표가 곧 캔버스 좌표다
struct View {
    int x = 0;
    int y = 0;
    int w = kVirtualWidth;
    int h = kViewHeight;
    float zoom = 1.0f;
    float fracX = 0.0f;
    float fracY = 0.0f;

    bool Transformed() const { return zoom != 1.0f || fracX != 0.0f || fracY != 0.0f; }
    // 그리기 좌표를 캔버스 좌표로
    Vector2 ToCanvas(float px, float py) const {
        return {(px - fracX) * zoom, (py - fracY) * zoom};
    }
};

View ViewOf(const RenderCamera& cam) {
    View view;
    view.zoom = cam.zoom;
    view.x = static_cast<int>(std::floor(cam.x));
    view.fracX = cam.x - static_cast<float>(view.x);
    view.y = static_cast<int>(std::floor(cam.y));
    view.fracY = cam.y - static_cast<float>(view.y);
    // 소수 원점만큼 한 칸 더 걸친다
    view.w = static_cast<int>(std::ceil(cam.Width() + view.fracX));
    view.h = static_cast<int>(std::ceil(cam.Height() + view.fracY));
    return view;
}

// 그리기 카메라의 배율·소수 원점을 그리기 변환으로 건다. 변환이 없으면 아무것도 하지 않는다. EndWorldTransform 과 짝이다
void BeginWorldTransform(const View& view) {
    if (!view.Transformed()) {
        return;
    }
    Camera2D cam{};
    cam.offset = {0.0f, 0.0f};
    cam.target = {view.fracX, view.fracY};
    cam.zoom = view.zoom;
    BeginMode2D(cam);
}
void EndWorldTransform(const View& view) {
    if (view.Transformed()) {
        EndMode2D();
    }
}

// 월드 좌표를 캔버스 좌표로 바꾼다(framework::ToScreen)
int ScreenX(float x, const View& view) { return framework::ToScreen(x, view.x); }
int ScreenY(float y, const View& view) { return framework::ToScreen(y, view.y); }
// 칸 왼쪽 위의 캔버스 좌표
int TileScreenX(int tx, const View& view) { return ScreenX(framework::TileOrigin(tx, kTileSize), view); }
int TileScreenY(int ty, const View& view) { return ScreenY(framework::TileOrigin(ty, kTileSize), view); }

// 화면에 걸친 칸 범위. 방 밖은 자른다
struct TileSpan {
    int tx0 = 0;
    int tx1 = -1;
    int ty0 = 0;
    int ty1 = -1;
};
TileSpan VisibleTiles(const Room& room, const View& view) {
    return {std::max(0, framework::WorldToTile(static_cast<float>(view.x), kTileSize)),
            std::min(room.width - 1, framework::WorldToTile(static_cast<float>(view.x + view.w), kTileSize)),
            std::max(0, framework::WorldToTile(static_cast<float>(view.y), kTileSize)),
            std::min(room.height - 1, framework::WorldToTile(static_cast<float>(view.y + view.h), kTileSize))};
}

// 화면이 방 밖에 걸치는지(줌 아웃, 시야보다 낮은 방). 걸치면 방 밖 칸을 틈 칸처럼 메운다
bool ViewLeavesRoom(const Room& room, const View& view) {
    return view.x < 0 || view.y < 0 || static_cast<float>(view.x + view.w) > room.PixelWidth() ||
           static_cast<float>(view.y + view.h) > room.PixelHeight();
}

// 방 전환 스크롤 중 화면에 걸친 칸을 지금 방 칸 좌표의 한 격자로 본다. 옛 방은 (offsetTx, offsetTy) 칸에 붙는다
// (Transition::prevOffsetX·prevOffsetY 는 칸 크기의 배수다). 두 방은 좌우로 맞붙으므로 화면 안 칸의 열은 늘 한 방에 속하고,
// 그 방의 위아래 밖인 칸이 틈이다. 틈은 그 열의 가장 가까운 방 줄(아래 틈은 맨 아래 줄, 위 틈은 맨 위 줄)이 벽인지를 이어 받아,
// 구덩이 열 아래는 뚫린 채로, 나머지는 돌로 찬 채로 이어진다
struct TransitionGrid {
    const Room& room;
    const Room& prev;
    int offsetTx = 0;
    int offsetTy = 0;

    // 칸 (tx, ty) 의 열을 가진 방과 그 방 칸 좌표. 틈이면 y 가 방 위아래 밖이다
    struct Cell {
        const Room* room = nullptr;
        int x = 0;
        int y = 0;
    };
    Cell At(int tx, int ty) const {
        if (tx >= 0 && tx < room.width) {
            return {&room, tx, ty};
        }
        if ((offsetTx < 0 && tx < 0) || (offsetTx > 0 && tx >= room.width)) {
            return {&prev, tx - offsetTx, ty - offsetTy};
        }
        return {&room, tx, ty};
    }
    // 열을 가진 방의 위아래 밖이나, 두 방 어디에도 들지 않는 열(줌 아웃으로 보이는 방 왼쪽·오른쪽 밖)이 틈이다
    bool IsGap(int tx, int ty) const {
        const Cell c = At(tx, ty);
        return c.x < 0 || c.x >= c.room->width || c.y < 0 || c.y >= c.room->height;
    }
    bool IsWall(int tx, int ty) const {
        const Cell c = At(tx, ty);
        // 틈 칸은 가장 가까운 방 칸이 고체(벽·문)인지 이어 받아 문이 방 맨 위·아래에 닿아도 틈을 돌로 메운다
        if (c.x < 0 || c.x >= c.room->width || c.y < 0 || c.y >= c.room->height) {
            return c.room->IsSolid(std::clamp(c.x, 0, c.room->width - 1), std::clamp(c.y, 0, c.room->height - 1));
        }
        return c.room->IsWall(c.x, c.y);
    }
};

TransitionGrid MakeTransitionGrid(const World& world, const Transition& transition) {
    return {world.CurrentRoom(), world.Rooms()[static_cast<size_t>(transition.fromRoom)],
            framework::WorldToTile(transition.prevOffsetX, kTileSize), framework::WorldToTile(transition.prevOffsetY, kTileSize)};
}

// 전환이 없을 때 지금 방 하나의 격자. 방 밖 칸이 모두 틈이다
TransitionGrid MakeRoomGrid(const World& world) { return {world.CurrentRoom(), world.CurrentRoom(), 0, 0}; }

// 화면에 걸친 틈 칸마다 visit(tx, ty) 를 부른다
template <typename Visit>
void ForEachGapTile(const TransitionGrid& grid, const View& view, Visit visit) {
    const int tx0 = framework::WorldToTile(static_cast<float>(view.x), kTileSize);
    const int tx1 = framework::WorldToTile(static_cast<float>(view.x + view.w - 1), kTileSize);
    const int ty0 = framework::WorldToTile(static_cast<float>(view.y), kTileSize);
    const int ty1 = framework::WorldToTile(static_cast<float>(view.y + view.h - 1), kTileSize);
    for (int ty = ty0; ty <= ty1; ++ty) {
        for (int tx = tx0; tx <= tx1; ++tx) {
            if (grid.IsGap(tx, ty)) {
                visit(tx, ty);
            }
        }
    }
}

// --- 아틀라스가 없을 때의 도형 그리기 -------------------------------------------------------------------------

// 가운데 기준 사각형을 왼쪽 위 모서리부터 칠한다
template <typename Box>
void DrawBoxShape(const Box& box, const View& view, Color color) {
    DrawRectangle(ScreenX(Left(box), view), ScreenY(Top(box), view), static_cast<int>(box.w), static_cast<int>(box.h), color);
}

template <typename Box>
void DrawBoxOutline(const Box& box, const View& view, Color color) {
    DrawRectangleLines(ScreenX(Left(box), view), ScreenY(Top(box), view), static_cast<int>(box.w), static_cast<int>(box.h), color);
}

// 플레이어·잡몹 몸통, 피격 판정(잡몹은 시트 피격 상자로 몸통과 달라졌을 때만), 플레이어·잡몹의 켜진 공격 상자, 적 탄 판정 원, 지금 방 기믹 사각형을
// 테두리로 덧그린다
void DrawHitBoxes(const World& world, const View& view) {
    for (const Mob& mob : world.Mobs()) {
        DrawBoxOutline(mob.body, view, kHitBody);
        if (const HitBox hurt = world.MobHurtBox(mob);
            hurt.x != mob.body.x || hurt.y != mob.body.y || hurt.w != mob.body.w || hurt.h != mob.body.h) {
            DrawBoxOutline(hurt, view, kHitHurt);
        }
        HitBox mobAttack;
        if (world.MobAttackBox(mob, mobAttack)) {
            DrawBoxOutline(mobAttack, view, kHitAttack);
        }
    }
    const Player& player = world.PlayerState();
    if (player.deadTicks == 0) {
        DrawBoxOutline(player.body, view, kHitBody);
        DrawBoxOutline(world.PlayerHurtBox(), view, kHitHurt);
    }
    HitBox attack;
    if (world.PlayerAttackBox(attack)) {
        DrawBoxOutline(attack, view, kHitAttack);
    }
    for (const EnemyShot& shot : world.EnemyShots()) {
        DrawCircleLines(ScreenX(shot.x, view), ScreenY(shot.y, view), shot.radius, kHitEnemyShot);
    }
    for (const Gimmick& g : world.Gimmicks()) {
        if (g.shape != GimmickShape::None) {
            DrawBoxOutline(g, view, kHitGimmick);
        }
    }
}

void DrawRoomShapes(const World& world, int roomIndex, const View& view) {
    const Room& room = world.Rooms()[static_cast<size_t>(roomIndex)];
    const TileSpan span = VisibleTiles(room, view);
    for (int ty = span.ty0; ty <= span.ty1; ++ty) {
        for (int tx = span.tx0; tx <= span.tx1; ++tx) {
            const int x = TileScreenX(tx, view);
            const int y = TileScreenY(ty, view);
            if (room.IsOneWay(tx, ty)) {
                DrawRectangle(x, y, kTileSize, 5, kOneWay);
            } else if (room.IsSpike(tx, ty)) {
                DrawRectangle(x, y, kTileSize, kTileSize, kSpikeShape);
            } else if (room.IsWall(tx, ty)) {
                DrawRectangle(x, y, kTileSize, kTileSize, kWall);
                if (room.WallExposed(tx, ty, 0, -1)) {
                    DrawRectangle(x, y, kTileSize, 2, kWallTop);
                }
            } else if (const framework::TileShape shape = room.ShapeAt(tx, ty); framework::IsSlope(shape)) {
                // 빗면 아래를 1픽셀 기둥으로 칠한다. 기둥 높이는 기둥 가운데의 빗면 높이를 반올림한 것이다(45도는 1 ~ 칸 높이 전체)
                const framework::SlopeEdges e = framework::SlopeEdgesOf(shape);
                for (int i = 0; i < kTileSize; ++i) {
                    const float u = (static_cast<float>(i) + 0.5f) / static_cast<float>(kTileSize);
                    const float height = (static_cast<float>(e.left) + static_cast<float>(e.right - e.left) * u) * kTileSize * 0.5f;
                    const int h = static_cast<int>(std::floor(height + 0.5f));
                    DrawRectangle(x + i, y + kTileSize - h, 1, h, kWall);
                }
            }
        }
    }
    const bool locked = roomIndex == world.CurrentRoomIndex() && world.DoorsLocked();
    for (const Door& door : room.doors) {
        const int x = TileScreenX(door.side > 0 ? room.width - 1 : 0, view);
        const int y = TileScreenY(door.ty0, view);
        const int h = (door.ty1 - door.ty0 + 1) * kTileSize;
        const int shutter = static_cast<int>(std::lround((1.0f - world.DoorOpenAmount(roomIndex, door.side)) * static_cast<float>(h)));
        DrawRectangle(x + 2, y, kTileSize - 4, shutter, locked ? kShutterLocked : kShutter);
        DrawRectangle(x, y, 2, h, kDoorPost);
        DrawRectangle(x + kTileSize - 2, y, 2, h, kDoorPost);
    }
}

// 흔들리는 기믹(GimmickLook::Shake)을 좌우로 떠는 픽셀 오프셋. 그리기 상태를 바꾼 뒤 지난 틱 수(lookTicks)로 kShakePeriod 틱마다
// +1·-1 을 오가므로 결정적이다
constexpr int kShakePeriod = 2;
int GimmickShakeX(const Gimmick& g) {
    if (g.look != GimmickLook::Shake) {
        return 0;
    }
    return (g.lookTicks / kShakePeriod) % 2 == 0 ? 1 : -1;
}

// 보이는 기믹을 원웨이 칸 도형처럼 윗변 띠로 칠한다(무너지는 발판은 다른 색). 부서지는 벽은 사각형 전체를 칠하고 칸마다 대각선 금을 긋는다
template <typename Gimmicks>
void DrawGimmickShapes(const Gimmicks& gimmicks, const View& view) {
    for (const Gimmick& g : gimmicks) {
        if (!g.visible) {
            continue;
        }
        const int x = ScreenX(Left(g), view) + GimmickShakeX(g);
        const int y = ScreenY(Top(g), view);
        if (g.art == GimmickArt::BreakableWall) {
            DrawRectangle(x, y, static_cast<int>(g.w), static_cast<int>(g.h), kBreakable);
            for (int cy = 0; cy < static_cast<int>(g.h); cy += kTileSize) {
                for (int cx = 0; cx < static_cast<int>(g.w); cx += kTileSize) {
                    DrawLine(x + cx + 3, y + cy + 3, x + cx + kTileSize - 3, y + cy + kTileSize - 3, kBreakableCrack);
                }
            }
            continue;
        }
        DrawRectangle(x, y, static_cast<int>(g.w), 5, g.art == GimmickArt::CrumblePlatform ? kCrumble : kOneWay);
    }
}

// 틈 칸 중 벽인 칸을 벽 색으로 칠한다
void DrawGapShapes(const TransitionGrid& grid, const View& view) {
    ForEachGapTile(grid, view, [&](int tx, int ty) {
        if (grid.IsWall(tx, ty)) {
            DrawRectangle(TileScreenX(tx, view), TileScreenY(ty, view), kTileSize, kTileSize, kWall);
        }
    });
}

void DrawActorShapes(const World& world, const View& view) {
    for (const Mob& mob : world.Mobs()) {
        DrawBoxShape(mob.body, view, mob.flashTicks > 0 ? WHITE : (mob.boss ? kBoss : kMob));
    }
    const Player& player = world.PlayerState();
    if (player.deadTicks == 0) {
        const bool bright = player.dashTicks > 0 || player.dashJump;
        DrawBoxShape(player.body, view, bright ? kPlayerDash : kPlayer);
    }
    for (const Shot& shot : world.Shots()) {
        DrawCircle(ScreenX(shot.x, view), ScreenY(shot.y, view), shot.radius,
                   shot.charged ? kChargedShot : kShot);
    }
    for (const EnemyShot& shot : world.EnemyShots()) {
        DrawCircle(ScreenX(shot.x, view), ScreenY(shot.y, view), shot.radius, shot.kind == ShotKind::Hard ? kHardShot : kEnemyShot);
    }
    for (const Explosion& e : world.Explosions()) {
        DrawCircleLines(ScreenX(e.x, view), ScreenY(e.y, view), 6.0f, kExplosion);
    }
}

// --- 스프라이트 그리기 ---------------------------------------------------------------------------------------

// 다음 스프라이트부터 캐릭터 림 라이트를 켜거나 끈다. 머티리얼이 그대로면 배치가 끊기지 않는다
void UseCharacterRim(bool on) {
    framework::SpriteMaterial material;
    material.rim = on ? kCharacterRim : 0.0f;
    material.rimWidth = kCharacterRimWidth;
    framework::SetSpriteMaterial(material);
}

// 재생기의 지금 프레임을 피벗(시트의 pivot 슬라이스, 발밑 가운데)이 몸통 아래 가운데에 오게 그린다. 발 높이는 그린 x 에 맞춘다
// (World::DrawnFootY). 그리지 못하면 false
bool DrawOnFeet(const SpriteSheet& sheet, const World& world, const framework::SpriteAnimator& anim, const Body& body, const View& view,
                bool flipX, bool flash, Color tint = WHITE, float offsetX = 0.0f) {
    return sheet.DrawAnim(anim, ScreenX(body.x + offsetX, view), world.DrawnFootY(body, offsetX) - view.y, flipX, flash, tint);
}

// 월드 점 (x, y)에 스프라이트 가운데를 맞춘다
void DrawCentered(const SpriteSheet& sheet, const atlas::Sprite& sprite, float x, float y, const View& view, bool flipX = false) {
    sheet.Draw(sprite, ScreenX(x, view) - sprite.w / 2, ScreenY(y, view) - sprite.h / 2, flipX);
}

// 맞힌 자리 불꽃 종류의 프레임들
std::span<const atlas::Sprite> HitSparkFrames(HitSparkKind kind) {
    switch (kind) {
        case HitSparkKind::Saber: return atlas::kSaberHit;
        case HitSparkKind::Shot: return atlas::kShotHit;
        case HitSparkKind::ChargedShot: return atlas::kChargedHit;
        case HitSparkKind::Deflect: return atlas::kDeflectHit;
        case HitSparkKind::Cut: return atlas::kCutHit;
        case HitSparkKind::ChargedVolt: return atlas::kVoltChargedHit;
    }
    return atlas::kShotHit;
}

// 움직임 먼지 하나. 생긴 틱부터 지난 틱 수로 프레임을 고르게 나눠 고른다. 대시·착지 먼지는 그림 아래끝 가운데를, 벽 먼지·불꽃은 그림의
// 벽 쪽 아래 모서리를 기준점에 맞추고, facing 이 왼쪽이면 뒤집는다(그림은 오른쪽을 보는 플레이어 기준이다)
void DrawDust(const SpriteSheet& sheet, const Dust& d, const View& view) {
    std::span<const atlas::Sprite> frames = atlas::kLandDust;
    switch (d.kind) {
        case DustKind::Dash: frames = atlas::kDashDust; break;
        case DustKind::Land: frames = atlas::kLandDust; break;
        case DustKind::WallSlide: frames = atlas::kWallSpark; break;
        case DustKind::WallKick: frames = atlas::kWallKickDust; break;
    }
    const int total = std::max(1, kTuning.dustTicks);
    const int age = std::clamp(total - d.ticks, 0, total - 1);
    const atlas::Sprite& sprite = frames[static_cast<size_t>(age * static_cast<int>(frames.size()) / total)];
    const bool flip = d.facing < 0;
    const bool onWall = d.kind == DustKind::WallSlide || d.kind == DustKind::WallKick;
    const int x = ScreenX(d.x, view);
    const int left = onWall ? (flip ? x - sprite.w : x) : x - sprite.w / 2;
    sheet.Draw(sprite, left, ScreenY(d.y, view) - sprite.h, flip);
}

// 샷을 낸 뒤 지난 틱 수(낸 틱의 화면이 0). 머즐 플래시를 그리는 동안(muzzleFlashTicks 틱)이 아니면 -1 이다
int MuzzleAge(const Player& player, int64_t tick) {
    if (player.muzzleTick < 0 || player.deadTicks > 0) {
        return -1;
    }
    const int64_t age = tick - player.muzzleTick;
    return age >= 0 && age < kTuning.muzzleFlashTicks ? static_cast<int>(age) : -1;
}

// 버스터 끝(바라보는 쪽 몸통 끝, BusterY 높이)에 머즐 플래시를 그린다. 그림 뒤끝이 몸통에 한 텍셀 겹치고,
// 프레임은 플래시 틱을 프레임 수로 고르게 나눠 지난 틱 수로 고른다
void DrawMuzzleFlash(const SpriteSheet& sheet, const Player& player, const View& view, int64_t tick) {
    const int age = MuzzleAge(player, tick);
    if (age < 0) {
        return;
    }
    const auto& frames = !player.muzzleCharged ? atlas::kMuzzle
                         : player.muzzleElement == Element::Volt ? atlas::kVoltChargedMuzzle
                                                                 : atlas::kChargedMuzzle;
    constexpr int kFrames = static_cast<int>(std::size(atlas::kMuzzle));
    const int frame = std::min(kFrames - 1, age * kFrames / std::max(1, kTuning.muzzleFlashTicks));
    const atlas::Sprite& sprite = frames[frame];
    const Body& b = player.body;
    const int x = b.facing > 0 ? ScreenX(Right(b), view) - 1 : ScreenX(Left(b), view) + 1 - sprite.w;
    sheet.Draw(sprite, x, ScreenY(BusterY(b), view) - sprite.h / 2, b.facing < 0);
}

// 샷 그림(sprite, DrawCentered 로 그린다) 뒤끝에 한 텍셀 겹쳐 꼬리를 붙인다. 꼬리는 낸 자리에서 간 거리만큼만 샷 쪽 끝부터 보여
// 버스터 뒤로 늘어나지 않는다. 튕겨 나간 샷은 비스듬히 날아가므로 꼬리 없이 그린다
void DrawShotTrail(const SpriteSheet& sheet, const Shot& shot, const atlas::Sprite& sprite, const atlas::Sprite& trail, const View& view) {
    if (shot.deflected) {
        return;
    }
    const int len = std::min(trail.w, static_cast<int>(std::fabs(shot.x - shot.startX)));
    if (len <= 0) {
        return;
    }
    const int left = ScreenX(shot.x, view) - sprite.w / 2;
    const int top = ScreenY(shot.y, view) - trail.h / 2;
    if (shot.vx >= 0.0f) {
        sheet.DrawPart(trail, trail.w - len, 0, len, trail.h, left + 1 - len, top);
    } else {
        sheet.DrawPart(trail, trail.w - len, 0, len, trail.h, left + sprite.w - 1, top, true);
    }
}

void DrawPlayer(const SpriteSheet& sheet, const World& world, const Player& player, const View& view, int64_t tick) {
    if (player.deadTicks > 0) {
        return;
    }
    const Body& b = player.body;
    const bool flip = b.facing < 0;
    // 무적인 동안은 깜박이고, 맞은 직후 몇 틱은 흰 실루엣이다
    const bool flash = player.invulnTicks > kTuning.invulnTicks - 4;
    if (!flash && player.invulnTicks > 0 && tick % 4 >= 2) {
        return;
    }
    // 대시·대시 점프 중에는 지나온 쪽(6틱·3틱 전 자리)에 옅어지는 잔상 둘을 남긴다
    if (b.vx != 0.0f && (player.dashTicks > 0 || player.dashJump)) {
        const Color ghost = ToColor(pal::kTealLight);
        const float step = framework::PerTick(b.vx);
        UseCharacterRim(false);
        DrawOnFeet(sheet, world, player.anim.animator, b, view, flip, true, Fade(ghost, 0.2f), -step * 6.0f);
        DrawOnFeet(sheet, world, player.anim.animator, b, view, flip, true, Fade(ghost, 0.45f), -step * 3.0f);
    }
    UseCharacterRim(true);
    const bool drawn = DrawOnFeet(sheet, world, player.anim.animator, b, view, flip, flash);
    UseCharacterRim(false);
    if (!drawn) {
        DrawBoxShape(b, view, flash ? WHITE : kPlayer);
    }
    // 저스트 대시 성공 무적 동안은 민트색 실루엣을 2틱마다 덧그려 반짝인다(피격 무적의 깜박임과 구별된다)
    if (drawn && player.dodgeInvulnTicks > 0 && tick % 4 < 2) {
        DrawOnFeet(sheet, world, player.anim.animator, b, view, flip, true, Fade(ToColor(pal::kMint), 0.55f));
    }
    DrawMuzzleFlash(sheet, player, view, tick);

    // 버스터 충전 중이면 불꽃 셋이 몸통 둘레의 타원(몸통 반너비·반높이에 여백을 더한 반지름)을 시계 방향으로 돈다.
    // 다 모으면 모양·색이 바뀌고 더 빨리 돈다. Volt 속성 칩을 끼우고 있으면 다 모은 불꽃이 번개 조각이다
    if (player.charge != ChargeLevel::None) {
        const bool full = player.charge == ChargeLevel::Full;
        const float spin = full ? 21.0f : 10.8f;  // rad/s
        const float rx = b.w * 0.5f + 5.0f;
        const float ry = b.h * 0.5f + 2.0f;
        for (int i = 0; i < 3; ++i) {
            const float angle = static_cast<float>(tick) * framework::PerTick(spin) + static_cast<float>(i) * 2.0944f;
            const atlas::Sprite& spark = !full                                    ? atlas::kSpark[0]
                                         : world.EquippedChip() == Element::Volt ? atlas::kVoltChargeSpark
                                                                                 : atlas::kSpark[1];
            sheet.Draw(spark, ScreenX(b.x + std::cos(angle) * rx, view) - spark.w / 2, ScreenY(b.y + std::sin(angle) * ry, view) - spark.h / 2);
        }
    }
}

// 저스트 대시에 성공한 자리의 잔상. 그 틱의 플레이어 프레임을 옅은 민트색 실루엣으로 그리고 남은 틱 비율로 옅게 한다(청록 대시 잔상과 구별된다).
// 시트를 다시 읽어 프레임이 맞지 않으면 그리지 않는다
void DrawDodgeGhost(const SpriteSheet& sheet, const World& world, const View& view) {
    const DodgeGhost& ghost = world.Ghost();
    const framework::SpriteAnimSet* set = world.PlayerState().anim.animator.Set();
    if (ghost.ticks <= 0 || set == nullptr) {
        return;
    }
    const float life = static_cast<float>(ghost.ticks) / static_cast<float>(std::max(1, kTuning.dodgeGhostTicks));
    const Body& b = ghost.body;
    UseCharacterRim(false);
    sheet.DrawFrame(*set, ghost.frame, ScreenX(b.x, view), world.DrawnFootY(b) - view.y, b.facing < 0, true,
                    Fade(ToColor(pal::kMintLight), 0.85f * life));
}

// 브레이크 중이면 푸른 기를 곱해 그리고, 끝나기 전 예고 구간(World::BreakWarning)에는 남은 브레이크 틱으로 흰 실루엣을 번갈아 그린다.
// 확정 딜 타임(punishTicks) 중이면 어둡게 그린다(김은 DrawSteam). 브레이크가 시작되면 딜 타임이 지워지므로 둘은 겹치지 않는다
void DrawMob(const SpriteSheet& sheet, const World& world, const Mob& mob, const View& view) {
    const Body& b = mob.body;
    const bool blink = World::BreakWarning(mob) && (mob.breakTicks / (kBreakBlinkTicks / 2)) % 2 == 0;
    const bool flash = mob.flashTicks > 0 || blink;
    const bool flip = world.MobDrawnFlipped(mob);
    const Color tint = mob.breakTicks > 0 ? kBrokenTint : (mob.punishTicks > 0 ? kPunishTint : WHITE);
    if (!DrawOnFeet(sheet, world, mob.anim.animator, b, view, flip, flash, flash ? WHITE : tint)) {
        DrawBoxShape(b, view, flash ? WHITE : (mob.breakTicks > 0 || mob.punishTicks > 0 ? tint : (mob.boss ? kBoss : kMob)));
        return;
    }
    // 시트에 금 태그가 있으면 체력이 절반 이하일 때 그 첫 프레임을 겹친다(보스 갑각). 번쩍이는 동안은 겹치지 않는다
    const framework::SpriteAnimSet& set = *mob.anim.animator.Set();
    const int cracks = set.FindClip(kDamagedOverlayTag);
    if (!flash && cracks >= 0 && mob.hp * 2 <= mob.maxHp) {
        UseCharacterRim(false);
        sheet.DrawFrame(set, set.clips[static_cast<size_t>(cracks)].from, ScreenX(b.x, view), world.DrawnFootY(b) - view.y, flip, false);
        UseCharacterRim(true);
    }
    // 막기가 막은 직후에는 방패 번쩍임 태그 첫 프레임을 흰 실루엣으로 겹친다. 막기를 끈 뒤(방패를 내리거나 잃은 그림)에는 겹치지 않는다
    const int guardFlash = set.FindClip(kGuardFlashTag);
    if (mob.guarded && mob.guardFlashTicks > 0 && guardFlash >= 0) {
        UseCharacterRim(false);
        sheet.DrawFrame(set, set.clips[static_cast<size_t>(guardFlash)].from, ScreenX(b.x, view), world.DrawnFootY(b) - view.y, flip, true);
        UseCharacterRim(true);
    }
}

// 확정 딜 타임의 숨 고르기 김. 연 뒤 흐른 틱(punishLength - punishTicks)으로 덩이마다 피어난 틱을 정하므로 히트스톱에는 함께 멈춘다.
// 덩이는 김 자리(World::SteamSourceOf)의 폭 안에서 번호로 정한 자리에 피어 위로 오르고, 피어난 틱이 예고 구간(World::PunishWarning)이면 피우지 않는다
void DrawSteam(const SpriteSheet& sheet, const Mob& mob, const View& view) {
    if (mob.punishTicks <= 0) {
        return;
    }
    const int life = std::max(1, std::min(kSteamLifeTicks, kTuning.punishWarnTicks));
    const World::SteamSource source = World::SteamSourceOf(mob);
    const int elapsed = mob.punishLength - mob.punishTicks;
    const int first = std::max(0, (elapsed - life + 1 + kSteamIntervalTicks - 1) / kSteamIntervalTicks);
    for (int i = first; i * kSteamIntervalTicks <= elapsed; ++i) {
        const int born = i * kSteamIntervalTicks;
        if (mob.punishLength - born <= kTuning.punishWarnTicks) {
            break;
        }
        const int age = elapsed - born;
        const float fade = static_cast<float>(age) / static_cast<float>(life);
        const atlas::Sprite& sprite = atlas::kSteam[static_cast<size_t>(age * static_cast<int>(std::size(atlas::kSteam)) / life)];
        for (int k = 0; k < kSteamPerBurst; ++k) {
            // 덩이 번호로 고른 -3..3 칸을 김 폭에 펼치고, 바깥 칸일수록 옆으로 흩어진다
            const float lane = static_cast<float>(((i * kSteamPerBurst + k) * 5 + 3) % 7 - 3) / 3.0f;
            const float x = source.x + lane * source.width * 0.5f + static_cast<float>(age) * 0.2f * lane;
            const float y = source.y - static_cast<float>(age) * kSteamRisePerTick;
            sheet.Draw(sprite, ScreenX(x, view) - sprite.w / 2, ScreenY(y, view) - sprite.h / 2, false, false, Fade(WHITE, 0.95f * (1.0f - 0.7f * fade)));
        }
    }
}

// 셔터 문. 양옆 기둥은 늘 그리고, 셔터는 열린 만큼 위로 말려 올라가 아래부터 비운다. 셔터 판은 아래 테두리부터 위로 쌓는다
void DrawDoor(const SpriteSheet& sheet, const Door& door, int column, const View& view, float open, bool locked) {
    const int x = TileScreenX(column, view);
    const int y = TileScreenY(door.ty0, view);
    const int h = (door.ty1 - door.ty0 + 1) * kTileSize;
    const int shutter = static_cast<int>(std::lround((1.0f - open) * static_cast<float>(h)));
    if (shutter > 0) {
        const atlas::Sprite& slat = locked ? atlas::kShutterLocked : atlas::kShutter;
        const atlas::Sprite& rim = locked ? atlas::kShutterRimLocked : atlas::kShutterRim;
        const int rimY = y + shutter - rim.h;
        for (int top = rimY - slat.h; top + slat.h > y; top -= slat.h) {
            const int clip = std::max(0, y - top);
            sheet.DrawPart(slat, 0, clip, slat.w, slat.h - clip, x + 2, top + clip);
        }
        const int rimClip = std::max(0, y - rimY);
        sheet.DrawPart(rim, 0, rimClip, rim.w, rim.h - rimClip, x + 2, rimY + rimClip);
    }
    const atlas::Sprite& post = atlas::kDoorPost;
    for (int py = y; py < y + h; py += post.h) {
        const int ph = std::min(post.h, y + h - py);
        sheet.DrawPart(post, 0, 0, post.w, ph, x, py);
        sheet.DrawPart(post, 0, 0, post.w, ph, x + kTileSize - post.w, py);
    }
}

// 횃불 스프라이트의 왼쪽 위. 칸 가운데 아래쪽에 건다
int TorchScreenX(const Torch& torch, const View& view) { return TileScreenX(torch.tx, view) + (kTileSize - atlas::kTorch[0].w) / 2; }
int TorchScreenY(const Torch& torch, const View& view) { return TileScreenY(torch.ty, view) + kTileSize - 1 - atlas::kTorch[0].h; }

// 빛(캔버스 좌표, 반지름은 캔버스 픽셀)이 화면에 닿으면 lights 의 빈칸에 더한다. 칸이 다 차면 버린다(먼저 더한 빛이 남는다).
// 감쇠가 반지름에서 0 이라 화면에 막 닿는 빛을 더하거나 버려도 화면이 튀지 않는다
void AddLight(const framework::PointLight& light, std::span<framework::PointLight> lights, int& count) {
    const float r = light.radius;
    if (count >= static_cast<int>(lights.size()) || light.position.x < -r || light.position.x > kVirtualWidth + r ||
        light.position.y < -r || light.position.y > kVirtualHeight + r) {
        return;
    }
    lights[static_cast<size_t>(count++)] = light;
}

// 한 방의 횃불 점광원을 더한다. 세기는 횃불마다 위상이 다른 깜빡임을 곱한다
void AddTorchLights(const World& world, int roomIndex, const View& view, std::span<framework::PointLight> lights, int& count) {
    const Room& room = world.Rooms()[static_cast<size_t>(roomIndex)];
    const auto t = static_cast<float>(world.TickCount() % 100000);
    for (const Torch& torch : room.torches) {
        const Vector2 pos = view.ToCanvas(static_cast<float>(TorchScreenX(torch, view)) + atlas::kTorch[0].w * 0.5f,
                                          static_cast<float>(TorchScreenY(torch, view)) + kTorchFlameY);
        const float phase = static_cast<float>(CellHash(torch.tx, torch.ty) % 628) * 0.01f;
        const float wave = 0.6f * std::sin(t * 0.37f + phase) + 0.4f * std::sin(t * 0.91f + 2.1f * phase);
        AddLight({pos, kTorchLightRadius * view.zoom, kTorchLightColor, kTorchLightIntensity * (1.0f + kTorchFlicker * wave)}, lights,
                 count);
    }
}

// 체크포인트 등 가운데(월드 픽셀). 기둥 위에 얹은 등의 가운데다
Vector2 CheckpointLampCenter(const Checkpoint& cp) {
    return {cp.SpotX(), cp.SpotFeetY() - static_cast<float>(kCheckpointPostH) - static_cast<float>(kCheckpointLampH) * 0.5f};
}

// 한 방의 켜진 체크포인트 등마다 점광원을 더한다
void AddCheckpointLights(const World& world, int roomIndex, const View& view, std::span<framework::PointLight> lights, int& count) {
    const Room& room = world.Rooms()[static_cast<size_t>(roomIndex)];
    for (size_t i = 0; i < room.checkpoints.size(); ++i) {
        if (!world.CheckpointActive(roomIndex, static_cast<int>(i))) {
            continue;
        }
        const Vector2 lamp = CheckpointLampCenter(room.checkpoints[i]);
        AddLight({view.ToCanvas(static_cast<float>(ScreenX(lamp.x, view)), static_cast<float>(ScreenY(lamp.y, view))),
                  kCheckpointLightRadius * view.zoom, kCheckpointLightColor, kCheckpointLightIntensity},
                 lights, count);
    }
}

// 한 방의 체크포인트를 기둥(받침·기둥·갓)과 등으로 그린다. 아틀라스가 없어도 같은 도형이다. 방 위, 캐릭터 뒤에 그린다
void DrawCheckpoints(const World& world, int roomIndex, const View& view) {
    const Room& room = world.Rooms()[static_cast<size_t>(roomIndex)];
    if (room.checkpoints.empty()) {
        return;
    }
    framework::SpriteMaterial post;
    post.brightness = kTileBrightness;
    post.diffuse = kTileDiffuse;
    for (size_t i = 0; i < room.checkpoints.size(); ++i) {
        const Checkpoint& cp = room.checkpoints[i];
        const int x = ScreenX(cp.SpotX(), view);
        const int feet = ScreenY(cp.SpotFeetY(), view);
        const int lampTop = feet - kCheckpointPostH - kCheckpointLampH;
        framework::SetSpriteMaterial(post);
        DrawRectangle(x - kCheckpointBaseW / 2, feet - kCheckpointBaseH, kCheckpointBaseW, kCheckpointBaseH, kCheckpointPost);
        DrawRectangle(x - kCheckpointPostW / 2, feet - kCheckpointPostH, kCheckpointPostW, kCheckpointPostH, kCheckpointPost);
        DrawRectangle(x - kCheckpointBaseW / 2, lampTop - kCheckpointCapH, kCheckpointBaseW, kCheckpointCapH, kCheckpointPost);
        if (world.CheckpointActive(roomIndex, static_cast<int>(i))) {
            framework::SpriteMaterial lit;
            lit.brightness = kCheckpointLampBrightness;
            framework::SetSpriteMaterial(lit);
            DrawRectangle(x - kCheckpointLampW / 2, lampTop, kCheckpointLampW, kCheckpointLampH, kCheckpointLampOn);
        } else {
            framework::ResetSpriteMaterial();
            DrawRectangle(x - kCheckpointLampW / 2, lampTop, kCheckpointLampW, kCheckpointLampH, kCheckpointLampOff);
        }
    }
    framework::ResetSpriteMaterial();
}

// 지금 방의 폭발 점광원을 생긴 순서로 더한다. 같은 틱에 가까이(그리기 좌표 거리) 생긴 폭발은 처음 폭발 자리의 빛 하나로
// 합치고 합친 수의 제곱근만큼 반지름을 넓힌다. 겹친 빛이 한곳을 하얗게 태우거나 칸을 다 차지해 횃불을 밀어내지 않게 한다
void AddExplosionLights(const World& world, const View& view, std::span<framework::PointLight> lights, int& count) {
    struct Cluster {
        float x = 0.0f;
        float y = 0.0f;
        int ticks = 0;
        int members = 0;
    };
    std::array<Cluster, framework::kMaxPointLights> clusters{};
    int clusterCount = 0;
    for (const Explosion& e : world.Explosions()) {
        const auto x = static_cast<float>(ScreenX(e.x, view));
        const auto y = static_cast<float>(ScreenY(e.y, view));
        const auto it = std::find_if(clusters.begin(), clusters.begin() + clusterCount, [&](const Cluster& c) {
            return c.ticks == e.ticks && (c.x - x) * (c.x - x) + (c.y - y) * (c.y - y) <= kExplosionMergeDistance * kExplosionMergeDistance;
        });
        if (it != clusters.begin() + clusterCount) {
            it->members++;
        } else if (clusterCount < static_cast<int>(clusters.size())) {
            clusters[static_cast<size_t>(clusterCount++)] = {x, y, e.ticks, 1};
        }
    }
    const auto total = static_cast<float>(std::max(1, kTuning.explosionTicks));
    for (int i = 0; i < clusterCount; ++i) {
        const Cluster& c = clusters[static_cast<size_t>(i)];
        const float left = std::clamp(static_cast<float>(c.ticks) / total, 0.0f, 1.0f);
        AddLight({view.ToCanvas(c.x, c.y), kExplosionLightRadius * view.zoom * std::sqrt(static_cast<float>(c.members)), kExplosionLightColor,
                  kExplosionLightIntensity * left * left},
                 lights, count);
    }
}

// 차지샷 머즐 플래시가 그려지는 동안 그 자리(버스터 끝 조금 앞)에 점광원을 더한다. 빛 색은 샷에 실린 속성으로 고른다
void AddMuzzleLight(const World& world, const View& view, std::span<framework::PointLight> lights, int& count) {
    const Player& p = world.PlayerState();
    const int age = MuzzleAge(p, world.TickCount());
    if (age < 0 || !p.muzzleCharged) {
        return;
    }
    const Body& b = p.body;
    const float x = (b.facing > 0 ? Right(b) : Left(b)) + static_cast<float>(b.facing) * 3.0f;
    const float left = 1.0f - static_cast<float>(age) / static_cast<float>(std::max(1, kTuning.muzzleFlashTicks));
    AddLight({view.ToCanvas(static_cast<float>(ScreenX(x, view)), static_cast<float>(ScreenY(BusterY(b), view))), kMuzzleLightRadius * view.zoom,
              p.muzzleElement == Element::Volt ? kVoltMuzzleLightColor : kMuzzleLightColor, kMuzzleLightIntensity * left * left},
             lights, count);
}

// 방 타일 중 화면에 걸친 것을 목록 순서대로 그린다
void DrawRoomTiles(const SpriteSheet& sheet, const std::vector<RoomTile>& tiles, const View& view) {
    for (const RoomTile& tile : tiles) {
        if (tile.x + kTileSize <= view.x || tile.x >= view.x + view.w || tile.y + kTileSize <= view.y || tile.y >= view.y + view.h) {
            continue;
        }
        sheet.DrawTileId(tile.id, ScreenX(static_cast<float>(tile.x), view), ScreenY(static_cast<float>(tile.y), view), tile.flipX,
                         tile.flipY);
    }
}

// 뒷벽 패스(어둡게) → 횃불 → 칸 패스(림 라이트) → 문 순서로 방을 그린다. 타일은 방이 정한 목록(LDtk 타일 레이어나 코드 오토타일)이다
void DrawRoom(const SpriteSheet& sheet, const World& world, int roomIndex, const View& view) {
    const Room& room = world.Rooms()[static_cast<size_t>(roomIndex)];
    const TileSpan span = VisibleTiles(room, view);
    framework::SpriteMaterial backWall;
    backWall.brightness = kBackWallBrightness;
    backWall.diffuse = kBackWallDiffuse;
    framework::SetSpriteMaterial(backWall);
    DrawRoomTiles(sheet, room.backTiles, view);
    framework::ResetSpriteMaterial();
    const int64_t tick = world.TickCount();
    for (const Torch& torch : room.torches) {
        if (torch.tx >= span.tx0 && torch.tx <= span.tx1 && torch.ty >= span.ty0 && torch.ty <= span.ty1) {
            const int frame = static_cast<int>((tick / 6 + CellHash(torch.tx, torch.ty)) % 3);
            sheet.Draw(atlas::kTorch[frame], TorchScreenX(torch, view), TorchScreenY(torch, view));
        }
    }
    framework::SpriteMaterial tiles;
    tiles.brightness = kTileBrightness;
    tiles.diffuse = kTileDiffuse;
    tiles.rim = kTileRim;
    tiles.rimWidth = kTileRimWidth;
    framework::SetSpriteMaterial(tiles);
    DrawRoomTiles(sheet, room.frontTiles, view);
    // 문 기둥·셔터는 조각을 이어 그리므로 조각 경계가 윤곽으로 보이지 않게 림을 끈다
    tiles.rim = 0.0f;
    framework::SetSpriteMaterial(tiles);
    const bool locked = roomIndex == world.CurrentRoomIndex() && world.DoorsLocked();
    for (const Door& door : room.doors) {
        DrawDoor(sheet, door, door.side > 0 ? room.width - 1 : 0, view, world.DoorOpenAmount(roomIndex, door.side), locked);
    }
    framework::ResetSpriteMaterial();
}

// 보이는 기믹(visible)을 칸 패스 재질로 그린다. 발판(GimmickArt Platform·CrumblePlatform)은 사각형 맨 윗줄 칸마다 끝 조각(왼쪽 끝·가운데·
// 오른쪽 끝, AutoFrontTiles 와 같은 규칙)으로, 움직이는 발판은 타일셋의 원웨이 발판 타일, 무너지는 발판은 아틀라스의 금 간 판자다. 부서지는 벽은
// 사각형이 덮는 모든 칸에 아틀라스의 금 간 돌 블록을 한 장씩 그린다. 충돌 모양과 상관없이 그린다(무너져 떨어지는 동안도 그린다).
// 흔들리면 GimmickShakeX 만큼 옆으로 옮겨 그린다.
// 그림 왼쪽 위는 사각형 왼쪽 위를 정수 픽셀로 반올림한 자리라서 윗면에 선 몸통의 발(DrawnFootY)과 같은 줄에 온다
template <typename Gimmicks>
void DrawGimmicks(const SpriteSheet& sheet, const Gimmicks& gimmicks, const View& view) {
    framework::SpriteMaterial tiles;
    tiles.brightness = kTileBrightness;
    tiles.diffuse = kTileDiffuse;
    tiles.rim = kTileRim;
    tiles.rimWidth = kTileRimWidth;
    framework::SetSpriteMaterial(tiles);
    for (const Gimmick& g : gimmicks) {
        if (!g.visible) {
            continue;
        }
        const int x = ScreenX(Left(g), view) + GimmickShakeX(g);
        const int y = ScreenY(Top(g), view);
        const int columns = std::max(1, static_cast<int>(std::lround(g.w / static_cast<float>(kTileSize))));
        const int rows = g.art == GimmickArt::BreakableWall ? std::max(1, static_cast<int>(std::lround(g.h / static_cast<float>(kTileSize)))) : 1;
        if (x + columns * kTileSize <= 0 || x >= view.w || y + rows * kTileSize <= 0 || y >= view.h) {
            continue;
        }
        if (g.art == GimmickArt::BreakableWall) {
            for (int r = 0; r < rows; ++r) {
                for (int c = 0; c < columns; ++c) {
                    sheet.Draw(atlas::kBreakableWall, x + c * kTileSize, y + r * kTileSize);
                }
            }
            continue;
        }
        for (int i = 0; i < columns; ++i) {
            const int edge = i == 0 ? 0 : (i == columns - 1 ? 2 : 1);
            if (g.art == GimmickArt::CrumblePlatform) {
                const atlas::Sprite& piece = edge == 0 ? atlas::kCrumbleLeft : (edge == 2 ? atlas::kCrumbleRight : atlas::kCrumbleMid);
                sheet.Draw(piece, x + i * kTileSize, y);
            } else {
                const tileset::Tile& tile = edge == 0 ? tileset::kPlatformLeft : (edge == 2 ? tileset::kPlatformRight : tileset::kPlatformMid);
                sheet.DrawTileId(tile.id, x + i * kTileSize, y);
            }
        }
    }
    framework::ResetSpriteMaterial();
}

// 틈 칸(전환 틈, 줌 아웃으로 보이는 방 밖)을 방 오토타일과 같은 규칙으로 메운다. 뚫린 칸은 뒷벽 패스(야외 방이면 비운다), 벽 칸은 칸 패스 재질로 그리고,
// 타일 무늬는 그 열을 가진 방 칸 좌표로 고른다. 방 가장자리 돌은 방 밖을 고체로 보고 그려지므로(Room::IsSolid) 틈의 돌과 이음매 없이 이어진다
void DrawGapTiles(const SpriteSheet& sheet, const TransitionGrid& grid, const View& view) {
    framework::SpriteMaterial backWall;
    backWall.brightness = kBackWallBrightness;
    backWall.diffuse = kBackWallDiffuse;
    framework::SetSpriteMaterial(backWall);
    ForEachGapTile(grid, view, [&](int tx, int ty) {
        const TransitionGrid::Cell c = grid.At(tx, ty);
        // 야외 방의 뚫린 칸은 비워 원경이 비치게 한다
        if (grid.IsWall(tx, ty) || !c.room->backdrop.empty()) {
            return;
        }
        sheet.DrawTileId(AutoBackTileId(c.x, c.y), TileScreenX(tx, view), TileScreenY(ty, view));
        if (grid.IsWall(tx, ty - 1)) {
            sheet.DrawTileId(tileset::kBackShadow.id, TileScreenX(tx, view), TileScreenY(ty, view));
        }
    });
    framework::SpriteMaterial tiles;
    tiles.brightness = kTileBrightness;
    tiles.diffuse = kTileDiffuse;
    tiles.rim = kTileRim;
    tiles.rimWidth = kTileRimWidth;
    framework::SetSpriteMaterial(tiles);
    ForEachGapTile(grid, view, [&](int tx, int ty) {
        if (!grid.IsWall(tx, ty)) {
            return;
        }
        const int mask = (grid.IsWall(tx, ty - 1) ? 0 : 1) | (grid.IsWall(tx + 1, ty) ? 0 : 2) | (grid.IsWall(tx, ty + 1) ? 0 : 4) |
                         (grid.IsWall(tx - 1, ty) ? 0 : 8);
        const TransitionGrid::Cell c = grid.At(tx, ty);
        sheet.DrawTileId(AutoStoneTileId(c.x, c.y, mask), TileScreenX(tx, view), TileScreenY(ty, view));
    });
    framework::ResetSpriteMaterial();
}

// 원경을 화면에 그린다. 하늘 그라데이션을 깔고, 레이어를 먼 것부터 깊이 계수 배치(PlaceBackdropLayer)로 가로 반복해 그리며,
// 레이어 아래끝 밑은 그림 맨 아래 줄을 늘여 화면 아래끝까지 채운다. 기본 재질이라 점광원을 받지 않는다. 그림이 없으면 하늘만 깐다
void DrawBackdrop(const SpriteSheet& sheet, const Backdrop& backdrop, const RenderCamera& cam, float roomHeight) {
    constexpr float kAreaTop = 0.0f;
    constexpr float kAreaBottom = static_cast<float>(kVirtualHeight);
    constexpr float kViewW = static_cast<float>(kVirtualWidth);
    DrawRectangleGradientV(0, 0, kVirtualWidth, kViewHeight, ToColor(backdrop.skyTop), ToColor(backdrop.skyBottom));
    for (const BackdropLayer& layer : backdrop.layers) {
        const framework::AtlasTexture* texture = sheet.BackdropTexture(layer.image);
        if (texture == nullptr) {
            continue;
        }
        const float iw = static_cast<float>(texture->Width());
        const float ih = static_cast<float>(texture->Height());
        const BackdropPlacement p =
            PlaceBackdropLayer(layer, ih, cam.x, cam.y, cam.zoom, kViewW, static_cast<float>(kViewHeight), roomHeight);
        const float tileW = iw * p.scale;
        const float top = kAreaTop + p.originY;
        const float bottom = top + ih * p.scale;
        // 반복 조각 k 의 왼쪽 끝은 originX + k·tileW 다. 화면 왼쪽 끝을 덮는 조각부터 그린다
        for (int k = static_cast<int>(std::floor(-p.originX / tileW)); p.originX + static_cast<float>(k) * tileW < kViewW; ++k) {
            const float x = p.originX + static_cast<float>(k) * tileW;
            texture->Draw({0.0f, 0.0f, iw, ih}, {x, top, tileW, ih * p.scale}, false, false, false, WHITE);
            if (bottom < kAreaBottom) {
                texture->Draw({0.0f, ih - 1.0f, iw, 1.0f}, {x, bottom, tileW, kAreaBottom - bottom}, false, false, false, WHITE);
            }
        }
    }
}

void DrawActors(const SpriteSheet& sheet, const World& world, const View& view) {
    const int64_t tick = world.TickCount();
    // 흙먼지는 캐릭터 뒤에, 벽 불꽃은 몸통 위로 튀므로 캐릭터 앞에 그린다
    for (const Dust& d : world.Dusts()) {
        if (d.kind != DustKind::WallSlide) {
            DrawDust(sheet, d, view);
        }
    }
    DrawDodgeGhost(sheet, world, view);
    UseCharacterRim(true);
    for (const Mob& mob : world.Mobs()) {
        DrawMob(sheet, world, mob, view);
    }
    DrawPlayer(sheet, world, world.PlayerState(), view, tick);
    UseCharacterRim(false);
    for (const Mob& mob : world.Mobs()) {
        DrawSteam(sheet, mob, view);
    }
    for (const Dust& d : world.Dusts()) {
        if (d.kind == DustKind::WallSlide) {
            DrawDust(sheet, d, view);
        }
    }
    // 차지샷 그림·꼬리는 실린 속성(Shot::element)으로 고른다
    for (const Shot& shot : world.Shots()) {
        const auto phase = static_cast<size_t>((tick / 3) % 2);
        const bool volt = shot.charged && shot.element == Element::Volt;
        const atlas::Sprite& sprite = !shot.charged ? atlas::kShot[phase] : volt ? atlas::kVoltChargedShot[phase] : atlas::kChargedShot[phase];
        const atlas::Sprite& trail = !shot.charged ? atlas::kShotTrail[phase] : volt ? atlas::kVoltChargedTrail[phase] : atlas::kChargedTrail[phase];
        DrawShotTrail(sheet, shot, sprite, trail, view);
        DrawCentered(sheet, sprite, shot.x, shot.y, view, shot.vx < 0.0f);
    }
    // 적 탄 그림은 그림(ShotLook)과 종류(ShotKind)로 고른다
    for (const EnemyShot& shot : world.EnemyShots()) {
        const int phase = (tick / 4) % 2;
        const bool hard = shot.kind == ShotKind::Hard;
        const atlas::Sprite& sprite = shot.look == ShotLook::Volt ? (hard ? atlas::kVoltSpark[phase] : atlas::kVoltOrb[phase])
                                                                  : (hard ? atlas::kHardShot[phase] : atlas::kEnemyShot[phase]);
        DrawCentered(sheet, sprite, shot.x, shot.y, view);
    }
    // 폭발은 남은 틱에 따라 퍼지며 연기로 바뀐다
    constexpr int kFrames = static_cast<int>(sizeof(atlas::kExplosion) / sizeof(atlas::kExplosion[0]));
    for (const Explosion& e : world.Explosions()) {
        const float age = 1.0f - static_cast<float>(e.ticks) / static_cast<float>(std::max(1, kTuning.explosionTicks));
        const int frame = std::clamp(static_cast<int>(age * static_cast<float>(kFrames)), 0, kFrames - 1);
        DrawCentered(sheet, atlas::kExplosion[frame], e.x, e.y, view);
    }
    // 맞힌 자리 불꽃은 생긴 틱부터 지난 틱 수로 프레임을 고르게 나눠 고르고, facing 이 왼쪽이면 뒤집는다
    const int sparkTicks = std::max(1, kTuning.hitSparkTicks);
    for (const HitSpark& s : world.HitSparks()) {
        const std::span<const atlas::Sprite> frames = HitSparkFrames(s.kind);
        const int age = std::clamp(sparkTicks - s.ticks, 0, sparkTicks - 1);
        DrawCentered(sheet, frames[static_cast<size_t>(age * static_cast<int>(frames.size()) / sparkTicks)], s.x, s.y, view, s.facing < 0);
    }
}

// 아래 UI 함수는 UI 레이어 좌표(가상 해상도 × kUiScale)로 그린다. 글자는 한글 글꼴(framework::DrawDebugText) 한 줄이 UI 16픽셀이다
constexpr int kUiWidth = kVirtualWidth * kUiScale;
constexpr int kUiHeight = kVirtualHeight * kUiScale;
constexpr int kUiPad = 12;
// 방 위에 겹친 HUD 의 글자 그림자 거리와 체력 칸 받침 여백(UI 픽셀)
constexpr int kUiShadow = kUiScale;
constexpr int kUiPipBackPad = kUiScale;

// 방 위에 겹쳐 읽히게 그림자를 깔고 글자를 그린다
void DrawHudText(const char* text, int x, int y, Color color) {
    framework::DrawDebugText(text, x + kUiShadow, y + kUiShadow, kHudShade);
    framework::DrawDebugText(text, x, y, color);
}

constexpr int kHpGaugeW = kHpPipW * kUiScale;
// 체력 게이지 받침 아래끝과 속성 칩 아이콘 받침 위끝 사이(UI 픽셀)
constexpr int kChipIconGap = 2 * kUiScale;

// pips 칸 세로 게이지의 높이(UI 픽셀)
int HpGaugeHeight(int pips) {
    return pips * (kHpPipH + kHpPipGap) * kUiScale - kHpPipGap * kUiScale;
}

// 왼쪽 위가 (x, y) 인 세로 게이지에 pips 칸 가운데 filled 칸을 아래부터 채워 그린다. 칸 뒤에 반투명 받침을 깐다
void DrawHpGauge(int x, int y, int filled, int pips, Color full) {
    const int h = HpGaugeHeight(pips);
    DrawRectangle(x - kUiPipBackPad, y - kUiPipBackPad, kHpGaugeW + kUiPipBackPad * 2, h + kUiPipBackPad * 2, kHudShade);
    const int bottom = y + h;
    for (int i = 0; i < pips; ++i) {
        const int pipBottom = bottom - i * (kHpPipH + kHpPipGap) * kUiScale;
        DrawRectangle(x, pipBottom - kHpPipH * kUiScale, kHpGaugeW, kHpPipH * kUiScale, i < filled ? full : kHpEmpty);
    }
}

// 보스 체력 칸 kBossHpPips 가운데 채울 칸 수. 남은 체력 비율을 올림해서 체력이 0 보다 크면 적어도 한 칸, 가득하면 모든 칸이다
int BossHpPipsFilled(int hp, int maxHp) {
    if (hp <= 0 || maxHp <= 0) {
        return 0;
    }
    const int64_t filled = (static_cast<int64_t>(std::min(hp, maxHp)) * kBossHpPips + maxHp - 1) / maxHp;
    return static_cast<int>(filled);
}

// 보스 게이지(왼쪽 끝 gaugeX, 위 y)의 안쪽(왼쪽) 옆에 같은 높이의 세로 브레이크 게이지 막대를 그린다. 게이지가 없는 보스는 그리지 않는다.
// 평소에는 남은 게이지 비율, 브레이크 중에는 남은 브레이크 틱 비율을 아래부터 채우고 예고 구간에는 깜빡인다
void DrawPoiseBar(int gaugeX, int y, const Mob& boss) {
    if (boss.poiseMax <= 0) {
        return;
    }
    const int w = kPoiseBarW * kUiScale;
    const int barX = gaugeX - kPoiseBarGap * kUiScale - w;
    const int h = HpGaugeHeight(kBossHpPips);
    DrawRectangle(barX - kUiPipBackPad, y - kUiPipBackPad, w + kUiPipBackPad * 2, h + kUiPipBackPad * 2, kHudShade);
    DrawRectangle(barX, y, w, h, kHpEmpty);
    const bool broken = boss.breakTicks > 0;
    if (broken && World::BreakWarning(boss) && (boss.breakTicks / (kBreakBlinkTicks / 2)) % 2 == 0) {
        return;
    }
    const float fill = broken ? static_cast<float>(boss.breakTicks) / static_cast<float>(std::max(1, kTuning.breakTicks))
                              : static_cast<float>(boss.poise) / static_cast<float>(boss.poiseMax);
    const int fillH = static_cast<int>(std::lround(static_cast<float>(h) * std::clamp(fill, 0.0f, 1.0f)));
    DrawRectangle(barX, y + h - fillH, w, fillH, broken ? kBreakLeft : kPoise);
}

// 가운데 맞춰 그림자와 함께 그린다
void DrawCenteredText(const char* text, int y, Color color) {
    DrawHudText(text, (kUiWidth - framework::MeasureDebugText(text)) / 2, y, color);
}


}  // namespace

framework::PostFxSettings BloomSettings() {
    framework::PostFxSettings settings;
    return settings;
}

void RenderWorld(const World& world, const SpriteSheet& sheet, const RenderOverlay& overlay) {
    framework::ClearCanvas(kSky);
    // 화면 흔들림은 그리기 카메라에만 정수 캔버스 픽셀로 더한다(배율이 있으면 월드 픽셀로 나눈다). 방 밖이 비치면 아래에서 방 밖 칸을 메운다
    RenderCamera camera = world.ViewCamera();
    const auto [shakeX, shakeY] = world.Shake().Offset();
    camera.x += std::round(shakeX) / camera.zoom;
    camera.y += std::round(shakeY) / camera.zoom;
    const View view = ViewOf(camera);

    // 스크롤 중에는 새 방 좌표에서 (prevOffsetX, prevOffsetY) 에 붙은 옛 방도 함께 그린다
    const Transition& transition = world.CurrentTransition();
    const bool scrolling = transition.phase == TransitionPhase::Scrolling;
    View prevView = view;
    prevView.x -= framework::SnapToPixel(transition.prevOffsetX);
    prevView.y -= framework::SnapToPixel(transition.prevOffsetY);
    {
        // 방과 캐릭터가 같은 빛을 받는다. 칸이 모자라면 뒤엣것이 빠지므로 짧고 눈에 띄는 폭발·차지샷 머즐 플래시를 먼저, 지금 방의 켜진
        // 체크포인트 등(진행 표시라 횃불보다 앞), 지금 방 횃불, 스크롤 중이면 옛 방 체크포인트 등과 횃불 순서로 더한다
        std::array<framework::PointLight, framework::kMaxPointLights> lights{};
        int count = 0;
        AddExplosionLights(world, view, lights, count);
        AddMuzzleLight(world, view, lights, count);
        AddCheckpointLights(world, world.CurrentRoomIndex(), view, lights, count);
        AddTorchLights(world, world.CurrentRoomIndex(), view, lights, count);
        if (scrolling) {
            AddCheckpointLights(world, transition.fromRoom, prevView, lights, count);
            AddTorchLights(world, transition.fromRoom, prevView, lights, count);
        }
        framework::SetPointLights(std::span(lights.data(), static_cast<size_t>(count)));
    }
    // 야외 방(원경이 있는 방)이면 방보다 먼저 원경을 깐다. 스크롤 중에는 지금 방, 없으면 옛 방의 원경이다
    {
        const Backdrop* backdrop = FindBackdrop(world.CurrentRoom().backdrop);
        bool fromPrev = false;
        if (backdrop == nullptr && scrolling) {
            backdrop = FindBackdrop(world.Rooms()[static_cast<size_t>(transition.fromRoom)].backdrop);
            fromPrev = backdrop != nullptr;
        }
        if (backdrop != nullptr) {
            LOOM_PROFILE_SCOPE("Backdrop");
            RenderCamera prevCam = camera;
            if (fromPrev) {
                prevCam.x -= transition.prevOffsetX;
                prevCam.y -= transition.prevOffsetY;
            }
            const float height = fromPrev ? world.Rooms()[static_cast<size_t>(transition.fromRoom)].PixelHeight()
                                          : world.CurrentRoom().PixelHeight();
            DrawBackdrop(sheet, *backdrop, fromPrev ? prevCam : camera, height);
        }
    }
    BeginWorldTransform(view);
    {
        LOOM_PROFILE_SCOPE("Room");
        // 스크롤 중에는 두 방 사이 틈을, 아니면 그리기 카메라가 방 밖에 걸칠 때(줌 아웃) 방 밖 칸을 메운다
        const Room& room = world.CurrentRoom();
        std::optional<TransitionGrid> gaps;
        if (scrolling) {
            gaps.emplace(MakeTransitionGrid(world, transition));
        } else if (room.width > 0 && room.height > 0 && ViewLeavesRoom(room, view)) {
            gaps.emplace(MakeRoomGrid(world));
        }
        // 스크롤 중의 옛 방 기믹은 나갈 때 남긴 마지막 모습(Transition::prevGimmicks)이다
        if (scrolling) {
            if (sheet.IsLoaded()) {
                DrawRoom(sheet, world, transition.fromRoom, prevView);
                DrawGimmicks(sheet, transition.prevGimmicks, prevView);
            } else {
                DrawRoomShapes(world, transition.fromRoom, prevView);
                DrawGimmickShapes(transition.prevGimmicks, prevView);
            }
        }
        if (gaps) {
            if (sheet.IsLoaded()) {
                DrawGapTiles(sheet, *gaps, view);
            } else {
                DrawGapShapes(*gaps, view);
            }
        }
        if (sheet.IsLoaded()) {
            DrawRoom(sheet, world, world.CurrentRoomIndex(), view);
            DrawGimmicks(sheet, world.Gimmicks(), view);
        } else {
            DrawRoomShapes(world, world.CurrentRoomIndex(), view);
            DrawGimmickShapes(world.Gimmicks(), view);
        }
    }
    {
        LOOM_PROFILE_SCOPE("Actors");
        // 체크포인트는 방 위, 캐릭터 뒤다. 스크롤 중이면 옛 방 것도 그린다
        if (scrolling) {
            DrawCheckpoints(world, transition.fromRoom, prevView);
        }
        DrawCheckpoints(world, world.CurrentRoomIndex(), view);
        if (sheet.IsLoaded()) {
            DrawActors(sheet, world, view);
        } else {
            DrawActorShapes(world, view);
        }
        if (overlay.hitBoxes) {
            DrawHitBoxes(world, view);
        }
    }
    // 그리기 카메라가 로직 카메라와 다를 때 로직 화면(잡몹 범위·샷 화면의 기준)을 테두리로 덧그린다
    if (overlay.logicFrame && (view.Transformed() || view.x != world.CameraX() || view.y != world.CameraY())) {
        DrawRectangleLines(world.CameraX() - view.x, world.CameraY() - view.y, kVirtualWidth, kViewHeight, kLogicFrame);
    }
    // 개발 구성에서는 로직 화면 테두리를 켜면 지금 방의 카메라 고정 구역도 덧그리고(그리기 카메라가 로직 카메라와 같아도 그린다),
    // 판정 테두리를 켜면 지금 방의 체크포인트 판정 구역을 덧그린다
    if constexpr (framework::kDevBuild) {
        if (overlay.logicFrame) {
            for (const CameraLock& lock : world.CurrentRoom().cameraLocks) {
                DrawRectangleLines(lock.tx * kTileSize - view.x, lock.ty * kTileSize - view.y, lock.w * kTileSize, lock.h * kTileSize,
                                   kCameraLockFrame);
            }
        }
        if (overlay.hitBoxes) {
            for (const Checkpoint& cp : world.CurrentRoom().checkpoints) {
                DrawRectangleLines(cp.tx * kTileSize - view.x, cp.ty * kTileSize - view.y, cp.w * kTileSize, cp.h * kTileSize, kCheckpointFrame);
            }
        }
    }
    EndWorldTransform(view);
}

namespace {

// 끼운 속성 칩의 HUD 아이콘. 없으면 nullptr
const atlas::Sprite* ChipIcon(Element element) {
    switch (element) {
        case Element::Volt: return &atlas::kVoltChip;
        case Element::None:
        case Element::Count: break;
    }
    return nullptr;
}

// 플레이어 게이지(왼쪽 끝 gaugeX, 위 gaugeY, pips 칸) 바로 아래 가운데에 끼운 속성 칩 아이콘을 kUiScale 배로 그린다. 게이지처럼 반투명 받침을 깐다
void DrawChipIcon(const SpriteSheet& sheet, Element element, int gaugeX, int gaugeY, int pips) {
    const atlas::Sprite* icon = ChipIcon(element);
    if (icon == nullptr) {
        return;
    }
    const int w = icon->w * kUiScale;
    const int h = icon->h * kUiScale;
    const int x = gaugeX + kHpGaugeW / 2 - w / 2;
    const int y = gaugeY + HpGaugeHeight(pips) + kUiPipBackPad * 2 + kChipIconGap;
    DrawRectangle(x - kUiPipBackPad, y - kUiPipBackPad, w + kUiPipBackPad * 2, h + kUiPipBackPad * 2, kHudShade);
    sheet.DrawScaled(*icon, x, y, kUiScale);
}

}  // namespace

void RenderUi(const World& world, const SpriteSheet& sheet, const RenderOverlay& overlay) {
    LOOM_PROFILE_SCOPE("Hud");
    const Player& player = world.PlayerState();
    // HUD 는 띠 없이 방 위에 겹쳐 그린다. 플레이어 게이지는 왼쪽 위, 보스 게이지는 오른쪽 위에 맞춘다
    const int textY = kUiPad;
    DrawHpGauge(kUiPad, textY, player.hp, kTuning.playerMaxHp, kHpFull);
    DrawChipIcon(sheet, world.EquippedChip(), kUiPad, textY, kTuning.playerMaxHp);
    if constexpr (framework::kDevBuild) {
        // 방 이름은 개발 구성에서만 플레이어 게이지 오른쪽에 보인다
        DrawHudText(world.CurrentRoom().name.c_str(), kUiPad + kHpGaugeW + kUiPad, textY, kHudText);
    }
    if (const Mob* boss = world.FindBoss()) {
        const int x = kUiWidth - kUiPad - kHpGaugeW;
        DrawHpGauge(x, textY, BossHpPipsFilled(boss->hp, boss->maxHp), kBossHpPips, kBossHp);
        DrawPoiseBar(x, textY, *boss);
    }
    if (overlay.paused) {
        DrawCenteredText("일시정지", textY + framework::DebugTextHeight() + 8 * kUiScale, kHudText);
    }
    // 로드 오류가 먼저다. 없으면 스크립트 런타임 오류 중 첫 것(원인일 가능성이 가장 크다)을 보인다
    if (!overlay.loadError.empty()) {
        framework::DrawErrorStrip(overlay.loadError, kUiWidth, kUiHeight, kHudBack, kError);
    } else if (!world.RuntimeErrors().empty()) {
        framework::DrawErrorStrip(loom::FormatDiagnostic(world.RuntimeErrors().front()), kUiWidth, kUiHeight, kHudBack, kError);
    }
}

}  // namespace loomzero
