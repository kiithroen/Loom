#pragma once

#include <filesystem>
#include <string>

#include "AtlasFx.h"
#include "Framework/AtlasTexture.h"
#include "raylib.h"

namespace game {

inline constexpr int kAtlasCellSize = 16;

// 지하묘지 제한 팔레트 (20색)
namespace palette {

inline constexpr Color kVoid = {14, 15, 23, 255};          // #0e0f17
inline constexpr Color kAbyss = {27, 29, 43, 255};         // #1b1d2b
inline constexpr Color kSlateDark = {38, 41, 60, 255};     // #26293c
inline constexpr Color kSlateMid = {59, 64, 89, 255};      // #3b4059
inline constexpr Color kSlateLight = {88, 96, 126, 255};   // #58607e
inline constexpr Color kSlateHi = {132, 143, 168, 255};    // #848fa8

inline constexpr Color kBone = {194, 201, 214, 255};       // #c2c9d6
inline constexpr Color kWhite = {242, 244, 248, 255};      // #f2f4f8
inline constexpr Color kSkin = {232, 183, 150, 255};       // #e8b796

inline constexpr Color kBlueDark = {40, 84, 140, 255};     // #28548c
inline constexpr Color kBlueBright = {74, 144, 217, 255};  // #4a90d9
inline constexpr Color kCyanMagic = {126, 232, 250, 255};  // #7ee8fa

inline constexpr Color kWood = {140, 82, 48, 255};         // #8c5230
inline constexpr Color kAmber = {217, 138, 54, 255};       // #d98a36
inline constexpr Color kGold = {245, 212, 81, 255};        // #f5d451

inline constexpr Color kSlimeDark = {45, 122, 77, 255};    // #2d7a4d
inline constexpr Color kSlimeBright = {94, 201, 110, 255}; // #5ec96e

inline constexpr Color kCrimson = {122, 30, 56, 255};      // #7a1e38
inline constexpr Color kRed = {217, 56, 72, 255};          // #d93848
inline constexpr Color kPurple = {168, 78, 201, 255};      // #a84ec9

}  // namespace palette

// 512x512 스프라이트 아틀라스(Assets/atlas.png)를 그린다. 왼쪽 위 256x256 은 16x16 셀 단위이고, 연출 스프라이트는 AtlasFx.h 의 영역으로 그린다
class SpriteAtlas {
public:
    // 에셋 뿌리 assetRoot(framework::GameAssetRoot)의 Assets/atlas.png 를 읽는다. 실패하면 돌던 텍스처를 그대로 두고 false 다.
    // 창(GL 문맥)이 있어야 한다
    bool Load(const std::filesystem::path& assetRoot, std::string& error);
    void Unload() { atlas_.Unload(); }
    bool IsLoaded() const { return atlas_.IsLoaded(); }

    void DrawCell(int col, int row, int px, int py, bool flipX = false, Color tint = WHITE) const;
    void DrawCellScaled(int col, int row, Rectangle dst, bool flipX = false, Color tint = WHITE) const;
    // 연출 영역 r 을 기준점이 (x, y) 에 오게 그린다. flipX·flipY 는 기준점을 축으로 뒤집는다
    void DrawRegion(const fx::Region& r, int x, int y, bool flipX = false, bool flipY = false, Color tint = WHITE) const;
    void DrawBoss(int col, int row, int cx, int cy, bool flipX = false, Color tint = WHITE) const;
    void DrawBossScaled(int col, int row, Rectangle dst, bool flipX = false, Color tint = WHITE) const;

    // Begin~End 사이에 그린 셀은 흰 실루엣 사본에서 읽어 알파 모양 그대로 tint 한 색으로 칠한다(피격 섬광 실루엣)
    void BeginSilhouette() const { silhouette_ = true; }
    void EndSilhouette() const { silhouette_ = false; }

private:
    framework::AtlasTexture atlas_;
    mutable bool silhouette_ = false;  // 그리기 상태라 const 그리기 함수에서도 켜고 끈다
};

}  // namespace game
