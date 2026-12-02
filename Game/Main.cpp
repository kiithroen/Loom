#include <filesystem>
#include <string>

#include "Framework/App.h"
#include "World.h"

namespace {

constexpr int kTileSize = 16;
constexpr int kHudHeight = 16;
constexpr int kVirtualWidth = game::kMapWidth * kTileSize;
constexpr int kVirtualHeight = kHudHeight + game::kMapHeight * kTileSize;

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

    framework::AppConfig config;
    config.title = "Loom Sample Game";
    config.virtualWidth = kVirtualWidth;
    config.virtualHeight = kVirtualHeight;
    config.initialScale = 3;
    config.tickRate = game::kTickRate;
    config.integerScaling = true;

    framework::AppHooks hooks;
    hooks.onTick = [&](const framework::InputState& input) {
        if (input.IsPressed(framework::Button::Reset)) {
            world.Reset();
        }
        if (input.IsPressed(framework::Button::Reload)) {
            std::string err;
            if (world.LoadScripts(scriptsDir, err)) {
                loadError.clear();
            } else {
                loadError = err;
            }
        }
        game::Input gameInput{};
        gameInput.moveX = input.moveX;
        gameInput.moveY = input.moveY;
        gameInput.attack = input.IsPressed(framework::Button::Action);
        world.Step(gameInput);
    };

    hooks.onRender = [&](int width, int height) {
        ClearBackground(Color{24, 24, 30, 255});

        const auto& player = world.PlayerState();
        const auto& enemies = world.Enemies();
        int aliveEnemies = 0;
        for (const auto& enemy : enemies) {
            if (!enemy.dead) {
                aliveEnemies++;
            }
        }

        // 상단 HUD
        DrawRectangle(0, 0, width, kHudHeight, Color{16, 16, 22, 255});
        DrawText(TextFormat("HP %d/%d", player.hp, player.maxHp), 4, 3, 10, SKYBLUE);
        DrawText(TextFormat("EN %d/%zu", aliveEnemies, enemies.size()), 64, 3, 10, LIGHTGRAY);
        DrawText(TextFormat("T %lld", static_cast<long long>(world.TickCount())), 120, 3, 10, GRAY);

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

        // 하단 로그/오류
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
            DrawText(world.Logs().back().c_str(), 4, height - 11, 10, LIGHTGRAY);
        }
    };

    return framework::RunApp(config, std::move(hooks));
}
