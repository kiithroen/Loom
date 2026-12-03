#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include "Art.h"
#include "Audio.h"
#include "Framework/App.h"
#include "World.h"

namespace {

constexpr int kTileSize = 16;
constexpr int kHudHeight = 20;
constexpr int kVirtualWidth = game::kMapWidth * kTileSize;
constexpr int kVirtualHeight = kHudHeight + game::kMapHeight * kTileSize;

Color RelicColor(game::RelicId id) {
    switch (id) {
        case game::RelicId::HeartVessel:
            return game::palette::kRed;
        case game::RelicId::KeenEdge:
            return game::palette::kCyanMagic;
        case game::RelicId::SwiftBoots:
            return game::palette::kSlimeBright;
        case game::RelicId::AegisCrest:
            return game::palette::kGold;
        case game::RelicId::VampiricFang:
            return game::palette::kPurple;
        case game::RelicId::PrismShield:
            return game::palette::kCyanMagic;
        case game::RelicId::ShockBuckler:
            return game::palette::kGold;
        case game::RelicId::IronBoots:
            return game::palette::kBone;
        case game::RelicId::ShadowCloak:
            return game::palette::kPurple;
        case game::RelicId::CrushingGauntlet:
            return game::palette::kRed;
        case game::RelicId::None:
            break;
    }
    return game::palette::kGold;
}

int RelicAtlasCol(game::RelicId id) {
    switch (id) {
        case game::RelicId::HeartVessel:
            return 0;
        case game::RelicId::KeenEdge:
            return 1;
        case game::RelicId::SwiftBoots:
            return 2;
        case game::RelicId::AegisCrest:
            return 3;
        case game::RelicId::VampiricFang:
            return 4;
        case game::RelicId::PrismShield:
            return 10;
        case game::RelicId::ShockBuckler:
            return 11;
        case game::RelicId::IronBoots:
            return 12;
        case game::RelicId::ShadowCloak:
            return 13;
        case game::RelicId::CrushingGauntlet:
            return 14;
        case game::RelicId::None:
            break;
    }
    return 0;
}

Color EnemyColor(const game::Enemy& enemy, std::string_view state) {
    if (enemy.dead) return DARKGRAY;
    if (enemy.hurtFlashTicks > 0) return WHITE;
    if (enemy.attackFlashTicks > 0) return RED;
    if (enemy.stunTicks > 0 || state == "Stunned" || state == "Groggy") return Color{110, 210, 255, 255};
    if (state == "Attack" || state == "PrepareDash" || state == "Aim" || state == "HeavySlash") return ORANGE;
    if (state == "Stagger") return YELLOW;
    switch (enemy.kind) {
        case game::EnemyKind::Slime:
            return Color{76, 188, 108, 255};
        case game::EnemyKind::SkeletonArcher:
            return Color{156, 106, 206, 255};
        case game::EnemyKind::SkeletonKnight:
            return Color{156, 166, 182, 255};
        case game::EnemyKind::CryptGuardian:
            return enemy.phase >= 2 ? Color{214, 52, 98, 255} : Color{148, 66, 186, 255};
        case game::EnemyKind::Generic:
            if (state == "Chase") return MAROON;
            return Color{190, 75, 75, 255};
    }
    return Color{190, 75, 75, 255};
}

void DrawHeartIcon(const game::SpriteAtlas& atlas, int x, int y, bool filled) {
    atlas.DrawCell(filled ? 8 : 9, 7, x, y);
}

int FloorVariant(int tx, int ty, int roomIndex) {
    uint32_t h = static_cast<uint32_t>(tx * 73856093) ^ static_cast<uint32_t>(ty * 19349663) ^
                 static_cast<uint32_t>(roomIndex * 83492791);
    uint32_t m = h % 10u;
    if (m < 7u) return 0;
    return static_cast<int>(1u + (m - 7u));
}

void DrawRoom(const game::SpriteAtlas& atlas, const game::DungeonRoom& room, const game::World* world, int originX,
              int originY) {
    for (int ty = 0; ty < game::kRoomHeight; ++ty) {
        for (int tx = 0; tx < game::kRoomWidth; ++tx) {
            int px = originX + tx * kTileSize;
            int py = originY + ty * kTileSize;
            atlas.DrawCell(FloorVariant(tx, ty, room.index), 0, px, py);

            game::TileKind tile = room.TileAt(tx, ty);
            switch (tile) {
                case game::TileKind::Floor:
                    break;
                case game::TileKind::Wall: {
                    bool southIsWall = (ty + 1 < game::kRoomHeight) &&
                                       room.TileAt(tx, ty + 1) == game::TileKind::Wall;
                    atlas.DrawCell(southIsWall ? 4 : 5, 0, px, py);
                    break;
                }
                case game::TileKind::Pillar:
                    atlas.DrawCell(6, 0, px, py);
                    break;
                case game::TileKind::Door: {
                    bool verticalDoor = (tx == 0 || tx == game::kRoomWidth - 1);
                    int col = verticalDoor ? (room.doorsLocked ? 10 : 9) : (room.doorsLocked ? 8 : 7);
                    atlas.DrawCell(col, 0, px, py);
                    break;
                }
                case game::TileKind::Spike: {
                    game::SpikePhase phase = world ? world->SpikePhaseAt(tx, ty) : game::SpikePhase::Retracted;
                    int col = 11;
                    if (phase == game::SpikePhase::Warning) {
                        col = 12;
                    } else if (phase == game::SpikePhase::Active) {
                        col = 13;
                    }
                    atlas.DrawCell(col, 0, px, py);
                    break;
                }
            }
        }
    }

    const int64_t tick = world ? world->TickCount() : 0;
    const int bobOffset = ((tick / 20) % 2 == 0) ? 0 : -1;
    for (const game::TileCoord& p : room.pedestals) {
        int px = originX + p.x * kTileSize;
        int py = originY + p.y * kTileSize;
        atlas.DrawCell(14, 0, px, py);
        const game::RelicPedestal* ped = world ? world->PedestalAt(room.index, p.x, p.y) : nullptr;
        if (ped && !ped->taken && ped->relic != game::RelicId::None) {
            const game::RelicDef* rdef = world->Data().FindRelic(ped->relic);
            int col = rdef ? rdef->atlasCol : RelicAtlasCol(ped->relic);
            Rectangle dst = {static_cast<float>(px + 3), static_cast<float>(py - 3 + bobOffset), 10.0f, 10.0f};
            atlas.DrawCellScaled(col, 7, dst);
        }
    }

    for (const game::TileCoord& s : room.enemySpawns) {
        atlas.DrawCell(15, 0, originX + s.x * kTileSize, originY + s.y * kTileSize);
    }

    for (const game::TileCoord& b : room.bossSpawns) {
        atlas.DrawCell(15, 0, originX + b.x * kTileSize, originY + b.y * kTileSize);
    }

    if (world) {
        for (const game::HeartPickup& hp : world->HeartPickups()) {
            if (hp.taken || hp.roomIndex != room.index) {
                continue;
            }
            int hx = originX + static_cast<int>(std::lround(hp.x * kTileSize)) - 4;
            int hy = originY + static_cast<int>(std::lround(hp.y * kTileSize)) - 4 + bobOffset;
            DrawHeartIcon(atlas, hx, hy, true);
        }
    }
}

void DrawPlayerSprite(const game::SpriteAtlas& atlas, int px, int py, const game::Player& player, int walkTicks) {
    auto [dx, dy] = game::DirectionDelta(player.facing);
    const float baseAngle = std::atan2(static_cast<float>(dy), static_cast<float>(dx));

    if (player.attackVisualTicks > 0) {
        const float halfArc = std::acos(game::kPlayerAttackArcCos);
        const float outerR = player.attackRange * kTileSize;
        const float innerR = std::max(4.0f, player.radius * kTileSize + 2.0f);
        constexpr int kArcSegments = 8;
        Color arcColor = player.parryCounterTicks > 0
                             ? game::palette::kGold
                             : ((player.hp >= player.maxHp && player.maxHp > 0) ? game::palette::kCyanMagic
                                                                                : game::palette::kWhite);
        for (int i = 0; i < kArcSegments; ++i) {
            float t0 = -halfArc + (2.0f * halfArc * static_cast<float>(i)) / static_cast<float>(kArcSegments);
            float t1 = -halfArc + (2.0f * halfArc * static_cast<float>(i + 1)) / static_cast<float>(kArcSegments);
            float a0 = baseAngle + t0;
            float a1 = baseAngle + t1;
            Vector2 o0 = {static_cast<float>(px) + std::cos(a0) * outerR,
                          static_cast<float>(py) + std::sin(a0) * outerR};
            Vector2 o1 = {static_cast<float>(px) + std::cos(a1) * outerR,
                          static_cast<float>(py) + std::sin(a1) * outerR};
            Vector2 i0 = {static_cast<float>(px) + std::cos(a0) * innerR,
                          static_cast<float>(py) + std::sin(a0) * innerR};
            Vector2 i1 = {static_cast<float>(px) + std::cos(a1) * innerR,
                          static_cast<float>(py) + std::sin(a1) * innerR};
            DrawLineV(o0, o1, arcColor);
            DrawLineV(i0, o0, Color{arcColor.r, arcColor.g, arcColor.b, 100});
            if (i == kArcSegments - 1) {
                DrawLineV(i1, o1, Color{arcColor.r, arcColor.g, arcColor.b, 100});
            }
        }
    }

    if (player.parryCounterTicks > 0 && player.hp > 0) {
        DrawCircleLines(px, py, (player.radius + 0.16f) * kTileSize, Color{game::palette::kGold.r, game::palette::kGold.g, game::palette::kGold.b, 180});
    }
    if (player.parryFlashTicks > 0) {
        float t = 1.0f - static_cast<float>(player.parryFlashTicks) / static_cast<float>(game::kParryFlashTicks);
        DrawCircleLines(px, py, (player.radius + 0.25f + t * 0.55f) * kTileSize, game::palette::kGold);
    }

    atlas.DrawCell(14, 1, px - 8, py - 8, false, Color{255, 255, 255, 110});

    Color tint = WHITE;
    if (player.hurtFlashTicks > 0) {
        tint = game::palette::kRed;
    } else if (player.IsRollInvuln()) {
        tint = Color{game::palette::kCyanMagic.r, game::palette::kCyanMagic.g, game::palette::kCyanMagic.b, 175};
        int trailX = px - static_cast<int>(std::lround(player.rollDirX * 5.0f));
        int trailY = py - static_cast<int>(std::lround(player.rollDirY * 5.0f));
        DrawCircle(trailX, trailY, 4.0f, Color{game::palette::kCyanMagic.r, game::palette::kCyanMagic.g, game::palette::kCyanMagic.b, 90});
    } else if (player.IsRolling()) {
        tint = Color{180, 190, 210, 210};
    } else if (player.invulnTicks > 0 && (player.invulnTicks / 3) % 2 == 0) {
        tint = Color{255, 255, 255, 140};
    }

    if (player.hp <= 0) {
        atlas.DrawCell(12, 1, px - 8, py - 8, false, tint);
        return;
    }

    int dirBase = 0;
    bool flipX = false;
    switch (player.facing) {
        case game::Direction::South:
            dirBase = 0;
            break;
        case game::Direction::North:
            dirBase = 4;
            break;
        case game::Direction::West:
            dirBase = 8;
            break;
        case game::Direction::East:
            dirBase = 8;
            flipX = true;
            break;
    }

    int frameOffset = 0;
    if (player.attackVisualTicks > 0) {
        frameOffset = 2;
    } else if (player.parryTicks > 0 || player.guarding) {
        frameOffset = 3;
    } else if (walkTicks > 0 && (walkTicks / 8) % 2 == 1) {
        frameOffset = 1;
    }

    atlas.DrawCell(dirBase + frameOffset, 1, px - 8, py - 8, flipX, tint);

    if (player.parryTicks > 0 || player.guarding) {
        Color shieldCol = player.parryTicks > 0
                              ? game::palette::kGold
                              : (player.guardFlashTicks > 0 ? game::palette::kWhite : game::palette::kCyanMagic);
        int r = static_cast<int>(player.radius * kTileSize);
        int sx = px + dx * (r + 2);
        int sy = py + dy * (r + 2);
        if (dx != 0) {
            DrawRectangle(sx - 1, sy - 5, 2, 10, shieldCol);
        } else {
            DrawRectangle(sx - 5, sy - 1, 10, 2, shieldCol);
        }
    }
    if (player.hp > 0 && (player.guarding || player.guardStamina < player.maxGuardStamina || player.guardBreakTicks > 0)) {
        const int totalW = player.maxGuardStamina * 4 - 1;
        const int startX = px - totalW / 2;
        const int pipY = py + 10;
        for (int i = 0; i < player.maxGuardStamina; ++i) {
            Color pipCol = game::palette::kSlateDark;
            if (player.guardBreakTicks > 0) {
                pipCol = (player.guardBreakTicks / 4) % 2 == 0 ? game::palette::kRed : game::palette::kCrimson;
            } else if (i < player.guardStamina) {
                pipCol = game::palette::kCyanMagic;
            }
            DrawRectangle(startX + i * 4, pipY, 3, 2, pipCol);
        }
    }
}

void DrawEnemySprite(const game::SpriteAtlas& atlas, const game::Enemy& enemy, const game::EnemyDef* def,
                     std::string_view state, const game::Player& player, int64_t tick, int originY) {
    int px = static_cast<int>(std::lround(enemy.x * kTileSize));
    int py = originY + static_cast<int>(std::lround(enemy.y * kTileSize));

    if (enemy.telegraph != game::TelegraphKind::None && !enemy.dead) {
        Color tCol = (enemy.telegraph == game::TelegraphKind::Unparryable) ? game::palette::kRed : game::palette::kGold;
        DrawCircleLines(px, py, (enemy.radius + 0.35f) * kTileSize, tCol);
        if (enemy.telegraph == game::TelegraphKind::Unparryable) {
            DrawText("!", px - 2, py - static_cast<int>(enemy.radius * kTileSize) - 16, 10, game::palette::kRed);
        }
    }

    Color tint = WHITE;
    if (enemy.hurtFlashTicks > 0) {
        tint = game::palette::kWhite;
    } else if (enemy.attackFlashTicks > 0) {
        tint = game::palette::kRed;
    }

    float lookX = player.x - enemy.x;
    float lookY = player.y - enemy.y;
    if (enemy.dashing && (std::abs(enemy.dashVx) > 1e-3f || std::abs(enemy.dashVy) > 1e-3f)) {
        lookX = enemy.dashVx;
        lookY = enemy.dashVy;
    } else if (std::abs(enemy.chaseVx) > 1e-3f || std::abs(enemy.chaseVy) > 1e-3f) {
        lookX = enemy.chaseVx;
        lookY = enemy.chaseVy;
    }
    const bool backView = lookY < -0.25f;
    const bool flipX = lookX < -0.1f;
    const bool moving = std::abs(enemy.chaseVx) > 1e-3f || std::abs(enemy.chaseVy) > 1e-3f || enemy.hasMoveTarget;
    const bool stunned = enemy.stunTicks > 0 || state == "Stunned" || state == "Groggy" || state == "PillarGroggy";

    if (enemy.isBoss) {
        atlas.DrawCellScaled(14, 1, {static_cast<float>(px - 12), static_cast<float>(py + 4), 24.0f, 12.0f}, false,
                             Color{255, 255, 255, 120});
        int col = 0;
        if (enemy.dead) {
            col = 14;
        } else if (stunned) {
            col = 12;
        } else {
            int phaseBase = (enemy.phase >= 2) ? 6 : 0;
            if (enemy.attackFlashTicks > 0 || enemy.telegraph != game::TelegraphKind::None || state == "Attack" ||
                state == "HeavySlash" || state == "NormalSlash" || state == "HeavySlam") {
                col = phaseBase + 4;
            } else if (moving && (tick / 10) % 2 == 1) {
                col = phaseBase + 2;
            } else {
                col = phaseBase;
            }
        }
        atlas.DrawBoss(col, 5, px, py - 2, flipX, tint);
    } else {
        atlas.DrawCell(14, 1, px - 8, py - 8, false, Color{255, 255, 255, 110});

        int row = def ? def->spriteRow : 2;
        int col = 0;
        game::EnemySpriteStyle style = def ? def->spriteStyle : game::EnemySpriteStyle::Generic;
        if (!def) {
            if (enemy.kind == game::EnemyKind::Slime) style = game::EnemySpriteStyle::Slime;
            else if (enemy.kind == game::EnemyKind::SkeletonArcher) style = game::EnemySpriteStyle::Archer;
            else if (enemy.kind == game::EnemyKind::SkeletonKnight) style = game::EnemySpriteStyle::Knight;
        }
        if (style == game::EnemySpriteStyle::Slime) {
            if (!def) row = 2;
            if (enemy.dead) {
                col = 7;
            } else if (stunned) {
                col = 6;
            } else {
                int base = backView ? 3 : 0;
                if (enemy.telegraph != game::TelegraphKind::None || state == "PrepareDash" || state == "Attack" ||
                    enemy.dashing) {
                    col = base + 2;
                } else if ((moving || enemy.dashing) && (tick / 10) % 2 == 1) {
                    col = base + 1;
                } else {
                    col = base;
                }
            }
        } else if (style == game::EnemySpriteStyle::Archer) {
            if (!def) row = 3;
            if (enemy.dead) {
                col = 7;
            } else if (stunned) {
                col = 6;
            } else {
                int base = backView ? 3 : 0;
                if (enemy.telegraph != game::TelegraphKind::None || state == "Aim" || enemy.attackFlashTicks > 0) {
                    col = base + 2;
                } else if (moving && (tick / 10) % 2 == 1) {
                    col = base + 1;
                } else {
                    col = base;
                }
            }
        } else if (style == game::EnemySpriteStyle::Knight) {
            if (!def) row = 4;
            if (enemy.dead) {
                col = 9;
            } else if (stunned) {
                col = 8;
            } else {
                int base = backView ? 4 : 0;
                if (enemy.attackFlashTicks > 0 || state == "HeavySlash" || state == "NormalSlash" ||
                    state == "HeavySlam") {
                    col = base + 3;
                } else if (enemy.telegraph != game::TelegraphKind::None || state == "Attack" || state == "Stagger") {
                    col = base + 2;
                } else if (moving && (tick / 10) % 2 == 1) {
                    col = base + 1;
                } else {
                    col = base;
                }
            }
        } else {
            DrawCircle(px, py, enemy.radius * kTileSize, EnemyColor(enemy, state));
        }

        if (enemy.kind != game::EnemyKind::Generic) {
            atlas.DrawCell(col, row, px - 8, py - 8, flipX, tint);
        }
    }

    int barW = 14;
    int barH = 2;
    int barX = px - barW / 2;
    int barY = py - static_cast<int>(enemy.radius * kTileSize) - 5;
    DrawRectangle(barX, barY, barW, barH, game::palette::kCrimson);
    if (enemy.maxHp > 0 && enemy.hp > 0) {
        int fillW = (barW * enemy.hp) / enemy.maxHp;
        DrawRectangle(barX, barY, fillW, barH, game::palette::kSlimeBright);
    }
}

void DrawProjectileSprite(const game::SpriteAtlas& atlas, const game::Projectile& proj, int originY) {
    float cx = proj.x * kTileSize;
    float cy = static_cast<float>(originY) + proj.y * kTileSize;
    float angleDeg = std::atan2(proj.vy, proj.vx) * (180.0f / 3.14159265f);
    if (proj.kind == game::ProjectileKind::SwordBeam) {
        atlas.DrawCellRotated(7, 7, cx, cy, angleDeg, proj.empowered ? game::palette::kGold : WHITE);
        return;
    }
    atlas.DrawCellRotated(proj.reflected ? 6 : 5, 7, cx, cy, angleDeg);
}

void DrawHud(const game::SpriteAtlas& atlas, const game::World& world, int width) {
    const game::Player& player = world.PlayerState();
    const game::DungeonFloor& floor = world.Floor();
    const game::DungeonRoom& currentRoom = world.CurrentRoom();

    DrawRectangle(0, 0, width, kHudHeight, game::palette::kVoid);
    DrawLine(0, kHudHeight - 1, width, kHudHeight - 1, game::palette::kSlateMid);

    // 1. 좌측: 하트 및 층/방 표시
    const int heartsPerRow = 5;
    const bool twoRows = player.maxHp > heartsPerRow;
    for (int i = 0; i < player.maxHp; ++i) {
        int col = i % heartsPerRow;
        int row = i / heartsPerRow;
        int hx = 6 + col * 9;
        int hy = twoRows ? (3 + row * 8) : 7;
        DrawHeartIcon(atlas, hx, hy, i < player.hp);
    }

    std::string_view typeLabel = game::RoomTypeName(currentRoom.type);
    DrawText(TextFormat("1F %.*s", static_cast<int>(typeLabel.size()), typeLabel.data()), 56, 5, 10,
             game::palette::kBone);

    // 2. 중앙: 유물 슬롯 5칸
    const auto& relics = world.Relics();
    const int slotStartX = 122;
    for (size_t i = 0; i < game::kMaxRelicSlots; ++i) {
        int sx = slotStartX + static_cast<int>(i) * 17;
        DrawRectangle(sx, 3, 14, 14, game::palette::kAbyss);
        DrawRectangleLines(sx, 3, 14, 14, game::palette::kSlateLight);
        if (relics[i] != 0) {
            Rectangle dst = {static_cast<float>(sx + 2), static_cast<float>(5), 10.0f, 10.0f};
            atlas.DrawCellScaled(RelicAtlasCol(static_cast<game::RelicId>(relics[i])), 7, dst);
        }
    }

    // 3. 우측: 미니맵 (셀 5x3 + 간격 1px)
    constexpr int kMapBoxX = 224;
    constexpr int kMapBoxY = 1;
    constexpr int kMapBoxW = 92;
    constexpr int kMapBoxH = 17;
    DrawRectangle(kMapBoxX, kMapBoxY, kMapBoxW, kMapBoxH, Color{10, 11, 16, 255});
    DrawRectangleLines(kMapBoxX, kMapBoxY, kMapBoxW, kMapBoxH, Color{46, 52, 70, 255});

    constexpr int kInnerX = kMapBoxX + 2;
    constexpr int kInnerY = kMapBoxY + 1;
    constexpr int kInnerW = kMapBoxW - 4;
    constexpr int kInnerH = kMapBoxH - 2;
    constexpr int kCellW = 5;
    constexpr int kCellH = 3;
    constexpr int kStepX = 6;
    constexpr int kStepY = 4;

    int bw = floor.maxGx - floor.minGx + 1;
    int bh = floor.maxGy - floor.minGy + 1;
    int totalW = bw * kStepX - 1;
    int totalH = bh * kStepY - 1;

    int originX = kInnerX + (kInnerW - totalW) / 2 - floor.minGx * kStepX;
    int originY = kInnerY + (kInnerH - totalH) / 2 - floor.minGy * kStepY;
    if (totalW > kInnerW) {
        originX = kInnerX + (kInnerW - kCellW) / 2 - currentRoom.gx * kStepX;
    }
    if (totalH > kInnerH) {
        originY = kInnerY + (kInnerH - kCellH) / 2 - currentRoom.gy * kStepY;
    }

    BeginScissorMode(kInnerX, kInnerY, kInnerW, kInnerH);
    for (const game::DungeonRoom& r : floor.rooms) {
        if (!r.visited && !r.discovered) {
            continue;
        }
        int rx = originX + r.gx * kStepX;
        int ry = originY + r.gy * kStepY;

        int eastIdx = r.neighbors[static_cast<size_t>(game::Direction::East)];
        if (eastIdx >= 0) {
            const game::DungeonRoom& nb = floor.rooms[static_cast<size_t>(eastIdx)];
            if (r.visited || nb.visited) {
                DrawPixel(rx + kCellW, ry + 1, Color{120, 128, 148, 255});
            }
        }
        int southIdx = r.neighbors[static_cast<size_t>(game::Direction::South)];
        if (southIdx >= 0) {
            const game::DungeonRoom& nb = floor.rooms[static_cast<size_t>(southIdx)];
            if (r.visited || nb.visited) {
                DrawPixel(rx + 2, ry + kCellH, Color{120, 128, 148, 255});
            }
        }
    }

    for (const game::DungeonRoom& r : floor.rooms) {
        if (!r.visited && !r.discovered) {
            continue;
        }
        int rx = originX + r.gx * kStepX;
        int ry = originY + r.gy * kStepY;

        Color cellColor = Color{60, 65, 82, 255};
        if (r.index == currentRoom.index) {
            cellColor = Color{92, 214, 255, 255};
        } else if (r.visited) {
            switch (r.type) {
                case game::RoomType::Start:
                    cellColor = Color{96, 184, 134, 255};
                    break;
                case game::RoomType::Combat:
                    cellColor = r.rewardCombat ? Color{217, 138, 54, 255} : Color{156, 164, 184, 255};
                    break;
                case game::RoomType::Treasure:
                    cellColor = Color{232, 188, 64, 255};
                    break;
                case game::RoomType::Boss:
                    cellColor = Color{206, 66, 72, 255};
                    break;
            }
        } else if (r.type == game::RoomType::Boss) {
            cellColor = Color{128, 46, 52, 255};
        } else if (r.type == game::RoomType::Treasure) {
            cellColor = Color{132, 106, 40, 255};
        }

        DrawRectangle(rx, ry, kCellW, kCellH, cellColor);
        if (r.index == currentRoom.index) {
            DrawPixel(rx + 2, ry + 1, WHITE);
        }
    }
    EndScissorMode();
}

#if defined(__ANDROID__)
bool LoadManifestFiles(const char* dirName, std::vector<std::string>& names, std::vector<std::string>& contents,
                       std::string& error) {
    std::string manifestPath = std::string(dirName) + "/manifest.txt";
    auto manifest = framework::LoadAssetBytes(manifestPath.c_str());
    if (!manifest) {
        error = manifestPath + " 를 열 수 없다";
        return false;
    }
    std::string text(manifest->begin(), manifest->end());
    names.clear();
    contents.clear();
    size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string::npos) end = text.size();
        std::string name = text.substr(pos, end - pos);
        if (!name.empty() && name.back() == '\r') name.pop_back();
        pos = end + 1;
        if (name.empty()) continue;

