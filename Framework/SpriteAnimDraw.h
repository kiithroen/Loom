#pragma once

#include <filesystem>
#include <string>
#include <string_view>

#include "Framework/AtlasTexture.h"
#include "Framework/SpriteAnim.h"
#include "raylib.h"

namespace framework {

// Aseprite 시트 JSON(jsonRelPath, 예: "Assets/Hero.json")을 에셋 뿌리 assetRoot 아래에서 읽어 set 을 채우고, JSON 이 있는
// 폴더 기준 meta.image 의 PNG 를 atlas 에 올린다(PNG 크기는 meta.size 여야 한다). 창(GL 문맥)이 있어야 한다.
// 실패하면 set·atlas 를 그대로 두고 error 에 "JSON 경로: 까닭"을 넣는다
bool LoadSpriteAnim(const std::filesystem::path& assetRoot, std::string_view jsonRelPath, Color silhouetteColor,
                    SpriteAnimSet& set, AtlasTexture& atlas, std::string& error);

// set 의 frame 을 피벗이 화면 픽셀 (x, y) 에 오게 그린다(자리는 AnimFrameDest). frame 이 범위 밖이면 그리지 않는다
void DrawAnimFrame(const AtlasTexture& atlas, const SpriteAnimSet& set, int frame, int x, int y, bool flipX, bool flipY,
                   bool silhouette, Color tint);

// 재생기의 지금 프레임을 그린다. 세트나 태그가 없으면 그리지 않는다
void DrawAnim(const AtlasTexture& atlas, const SpriteAnimator& anim, int x, int y, bool flipX, bool flipY, bool silhouette,
              Color tint);

}  // namespace framework
