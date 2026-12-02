#include <filesystem>
#include <string>

#include "World.h"
#include "raylib.h"

namespace {

constexpr int kTileSize = 48;
constexpr int kHudHeight = 48;
constexpr int kWindowWidth = game::kMapWidth * kTileSize;
constexpr int kWindowHeight = kHudHeight + game::kMapHeight * kTileSize;

Color EnemyColor(const game::Enemy& enemy, std::string_view state) {
    if (enemy.dead) return DARKGRAY;
    if (enemy.hurtFlashTicks > 0) return WHITE;
    if (enemy.attackFlashTicks > 0) return RED;
    if (state == "Attack") return ORANGE;
    if (state == "Stagger") return YELLOW;
    if (state == "Chase") return MAROON;
    return Color{190, 75, 75, 255};
}

}  // namespace

int main() {
    const std::filesystem::path scriptsDir = std::filesystem::path(LOOM_GAME_DIR) / "Scripts";

    game::World world;
    std::string loadError;
    if (!world.LoadScripts(scriptsDir, loadError)) {
        TraceLog(LOG_ERROR, "Failed to load scripts: %s", loadError.c_str());
    }

    InitWindow(kWindowWidth, kWindowHeight, "Loom Sample Game");
    SetTargetFPS(game::kTickRate);

    constexpr float kFixedDt = 1.0f / static_cast<float>(game::kTickRate);
    float accumulator = 0.0f;
    // 공격 입력은 고정 틱이 소비할 때까지 남겨 둔다. 프레임이 고정 틱보다 짧아 이번 프레임에 Step 이 돌지 않아도 입력을 잃지 않는다
    bool attackQueued = false;

    while (!WindowShouldClose()) {
        if (IsKeyPressed(KEY_R)) {
            world.Reset();
        }
        if (IsKeyPressed(KEY_F5)) {
            std::string err;
            if (world.LoadScripts(scriptsDir, err)) {
                loadError.clear();
            } else {
                loadError = err;
            }
        }

        game::Input input{};
        if (IsKeyDown(KEY_A) || IsKeyDown(KEY_LEFT)) input.moveX -= 1.0f;
        if (IsKeyDown(KEY_D) || IsKeyDown(KEY_RIGHT)) input.moveX += 1.0f;
        if (IsKeyDown(KEY_W) || IsKeyDown(KEY_UP)) input.moveY -= 1.0f;
        if (IsKeyDown(KEY_S) || IsKeyDown(KEY_DOWN)) input.moveY += 1.0f;
        attackQueued = attackQueued || IsKeyPressed(KEY_SPACE);

        accumulator += GetFrameTime();
        while (accumulator >= kFixedDt) {
            input.attack = attackQueued;
            attackQueued = false;
            world.Step(input);
            accumulator -= kFixedDt;
        }

        const auto& player = world.PlayerState();
        const auto& enemies = world.Enemies();
        int aliveEnemies = 0;
        for (const auto& enemy : enemies) {
            if (!enemy.dead) {
                aliveEnemies++;
            }
        }

        BeginDrawing();
        ClearBackground(Color{24, 24, 30, 255});

        // 상단 HUD
        DrawRectangle(0, 0, kWindowWidth, kHudHeight, Color{16, 16, 22, 255});
        DrawText(TextFormat("HP %d/%d", player.hp, player.maxHp), 16, 14, 20, SKYBLUE);
        DrawText(TextFormat("Enemies %d/%zu", aliveEnemies, enemies.size()), 150, 14, 20, LIGHTGRAY);
        DrawText(TextFormat("Tick %lld", static_cast<long long>(world.TickCount())), 340, 14, 20, GRAY);
        DrawText("WASD Move  Space Attack  R Reset  F5 Reload", 495, 16, 12, DARKGRAY);

        // 타일 맵
        for (int ty = 0; ty < game::kMapHeight; ++ty) {
            for (int tx = 0; tx < game::kMapWidth; ++tx) {
                int px = tx * kTileSize;
                int py = kHudHeight + ty * kTileSize;
                if (world.IsWall(tx, ty)) {
                    DrawRectangle(px, py, kTileSize, kTileSize, Color{58, 62, 74, 255});
                    DrawRectangleLines(px, py, kTileSize, kTileSize, Color{40, 44, 54, 255});
                } else {
                    DrawRectangle(px, py, kTileSize, kTileSize, Color{30, 32, 40, 255});
                    DrawRectangleLines(px, py, kTileSize, kTileSize, Color{36, 38, 46, 255});
                }
            }
        }

        // 플레이어
        int playerPx = static_cast<int>(player.x * kTileSize);
        int playerPy = kHudHeight + static_cast<int>(player.y * kTileSize);
        if (player.attackVisualTicks > 0) {
            DrawCircleLines(playerPx, playerPy, player.attackRange * kTileSize, Color{135, 206, 250, 200});
        }
        Color playerColor = player.hurtFlashTicks > 0 ? RED : SKYBLUE;
        DrawCircle(playerPx, playerPy, player.radius * kTileSize, playerColor);

        // 적
        for (size_t i = 0; i < enemies.size(); ++i) {
            const auto& enemy = enemies[i];
            std::string_view stateName = world.EnemyStateName(i);
            int enemyPx = static_cast<int>(enemy.x * kTileSize);
            int enemyPy = kHudHeight + static_cast<int>(enemy.y * kTileSize);
            if (enemy.telegraph && !enemy.dead) {
                DrawCircleLines(enemyPx, enemyPy, (enemy.radius + 0.35f) * kTileSize, GOLD);
            }
            DrawCircle(enemyPx, enemyPy, enemy.radius * kTileSize, EnemyColor(enemy, stateName));

            // 적 HP 바 및 상태 이름
            int barW = 40;
            int barH = 5;
            int barX = enemyPx - barW / 2;
            int barY = enemyPy - static_cast<int>(enemy.radius * kTileSize) - 14;
            DrawRectangle(barX, barY, barW, barH, Color{50, 20, 20, 255});
            if (enemy.maxHp > 0 && enemy.hp > 0) {
                int fillW = (barW * enemy.hp) / enemy.maxHp;
                DrawRectangle(barX, barY, fillW, barH, GREEN);
            }
            DrawText(TextFormat("%.*s", static_cast<int>(stateName.size()), stateName.data()),
                     enemyPx - 20, barY - 14, 12, LIGHTGRAY);
        }

        // 하단 로그/오류
        if (!loadError.empty()) {
            DrawRectangle(0, kWindowHeight - 28, kWindowWidth, 28, Color{120, 20, 20, 220});
            DrawText(loadError.c_str(), 12, kWindowHeight - 22, 16, WHITE);
        } else if (!world.RuntimeErrors().empty()) {
            const auto& d = world.RuntimeErrors().back();
            DrawRectangle(0, kWindowHeight - 28, kWindowWidth, 28, Color{120, 20, 20, 220});
            std::string msg = (d.file.empty() ? std::string() : d.file + ":") + std::to_string(d.line) + ":" +
                              std::to_string(d.column) + ": " + d.message;
            DrawText(msg.c_str(), 12, kWindowHeight - 22, 16, WHITE);
        } else if (!world.Logs().empty()) {
            DrawText(world.Logs().back().c_str(), 12, kWindowHeight - 22, 16, LIGHTGRAY);
        }

        EndDrawing();
    }

    CloseWindow();
    return 0;
}
