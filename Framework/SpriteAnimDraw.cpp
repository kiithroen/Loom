#include "Framework/SpriteAnimDraw.h"

#include <optional>
#include <utility>
#include <vector>

#include "Framework/App.h"

namespace framework {

bool LoadSpriteAnim(const std::filesystem::path& assetRoot, std::string_view jsonRelPath, Color silhouetteColor,
                    SpriteAnimSet& set, AtlasTexture& atlas, std::string& error) {
    const std::string name(jsonRelPath);
    const std::string path = (assetRoot / std::filesystem::path(name)).string();
    const std::optional<std::vector<uint8_t>> bytes = LoadAssetBytes(path.c_str());
    if (!bytes) {
        error = name + ": 열 수 없다";
        return false;
    }
    SpriteAnimSet loaded;
    const std::string_view text(reinterpret_cast<const char*>(bytes->data()), bytes->size());
    if (!ParseAsepriteSheet(text, loaded, error)) {
        error = name + ": " + error;
        return false;
    }
    if (loaded.image.empty()) {
        error = name + ": meta.image 가 없다(--sheet 와 함께 내보낸다)";
        return false;
    }
    // 안드로이드 에셋 이름은 '/' 로 잇는다
    const std::string imagePath = (std::filesystem::path(name).parent_path() / loaded.image).generic_string();
    if (!atlas.Load(assetRoot, imagePath, loaded.sheetWidth, loaded.sheetHeight, silhouetteColor, error)) {
        error = name + ": " + error;
        return false;
    }
    set = std::move(loaded);
    return true;
}

void DrawAnimFrame(const AtlasTexture& atlas, const SpriteAnimSet& set, int frame, int x, int y, bool flipX, bool flipY,
                   bool silhouette, Color tint) {
    if (frame < 0 || frame >= static_cast<int>(set.frames.size())) {
        return;
    }
    const AnimRect& s = set.frames[static_cast<size_t>(frame)].src;
    const AnimRect dst = AnimFrameDest(set, frame, x, y, flipX, flipY);
    const Rectangle src{static_cast<float>(s.x), static_cast<float>(s.y), static_cast<float>(s.w),
                        static_cast<float>(s.h)};
    atlas.Draw(src, dst.x, dst.y, flipX, flipY, silhouette, tint);
}

void DrawAnim(const AtlasTexture& atlas, const SpriteAnimator& anim, int x, int y, bool flipX, bool flipY, bool silhouette,
              Color tint) {
    if (anim.Set() == nullptr) {
        return;
    }
    DrawAnimFrame(atlas, *anim.Set(), anim.Frame(), x, y, flipX, flipY, silhouette, tint);
}

}  // namespace framework
