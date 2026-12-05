#include "Renderer.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

#include "Tuning.h"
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
constexpr Color kDoorPost{52, 56, 84, 255};
constexpr Color kShutter{196, 176, 96, 255};
constexpr Color kShutterLine{120, 104, 52, 255};
constexpr Color kPlayer{84, 196, 255, 255};
constexpr Color kPlayerDash{196, 240, 255, 255};
constexpr Color kMob{236, 128, 64, 255};
constexpr Color kMobFlash{255, 255, 255, 255};
constexpr Color kMobShell{132, 136, 156, 255};
constexpr Color kBoss{200, 84, 220, 255};
constexpr Color kShutterLocked{200, 72, 72, 255};
constexpr Color kShutterLockedLine{110, 36, 36, 255};
constexpr Color kBossHp{236, 120, 255, 255};
constexpr Color kEnemyShot{255, 92, 140, 255};
constexpr Color kEnemyShotCore{255, 220, 232, 255};
constexpr Color kEye{250, 250, 250, 255};
constexpr Color kShot{255, 228, 96, 255};
constexpr Color kChargedShot{120, 255, 200, 255};
constexpr Color kChargedCore{236, 255, 248, 255};
constexpr Color kCharging{255, 228, 96, 255};
constexpr Color kCharged{120, 255, 200, 255};
constexpr Color kExplosion{255, 196, 96, 255};
constexpr Color kError{255, 96, 96, 255};
constexpr Color kHpFull{252, 216, 120, 255};
constexpr Color kHpEmpty{60, 60, 84, 255};
constexpr Color kBannerBack{10, 10, 18, 220};
constexpr Color kBannerTitle{255, 228, 96, 255};

// HUD 체력 칸. 칸 하나가 체력 1 이다
constexpr int kHpPipW = 3;
constexpr int kHpPipH = 8;
constexpr int kHpPipGap = 1;

// 몸통 사각형과 바라보는 쪽 위에 눈 한 점을 그린다(eye 가 거짓이면 눈을 감춘다). 카메라 좌표는 정수로 내려 도트가 흔들리지 않게 한다
void DrawBody(const Body& body, int camX, Color color, bool eye = true) {
    const int x = static_cast<int>(std::floor(body.x)) - camX;
    const int y = static_cast<int>(std::floor(body.y)) + kHudHeight;
    const int w = static_cast<int>(body.w);
    const int h = static_cast<int>(body.h);
    DrawRectangle(x, y, w, h, color);
    if (eye) {
        const int eyeX = body.facing > 0 ? x + w - 4 : x + 2;
        DrawRectangle(eyeX, y + 3, 2, 3, kEye);
    }
}

// 막는 잡몹은 눈을 감춘 껍질 색으로 그린다. 보스는 따로 색이 있고, 막는 동안은 번쩍인다
void DrawMob(const Mob& mob, int camX, int64_t tick) {
    if (mob.boss) {
        const bool blink = mob.guarded && tick % 4 < 2;
        DrawBody(mob.body, camX, mob.flashTicks > 0 || blink ? kMobFlash : kBoss);
    } else if (mob.flashTicks > 0) {
        DrawBody(mob.body, camX, kMobFlash);
    } else if (mob.guarded) {
        DrawBody(mob.body, camX, kMobShell, false);
    } else {
        DrawBody(mob.body, camX, kMob);
    }
}

void DrawEnemyShot(const EnemyShot& shot, int camX) {
    const int x = static_cast<int>(std::floor(shot.x)) - camX;
    const int y = static_cast<int>(std::floor(shot.y)) + kHudHeight;
    const int w = static_cast<int>(shot.w);
    const int h = static_cast<int>(shot.h);
    DrawRectangle(x, y, w, h, kEnemyShot);
    DrawRectangle(x + 2, y + 2, w - 4, h - 4, kEnemyShotCore);
}

// 충전 중이면 몸통 둘레에 깜박이는 테를 두른다. 다 모으면 색이 바뀌고 더 빨리 깜박인다
void DrawCharge(const Player& player, int camX, int64_t tick) {
    if (player.charge <= 0) {
        return;
    }
    const int period = player.charge >= 2 ? 4 : 8;
    if (tick % period >= period / 2) {
        return;
    }
    const Body& b = player.body;
    const int x = static_cast<int>(std::floor(b.x)) - camX - 1;
    const int y = static_cast<int>(std::floor(b.y)) + kHudHeight - 1;
    DrawRectangleLines(x, y, static_cast<int>(b.w) + 2, static_cast<int>(b.h) + 2, player.charge >= 2 ? kCharged : kCharging);
}

