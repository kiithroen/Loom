#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "AtlasLayout.h"
#include "CharacterAnim.h"
#include "Framework/AtlasTexture.h"
#include "Framework/SpriteAnim.h"
#include "raylib.h"

namespace loomzero {

// LoomZero 그림. 생성기(Tools/generate_loomzero_atlas.py)가 만든 두 장과 캐릭터 시트 텍스처다.
// 스프라이트 아틀라스(Assets/atlas.png)는 효과·문·횃불이고 사각형은 생성 파일 AtlasLayout.h 의 atlas::Sprite 로 가리킨다.
// 타일셋(Assets/tileset.png)은 칸에 까는 16px 격자 타일이고 tileset::Tile 로 가리킨다.
// 캐릭터는 Aseprite 시트(Assets/<이름>.png)이고 World 가 읽은 시트(CharacterSheet)마다 텍스처 하나를 올린다.
// 원경 레이어 그림(Backdrops 표의 BackdropLayer::image)은 표 순서대로 한 번씩 올린다.
// 스프라이트는 모두 오른쪽을 보고 그려져 있다
class SpriteSheet {
public:
    // 데스크톱은 assetDir/Assets/, 웹은 /Assets/, 안드로이드는 APK 의 Assets/ 에서 그림을 읽는다. 시트 PNG 는 시트의 image 다.
    // 아틀라스·타일셋은 크기가 AtlasLayout.h 와, 시트 PNG 는 시트의 sheetWidth·sheetHeight 와 다르면 실패한다. 원경 그림은 크기를 따지지 않는다.
    // 이미 텍스처를 올린 시트(같은 세트 객체)는 다시 읽지 않는다. 하나라도 실패하면 돌던 텍스처를 모두 그대로 두고 false 다.
    // 창(GL 문맥)이 있어야 한다
    bool Load(const std::filesystem::path& assetDir, const std::vector<CharacterSheet>& sheets, std::string& error);
    void Unload() {
        atlas_.reset();
        tiles_.reset();
        characters_.clear();
        backdrops_.clear();
    }
    bool IsLoaded() const { return atlas_ != nullptr && tiles_ != nullptr; }

    // 왼쪽 위 (x, y) 에 그린다. flipX 면 좌우를 뒤집고, flash 면 흰 실루엣 사본을 그린다(tint 를 곱하면 한 색 실루엣이다)
    void Draw(const atlas::Sprite& sprite, int x, int y, bool flipX = false, bool flash = false, Color tint = WHITE) const;
    // 왼쪽 위 (x, y) 에 scale 배로 늘려 그린다(UI 레이어의 아이콘). 아틀라스를 읽지 않았으면 그리지 않는다
    void DrawScaled(const atlas::Sprite& sprite, int x, int y, int scale) const;
    // 스프라이트 안의 (sx, sy) 부터 w x h 만 (x, y) 에 그린다. flipX 면 잘라 낸 그 부분을 좌우로 뒤집는다
    void DrawPart(const atlas::Sprite& sprite, int sx, int sy, int w, int h, int x, int y, bool flipX = false) const;
    // 타일셋의 타일 번호 id(LDtk 타일 번호) 칸 하나를 왼쪽 위 (x, y) 에 그린다. 칸보다 작은 그림도 칸 전체를 그린다(나머지는 투명하다)
    void DrawTileId(int id, int x, int y, bool flipX = false, bool flipY = false) const;
    // set 의 frame 을 피벗이 (x, y)에 오게 그린다(framework::DrawAnimFrame). 이 시트가 set 의 텍스처를 올리지 않았거나
    // frame 이 범위 밖이면 그리지 않고 false 다. 다시 읽기에 실패해 시뮬레이션의 시트와 텍스처가 어긋나도 엉뚱한 그림을 그리지 않는다
    bool DrawFrame(const framework::SpriteAnimSet& set, int frame, int x, int y, bool flipX, bool flash, Color tint = WHITE) const;
    // 재생기의 지금 프레임을 그린다. 시트나 태그가 없으면 false 다
    bool DrawAnim(const framework::SpriteAnimator& anim, int x, int y, bool flipX, bool flash, Color tint = WHITE) const;
    // 원경 레이어 그림 파일 이름(Assets/ 아래)의 텍스처. 읽지 않았으면 nullptr
    const framework::AtlasTexture* BackdropTexture(std::string_view image) const;

private:
    // 캐릭터 시트 하나의 텍스처. set 을 쥐고 있어 그 세트 객체가 살아 있는 동안 주소로 짝을 찾는다
    struct CharacterTexture {
        std::shared_ptr<const framework::SpriteAnimSet> set;
        std::unique_ptr<framework::AtlasTexture> atlas;
    };

    // 그림을 함께 바꾸려고 새로 읽은 것으로 통째로 갈아 끼운다. 읽은 적이 없으면 비어 있다
    std::unique_ptr<framework::AtlasTexture> atlas_;
    std::unique_ptr<framework::AtlasTexture> tiles_;
    std::vector<CharacterTexture> characters_;
    // 원경 레이어 그림 하나. image 는 BackdropLayer::image 다
    struct BackdropImage {
        std::string image;
        std::unique_ptr<framework::AtlasTexture> atlas;
    };
    std::vector<BackdropImage> backdrops_;
};

constexpr Color ToColor(atlas::Rgba c) { return Color{c.r, c.g, c.b, c.a}; }

}  // namespace loomzero
