#include "Art.h"

#include "Framework/App.h"
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
#include "AssetDir.h"
#endif

namespace game {

namespace {

// raylib 기본 정점 셰이더와 짝을 이루는 조각 셰이더. 텍스처의 알파만 쓰고 색은 정점 색(tint)으로 채운다.
// 데스크톱은 GL 3.3, 웹·안드로이드는 GLES2 가 raylib 기본이다
#if defined(__ANDROID__) || defined(__EMSCRIPTEN__)
constexpr const char* kSilhouetteFs = R"(#version 100
precision mediump float;
varying vec2 fragTexCoord;
varying vec4 fragColor;
uniform sampler2D texture0;
void main() {
    gl_FragColor = vec4(fragColor.rgb, texture2D(texture0, fragTexCoord).a * fragColor.a);
}
)";
#else
constexpr const char* kSilhouetteFs = R"(#version 330
in vec2 fragTexCoord;
in vec4 fragColor;
uniform sampler2D texture0;
out vec4 finalColor;
void main() {
    finalColor = vec4(fragColor.rgb, texture(texture0, fragTexCoord).a * fragColor.a);
}
)";
#endif

}  // namespace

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

    silhouette_ = LoadShaderFromMemory(nullptr, kSilhouetteFs);
    hasSilhouette_ = IsShaderValid(silhouette_);
    return true;
}

void SpriteAtlas::Unload() {
    if (hasSilhouette_) {
        UnloadShader(silhouette_);
        silhouette_ = {};
        hasSilhouette_ = false;
    }
    if (loaded_) {
        UnloadTexture(texture_);
        texture_ = {};
        loaded_ = false;
    }
}

void SpriteAtlas::BeginSilhouette() const {
    if (hasSilhouette_) {
        BeginShaderMode(silhouette_);
    }
}

void SpriteAtlas::EndSilhouette() const {
    if (hasSilhouette_) {
        EndShaderMode();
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

void SpriteAtlas::DrawRegion(const fx::Region& r, int x, int y, bool flipX, bool flipY, Color tint) const {
    if (!loaded_) {
        return;
    }
    // 음수 소스 너비·높이가 raylib 에서 뒤집기를 뜻한다. 뒤집으면 기준점도 반대편 끝에서 잰다
    const int left = x - (flipX ? r.w - r.ax : r.ax);
    const int top = y - (flipY ? r.h - r.ay : r.ay);
    Rectangle src = {static_cast<float>(r.x), static_cast<float>(r.y), static_cast<float>(flipX ? -r.w : r.w),
                     static_cast<float>(flipY ? -r.h : r.h)};
    Rectangle dst = {static_cast<float>(left), static_cast<float>(top), static_cast<float>(r.w), static_cast<float>(r.h)};
    DrawTexturePro(texture_, src, dst, {0.0f, 0.0f}, 0.0f, tint);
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

// 2x2 셀 보스를 임의의 목적 사각형 크기로 늘려 그린다(예고 스쿼시용)
void SpriteAtlas::DrawBossScaled(int col, int row, Rectangle dst, bool flipX, Color tint) const {
    if (!loaded_) {
        return;
    }
    constexpr float kBossSize = static_cast<float>(kAtlasCellSize * 2);
    Rectangle src = {
        static_cast<float>(col * kAtlasCellSize),
        static_cast<float>(row * kAtlasCellSize),
        flipX ? -kBossSize : kBossSize,
        kBossSize,
    };
    DrawTexturePro(texture_, src, dst, {0.0f, 0.0f}, 0.0f, tint);
}

}  // namespace game
