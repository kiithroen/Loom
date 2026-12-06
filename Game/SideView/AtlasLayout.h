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
inline constexpr int kHeight = 172;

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
inline constexpr Sprite kStone[32] = {{200, 64, 16, 16}, {222, 64, 16, 16}, {4, 90, 16, 16}, {26, 90, 16, 16}, {48, 90, 16, 16}, {70, 90, 16, 16}, {92, 90, 16, 16}, {114, 90, 16, 16}, {136, 90, 16, 16}, {158, 90, 16, 16}, {180, 90, 16, 16}, {202, 90, 16, 16}, {224, 90, 16, 16}, {4, 112, 16, 16}, {26, 112, 16, 16}, {48, 112, 16, 16}, {70, 112, 16, 16}, {92, 112, 16, 16}, {114, 112, 16, 16}, {136, 112, 16, 16}, {158, 112, 16, 16}, {180, 112, 16, 16}, {202, 112, 16, 16}, {224, 112, 16, 16}, {4, 134, 16, 16}, {26, 134, 16, 16}, {48, 134, 16, 16}, {70, 134, 16, 16}, {92, 134, 16, 16}, {114, 134, 16, 16}, {136, 134, 16, 16}, {158, 134, 16, 16}};
inline constexpr Sprite kBack[3] = {{178, 132, 16, 16}, {196, 132, 16, 16}, {214, 132, 16, 16}};
inline constexpr Sprite kBackShadow{232, 132, 16, 4};
inline constexpr Sprite kPlatformLeft{4, 156, 16, 8};
inline constexpr Sprite kPlatformMid{26, 156, 16, 8};
inline constexpr Sprite kPlatformRight{48, 156, 16, 8};
inline constexpr Sprite kDoorPost{68, 154, 3, 16};
inline constexpr Sprite kShutter{73, 154, 12, 4};
inline constexpr Sprite kShutterLocked{87, 154, 12, 4};
inline constexpr Sprite kShutterRim{101, 154, 12, 2};
inline constexpr Sprite kShutterRimLocked{115, 154, 12, 2};
inline constexpr Sprite kTorch[3] = {{129, 154, 7, 14}, {138, 154, 7, 14}, {147, 154, 7, 14}};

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
