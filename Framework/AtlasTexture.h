#pragma once

#include <filesystem>
#include <string>
#include <string_view>

#include "raylib.h"

namespace framework {

// 스프라이트 아틀라스 텍스처. 게임 폴더의 PNG 를 읽어 아래에 같은 크기의 실루엣 사본(AppendSilhouette)을 붙인
// 높이 두 배 텍스처로 올리고, 도트가 번지지 않게 포인트 필터를 건다. 사각형은 원본 좌표로 주고 silhouette 면 사본에서 읽는다
class AtlasTexture {
public:
    AtlasTexture() = default;
    ~AtlasTexture();
    AtlasTexture(const AtlasTexture&) = delete;
    AtlasTexture& operator=(const AtlasTexture&) = delete;

    // relPath(예: "Assets/atlas.png")를 데스크톱은 desktopGameDir 아래, 웹은 가상 파일 시스템 루트, 안드로이드는 APK 에셋에서 읽는다.
    // expectedWidth 가 0 보다 크면 원본 크기가 (expectedWidth, expectedHeight) 여야 한다(그림과 사각형 표를 생성기가 함께 만드는 아틀라스).
    // 실패하면 돌던 텍스처를 그대로 두고 false 다. 창(GL 문맥)이 있어야 한다
    bool Load(const std::filesystem::path& desktopGameDir, std::string_view relPath, int expectedWidth,
              int expectedHeight, Color silhouetteColor, std::string& error);
    void Unload();
    bool IsLoaded() const { return loaded_; }
    // 원본(실루엣 사본을 뺀) 크기
    int Width() const { return width_; }
    int Height() const { return height_; }

    // 원본 좌표 src 를 dst 에 그린다. flipX·flipY 는 src 를 그 축으로 뒤집고, origin·rotation 은 DrawTexturePro 와 같다
    void Draw(Rectangle src, Rectangle dst, bool flipX, bool flipY, bool silhouette, Color tint,
              Vector2 origin = {0.0f, 0.0f}, float rotation = 0.0f) const;
    // src 를 원래 크기로 왼쪽 위 (x, y) 에 그린다
    void Draw(Rectangle src, int x, int y, bool flipX, bool flipY, bool silhouette, Color tint) const;

private:
    Texture2D texture_{};
    int width_ = 0;
    int height_ = 0;
    bool loaded_ = false;
};

}  // namespace framework
