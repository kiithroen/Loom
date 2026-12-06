#include "Renderer.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <string>
#include <string_view>

#include "Loom/RuntimeTools.h"

namespace game {

// 20x10 타일 뷰포트가 focus 를 가운데에 두도록 카메라 좌상단(px)을 구하고 방 경계 안으로 클램프한다.
// 방이 뷰포트보다 작으면 0 에 고정된다
std::pair<int, int> ComputeCameraOffset(const game::DungeonRoom& room, float focusX, float focusY) {
    const int viewW = game::kRoomWidth * kTileSize;
    const int viewH = game::kRoomHeight * kTileSize;
    const int roomPxW = room.width * kTileSize;
    const int roomPxH = room.height * kTileSize;
    int maxX = std::max(0, roomPxW - viewW);
    int maxY = std::max(0, roomPxH - viewH);
    int camX = std::clamp(static_cast<int>(std::lround(focusX * kTileSize)) - viewW / 2, 0, maxX);
    int camY = std::clamp(static_cast<int>(std::lround(focusY * kTileSize)) - viewH / 2, 0, maxY);
    return {camX, camY};
}

namespace {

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

// 아틀라스에 스킬 아이콘이 없어 HUD 스킬 칸과 같은 S 표식을 (x, y) 의 10x10 칸에 그린다
void DrawSkillMark(int x, int y) {
    DrawRectangle(x, y, 10, 10, game::palette::kAbyss);
    DrawRectangleLines(x, y, 10, 10, game::palette::kGold);
    DrawText("S", x + 3, y + 1, 10, game::palette::kGold);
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

// 보이는 글자 수(UTF-8 코드포인트)까지만 남긴 앞부분
std::string_view TruncateCodepoints(std::string_view text, int count) {
    size_t i = 0;
    int seen = 0;
    while (i < text.size()) {
        if ((static_cast<unsigned char>(text[i]) & 0xC0) != 0x80) {
            if (seen == count) {
                break;
            }
            seen++;
        }
        i++;
    }
    return text.substr(0, i);
}

int CountCodepoints(std::string_view text) {
    int count = 0;
    for (unsigned char c : text) {
        if ((c & 0xC0) != 0x80) {
            count++;
        }
    }
    return count;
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
void DrawDialogue(const game::DialogueState& dialogue, int width, int height, int64_t tick) {
    constexpr int kFont = 10;
    constexpr int kLineH = 11;
    constexpr int kMaxLines = 3;
    const Color back = Color{14, 15, 23, 238};
    const int boxX = 6;
    const int boxW = width - 12;
    const int boxH = 12 + kLineH * kMaxLines - 4;
    const int boxY = height - boxH - 4;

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
            std::string shown(TruncateCodepoints(lines[i], remaining));
            remaining -= CountCodepoints(lines[i]) + 1;  // 줄을 나눈 자리의 빈칸 한 글자
            DrawText(shown.c_str(), boxX + 7, boxY + 6 + static_cast<int>(i) * kLineH, kFont, game::palette::kBone);
        }
        const bool waiting = !dialogue.choosing && dialogue.revealed >= dialogue.textLength && !dialogue.answered;
        if (waiting && (tick / 20) % 2 == 0) {
            const float ax = static_cast<float>(boxX + boxW - 10);
            const float ay = static_cast<float>(boxY + boxH - 8);
            DrawTriangle({ax, ay}, {ax + 3.0f, ay + 4.0f}, {ax + 6.0f, ay}, game::palette::kGold);
        }
    }

    if (dialogue.choosing) {
        int visible = 0;
        int widest = 0;
        for (const std::string& option : dialogue.options) {
            if (!option.empty()) {
                visible++;
                widest = std::max(widest, MeasureText(option.c_str(), kFont));
            }
        }
        const int chW = widest + 20;
        const int chH = visible * kLineH + 7;
        const int chX = width - 6 - chW;
        const int chY = (dialogue.text.empty() ? height - 4 : boxY - 4) - chH;
        DrawRectangle(chX, chY, chW, chH, back);
        DrawRectangleLines(chX, chY, chW, chH, game::palette::kSlateHi);
        int row = 0;
        for (size_t i = 0; i < dialogue.options.size(); ++i) {
            if (dialogue.options[i].empty()) {
                continue;
            }
            const bool selected = static_cast<int>(i) == dialogue.cursor;
            const int ty = chY + 4 + row * kLineH;
            if (selected) {
                DrawText(">", chX + 5, ty, kFont, game::palette::kGold);
            }
            DrawText(dialogue.options[i].c_str(), chX + 14, ty, kFont,
                     selected ? game::palette::kWhite : game::palette::kSlateHi);
            row++;
        }
    }
}

void DrawNpcSprite(const game::SpriteAtlas& atlas, const game::Npc& npc, const game::Player& player, int64_t tick,
                   int originX, int originY) {
    const int px = originX + static_cast<int>(std::lround(npc.x * kTileSize));
    const int py = originY + static_cast<int>(std::lround(npc.y * kTileSize));
    atlas.DrawCell(14, 1, px - 8, py - 8, false, Color{255, 255, 255, 110});
    const int frame = static_cast<int>((tick / 30) % 2);
    atlas.DrawCell(kMerchantCol + frame, kShopAtlasRow, px - 8, py - 12, player.x < npc.x - 0.1f);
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
            DrawSkillMark(spx + 3, spy - 4 + bobOffset);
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
                    DrawSkillMark(ax + 3, ay - 4 + bobOffset);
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
            int hx = originX + static_cast<int>(std::lround(hp.x * kTileSize)) - 4;
            int hy = originY + static_cast<int>(std::lround(hp.y * kTileSize)) - 4 + bobOffset;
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
            const int cx = originX + static_cast<int>(std::lround(coin.x * kTileSize));
            const int cy = originY + static_cast<int>(std::lround(coin.y * kTileSize));
            atlas.DrawCell(kCoinCol + frame, kShopAtlasRow, cx - 8, cy - 8);
        }

