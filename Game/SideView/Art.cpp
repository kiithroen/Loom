#include "Art.h"

namespace sideview {

namespace {

Rectangle Rect(int x, int y, int w, int h) {
    return Rectangle{static_cast<float>(x), static_cast<float>(y), static_cast<float>(w), static_cast<float>(h)};
}

}  // namespace

bool SpriteSheet::Load(const std::filesystem::path& assetDir, std::string& error) {
    auto atlas = std::make_unique<framework::AtlasTexture>();
    auto tiles = std::make_unique<framework::AtlasTexture>();
    if (!atlas->Load(assetDir, "Assets/atlas.png", atlas::kWidth, atlas::kHeight, WHITE, error) ||
        !tiles->Load(assetDir, "Assets/tileset.png", tileset::kWidth, tileset::kHeight, WHITE, error)) {
        return false;
    }
    atlas_ = std::move(atlas);
    tiles_ = std::move(tiles);
    return true;
}

void SpriteSheet::Draw(const atlas::Sprite& sprite, int x, int y, bool flipX, bool flash, Color tint) const {
    if (!atlas_) {
        return;
    }
    atlas_->Draw(Rect(sprite.x, sprite.y, sprite.w, sprite.h), x, y, flipX, false, flash, tint);
}

void SpriteSheet::DrawPart(const atlas::Sprite& sprite, int sx, int sy, int w, int h, int x, int y) const {
    if (w <= 0 || h <= 0 || !atlas_) {
        return;
    }
    atlas_->Draw(Rect(sprite.x + sx, sprite.y + sy, w, h), x, y, false, false, false, WHITE);
}

void SpriteSheet::DrawTile(const tileset::Tile& tile, int x, int y) const {
    if (!tiles_) {
        return;
    }
    tiles_->Draw(Rect(tile.x, tile.y, tile.w, tile.h), x, y, false, false, false, WHITE);
}

}  // namespace sideview
