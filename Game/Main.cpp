#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "Framework/App.h"
#include "World.h"

namespace {

constexpr int kTileSize = 16;
constexpr int kHudHeight = 20;
constexpr int kVirtualWidth = game::kMapWidth * kTileSize;
constexpr int kVirtualHeight = kHudHeight + game::kMapHeight * kTileSize;

constexpr std::array<uint8_t, 6> kHeartMask = {
    0b0110110,
    0b1111111,
    0b1111111,
    0b0111110,
    0b0011100,
    0b0001000,
};

Color RelicColor(game::RelicId id) {
    switch (id) {
        case game::RelicId::HeartVessel:
            return Color{230, 72, 92, 255};
        case game::RelicId::KeenEdge:
            return Color{120, 210, 255, 255};
        case game::RelicId::SwiftBoots:
            return Color{96, 214, 134, 255};
        case game::RelicId::AegisCrest:
            return GOLD;
        case game::RelicId::VampiricFang:
            return Color{190, 96, 224, 255};
        case game::RelicId::None:
            break;
    }
    return GOLD;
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

void DrawHeartIcon(int x, int y, bool filled) {
    Color body = filled ? Color{225, 56, 72, 255} : Color{48, 30, 40, 255};
    Color highlight = filled ? Color{255, 140, 150, 255} : Color{72, 46, 58, 255};
    for (int row = 0; row < 6; ++row) {
        uint8_t bits = kHeartMask[static_cast<size_t>(row)];
        for (int col = 0; col < 7; ++col) {
            if ((bits & (1u << (6 - col))) == 0) {
                continue;
            }
            bool isHighlight = (row == 1 && col == 1);
            DrawPixel(x + col, y + row, isHighlight ? highlight : body);
        }
    }
}

void DrawRoom(const game::DungeonRoom& room, const game::World* world, int originX, int originY) {
    for (int ty = 0; ty < game::kRoomHeight; ++ty) {
        for (int tx = 0; tx < game::kRoomWidth; ++tx) {
            int px = originX + tx * kTileSize;
            int py = originY + ty * kTileSize;
            Color floorCol = ((tx + ty) % 2 == 0) ? Color{26, 28, 36, 255} : Color{30, 32, 42, 255};
            DrawRectangle(px, py, kTileSize, kTileSize, floorCol);

            game::TileKind tile = room.TileAt(tx, ty);
            switch (tile) {
                case game::TileKind::Floor:
                    break;
                case game::TileKind::Wall:
                    DrawRectangle(px, py, kTileSize, kTileSize, Color{56, 62, 78, 255});
                    DrawRectangle(px, py, kTileSize, 3, Color{76, 84, 104, 255});
                    DrawRectangleLines(px, py, kTileSize, kTileSize, Color{38, 42, 54, 255});
                    break;
                case game::TileKind::Pillar:
                    DrawRectangle(px + 2, py + 3, kTileSize - 4, kTileSize - 4, Color{74, 80, 98, 255});
                    DrawRectangle(px + 2, py + 2, kTileSize - 4, 5, Color{108, 116, 138, 255});
                    DrawRectangleLines(px + 2, py + 2, kTileSize - 4, kTileSize - 3, Color{42, 46, 58, 255});
                    break;
                case game::TileKind::Door:
                    DrawRectangle(px, py, kTileSize, kTileSize, Color{36, 33, 44, 255});
                    DrawRectangle(px + 1, py + 1, kTileSize - 2, kTileSize - 2,
                                  room.doorsLocked ? Color{110, 62, 46, 255} : Color{48, 44, 58, 255});
                    if (!room.doorsLocked) {
                        DrawRectangleLines(px + 2, py + 2, kTileSize - 4, kTileSize - 4, Color{160, 138, 86, 255});
                    } else {
                        DrawRectangle(px + 3, py + 2, 2, kTileSize - 4, Color{155, 160, 175, 255});
                        DrawRectangle(px + 7, py + 2, 2, kTileSize - 4, Color{155, 160, 175, 255});
                        DrawRectangle(px + 11, py + 2, 2, kTileSize - 4, Color{155, 160, 175, 255});
                    }
                    break;
                case game::TileKind::Spike: {
                    game::SpikePhase phase = world ? world->SpikePhaseAt(tx, ty) : game::SpikePhase::Retracted;
                    DrawRectangle(px + 2, py + 2, kTileSize - 4, kTileSize - 4, Color{18, 20, 26, 255});
                    if (phase == game::SpikePhase::Retracted) {
                        for (int sy = 0; sy < 2; ++sy) {
                            for (int sx = 0; sx < 2; ++sx) {
                                DrawRectangle(px + 4 + sx * 6, py + 4 + sy * 6, 2, 2, Color{58, 64, 78, 255});
                            }
                        }
                    } else if (phase == game::SpikePhase::Warning) {
                        DrawRectangleLines(px + 2, py + 2, kTileSize - 4, kTileSize - 4, Color{220, 165, 65, 255});
                        for (int sy = 0; sy < 2; ++sy) {
                            for (int sx = 0; sx < 2; ++sx) {
                                DrawRectangle(px + 4 + sx * 6, py + 4 + sy * 6, 2, 2, Color{235, 185, 80, 255});
                            }
                        }
                    } else {
                        for (int sy = 0; sy < 2; ++sy) {
                            for (int sx = 0; sx < 2; ++sx) {
                                int tipX = px + 5 + sx * 6;
                                int tipY = py + 4 + sy * 6;
                                DrawTriangle({static_cast<float>(tipX), static_cast<float>(tipY)},
                                             {static_cast<float>(tipX - 2), static_cast<float>(tipY + 4)},
                                             {static_cast<float>(tipX + 2), static_cast<float>(tipY + 4)},
                                             Color{225, 232, 244, 255});
                            }
                        }
                    }
                    break;
                }
            }
        }
    }

    for (const game::TileCoord& p : room.pedestals) {
        int px = originX + p.x * kTileSize;
        int py = originY + p.y * kTileSize;
        DrawRectangle(px + 3, py + 3, kTileSize - 6, kTileSize - 5, Color{96, 102, 118, 255});
        DrawRectangle(px + 4, py + 2, kTileSize - 8, 5, Color{138, 146, 168, 255});
        const game::RelicPedestal* ped = world ? world->PedestalAt(room.index, p.x, p.y) : nullptr;
        if (ped && !ped->taken && ped->relic != game::RelicId::None) {
            Color rc = RelicColor(ped->relic);
            DrawRectangle(px + 5, py + 3, 6, 5, rc);
            DrawRectangleLines(px + 5, py + 3, 6, 5, WHITE);
        }
    }

    for (const game::TileCoord& s : room.enemySpawns) {
        int cx = originX + s.x * kTileSize + kTileSize / 2;
        int cy = originY + s.y * kTileSize + kTileSize / 2;
        DrawCircleLines(cx, cy, 4.0f, Color{110, 56, 62, 140});
    }

    for (const game::TileCoord& b : room.bossSpawns) {
        int cx = originX + b.x * kTileSize + kTileSize / 2;
        int cy = originY + b.y * kTileSize + kTileSize / 2;
        DrawCircleLines(cx, cy, 6.0f, Color{180, 58, 62, 180});
    }
}

void DrawPlayerSprite(int px, int py, const game::Player& player) {
    auto [dx, dy] = game::DirectionDelta(player.facing);
    const float baseAngle = std::atan2(static_cast<float>(dy), static_cast<float>(dx));

    if (player.attackVisualTicks > 0) {
        const float halfArc = std::acos(game::kPlayerAttackArcCos);
        const float outerR = player.attackRange * kTileSize;
        const float innerR = std::max(4.0f, player.radius * kTileSize + 2.0f);
        constexpr int kArcSegments = 8;
        Color arcColor = (player.hp >= player.maxHp && player.maxHp > 0) ? Color{170, 240, 255, 220}
                                                                         : Color{230, 240, 255, 210};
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
            DrawLineV(i0, o0, Color{arcColor.r, arcColor.g, arcColor.b, 90});
            if (i == kArcSegments - 1) {
                DrawLineV(i1, o1, Color{arcColor.r, arcColor.g, arcColor.b, 90});
            }
        }
    }

    if (player.parryFlashTicks > 0) {
        float t = 1.0f - static_cast<float>(player.parryFlashTicks) / static_cast<float>(game::kParryFlashTicks);
        DrawCircleLines(px, py, (player.radius + 0.25f + t * 0.55f) * kTileSize, GOLD);
    }

    Color bodyColor = SKYBLUE;
    if (player.hp <= 0) {
        bodyColor = DARKGRAY;
    } else if (player.hurtFlashTicks > 0) {
        bodyColor = RED;
    } else if (player.invulnTicks > 0 && (player.invulnTicks / 3) % 2 == 0) {
        bodyColor = Color{110, 165, 220, 160};
    }
    int r = static_cast<int>(player.radius * kTileSize);
    DrawCircle(px, py, static_cast<float>(r), bodyColor);

    if (player.parryTicks > 0 || player.guarding) {
        Color shieldCol = player.parryTicks > 0 ? GOLD
                                                : (player.guardFlashTicks > 0 ? WHITE : Color{130, 200, 255, 255});
        int sx = px + dx * (r + 2);
        int sy = py + dy * (r + 2);
        if (dx != 0) {
            DrawRectangle(sx - 1, sy - 5, 3, 11, shieldCol);
        } else {
            DrawRectangle(sx - 5, sy - 1, 11, 3, shieldCol);
        }
    }

    int eyeX = px + dx * (r - 1);
    int eyeY = py + dy * (r - 1);
    DrawRectangle(eyeX - 1, eyeY - 1, 3, 3, WHITE);
}

void DrawProjectileSprite(const game::Projectile& proj, int originY) {
    int px = static_cast<int>(std::lround(proj.x * kTileSize));
    int py = originY + static_cast<int>(std::lround(proj.y * kTileSize));
    float pr = std::max(2.0f, proj.radius * kTileSize);
    if (proj.kind == game::ProjectileKind::SwordBeam) {
        DrawCircle(px, py, pr, Color{160, 245, 255, 255});
        DrawCircleLines(px, py, pr + 1.0f, WHITE);
        return;
    }
    Color col = proj.reflected ? GOLD : Color{255, 110, 80, 255};
    Color core = proj.reflected ? WHITE : Color{255, 220, 140, 255};
    DrawCircle(px, py, pr, col);
    DrawCircle(px, py, std::max(1.0f, pr * 0.5f), core);
}

void DrawHud(const game::World& world, int width) {
    const game::Player& player = world.PlayerState();
    const game::DungeonFloor& floor = world.Floor();
    const game::DungeonRoom& currentRoom = world.CurrentRoom();

    DrawRectangle(0, 0, width, kHudHeight, Color{14, 15, 22, 255});
    DrawLine(0, kHudHeight - 1, width, kHudHeight - 1, Color{52, 58, 76, 255});

    // 1. 좌측: 하트 및 층/방 표시
    const int heartsPerRow = 5;
    const bool twoRows = player.maxHp > heartsPerRow;
    for (int i = 0; i < player.maxHp; ++i) {
        int col = i % heartsPerRow;
        int row = i / heartsPerRow;
        int hx = 6 + col * 9;
        int hy = twoRows ? (3 + row * 8) : 7;
        DrawHeartIcon(hx, hy, i < player.hp);
    }

    std::string_view typeLabel = game::RoomTypeName(currentRoom.type);
    DrawText(TextFormat("1F %.*s", static_cast<int>(typeLabel.size()), typeLabel.data()), 56, 5, 10,
             Color{185, 194, 214, 255});

    // 2. 중앙: 유물 슬롯 5칸
    const auto& relics = world.Relics();
    const int slotStartX = 122;
    for (size_t i = 0; i < game::kMaxRelicSlots; ++i) {
        int sx = slotStartX + static_cast<int>(i) * 17;
        DrawRectangle(sx, 3, 14, 14, Color{22, 24, 34, 255});
        DrawRectangleLines(sx, 3, 14, 14, Color{66, 72, 92, 255});
        if (relics[i] != 0) {
            DrawRectangle(sx + 3, 6, 8, 8, RelicColor(static_cast<game::RelicId>(relics[i])));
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
                    cellColor = Color{156, 164, 184, 255};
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

int main() {
    game::World world;
    std::string loadError;

    framework::AppConfig config;
    config.title = "Loom Dungeon";
    config.virtualWidth = kVirtualWidth;
    config.virtualHeight = kVirtualHeight;
    config.initialScale = 3;
    config.tickRate = game::kTickRate;
    config.integerScaling = true;
#if defined(__ANDROID__)
    config.enableTouchOverlay = true;
#endif

    auto loadGameAssets = [&](bool initial) {
        std::string scriptErr;
        std::string roomErr;
#if defined(__ANDROID__)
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
        (void)initial;
#elif defined(__EMSCRIPTEN__)
        if (initial) {
            world.LoadScripts("/Scripts", scriptErr);
        } else {
            world.ReloadScripts("/Scripts", scriptErr);
        }
        world.LoadRooms("/Rooms", roomErr);
#else
        const std::filesystem::path scriptsDir = std::filesystem::path(LOOM_GAME_DIR) / "Scripts";
        const std::filesystem::path roomsDir = std::filesystem::path(LOOM_GAME_DIR) / "Rooms";
        if (initial) {
            world.LoadScripts(scriptsDir, scriptErr);
        } else {
            world.ReloadScripts(scriptsDir, scriptErr);
        }
        world.LoadRooms(roomsDir, roomErr);
#endif
        if (!roomErr.empty()) {
            loadError = roomErr;
        } else if (!scriptErr.empty()) {
            loadError = scriptErr;
        } else {
            loadError.clear();
        }
    };

    framework::AppHooks hooks;
    hooks.onInit = [&]() {
        loadGameAssets(true);
        world.NewRun(1);
        if (!loadError.empty()) {
            TraceLog(LOG_ERROR, "Failed to load assets: %s", loadError.c_str());
        }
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
        }
#endif
        game::Input gameInput{};
        gameInput.moveX = input.moveX;
        gameInput.moveY = input.moveY;
        gameInput.attack = !restartedByAction && input.IsPressed(framework::Button::Action);
        gameInput.guard = input.IsDown(framework::Button::Secondary);
        gameInput.guardPressed = input.IsPressed(framework::Button::Secondary);
        world.Step(gameInput);
    };

    hooks.onRender = [&](int width, int height) {
        ClearBackground(Color{18, 18, 24, 255});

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

            DrawRoom(floor.rooms[static_cast<size_t>(tr.fromRoom)], nullptr, fromOffX, fromOffY);
            DrawRoom(floor.rooms[static_cast<size_t>(tr.toRoom)], nullptr, toOffX, toOffY);

            float startX = tr.fromX - static_cast<float>(dx * game::kRoomWidth);
            float startY = tr.fromY - static_cast<float>(dy * game::kRoomHeight);
            float curX = startX + (tr.toX - startX) * t;
            float curY = startY + (tr.toY - startY) * t;
            int px = toOffX + static_cast<int>(std::lround(curX * kTileSize));
            int py = toOffY + static_cast<int>(std::lround(curY * kTileSize));
            DrawPlayerSprite(px, py, player);
        } else {
            DrawRoom(world.CurrentRoom(), &world, 0, kHudHeight);
            int px = static_cast<int>(std::lround(player.x * kTileSize));
            int py = kHudHeight + static_cast<int>(std::lround(player.y * kTileSize));
            DrawPlayerSprite(px, py, player);

            const auto& enemies = world.Enemies();
            for (size_t i = 0; i < enemies.size(); ++i) {
                const auto& enemy = enemies[i];
                std::string_view stateName = world.EnemyStateName(i);
                int enemyPx = static_cast<int>(std::lround(enemy.x * kTileSize));
                int enemyPy = kHudHeight + static_cast<int>(std::lround(enemy.y * kTileSize));
                if (enemy.telegraph && !enemy.dead) {
                    DrawCircleLines(enemyPx, enemyPy, (enemy.radius + 0.35f) * kTileSize, GOLD);
                }
                DrawCircle(enemyPx, enemyPy, enemy.radius * kTileSize, EnemyColor(enemy, stateName));
                if (!enemy.dead && enemy.kind == game::EnemyKind::SkeletonArcher) {
                    DrawCircleLines(enemyPx, enemyPy, enemy.radius * kTileSize * 0.55f, WHITE);
                } else if (!enemy.dead && enemy.kind == game::EnemyKind::SkeletonKnight) {
                    DrawCircleLines(enemyPx, enemyPy, enemy.radius * kTileSize, LIGHTGRAY);
                } else if (!enemy.dead && enemy.kind == game::EnemyKind::CryptGuardian) {
                    DrawCircleLines(enemyPx, enemyPy, enemy.radius * kTileSize + 1.0f,
                                    enemy.phase >= 2 ? Color{255, 110, 140, 255} : GOLD);
                }

                int barW = 14;
                int barH = 2;
                int barX = enemyPx - barW / 2;
                int barY = enemyPy - static_cast<int>(enemy.radius * kTileSize) - 4;
                DrawRectangle(barX, barY, barW, barH, Color{50, 20, 20, 255});
                if (enemy.maxHp > 0 && enemy.hp > 0) {
                    int fillW = (barW * enemy.hp) / enemy.maxHp;
                    DrawRectangle(barX, barY, fillW, barH, GREEN);
                }
            }

            for (const game::Projectile& proj : world.Projectiles()) {
                DrawProjectileSprite(proj, kHudHeight);
            }

            if (const game::RelicPedestal* nearby = world.NearbyPedestal()) {
                std::string_view rname = game::RelicName(nearby->relic);
                const char* prompt = TextFormat("A: %.*s", static_cast<int>(rname.size()), rname.data());
                int tw = MeasureText(prompt, 10);
                int tx = std::clamp(nearby->tx * kTileSize + kTileSize / 2 - tw / 2, 4, width - tw - 4);
                int ty = kHudHeight + std::max(2, nearby->ty * kTileSize - 12);
                DrawRectangle(tx - 2, ty - 1, tw + 4, 11, Color{10, 12, 18, 210});
                DrawText(prompt, tx, ty, 10, RelicColor(nearby->relic));
            }
        }
        EndScissorMode();

        // 상단 320x20 HUD
        DrawHud(world, width);

        // 보스 체력바 (살아 있는 보스가 있을 때)
        for (const game::Enemy& enemy : world.Enemies()) {
            if (!enemy.dead && enemy.kind == game::EnemyKind::CryptGuardian) {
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

        // 오류·로그 오버레이 (있을 때만 표시)
        if (!loadError.empty()) {
            DrawRectangle(0, height - 12, width, 12, Color{120, 20, 20, 220});
            DrawText(loadError.c_str(), 4, height - 11, 10, WHITE);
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
