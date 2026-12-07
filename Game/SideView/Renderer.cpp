#include "Renderer.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <span>
#include <string_view>

#include "Framework/App.h"
#include "Framework/ErrorStrip.h"
#include "Framework/Profiler.h"
#include "Framework/SceneShader.h"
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
// 띠 배경 알파는 선형 블렌딩 기준이다. sRGB 블렌딩보다 어두운 덮개 뒤가 더 비치므로 높게 잡는다
constexpr Color kBannerBack{10, 10, 18, 245};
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
// 캐릭터(플레이어·잡몹·보스) 스프라이트의 림 라이트 세기와 안쪽으로 번지는 띠 폭. 덧그리는 금·잔상·불꽃은 받지 않는다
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

// HUD 체력 칸. 칸 하나가 체력 1 이다
constexpr int kHpPipW = 3;
constexpr int kHpPipH = 8;
constexpr int kHpPipGap = 1;

// 잡몹 종류. 그 잡몹을 띄운 스폰 지점의 스크립트로 정한다. 부하 시험 잡몹은 Walker 다
enum class MobKind { Walker, Turret, Boss, Other };

// 월드 좌표를 캔버스 좌표로 바꾼다(framework::ToScreen). 세로 카메라는 없고 방 윗줄이 HUD 바로 아래에 온다
constexpr int kCameraY = -kHudHeight;
int ScreenX(float x, int camX) { return framework::ToScreen(x, camX); }
int ScreenY(float y) { return framework::ToScreen(y, kCameraY); }
// 칸 왼쪽 위의 캔버스 좌표
int TileScreenX(int tx, int camX) { return ScreenX(framework::TileOrigin(tx, kTileSize), camX); }
int TileScreenY(int ty) { return ScreenY(framework::TileOrigin(ty, kTileSize)); }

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

// 가운데 기준 사각형을 왼쪽 위 모서리부터 칠한다
template <typename Box>
void DrawBoxShape(const Box& box, int camX, Color color) {
    DrawRectangle(ScreenX(Left(box), camX), ScreenY(Top(box)), static_cast<int>(box.w), static_cast<int>(box.h), color);
}