void DrawShot(const Shot& shot, int camX) {
    const int x = static_cast<int>(std::floor(shot.x)) - camX;
    const int y = static_cast<int>(std::floor(shot.y)) + kHudHeight;
    const int w = static_cast<int>(shot.w);
    const int h = static_cast<int>(shot.h);
    if (!shot.charged) {
        DrawRectangle(x, y, w, h, kShot);
        return;
    }
    DrawRectangle(x, y, w, h, kChargedShot);
    DrawRectangle(x + 2, y + 2, w - 4, h - 4, kChargedCore);
}

// 폭발은 남은 틱에 따라 퍼지며 옅어지는 고리다. 앞 절반에는 가운데에 불덩이를 함께 그린다
void DrawExplosion(const Explosion& e, int camX, int totalTicks) {
    const float age = 1.0f - static_cast<float>(e.ticks) / static_cast<float>(std::max(1, totalTicks));
    const int cx = static_cast<int>(std::lround(e.x)) - camX;
    const int cy = static_cast<int>(std::lround(e.y)) + kHudHeight;
    const float radius = 3.0f + age * 9.0f;
    const Color color = Fade(kExplosion, 1.0f - age * 0.7f);
    if (age < 0.5f) {
        DrawCircle(cx, cy, radius * 0.6f, color);
    }
    DrawCircleLines(cx, cy, radius, color);
}

// 셔터 문. 양옆 기둥은 늘 그리고, 셔터는 열린 만큼 위로 말려 올라가 아래부터 비운다. 잠긴 문은 붉게 그린다
void DrawDoor(const Door& door, int column, int camX, float open, bool locked) {
    const int x = column * kTileSize - camX;
    const int y = kHudHeight + door.ty0 * kTileSize;
    const int h = (door.ty1 - door.ty0 + 1) * kTileSize;
    const int shutter = static_cast<int>(std::lround((1.0f - open) * static_cast<float>(h)));
    DrawRectangle(x + 2, y, kTileSize - 4, shutter, locked ? kShutterLocked : kShutter);
    for (int line = 3; line < shutter; line += 4) {
        DrawRectangle(x + 2, y + line, kTileSize - 4, 1, locked ? kShutterLockedLine : kShutterLine);
    }
    DrawRectangle(x, y, 2, h, kDoorPost);
    DrawRectangle(x + kTileSize - 2, y, 2, h, kDoorPost);
}

// 방 하나를 그린다. camX 는 그 방 좌표에서의 카메라 x 다
void DrawRoom(const World& world, int roomIndex, int camX) {
    const Room& room = world.Rooms()[static_cast<size_t>(roomIndex)];
    const int firstTx = std::max(0, static_cast<int>(std::floor(static_cast<float>(camX) / kTileSize)));
    const int lastTx = std::min(room.width - 1, static_cast<int>(std::floor(static_cast<float>(camX + kVirtualWidth) / kTileSize)));
    for (int ty = 0; ty < room.height; ++ty) {
        for (int tx = firstTx; tx <= lastTx; ++tx) {
            const int x = tx * kTileSize - camX;
            const int y = kHudHeight + ty * kTileSize;
            // 원웨이는 윗면만 있는 얇은 판으로 그린다. 문은 아래에서 따로 그린다
            if (room.IsOneWay(tx, ty)) {
                DrawRectangle(x, y, kTileSize, 5, kOneWay);
                DrawRectangle(x, y, kTileSize, 1, kOneWayTop);
                continue;
            }
            if (room.IsDoor(tx, ty) || !room.IsSolid(tx, ty)) {
                continue;
            }
            DrawRectangle(x, y, kTileSize, kTileSize, kWall);
            if (!room.IsSolid(tx, ty - 1)) {
                DrawRectangle(x, y, kTileSize, 2, kWallTop);
            }
        }
    }
    const bool locked = roomIndex == world.CurrentRoomIndex() && world.DoorsLocked();
    for (const Door& door : room.doors) {
        DrawDoor(door, door.side > 0 ? room.width - 1 : 0, camX, world.DoorOpenAmount(roomIndex, door.side), locked);
    }
}

