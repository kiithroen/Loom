#include "Renderer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "Tuning.h"
#include "raylib.h"

namespace survivor {

namespace {

constexpr int kFont = 10;
constexpr float kGridStep = 32.0f;
constexpr int kMaxErrorChars = 60;

constexpr Color kGround{18, 20, 28, 255};
constexpr Color kGridDot{40, 44, 58, 255};
constexpr Color kHudBack{10, 10, 16, 255};
constexpr Color kHudText{230, 230, 240, 255};
constexpr Color kXpBack{30, 30, 46, 255};
constexpr Color kXpFill{80, 200, 255, 255};
constexpr Color kError{255, 90, 90, 255};
constexpr Color kPlayer{235, 235, 245, 255};
constexpr Color kHpBack{60, 20, 20, 255};
constexpr Color kHpFill{90, 220, 110, 255};

// 월드 좌표를 화면 좌표로 옮기는 정수 시점(raylib 의 Camera 와 이름이 겹치지 않게 한다)
struct FieldView {
    int x = 0;
    int y = 0;
};

FieldView MakeView(const Player& player) {
    const float centerY = kHudHeight + (kVirtualHeight - kHudHeight) / 2.0f;
    return {static_cast<int>(std::lround(player.x - kVirtualWidth / 2.0f)), static_cast<int>(std::lround(player.y - centerY))};
}

bool OnScreen(float sx, float sy, float margin) {
    return sx > -margin && sx < kVirtualWidth + margin && sy > kHudHeight - margin && sy < kVirtualHeight + margin;
}

Color EnemyColor(int kind) {
    switch (kind) {
        case 0: return {170, 100, 230, 255};
        case 1: return {90, 190, 90, 255};
        case 2: return {150, 40, 40, 255};
        default: return {150, 150, 150, 255};
    }
}

Color GemColor(int value) {
    if (value <= 1) {
        return {90, 220, 235, 255};
    }
    if (value <= 4) {
        return {90, 220, 110, 255};
    }
    return {255, 200, 60, 255};
}

void DrawGround(const FieldView& cam) {
    ClearBackground(kGround);
    const int step = static_cast<int>(kGridStep);
    const int firstX = ((cam.x % step) + step) % step;
    const int firstY = ((cam.y % step) + step) % step;
    const int startX = firstX == 0 ? 0 : step - firstX;
    const int startY = firstY == 0 ? 0 : step - firstY;
    for (int y = startY; y < kVirtualHeight; y += step) {
        for (int x = startX; x < kVirtualWidth; x += step) {
            if (y >= kHudHeight) {
                DrawPixel(x, y, kGridDot);
            }
        }
    }
}

void DrawGems(const World& world, const FieldView& cam) {
    for (const Gem& g : world.Gems()) {
        const float sx = g.x - cam.x;
        const float sy = g.y - cam.y;
        if (!OnScreen(sx, sy, 4.0f)) {
            continue;
        }
        const float r = g.value > 4 ? 3.0f : 2.0f;
        const Color c = GemColor(g.value);
        DrawTriangle({sx, sy - r}, {sx - r, sy}, {sx + r, sy}, c);
        DrawTriangle({sx - r, sy}, {sx, sy + r}, {sx + r, sy}, c);
    }
}

void DrawEffects(const World& world, const FieldView& cam) {
    const float full = static_cast<float>(std::max(1, kTuning.deathFxTicks));
    for (const Effect& e : world.Effects()) {
        const float sx = e.x - cam.x;
        const float sy = e.y - cam.y;
        if (!OnScreen(sx, sy, e.radius * 2.0f + 4.0f)) {
            continue;
        }
        const float left = std::clamp(static_cast<float>(e.ticks) / full, 0.0f, 1.0f);
        const float r = e.radius * (1.0f + (1.0f - left));
        DrawCircleLines(static_cast<int>(sx), static_cast<int>(sy), r, Fade(WHITE, left));
    }
}

void DrawEnemies(const World& world, const FieldView& cam) {
    for (const Enemy& e : world.Enemies()) {
        const float sx = e.x - cam.x;
        const float sy = e.y - cam.y;
        if (!OnScreen(sx, sy, e.radius + 2.0f)) {
            continue;
        }
        const Color c = e.flashTicks > 0 ? WHITE : EnemyColor(e.kind);
        const int ix = static_cast<int>(std::lround(sx));
        const int iy = static_cast<int>(std::lround(sy));
        DrawCircle(ix, iy, e.radius, c);
        // 층을 표시로 가린다: 무리는 가운데 어두운 점, 개체는 밝은 테두리
        if (e.brain == Brain::Squad) {
            DrawCircle(ix, iy, std::max(1.0f, e.radius * 0.4f), {20, 16, 40, 255});
        } else if (e.brain == Brain::Scripted) {
            DrawCircleLines(ix, iy, e.radius + 1.0f, {255, 230, 120, 255});
        }
    }
}

void DrawHitbox(const Hitbox& h, const FieldView& cam, int64_t tick) {
    const float sx = h.x - cam.x;
    const float sy = h.y - cam.y;
    if (!OnScreen(sx, sy, h.radius + 4.0f)) {
        return;
    }
    const int ix = static_cast<int>(std::lround(sx));
    const int iy = static_cast<int>(std::lround(sy));
    switch (h.look) {
        case HitboxLook::Bolt:
            DrawCircle(ix, iy, std::max(2.0f, h.radius), {255, 250, 200, 255});
            break;
        case HitboxLook::Blade: {
            const float r = std::max(3.0f, h.radius);
            const Color c{190, 205, 225, 255};
            DrawTriangle({sx, sy - r}, {sx - r, sy}, {sx + r, sy}, c);
            DrawTriangle({sx - r, sy}, {sx, sy + r}, {sx + r, sy}, c);
            break;
        }
        case HitboxLook::Aura: {
            const float pulse = 0.5f + 0.5f * std::sin(static_cast<float>(tick) * 0.15f);
            DrawCircle(ix, iy, h.radius, Fade({90, 160, 255, 255}, 0.14f));
            DrawCircleLines(ix, iy, h.radius - pulse * 2.0f, Fade({140, 200, 255, 255}, 0.4f + 0.4f * pulse));
            break;
        }
        case HitboxLook::Flame: {
            const float flicker = (tick % 4 < 2) ? 0.0f : 1.0f;
            DrawCircle(ix, iy, h.radius - flicker, Fade({255, 140, 30, 255}, 0.55f));
            DrawCircle(ix, iy, h.radius * 0.5f, Fade({255, 220, 90, 255}, 0.5f));
            break;
        }
        case HitboxLook::Slash:
            DrawEllipse(ix, iy, h.radius, h.radius * 0.5f, Fade(WHITE, 0.5f));
            break;
        case HitboxLook::Bottle:
            DrawCircle(ix, iy, std::max(2.0f, h.radius), {90, 180, 110, 255});
            DrawPixel(ix - 1, iy - 1, {220, 255, 220, 255});
            break;
        case HitboxLook::Burst:
            DrawCircle(ix, iy, h.radius, Fade({255, 250, 200, 255}, 0.35f));
            DrawCircleLines(ix, iy, h.radius, Fade({255, 255, 255, 255}, 0.8f));
            break;
        case HitboxLook::Count:
            break;
    }
}

void DrawPlayer(const World& world, const FieldView& cam) {
    const Player& p = world.PlayerState();
    const int sx = static_cast<int>(std::lround(p.x - cam.x));
    const int sy = static_cast<int>(std::lround(p.y - cam.y));
    const bool blinkOff = p.invulnTicks > 0 && (world.TickCount() / 3) % 2 == 0;
    if (!blinkOff) {
        DrawCircle(sx, sy, kTuning.playerRadius, kPlayer);
        const float mx = static_cast<float>(sx) + p.aimX * (kTuning.playerRadius + 2.0f);
        const float my = static_cast<float>(sy) + p.aimY * (kTuning.playerRadius + 2.0f);
        DrawCircle(static_cast<int>(std::lround(mx)), static_cast<int>(std::lround(my)), 1.5f, {255, 120, 90, 255});
    }
    const int maxHp = std::max(1, world.MaxHp());
    const float ratio = std::clamp(static_cast<float>(p.hp) / static_cast<float>(maxHp), 0.0f, 1.0f);
    const int barY = sy + static_cast<int>(kTuning.playerRadius) + 3;
    DrawRectangle(sx - 8, barY, 16, 2, kHpBack);
    DrawRectangle(sx - 8, barY, static_cast<int>(std::lround(16.0f * ratio)), 2, kHpFill);
}

std::string FormatTime(int64_t ticks) {
    const int64_t seconds = ticks / kTickRate;
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%02d:%02d", static_cast<int>(seconds / 60), static_cast<int>(seconds % 60));
    return buf;
}

void DrawTextCentered(const std::string& text, int centerX, int y, Color color) {
    DrawText(text.c_str(), centerX - MeasureText(text.c_str(), kFont) / 2, y, kFont, color);
}

void DrawHud(const World& world) {
    const Player& p = world.PlayerState();
    DrawRectangle(0, 0, kVirtualWidth, kHudHeight, kHudBack);
    DrawRectangle(0, 0, kVirtualWidth, 3, kXpBack);
    const float ratio = std::clamp(static_cast<float>(p.xp) / static_cast<float>(std::max(1, world.XpToNext())), 0.0f, 1.0f);
    DrawRectangle(0, 0, static_cast<int>(std::lround(kVirtualWidth * ratio)), 3, kXpFill);

    const std::string level = "Lv " + std::to_string(p.level);
    const std::string kills = "Kills " + std::to_string(world.Kills());
    DrawText(level.c_str(), 3, 3, kFont, kHudText);
    DrawTextCentered(FormatTime(world.RunTicks()), kVirtualWidth / 2, 3, kHudText);
    DrawText(kills.c_str(), kVirtualWidth - 3 - MeasureText(kills.c_str(), kFont), 3, kFont, kHudText);

    // HUD 바로 아래 왼쪽에 가진 스킬을 한 줄씩 적는다. 아래쪽은 오류 줄이 쓴다
    constexpr int kMaxSkillLines = 8;
    const std::vector<Skill>& skills = world.Skills();
    const int lines = std::min<int>(kMaxSkillLines, static_cast<int>(skills.size()));
    for (int i = 0; i < lines; ++i) {
        const std::string line = skills[static_cast<size_t>(i)].name + " " + std::to_string(skills[static_cast<size_t>(i)].level);
        DrawText(line.c_str(), 3, kHudHeight + 3 + i * kFont, kFont, Fade(kHudText, 0.85f));
    }
}

void DrawChoicePanel(const World& world) {
    const Choice& choice = world.CurrentChoice();
    DrawRectangle(0, kHudHeight, kVirtualWidth, kVirtualHeight - kHudHeight, Fade(BLACK, 0.65f));
    DrawTextCentered("LEVEL UP", kVirtualWidth / 2, 24, {255, 220, 90, 255});

    constexpr int kBoxW = 220;
    constexpr int kBoxH = 28;
    constexpr int kBoxGap = 6;
    int y = 44;
    for (size_t i = 0; i < choice.options.size(); ++i) {
        const std::string& option = choice.options[i];
        if (option.empty()) {
            continue;
        }
        const size_t cut = option.find('\n');
        const std::string title = option.substr(0, cut);
        const std::string desc = cut == std::string::npos ? std::string() : option.substr(cut + 1);
        const bool selected = static_cast<int>(i) == choice.cursor;
        const int x = (kVirtualWidth - kBoxW) / 2;
        DrawRectangle(x, y, kBoxW, kBoxH, selected ? Color{50, 60, 100, 255} : Color{24, 26, 40, 255});
        DrawRectangleLines(x, y, kBoxW, kBoxH, selected ? Color{255, 220, 90, 255} : Color{80, 84, 110, 255});
        DrawText(title.c_str(), x + 6, y + 4, kFont, selected ? WHITE : Color{200, 200, 215, 255});
        DrawText(desc.c_str(), x + 6, y + 16, kFont, Color{150, 155, 175, 255});
        y += kBoxH + kBoxGap;
    }
    DrawTextCentered("Up/Down + A", kVirtualWidth / 2, kVirtualHeight - 14, Color{170, 170, 190, 255});
}

void DrawGameOver(const World& world) {
    DrawRectangle(0, kHudHeight, kVirtualWidth, kVirtualHeight - kHudHeight, Fade(BLACK, 0.7f));
    const int cx = kVirtualWidth / 2;
    DrawTextCentered("GAME OVER", cx, 58, kError);
    DrawTextCentered("Survived " + FormatTime(world.RunTicks()) + "  Kills " + std::to_string(world.Kills()), cx, 78, kHudText);
    DrawTextCentered("Press A or R to restart", cx, 98, Color{200, 200, 215, 255});
}

std::string Truncate(const std::string& text) {
    if (static_cast<int>(text.size()) <= kMaxErrorChars) {
        return text;
    }
    return text.substr(0, kMaxErrorChars - 3) + "...";
}

void DrawBottomStrip(const std::string& text, Color color) {
    DrawRectangle(0, kVirtualHeight - 12, kVirtualWidth, 12, Fade(kHudBack, 0.92f));
    DrawText(Truncate(text).c_str(), 4, kVirtualHeight - 11, kFont, color);
}

}  // namespace

void RenderWorld(const World& world, const RenderOverlay& overlay) {
    const FieldView cam = MakeView(world.PlayerState());
    DrawGround(cam);
    DrawGems(world, cam);
    DrawEffects(world, cam);
    DrawEnemies(world, cam);
    for (const Hitbox& h : world.Hitboxes()) {
        DrawHitbox(h, cam, world.TickCount());
    }
    DrawPlayer(world, cam);
    DrawHud(world);

    if (world.CurrentChoice().open) {
        DrawChoicePanel(world);
    }
    if (world.PlayerState().dead) {
        DrawGameOver(world);
    }
    if (overlay.paused) {
        DrawTextCentered("PAUSED", kVirtualWidth / 2, kVirtualHeight / 2 - 5, WHITE);
    }
    if (!overlay.loadError.empty()) {
        DrawBottomStrip(overlay.loadError, kError);
    } else if (!world.RuntimeErrors().empty()) {
        DrawBottomStrip(world.RuntimeErrors().front().message, kError);
    }
}

}  // namespace survivor
