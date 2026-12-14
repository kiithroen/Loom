#include "Renderer.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "DialogueLayout.h"
#include "Framework/ErrorStrip.h"
#include "Framework/Profiler.h"
#include "Loom/RuntimeTools.h"

namespace game {

// 20x10 타일 뷰포트가 focus 를 가운데에 두도록 카메라(월드 정수 픽셀)를 구하고 방 경계 안으로 클램프한다.
// 방이 뷰포트보다 작으면 0 에 고정된다
std::pair<int, int> ComputeCameraOffset(const game::DungeonRoom& room, float focusX, float focusY) {
    const int viewW = game::kRoomWidth * kTileSize;
    const int viewH = game::kRoomHeight * kTileSize;
    const int roomPxW = room.width * kTileSize;
    const int roomPxH = room.height * kTileSize;
    int maxX = std::max(0, roomPxW - viewW);
    int maxY = std::max(0, roomPxH - viewH);
    int camX = std::clamp(framework::SnapToPixel(focusX) - viewW / 2, 0, maxX);
    int camY = std::clamp(framework::SnapToPixel(focusY) - viewH / 2, 0, maxY);
    return {camX, camY};
}

namespace {

// 디버그 HUD(히트박스·상태 라벨·틱 통계·추적 로그)는 개발 구성에서만 그린다. 출시 구성에서는 상수 false 라 분기가 코드째 빠진다
#ifdef LOOM_DEV
constexpr bool kDebugHudBuild = true;
#else
constexpr bool kDebugHudBuild = false;
#endif

Color RelicColor(std::string_view colorName) {
    if (colorName == "red") return game::palette::kRed;
    if (colorName == "cyan") return game::palette::kCyanMagic;
    if (colorName == "green") return game::palette::kSlimeBright;
    if (colorName == "purple") return game::palette::kPurple;
    if (colorName == "bone") return game::palette::kBone;
    return game::palette::kGold;
}

// 상호작용 안내 한 줄. centerX 에 가운데 맞추되 화면 좌우와 HUD 에 잘리지 않게 붙이고 반투명 바탕을 깐다
void DrawInteractPrompt(const char* text, int centerX, int y, int screenWidth, Color color) {
    const int tw = MeasureText(text, 10);
    const int tx = std::clamp(centerX - tw / 2, 4, screenWidth - tw - 4);
    const int ty = std::max(kHudHeight + 2, y);
    DrawRectangle(tx - 2, ty - 1, tw + 4, 11, Color{14, 15, 23, 220});
    DrawText(text, tx, ty, 10, color);
}

// 적 상태 이름과 타이머에 따라 몸 색을 정한다. 피격·공격 번쩍임, 기절, 공격 준비, 경직 순으로 우선하고 그 뒤에 종류별 기본색이다
Color EnemyColor(const game::Enemy& enemy, std::string_view state) {
    if (enemy.dead) return DARKGRAY;
    if (enemy.hurtFlashTicks > 0) return WHITE;
    if (enemy.attackFlashTicks > 0) return RED;
    if (enemy.stunTicks > 0 || state == "Stunned" || state == "Groggy") return Color{110, 210, 255, 255};
    if (state == "Attack" || state == "PrepareDash" || state == "Aim" || state == "HeavySlash") return ORANGE;
    if (state == "Stagger") return YELLOW;
    if (enemy.defId == "Slime") return Color{76, 188, 108, 255};
    if (enemy.defId == "SkeletonArcher") return Color{156, 106, 206, 255};
    if (enemy.defId == "SkeletonKnight") return Color{156, 166, 182, 255};
    if (enemy.isBoss) return enemy.phase >= 2 ? Color{214, 52, 98, 255} : Color{148, 66, 186, 255};
    if (state == "Chase") return MAROON;
    return Color{190, 75, 75, 255};
}

void DrawHeartIcon(const game::SpriteAtlas& atlas, int x, int y, bool filled) {
    Color tint = filled ? WHITE : Color{60, 56, 72, 180};
    atlas.DrawCell(0, 7, x, y, false, tint);
}

// 아틀라스 8행: 상인 2프레임(0·1), 동전 2프레임(2·3), 진열대(4), 상점 물건(5~7, 14), 체급 강화(8~10, upgrades.json atlasCol), 드랍(11~13)
constexpr int kShopAtlasRow = 8;
constexpr int kMerchantCol = 0;
constexpr int kCoinCol = 2;
constexpr int kShelfCol = 4;
// 아틀라스 9행: 부서지는 타일(항아리 0, 해골 더미 1)과 영혼 조각(2). 영혼 조각은 동전과 같은 자리에 그려져 있다
constexpr int kBreakableAtlasRow = 9;
constexpr int kPotCol = 0;
constexpr int kBonesCol = 1;
constexpr int kShardCol = 2;
constexpr int kCurseAltarCol = 6;  // 9행 6칸: 저주 제단

// 무기 아이콘은 아틀라스 9행의 weapons.json atlasCol 칸이다. 모르는 무기는 검(3칸)으로 그린다
constexpr int kWeaponAtlasRow = 9;
int WeaponIconCol(const game::GameData& data, std::string_view weaponId) {
    const game::WeaponDef* def = data.FindWeapon(weaponId);
    return def ? def->atlasCol : 3;
}

// 스킬 아이콘(아틀라스 9행의 skills.json atlasCol 칸)을 dst 에 그린다. 모르는 스킬은 그리지 않는다
constexpr int kSkillAtlasRow = 9;
void DrawSkillIcon(const game::SpriteAtlas& atlas, const game::GameData& data, std::string_view skillId, Rectangle dst,
                   Color tint = WHITE) {
    if (const game::SkillDef* def = data.FindSkill(skillId)) {
        atlas.DrawCellScaled(def->atlasCol, kSkillAtlasRow, dst, false, tint);
    }
}

// 8행의 드랍 아이콘 칸: 파란 하트, 강화 구슬(공격력·이동 속도)
constexpr int kShieldHeartCol = 11;
constexpr int kAttackOrbCol = 12;
constexpr int kSpeedOrbCol = 13;

int DropAtlasCol(game::DropKind kind) {
    switch (kind) {
        case game::DropKind::ShieldHeart:
            return kShieldHeartCol;
        case game::DropKind::AttackOrb:
            return kAttackOrbCol;
        case game::DropKind::SpeedOrb:
            return kSpeedOrbCol;
    }
    return kShieldHeartCol;
}

// 낱말 단위로 maxWidth(px) 안에 들게 줄을 나눈다. 한 낱말이 너무 길면 그 낱말만으로 한 줄이다.
// 다 드러나기 전에도 전체 글로 나눠 두어 글자가 드러나는 동안 줄이 바뀌지 않게 한다
std::vector<std::string> WrapText(std::string_view text, int maxWidth, int fontSize) {
    std::vector<std::string> lines;
    std::string current;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find(' ', pos);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        std::string word(text.substr(pos, end - pos));
        std::string candidate = current.empty() ? word : current + " " + word;
        if (!current.empty() && MeasureText(candidate.c_str(), fontSize) > maxWidth) {
            lines.push_back(std::move(current));
            current = std::move(word);
        } else {
            current = std::move(candidate);
        }
        pos = end + 1;
    }
    if (!current.empty() || lines.empty()) {
        lines.push_back(std::move(current));
    }
    return lines;
}

// 아래쪽 대화창(말하는 이 꼬리표·줄바꿈한 대사·넘김 표시)과 그 위 오른쪽의 선택지 상자를 그린다
void DrawDialogue(const game::SpriteAtlas& atlas, const game::DialogueState& dialogue, int width, int height, int64_t tick) {
    constexpr int kFont = game::DialogueLayout::kFont;
    constexpr int kLineH = game::DialogueLayout::kLineH;
    constexpr int kMaxLines = game::DialogueLayout::kMaxLines;
    const Color back = Color{14, 15, 23, 238};
    const game::DialogueLayout layout = game::ComputeDialogueLayout(dialogue, width, height, MeasureText);
    const int boxX = layout.boxX;
    const int boxW = layout.boxW;
    const int boxH = layout.boxH;
    const int boxY = layout.boxY;

    if (!dialogue.text.empty()) {
        DrawRectangle(boxX, boxY, boxW, boxH, back);
        DrawRectangleLines(boxX, boxY, boxW, boxH, game::palette::kSlateHi);
        DrawRectangleLines(boxX + 1, boxY + 1, boxW - 2, boxH - 2, game::palette::kSlateDark);
        if (!dialogue.speaker.empty()) {
            const int tagW = MeasureText(dialogue.speaker.c_str(), kFont) + 8;
            DrawRectangle(boxX + 6, boxY - 11, tagW, 12, back);
            DrawRectangleLines(boxX + 6, boxY - 11, tagW, 12, game::palette::kSlateHi);
            DrawText(dialogue.speaker.c_str(), boxX + 10, boxY - 9, kFont, game::palette::kGold);
        }
        const std::vector<std::string> lines = WrapText(dialogue.text, boxW - 14, kFont);
        int remaining = dialogue.choosing ? dialogue.textLength : dialogue.revealed;
        for (size_t i = 0; i < lines.size() && i < static_cast<size_t>(kMaxLines) && remaining > 0; ++i) {
            // 보이는 글자 수(UTF-8 코드 포인트)까지만 남긴다
            std::string shown(lines[i].substr(0, loom::CodePointByteOffset(lines[i], remaining)));
            remaining -= static_cast<int>(loom::CountCodePoints(lines[i])) + 1;  // 줄을 나눈 자리의 빈칸 한 글자
            DrawText(shown.c_str(), boxX + 7, boxY + 6 + static_cast<int>(i) * kLineH, kFont, game::palette::kBone);
        }
        const bool waiting = !dialogue.choosing && dialogue.revealed >= dialogue.textLength && !dialogue.prompt.answered;
        if (waiting && (tick / 20) % 2 == 0) {
            atlas.DrawRegion(game::fx::kDialogArrow, boxX + boxW - 10, boxY + boxH - 8);
        }
    }

    if (dialogue.choosing) {
        const int chX = layout.choiceX;
        const int chY = layout.choiceY;
        const int chW = layout.choiceW;
        const int chH = layout.choiceH;
        DrawRectangle(chX, chY, chW, chH, back);
        DrawRectangleLines(chX, chY, chW, chH, game::palette::kSlateHi);
        int row = 0;
        for (size_t i = 0; i < dialogue.prompt.options.size(); ++i) {
            if (dialogue.prompt.options[i].empty()) {
                continue;
            }
            const bool selected = static_cast<int>(i) == dialogue.prompt.cursor;
            const int ty = chY + game::DialogueLayout::kChoicePadTop + row * kLineH;
            if (selected) {
                DrawText(">", chX + 5, ty, kFont, game::palette::kGold);
            }
            DrawText(dialogue.prompt.options[i].c_str(), chX + 14, ty, kFont,
                     selected ? game::palette::kWhite : game::palette::kSlateHi);
            row++;
        }
    }
}

const char* OptionRowLabel(framework::OptionRow row) {
    switch (row) {
        case framework::OptionRow::Volume: return "VOLUME";
        case framework::OptionRow::Sound: return "SOUND";
        case framework::OptionRow::Fullscreen: return "FULLSCREEN";
        case framework::OptionRow::IntegerScaling: return "PIXEL PERFECT";
        case framework::OptionRow::Bloom: return "BLOOM";
        case framework::OptionRow::Crt: return "CRT";
    }
    return "";
}

// 화면 가운데 일시정지 상자: 제목, 설정 줄(커서 줄은 금색, 음량은 칸 막대, 나머지는 ON/OFF), 조작 안내
void DrawPauseMenu(const RenderState& state, int width, int height) {
    constexpr int kFont = 10;
    constexpr int kRowH = 12;
    constexpr int kCell = 4;  // 음량 막대 한 칸 너비. 칸 사이는 1 픽셀 띄운다
    const char* title = "PAUSED";
    const char* choose = state.touchControls ? "STICK: SELECT / CHANGE" : "UP/DOWN: SELECT  LEFT/RIGHT: CHANGE";
    const char* resume = state.touchControls ? "II: RESUME" : "ESC/P: RESUME";
    const std::vector<framework::OptionRow> noRows;
    const std::vector<framework::OptionRow>& rows = state.optionsMenu ? state.optionsMenu->rows : noRows;
    const int rowCount = static_cast<int>(rows.size());

    const int boxW = std::max(150, (rows.empty() ? MeasureText(resume, kFont) : MeasureText(choose, kFont)) + 16);
    const int boxH = 21 + rowCount * kRowH + (rows.empty() ? 14 : 30);
    const int boxX = (width - boxW) / 2;
    const int boxY = (height - boxH) / 2;
    DrawRectangle(boxX, boxY, boxW, boxH, Color{12, 12, 18, 225});
    DrawRectangleLines(boxX, boxY, boxW, boxH, game::palette::kSlateHi);
    DrawText(title, boxX + (boxW - MeasureText(title, kFont)) / 2, boxY + 7, kFont, game::palette::kWhite);

    for (int i = 0; i < rowCount; ++i) {
        const framework::OptionRow row = rows[static_cast<size_t>(i)];
        const bool selected = i == state.optionsMenu->cursor;
        const Color labelCol = selected ? game::palette::kGold : game::palette::kSlateHi;
        const int ty = boxY + 23 + i * kRowH;
        if (selected) {
            DrawText(">", boxX + 8, ty, kFont, game::palette::kGold);
        }
        DrawText(OptionRowLabel(row), boxX + 18, ty, kFont, labelCol);
        const int rightX = boxX + boxW - 12;
        if (row == framework::OptionRow::Volume) {
            // 음소거 중에도 음량은 그대로 보이되 어둡게 그린다
            const Color on = state.options.muted ? game::palette::kSlateLight : labelCol;
            const int barW = framework::kVolumeSteps * (kCell + 1) - 1;
            for (int s = 0; s < framework::kVolumeSteps; ++s) {
                const int cx = rightX - barW + s * (kCell + 1);
                DrawRectangle(cx, ty + 1, kCell, 7, s < state.options.volume ? on : game::palette::kSlateDark);
            }
        } else {
            const char* value = framework::OptionRowOn(row, state.options) ? "ON" : "OFF";
            DrawText(value, rightX - MeasureText(value, kFont), ty, kFont, selected ? game::palette::kWhite : labelCol);
        }
    }

    const int hintY = boxY + 23 + rowCount * kRowH + (rows.empty() ? -2 : 4);
    if (!rows.empty()) {
        DrawText(choose, boxX + (boxW - MeasureText(choose, kFont)) / 2, hintY, kFont, game::palette::kSlateLight);
    }
    const int resumeY = rows.empty() ? hintY : hintY + kRowH;
    DrawText(resume, boxX + (boxW - MeasureText(resume, kFont)) / 2, resumeY, kFont, game::palette::kSlateLight);
}

void DrawNpcSprite(const game::SpriteAtlas& atlas, const game::Npc& npc, const game::Player& player, int64_t tick,
                   int originX, int originY) {
    const int px = originX + framework::SnapToPixel(npc.x);
    const int py = originY + framework::SnapToPixel(npc.y);
    atlas.DrawCell(14, 1, px - 8, py - 8, false, Color{255, 255, 255, 110});
    const int frame = static_cast<int>((tick / 30) % 2);
    atlas.DrawCell(kMerchantCol + frame, kShopAtlasRow, px - 8, py - 12, player.x < npc.x - 1.6f);
}

// 타일·방 인덱스로 만든 해시로 바닥 변형을 정한다. 프레임이 달라도 같은 칸은 늘 같은 변형이 나온다(0이 70%)
// 적 정의 ID(CamelCase)를 보스 체력바 제목으로 바꾼다. "CryptGuardian" -> "CRYPT GUARDIAN"
std::string BossTitle(std::string_view id) {
    std::string out;
    out.reserve(id.size() + 4);
    for (size_t i = 0; i < id.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(id[i]);
        if (i > 0 && std::isupper(c) && !std::isupper(static_cast<unsigned char>(id[i - 1]))) {
            out.push_back(' ');
        }
        out.push_back(static_cast<char>(std::toupper(c)));
    }
    return out;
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
    int themeRow = 0;
    if (world) {
        if (world->Floor().theme == game::FloorTheme::Cavern) {
            themeRow = 10;
        } else if (world->Floor().theme == game::FloorTheme::Sanctum) {
            themeRow = 11;
        }
    }
    const int64_t animTick = world ? world->TickCount() : 0;
    const int hazardFrame = static_cast<int>((animTick / 20) % 2);
    for (int ty = 0; ty < room.height; ++ty) {
        for (int tx = 0; tx < room.width; ++tx) {
            int px = originX + tx * kTileSize;
            int py = originY + ty * kTileSize;
            atlas.DrawCell(FloorVariant(tx, ty, room.index), themeRow, px, py);

            game::TileKind tile = room.TileAt(tx, ty);
            switch (tile) {
                case game::TileKind::Floor:
                    break;
                case game::TileKind::Wall: {
                    bool southIsWall = (ty + 1 < room.height) &&
                                       room.TileAt(tx, ty + 1) == game::TileKind::Wall;
                    atlas.DrawCell(southIsWall ? 4 : 5, themeRow, px, py);
                    break;
                }
                case game::TileKind::Pillar:
                    atlas.DrawCell(6, themeRow, px, py);
                    break;
                case game::TileKind::Door: {
                    bool verticalDoor = (tx == 0 || tx == room.width - 1);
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
                case game::TileKind::Water:
                    atlas.DrawCell(7 + hazardFrame, 10, px, py);
                    break;
                case game::TileKind::Lava:
                    atlas.DrawCell(7 + hazardFrame, 11, px, py);
                    break;
                case game::TileKind::Pot:
                    atlas.DrawCell(kPotCol, kBreakableAtlasRow, px, py);
                    break;
                case game::TileKind::Bones:
                    atlas.DrawCell(kBonesCol, kBreakableAtlasRow, px, py);
                    break;
            }
        }
    }

    if (world && world->Stairs().active && world->Stairs().roomIndex == room.index) {
        atlas.DrawCell(9, 10, originX + world->Stairs().tx * kTileSize, originY + world->Stairs().ty * kTileSize);
    }
    if (world) {
        const int wbob = ((world->TickCount() / 20) % 2 == 0) ? 0 : -1;
        for (const game::WeaponPedestal& wp : world->WeaponPedestals()) {
            if (wp.roomIndex != room.index || wp.taken) {
                continue;
            }
            int wpx = originX + wp.tx * kTileSize;
            int wpy = originY + wp.ty * kTileSize;
            atlas.DrawCell(14, 0, wpx, wpy);
            Rectangle dst = {static_cast<float>(wpx + 3), static_cast<float>(wpy - 3 + wbob), 10.0f, 10.0f};
            atlas.DrawCellScaled(WeaponIconCol(world->Data(), wp.weaponId), kWeaponAtlasRow, dst);
        }
    }
    const int64_t tick = world ? world->TickCount() : 0;
    const int bobOffset = ((tick / 20) % 2 == 0) ? 0 : -1;
    if (world) {
        // 스킬 받침대는 아틀라스에 스킬 아이콘이 없어 HUD 스킬 칸과 같은 S 표식을 받침대 위에 띄운다
        for (const game::SkillPedestal& sp : world->SkillPedestals()) {
            if (sp.roomIndex != room.index || sp.taken) {
                continue;
            }
            const int spx = originX + sp.tx * kTileSize;
            const int spy = originY + sp.ty * kTileSize;
            atlas.DrawCell(14, 0, spx, spy);
            DrawSkillIcon(atlas, world->Data(), sp.skillId,
                          {static_cast<float>(spx + 3), static_cast<float>(spy - 3 + bobOffset), 10.0f, 10.0f});
        }
        for (const game::UpgradePedestal& up : world->UpgradePedestals()) {
            if (up.roomIndex != room.index || up.taken) {
                continue;
            }
            const int upx = originX + up.tx * kTileSize;
            const int upy = originY + up.ty * kTileSize;
            atlas.DrawCell(14, 0, upx, upy);
            const game::UpgradeDef* udef = world->Data().FindUpgrade(up.upgradeId);
            Rectangle dst = {static_cast<float>(upx + 3), static_cast<float>(upy - 3 + bobOffset), 10.0f, 10.0f};
            atlas.DrawCellScaled(udef ? udef->atlasCol : 0, 8, dst);
        }
        // 해금 제단: 받침대 위에 해금할 것의 아이콘, 아래에 영혼 조각 값. 조각이 모자라면 값을 흐리게 쓴다
        for (const game::UnlockAltar& altar : world->UnlockAltars()) {
            if (altar.roomIndex != room.index) {
                continue;
            }
            const game::UnlockDef* def = world->Data().FindUnlock(altar.unlockId);
            if (!def) {
                continue;
            }
            const int ax = originX + altar.tx * kTileSize;
            const int ay = originY + altar.ty * kTileSize;
            atlas.DrawCell(14, 0, ax, ay);
            Rectangle dst = {static_cast<float>(ax + 3), static_cast<float>(ay - 3 + bobOffset), 10.0f, 10.0f};
            switch (def->kind) {
                case game::UnlockKind::Relic: {
                    const game::RelicDef* rdef = world->Data().FindRelic(def->id);
                    atlas.DrawCellScaled(rdef ? rdef->atlasCol : 0, 7, dst);
                    break;
                }
                case game::UnlockKind::Weapon:
                    atlas.DrawCellScaled(WeaponIconCol(world->Data(), def->id), kWeaponAtlasRow, dst);
                    break;
                case game::UnlockKind::Skill:
                    DrawSkillIcon(atlas, world->Data(), def->id, dst);
                    break;
            }
            const char* cost = TextFormat("%d", def->cost);
            const int tw = MeasureText(cost, 10);
            const int labelW = 8 + tw;
            const int lx = ax + kTileSize / 2 - labelW / 2;
            DrawRectangle(lx - 1, ay + kTileSize, labelW + 2, 9, Color{14, 15, 23, 200});
            atlas.DrawCell(kShardCol, kBreakableAtlasRow, lx - 4, ay + kTileSize - 3);
            DrawText(cost, lx + 8, ay + kTileSize, 10,
                     world->Meta().shards >= def->cost ? game::palette::kPurple : game::palette::kSlateHi);
        }
        // 저주 제단: 제단 위에 내놓는 유물(없으면 금화), 아래에 바칠 최대 체력. 쓰고 나면 제단만 어둡게 남는다
        if (const game::CurseAltar& curse = world->CurseAltarState(); curse.roomIndex == room.index) {
            const int cx = originX + curse.tx * kTileSize;
            const int cy = originY + curse.ty * kTileSize;
            atlas.DrawCell(kCurseAltarCol, kBreakableAtlasRow, cx, cy, false, curse.used ? Color{110, 100, 120, 255} : WHITE);
            if (!curse.used) {
                const std::string relic = world->CurseRelicOffer();
                const game::RelicDef* rdef = relic.empty() ? nullptr : world->Data().FindRelic(relic);
                if (rdef) {
                    atlas.DrawCellScaled(rdef->atlasCol, 7,
                                         {static_cast<float>(cx + 3), static_cast<float>(cy - 6 + bobOffset), 10.0f, 10.0f});
                } else if (world->CurseGoldOffer() > 0) {
                    atlas.DrawCell(kCoinCol, kShopAtlasRow, cx, cy - 7 + bobOffset);
                }
                const char* cost = TextFormat("-%d", world->Data().curse.hpCost);
                const int labelW = 9 + MeasureText(cost, 10);
                const int lx = cx + kTileSize / 2 - labelW / 2;
                DrawRectangle(lx - 1, cy + kTileSize, labelW + 2, 9, Color{14, 15, 23, 200});
                atlas.DrawCellScaled(0, 7, {static_cast<float>(lx), static_cast<float>(cy + kTileSize), 8.0f, 8.0f});
                DrawText(cost, lx + 9, cy + kTileSize, 10, game::palette::kRed);
            }
        }
    }
    for (const game::TileCoord& p : room.pedestals) {
        int px = originX + p.x * kTileSize;
        int py = originY + p.y * kTileSize;
        atlas.DrawCell(14, 0, px, py);
        const game::RelicPedestal* ped = world ? world->PedestalAt(room.index, p.x, p.y) : nullptr;
        if (ped && !ped->taken && !ped->relicId.empty()) {
            const game::RelicDef* rdef = world->Data().FindRelic(ped->relicId);
            int col = rdef ? rdef->atlasCol : 0;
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
            int hx = originX + framework::SnapToPixel(hp.x) - 4;
            int hy = originY + framework::SnapToPixel(hp.y) - 4 + bobOffset;
            DrawHeartIcon(atlas, hx, hy, true);
        }

        // 상점 진열대: 받침과 그 위에 뜬 물건, 아래에 가격. 팔린 진열대는 받침만 남긴다
        for (const game::ShopShelf& shelf : world->ShopShelves()) {
            if (shelf.roomIndex != room.index) {
                continue;
            }
            const int sx = originX + shelf.tx * kTileSize;
            const int sy = originY + shelf.ty * kTileSize;
            atlas.DrawCell(kShelfCol, kShopAtlasRow, sx, sy);
            if (shelf.sold) {
                continue;
            }
            // 유물은 받침대와 같이 10x10 으로 줄여 그리고, 상점 물건 칸은 축소하면 윤곽이 빠지므로 1배로 그린다
            if (shelf.itemId.empty()) {
                const game::RelicDef* rdef = world->Data().FindRelic(shelf.relicId);
                Rectangle dst = {static_cast<float>(sx + 3), static_cast<float>(sy - 6 + bobOffset), 10.0f, 10.0f};
                atlas.DrawCellScaled(rdef ? rdef->atlasCol : 0, 7, dst);
            } else {
                const game::ShopItemDef* item = world->Data().FindShopItem(shelf.itemId);
                atlas.DrawCell(item ? item->atlasCol : 5, kShopAtlasRow, sx, sy - 9 + bobOffset);
            }
            const char* price = TextFormat("%dG", shelf.price);
            const int tw = MeasureText(price, 10);
            const int tx = sx + kTileSize / 2 - tw / 2;
            DrawRectangle(tx - 1, sy + kTileSize, tw + 2, 9, Color{14, 15, 23, 200});
            DrawText(price, tx, sy + kTileSize, 10,
                     world->Gold() >= shelf.price ? game::palette::kGold : game::palette::kSlateHi);
        }

        for (size_t i = 0; i < world->GoldPickups().size(); ++i) {
            const game::GoldPickup& coin = world->GoldPickups()[i];
            if (coin.taken || coin.roomIndex != room.index) {
                continue;
            }
            const int frame = static_cast<int>(((tick + static_cast<int64_t>(i) * 5) / 12) % 2);
            const int cx = originX + framework::SnapToPixel(coin.x);
            const int cy = originY + framework::SnapToPixel(coin.y);
            atlas.DrawCell(kCoinCol + frame, kShopAtlasRow, cx - 8, cy - 8);
        }

        // 파란 하트는 바닥 하트와 같은 자리 맞춤으로, 강화 구슬은 동전처럼 가운데 맞춤으로 그린다
        for (const game::DropPickup& drop : world->DropPickups()) {
            if (drop.taken || drop.roomIndex != room.index) {
                continue;
            }
            const int dx = originX + framework::SnapToPixel(drop.x);
            const int dy = originY + framework::SnapToPixel(drop.y);
            if (drop.kind == game::DropKind::ShieldHeart) {
                atlas.DrawCell(kShieldHeartCol, kShopAtlasRow, dx - 4, dy - 4 + bobOffset);
            } else {
                atlas.DrawCell(DropAtlasCol(drop.kind), kShopAtlasRow, dx - 8, dy - 8 + bobOffset);
            }
        }
    }
}

// 회전 베기 중 몸이 도는 순서(남→동→북→서). 방향마다 kSpinFrameTicks 틱씩 보여 준다
constexpr std::array<game::Direction, 4> kSpinOrder = {game::Direction::South, game::Direction::East,
                                                       game::Direction::North, game::Direction::West};
constexpr int kSpinFrameTicks = 3;

bool IsSpinning(const game::Player& player) { return player.sweep.radial && player.sweep.ticks > 0; }

// 동쪽([0])·남쪽([1])으로 만든 방향 연출 스프라이트를 facing 에 맞춰 고른다. 서쪽은 동쪽을 좌우로, 북쪽은 남쪽을 상하로 뒤집는다
struct FacingSprite {
    int index = 0;
    bool flipX = false;
    bool flipY = false;
};

FacingSprite PickFacing(game::Direction facing) {
    switch (facing) {
        case game::Direction::East:
            return {0, false, false};
        case game::Direction::West:
            return {0, true, false};
        case game::Direction::South:
            return {1, false, false};
        case game::Direction::North:
            return {1, false, true};
    }
    return {};
}

// 화면 각도(라디안, y 아래로)를 가장 가까운 8 방향 연출 번호(0 = 동쪽, 시계 방향 45도씩)로 바꾼다
int Dir8(float angle) {
    const int k = static_cast<int>(std::lround(angle / 0.78539816f));
    return ((k % 8) + 8) % 8;
}

// 반지름(픽셀)에 가장 가까운 fx::kRing 원
const game::fx::Region& RingFor(float radiusPx) {
    constexpr int kCount = static_cast<int>(sizeof(game::fx::kRing) / sizeof(game::fx::kRing[0]));
    const int i = std::clamp(static_cast<int>(std::lround((radiusPx - 6.0f) / 2.0f)), 0, kCount - 1);
    return game::fx::kRing[i];
}

// 칼 색 변형 번호: 0 흰 칼, 1 풀피 청록 칼, 2 패링 카운터 금빛 칼
int BladeColorIndex(const game::Player& player) {
    if (player.parryCounterTicks > 0) {
        return 2;
    }
    return (player.hp >= player.maxHp && player.maxHp > 0) ? 1 : 0;
}

// 진행률(0~1)을 n 장짜리 연출의 프레임 번호로 바꾼다
int FrameOf(float progress, int n) {
    return std::clamp(static_cast<int>(progress * static_cast<float>(n)), 0, n - 1);
}

// combat 은 전투 데이터. 무기 연출 길이·차지 시간·회전 베기 반경으로 그래픽 진행도를 잰다
void DrawPlayerSprite(const game::SpriteAtlas& atlas, int px, int py, const game::Player& player, int walkTicks,
                      const game::CombatConfig& combat) {
    const float visualTotal = static_cast<float>(std::max(1, combat.attackVisualTicks));
    auto [dx, dy] = game::DirectionDelta(player.facing);

    const FacingSprite fs = PickFacing(player.facing);
    if (IsSpinning(player)) {
        // 칼끝이 남쪽에서 시작해 동·북·서로 한 바퀴 돈다. 판정 반경에 옅은 원을 함께 그린다
        const float total = static_cast<float>(std::max(1, player.sweep.totalTicks));
        const float progress = 1.0f - static_cast<float>(player.sweep.ticks) / total;
        atlas.DrawRegion(RingFor(player.sweep.radius), px, py, false, false,
                         Color{game::palette::kCyanMagic.r, game::palette::kCyanMagic.g, game::palette::kCyanMagic.b, 90});
        atlas.DrawRegion(game::fx::kSpin[FrameOf(progress, 8)], px, py);
    } else if (player.charge.active) {
        // 칼을 앞으로 겨눈 채 모은다. 반쯤 차면 청록 칼, 다 차면 금빛·흰 칼로 깜박이고 칼끝 빛이 커진다
        const float p = std::clamp(static_cast<float>(player.charge.ticks) / static_cast<float>(std::max(1, combat.chargeTicks)),
                                   0.0f, 1.0f);
        int color = p >= 0.5f ? 1 : 0;
        if (player.charge.ready) {
            color = (player.charge.ticks / 3) % 2 == 0 ? 2 : 0;
        }
        atlas.DrawRegion(game::fx::kChargeBlade[color][fs.index], px, py, fs.flipX, fs.flipY);
        Color glow = player.charge.ready ? game::palette::kGold : game::palette::kCyanMagic;
        glow.a = static_cast<unsigned char>(110 + 145 * p);
        atlas.DrawRegion(game::fx::kGlow[FrameOf(p, 3)], px + dx * 16, py + dy * 16, false, false, glow);
    } else if (player.attack.visualTicks > 0 && player.equippedWeaponId == "Spear") {
        // 창을 앞으로 찔렀다 거둔다. 찌른 거리는 픽셀 단위로 맞춘다
        const float progress = std::clamp(1.0f - static_cast<float>(player.attack.visualTicks) / visualTotal, 0.0f, 1.0f);
        const int shift = static_cast<int>(std::lround(std::sin(progress * 3.14159265f) * 24.0f));
        atlas.DrawRegion(game::fx::kSpear[fs.index], px + dx * shift, py + dy * shift, fs.flipX, fs.flipY);
    } else if (player.attack.visualTicks > 0 && player.equippedWeaponId == "Bow") {
        const float progress = std::clamp(1.0f - static_cast<float>(player.attack.visualTicks) / visualTotal, 0.0f, 1.0f);
        atlas.DrawRegion(game::fx::kBow[fs.index][progress < 0.4f ? 0 : 1], px, py, fs.flipX, fs.flipY);
    } else if (player.attack.visualTicks > 0) {
        // 휘두르기 3 장(내려 베기·다 벤 초승달·흩어짐). 버클러는 찌르기, 대검이나 긴 상자는 큰 초승달을 쓴다.
        // 스윙 번호가 홀수면 반대쪽에서 벤다(동서는 상하, 남북은 좌우로 뒤집는다)
        const float progress = std::clamp(1.0f - static_cast<float>(player.attack.visualTicks) / visualTotal, 0.0f, 1.0f);
        const int frame = FrameOf(progress, 3);
        const int color = BladeColorIndex(player);
        const float range = player.attack.range > 0.0f ? player.attack.range : player.attackRange;
        const bool stab = player.equippedWeaponId == "Buckler";
        const bool great = !stab && (player.equippedWeaponId == "Greatsword" || range >= 20.8f);
        const auto& set = stab ? game::fx::kStab : (great ? game::fx::kGreatSlash : game::fx::kSlash);
        const bool otherSide = !stab && player.attack.serial % 2 != 0;
        const bool flipX = fs.flipX != (otherSide && fs.index == 1);
        const bool flipY = fs.flipY != (otherSide && fs.index == 0);
        atlas.DrawRegion(set[color][fs.index][frame], px, py, flipX, flipY);
    }

    if (player.skillVisualTicks > 0) {
        float t = 1.0f - static_cast<float>(player.skillVisualTicks) / 10.0f;
        atlas.DrawRegion(RingFor(player.radius + 8.0f + t * 19.2f), px, py, false, false, game::palette::kGold);
    }
    if (player.parryCounterTicks > 0 && player.hp > 0) {
        atlas.DrawRegion(RingFor(player.radius + 2.56f), px, py, false, false,
                         Color{game::palette::kGold.r, game::palette::kGold.g, game::palette::kGold.b, 180});
    }
    if (player.guard.parryFlashTicks > 0) {
        float t = 1.0f - static_cast<float>(player.guard.parryFlashTicks) / static_cast<float>(game::kParryFlashTicks);
        atlas.DrawRegion(RingFor(player.radius + 4.0f + t * 8.8f), px, py, false, false, game::palette::kGold);
    }

    atlas.DrawCell(14, 1, px - 8, py - 8, false, Color{255, 255, 255, 110});

    Color tint = WHITE;
    bool rollTrail = false;  // 무적 구르기 중이면 몸 뒤에 잔상을 하나 남긴다
    // 맞은 직후 앞 절반은 흰 실루엣, 남은 절반은 붉게 물든다
    const bool hurtSilhouette = player.hurtFlashTicks > game::kHurtFlashTicks / 2;
    if (player.hurtFlashTicks > 0) {
        tint = hurtSilhouette ? game::palette::kWhite : game::palette::kRed;
    } else if (player.IsRollInvuln()) {
        tint = Color{game::palette::kCyanMagic.r, game::palette::kCyanMagic.g, game::palette::kCyanMagic.b, 175};
        rollTrail = true;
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
    game::Direction bodyFacing = player.facing;
    if (IsSpinning(player)) {
        const int elapsed = player.sweep.totalTicks - player.sweep.ticks;
        bodyFacing = kSpinOrder[static_cast<size_t>((elapsed / kSpinFrameTicks) % static_cast<int>(kSpinOrder.size()))];
    }
    switch (bodyFacing) {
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

    // 무기 그래픽은 위에서 한 번 그렸다. 여기서는 본체 포즈만 고른다(모든 무기가 공격 포즈를 쓴다)
    int frameOffset = 0;
    if (player.attack.visualTicks > 0 || player.charge.active || IsSpinning(player)) {
        frameOffset = 2;
    } else if (player.guard.parryTicks > 0 || player.guard.active) {
        frameOffset = 3;
    } else if (walkTicks > 0 && (walkTicks / 8) % 2 == 1) {
        frameOffset = 1;
    }

    if (rollTrail) {
        const int trailX = px - static_cast<int>(std::lround(player.roll.dirX * 5.0f));
        const int trailY = py - static_cast<int>(std::lround(player.roll.dirY * 5.0f));
        atlas.DrawCell(dirBase + frameOffset, 1, trailX - 8, trailY - 8, flipX,
                       Color{game::palette::kCyanMagic.r, game::palette::kCyanMagic.g, game::palette::kCyanMagic.b, 90});
    }
    if (hurtSilhouette) {
        atlas.BeginSilhouette();
    }
    atlas.DrawCell(dirBase + frameOffset, 1, px - 8, py - 8, flipX, tint);
    if (hurtSilhouette) {
        atlas.EndSilhouette();
    }

    if (player.guard.parryTicks > 0 || player.guard.active) {
        Color shieldCol = player.guard.parryTicks > 0
                              ? game::palette::kGold
                              : (player.guard.flashTicks > 0 ? game::palette::kWhite : game::palette::kCyanMagic);
        if (player.equippedWeaponId == "Buckler") {
            // 버클러는 막대 대신 둥근 방패를 앞에 든다. 테두리만 가드 상태 색이다
            atlas.DrawRegion(game::fx::kBucklerBody[fs.index], px, py, fs.flipX, fs.flipY);
            atlas.DrawRegion(game::fx::kBucklerRim[fs.index], px, py, fs.flipX, fs.flipY, shieldCol);
        } else {
            atlas.DrawRegion(game::fx::kShieldBar[fs.index], px, py, fs.flipX, fs.flipY, shieldCol);
        }
    }
}

// 플레이어 발밑의 가드 스태미나 눈금. 액터를 다 그린 뒤 얹어 앞에 선 적에 가리지 않게 한다
void DrawPlayerOverlay(int px, int py, const game::Player& player) {
    if (player.hp > 0 && (player.guard.active || player.guard.stamina < player.guard.maxStamina || player.guard.breakTicks > 0)) {
        const int totalW = player.guard.maxStamina * 4 - 1;
        const int startX = px - totalW / 2;
        const int pipY = py + 10;
        for (int i = 0; i < player.guard.maxStamina; ++i) {
            Color pipCol = game::palette::kSlateDark;
            if (player.guard.breakTicks > 0) {
                pipCol = (player.guard.breakTicks / 4) % 2 == 0 ? game::palette::kRed : game::palette::kCrimson;
            } else if (i < player.guard.stamina) {
                pipCol = game::palette::kCyanMagic;
            }
            DrawRectangle(startX + i * 4, pipY, 3, 2, pipCol);
        }
    }
}

// 적 예고·공격 연출 값(그림 전용, 판정과 무관)
constexpr float kTelegraphBackoffPx = 2.5f;
constexpr float kTelegraphSquash = 0.15f;
constexpr int kTelegraphJitterTicks = 8;
constexpr float kTelegraphRingShrinkPx = 9.6f;
constexpr float kStrikeLungePx = 4.0f;
constexpr int kStrikeArcTicks = 6;

// 몸 스프라이트 한 장에 입히는 연출 자세. dx·dy 는 화면 픽셀 오프셋이고 배율은 발밑(아래 끝)을 고정한 채 늘인다
struct SpritePose {
    float dx = 0.0f;
    float dy = 0.0f;
    float scaleX = 1.0f;
    float scaleY = 1.0f;
};

// 예고 진행률(0~1). 스크립트가 길이를 알리지 않았으면 다 찬 것으로 본다
float TelegraphProgress(const game::Enemy& enemy) {
    if (enemy.telegraphTotalTicks <= 0) {
        return 1.0f;
    }
    return std::clamp(static_cast<float>(enemy.telegraphTicks) / static_cast<float>(enemy.telegraphTotalTicks), 0.0f, 1.0f);
}

// 예고 중에는 진행률만큼 플레이어 반대쪽으로 물러나며 납작해지고 끝 몇 틱은 좌우로 떤다.
// MeleeAttack 직후에는 친 방향으로 튀어 나갔다가 attackFlashTicks 가 줄며 제자리로 돌아온다
SpritePose EnemyPose(const game::Enemy& enemy, const game::Player& player) {
    SpritePose pose;
    if (enemy.dead) {
        return pose;
    }
    if (enemy.telegraph != game::TelegraphKind::None) {
        const float t = TelegraphProgress(enemy);
        const float toX = player.x - enemy.x;
        const float toY = player.y - enemy.y;
        const float len = std::sqrt(toX * toX + toY * toY);
        if (len > 1.6e-3f) {
            pose.dx = -toX / len * kTelegraphBackoffPx * t;
            pose.dy = -toY / len * kTelegraphBackoffPx * t;
        }
        pose.scaleX = 1.0f + kTelegraphSquash * t;
        pose.scaleY = 1.0f - kTelegraphSquash * t;
        const int remaining = enemy.telegraphTotalTicks - enemy.telegraphTicks;
        if (enemy.telegraphTotalTicks > 0 && remaining <= kTelegraphJitterTicks) {
            pose.dx += (enemy.telegraphTicks % 2 == 0) ? 1.0f : -1.0f;
        }
    } else if (enemy.attackFlashTicks > 0) {
        const float k = static_cast<float>(enemy.attackFlashTicks) / static_cast<float>(game::kEnemyAttackFlashTicks);
        pose.dx = enemy.strike.dirX * kStrikeLungePx * k;
        pose.dy = enemy.strike.dirY * kStrikeLungePx * k;
    }
    return pose;
}

// size x size 픽셀 스프라이트가 (cx, cy) 를 중심으로 그려질 자리에 자세를 입힌 목적 사각형. 픽셀 격자에 맞춰 반올림한다
Rectangle PosedRect(int cx, int cy, float size, const SpritePose& pose) {
    const float w = std::round(size * pose.scaleX);
    const float h = std::round(size * pose.scaleY);
    const float left = std::round(static_cast<float>(cx) + pose.dx - w * 0.5f);
    const float top = std::round(static_cast<float>(cy) + pose.dy + size * 0.5f - h);
    return {left, top, w, h};
}

// 마지막 MeleeAttack 의 방향(8 방향으로 맞춤)으로 사거리 끝에 짧은 초승달을 그린다. 패링 불가 공격은 붉다
void DrawStrikeArc(const game::SpriteAtlas& atlas, const game::Enemy& enemy, int px, int py) {
    const int age = game::kEnemyAttackFlashTicks - enemy.attackFlashTicks;
    if (enemy.dead || enemy.attackFlashTicks <= 0 || age >= kStrikeArcTicks || enemy.strike.range <= 0.0f) {
        return;
    }
    const float fade = 1.0f - static_cast<float>(age) / static_cast<float>(kStrikeArcTicks);
    Color c = enemy.strike.unparryable ? game::palette::kRed : game::palette::kWhite;
    c.a = static_cast<unsigned char>(90.0f + 165.0f * fade);
    // fx::kStrikeArc 반지름은 24·30·36 픽셀이다
    const int size = std::clamp(static_cast<int>(std::lround((enemy.strike.range - 24.0f) / 6.0f)), 0, 2);
    atlas.DrawRegion(game::fx::kStrikeArc[Dir8(std::atan2(enemy.strike.dirY, enemy.strike.dirX))][size], px, py, false, false, c);
}

void DrawEnemySprite(const game::SpriteAtlas& atlas, const game::Enemy& enemy, const game::EnemyDef* def,
                     std::string_view state, const game::Player& player, int64_t tick, int originX, int originY) {
    int px = originX + framework::SnapToPixel(enemy.x);
    int py = originY + framework::SnapToPixel(enemy.y);
    const SpritePose pose = EnemyPose(enemy, player);
    // 피격 섬광은 몸 스프라이트만 흰 실루엣으로 칠한다(그림자·체력 막대 제외)
    const bool hurtSilhouette = enemy.hurtFlashTicks > 0 && !enemy.dead;
    auto drawBody = [&](auto&& draw) {
        if (hurtSilhouette) {
            atlas.BeginSilhouette();
        }
        draw();
        if (hurtSilhouette) {
            atlas.EndSilhouette();
        }
    };

    if (enemy.telegraph != game::TelegraphKind::None && !enemy.dead) {
        Color tCol = (enemy.telegraph == game::TelegraphKind::Unparryable) ? game::palette::kRed : game::palette::kGold;
        const float shrink = kTelegraphRingShrinkPx * (1.0f - TelegraphProgress(enemy));
        atlas.DrawRegion(RingFor(enemy.radius + 5.6f + shrink), px, py, false, false, tCol);
    }

    Color tint = WHITE;
    if (enemy.hurtFlashTicks > 0) {
        tint = game::palette::kWhite;
    } else if (enemy.attackFlashTicks > 0) {
        tint = game::palette::kRed;
    }

    float lookX = player.x - enemy.x;
    float lookY = player.y - enemy.y;
    if (enemy.dash.active && (std::abs(enemy.dash.vx) > 1.6e-2f || std::abs(enemy.dash.vy) > 1.6e-2f)) {
        lookX = enemy.dash.vx;
        lookY = enemy.dash.vy;
    } else if (std::abs(enemy.move.chaseVx) > 1.6e-2f || std::abs(enemy.move.chaseVy) > 1.6e-2f) {
        lookX = enemy.move.chaseVx;
        lookY = enemy.move.chaseVy;
    }
    const bool backView = lookY < -4.0f;
    const bool flipX = lookX < -1.6f;
    const bool moving = std::abs(enemy.move.chaseVx) > 1.6e-2f || std::abs(enemy.move.chaseVy) > 1.6e-2f || enemy.move.hasTarget;
    const bool stunned = enemy.stunTicks > 0 || state == "Stunned" || state == "Groggy" || state == "PillarGroggy";

    const game::EnemySpriteStyle style = def ? def->spriteStyle : game::EnemySpriteStyle::Generic;
    // 2·3층 보스는 전용 행(14)의 스타일 분기에서 그리고, 그 밖의 보스는 지하묘지 수호자 행(5)으로 그린다
    const bool deepBoss =
        style == game::EnemySpriteStyle::MireHydra || style == game::EnemySpriteStyle::AbyssalLord;
    if (enemy.isBoss && !deepBoss) {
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
        drawBody([&] { atlas.DrawBossScaled(col, 5, PosedRect(px, py - 2, 32.0f, pose), flipX, tint); });
    } else {
        if (deepBoss) {
            atlas.DrawCellScaled(14, 1, {static_cast<float>(px - 12), static_cast<float>(py + 4), 24.0f, 12.0f}, false,
                                 Color{255, 255, 255, 120});
        } else {
            atlas.DrawCell(14, 1, px - 8, py - 8, false, Color{255, 255, 255, 110});
        }

        int row = def ? def->spriteRow : 2;
        int col = 0;
        if (style == game::EnemySpriteStyle::Slime) {
            if (!def) row = 2;
            if (enemy.dead) {
                col = 7;
            } else if (stunned) {
                col = 6;
            } else {
                int base = backView ? 3 : 0;
                if (enemy.telegraph != game::TelegraphKind::None || state == "PrepareDash" || state == "Attack" ||
                    enemy.dash.active) {
                    col = base + 2;
                } else if ((moving || enemy.dash.active) && (tick / 10) % 2 == 1) {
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
        } else if (style == game::EnemySpriteStyle::BogToad || style == game::EnemySpriteStyle::SporeMage ||
                   style == game::EnemySpriteStyle::CinderImp || style == game::EnemySpriteStyle::AbyssalWarden) {
            int baseCol = (style == game::EnemySpriteStyle::SporeMage || style == game::EnemySpriteStyle::AbyssalWarden) ? 8 : 0;
            row = (style == game::EnemySpriteStyle::BogToad || style == game::EnemySpriteStyle::SporeMage) ? 12 : 13;
            if (enemy.dead) {
                // 사망 프레임은 앞대각 묶음(0..2) 바로 뒤 칸이다
                col = baseCol + 3;
            } else {
                int anim = (moving && (tick / 10) % 2 == 1) ? 1 : 0;
                if (enemy.telegraph != game::TelegraphKind::None || enemy.attackFlashTicks > 0) anim = 2;
                col = baseCol + (backView ? 4 : 0) + anim;
            }
        } else if (style == game::EnemySpriteStyle::MireHydra || style == game::EnemySpriteStyle::AbyssalLord) {
            int baseCol = (style == game::EnemySpriteStyle::AbyssalLord) ? 8 : 0;
            int frame = (enemy.phase >= 2 ? 2 : 0) + (((tick / 15) % 2 == 1) ? 1 : 0);
            drawBody([&] { atlas.DrawBossScaled(baseCol + frame * 2, 14, PosedRect(px, py, 32.0f, pose), flipX, tint); });
        } else {
            // 스프라이트가 정해지지 않은 적(개발·테스트용)은 상태 색을 입힌 대체 몸으로 그린다
            atlas.DrawRegion(game::fx::kBlob, px + static_cast<int>(std::lround(pose.dx)), py + static_cast<int>(std::lround(pose.dy)),
                             false, false, EnemyColor(enemy, state));
        }

        if (style != game::EnemySpriteStyle::Generic && style != game::EnemySpriteStyle::MireHydra && style != game::EnemySpriteStyle::AbyssalLord) {
            drawBody([&] { atlas.DrawCellScaled(col, row, PosedRect(px, py, 16.0f, pose), flipX, tint); });
        }
    }
}

// 적 몸 위에 얹는 표시(패링 불가 느낌표·베기 호·체력 막대). 액터를 다 그린 뒤 얹어 다른 액터에 가리지 않게 하고, 시체에는 그리지 않는다
void DrawEnemyOverlay(const game::SpriteAtlas& atlas, const game::Enemy& enemy, int originX, int originY) {
    if (enemy.dead) {
        return;
    }
    const int px = originX + framework::SnapToPixel(enemy.x);
    const int py = originY + framework::SnapToPixel(enemy.y);
    if (enemy.telegraph == game::TelegraphKind::Unparryable) {
        atlas.DrawRegion(game::fx::kExclaim, px, py - static_cast<int>(enemy.radius) - 11);
    }
    DrawStrikeArc(atlas, enemy, px, py);

    int barW = 14;
    int barH = 2;
    int barX = px - barW / 2;
    int barY = py - static_cast<int>(enemy.radius) - 5;
    DrawRectangle(barX, barY, barW, barH, game::palette::kCrimson);
    if (enemy.maxHp > 0 && enemy.hp > 0) {
        int fillW = (barW * enemy.hp) / enemy.maxHp;
        DrawRectangle(barX, barY, fillW, barH, game::palette::kSlimeBright);
    }
}

// y 정렬 패스에 넣는 산 액터 하나. 발밑(충돌 원 아래 끝)이 같으면 상인, 적, 플레이어 순으로 그리고 같은 종류는 번호 순이다
enum class ActorLayerKind : uint8_t { Npc, Enemy, Player };
struct ActorDrawItem {
    float footY = 0.0f;
    ActorLayerKind kind = ActorLayerKind::Player;
    size_t index = 0;
};

bool DrawsBefore(const ActorDrawItem& a, const ActorDrawItem& b) {
    if (a.footY != b.footY) {
        return a.footY < b.footY;
    }
    if (a.kind != b.kind) {
        return a.kind < b.kind;
    }
    return a.index < b.index;
}

// 연출 파티클. 남은 수명 비율로 알파와 크기를 줄인다
void DrawParticles(const game::SpriteAtlas& atlas, const game::World& world, int originX, int originY) {
    for (const game::Particle& p : world.Particles()) {
        if (p.life <= 0) {
            continue;
        }
        const float t = static_cast<float>(p.life) / static_cast<float>(std::max(1, p.maxLife));
        const int sx = originX + framework::SnapToPixel(p.x);
        const int sy = originY + framework::SnapToPixel(p.y);
        const auto alpha = static_cast<unsigned char>(std::clamp(t * 1.5f, 0.0f, 1.0f) * 255.0f);
        switch (p.kind) {
            case game::ParticleKind::Spark:
            case game::ParticleKind::GoldSpark: {
                // 움직이는 쪽(8 방향)으로 머리를 두고 뒤로 꼬리를 끈 줄. 수명 앞 절반은 길고 굵다
                Color c = p.kind == game::ParticleKind::GoldSpark ? game::palette::kGold : game::palette::kWhite;
                c.a = alpha;
                const int dir = (std::abs(p.vx) + std::abs(p.vy) > 1.6e-3f) ? Dir8(std::atan2(p.vy, p.vx)) : 0;
                atlas.DrawRegion(game::fx::kSpark[dir][t > 0.5f ? 0 : 1], sx, sy, false, false, c);
                break;
            }
            case game::ParticleKind::HitFlash: {
                // 타격 접점의 흰 별. 처음엔 크고 수명 동안 줄어든다
                atlas.DrawRegion(game::fx::kHitStar[FrameOf(1.0f - t, 3)], sx, sy, false, false, Color{255, 255, 255, alpha});
                break;
            }
            case game::ParticleKind::Dust: {
                const auto a = static_cast<unsigned char>(alpha * 0.6f);
                atlas.DrawRegion(game::fx::kDust[FrameOf(1.0f - t, 3)], sx, sy, false, false, Color{255, 255, 255, a});
                break;
            }
            case game::ParticleKind::Debris:
            case game::ParticleKind::Shard:
            case game::ParticleKind::BoneChip: {
                // 2x2 픽셀 조각
                Color c = p.kind == game::ParticleKind::Shard      ? game::palette::kAmber
                          : p.kind == game::ParticleKind::BoneChip ? game::palette::kBone
                                                                   : game::palette::kSlateLight;
                c.a = alpha;
                DrawRectangle(sx - 1, sy - 1, 2, 2, c);
                break;
            }
            case game::ParticleKind::ParryCross: {
                // 금색 십자 섬광. 패링 히트스톱으로 멈춘 동안 가장 크게 보이도록 태어날 때 크고 수명 동안 줄어든다
                atlas.DrawRegion(game::fx::kParryCross[FrameOf(1.0f - t, 3)], sx, sy, false, false, Color{255, 255, 255, alpha});
                break;
            }
        }
    }
}

void DrawProjectileSprite(const game::SpriteAtlas& atlas, const game::Projectile& proj, int originX, int originY) {
    const int dir = Dir8(std::atan2(proj.vy, proj.vx));
    const int x = originX + framework::SnapToPixel(proj.x);
    const int y = originY + framework::SnapToPixel(proj.y);
    if (proj.kind == game::ProjectileKind::SwordBeam) {
        // 8 방향으로 맞춘 초승달 검기. 강화 검기(패링 카운터·불꽃 파도)는 금빛이다
        atlas.DrawRegion(game::fx::kBeam[proj.empowered ? 1 : 0][dir], x, y);
        return;
    }
    // 8 방향으로 맞춘 화살. 패링으로 되받아친 화살은 금빛이다
    atlas.DrawRegion(game::fx::kArrow[proj.reflected ? 1 : 0][dir], x, y);
}

void DrawHud(const game::SpriteAtlas& atlas, const game::World& world, int width) {
    const game::Player& player = world.PlayerState();
    const game::DungeonFloor& floor = world.Floor();
    const game::DungeonRoom& currentRoom = world.CurrentRoom();

    DrawRectangle(0, 0, width, kHudHeight, game::palette::kVoid);
    DrawLine(0, kHudHeight - 1, width, kHudHeight - 1, game::palette::kSlateMid);

    // 1. 좌측: 하트 및 층/방 표시
    // 빨간 하트(최대 체력) 뒤에 파란 하트(방어막)를 이어 그린다. 하트 그림은 칸 안 2~11행이라
    // 한 줄이면 HUD 아래쪽(9~18), 두 줄이면 9px 간격(0~9, 9~18)으로 HUD 구분선 위에 맞춘다
    const int heartsPerRow = 5;
    const int heartCount = player.maxHp + player.shield;
    const bool twoRows = heartCount > heartsPerRow;
    for (int i = 0; i < heartCount; ++i) {
        int col = i % heartsPerRow;
        int row = i / heartsPerRow;
        int hx = 6 + col * 9;
        int hy = twoRows ? (-2 + row * 9) : 7;
        if (i < player.maxHp) {
            DrawHeartIcon(atlas, hx, hy, i < player.hp);
        } else {
            atlas.DrawCell(kShieldHeartCol, kShopAtlasRow, hx, hy);
        }
    }

    std::string_view typeLabel = game::RoomTypeName(currentRoom.type);
    DrawText(TextFormat("%dF %.*s", world.FloorNumber(), static_cast<int>(typeLabel.size()), typeLabel.data()), 56, 1,
             10, game::palette::kBone);
    // 해금 제단이 있는 동안(1층 시작 방을 떠나기 전)에는 골드 자리에 영혼 조각을 보인다
    if (!world.UnlockAltars().empty()) {
        atlas.DrawCell(kShardCol, kBreakableAtlasRow, 52, 6);
        DrawText(TextFormat("%d", world.Meta().shards), 66, 10, 10, game::palette::kPurple);
    } else {
        atlas.DrawCell(kCoinCol, kShopAtlasRow, 52, 6);
        DrawText(TextFormat("%d", world.Gold()), 66, 10, 10, game::palette::kGold);
    }
    // 강화 구슬 효과가 켜져 있으면 골드 오른쪽에 그 구슬을 동전과 같은 높이로 띄운다
    if (player.orb.active) {
        atlas.DrawCell(DropAtlasCol(player.orb.kind), kShopAtlasRow, 96, 6);
    }

    // 2. 중앙: 유물 슬롯 5칸
    const auto& relics = world.Relics();
    const int slotStartX = 114;
    for (size_t i = 0; i < game::kMaxRelicSlots; ++i) {
        int sx = slotStartX + static_cast<int>(i) * 15;
        DrawRectangle(sx, 3, 13, 14, game::palette::kAbyss);
        DrawRectangleLines(sx, 3, 13, 14, game::palette::kSlateLight);
        if (!relics[i].empty()) {
            const game::RelicDef* rdef = world.Data().FindRelic(relics[i]);
            int col = rdef ? rdef->atlasCol : 0;
            Rectangle dst = {static_cast<float>(sx + 2), static_cast<float>(5), 10.0f, 10.0f};
            atlas.DrawCellScaled(col, 7, dst);
        }
    }

    // 장착 스킬 쿨타임 표시
    const int skillX = 206;
    const int skillY = 3;
    const int skillW = 12;
    const int skillH = 14;
    DrawRectangle(skillX, skillY, skillW, skillH, game::palette::kAbyss);
    const bool skillReady = player.skillCooldownTicks == 0;
    if (!skillReady && player.skillMaxCooldownTicks > 0) {
        float ratio = 1.0f - static_cast<float>(player.skillCooldownTicks) / static_cast<float>(player.skillMaxCooldownTicks);
        int fillH = std::clamp(static_cast<int>(std::lround(ratio * static_cast<float>(skillH - 2))), 0, skillH - 2);
        DrawRectangle(skillX + 1, skillY + skillH - 1 - fillH, skillW - 2, fillH, Color{70, 120, 160, 255});
    } else if (skillReady) {
        DrawRectangle(skillX + 1, skillY + 1, skillW - 2, skillH - 2, Color{48, 92, 120, 255});
    }
    DrawRectangleLines(skillX, skillY, skillW, skillH, skillReady ? game::palette::kGold : game::palette::kSlateLight);
    // 장착 스킬 아이콘. 쿨타임 중에는 어둡게 그린다
    DrawSkillIcon(atlas, world.Data(), player.equippedSkillId, {static_cast<float>(skillX + 1), static_cast<float>(skillY + 2), 10.0f, 10.0f},
                  skillReady ? WHITE : Color{150, 150, 170, 255});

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
                case game::RoomType::Shop:
                    cellColor = Color{88, 196, 168, 255};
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
        } else if (r.visited) {
            // 남겨 둔 바닥 하트는 왼쪽, 골드는 오른쪽 점. 가운데 점은 현재 방 표시다
            const game::RoomLeftovers left = world.LeftoversInRoom(r.index);
            if (left.heart) {
                DrawPixel(rx + 1, ry + 1, game::palette::kSkin);
            }
            if (left.gold) {
                DrawPixel(rx + 3, ry + 1, game::palette::kGold);
            }
        }
    }
    EndScissorMode();
}


}  // namespace

framework::CrtSettings CrtLook() {
    framework::CrtSettings settings;
    settings.enabled = true;
    return settings;
}

void RenderWorld(const SpriteAtlas& atlas, const World& world, int width, int height, const RenderState& state) {
        ClearBackground(game::palette::kVoid);

        const game::Player& player = world.PlayerState();
        const game::DungeonFloor& floor = world.Floor();
        const game::RoomTransition& tr = world.Transition();

        // 하단 320x160 방 영역. 방 전환 중에는 나가는 방과 들어오는 방을 이동 방향으로 밀며 함께 그리고,
        // 진행도는 smoothstep 으로 보간한다. 그 외에는 카메라가 플레이어를 따라간다
        BeginScissorMode(0, kHudHeight, width, height - kHudHeight);
        if (tr.active) {
            float rawT = tr.durationTicks > 0
                             ? std::clamp(static_cast<float>(tr.tick) / static_cast<float>(tr.durationTicks), 0.0f, 1.0f)
                             : 1.0f;
            float t = rawT * rawT * (3.0f - 2.0f * rawT);
            auto [dx, dy] = game::DirectionDelta(tr.direction);
            const int roomW = game::kRoomWidth * kTileSize;
            const int roomH = game::kRoomHeight * kTileSize;
            const game::DungeonRoom& fromRoom = floor.rooms[static_cast<size_t>(tr.fromRoom)];
            const game::DungeonRoom& toRoom = floor.rooms[static_cast<size_t>(tr.toRoom)];
            auto [fromCamX, fromCamY] = ComputeCameraOffset(fromRoom, tr.fromX, tr.fromY);
            auto [toCamX, toCamY] = ComputeCameraOffset(toRoom, tr.toX, tr.toY);

            int fromOffX = static_cast<int>(std::lround(-static_cast<float>(dx) * t * static_cast<float>(roomW))) - fromCamX;
            int fromOffY =
                kHudHeight + static_cast<int>(std::lround(-static_cast<float>(dy) * t * static_cast<float>(roomH))) - fromCamY;
            int toOffX =
                static_cast<int>(std::lround(static_cast<float>(dx) * (1.0f - t) * static_cast<float>(roomW))) - toCamX;
            int toOffY = kHudHeight + static_cast<int>(
                                          std::lround(static_cast<float>(dy) * (1.0f - t) * static_cast<float>(roomH))) - toCamY;

            {
                LOOM_PROFILE_SCOPE("Room");
                DrawRoom(atlas, fromRoom, &world, fromOffX, fromOffY);
                DrawRoom(atlas, toRoom, &world, toOffX, toOffY);
            }

            float fromScreenX = tr.fromX - static_cast<float>(fromCamX);
            float fromScreenY = tr.fromY - static_cast<float>(fromCamY);
            float toScreenX = tr.toX - static_cast<float>(toCamX);
            float toScreenY = tr.toY - static_cast<float>(toCamY);
            float curScreenX = fromScreenX * (1.0f - t) + toScreenX * t;
            float curScreenY = fromScreenY * (1.0f - t) + toScreenY * t;
            int px = framework::SnapToPixel(curScreenX);
            int py = kHudHeight + framework::SnapToPixel(curScreenY);
            LOOM_PROFILE_SCOPE("Actors");
            DrawPlayerSprite(atlas, px, py, player, state.playerWalkTicks, world.Combat());
            DrawPlayerOverlay(px, py, player);
        } else {
            auto [camX, camY] = ComputeCameraOffset(world.CurrentRoom(), player.x, player.y);
            auto [shakeX, shakeY] = world.Shake().Offset();
            const int originX = -camX + static_cast<int>(std::lround(shakeX));
            const int originY = kHudHeight - camY + static_cast<int>(std::lround(shakeY));
            {
                LOOM_PROFILE_SCOPE("Room");
                DrawRoom(atlas, world.CurrentRoom(), &world, originX, originY);
            }
            {
                LOOM_PROFILE_SCOPE("Actors");
                const auto& enemies = world.Enemies();
                const auto& npcs = world.Npcs();
                auto drawEnemy = [&](size_t i) {
                    DrawEnemySprite(atlas, enemies[i], world.FindEnemyDef(enemies[i].defId), world.EnemyStateName(i),
                                    player, world.TickCount(), originX, originY);
                };
                // 시체는 바닥에 깔린 것으로 보고 산 액터보다 먼저 그린다
                for (size_t i = 0; i < enemies.Size(); ++i) {
                    if (enemies.IsLive(i) && enemies[i].dead) {
                        drawEnemy(i);
                    }
                }
                // 산 액터는 발밑이 화면 위인 것부터 그려 아래(앞)에 선 액터가 뒤를 가리게 한다
                static std::vector<ActorDrawItem> order;
                order.clear();
                order.push_back({player.y + player.radius, ActorLayerKind::Player, 0});
                for (size_t i = 0; i < npcs.Size(); ++i) {
                    if (npcs.IsLive(i)) {
                        order.push_back({npcs[i].y + npcs[i].radius, ActorLayerKind::Npc, i});
                    }
                }
                for (size_t i = 0; i < enemies.Size(); ++i) {
                    if (enemies.IsLive(i) && !enemies[i].dead) {
                        order.push_back({enemies[i].y + enemies[i].radius, ActorLayerKind::Enemy, i});
                    }
                }
                std::sort(order.begin(), order.end(), DrawsBefore);
                const int px = originX + framework::SnapToPixel(player.x);
                const int py = originY + framework::SnapToPixel(player.y);
                for (const ActorDrawItem& item : order) {
                    switch (item.kind) {
                        case ActorLayerKind::Player:
                            DrawPlayerSprite(atlas, px, py, player, state.playerWalkTicks, world.Combat());
                            break;
                        case ActorLayerKind::Npc:
                            DrawNpcSprite(atlas, npcs[item.index], player, world.TickCount(), originX, originY);
                            break;
                        case ActorLayerKind::Enemy:
                            drawEnemy(item.index);
                            break;
                    }
                }
                // 체력 막대·공격 표시는 어느 액터에도 가리지 않게 맨 위에 얹는다
                for (size_t i = 0; i < enemies.Size(); ++i) {
                    if (enemies.IsLive(i)) {
                        DrawEnemyOverlay(atlas, enemies[i], originX, originY);
                    }
                }
                DrawPlayerOverlay(px, py, player);

                for (const game::Projectile& proj : world.Projectiles()) {
                    DrawProjectileSprite(atlas, proj, originX, originY);
                }
            }
            {
                LOOM_PROFILE_SCOPE("Particles");
                DrawParticles(atlas, world, originX, originY);
            }
            if (kDebugHudBuild && state.debugHud && player.attack.visualTicks > 0) {
                game::AttackHitbox box = world.PlayerAttackHitbox();
                int rx = originX + framework::SnapToPixel(box.minX);
                int ry = originY + framework::SnapToPixel(box.minY);
                int rw = framework::SnapToPixel(box.maxX - box.minX);
                int rh = framework::SnapToPixel(box.maxY - box.minY);
                DrawRectangleLines(rx, ry, rw, rh, game::palette::kGold);
            }

            auto tileCenterX = [&](int tx) { return originX + tx * kTileSize + kTileSize / 2; };
            if (world.Dialogue().active) {
                // 대화 중에는 상호작용 안내를 띄우지 않는다
            } else if (const game::RelicPedestal* nearby = world.NearbyPedestal()) {
                const game::RelicDef* rdef = world.Data().FindRelic(nearby->relicId);
                std::string_view rname = rdef ? std::string_view(rdef->name) : std::string_view(nearby->relicId);
                Color rcol = rdef ? RelicColor(rdef->color) : game::palette::kGold;
                const char* prompt = TextFormat("A: %.*s", static_cast<int>(rname.size()), rname.data());
                DrawInteractPrompt(prompt, tileCenterX(nearby->tx), originY + nearby->ty * kTileSize - 12, width, rcol);
            } else if (const game::SkillPedestal* nearbySkill = world.NearbySkillPedestal()) {
                const game::SkillDef* sdef = world.Data().FindSkill(nearbySkill->skillId);
                std::string_view sname =
                    sdef ? std::string_view(sdef->name) : std::string_view(nearbySkill->skillId);
                const char* prompt = TextFormat("A: Skill %.*s", static_cast<int>(sname.size()), sname.data());
                DrawInteractPrompt(prompt, tileCenterX(nearbySkill->tx), originY + nearbySkill->ty * kTileSize - 12, width,
                                   game::palette::kCyanMagic);
            } else if (const game::WeaponPedestal* nearbyWeapon = world.NearbyWeaponPedestal()) {
                const game::WeaponDef* wdef = world.Data().FindWeapon(nearbyWeapon->weaponId);
                std::string_view wname =
                    wdef ? std::string_view(wdef->name) : std::string_view(nearbyWeapon->weaponId);
                const char* prompt = TextFormat("A: Weapon %.*s", static_cast<int>(wname.size()), wname.data());
                DrawInteractPrompt(prompt, tileCenterX(nearbyWeapon->tx), originY + nearbyWeapon->ty * kTileSize - 12, width,
                                   game::palette::kGold);
            } else if (const game::UpgradePedestal* nearbyUpgrade = world.NearbyUpgradePedestal()) {
                const game::UpgradeDef* udef = world.Data().FindUpgrade(nearbyUpgrade->upgradeId);
                const std::string label =
                    udef ? udef->name + " (" + game::DescribeUpgrade(*udef) + ")" : nearbyUpgrade->upgradeId;
                const char* prompt = TextFormat("A: %s", label.c_str());
                DrawInteractPrompt(prompt, tileCenterX(nearbyUpgrade->tx), originY + nearbyUpgrade->ty * kTileSize - 12,
                                   width, game::palette::kSlimeBright);
            } else if (const game::UnlockAltar* altar = world.NearbyUnlockAltar()) {
                const game::UnlockDef* def = world.Data().FindUnlock(altar->unlockId);
                std::string_view name = def ? world.Data().UnlockName(*def) : std::string_view(altar->unlockId);
                const char* prompt = TextFormat("A: Unlock %.*s (%d shards)", static_cast<int>(name.size()), name.data(),
                                                def ? def->cost : 0);
                DrawInteractPrompt(prompt, tileCenterX(altar->tx), originY + altar->ty * kTileSize - 12, width,
                                   game::palette::kPurple);
            } else if (world.NearCurseAltar()) {
                const game::CurseAltar& curse = world.CurseAltarState();
                const char* prompt = TextFormat("A: Blood altar (-%d max heart)", world.Data().curse.hpCost);
                DrawInteractPrompt(prompt, tileCenterX(curse.tx), originY + curse.ty * kTileSize - 14, width,
                                   game::palette::kRed);
            } else if (world.IsNearStairs()) {
                DrawInteractPrompt("A: Next Floor", tileCenterX(world.Stairs().tx), originY + world.Stairs().ty * kTileSize - 12,
                                   width, game::palette::kGold);
            } else if (const game::ShopShelf* shelf = world.NearbyShopShelf(); shelf && !world.Npcs().Empty()) {
                std::string label(world.ShopShelfName(*shelf));
                if (const game::ShopItemDef* item = world.Data().FindShopItem(shelf->itemId)) {
                    label += " (" + game::DescribeShopItem(*item) + ")";
                }
                const char* prompt = TextFormat("A: %s", label.c_str());
                DrawInteractPrompt(prompt, tileCenterX(shelf->tx), originY + shelf->ty * kTileSize - 18, width,
                                   game::palette::kGold);
            } else if (const game::Npc* npc = world.NearbyNpc()) {
                DrawInteractPrompt("A: Talk", originX + framework::SnapToPixel(npc->x), originY + framework::SnapToPixel(npc->y) - 26, width,
                                   game::palette::kGold);
            }
        }
        EndScissorMode();

        // HUD 와 그 위 오버레이(대화창·보스 체력바·결과·일시정지·디버그)는 함수 끝까지 Hud 구역이다
        LOOM_PROFILE_SCOPE("Hud");
        // 상단 320x20 HUD
        DrawHud(atlas, world, width);

        if (world.Dialogue().active) {
            DrawDialogue(atlas, world.Dialogue(), width, height, world.TickCount());
        }

        if (state.muted) {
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
                DrawText(BossTitle(enemy.defId).c_str(), barX, kHudHeight + 2, 10, Color{230, 210, 240, 255});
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
            const char* title = !victory                                  ? "YOU DIED"
                                : world.FloorNumber() >= game::kMaxFloors ? "DUNGEON CLEARED!"
                                                                          : TextFormat("FLOOR %d CLEARED!", world.FloorNumber());
            const int boxW = 236;
            const int boxH = 100;
            const int boxX = (width - boxW) / 2;
            const int boxY = kHudHeight + (height - kHudHeight - boxH) / 2;
            DrawRectangle(boxX, boxY, boxW, boxH, Color{12, 12, 18, 235});
            DrawRectangleLines(boxX, boxY, boxW, boxH, victory ? GOLD : Color{210, 64, 72, 255});
            auto drawCentered = [&](const char* text, int y, Color color) {
                DrawText(text, boxX + (boxW - MeasureText(text, 10)) / 2, y, 10, color);
            };
            drawCentered(title, boxY + 7, victory ? GOLD : Color{240, 96, 104, 255});
            // 통계 줄: 도달 층, 처치 수, 패링 성공 수, 플레이 시간(Playing 상태로 돈 틱)
            const game::RunStats& stats = world.Stats();
            const int seconds = stats.ticks / framework::kTickRate;
            drawCentered(TextFormat("FLOOR %d  KILLS %d  PARRIES %d  %d:%02d", world.FloorNumber(), stats.kills, stats.parries,
                                    seconds / 60, seconds % 60),
                         boxY + 21, game::palette::kBone);
            // 유물 줄: 가진 유물 아이콘을 슬롯 순서대로 가운데 맞춰 늘어놓는다
            std::vector<const game::RelicDef*> owned;
            for (const std::string& id : world.Relics()) {
                if (const game::RelicDef* def = id.empty() ? nullptr : world.Data().FindRelic(id)) {
                    owned.push_back(def);
                }
            }
            if (owned.empty()) {
                drawCentered("NO RELICS", boxY + 37, game::palette::kSlateHi);
            } else {
                constexpr int kIcon = 16;
                constexpr int kGap = 2;
                const int rowW = static_cast<int>(owned.size()) * (kIcon + kGap) - kGap;
                int ix = boxX + (boxW - rowW) / 2;
                for (const game::RelicDef* def : owned) {
                    atlas.DrawCellScaled(def->atlasCol, 7,
                                         {static_cast<float>(ix), static_cast<float>(boxY + 33), static_cast<float>(kIcon),
                                          static_cast<float>(kIcon)});
                    ix += kIcon + kGap;
                }
            }
            // 이번 런에 번 영혼 조각과 쌓인 조각. 런이 끝나는 순간 이미 Meta().shards 에 더해져 있다
            const char* shards = TextFormat("+%d  (%d)", world.RunShards(), world.Meta().shards);
            const int shardsW = 10 + MeasureText(shards, 10);
            const int shardsX = boxX + (boxW - shardsW) / 2;
            atlas.DrawCell(kShardCol, kBreakableAtlasRow, shardsX - 4, boxY + 50);
            DrawText(shards, shardsX + 10, boxY + 54, 10, game::palette::kPurple);
            // 고르기: 같은 시드 재도전 / 새 시드. 재시작 대기 중에는 흐리게 그린다
            const bool ready = world.CanRestartByAction();
            const char* retry = TextFormat("RETRY SEED #%llu", static_cast<unsigned long long>(world.Seed()));
            const char* fresh = "NEW RUN";
            const int retryW = MeasureText(retry, 10);
            const int freshW = MeasureText(fresh, 10);
            const int optGap = 24;
            const int optX = boxX + (boxW - (retryW + optGap + freshW)) / 2;
            const int optY = boxY + 72;
            const bool retrySel = world.EndChoice() == game::RunEndChoice::RetrySeed;
            const Color selCol = ready ? game::palette::kGold : game::palette::kSlateHi;
            const Color offCol = game::palette::kSlateHi;
            DrawText(retry, optX, optY, 10, retrySel ? selCol : offCol);
            DrawText(fresh, optX + retryW + optGap, optY, 10, retrySel ? offCol : selCol);
            const int cursorX = retrySel ? optX - 8 : optX + retryW + optGap - 8;
            DrawText(">", cursorX, optY, 10, selCol);
            drawCentered(state.touchControls ? "STICK: CHOOSE  A: START" : "ARROWS: CHOOSE  A: START  R: NEW RUN", boxY + 86,
                         Color{120, 120, 140, 255});
        }

        if (state.paused) {
            DrawPauseMenu(state, width, height);
        }

        // 오류·로그 오버레이 (있을 때만 표시)
        if (!state.loadError.empty()) {
            framework::DrawErrorStrip(state.loadError, width, height, Color{120, 20, 20, 220}, WHITE);
        }

        if (kDebugHudBuild && state.debugHud) {
            // 방 그리기와 같은 카메라 오프셋을 빼야 대형 방에서 라벨이 액터 위에 붙는다
            auto [dbgCamX, dbgCamY] = ComputeCameraOffset(world.CurrentRoom(), player.x, player.y);
            std::string_view pst = world.PlayerStateName();
            if (!pst.empty() && pst != "-") {
                int px = framework::ToScreen(player.x, dbgCamX);
                int py = kHudHeight + framework::ToScreen(player.y, dbgCamY) - static_cast<int>(player.radius) - 16;
                std::string pLabel(pst);
                int ptw = MeasureText(pLabel.c_str(), 10);
                int ptx = std::clamp(px - ptw / 2, 2, width - ptw - 2);
                int pty = std::max(kHudHeight + 1, py);
                DrawRectangle(ptx - 1, pty - 1, ptw + 2, 10, Color{10, 12, 18, 200});
                DrawText(pLabel.c_str(), ptx, pty, 10, SKYBLUE);
            }
            const loom::Scheduler* sched = world.ScriptScheduler();
            if (sched) {
                for (size_t i = 0; i < world.Enemies().Size(); ++i) {
                    const game::Enemy& e = world.Enemies()[i];
                    if (!world.Enemies().IsLive(i) || e.dead) {
                        continue;
                    }
                    std::string_view st = world.EnemyStateName(i);
                    std::string label(st);
                    for (const loom::TrackSnapshot& snap : sched->InspectTracks(e.instance)) {
                        const std::string wait = loom::DescribeTrackWait(snap);
                        if (!wait.empty()) {
                            label += " (" + wait + ")";
                            break;
                        }
                    }
                    int ex = framework::ToScreen(e.x, dbgCamX);
                    int ey = kHudHeight + framework::ToScreen(e.y, dbgCamY) - static_cast<int>(e.radius) - 16;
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

            if (!state.traceLogs.empty()) {
                int baseBottom = state.loadError.empty() ? height : (height - 12);
                int boxH = static_cast<int>(state.traceLogs.size()) * 10 + 4;
                int boxY = baseBottom - boxH;
                DrawRectangle(0, boxY, width, boxH, Color{10, 12, 18, 185});
                for (size_t i = 0; i < state.traceLogs.size(); ++i) {
                    DrawText(state.traceLogs[i].c_str(), 4, boxY + 2 + static_cast<int>(i) * 10, 10, RAYWHITE);
                }
            }
        } else if (!world.RuntimeErrors().empty()) {
            framework::DrawErrorStrip(loom::FormatDiagnostic(world.RuntimeErrors().back()), width, height, Color{120, 20, 20, 220},
                                      WHITE);
        } else if (!world.Logs().empty() && !world.Dialogue().active) {
            // 대화창이 화면 아래를 차지하는 동안에는 마지막 로그 줄을 숨긴다
            DrawRectangle(0, height - 12, width, 12, Color{16, 16, 22, 180});
            DrawText(world.Logs().back().c_str(), 4, height - 11, 10, LIGHTGRAY);
        }
}

}  // namespace game
