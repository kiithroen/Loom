#include "Renderer.h"

#include <cmath>

#include "raylib.h"

namespace sideview {

namespace {

constexpr Color kSky{24, 28, 52, 255};
constexpr Color kHudBack{10, 10, 18, 255};
constexpr Color kHudText{220, 220, 236, 255};
constexpr Color kWall{78, 84, 120, 255};
constexpr Color kWallTop{136, 146, 196, 255};
constexpr Color kOneWay{170, 132, 92, 255};
constexpr Color kOneWayTop{226, 190, 140, 255};
constexpr Color kPlayer{84, 196, 255, 255};
constexpr Color kPlayerDash{196, 240, 255, 255};
constexpr Color kMob{236, 128, 64, 255};
constexpr Color kEye{250, 250, 250, 255};
constexpr Color kError{255, 96, 96, 255};

// 몸통 사각형과 바라보는 쪽 위에 눈 한 점을 그린다. 카메라 좌표는 정수로 내려 도트가 흔들리지 않게 한다
void DrawBody(const Body& body, int camX, Color color) {
    const int x = static_cast<int>(std::floor(body.x)) - camX;
    const int y = static_cast<int>(std::floor(body.y)) + kHudHeight;
    const int w = static_cast<int>(body.w);
    const int h = static_cast<int>(body.h);
    DrawRectangle(x, y, w, h, color);
    const int eyeX = body.facing > 0 ? x + w - 4 : x + 2;
    DrawRectangle(eyeX, y + 3, 2, 3, kEye);
}

}  // namespace

void RenderWorld(const World& world, const RenderOverlay& overlay) {
    ClearBackground(kSky);
    const Room& room = world.CurrentRoom();
    const int camX = static_cast<int>(std::floor(world.CameraX()));

    const int firstTx = camX / kTileSize;
    const int lastTx = (camX + kVirtualWidth) / kTileSize;
    for (int ty = 0; ty < room.height; ++ty) {
        for (int tx = firstTx; tx <= lastTx && tx < room.width; ++tx) {
            const int x = tx * kTileSize - camX;
            const int y = kHudHeight + ty * kTileSize;
            // 원웨이는 윗면만 있는 얇은 판으로 그린다
            if (room.IsOneWay(tx, ty)) {
                DrawRectangle(x, y, kTileSize, 5, kOneWay);
                DrawRectangle(x, y, kTileSize, 1, kOneWayTop);
                continue;
            }
            if (!room.IsSolid(tx, ty)) {
                continue;
            }
            DrawRectangle(x, y, kTileSize, kTileSize, kWall);
            if (!room.IsSolid(tx, ty - 1)) {
                DrawRectangle(x, y, kTileSize, 2, kWallTop);
            }
        }
    }
    for (const Mob& mob : world.Mobs()) {
        DrawBody(mob.body, camX, kMob);
    }
    // 대시 중이거나 대시 점프로 나는 동안은 밝게 그린다
    const Player& player = world.PlayerState();
    DrawBody(player.body, camX, player.dashTicks > 0 || player.dashJump ? kPlayerDash : kPlayer);

    DrawRectangle(0, 0, kVirtualWidth, kHudHeight, kHudBack);
    DrawText(room.name.c_str(), 6, 6, 10, kHudText);
    if (overlay.paused) {
        DrawText("PAUSE", kVirtualWidth - 40, 6, 10, kHudText);
    }
    if (!overlay.loadError.empty()) {
        DrawRectangle(0, kVirtualHeight - 14, kVirtualWidth, 14, kHudBack);
        DrawText(overlay.loadError.c_str(), 4, kVirtualHeight - 12, 10, kError);
    }
}

}  // namespace sideview
