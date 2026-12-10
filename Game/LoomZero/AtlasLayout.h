// 생성 파일이다. Tools/generate_loomzero_atlas.py 가 만들고 손으로 고치지 않는다
#pragma once

namespace loomzero::atlas {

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
inline constexpr int kHeight = 234;

inline constexpr Sprite kShot[2] = {{2, 2, 14, 5}, {18, 2, 14, 5}};
inline constexpr Sprite kChargedShot[2] = {{34, 2, 27, 19}, {63, 2, 27, 19}};
inline constexpr Sprite kEnemyShot[2] = {{92, 2, 15, 15}, {109, 2, 15, 15}};
inline constexpr Sprite kHardShot[2] = {{126, 2, 21, 21}, {149, 2, 21, 21}};
inline constexpr Sprite kExplosion[5] = {{172, 2, 41, 41}, {2, 45, 41, 41}, {45, 45, 41, 41}, {88, 45, 41, 41}, {131, 45, 41, 41}};
inline constexpr Sprite kSpark[2] = {{174, 45, 5, 5}, {181, 45, 5, 5}};
inline constexpr Sprite kMuzzle[3] = {{188, 45, 11, 11}, {201, 45, 11, 11}, {214, 45, 11, 11}};
inline constexpr Sprite kChargedMuzzle[3] = {{227, 45, 22, 19}, {2, 88, 22, 19}, {26, 88, 22, 19}};
inline constexpr Sprite kShotTrail[2] = {{50, 88, 17, 5}, {69, 88, 17, 5}};
inline constexpr Sprite kChargedTrail[2] = {{88, 88, 27, 9}, {117, 88, 27, 9}};
inline constexpr Sprite kSaberHit[3] = {{146, 88, 33, 19}, {181, 88, 33, 19}, {216, 88, 33, 19}};
inline constexpr Sprite kShotHit[3] = {{2, 109, 15, 15}, {19, 109, 15, 15}, {36, 109, 15, 15}};
inline constexpr Sprite kChargedHit[3] = {{53, 109, 27, 27}, {82, 109, 27, 27}, {111, 109, 27, 27}};
inline constexpr Sprite kDeflectHit[3] = {{140, 109, 13, 13}, {155, 109, 13, 13}, {170, 109, 13, 13}};
inline constexpr Sprite kDashDust[3] = {{185, 109, 29, 15}, {216, 109, 29, 15}, {2, 138, 29, 15}};
inline constexpr Sprite kLandDust[3] = {{33, 138, 47, 12}, {82, 138, 47, 12}, {131, 138, 47, 12}};
inline constexpr Sprite kWallKickDust[3] = {{180, 138, 19, 22}, {201, 138, 19, 22}, {222, 138, 19, 22}};
inline constexpr Sprite kWallSpark[3] = {{243, 138, 9, 9}, {2, 162, 9, 9}, {13, 162, 9, 9}};
inline constexpr Sprite kDoorPost{24, 162, 3, 16};
inline constexpr Sprite kShutter{29, 162, 12, 4};
inline constexpr Sprite kShutterLocked{43, 162, 12, 4};
inline constexpr Sprite kShutterRim{57, 162, 12, 2};
inline constexpr Sprite kShutterRimLocked{71, 162, 12, 2};
inline constexpr Sprite kTorch[3] = {{85, 162, 7, 14}, {94, 162, 7, 14}, {103, 162, 7, 14}};
inline constexpr Sprite kCutHit[3] = {{112, 162, 13, 13}, {127, 162, 13, 13}, {142, 162, 13, 13}};
inline constexpr Sprite kCrumbleLeft{159, 164, 16, 8};
inline constexpr Sprite kCrumbleMid{181, 164, 16, 8};
inline constexpr Sprite kCrumbleRight{203, 164, 16, 8};
inline constexpr Sprite kBreakableWall{225, 164, 16, 16};
inline constexpr Sprite kVoltOrb[2] = {{2, 184, 15, 15}, {19, 184, 15, 15}};
inline constexpr Sprite kVoltSpark[2] = {{36, 184, 15, 11}, {53, 184, 15, 11}};
inline constexpr Sprite kSteam[4] = {{70, 184, 17, 17}, {89, 184, 17, 17}, {108, 184, 17, 17}, {127, 184, 17, 17}};
inline constexpr Sprite kVoltChargedShot[2] = {{146, 184, 27, 19}, {175, 184, 27, 19}};
inline constexpr Sprite kVoltChargedTrail[2] = {{204, 184, 27, 9}, {2, 205, 27, 9}};
inline constexpr Sprite kVoltChargedMuzzle[3] = {{31, 205, 22, 19}, {55, 205, 22, 19}, {79, 205, 22, 19}};
inline constexpr Sprite kVoltChargedHit[3] = {{103, 205, 27, 27}, {132, 205, 27, 27}, {161, 205, 27, 27}};
inline constexpr Sprite kVoltChargeSpark{190, 205, 5, 5};
inline constexpr Sprite kVoltChip{197, 205, 9, 9};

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
inline constexpr Rgba kMint{120, 245, 160, 255};
inline constexpr Rgba kMintLight{225, 255, 230, 255};
inline constexpr Rgba kYellowLight{255, 238, 150, 255};
}  // namespace palette

}  // namespace loomzero::atlas

namespace loomzero::tileset {

// 타일셋(Assets/tileset.png)의 타일. x·y·w·h 는 그림 사각형(칸 왼쪽 위부터)이고 id 는 LDtk 타일 번호(열 + 행 × kColumns)다
struct Tile {
    int x;
    int y;
    int w;
    int h;
    int id;
};

inline constexpr int kWidth = 320;
inline constexpr int kHeight = 80;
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
inline constexpr Tile kSlopeUpRight{142, 42, 16, 16, 39};
inline constexpr Tile kSlopeUpLeft{162, 42, 16, 16, 40};
inline constexpr Tile kGentleUpRightLow{182, 42, 16, 16, 41};
inline constexpr Tile kGentleUpRightHigh{202, 42, 16, 16, 42};
inline constexpr Tile kGentleUpLeftLow{222, 42, 16, 16, 43};
inline constexpr Tile kGentleUpLeftHigh{242, 42, 16, 16, 44};
inline constexpr Tile kHalfBlock[4] = {{262, 42, 16, 16, 45}, {282, 42, 16, 16, 46}, {302, 42, 16, 16, 47}, {2, 62, 16, 16, 48}};
inline constexpr Tile kSpike[4] = {{22, 62, 16, 16, 49}, {42, 62, 16, 16, 50}, {62, 62, 16, 16, 51}, {82, 62, 16, 16, 52}};

}  // namespace loomzero::tileset
