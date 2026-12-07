// 생성 파일이다. Tools/generate_sideview_atlas.py 가 만들고 손으로 고치지 않는다
#pragma once

namespace sideview::atlas {

struct Sprite {
    int x;
    int y;
    int w;
    int h;
};

struct Rgba {
    unsigned char r;
    unsigned char g;
    unsigned char b;
    unsigned char a;
};

inline constexpr int kWidth = 256;
inline constexpr int kHeight = 104;

inline constexpr Sprite kPlayerIdle[2] = {{2, 2, 16, 24}, {20, 2, 16, 24}};
inline constexpr Sprite kPlayerRun[4] = {{38, 2, 16, 24}, {56, 2, 16, 24}, {74, 2, 16, 24}, {92, 2, 16, 24}};
inline constexpr Sprite kPlayerJump{110, 2, 16, 24};
inline constexpr Sprite kPlayerFall{128, 2, 16, 24};
inline constexpr Sprite kPlayerWall{146, 2, 16, 24};
inline constexpr Sprite kPlayerDash{164, 2, 16, 24};
inline constexpr Sprite kPlayerSlide{182, 2, 20, 14};
inline constexpr Sprite kPlayerHurt{204, 2, 16, 24};
inline constexpr Sprite kWalker[2] = {{222, 2, 16, 16}, {2, 28, 16, 16}};
inline constexpr Sprite kTurretClosed{20, 28, 16, 16};
inline constexpr Sprite kTurretOpen{38, 28, 16, 16};
inline constexpr Sprite kBossWalk[2] = {{56, 28, 32, 32}, {90, 28, 32, 32}};
inline constexpr Sprite kBossAir{124, 28, 32, 32};
inline constexpr Sprite kBossGuard{158, 28, 32, 32};
inline constexpr Sprite kBossCracks{192, 28, 32, 32};
inline constexpr Sprite kShot[2] = {{226, 28, 8, 3}, {236, 28, 8, 3}};
inline constexpr Sprite kChargedShot[2] = {{2, 62, 16, 12}, {20, 62, 16, 12}};
inline constexpr Sprite kEnemyShot[2] = {{38, 62, 8, 8}, {48, 62, 8, 8}};
inline constexpr Sprite kExplosion[5] = {{58, 62, 24, 24}, {84, 62, 24, 24}, {110, 62, 24, 24}, {136, 62, 24, 24}, {162, 62, 24, 24}};
inline constexpr Sprite kSpark[2] = {{188, 62, 3, 3}, {193, 62, 3, 3}};
inline constexpr Sprite kDoorPost{198, 62, 3, 16};
inline constexpr Sprite kShutter{203, 62, 12, 4};
inline constexpr Sprite kShutterLocked{217, 62, 12, 4};
inline constexpr Sprite kShutterRim{231, 62, 12, 2};
inline constexpr Sprite kShutterRimLocked{2, 88, 12, 2};
inline constexpr Sprite kTorch[3] = {{16, 88, 7, 14}, {25, 88, 7, 14}, {34, 88, 7, 14}};

namespace palette {
inline constexpr Rgba kOutline{13, 11, 20, 255};
inline constexpr Rgba kNight{28, 26, 46, 255};
inline constexpr Rgba kShade{43, 42, 69, 255};
inline constexpr Rgba kStoneDark{61, 61, 92, 255};
inline constexpr Rgba kStone{90, 90, 125, 255};
inline constexpr Rgba kStoneLight{133, 133, 166, 255};
inline constexpr Rgba kSilver{194, 194, 214, 255};
inline constexpr Rgba kWhite{244, 244, 248, 255};
inline constexpr Rgba kMossDark{47, 94, 58, 255};
inline constexpr Rgba kMoss{95, 160, 78, 255};
inline constexpr Rgba kMossLight{168, 214, 114, 255};
inline constexpr Rgba kWoodDark{107, 68, 38, 255};
inline constexpr Rgba kWood{168, 112, 60, 255};
inline constexpr Rgba kBrass{242, 193, 78, 255};
inline constexpr Rgba kOrange{224, 120, 47, 255};
inline constexpr Rgba kRedDark{140, 42, 60, 255};
inline constexpr Rgba kRed{224, 74, 90, 255};
inline constexpr Rgba kTeal{63, 184, 201, 255};
inline constexpr Rgba kTealLight{138, 230, 224, 255};
inline constexpr Rgba kNavy{36, 82, 122, 255};
inline constexpr Rgba kSkin{240, 200, 160, 255};
inline constexpr Rgba kPurpleDark{110, 52, 140, 255};
inline constexpr Rgba kPurple{192, 102, 224, 255};
inline constexpr Rgba kPink{255, 110, 160, 255};
}  // namespace palette

}  // namespace sideview::atlas

namespace sideview::tileset {

// 타일셋(Assets/tileset.png)의 타일. x·y·w·h 는 그림 사각형(칸 왼쪽 위부터)이고 id 는 LDtk 타일 번호(열 + 행 × kColumns)다
struct Tile {
    int x;
    int y;
    int w;
    int h;
    int id;
};

inline constexpr int kWidth = 320;
inline constexpr int kHeight = 60;
inline constexpr int kTileSize = 16;
inline constexpr int kColumns = 16;
inline constexpr int kPadding = 2;
inline constexpr int kSpacing = 4;

inline constexpr Tile kStone[32] = {{2, 2, 16, 16, 0}, {22, 2, 16, 16, 1}, {42, 2, 16, 16, 2}, {62, 2, 16, 16, 3}, {82, 2, 16, 16, 4}, {102, 2, 16, 16, 5}, {122, 2, 16, 16, 6}, {142, 2, 16, 16, 7}, {162, 2, 16, 16, 8}, {182, 2, 16, 16, 9}, {202, 2, 16, 16, 10}, {222, 2, 16, 16, 11}, {242, 2, 16, 16, 12}, {262, 2, 16, 16, 13}, {282, 2, 16, 16, 14}, {302, 2, 16, 16, 15}, {2, 22, 16, 16, 16}, {22, 22, 16, 16, 17}, {42, 22, 16, 16, 18}, {62, 22, 16, 16, 19}, {82, 22, 16, 16, 20}, {102, 22, 16, 16, 21}, {122, 22, 16, 16, 22}, {142, 22, 16, 16, 23}, {162, 22, 16, 16, 24}, {182, 22, 16, 16, 25}, {202, 22, 16, 16, 26}, {222, 22, 16, 16, 27}, {242, 22, 16, 16, 28}, {262, 22, 16, 16, 29}, {282, 22, 16, 16, 30}, {302, 22, 16, 16, 31}};
inline constexpr Tile kBack[3] = {{2, 42, 16, 16, 32}, {22, 42, 16, 16, 33}, {42, 42, 16, 16, 34}};
inline constexpr Tile kBackShadow{62, 42, 16, 4, 35};
inline constexpr Tile kPlatformLeft{82, 42, 16, 8, 36};
inline constexpr Tile kPlatformMid{102, 42, 16, 8, 37};
inline constexpr Tile kPlatformRight{122, 42, 16, 8, 38};

}  // namespace sideview::tileset
