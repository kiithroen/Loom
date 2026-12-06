#include "Renderer.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string_view>

#include "Framework/ErrorStrip.h"
#include "Framework/Profiler.h"
#include "Tuning.h"
#include "raylib.h"

namespace sideview {

namespace {

namespace pal = atlas::palette;

constexpr Color kSky = ToColor(pal::kNight);
constexpr Color kHudBack{10, 10, 18, 255};
constexpr Color kHudText{220, 220, 236, 255};
constexpr Color kError{255, 96, 96, 255};
constexpr Color kHpFull{252, 216, 120, 255};
constexpr Color kHpEmpty{60, 60, 84, 255};
constexpr Color kBossHp{236, 120, 255, 255};
constexpr Color kBannerBack{10, 10, 18, 220};
constexpr Color kBannerTitle{255, 228, 96, 255};

// 아틀라스가 없을 때 판정 사각형을 칠하는 색
constexpr Color kWall{78, 84, 120, 255};
constexpr Color kWallTop{136, 146, 196, 255};
constexpr Color kOneWay{170, 132, 92, 255};
constexpr Color kDoorPost{52, 56, 84, 255};
constexpr Color kShutter{196, 176, 96, 255};
constexpr Color kShutterLocked{200, 72, 72, 255};
constexpr Color kPlayer{84, 196, 255, 255};
constexpr Color kPlayerDash{196, 240, 255, 255};
constexpr Color kMob{236, 128, 64, 255};
constexpr Color kMobShell{132, 136, 156, 255};
constexpr Color kBoss{200, 84, 220, 255};
constexpr Color kEnemyShot{255, 92, 140, 255};
constexpr Color kShot{255, 228, 96, 255};
constexpr Color kChargedShot{120, 255, 200, 255};
constexpr Color kExplosion{255, 196, 96, 255};

// HUD 체력 칸. 칸 하나가 체력 1 이다
constexpr int kHpPipW = 3;
constexpr int kHpPipH = 8;
constexpr int kHpPipGap = 1;

// 잡몹 종류. 그 잡몹을 띄운 스폰 지점의 스크립트로 정한다. 부하 시험 잡몹은 Walker 다
enum class MobKind { Walker, Turret, Boss, Other };

// 카메라 좌표는 정수로 내려 도트가 흔들리지 않게 한다
int ScreenX(float x, int camX) { return static_cast<int>(std::floor(x)) - camX; }
int ScreenY(float y) { return static_cast<int>(std::floor(y)) + kHudHeight; }

uint32_t CellHash(int tx, int ty) {
    uint32_t h = static_cast<uint32_t>(tx) * 374761393u + static_cast<uint32_t>(ty) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

bool IsWall(const Room& room, int tx, int ty) { return room.IsSolid(tx, ty) && !room.IsDoor(tx, ty); }

// 고체 칸의 이웃이 비어 보이는지. 방 위쪽 바깥은 천장 너머라 막힌 것으로 본다
bool Exposed(const Room& room, int tx, int ty) {
    if (ty < 0) {
        return false;
    }
    return !IsWall(room, tx, ty);
}

MobKind KindOf(const World& world, const Mob& mob) {
    if (mob.boss) {
        return MobKind::Boss;
    }
    if (mob.stress) {
        return MobKind::Walker;
    }
    const Room& room = world.CurrentRoom();
    if (mob.spawnPoint < 0 || mob.spawnPoint >= static_cast<int>(room.spawns.size())) {
        return MobKind::Other;
    }
    const std::string_view script = room.spawns[static_cast<size_t>(mob.spawnPoint)].script;
    if (script == "Walker") {
        return MobKind::Walker;
    }
    if (script == "Turret") {
        return MobKind::Turret;
    }
    return MobKind::Other;
}

// --- 아틀라스가 없을 때의 도형 그리기 -------------------------------------------------------------------------

void DrawBodyShape(const Body& body, int camX, Color color) {
    DrawRectangle(ScreenX(body.x, camX), ScreenY(body.y), static_cast<int>(body.w), static_cast<int>(body.h), color);
}

void DrawRoomShapes(const World& world, int roomIndex, int camX) {
    const Room& room = world.Rooms()[static_cast<size_t>(roomIndex)];
    for (int ty = 0; ty < room.height; ++ty) {
        for (int tx = 0; tx < room.width; ++tx) {
            const int x = tx * kTileSize - camX;
            const int y = kHudHeight + ty * kTileSize;
            if (room.IsOneWay(tx, ty)) {
                DrawRectangle(x, y, kTileSize, 5, kOneWay);
            } else if (IsWall(room, tx, ty)) {
                DrawRectangle(x, y, kTileSize, kTileSize, kWall);
                if (Exposed(room, tx, ty - 1)) {
                    DrawRectangle(x, y, kTileSize, 2, kWallTop);
                }
            }
        }
    }
    const bool locked = roomIndex == world.CurrentRoomIndex() && world.DoorsLocked();
    for (const Door& door : room.doors) {
        const int x = (door.side > 0 ? room.width - 1 : 0) * kTileSize - camX;
        const int y = kHudHeight + door.ty0 * kTileSize;
        const int h = (door.ty1 - door.ty0 + 1) * kTileSize;
        const int shutter = static_cast<int>(std::lround((1.0f - world.DoorOpenAmount(roomIndex, door.side)) * static_cast<float>(h)));
        DrawRectangle(x + 2, y, kTileSize - 4, shutter, locked ? kShutterLocked : kShutter);
        DrawRectangle(x, y, 2, h, kDoorPost);
        DrawRectangle(x + kTileSize - 2, y, 2, h, kDoorPost);
    }
}

void DrawActorShapes(const World& world, int camX) {
    for (const Mob& mob : world.Mobs()) {
        Color color = mob.boss ? kBoss : (mob.guarded ? kMobShell : kMob);
        DrawBodyShape(mob.body, camX, mob.flashTicks > 0 ? WHITE : color);
    }
    const Player& player = world.PlayerState();
    if (player.deadTicks == 0) {
        const bool bright = player.dashTicks > 0 || player.dashJump || player.sliding;
        DrawBodyShape(player.body, camX, bright ? kPlayerDash : kPlayer);
    }
    for (const Shot& shot : world.Shots()) {
        DrawRectangle(ScreenX(shot.x, camX), ScreenY(shot.y), static_cast<int>(shot.w), static_cast<int>(shot.h),
                      shot.charged ? kChargedShot : kShot);
    }
    for (const EnemyShot& shot : world.EnemyShots()) {
        DrawRectangle(ScreenX(shot.x, camX), ScreenY(shot.y), static_cast<int>(shot.w), static_cast<int>(shot.h), kEnemyShot);
    }
    for (const Explosion& e : world.Explosions()) {
        DrawCircleLines(ScreenX(e.x, camX), ScreenY(e.y), 6.0f, kExplosion);
    }
}

// --- 스프라이트 그리기 ---------------------------------------------------------------------------------------

// 몸통 아래 가운데에 스프라이트 아래 가운데를 맞춘다
void DrawOnFeet(const SpriteSheet& sheet, const atlas::Sprite& sprite, const Body& body, int camX, bool flipX, bool flash,
                Color tint = WHITE, float offsetX = 0.0f) {
    const int cx = ScreenX(body.x + body.w * 0.5f + offsetX, camX);
    const int feet = ScreenY(body.y + body.h);
    sheet.Draw(sprite, cx - sprite.w / 2, feet - sprite.h, flipX, flash, tint);
}

// 사각형 (x, y, w, h) 의 가운데에 스프라이트 가운데를 맞춘다
void DrawCentered(const SpriteSheet& sheet, const atlas::Sprite& sprite, float x, float y, float w, float h, int camX,
                  bool flipX = false) {
    const int cx = ScreenX(x + w * 0.5f, camX);
    const int cy = ScreenY(y + h * 0.5f);
    sheet.Draw(sprite, cx - sprite.w / 2, cy - sprite.h / 2, flipX);
}

// 플레이어 자세. 피격 → 슬라이드 → 대시 → 벽 미끄럼 → 공중 → 달리기 → 서기 순으로 먼저 맞는 것이다
const atlas::Sprite& PlayerPose(const Player& p, int64_t tick) {
    const Body& b = p.body;
    if (p.hurtTicks > 0) {
        return atlas::kPlayerHurt;
    }
    if (p.sliding) {
        return atlas::kPlayerSlide;
    }
    if (p.dashTicks > 0) {
        return atlas::kPlayerDash;
    }
    if (p.wallSliding) {
        return atlas::kPlayerWall;
    }
    if (!b.grounded) {
        return b.vy < 0.0f ? atlas::kPlayerJump : atlas::kPlayerFall;
    }
    if (p.moveX != 0 && std::fabs(b.vx) > 0.01f) {
        return atlas::kPlayerRun[(tick / 6) % 4];
    }
    return atlas::kPlayerIdle[(tick / 30) % 2];
}

void DrawPlayer(const SpriteSheet& sheet, const Player& player, int camX, int64_t tick) {
    if (player.deadTicks > 0) {
        return;
    }
    const Body& b = player.body;
    const bool flip = b.facing < 0;
    const atlas::Sprite& pose = PlayerPose(player, tick);
    // 대시·대시 점프·슬라이드 중에는 지나온 쪽에 옅어지는 잔상 둘을 남긴다
    if (player.dashTicks > 0 || player.dashJump || player.sliding) {
        const Color ghost = ToColor(pal::kTealLight);
        DrawOnFeet(sheet, pose, b, camX, flip, true, Fade(ghost, 0.2f), -b.vx * 6.0f);
        DrawOnFeet(sheet, pose, b, camX, flip, true, Fade(ghost, 0.45f), -b.vx * 3.0f);
    }
    // 무적인 동안은 깜박이고, 맞은 직후 몇 틱은 흰 실루엣이다
    if (player.invulnTicks > 0 && tick % 4 >= 2) {
        return;
    }
    const bool flash = player.invulnTicks > kTuning.invulnTicks - 4;
    DrawOnFeet(sheet, pose, b, camX, flip, flash);

    // 충전 중이면 불꽃 셋이 몸 둘레를 돈다. 다 모으면 색이 바뀌고 더 빨리 돈다
    if (player.charge > 0) {
        const bool full = player.charge >= 2;
        const float speed = full ? 0.35f : 0.18f;
        const float cx = b.x + b.w * 0.5f;
        const float cy = b.y + b.h * 0.5f;
        for (int i = 0; i < 3; ++i) {
            const float angle = static_cast<float>(tick) * speed + static_cast<float>(i) * 2.0944f;
            const atlas::Sprite& spark = atlas::kSpark[full ? 1 : 0];
            sheet.Draw(spark, ScreenX(cx + std::cos(angle) * 11.0f, camX) - 1, ScreenY(cy + std::sin(angle) * 13.0f) - 1);
        }
    }
}

void DrawMob(const SpriteSheet& sheet, const World& world, const Mob& mob, int camX, int64_t tick) {
    const Body& b = mob.body;
    const bool flash = mob.flashTicks > 0;
    switch (KindOf(world, mob)) {
        case MobKind::Walker:
            DrawOnFeet(sheet, atlas::kWalker[(tick / 8) % 2], b, camX, b.facing < 0, flash);
            break;
        case MobKind::Turret: {
            // 포탑은 늘 플레이어 쪽을 본다
            const Body& p = world.PlayerState().body;
            const bool flip = p.x + p.w * 0.5f < b.x + b.w * 0.5f;
            DrawOnFeet(sheet, mob.guarded ? atlas::kTurretClosed : atlas::kTurretOpen, b, camX, flip, flash);
            break;
        }
        case MobKind::Boss: {
            const bool flip = b.facing < 0;
            const atlas::Sprite* pose = &atlas::kBossWalk[0];
            if (mob.guarded) {
                pose = &atlas::kBossGuard;
            } else if (!b.grounded) {
                pose = &atlas::kBossAir;
            } else if (mob.walkSpeed != 0.0f) {
                pose = &atlas::kBossWalk[(tick / 10) % 2];
            }
            DrawOnFeet(sheet, *pose, b, camX, flip, flash);
            // 체력이 절반 이하면 갑각에 금이 간다
            if (!flash && mob.hp * 2 <= mob.maxHp) {
                DrawOnFeet(sheet, atlas::kBossCracks, b, camX, flip, false);
            }
            break;
        }
        case MobKind::Other:
            DrawBodyShape(b, camX, flash ? WHITE : kMob);
            break;
    }
}

// 셔터 문. 양옆 기둥은 늘 그리고, 셔터는 열린 만큼 위로 말려 올라가 아래부터 비운다. 셔터 판은 아래 테두리부터 위로 쌓는다
void DrawDoor(const SpriteSheet& sheet, const Door& door, int column, int camX, float open, bool locked) {
    const int x = column * kTileSize - camX;
    const int y = kHudHeight + door.ty0 * kTileSize;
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

// 방 하나를 그린다. camX 는 그 방 좌표에서의 카메라 x 다
void DrawRoom(const SpriteSheet& sheet, const World& world, int roomIndex, int camX) {
    const Room& room = world.Rooms()[static_cast<size_t>(roomIndex)];
    const int firstTx = std::max(0, static_cast<int>(std::floor(static_cast<float>(camX) / kTileSize)));
    const int lastTx = std::min(room.width - 1, static_cast<int>(std::floor(static_cast<float>(camX + kVirtualWidth) / kTileSize)));
    for (int ty = 0; ty < room.height; ++ty) {
        for (int tx = firstTx; tx <= lastTx; ++tx) {
            const int x = tx * kTileSize - camX;
            const int y = kHudHeight + ty * kTileSize;
            const uint32_t h = CellHash(tx, ty);
            if (IsWall(room, tx, ty)) {
                const int mask = (Exposed(room, tx, ty - 1) ? 1 : 0) | (Exposed(room, tx + 1, ty) ? 2 : 0) |
                                 (Exposed(room, tx, ty + 1) ? 4 : 0) | (Exposed(room, tx - 1, ty) ? 8 : 0);
                const int variant = h % 6 == 0 ? 1 : 0;
                sheet.Draw(atlas::kStone[variant * 16 + mask], x, y);
                continue;
            }
            // 빈칸·원웨이·문 뒤는 어두운 뒷벽이다. 가끔 덩굴과 아치 창이 섞이고, 고체 바로 밑에는 그림자가 진다
            const int back = h % 89 == 0 ? 2 : (h % 9 == 0 ? 1 : 0);
            sheet.Draw(atlas::kBack[back], x, y);
            if (IsWall(room, tx, ty - 1)) {
                sheet.Draw(atlas::kBackShadow, x, y);
            }
            if (room.IsOneWay(tx, ty)) {
                const bool leftEnd = !room.IsOneWay(tx - 1, ty);
                const bool rightEnd = !room.IsOneWay(tx + 1, ty);
                const atlas::Sprite& plank = leftEnd ? atlas::kPlatformLeft : (rightEnd ? atlas::kPlatformRight : atlas::kPlatformMid);
                sheet.Draw(plank, x, y);
            }
        }
    }
    const bool locked = roomIndex == world.CurrentRoomIndex() && world.DoorsLocked();
    for (const Door& door : room.doors) {
        DrawDoor(sheet, door, door.side > 0 ? room.width - 1 : 0, camX, world.DoorOpenAmount(roomIndex, door.side), locked);
    }
}

void DrawActors(const SpriteSheet& sheet, const World& world, int camX) {
    const int64_t tick = world.TickCount();
    for (const Mob& mob : world.Mobs()) {
        DrawMob(sheet, world, mob, camX, tick);
    }
    DrawPlayer(sheet, world.PlayerState(), camX, tick);
    for (const Shot& shot : world.Shots()) {
        const atlas::Sprite& sprite = shot.charged ? atlas::kChargedShot[(tick / 3) % 2] : atlas::kShot[(tick / 3) % 2];
        DrawCentered(sheet, sprite, shot.x, shot.y, shot.w, shot.h, camX, shot.vx < 0.0f);
    }
    for (const EnemyShot& shot : world.EnemyShots()) {
        DrawCentered(sheet, atlas::kEnemyShot[(tick / 4) % 2], shot.x, shot.y, shot.w, shot.h, camX);
    }
    // 폭발은 남은 틱에 따라 퍼지며 연기로 바뀐다
    constexpr int kFrames = static_cast<int>(sizeof(atlas::kExplosion) / sizeof(atlas::kExplosion[0]));
    for (const Explosion& e : world.Explosions()) {
        const float age = 1.0f - static_cast<float>(e.ticks) / static_cast<float>(std::max(1, kTuning.explosionTicks));
        const int frame = std::clamp(static_cast<int>(age * static_cast<float>(kFrames)), 0, kFrames - 1);
        DrawCentered(sheet, atlas::kExplosion[frame], e.x, e.y, 0.0f, 0.0f, camX);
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

void RenderWorld(const World& world, const SpriteSheet& sheet, const RenderOverlay& overlay) {
    ClearBackground(kSky);
    const Room& room = world.CurrentRoom();
    const int camX = static_cast<int>(std::floor(world.CameraX()));

    // 스크롤 중에는 새 방 좌표에서 prevOffsetX 에 붙은 옛 방도 함께 그린다
    const Transition& transition = world.CurrentTransition();
    const int prevCamX = camX - static_cast<int>(std::lround(transition.prevOffsetX));
    {
        LOOM_PROFILE_SCOPE("Room");
        if (transition.phase == TransitionPhase::Scrolling) {
            if (sheet.IsLoaded()) {
                DrawRoom(sheet, world, transition.fromRoom, prevCamX);
            } else {
                DrawRoomShapes(world, transition.fromRoom, prevCamX);
            }
        }
        if (sheet.IsLoaded()) {
            DrawRoom(sheet, world, world.CurrentRoomIndex(), camX);
        } else {
            DrawRoomShapes(world, world.CurrentRoomIndex(), camX);
        }
    }
    {
        LOOM_PROFILE_SCOPE("Actors");
        if (sheet.IsLoaded()) {
            DrawActors(sheet, world, camX);
        } else {
            DrawActorShapes(world, camX);
        }
    }

    LOOM_PROFILE_SCOPE("Hud");
    const Player& player = world.PlayerState();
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
    // 로드 오류가 먼저다. 없으면 스크립트 런타임 오류 중 첫 것(원인일 가능성이 가장 크다)을 보인다
    if (!overlay.loadError.empty()) {
        framework::DrawErrorStrip(overlay.loadError, kVirtualWidth, kVirtualHeight, 14, 10, kHudBack, kError);
    } else if (!world.RuntimeErrors().empty()) {
        framework::DrawErrorStrip(loom::FormatDiagnostic(world.RuntimeErrors().front()), kVirtualWidth, kVirtualHeight, 14, 10,
                                  kHudBack, kError);
    }
}

}  // namespace sideview
