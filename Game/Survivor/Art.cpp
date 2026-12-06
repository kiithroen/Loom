#include "Art.h"

#include <cstdint>
#include <optional>
#include <vector>

#include "Framework/App.h"

namespace survivor {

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
    if (image.width != atlas::kWidth || image.height != atlas::kHeight) {
        UnloadImage(image);
        error = "스프라이트 아틀라스 크기가 AtlasLayout.h 와 다르다. 생성기를 다시 돌린다";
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

void SpriteSheet::Draw(const atlas::Sprite& sprite, int cx, int cy, bool flipX, bool flipY, bool flash) const {
    if (!loaded_) {
        return;
    }
    const bool useFlash = flash && sprite.flashX >= 0;
    const float sx = static_cast<float>(useFlash ? sprite.flashX : sprite.x);
    const float sy = static_cast<float>(useFlash ? sprite.flashY : sprite.y);
    const float w = static_cast<float>(sprite.w);
    const float h = static_cast<float>(sprite.h);
    // 원본 사각형의 너비·높이를 음수로 주면 raylib 이 그 축으로 뒤집는다
    const Rectangle src{sx, sy, flipX ? -w : w, flipY ? -h : h};
    const Vector2 pos{static_cast<float>(cx - sprite.w / 2), static_cast<float>(cy - sprite.h / 2)};
    DrawTextureRec(texture_, src, pos, WHITE);
}

}  // namespace survivor