        std::string assetPath = std::string(dirName) + "/" + name;
        auto bytes = framework::LoadAssetBytes(assetPath.c_str());
        if (!bytes) {
            error = "에셋을 열 수 없다: " + assetPath;
            return false;
        }
        names.push_back(std::move(name));
        contents.emplace_back(bytes->begin(), bytes->end());
    }
    return true;
}
#endif

}  // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::string_view(argv[i]) == "--dump-host" && i + 1 < argc) {
            game::World world;
            std::ofstream out(argv[i + 1], std::ios::binary);
            if (!out) {
                std::fprintf(stderr, "호스트 매니페스트 파일을 열 수 없다: %s\n", argv[i + 1]);
                return 1;
            }
            std::string json = world.Host().ExportManifestJson();
            out.write(json.data(), static_cast<std::streamsize>(json.size()));
            return out ? 0 : 1;
        }
    }

    game::World world;
    game::SpriteAtlas atlas;
    game::AudioSystem audio;
    std::string loadError;
    int playerWalkTicks = 0;
    bool paused = false;
    bool debugHud = false;
    std::vector<std::string> traceLogs;

    auto pushTrace = [&](std::string msg) {
        traceLogs.push_back(std::move(msg));
        if (traceLogs.size() > 8) {
            traceLogs.erase(traceLogs.begin());
        }
    };
    auto updateTraceHooks = [&]() {
        if (!debugHud) {
            world.SetTraceHooks({});
            return;
        }
        loom::TraceHooks th;
        th.onTransition = [&](int64_t tick, int inst, std::string_view script, std::string_view from,
                              std::string_view to) {
            pushTrace(std::string(TextFormat("[%lld] #%d %.*s: %.*s -> %.*s", static_cast<long long>(tick), inst,
                                             static_cast<int>(script.size()), script.data(),
                                             static_cast<int>(from.size()), from.data(),
                                             static_cast<int>(to.size()), to.data())));
        };
        th.onEvent = [&](int64_t tick, int inst, std::string_view ev, bool handled) {
            pushTrace(std::string(TextFormat("[%lld] #%d on %.*s (%s)", static_cast<long long>(tick), inst,
                                             static_cast<int>(ev.size()), ev.data(), handled ? "ok" : "ign")));
        };
        th.onEmit = [&](int64_t tick, int inst, std::string_view sig) {
            pushTrace(std::string(TextFormat("[%lld] #%d emit %.*s", static_cast<long long>(tick), inst,
                                             static_cast<int>(sig.size()), sig.data())));
        };
        world.SetTraceHooks(std::move(th));
    };

    framework::AppConfig config;
    config.title = "Loom Dungeon";
    config.virtualWidth = kVirtualWidth;
    config.virtualHeight = kVirtualHeight;
    config.initialScale = 3;
    config.tickRate = game::kTickRate;
    config.integerScaling = true;
    config.letterboxColor = game::palette::kVoid;
