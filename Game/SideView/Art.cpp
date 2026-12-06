#include "Art.h"

namespace sideview {

namespace {

Rectangle Rect(int x, int y, int w, int h) {
    return Rectangle{static_cast<float>(x), static_cast<float>(y), static_cast<float>(w), static_cast<float>(h)};
}

}  // namespace

bool SpriteSheet::Load(const std::filesystem::path& assetDir, std::string& error) {
    return atlas_.Load(assetDir, "Assets/atlas.png", atlas::kWidth, atlas::kHeight, WHITE, error);
}

void SpriteSheet::Draw(const atlas::Sprite& sprite, int x, int y, bool flipX, bool flash, Color tint) const {
    atlas_.Draw(Rect(sprite.x, sprite.y, sprite.w, sprite.h), x, y, flipX, false, flash, tint);
}

void SpriteSheet::DrawPart(const atlas::Sprite& sprite, int sx, int sy, int w, int h, int x, int y) const {
    if (w <= 0 || h <= 0) {
        return;
    }
    atlas_.Draw(Rect(sprite.x + sx, sprite.y + sy, w, h), x, y, false, false, false, WHITE);
}

}  // namespace sideview