void DrawRoomShapes(const World& world, int roomIndex, int camX) {
    const Room& room = world.Rooms()[static_cast<size_t>(roomIndex)];
    for (int ty = 0; ty < room.height; ++ty) {
        for (int tx = 0; tx < room.width; ++tx) {
            const int x = TileScreenX(tx, camX);
            const int y = TileScreenY(ty);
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
        const int x = TileScreenX(door.side > 0 ? room.width - 1 : 0, camX);
        const int y = TileScreenY(door.ty0);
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
        DrawBoxShape(mob.body, camX, mob.flashTicks > 0 ? WHITE : color);
    }
    const Player& player = world.PlayerState();
    if (player.deadTicks == 0) {
        const bool bright = player.dashTicks > 0 || player.dashJump || player.sliding;
        DrawBoxShape(player.body, camX, bright ? kPlayerDash : kPlayer);
    }
    for (const Shot& shot : world.Shots()) {
        DrawBoxShape(shot, camX, shot.charged ? kChargedShot : kShot);
    }
    for (const EnemyShot& shot : world.EnemyShots()) {
        DrawBoxShape(shot, camX, kEnemyShot);
    }
    for (const Explosion& e : world.Explosions()) {
        DrawCircleLines(ScreenX(e.x, camX), ScreenY(e.y), 6.0f, kExplosion);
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

// 몸통 아래 가운데에 스프라이트 아래 가운데를 맞춘다
void DrawOnFeet(const SpriteSheet& sheet, const atlas::Sprite& sprite, const Body& body, int camX, bool flipX, bool flash,
                Color tint = WHITE, float offsetX = 0.0f) {
    const int cx = ScreenX(body.x + offsetX, camX);
    const int feet = ScreenY(Bottom(body));
    sheet.Draw(sprite, cx - sprite.w / 2, feet - sprite.h, flipX, flash, tint);
}

// 월드 점 (x, y)에 스프라이트 가운데를 맞춘다
void DrawCentered(const SpriteSheet& sheet, const atlas::Sprite& sprite, float x, float y, int camX, bool flipX = false) {
    sheet.Draw(sprite, ScreenX(x, camX) - sprite.w / 2, ScreenY(y) - sprite.h / 2, flipX);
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
    if (p.moveX != 0 && b.vx != 0.0f) {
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
    // 무적인 동안은 깜박이고, 맞은 직후 몇 틱은 흰 실루엣이다
    const bool flash = player.invulnTicks > kTuning.invulnTicks - 4;
    if (!flash && player.invulnTicks > 0 && tick % 4 >= 2) {
        return;
    }
    // 대시·대시 점프·슬라이드 중에는 지나온 쪽(6틱·3틱 전 자리)에 옅어지는 잔상 둘을 남긴다
    if (b.vx != 0.0f && (player.dashTicks > 0 || player.dashJump || player.sliding)) {
        const Color ghost = ToColor(pal::kTealLight);
        const float step = framework::PerTick(b.vx);
        UseCharacterRim(false);
        DrawOnFeet(sheet, pose, b, camX, flip, true, Fade(ghost, 0.2f), -step * 6.0f);
        DrawOnFeet(sheet, pose, b, camX, flip, true, Fade(ghost, 0.45f), -step * 3.0f);
    }
    UseCharacterRim(true);
    DrawOnFeet(sheet, pose, b, camX, flip, flash);
    UseCharacterRim(false);

    // 충전 중이면 불꽃 셋이 몸 둘레를 돈다. 다 모으면 색이 바뀌고 더 빨리 돈다
    if (player.charge > 0) {
        const bool full = player.charge >= 2;
        const float spin = full ? 21.0f : 10.8f;  // rad/s
        for (int i = 0; i < 3; ++i) {
            const float angle = static_cast<float>(tick) * framework::PerTick(spin) + static_cast<float>(i) * 2.0944f;
            const atlas::Sprite& spark = atlas::kSpark[full ? 1 : 0];
            sheet.Draw(spark, ScreenX(b.x + std::cos(angle) * 11.0f, camX) - 1, ScreenY(b.y + std::sin(angle) * 13.0f) - 1);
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
            const bool flip = p.x < b.x;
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
                UseCharacterRim(false);
                DrawOnFeet(sheet, atlas::kBossCracks, b, camX, flip, false);
                UseCharacterRim(true);
            }
            break;
        }
        case MobKind::Other:
            DrawBoxShape(b, camX, flash ? WHITE : kMob);
            break;
    }
}

// 셔터 문. 양옆 기둥은 늘 그리고, 셔터는 열린 만큼 위로 말려 올라가 아래부터 비운다. 셔터 판은 아래 테두리부터 위로 쌓는다
void DrawDoor(const SpriteSheet& sheet, const Door& door, int column, int camX, float open, bool locked) {
    const int x = TileScreenX(column, camX);
    const int y = TileScreenY(door.ty0);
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
int TorchScreenX(const Torch& torch, int camX) { return TileScreenX(torch.tx, camX) + (kTileSize - atlas::kTorch[0].w) / 2; }
int TorchScreenY(const Torch& torch) { return TileScreenY(torch.ty) + kTileSize - 1 - atlas::kTorch[0].h; }

// 빛이 화면(HUD 아래)에 닿으면 lights 의 빈칸에 더한다. 칸이 다 차면 버린다(먼저 더한 빛이 남는다).
// 감쇠가 반지름에서 0 이라 화면에 막 닿는 빛을 더하거나 버려도 화면이 튀지 않는다
void AddLight(const framework::PointLight& light, std::span<framework::PointLight> lights, int& count) {
    const float r = light.radius;
    if (count >= static_cast<int>(lights.size()) || light.position.x < -r || light.position.x > kVirtualWidth + r ||
        light.position.y < kHudHeight - r || light.position.y > kVirtualHeight + r) {
        return;
    }
    lights[static_cast<size_t>(count++)] = light;
}

// 한 방의 횃불 점광원을 더한다. 세기는 횃불마다 위상이 다른 깜빡임을 곱한다
void AddTorchLights(const World& world, int roomIndex, int camX, std::span<framework::PointLight> lights, int& count) {
    const Room& room = world.Rooms()[static_cast<size_t>(roomIndex)];
    const auto t = static_cast<float>(world.TickCount() % 100000);
    for (const Torch& torch : room.torches) {
        const float x = static_cast<float>(TorchScreenX(torch, camX)) + atlas::kTorch[0].w * 0.5f;
        const float y = static_cast<float>(TorchScreenY(torch)) + kTorchFlameY;
        const float phase = static_cast<float>(CellHash(torch.tx, torch.ty) % 628) * 0.01f;
        const float wave = 0.6f * std::sin(t * 0.37f + phase) + 0.4f * std::sin(t * 0.91f + 2.1f * phase);
        AddLight({{x, y}, kTorchLightRadius, kTorchLightColor, kTorchLightIntensity * (1.0f + kTorchFlicker * wave)}, lights,
                 count);
    }
}

// 지금 방의 폭발 점광원을 생긴 순서로 더한다. 같은 틱에 가까이 생긴 폭발(보스의 몸통·귀퉁이 폭발)은 처음 폭발 자리의 빛 하나로
// 합치고 합친 수의 제곱근만큼 반지름을 넓힌다. 겹친 빛이 한곳을 하얗게 태우거나 칸을 다 차지해 횃불을 밀어내지 않게 한다
void AddExplosionLights(const World& world, int camX, std::span<framework::PointLight> lights, int& count) {
    struct Cluster {
        float x = 0.0f;
        float y = 0.0f;
        int ticks = 0;
        int members = 0;
    };
    std::array<Cluster, framework::kMaxPointLights> clusters{};
    int clusterCount = 0;
    for (const Explosion& e : world.Explosions()) {
        const auto x = static_cast<float>(ScreenX(e.x, camX));
        const auto y = static_cast<float>(ScreenY(e.y));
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
        AddLight({{c.x, c.y}, kExplosionLightRadius * std::sqrt(static_cast<float>(c.members)), kExplosionLightColor,
                  kExplosionLightIntensity * left * left},
                 lights, count);
    }
}

// 방 하나를 그린다. camX 는 그 방 좌표에서의 카메라 x 다. 뒷벽, 횃불, 고체·발판·문 순서로 층마다 모아 그린다
// (층마다 머티리얼이 달라 층을 섞으면 칸마다 배치가 끊긴다). 뒷벽과 고체·발판·문은 지금 점광원을 확산으로 받고,
// 고체·발판은 림 라이트도 받는다
void DrawRoom(const SpriteSheet& sheet, const World& world, int roomIndex, int camX) {
    const Room& room = world.Rooms()[static_cast<size_t>(roomIndex)];
    const int firstTx = std::max(0, framework::WorldToTile(static_cast<float>(camX), kTileSize));
    const int lastTx = std::min(room.width - 1, framework::WorldToTile(static_cast<float>(camX + kVirtualWidth), kTileSize));
    framework::SpriteMaterial backWall;
    backWall.brightness = kBackWallBrightness;
    backWall.diffuse = kBackWallDiffuse;
    framework::SetSpriteMaterial(backWall);
    for (int ty = 0; ty < room.height; ++ty) {
        for (int tx = firstTx; tx <= lastTx; ++tx) {
            if (IsWall(room, tx, ty)) {
                continue;
            }
            // 빈칸·원웨이·문 뒤는 어두운 뒷벽이다. 가끔 덩굴과 아치 창이 섞이고, 고체 바로 밑에는 그림자가 진다
            const int x = TileScreenX(tx, camX);
            const int y = TileScreenY(ty);
            const uint32_t h = CellHash(tx, ty);
            const int back = h % 89 == 0 ? 2 : (h % 9 == 0 ? 1 : 0);
            sheet.DrawTile(tileset::kBack[back], x, y);
            if (IsWall(room, tx, ty - 1)) {
                sheet.DrawTile(tileset::kBackShadow, x, y);
            }
        }
    }
    framework::ResetSpriteMaterial();
    const int64_t tick = world.TickCount();
    for (const Torch& torch : room.torches) {
        if (torch.tx >= firstTx && torch.tx <= lastTx) {
            const int frame = static_cast<int>((tick / 6 + CellHash(torch.tx, torch.ty)) % 3);
            sheet.Draw(atlas::kTorch[frame], TorchScreenX(torch, camX), TorchScreenY(torch));
        }
    }
    framework::SpriteMaterial tiles;
    tiles.brightness = kTileBrightness;
    tiles.diffuse = kTileDiffuse;
    tiles.rim = kTileRim;
    tiles.rimWidth = kTileRimWidth;
    framework::SetSpriteMaterial(tiles);
    for (int ty = 0; ty < room.height; ++ty) {
        for (int tx = firstTx; tx <= lastTx; ++tx) {
            const int x = TileScreenX(tx, camX);
            const int y = TileScreenY(ty);
            if (IsWall(room, tx, ty)) {
                const int mask = (Exposed(room, tx, ty - 1) ? 1 : 0) | (Exposed(room, tx + 1, ty) ? 2 : 0) |
                                 (Exposed(room, tx, ty + 1) ? 4 : 0) | (Exposed(room, tx - 1, ty) ? 8 : 0);
                const int variant = CellHash(tx, ty) % 6 == 0 ? 1 : 0;
                sheet.DrawTile(tileset::kStone[variant * 16 + mask], x, y);
                continue;
            }
            if (room.IsOneWay(tx, ty)) {
                const bool leftEnd = !room.IsOneWay(tx - 1, ty);
                const bool rightEnd = !room.IsOneWay(tx + 1, ty);
                const tileset::Tile& plank =
                    leftEnd ? tileset::kPlatformLeft : (rightEnd ? tileset::kPlatformRight : tileset::kPlatformMid);
                sheet.DrawTile(plank, x, y);
            }
        }
    }
    // 문 기둥·셔터는 조각을 이어 그리므로 조각 경계가 윤곽으로 보이지 않게 림을 끈다
    tiles.rim = 0.0f;
    framework::SetSpriteMaterial(tiles);
    const bool locked = roomIndex == world.CurrentRoomIndex() && world.DoorsLocked();
    for (const Door& door : room.doors) {
        DrawDoor(sheet, door, door.side > 0 ? room.width - 1 : 0, camX, world.DoorOpenAmount(roomIndex, door.side), locked);
    }
    framework::ResetSpriteMaterial();
}

void DrawActors(const SpriteSheet& sheet, const World& world, int camX) {
    const int64_t tick = world.TickCount();
    UseCharacterRim(true);
    for (const Mob& mob : world.Mobs()) {
        DrawMob(sheet, world, mob, camX, tick);
    }
    DrawPlayer(sheet, world.PlayerState(), camX, tick);
    UseCharacterRim(false);
    for (const Shot& shot : world.Shots()) {
        const atlas::Sprite& sprite = shot.charged ? atlas::kChargedShot[(tick / 3) % 2] : atlas::kShot[(tick / 3) % 2];
        DrawCentered(sheet, sprite, shot.x, shot.y, camX, shot.vx < 0.0f);
    }
    for (const EnemyShot& shot : world.EnemyShots()) {
        DrawCentered(sheet, atlas::kEnemyShot[(tick / 4) % 2], shot.x, shot.y, camX);
    }
    // 폭발은 남은 틱에 따라 퍼지며 연기로 바뀐다
    constexpr int kFrames = static_cast<int>(sizeof(atlas::kExplosion) / sizeof(atlas::kExplosion[0]));
    for (const Explosion& e : world.Explosions()) {
        const float age = 1.0f - static_cast<float>(e.ticks) / static_cast<float>(std::max(1, kTuning.explosionTicks));
        const int frame = std::clamp(static_cast<int>(age * static_cast<float>(kFrames)), 0, kFrames - 1);
        DrawCentered(sheet, atlas::kExplosion[frame], e.x, e.y, camX);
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
        case Ability::Slide: return framework::IsTouchOverlayActive() ? "DOWN + C" : "DOWN + DASH";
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

framework::PostFxSettings BloomSettings() {
    framework::PostFxSettings settings;
    return settings;
}

void RenderWorld(const World& world, const SpriteSheet& sheet, const RenderOverlay& overlay) {
    framework::ClearCanvas(kSky);
    const Room& room = world.CurrentRoom();
    const int camX = world.CameraX();

    // 스크롤 중에는 새 방 좌표에서 prevOffsetX 에 붙은 옛 방도 함께 그린다
    const Transition& transition = world.CurrentTransition();
    const int prevCamX = camX - framework::SnapToPixel(transition.prevOffsetX);
    {
        // 방과 캐릭터가 같은 빛을 받는다. 칸이 모자라면 뒤엣것이 빠지므로 짧고 눈에 띄는 폭발을 먼저, 지금 방 횃불,
        // 스크롤 중이면 옛 방 횃불 순서로 더한다
        std::array<framework::PointLight, framework::kMaxPointLights> lights{};
        int count = 0;
        AddExplosionLights(world, camX, lights, count);
        AddTorchLights(world, world.CurrentRoomIndex(), camX, lights, count);
        if (transition.phase == TransitionPhase::Scrolling) {
            AddTorchLights(world, transition.fromRoom, prevCamX, lights, count);
        }
        framework::SetPointLights(std::span(lights.data(), static_cast<size_t>(count)));
    }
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
        framework::DrawErrorStrip(overlay.loadError, kVirtualWidth, kVirtualHeight, kHudBack, kError);
    } else if (!world.RuntimeErrors().empty()) {
        framework::DrawErrorStrip(loom::FormatDiagnostic(world.RuntimeErrors().front()), kVirtualWidth, kVirtualHeight, kHudBack,
                                  kError);
    }
}

}  // namespace sideview