// 라벨 뒤에 체력 칸을 왼쪽부터 채워 그린다
void DrawHpBar(int x, int y, const char* label, int hp, int maxHp, Color full) {
    DrawText(label, x, y, 10, kHudText);
    const int barX = x + MeasureText(label, 10) + 4;
    for (int i = 0; i < maxHp; ++i) {
        DrawRectangle(barX + i * (kHpPipW + kHpPipGap), y, kHpPipW, kHpPipH, i < hp ? full : kHpEmpty);
    }
}

}  // namespace

// 어빌리티를 쓰는 조작
const char* AbilityHint(Ability ability) {
    switch (ability) {
        case Ability::Slide: return "DOWN + DASH";
    }
    return "";
}

// 얻은 어빌리티 이름과 조작을 HUD 바로 아래 띠에 그린다(방 위쪽 두 줄쯤을 가린다)
void DrawAbilityBanner(Ability ability) {
    char title[48];
    std::snprintf(title, sizeof(title), "%s UNLOCKED", AbilityName(ability));
    for (char* c = title; *c; ++c) {
        *c = static_cast<char>(std::toupper(static_cast<unsigned char>(*c)));
    }
    const char* hint = AbilityHint(ability);
    const int y = kHudHeight + 2;
    DrawRectangle(0, y, kVirtualWidth, 34, kBannerBack);
    DrawText(title, (kVirtualWidth - MeasureText(title, 20)) / 2, y + 3, 20, kBannerTitle);
    DrawText(hint, (kVirtualWidth - MeasureText(hint, 10)) / 2, y + 23, 10, kHudText);
}

void RenderWorld(const World& world, const RenderOverlay& overlay) {
    ClearBackground(kSky);
    const Room& room = world.CurrentRoom();
    const int camX = static_cast<int>(std::floor(world.CameraX()));

    // 스크롤 중에는 새 방 좌표에서 prevOffsetX 에 붙은 옛 방도 함께 그린다
    const Transition& transition = world.CurrentTransition();
    if (transition.phase == TransitionPhase::Scrolling) {
        DrawRoom(world, transition.fromRoom, camX - static_cast<int>(std::lround(transition.prevOffsetX)));
    }
    DrawRoom(world, world.CurrentRoomIndex(), camX);
    for (const Mob& mob : world.Mobs()) {
        DrawMob(mob, camX, world.TickCount());
    }
    // 대시·슬라이드 중이거나 대시 점프로 나는 동안은 밝게 그린다. 무적인 동안은 깜박이고, 쓰러져 있으면 그리지 않는다
    const Player& player = world.PlayerState();
    const bool blinkOff = player.invulnTicks > 0 && world.TickCount() % 4 >= 2;
    if (player.deadTicks == 0 && !blinkOff) {
        const bool bright = player.dashTicks > 0 || player.dashJump || player.sliding;
        DrawBody(player.body, camX, bright ? kPlayerDash : kPlayer);
    }
    if (player.deadTicks == 0) {
        DrawCharge(player, camX, world.TickCount());
    }
    for (const Shot& shot : world.Shots()) {
        DrawShot(shot, camX);
    }
    for (const EnemyShot& shot : world.EnemyShots()) {
        DrawEnemyShot(shot, camX);
    }
    for (const Explosion& e : world.Explosions()) {
        DrawExplosion(e, camX, kTuning.explosionTicks);
    }

    DrawRectangle(0, 0, kVirtualWidth, kHudHeight, kHudBack);
    DrawText(room.name.c_str(), 6, 6, 10, kHudText);
    DrawHpBar(80, 6, "HP", player.hp, kTuning.playerMaxHp, kHpFull);
    if (const Mob* boss = world.FindBoss()) {
        // 보스 칸은 오른쪽 끝에 맞춘다
        const int barW = boss->maxHp * (kHpPipW + kHpPipGap);
        const int x = kVirtualWidth - 6 - barW - MeasureText("BOSS", 10) - 4;
        DrawHpBar(x, 6, "BOSS", std::max(0, boss->hp), boss->maxHp, kBossHp);
    }
    if (world.AbilityBannerTicks() > 0) {
        DrawAbilityBanner(world.BannerAbility());
    }
    if (overlay.paused) {
        const int w = MeasureText("PAUSE", 10);
        DrawText("PAUSE", (kVirtualWidth - w) / 2, kHudHeight + 8, 10, kHudText);
    }
    if (!overlay.loadError.empty()) {
        DrawRectangle(0, kVirtualHeight - 14, kVirtualWidth, 14, kHudBack);
        DrawText(overlay.loadError.c_str(), 4, kVirtualHeight - 12, 10, kError);
    }
}

}  // namespace sideview
