#include "Art.h"

#include <filesystem>

#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
#include "AssetDir.h"
#endif

namespace game {

namespace {

Rectangle Cells(int col, int row, int cells) {
    const float size = static_cast<float>(kAtlasCellSize * cells);
    return Rectangle{static_cast<float>(col * kAtlasCellSize), static_cast<float>(row * kAtlasCellSize), size, size};
}

}  // namespace

// 아틀라스는 생성기의 셀 격자와 연출 영역(AtlasFx.h)으로 가리키므로 크기 검사는 하지 않는다
bool SpriteAtlas::Load(std::string& error) {
#if defined(__ANDROID__) || defined(__EMSCRIPTEN__)
    const std::filesystem::path gameDir;
#else
    const std::filesystem::path gameDir = DesktopGameDir();
#endif
    return atlas_.Load(gameDir, "Assets/atlas.png", 0, 0, WHITE, error);
}

void SpriteAtlas::DrawCell(int col, int row, int px, int py, bool flipX, Color tint) const {
    atlas_.Draw(Cells(col, row, 1), px, py, flipX, false, silhouette_, tint);
}

// 셀 한 칸을 임의의 목적 사각형 크기로 늘려 그린다
void SpriteAtlas::DrawCellScaled(int col, int row, Rectangle dst, bool flipX, Color tint) const {
    atlas_.Draw(Cells(col, row, 1), dst, flipX, false, silhouette_, tint);
}

// (cx, cy)를 셀 중심으로 삼아 angleDeg 만큼 회전해 그린다. 투사체처럼 방향이 있는 스프라이트용이다
void SpriteAtlas::DrawCellRotated(int col, int row, float cx, float cy, float angleDeg, Color tint) const {
    const float size = static_cast<float>(kAtlasCellSize);
    const Rectangle dst{cx, cy, size, size};
    atlas_.Draw(Cells(col, row, 1), dst, false, false, silhouette_, tint, Vector2{size * 0.5f, size * 0.5f}, angleDeg);
}

void SpriteAtlas::DrawRegion(const fx::Region& r, int x, int y, bool flipX, bool flipY, Color tint) const {
    // 뒤집으면 기준점도 반대편 끝에서 잰다
    const int left = x - (flipX ? r.w - r.ax : r.ax);
    const int top = y - (flipY ? r.h - r.ay : r.ay);
    const Rectangle src{static_cast<float>(r.x), static_cast<float>(r.y), static_cast<float>(r.w), static_cast<float>(r.h)};
    atlas_.Draw(src, left, top, flipX, flipY, silhouette_, tint);
}

// 보스는 2x2 셀(32x32) 스프라이트이고 (col, row)가 좌상단 셀이다. (cx, cy)는 그려지는 중심이다
void SpriteAtlas::DrawBoss(int col, int row, int cx, int cy, bool flipX, Color tint) const {
    constexpr int kBossSize = kAtlasCellSize * 2;
    atlas_.Draw(Cells(col, row, 2), cx - kBossSize / 2, cy - kBossSize / 2, flipX, false, silhouette_, tint);
}

// 2x2 셀 보스를 임의의 목적 사각형 크기로 늘려 그린다(예고 스쿼시용)
void SpriteAtlas::DrawBossScaled(int col, int row, Rectangle dst, bool flipX, Color tint) const {
    atlas_.Draw(Cells(col, row, 2), dst, flipX, false, silhouette_, tint);
}

}  // namespace game
