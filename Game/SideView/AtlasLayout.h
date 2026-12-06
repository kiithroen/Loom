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
inline constexpr int kHeight = 142;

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
inline constexpr Sprite kStone[32] = {{198, 62, 16, 16}, {216, 62, 16, 16}, {234, 62, 16, 16}, {2, 88, 16, 16}, {20, 88, 16, 16}, {38, 88, 16, 16}, {56, 88, 16, 16}, {74, 88, 16, 16}, {92, 88, 16, 16}, {110, 88, 16, 16}, {128, 88, 16, 16}, {146, 88, 16, 16}, {164, 88, 16, 16}, {182, 88, 16, 16}, {200, 88, 16, 16}, {218, 88, 16, 16}, {236, 88, 16, 16}, {2, 106, 16, 16}, {20, 106, 16, 16}, {38, 106, 16, 16}, {56, 106, 16, 16}, {74, 106, 16, 16}, {92, 106, 16, 16}, {110, 106, 16, 16}, {128, 106, 16, 16}, {146, 106, 16, 16}, {164, 106, 16, 16}, {182, 106, 16, 16}, {200, 106, 16, 16}, {218, 106, 16, 16}, {236, 106, 16, 16}, {2, 124, 16, 16}};
inline constexpr Sprite kBack[3] = {{20, 124, 16, 16}, {38, 124, 16, 16}, {56, 124, 16, 16}};
inline constexpr Sprite kBackShadow{74, 124, 16, 4};
inline constexpr Sprite kPlatformLeft{92, 124, 16, 8};
inline constexpr Sprite kPlatformMid{110, 124, 16, 8};
inline constexpr Sprite kPlatformRight{128, 124, 16, 8};
inline constexpr Sprite kDoorPost{146, 124, 3, 16};
inline constexpr Sprite kShutter{151, 124, 12, 4};
inline constexpr Sprite kShutterLocked{165, 124, 12, 4};
inline constexpr Sprite kShutterRim{179, 124, 12, 2};
inline constexpr Sprite kShutterRimLocked{193, 124, 12, 2};
inline constexpr Sprite kTorch[3] = {{207, 124, 7, 14}, {216, 124, 7, 14}, {225, 124, 7, 14}};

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
