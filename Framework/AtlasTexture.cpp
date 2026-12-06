#include "AtlasTexture.h"

#include <cstdint>
#include <cstring>
#include <optional>
#include <vector>

#include "App.h"
#include "Silhouette.h"

namespace framework {

AtlasTexture::~AtlasTexture() { Unload(); }

// 플랫폼마다 에셋 경로 규칙이 달라 바이트로 읽은 뒤 디코딩한다
bool AtlasTexture::Load(const std::filesystem::path& desktopGameDir, std::string_view relPath, int expectedWidth,
                        int expectedHeight, Color silhouetteColor, std::string& error) {
    const std::string name(relPath);
#if defined(__ANDROID__)
    (void)desktopGameDir;
    const std::string path = name;
#elif defined(__EMSCRIPTEN__)
    (void)desktopGameDir;
    const std::string path = "/" + name;
#else
    const std::string path = (desktopGameDir / std::filesystem::path(name)).string();
#endif
    const std::optional<std::vector<uint8_t>> bytes = LoadAssetBytes(path.c_str());
    if (!bytes || bytes->empty()) {
        error = "스프라이트 아틀라스(" + name + ")를 열 수 없다";
        return false;
    }
    Image image = LoadImageFromMemory(".png", bytes->data(), static_cast<int>(bytes->size()));
    if (image.data == nullptr) {
        error = "스프라이트 아틀라스(" + name + ")를 디코딩하지 못했다";
        return false;
    }
    if (expectedWidth > 0 && (image.width != expectedWidth || image.height != expectedHeight)) {
        error = "스프라이트 아틀라스(" + name + ") 크기 " + std::to_string(image.width) + "x" +
                std::to_string(image.height) + " 가 사각형 표의 " + std::to_string(expectedWidth) + "x" +
                std::to_string(expectedHeight) + " 와 다르다. 아틀라스 생성기를 다시 돌린다";
        UnloadImage(image);
        return false;
    }
    ImageFormat(&image, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    const int width = image.width;
    const int height = image.height;
    std::vector<uint8_t> pixels(static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
    std::memcpy(pixels.data(), image.data, pixels.size());
    UnloadImage(image);
    AppendSilhouette(pixels, width, height, silhouetteColor.r, silhouetteColor.g, silhouetteColor.b, silhouetteColor.a);

    // LoadTextureFromImage 는 픽셀을 GPU 로 복사만 하고 소유하지 않는다
    const Image combined{pixels.data(), width, height * 2, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
    Texture2D texture = LoadTextureFromImage(combined);
    if (texture.id == 0) {
        error = "스프라이트 아틀라스(" + name + ") 텍스처를 만들지 못했다";
        return false;
    }
    SetTextureFilter(texture, TEXTURE_FILTER_POINT);
    Unload();
    texture_ = texture;
    width_ = width;
    height_ = height;
    loaded_ = true;
    return true;
}

void AtlasTexture::Unload() {
    if (loaded_) {
        UnloadTexture(texture_);
        texture_ = {};
        width_ = 0;
        height_ = 0;
        loaded_ = false;
    }
}

void AtlasTexture::Draw(Rectangle src, Rectangle dst, bool flipX, bool flipY, bool silhouette, Color tint,
                        Vector2 origin, float rotation) const {
    if (!loaded_) {
        return;
    }
    if (silhouette) {
        src.y += static_cast<float>(height_);
    }
    // 원본 사각형의 너비·높이를 음수로 주면 raylib 이 그 축으로 뒤집는다
    if (flipX) {
        src.width = -src.width;
    }
    if (flipY) {
        src.height = -src.height;
    }
    DrawTexturePro(texture_, src, dst, origin, rotation, tint);
}

void AtlasTexture::Draw(Rectangle src, int x, int y, bool flipX, bool flipY, bool silhouette, Color tint) const {
    Draw(src, Rectangle{static_cast<float>(x), static_cast<float>(y), src.width, src.height}, flipX, flipY, silhouette,
         tint);
}

}  // namespace framework
