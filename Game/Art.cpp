#include "Art.h"

#include "Framework/App.h"

namespace game {

SpriteAtlas::~SpriteAtlas() { Unload(); }

bool SpriteAtlas::Load(std::string& error) {
    Unload();

#if defined(__ANDROID__)
    const char* assetPath = "Assets/atlas.png";
    std::optional<std::vector<uint8_t>> bytes = framework::LoadAssetBytes(assetPath);
#elif defined(__EMSCRIPTEN__)
    const char* assetPath = "/Assets/atlas.png";
    std::optional<std::vector<uint8_t>> bytes = framework::LoadAssetBytes(assetPath);
#else
    std::string fullPath = std::string(LOOM_GAME_DIR) + "/Assets/atlas.png";
    std::optional<std::vector<uint8_t>> bytes = framework::LoadAssetBytes(fullPath.c_str());
#endif

    if (!bytes || bytes->empty()) {
        error = "스프라이트 아틀라스(atlas.png)를 열 수 없다";
        return false;
    }

    Image img = LoadImageFromMemory(".png", bytes->data(), static_cast<int>(bytes->size()));
    if (img.data == nullptr) {
        error = "스프라이트 아틀라스(atlas.png) 디코딩에 실패했다";
        return false;
    }

    texture_ = LoadTextureFromImage(img);
    UnloadImage(img);
    if (texture_.id == 0) {
        error = "스프라이트 아틀라스 텍스처 생성에 실패했다";
        return false;
    }

    SetTextureFilter(texture_, TEXTURE_FILTER_POINT);
    loaded_ = true;
    return true;
}

void SpriteAtlas::Unload() {
    if (loaded_) {
        UnloadTexture(texture_);
        texture_ = {};
        loaded_ = false;
    }
}

void SpriteAtlas::DrawCell(int col, int row, int px, int py, bool flipX, Color tint) const {
    if (!loaded_) {
        return;
    }
    Rectangle src = {
        static_cast<float>(col * kAtlasCellSize),
        static_cast<float>(row * kAtlasCellSize),
        flipX ? -static_cast<float>(kAtlasCellSize) : static_cast<float>(kAtlasCellSize),
        static_cast<float>(kAtlasCellSize),
    };
    Rectangle dst = {
        static_cast<float>(px),
        static_cast<float>(py),
        static_cast<float>(kAtlasCellSize),
        static_cast<float>(kAtlasCellSize),
    };
    DrawTexturePro(texture_, src, dst, {0.0f, 0.0f}, 0.0f, tint);
}

void SpriteAtlas::DrawCellScaled(int col, int row, Rectangle dst, bool flipX, Color tint) const {
    if (!loaded_) {
        return;
    }
    Rectangle src = {
        static_cast<float>(col * kAtlasCellSize),
        static_cast<float>(row * kAtlasCellSize),
        flipX ? -static_cast<float>(kAtlasCellSize) : static_cast<float>(kAtlasCellSize),
        static_cast<float>(kAtlasCellSize),
    };
    DrawTexturePro(texture_, src, dst, {0.0f, 0.0f}, 0.0f, tint);
}

void SpriteAtlas::DrawCellRotated(int col, int row, float cx, float cy, float angleDeg, Color tint) const {
    if (!loaded_) {
        return;
    }
    Rectangle src = {
        static_cast<float>(col * kAtlasCellSize),
        static_cast<float>(row * kAtlasCellSize),
        static_cast<float>(kAtlasCellSize),
        static_cast<float>(kAtlasCellSize),
    };
    Rectangle dst = {cx, cy, static_cast<float>(kAtlasCellSize), static_cast<float>(kAtlasCellSize)};
    Vector2 origin = {static_cast<float>(kAtlasCellSize) * 0.5f, static_cast<float>(kAtlasCellSize) * 0.5f};
    DrawTexturePro(texture_, src, dst, origin, angleDeg, tint);
}

void SpriteAtlas::DrawBoss(int col, int row, int cx, int cy, bool flipX, Color tint) const {
    if (!loaded_) {
        return;
    }
    constexpr int kBossSize = kAtlasCellSize * 2;
    Rectangle src = {
        static_cast<float>(col * kAtlasCellSize),
        static_cast<float>(row * kAtlasCellSize),
        flipX ? -static_cast<float>(kBossSize) : static_cast<float>(kBossSize),
        static_cast<float>(kBossSize),
    };
    Rectangle dst = {
        static_cast<float>(cx - kBossSize / 2),
        static_cast<float>(cy - kBossSize / 2),
        static_cast<float>(kBossSize),
        static_cast<float>(kBossSize),
    };
    DrawTexturePro(texture_, src, dst, {0.0f, 0.0f}, 0.0f, tint);
}

}  // namespace game
