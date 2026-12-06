#pragma once

#include <filesystem>
#include <string>

#include "AtlasLayout.h"
#include "raylib.h"

namespace sideview {

// 횡스크롤 스프라이트 아틀라스(Assets/atlas.png, Tools/generate_sideview_atlas.py 가 만든다).
// 사각형은 생성 파일 AtlasLayout.h 의 atlas::Sprite 로 가리킨다. 스프라이트는 모두 오른쪽을 보고 그려져 있다
class SpriteSheet {
public:
    SpriteSheet() = default;
    ~SpriteSheet();
    SpriteSheet(const SpriteSheet&) = delete;
    SpriteSheet& operator=(const SpriteSheet&) = delete;

    // 데스크톱은 assetDir/Assets/atlas.png, 웹은 /Assets/atlas.png, 안드로이드는 APK 의 Assets/atlas.png 를 읽는다.
    // 실패하면 돌던 텍스처를 그대로 두고 false 다. 창(GL 문맥)이 있어야 한다
    bool Load(const std::filesystem::path& assetDir, std::string& error);
    void Unload();
    bool IsLoaded() const { return loaded_; }

    // 왼쪽 위 (x, y) 에 그린다. flipX 면 좌우를 뒤집고, flash 면 같은 자리의 흰 실루엣 사본을 그린다(tint 를 곱하면 한 색 실루엣이다)
    void Draw(const atlas::Sprite& sprite, int x, int y, bool flipX = false, bool flash = false, Color tint = WHITE) const;
    // 스프라이트 안의 (sx, sy) 부터 w x h 만 (x, y) 에 그린다
    void DrawPart(const atlas::Sprite& sprite, int sx, int sy, int w, int h, int x, int y) const;

private:
    Texture2D texture_{};
    bool loaded_ = false;
};

constexpr Color ToColor(atlas::Rgba c) { return Color{c.r, c.g, c.b, c.a}; }

}  // namespace sideview
