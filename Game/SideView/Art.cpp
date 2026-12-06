#include "Art.h"

#include <cstdint>
#include <optional>
#include <vector>

#include "Framework/App.h"

namespace sideview {

SpriteSheet::~SpriteSheet() { Unload(); }

// 플랫폼마다 에셋 경로 규칙이 달라 바이트로 읽은 뒤 디코딩한다. 도트가 번지지 않게 포인트 필터를 쓴다
bool SpriteSheet::Load(const std::filesystem::path& assetDir, std::string& error) {
#if defined(__ANDROID__)
    (void)assetDir;
    std::optional<std::vector<uint8_t>> bytes = framework::LoadAssetBytes("Assets/atlas.png");
#elif defined(__EMSCRIPTEN__)
    (void)assetDir;
    std::optional<std::vector<uint8_t>> bytes = framework::LoadAssetBytes("/Assets/atlas.png");
#else
    const std::string path = (assetDir / "Assets" / "atlas.png").string();
    std::optional<std::vector<uint8_t>> bytes = framework::LoadAssetBytes(path.c_str());
#endif
    if (!bytes || bytes->empty()) {
        error = "스프라이트 아틀라스(Assets/atlas.png)를 열 수 없다";
        return false;
    }
    Image image = LoadImageFromMemory(".png", bytes->data(), static_cast<int>(bytes->size()));
    if (image.data == nullptr) {
        error = "스프라이트 아틀라스(Assets/atlas.png)를 디코딩하지 못했다";
        return false;
    }
    // 그림과 사각형 표는 생성기가 함께 만든다. 크기가 다르면 한쪽만 바뀐 것이다
    if (image.width != atlas::kWidth || image.height != atlas::kHeight) {
        UnloadImage(image);
        error = "스프라이트 아틀라스 크기가 AtlasLayout.h 와 다르다. Tools/generate_sideview_atlas.py 를 다시 돌린다";
        return false;
    }
    Texture2D texture = LoadTextureFromImage(image);
    UnloadImage(image);
    if (texture.id == 0) {
        error = "스프라이트 아틀라스 텍스처를 만들지 못했다";
        return false;
    }
    SetTextureFilter(texture, TEXTURE_FILTER_POINT);
    Unload();
    texture_ = texture;
    loaded_ = true;
    return true;
}

void SpriteSheet::Unload() {
    if (loaded_) {
        UnloadTexture(texture_);
        texture_ = {};
        loaded_ = false;
    }
}

void SpriteSheet::Draw(const atlas::Sprite& sprite, int x, int y, bool flipX, bool flash, Color tint) const {
    if (!loaded_) {
        return;
    }
    const float sy = static_cast<float>(sprite.y + (flash ? atlas::kFlashOffsetY : 0));
    const float w = static_cast<float>(sprite.w);
    // 음수 폭이 좌우 반전이다
    const Rectangle src{static_cast<float>(sprite.x), sy, flipX ? -w : w, static_cast<float>(sprite.h)};
    DrawTextureRec(texture_, src, Vector2{static_cast<float>(x), static_cast<float>(y)}, tint);
}

void SpriteSheet::DrawPart(const atlas::Sprite& sprite, int sx, int sy, int w, int h, int x, int y) const {
    if (!loaded_ || w <= 0 || h <= 0) {
        return;
    }
    const Rectangle src{static_cast<float>(sprite.x + sx), static_cast<float>(sprite.y + sy), static_cast<float>(w),
                        static_cast<float>(h)};
    DrawTextureRec(texture_, src, Vector2{static_cast<float>(x), static_cast<float>(y)}, WHITE);
}

}  // namespace sideview