#if defined(__ANDROID__)
    config.enableTouchOverlay = true;
#endif

    auto loadGameAssets = [&](bool initial) {
        // 방 템플릿과 게임 데이터를 먼저 읽는다. 스크립트를 읽으면서 현재 방을 다시 세울 때 새 데이터를 쓰게 한다
        std::string scriptErr;
        std::string roomErr;
        std::string dataErr;
#if defined(__ANDROID__)
        std::vector<std::string> roomNames;
        std::vector<std::string> roomContents;
        if (LoadManifestFiles("Rooms", roomNames, roomContents, roomErr)) {
            std::vector<game::RoomTemplateUnit> units;
            units.reserve(roomNames.size());
            for (size_t i = 0; i < roomNames.size(); ++i) {
                units.push_back({roomNames[i], roomContents[i]});
            }
            world.LoadRoomUnits(units, roomErr);
        }

        std::vector<std::string> dataNames;
        std::vector<std::string> dataContents;
        if (LoadManifestFiles("Data", dataNames, dataContents, dataErr)) {
            std::vector<game::GameDataUnit> units;
            units.reserve(dataNames.size());
            for (size_t i = 0; i < dataNames.size(); ++i) {
                units.push_back({dataNames[i], dataContents[i]});
            }
            world.LoadDataUnits(units, dataErr);
        }

        std::vector<std::string> scriptNames;
        std::vector<std::string> scriptContents;
        if (LoadManifestFiles("Scripts", scriptNames, scriptContents, scriptErr)) {
            std::vector<loom::SourceUnit> units;
            units.reserve(scriptNames.size());
            for (size_t i = 0; i < scriptNames.size(); ++i) {
                units.push_back({scriptNames[i], scriptContents[i]});
            }
            world.LoadUnits(units, scriptErr);
        }
        (void)initial;
#elif defined(__EMSCRIPTEN__)
        world.LoadRooms("/Rooms", roomErr);
        world.LoadData("/Data", dataErr);
        if (initial) {
            world.LoadScripts("/Scripts", scriptErr);
        } else {
            world.ReloadScripts("/Scripts", scriptErr);
        }
#else
        const std::filesystem::path scriptsDir = std::filesystem::path(LOOM_GAME_DIR) / "Scripts";
        const std::filesystem::path roomsDir = std::filesystem::path(LOOM_GAME_DIR) / "Rooms";
        const std::filesystem::path dataDir = std::filesystem::path(LOOM_GAME_DIR) / "Data";
        world.LoadRooms(roomsDir, roomErr);
        world.LoadData(dataDir, dataErr);
        if (initial) {
            world.LoadScripts(scriptsDir, scriptErr);
        } else {
            world.ReloadScripts(scriptsDir, scriptErr);
        }
#endif
        if (!roomErr.empty()) {
            loadError = roomErr;
        } else if (!dataErr.empty()) {
            loadError = dataErr;
        } else if (!scriptErr.empty()) {
            loadError = scriptErr;
        } else {
            loadError.clear();
        }
    };

    framework::AppHooks hooks;
    hooks.onInit = [&]() {
        audio.Init();
        loadGameAssets(true);
        std::string atlasErr;
        if (!atlas.Load(atlasErr) && loadError.empty()) {
            loadError = atlasErr;
        }
        world.NewRun(1);
        if (!loadError.empty()) {
            TraceLog(LOG_ERROR, "Failed to load assets: %s", loadError.c_str());
        }
    };
    hooks.onShutdown = [&]() {
        audio.Shutdown();
        atlas.Unload();
    };
    hooks.onTick = [&](const framework::InputState& input) {
        bool restartedByAction = false;
        if (input.IsPressed(framework::Button::Reset)) {
            world.NewRun(world.Seed() + 1);
            restartedByAction = true;
        } else if (world.CanRestartByAction() && input.IsPressed(framework::Button::Action)) {
            world.NewRun(world.Seed() + 1);
            restartedByAction = true;
        }
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
        if (input.IsPressed(framework::Button::Reload)) {
            loadGameAssets(false);
            std::string atlasErr;
            if (!atlas.Load(atlasErr) && loadError.empty()) {
                loadError = atlasErr;
            }
        }
#endif
        if (input.IsPressed(framework::Button::Debug)) {
            debugHud = !debugHud;
            updateTraceHooks();
        }
        if (input.IsPressed(framework::Button::Mute)) {
            audio.ToggleMute();
        }
        if (restartedByAction || world.State() != game::RunState::Playing) {
            paused = false;
        } else if (input.IsPressed(framework::Button::Pause)) {
            paused = !paused;
        }
        audio.SetPaused(paused);
        if (paused) {
            playerWalkTicks = 0;
            audio.Update();
            return;
        }
        const float prevX = world.PlayerState().x;
        const float prevY = world.PlayerState().y;
        game::Input gameInput{};
        gameInput.moveX = input.moveX;
        gameInput.moveY = input.moveY;
        gameInput.attack = !restartedByAction && input.IsPressed(framework::Button::Action);
        gameInput.guard = input.IsDown(framework::Button::Secondary);
        gameInput.guardPressed = input.IsPressed(framework::Button::Secondary);
        gameInput.roll = !restartedByAction && input.IsPressed(framework::Button::Roll);
        world.Step(gameInput);
        for (game::SfxId sfx : world.ConsumeSfxEvents()) {
            audio.PlaySfx(sfx);
        }
        game::BgmTrack desiredBgm = game::BgmTrack::Dungeon;
        if (world.State() != game::RunState::Playing) {
            desiredBgm = game::BgmTrack::None;
        } else if (world.CurrentRoom().type == game::RoomType::Boss && !world.CurrentRoom().cleared) {
            desiredBgm = game::BgmTrack::Boss;
        }
        audio.SetBgm(desiredBgm);
        audio.Update();
        const float dx = world.PlayerState().x - prevX;
        const float dy = world.PlayerState().y - prevY;
        if (dx * dx + dy * dy > 1e-6f) {
            playerWalkTicks++;
        } else {
            playerWalkTicks = 0;
        }
    };

    hooks.onRender = [&](int width, int height) {
        ClearBackground(game::palette::kVoid);

        const game::Player& player = world.PlayerState();
        const game::DungeonFloor& floor = world.Floor();
        const game::RoomTransition& tr = world.Transition();

        // 하단 320x160 방 영역
        BeginScissorMode(0, kHudHeight, width, height - kHudHeight);
        if (tr.active) {
            float rawT = tr.durationTicks > 0
                             ? std::clamp(static_cast<float>(tr.tick) / static_cast<float>(tr.durationTicks), 0.0f, 1.0f)
                             : 1.0f;
            float t = rawT * rawT * (3.0f - 2.0f * rawT);
            auto [dx, dy] = game::DirectionDelta(tr.direction);
            const int roomW = game::kRoomWidth * kTileSize;
            const int roomH = game::kRoomHeight * kTileSize;

            int fromOffX = static_cast<int>(std::lround(-static_cast<float>(dx) * t * static_cast<float>(roomW)));
            int fromOffY =
                kHudHeight + static_cast<int>(std::lround(-static_cast<float>(dy) * t * static_cast<float>(roomH)));
            int toOffX =
                static_cast<int>(std::lround(static_cast<float>(dx) * (1.0f - t) * static_cast<float>(roomW)));
            int toOffY = kHudHeight + static_cast<int>(
                                          std::lround(static_cast<float>(dy) * (1.0f - t) * static_cast<float>(roomH)));

            DrawRoom(atlas, floor.rooms[static_cast<size_t>(tr.fromRoom)], nullptr, fromOffX, fromOffY);
            DrawRoom(atlas, floor.rooms[static_cast<size_t>(tr.toRoom)], nullptr, toOffX, toOffY);

            float startX = tr.fromX - static_cast<float>(dx * game::kRoomWidth);
            float startY = tr.fromY - static_cast<float>(dy * game::kRoomHeight);
            float curX = startX + (tr.toX - startX) * t;
            float curY = startY + (tr.toY - startY) * t;
            int px = toOffX + static_cast<int>(std::lround(curX * kTileSize));
            int py = toOffY + static_cast<int>(std::lround(curY * kTileSize));
            DrawPlayerSprite(atlas, px, py, player, playerWalkTicks);
        } else {
            DrawRoom(atlas, world.CurrentRoom(), &world, 0, kHudHeight);
            int px = static_cast<int>(std::lround(player.x * kTileSize));
            int py = kHudHeight + static_cast<int>(std::lround(player.y * kTileSize));
            DrawPlayerSprite(atlas, px, py, player, playerWalkTicks);

            const auto& enemies = world.Enemies();
            for (size_t i = 0; i < enemies.size(); ++i) {
                DrawEnemySprite(atlas, enemies[i], world.FindEnemyDef(enemies[i].defId), world.EnemyStateName(i),
                                player, world.TickCount(), kHudHeight);
            }

            for (const game::Projectile& proj : world.Projectiles()) {
                DrawProjectileSprite(atlas, proj, kHudHeight);
            }

            if (const game::RelicPedestal* nearby = world.NearbyPedestal()) {
                const game::RelicDef* rdef = world.Data().FindRelic(nearby->relic);
                std::string_view rname = rdef ? std::string_view(rdef->name) : game::RelicName(nearby->relic);
                const char* prompt = TextFormat("A: %.*s", static_cast<int>(rname.size()), rname.data());
                int tw = MeasureText(prompt, 10);
                int tx = std::clamp(nearby->tx * kTileSize + kTileSize / 2 - tw / 2, 4, width - tw - 4);
                int ty = kHudHeight + std::max(2, nearby->ty * kTileSize - 12);
                DrawRectangle(tx - 2, ty - 1, tw + 4, 11, Color{14, 15, 23, 220});
                DrawText(prompt, tx, ty, 10, RelicColor(nearby->relic));
            }
        }
        EndScissorMode();

        // 상단 320x20 HUD
        DrawHud(atlas, world, width);

        if (audio.IsMuted()) {
            DrawRectangle(width - 32, kHudHeight + 2, 28, 10, Color{14, 15, 23, 200});
            DrawText("MUTE", width - 30, kHudHeight + 3, 8, game::palette::kGold);
        }

        // 보스 체력바 (살아 있는 보스가 있을 때)
        for (const game::Enemy& enemy : world.Enemies()) {
            if (!enemy.dead && enemy.isBoss) {
                const int barW = 140;
                const int barH = 5;
                const int barX = (width - barW) / 2;
                const int barY = kHudHeight + 12;
                DrawText("CRYPT GUARDIAN", barX, kHudHeight + 2, 10, Color{230, 210, 240, 255});
                DrawRectangle(barX, barY, barW, barH, Color{34, 14, 24, 220});
                if (enemy.maxHp > 0 && enemy.hp > 0) {
                    int fillW = (barW * enemy.hp) / enemy.maxHp;
                    Color fillCol = enemy.phase >= 2 ? Color{226, 62, 108, 255} : Color{176, 86, 216, 255};
                    DrawRectangle(barX, barY, fillW, barH, fillCol);
                }
                DrawLine(barX + barW / 2, barY, barX + barW / 2, barY + barH, Color{255, 220, 140, 180});
                DrawRectangleLines(barX, barY, barW, barH, Color{90, 70, 110, 255});
                break;
            }
        }

        // 사망/클리어 오버레이
        if (world.State() != game::RunState::Playing) {
            const bool victory = world.State() == game::RunState::Victory;
            const char* title = victory ? "FLOOR 1 CLEARED!" : "YOU DIED";
            const char* sub = TextFormat("SEED #%llu  A/R: NEW RUN", static_cast<unsigned long long>(world.Seed()));
            const int boxW = 196;
            const int boxH = 44;
            const int boxX = (width - boxW) / 2;
            const int boxY = (height - boxH) / 2;
            DrawRectangle(boxX, boxY, boxW, boxH, Color{12, 12, 18, 225});
            DrawRectangleLines(boxX, boxY, boxW, boxH, victory ? GOLD : Color{210, 64, 72, 255});
            int titleW = MeasureText(title, 10);
            int subW = MeasureText(sub, 10);
            DrawText(title, boxX + (boxW - titleW) / 2, boxY + 9, 10, victory ? GOLD : Color{240, 96, 104, 255});
            DrawText(sub, boxX + (boxW - subW) / 2, boxY + 25, 10, LIGHTGRAY);
        }

        if (paused) {
            const char* title = "PAUSED";
            const char* sub = "ESC/P: RESUME";
            const int boxW = 120;
            const int boxH = 36;
            const int boxX = (width - boxW) / 2;
            const int boxY = (height - boxH) / 2;
            DrawRectangle(boxX, boxY, boxW, boxH, Color{12, 12, 18, 225});
            DrawRectangleLines(boxX, boxY, boxW, boxH, LIGHTGRAY);
            DrawText(title, boxX + (boxW - MeasureText(title, 10)) / 2, boxY + 7, 10, WHITE);
            DrawText(sub, boxX + (boxW - MeasureText(sub, 10)) / 2, boxY + 21, 10, LIGHTGRAY);
        }

        // 오류·로그 오버레이 (있을 때만 표시)
        if (!loadError.empty()) {
            DrawRectangle(0, height - 12, width, 12, Color{120, 20, 20, 220});
            DrawText(loadError.c_str(), 4, height - 11, 10, WHITE);
        }

        if (debugHud) {
            const loom::Scheduler* sched = world.ScriptScheduler();
            if (sched) {
                for (size_t i = 0; i < world.Enemies().size(); ++i) {
                    const game::Enemy& e = world.Enemies()[i];
                    if (e.dead) {
                        continue;
                    }
                    std::string_view st = world.EnemyStateName(i);
                    std::string label(st);
                    for (const loom::TrackSnapshot& snap : sched->InspectTracks(e.instance)) {
                        if (snap.state == loom::TrackState::Waiting) {
                            label += TextFormat(" (%lldt)", static_cast<long long>(snap.remainingWaitTicks));
                            break;
                        }
                        if (snap.state == loom::TrackState::HostWaiting && !snap.waitHost.empty()) {
                            label += TextFormat(" (%.*s)", static_cast<int>(snap.waitHost.size()),
                                                snap.waitHost.data());
                            break;
                        }
                        if (snap.state == loom::TrackState::SignalWaiting && !snap.waitSignal.empty()) {
                            label += TextFormat(" (sig:%.*s)", static_cast<int>(snap.waitSignal.size()),
                                                snap.waitSignal.data());
                            break;
                        }
                    }
                    int ex = static_cast<int>(std::lround(e.x * kTileSize));
                    int ey = kHudHeight + static_cast<int>(std::lround(e.y * kTileSize)) -
                             static_cast<int>(e.radius * kTileSize) - 16;
                    int tw = MeasureText(label.c_str(), 10);
                    int tx = std::clamp(ex - tw / 2, 2, width - tw - 2);
                    int ty = std::max(kHudHeight + 1, ey);
                    DrawRectangle(tx - 1, ty - 1, tw + 2, 10, Color{10, 12, 18, 200});
                    DrawText(label.c_str(), tx, ty, 10, game::palette::kGold);
                }

                const loom::TickStats& stats = sched->LastTickStats();
                const char* line1 =
                    TextFormat("T:%lld I:%d TR:%d EV:%d", static_cast<long long>(stats.tick), stats.activeInstances,
                               stats.activeTracks, stats.eventsDispatched);
                const char* line2 =
                    TextFormat("OP:%lld %lldus STR:%zu(-%zu)", static_cast<long long>(stats.instructionsExecuted),
                               static_cast<long long>(stats.tickTimeUs), stats.dynamicStrings, stats.gcFreedStrings);
                DrawRectangle(2, kHudHeight + 2, 168, 22, Color{10, 12, 18, 190});
                DrawText(line1, 4, kHudHeight + 3, 10, game::palette::kCyanMagic);
                DrawText(line2, 4, kHudHeight + 13, 10, LIGHTGRAY);
            }

            if (!traceLogs.empty()) {
                int baseBottom = loadError.empty() ? height : (height - 12);
                int boxH = static_cast<int>(traceLogs.size()) * 10 + 4;
                int boxY = baseBottom - boxH;
                DrawRectangle(0, boxY, width, boxH, Color{10, 12, 18, 185});
                for (size_t i = 0; i < traceLogs.size(); ++i) {
                    DrawText(traceLogs[i].c_str(), 4, boxY + 2 + static_cast<int>(i) * 10, 10, RAYWHITE);
                }
            }
        } else if (!world.RuntimeErrors().empty()) {
            const auto& d = world.RuntimeErrors().back();
            DrawRectangle(0, height - 12, width, 12, Color{120, 20, 20, 220});
            std::string msg = (d.file.empty() ? std::string() : d.file + ":") + std::to_string(d.line) + ":" +
                              std::to_string(d.column) + ": " + d.message;
            DrawText(msg.c_str(), 4, height - 11, 10, WHITE);
        } else if (!world.Logs().empty()) {
            DrawRectangle(0, height - 12, width, 12, Color{16, 16, 22, 180});
            DrawText(world.Logs().back().c_str(), 4, height - 11, 10, LIGHTGRAY);
        }
    };

    return framework::RunApp(config, std::move(hooks));
}
