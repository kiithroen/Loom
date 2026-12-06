#pragma once

#include <filesystem>
#include <string>

#include "AtlasLayout.h"
#include "raylib.h"

namespace survivor {

// 서바이버 스프라이트 아틀라스(Assets/atlas.png, Tools/generate_survivor_atlas.py 가 만든다).
// 사각형은 생성 파일 AtlasLayout.h 의 atlas::Sprite 로 가리키고, 가운데를 기준으로 정수 픽셀에 그린다
class SpriteSheet {
public:
    SpriteSheet() = default;
    ~SpriteSheet();
    SpriteSheet(const SpriteSheet&) = delete;
    SpriteSheet& operator=(const SpriteSheet&) = delete;

    // 데스크톱은 assetDir/Assets/atlas.png, 웹은 /Assets/atlas.png, 안드로이드는 APK 의 Assets/atlas.png 를 읽는다.
    // 실패하면 돌던 텍스처를 그대로 두고 false 다
    bool Load(const std::filesystem::path& assetDir, std::string& error);
    void Unload();
    bool IsLoaded() const { return loaded_; }

    // 가운데 (cx, cy) 에 그린다. flash 면 흰 실루엣 사본(없으면 원본)을 그린다
    void Draw(const atlas::Sprite& sprite, int cx, int cy, bool flipX = false, bool flipY = false,
              bool flash = false) const;

private:
    Texture2D texture_{};
    bool loaded_ = false;
};

// 아틀라스 팔레트 색을 raylib 색으로 바꾼다
constexpr Color ToColor(atlas::Rgba c) { return Color{c.r, c.g, c.b, c.a}; }

}  // namespace survivor
