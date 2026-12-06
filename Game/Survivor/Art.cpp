#include "Art.h"

namespace survivor {

bool SpriteSheet::Load(const std::filesystem::path& assetDir, std::string& error) {
    return atlas_.Load(assetDir, "Assets/atlas.png", atlas::kWidth, atlas::kHeight, ToColor(atlas::palette::kWhite),
                       error);
}

void SpriteSheet::Draw(const atlas::Sprite& sprite, int cx, int cy, bool flipX, bool flipY, bool flash) const {
    const Rectangle src{static_cast<float>(sprite.x), static_cast<float>(sprite.y), static_cast<float>(sprite.w),
                        static_cast<float>(sprite.h)};
    atlas_.Draw(src, cx - sprite.w / 2, cy - sprite.h / 2, flipX, flipY, flash, WHITE);
}

}  // namespace survivor
