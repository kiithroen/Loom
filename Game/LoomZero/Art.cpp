#include "Art.h"

#include <utility>

#include "Backdrop.h"
#include "Framework/SpriteAnimDraw.h"

namespace loomzero {

namespace {

Rectangle Rect(int x, int y, int w, int h) {
    return Rectangle{static_cast<float>(x), static_cast<float>(y), static_cast<float>(w), static_cast<float>(h)};
}

}  // namespace

bool SpriteSheet::Load(const std::filesystem::path& assetDir, const std::vector<CharacterSheet>& sheets,
                       std::string& error) {
    auto atlas = std::make_unique<framework::AtlasTexture>();
    auto tiles = std::make_unique<framework::AtlasTexture>();
    if (!atlas->Load(assetDir, "Assets/atlas.png", atlas::kWidth, atlas::kHeight, WHITE, error) ||
        !tiles->Load(assetDir, "Assets/tileset.png", tileset::kWidth, tileset::kHeight, WHITE, error)) {
        return false;
    }
    // 새 세트만 PNG 를 읽는다. 같은 세트 객체의 텍스처는 모두 읽은 뒤에 옮겨 와서, 실패하면 돌던 텍스처가 그대로 남는다
    std::vector<CharacterTexture> characters(sheets.size());
    std::vector<int> reuse(sheets.size(), -1);
    for (size_t s = 0; s < sheets.size(); ++s) {
        const CharacterSheet& sheet = sheets[s];
        characters[s].set = sheet.set;
        for (size_t i = 0; i < characters_.size(); ++i) {
            if (characters_[i].set == sheet.set) {
                reuse[s] = static_cast<int>(i);
                break;
            }
        }
        if (reuse[s] >= 0) {
            continue;
        }
        auto texture = std::make_unique<framework::AtlasTexture>();
        if (!texture->Load(assetDir, "Assets/" + sheet.set->image, sheet.set->sheetWidth, sheet.set->sheetHeight, WHITE,
                           error)) {
            return false;
        }
        characters[s].atlas = std::move(texture);
    }
    std::vector<BackdropImage> backdrops;
    for (const Backdrop& backdrop : Backdrops()) {
        for (const BackdropLayer& layer : backdrop.layers) {
            bool loaded = false;
            for (const BackdropImage& b : backdrops) {
                loaded = loaded || b.image == layer.image;
            }
            if (loaded) {
                continue;
            }
            auto texture = std::make_unique<framework::AtlasTexture>();
            if (!texture->Load(assetDir, std::string("Assets/") + layer.image, 0, 0, WHITE, error)) {
                return false;
            }
            backdrops.push_back({layer.image, std::move(texture)});
        }
    }
    for (size_t s = 0; s < sheets.size(); ++s) {
        if (reuse[s] >= 0) {
            characters[s].atlas = std::move(characters_[static_cast<size_t>(reuse[s])].atlas);
        }
    }
    atlas_ = std::move(atlas);
    tiles_ = std::move(tiles);
    characters_ = std::move(characters);
    backdrops_ = std::move(backdrops);
    return true;
}

void SpriteSheet::Draw(const atlas::Sprite& sprite, int x, int y, bool flipX, bool flash, Color tint) const {
    if (!atlas_) {
        return;
    }
    atlas_->Draw(Rect(sprite.x, sprite.y, sprite.w, sprite.h), x, y, flipX, false, flash, tint);
}

void SpriteSheet::DrawScaled(const atlas::Sprite& sprite, int x, int y, int scale) const {
    if (!atlas_) {
        return;
    }
    atlas_->Draw(Rect(sprite.x, sprite.y, sprite.w, sprite.h), Rect(x, y, sprite.w * scale, sprite.h * scale), false, false, false, WHITE);
}

void SpriteSheet::DrawPart(const atlas::Sprite& sprite, int sx, int sy, int w, int h, int x, int y, bool flipX) const {
    if (w <= 0 || h <= 0 || !atlas_) {
        return;
    }
    atlas_->Draw(Rect(sprite.x + sx, sprite.y + sy, w, h), x, y, flipX, false, false, WHITE);
}

bool SpriteSheet::DrawFrame(const framework::SpriteAnimSet& set, int frame, int x, int y, bool flipX, bool flash,
                            Color tint) const {
    if (frame < 0 || frame >= static_cast<int>(set.frames.size())) {
        return false;
    }
    for (const CharacterTexture& character : characters_) {
        if (character.set.get() == &set) {
            framework::DrawAnimFrame(*character.atlas, set, frame, x, y, flipX, false, flash, tint);
            return true;
        }
    }
    return false;
}

bool SpriteSheet::DrawAnim(const framework::SpriteAnimator& anim, int x, int y, bool flipX, bool flash, Color tint) const {
    return anim.Set() != nullptr && DrawFrame(*anim.Set(), anim.Frame(), x, y, flipX, flash, tint);
}

const framework::AtlasTexture* SpriteSheet::BackdropTexture(std::string_view image) const {
    for (const BackdropImage& b : backdrops_) {
        if (b.image == image) {
            return b.atlas.get();
        }
    }
    return nullptr;
}

void SpriteSheet::DrawTileId(int id, int x, int y, bool flipX, bool flipY) const {
    if (!tiles_ || id < 0) {
        return;
    }
    const int sx = tileset::kPadding + (id % tileset::kColumns) * (tileset::kTileSize + tileset::kSpacing);
    const int sy = tileset::kPadding + (id / tileset::kColumns) * (tileset::kTileSize + tileset::kSpacing);
    tiles_->Draw(Rect(sx, sy, tileset::kTileSize, tileset::kTileSize), x, y, flipX, flipY, false, WHITE);
}

}  // namespace loomzero
