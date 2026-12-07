#pragma once

#include <filesystem>
#include <memory>
#include <string>

#include "AtlasLayout.h"
#include "Framework/AtlasTexture.h"
#include "raylib.h"

namespace sideview {

// 횡스크롤 그림 두 장(Tools/generate_sideview_atlas.py 가 만든다). 스프라이트 아틀라스(Assets/atlas.png)는 캐릭터·효과·문·횃불이고
// 사각형은 생성 파일 AtlasLayout.h 의 atlas::Sprite 로 가리킨다. 스프라이트는 모두 오른쪽을 보고 그려져 있다.
// 타일셋(Assets/tileset.png)은 칸에 까는 16px 격자 타일이고 tileset::Tile 로 가리킨다
class SpriteSheet {
public:
    // 데스크톱은 assetDir/Assets/, 웹은 /Assets/, 안드로이드는 APK 의 Assets/ 에서 두 그림을 읽는다.
    // 크기가 AtlasLayout.h 와 다르면 실패한다. 하나라도 실패하면 돌던 두 텍스처를 그대로 두고 false 다. 창(GL 문맥)이 있어야 한다
    bool Load(const std::filesystem::path& assetDir, std::string& error);
    void Unload() {
        atlas_.reset();
        tiles_.reset();
    }
    bool IsLoaded() const { return atlas_ != nullptr && tiles_ != nullptr; }

    // 왼쪽 위 (x, y) 에 그린다. flipX 면 좌우를 뒤집고, flash 면 흰 실루엣 사본을 그린다(tint 를 곱하면 한 색 실루엣이다)
    void Draw(const atlas::Sprite& sprite, int x, int y, bool flipX = false, bool flash = false, Color tint = WHITE) const;
    // 스프라이트 안의 (sx, sy) 부터 w x h 만 (x, y) 에 그린다
    void DrawPart(const atlas::Sprite& sprite, int sx, int sy, int w, int h, int x, int y) const;
    // 타일셋의 타일을 왼쪽 위 (x, y) 에 그린다
    void DrawTile(const tileset::Tile& tile, int x, int y) const;

private:
    // 두 그림을 함께 바꾸려고 새로 읽은 것으로 통째로 갈아 끼운다. 읽은 적이 없으면 비어 있다
    std::unique_ptr<framework::AtlasTexture> atlas_;
    std::unique_ptr<framework::AtlasTexture> tiles_;
};

constexpr Color ToColor(atlas::Rgba c) { return Color{c.r, c.g, c.b, c.a}; }

}  // namespace sideview
