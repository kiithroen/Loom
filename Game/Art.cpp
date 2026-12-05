#include "Art.h"

#include "Framework/App.h"
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
#include "AssetDir.h"
#endif

namespace game {

SpriteAtlas::~SpriteAtlas() { Unload(); }

// 플랫폼마다 에셋 경로 규칙이 달라(안드로이드 번들, 웹 가상 FS, 데스크톱 DesktopGameDir) 바이트로 읽은 뒤 디코딩한다.
// 텍스처는 도트가 번지지 않게 포인트 필터를 쓴다
bool SpriteAtlas::Load(std::string& error) {
    Unload();

#if defined(__ANDROID__)
    const char* assetPath = "Assets/atlas.png";
    std::optional<std::vector<uint8_t>> bytes = framework::LoadAssetBytes(assetPath);
#elif defined(__EMSCRIPTEN__)
    const char* assetPath = "/Assets/atlas.png";
    std::optional<std::vector<uint8_t>> bytes = framework::LoadAssetBytes(assetPath);
#else
    const std::string fullPath = (DesktopGameDir() / "Assets" / "atlas.png").string();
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

// 음수 소스 너비가 raylib 에서 좌우 반전을 뜻하므로 flipX 는 너비의 부호로 표현한다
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

// 셀 한 칸을 임의의 목적 사각형 크기로 늘려 그린다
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

// (cx, cy)를 셀 중심으로 삼아 angleDeg 만큼 회전해 그린다. 투사체처럼 방향이 있는 스프라이트용이다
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

// 보스는 2x2 셀(32x32) 스프라이트이고 (col, row)가 좌상단 셀이다. (cx, cy)는 그려지는 중심이다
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