        // 파란 하트는 바닥 하트와 같은 자리 맞춤으로, 강화 구슬은 동전처럼 가운데 맞춤으로 그린다
        for (const game::DropPickup& drop : world->DropPickups()) {
            if (drop.taken || drop.roomIndex != room.index) {
                continue;
            }
            const int dx = originX + static_cast<int>(std::lround(drop.x * kTileSize));
            const int dy = originY + static_cast<int>(std::lround(drop.y * kTileSize));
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

// 칼날 궤적 면. a0 에서 a1 까지 innerR~outerR 띠를 조각내 그리고, 앞쪽(a1) 조각일수록 진하게 칠한다
void DrawBladeTrail(float px, float py, float a0, float a1, float innerR, float outerR, Color color, int baseAlpha,
                    int alphaRange) {
    constexpr int kTrailSegs = 8;
    for (int i = 0; i < kTrailSegs; ++i) {
        const float u0 = static_cast<float>(i) / static_cast<float>(kTrailSegs);
        const float u1 = static_cast<float>(i + 1) / static_cast<float>(kTrailSegs);
        const float s0 = a0 + (a1 - a0) * u0;
        const float s1 = a0 + (a1 - a0) * u1;
        const Vector2 o0 = {px + std::cos(s0) * outerR, py + std::sin(s0) * outerR};
        const Vector2 o1 = {px + std::cos(s1) * outerR, py + std::sin(s1) * outerR};
        const Vector2 i0 = {px + std::cos(s0) * innerR, py + std::sin(s0) * innerR};
        const Vector2 i1 = {px + std::cos(s1) * innerR, py + std::sin(s1) * innerR};
        Color fill = color;
        fill.a = static_cast<unsigned char>(std::clamp(baseAlpha + static_cast<int>(alphaRange * u1), 0, 255));
        // raylib DrawTriangle 은 반시계 꼭짓점만 그리므로 각도 진행 방향에 맞춰 순서를 바꾼다
        if (a1 >= a0) {
            DrawTriangle(i0, o1, o0, fill);
            DrawTriangle(i0, i1, o1, fill);
        } else {
            DrawTriangle(i0, o0, o1, fill);
            DrawTriangle(i0, o1, i1, fill);
        }
    }
}

void DrawBlade(float px, float py, float angle, float length, Color bladeColor, float width = 3.0f) {
    const float c = std::cos(angle);
    const float s = std::sin(angle);
    const Vector2 hilt = {px + c * 5.0f, py + s * 5.0f};
    const Vector2 guard = {px + c * 9.0f, py + s * 9.0f};
    const Vector2 tip = {px + c * length, py + s * length};
    DrawLineEx(hilt, guard, 3.0f, game::palette::kWood);
    DrawLineEx(guard, tip, width, bladeColor);
    DrawLineV(guard, tip, game::palette::kWhite);
}

// combat 은 전투 데이터. 무기 연출 길이·차지 시간·회전 베기 반경으로 그래픽 진행도를 잰다
void DrawPlayerSprite(const game::SpriteAtlas& atlas, int px, int py, const game::Player& player, int walkTicks,
                      const game::CombatConfig& combat) {
    const float visualTotal = static_cast<float>(std::max(1, combat.attackVisualTicks));
    auto [dx, dy] = game::DirectionDelta(player.facing);
    const float baseAngle = std::atan2(static_cast<float>(dy), static_cast<float>(dx));
    const float fpx = static_cast<float>(px);
    const float fpy = static_cast<float>(py);

    if (IsSpinning(player)) {
        // 남쪽에서 시작해 화면 기준 시계 방향(남→동→북→서)으로 한 바퀴 돈다
        const float total = static_cast<float>(std::max(1, player.sweep.totalTicks));
        const float progress = 1.0f - static_cast<float>(player.sweep.ticks) / total;
        const float angle = 1.5707963f - 6.2831853f * progress;
        const float outerR = player.sweep.radius * kTileSize;
        const float innerR = std::max(5.0f, player.radius * kTileSize + 2.0f);
        const float span = std::min(3.1415926f, 6.2831853f * progress);
        Color ring = game::palette::kCyanMagic;
        ring.a = 70;
        DrawCircleLines(px, py, outerR, ring);
        DrawBladeTrail(fpx, fpy, angle + span, angle, innerR, outerR, game::palette::kCyanMagic, 20, 120);
        DrawBladeTrail(fpx, fpy, angle + span * 0.45f, angle, outerR * 0.7f, outerR, game::palette::kWhite, 40, 150);
        DrawBlade(fpx, fpy, angle, outerR + 1.0f, game::palette::kWhite);
    } else if (player.charge.active) {
        // 칼을 앞으로 겨눈 채 모은다. 다 차면 금색·흰색으로 깜박인다
        const float p = std::clamp(static_cast<float>(player.charge.ticks) / static_cast<float>(std::max(1, combat.chargeTicks)),
                                   0.0f, 1.0f);
        Color bladeColor = game::palette::kWhite;
        if (player.charge.ready) {
            bladeColor = (player.charge.ticks / 3) % 2 == 0 ? game::palette::kGold : game::palette::kWhite;
        } else {
            const Color a = game::palette::kWhite;
            const Color b = game::palette::kCyanMagic;
            bladeColor = Color{static_cast<unsigned char>(a.r + (b.r - a.r) * p), static_cast<unsigned char>(a.g + (b.g - a.g) * p),
                               static_cast<unsigned char>(a.b + (b.b - a.b) * p), 255};
        }
        const float length = player.attackRange * kTileSize * 0.75f;
        DrawBlade(fpx, fpy, baseAngle, length, bladeColor);
        Color glow = player.charge.ready ? game::palette::kGold : game::palette::kCyanMagic;
        glow.a = static_cast<unsigned char>(60 + 120 * p);
        DrawCircle(static_cast<int>(fpx + std::cos(baseAngle) * length), static_cast<int>(fpy + std::sin(baseAngle) * length),
                   1.0f + p * 2.0f, glow);
    } else if (player.attack.visualTicks > 0 && player.equippedWeaponId == "Spear") {
        const float progress =
            1.0f - static_cast<float>(player.attack.visualTicks) / visualTotal;
        const float thrust = std::sin(progress * 3.14159265f);
        const float fdx = static_cast<float>(dx);
        const float fdy = static_cast<float>(dy);
        Vector2 base = {static_cast<float>(px) + fdx * 4.0f, static_cast<float>(py) + fdy * 4.0f};
        Vector2 tip = {static_cast<float>(px) + fdx * (10.0f + thrust * 24.0f),
                       static_cast<float>(py) + fdy * (10.0f + thrust * 24.0f)};
        DrawLineEx(base, tip, 2.5f, game::palette::kWood);
        Vector2 headStart = {tip.x - fdx * 6.0f, tip.y - fdy * 6.0f};
        DrawLineEx(headStart, tip, 3.5f, game::palette::kWhite);
    } else if (player.attack.visualTicks > 0 && player.equippedWeaponId == "Bow") {
        const float fdx = static_cast<float>(dx);
        const float fdy = static_cast<float>(dy);
        Vector2 bowCenter = {static_cast<float>(px) + fdx * 9.0f, static_cast<float>(py) + fdy * 9.0f};
        DrawCircleLines(static_cast<int>(bowCenter.x), static_cast<int>(bowCenter.y), 5.0f, game::palette::kGold);
    } else if (player.attack.visualTicks > 0) {
        const float progress =
            1.0f - static_cast<float>(player.attack.visualTicks) / visualTotal;
        const float eased = 1.0f - (1.0f - progress) * (1.0f - progress);
        const float swingSign = (player.attack.serial % 2 == 0) ? 1.0f : -1.0f;
        const float startAngle = baseAngle - swingSign * 1.25f;
        const float endAngle = baseAngle + swingSign * 1.25f;
        const float curAngle = startAngle + (endAngle - startAngle) * eased;

        Color bladeColor = player.parryCounterTicks > 0
                               ? game::palette::kGold
                               : ((player.hp >= player.maxHp && player.maxHp > 0) ? game::palette::kCyanMagic
                                                                                  : game::palette::kWhite);

        // 두 겹 초승달: 바깥 넓은 면(칼 색) 위에 칼끝 쪽 좁고 밝은 면(흰색)을 덧그린다
        const float trailSpan = 0.85f * std::min(1.0f, progress * 2.0f);
        const float outerR = (player.attack.range > 0.0f ? player.attack.range : player.attackRange) * kTileSize;
        const float innerR = std::max(5.0f, player.radius * kTileSize + 2.0f);
        DrawBladeTrail(fpx, fpy, curAngle - swingSign * trailSpan, curAngle, innerR, outerR, bladeColor, 40, 130);
        DrawBladeTrail(fpx, fpy, curAngle - swingSign * trailSpan * 0.55f, curAngle, outerR * 0.72f, outerR + 1.0f,
                       game::palette::kWhite, 30, 160);
        // 대검은 날을 두껍게 그린다
        DrawBlade(fpx, fpy, curAngle, outerR + 1.0f, bladeColor, player.equippedWeaponId == "Greatsword" ? 5.0f : 3.0f);
    }

    if (player.skillVisualTicks > 0) {
        float t = 1.0f - static_cast<float>(player.skillVisualTicks) / 10.0f;
        DrawCircleLines(px, py, (player.radius + 0.5f + t * 1.2f) * kTileSize, game::palette::kGold);
    }
    if (player.parryCounterTicks > 0 && player.hp > 0) {
        DrawCircleLines(px, py, (player.radius + 0.16f) * kTileSize, Color{game::palette::kGold.r, game::palette::kGold.g, game::palette::kGold.b, 180});
    }
    if (player.guard.parryFlashTicks > 0) {
        float t = 1.0f - static_cast<float>(player.guard.parryFlashTicks) / static_cast<float>(game::kParryFlashTicks);
        DrawCircleLines(px, py, (player.radius + 0.25f + t * 0.55f) * kTileSize, game::palette::kGold);
    }

    atlas.DrawCell(14, 1, px - 8, py - 8, false, Color{255, 255, 255, 110});

    Color tint = WHITE;
    // 맞은 직후 앞 절반은 흰 실루엣, 남은 절반은 붉게 물든다
    const bool hurtSilhouette = player.hurtFlashTicks > game::kHurtFlashTicks / 2;
    if (player.hurtFlashTicks > 0) {
        tint = hurtSilhouette ? game::palette::kWhite : game::palette::kRed;
    } else if (player.IsRollInvuln()) {
        tint = Color{game::palette::kCyanMagic.r, game::palette::kCyanMagic.g, game::palette::kCyanMagic.b, 175};
        int trailX = px - static_cast<int>(std::lround(player.roll.dirX * 5.0f));
        int trailY = py - static_cast<int>(std::lround(player.roll.dirY * 5.0f));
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
        int r = static_cast<int>(player.radius * kTileSize);
        int sx = px + dx * (r + 2);
        int sy = py + dy * (r + 2);
        if (player.equippedWeaponId == "Buckler") {
            // 버클러는 막대 대신 둥근 방패를 앞에 든다
            DrawCircle(sx + dx, sy + dy, 4.0f, game::palette::kBlueDark);
            DrawCircleLines(sx + dx, sy + dy, 4.0f, shieldCol);
        } else if (dx != 0) {
            DrawRectangle(sx - 1, sy - 5, 2, 10, shieldCol);
        } else {
            DrawRectangle(sx - 5, sy - 1, 10, 2, shieldCol);
        }
    }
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
constexpr float kTelegraphRingShrinkTiles = 0.6f;
constexpr float kStrikeLungePx = 4.0f;
constexpr int kStrikeArcTicks = 6;
constexpr float kStrikeArcHalfDeg = 55.0f;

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
        if (len > 1e-4f) {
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

// 마지막 MeleeAttack 의 방향으로 사거리 끝에 짧은 초승달을 그린다. 패링 불가 공격은 붉다
void DrawStrikeArc(const game::Enemy& enemy, int px, int py) {
    const int age = game::kEnemyAttackFlashTicks - enemy.attackFlashTicks;
    if (enemy.dead || enemy.attackFlashTicks <= 0 || age >= kStrikeArcTicks || enemy.strike.range <= 0.0f) {
        return;
    }
    const float fade = 1.0f - static_cast<float>(age) / static_cast<float>(kStrikeArcTicks);
    Color c = enemy.strike.unparryable ? game::palette::kRed : game::palette::kWhite;
    c.a = static_cast<unsigned char>(70.0f + 170.0f * fade);
    const float outer = enemy.strike.range * kTileSize;
    const float inner = std::max(outer * 0.5f, outer - (2.0f + 4.0f * fade));
    const float angle = std::atan2(enemy.strike.dirY, enemy.strike.dirX) * RAD2DEG;
    DrawRing({static_cast<float>(px), static_cast<float>(py)}, inner, outer, angle - kStrikeArcHalfDeg,
             angle + kStrikeArcHalfDeg, 14, c);
}

void DrawEnemySprite(const game::SpriteAtlas& atlas, const game::Enemy& enemy, const game::EnemyDef* def,
                     std::string_view state, const game::Player& player, int64_t tick, int originX, int originY) {
    int px = originX + static_cast<int>(std::lround(enemy.x * kTileSize));
    int py = originY + static_cast<int>(std::lround(enemy.y * kTileSize));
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
        const float shrink = kTelegraphRingShrinkTiles * (1.0f - TelegraphProgress(enemy));
        DrawCircleLines(px, py, (enemy.radius + 0.35f + shrink) * kTileSize, tCol);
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
    if (enemy.dash.active && (std::abs(enemy.dash.vx) > 1e-3f || std::abs(enemy.dash.vy) > 1e-3f)) {
        lookX = enemy.dash.vx;
        lookY = enemy.dash.vy;
    } else if (std::abs(enemy.move.chaseVx) > 1e-3f || std::abs(enemy.move.chaseVy) > 1e-3f) {
        lookX = enemy.move.chaseVx;
        lookY = enemy.move.chaseVy;
    }
    const bool backView = lookY < -0.25f;
    const bool flipX = lookX < -0.1f;
    const bool moving = std::abs(enemy.move.chaseVx) > 1e-3f || std::abs(enemy.move.chaseVy) > 1e-3f || enemy.move.hasTarget;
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
            int anim = (moving && (tick / 10) % 2 == 1) ? 1 : 0;
            if (enemy.telegraph != game::TelegraphKind::None || enemy.attackFlashTicks > 0) anim = 2;
            col = baseCol + (backView ? 4 : 0) + anim;
        } else if (style == game::EnemySpriteStyle::MireHydra || style == game::EnemySpriteStyle::AbyssalLord) {
            int baseCol = (style == game::EnemySpriteStyle::AbyssalLord) ? 8 : 0;
            int frame = (enemy.phase >= 2 ? 2 : 0) + (((tick / 15) % 2 == 1) ? 1 : 0);
            drawBody([&] { atlas.DrawBossScaled(baseCol + frame * 2, 14, PosedRect(px, py, 32.0f, pose), flipX, tint); });
        } else {
            DrawCircle(px + static_cast<int>(std::lround(pose.dx)), py + static_cast<int>(std::lround(pose.dy)),
                       enemy.radius * kTileSize, EnemyColor(enemy, state));
        }

        if (style != game::EnemySpriteStyle::Generic && style != game::EnemySpriteStyle::MireHydra && style != game::EnemySpriteStyle::AbyssalLord) {
            drawBody([&] { atlas.DrawCellScaled(col, row, PosedRect(px, py, 16.0f, pose), flipX, tint); });
        }
    }
    DrawStrikeArc(enemy, px, py);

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

// 연출 파티클. 남은 수명 비율로 알파와 크기를 줄인다
void DrawParticles(const game::World& world, int originX, int originY) {
    for (const game::Particle& p : world.Particles()) {
        if (p.life <= 0) {
            continue;
        }
        const float t = static_cast<float>(p.life) / static_cast<float>(std::max(1, p.maxLife));
        const float fx = static_cast<float>(originX) + p.x * kTileSize;
        const float fy = static_cast<float>(originY) + p.y * kTileSize;
        const int sx = static_cast<int>(std::lround(fx));
        const int sy = static_cast<int>(std::lround(fy));
        const auto alpha = static_cast<unsigned char>(std::clamp(t * 1.5f, 0.0f, 1.0f) * 255.0f);
        switch (p.kind) {
            case game::ParticleKind::Spark:
            case game::ParticleKind::GoldSpark: {
                // 속도 반대쪽으로 늘인 짧은 줄. 히트스톱으로 멈춘 틱에도 튀는 방향이 보인다
                Color c = p.kind == game::ParticleKind::GoldSpark ? game::palette::kGold : game::palette::kWhite;
                c.a = alpha;
                const float streak = std::clamp(std::sqrt(p.vx * p.vx + p.vy * p.vy) * 0.35f, 1.0f, 5.0f);
                const float sp = std::sqrt(p.vx * p.vx + p.vy * p.vy);
                const float ux = sp > 1e-4f ? p.vx / sp : 0.0f;
                const float uy = sp > 1e-4f ? p.vy / sp : 0.0f;
                DrawLineEx({fx, fy}, {fx - ux * streak, fy - uy * streak}, t > 0.5f ? 2.0f : 1.0f, c);
                break;
            }
            case game::ParticleKind::HitFlash: {
                // 타격 접점의 흰 별. 처음엔 크고 수명 동안 줄어든다
                Color c = game::palette::kWhite;
                c.a = alpha;
                const float len = 2.0f + t * 4.5f;
                const float diag = len * 0.55f;
                DrawLineEx({fx - len, fy}, {fx + len, fy}, 2.0f, c);
                DrawLineEx({fx, fy - len}, {fx, fy + len}, 2.0f, c);
                DrawLineEx({fx - diag, fy - diag}, {fx + diag, fy + diag}, 1.0f, c);
                DrawLineEx({fx - diag, fy + diag}, {fx + diag, fy - diag}, 1.0f, c);
                break;
            }
            case game::ParticleKind::Dust: {
                Color c = game::palette::kSlateHi;
                c.a = static_cast<unsigned char>(alpha * 0.6f);
                DrawCircle(sx, sy, 1.0f + (1.0f - t) * 2.5f, c);
                break;
            }
            case game::ParticleKind::Debris:
            case game::ParticleKind::Shard:
            case game::ParticleKind::BoneChip: {
                Color c = p.kind == game::ParticleKind::Shard      ? game::palette::kAmber
                          : p.kind == game::ParticleKind::BoneChip ? game::palette::kBone
                                                                   : game::palette::kSlateLight;
                c.a = alpha;
                DrawRectangle(sx - 1, sy - 1, 2, 2, c);
                break;
            }
            case game::ParticleKind::ParryCross: {
                // 금색 십자 섬광. 패링 히트스톱으로 멈춘 동안 가장 크게 보이도록 태어날 때 크고 수명 동안 줄어든다
                Color c = game::palette::kGold;
                c.a = alpha;
                const float len = 4.0f + t * 11.0f;
                const float diag = len * 0.45f;
                DrawLineEx({fx - len, fy}, {fx + len, fy}, 2.0f, c);
                DrawLineEx({fx, fy - len}, {fx, fy + len}, 2.0f, c);
                DrawLineEx({fx - diag, fy - diag}, {fx + diag, fy + diag}, 1.0f, c);
                DrawLineEx({fx - diag, fy + diag}, {fx + diag, fy - diag}, 1.0f, c);
                Color core = game::palette::kWhite;
                core.a = alpha;
                DrawCircle(sx, sy, 2.0f * t + 1.0f, core);
                break;
            }
        }
    }
}

void DrawProjectileSprite(const game::SpriteAtlas& atlas, const game::Projectile& proj, int originX, int originY) {
    float cx = static_cast<float>(originX) + proj.x * kTileSize;
    float cy = static_cast<float>(originY) + proj.y * kTileSize;
    float angleDeg = std::atan2(proj.vy, proj.vx) * (180.0f / 3.14159265f);
    if (proj.kind == game::ProjectileKind::SwordBeam) {
        const float angle = std::atan2(proj.vy, proj.vx);
        const float outerR = proj.radius * kTileSize * 1.25f;
        const float innerR = outerR * 0.45f;
        const float dirX = std::cos(angle);
        const float dirY = std::sin(angle);
        Color glow = proj.empowered ? game::palette::kGold : game::palette::kCyanMagic;
        Color trailCol = glow;
        trailCol.a = 90;

        auto drawCrescent = [&](float ox, float oy, float rOut, float rIn, Color col) {
            constexpr int kSegs = 8;
            const float halfSpan = 1.30f;
            for (int i = 0; i < kSegs; ++i) {
                float u0 = static_cast<float>(i) / static_cast<float>(kSegs);
                float u1 = static_cast<float>(i + 1) / static_cast<float>(kSegs);
                float a0 = angle - halfSpan + 2.0f * halfSpan * u0;
                float a1 = angle - halfSpan + 2.0f * halfSpan * u1;
                float w0 = std::sin(u0 * 3.14159265f);
                float w1 = std::sin(u1 * 3.14159265f);
                float ri0 = rOut - (rOut - rIn) * w0;
                float ri1 = rOut - (rOut - rIn) * w1;
                Vector2 o0 = {ox + std::cos(a0) * rOut, oy + std::sin(a0) * rOut};
                Vector2 o1 = {ox + std::cos(a1) * rOut, oy + std::sin(a1) * rOut};
                Vector2 i0 = {ox + std::cos(a0) * ri0, oy + std::sin(a0) * ri0};
                Vector2 i1 = {ox + std::cos(a1) * ri1, oy + std::sin(a1) * ri1};
                DrawTriangle(i0, o0, o1, col);
                DrawTriangle(i0, o1, i1, col);
            }
        };

        drawCrescent(cx - dirX * 3.5f, cy - dirY * 3.5f, outerR * 0.95f, innerR * 0.9f, trailCol);
        drawCrescent(cx, cy, outerR, innerR, glow);
        drawCrescent(cx + dirX * 1.0f, cy + dirY * 1.0f, outerR * 0.85f, innerR * 1.15f, game::palette::kWhite);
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
    DrawText("S", skillX + 3, skillY + 2, 10, skillReady ? game::palette::kGold : LIGHTGRAY);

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

            DrawRoom(atlas, fromRoom, &world, fromOffX, fromOffY);
            DrawRoom(atlas, toRoom, &world, toOffX, toOffY);

            float fromScreenX = tr.fromX * kTileSize - static_cast<float>(fromCamX);
            float fromScreenY = tr.fromY * kTileSize - static_cast<float>(fromCamY);
            float toScreenX = tr.toX * kTileSize - static_cast<float>(toCamX);
            float toScreenY = tr.toY * kTileSize - static_cast<float>(toCamY);
            float curScreenX = (fromScreenX - static_cast<float>(dx * roomW)) * (1.0f - t) + toScreenX * t;
            float curScreenY = (fromScreenY - static_cast<float>(dy * roomH)) * (1.0f - t) + toScreenY * t;
            int px = static_cast<int>(std::lround(curScreenX));
            int py = kHudHeight + static_cast<int>(std::lround(curScreenY));
            DrawPlayerSprite(atlas, px, py, player, state.playerWalkTicks, world.Combat());
        } else {
            auto [camX, camY] = ComputeCameraOffset(world.CurrentRoom(), player.x, player.y);
            auto [shakeX, shakeY] = world.ShakeOffset();
            const int originX = -camX + static_cast<int>(std::lround(shakeX));
            const int originY = kHudHeight - camY + static_cast<int>(std::lround(shakeY));
            DrawRoom(atlas, world.CurrentRoom(), &world, originX, originY);
            // 상인은 플레이어보다 위(뒤)에 있으면 먼저, 아래(앞)에 있으면 나중에 그린다
            for (const game::Npc& npc : world.Npcs()) {
                if (npc.y <= player.y) {
                    DrawNpcSprite(atlas, npc, player, world.TickCount(), originX, originY);
                }
            }
            int px = originX + static_cast<int>(std::lround(player.x * kTileSize));
            int py = originY + static_cast<int>(std::lround(player.y * kTileSize));
            DrawPlayerSprite(atlas, px, py, player, state.playerWalkTicks, world.Combat());
            for (const game::Npc& npc : world.Npcs()) {
                if (npc.y > player.y) {
                    DrawNpcSprite(atlas, npc, player, world.TickCount(), originX, originY);
                }
            }

            const auto& enemies = world.Enemies();
            for (size_t i = 0; i < enemies.Size(); ++i) {
                if (!enemies.IsLive(i)) {
                    continue;
                }
                DrawEnemySprite(atlas, enemies[i], world.FindEnemyDef(enemies[i].defId), world.EnemyStateName(i),
                                player, world.TickCount(), originX, originY);
            }

            for (const game::Projectile& proj : world.Projectiles()) {
                DrawProjectileSprite(atlas, proj, originX, originY);
            }
            DrawParticles(world, originX, originY);
            if (state.debugHud && player.attack.visualTicks > 0) {
                game::AttackHitbox box = world.PlayerAttackHitbox();
                int rx = originX + static_cast<int>(std::lround(box.minX * kTileSize));
                int ry = originY + static_cast<int>(std::lround(box.minY * kTileSize));
                int rw = static_cast<int>(std::lround((box.maxX - box.minX) * kTileSize));
                int rh = static_cast<int>(std::lround((box.maxY - box.minY) * kTileSize));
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
                DrawInteractPrompt("A: Talk", originX + static_cast<int>(std::lround(npc->x * kTileSize)),
                                   originY + static_cast<int>(std::lround(npc->y * kTileSize)) - 26, width,
                                   game::palette::kGold);
            }
        }
        EndScissorMode();

        // 상단 320x20 HUD
        DrawHud(atlas, world, width);

        if (world.Dialogue().active) {
            DrawDialogue(world.Dialogue(), width, height, world.TickCount());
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
            const int seconds = stats.ticks / game::kTickRate;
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
            drawCentered(state.touchControls ? "D-PAD: CHOOSE  A: START" : "ARROWS: CHOOSE  A: START  R: NEW RUN", boxY + 86,
                         Color{120, 120, 140, 255});
        }

        if (state.paused) {
            const char* title = "PAUSED";
            const char* sub = state.touchControls ? "II: RESUME" : "ESC/P: RESUME";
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
        if (!state.loadError.empty()) {
            DrawRectangle(0, height - 12, width, 12, Color{120, 20, 20, 220});
            DrawText(state.loadError.c_str(), 4, height - 11, 10, WHITE);
        }

        if (state.debugHud) {
            // 방 그리기와 같은 카메라 오프셋을 빼야 대형 방에서 라벨이 액터 위에 붙는다
            auto [dbgCamX, dbgCamY] = ComputeCameraOffset(world.CurrentRoom(), player.x, player.y);
            std::string_view pst = world.PlayerStateName();
            if (!pst.empty() && pst != "-") {
                int px = static_cast<int>(std::lround(player.x * kTileSize)) - dbgCamX;
                int py = kHudHeight + static_cast<int>(std::lround(player.y * kTileSize)) - dbgCamY -
                         static_cast<int>(player.radius * kTileSize) - 16;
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
                    int ex = static_cast<int>(std::lround(e.x * kTileSize)) - dbgCamX;
                    int ey = kHudHeight + static_cast<int>(std::lround(e.y * kTileSize)) - dbgCamY -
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
            const auto& d = world.RuntimeErrors().back();
            DrawRectangle(0, height - 12, width, 12, Color{120, 20, 20, 220});
            std::string msg = (d.file.empty() ? std::string() : d.file + ":") + std::to_string(d.line) + ":" +
                              std::to_string(d.column) + ": " + d.message;
            DrawText(msg.c_str(), 4, height - 11, 10, WHITE);
        } else if (!world.Logs().empty() && !world.Dialogue().active) {
            // 대화창이 화면 아래를 차지하는 동안에는 마지막 로그 줄을 숨긴다
            DrawRectangle(0, height - 12, width, 12, Color{16, 16, 22, 180});
            DrawText(world.Logs().back().c_str(), 4, height - 11, 10, LIGHTGRAY);
        }
}

}  // namespace game
