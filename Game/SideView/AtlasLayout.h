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
inline constexpr int kHeight = 135;

inline constexpr Sprite kPlayerIdle[2] = {{1, 1, 16, 24}, {18, 1, 16, 24}};
inline constexpr Sprite kPlayerRun[4] = {{35, 1, 16, 24}, {52, 1, 16, 24}, {69, 1, 16, 24}, {86, 1, 16, 24}};
inline constexpr Sprite kPlayerJump{103, 1, 16, 24};
inline constexpr Sprite kPlayerFall{120, 1, 16, 24};
inline constexpr Sprite kPlayerWall{137, 1, 16, 24};
inline constexpr Sprite kPlayerDash{154, 1, 16, 24};
inline constexpr Sprite kPlayerSlide{171, 1, 20, 14};
inline constexpr Sprite kPlayerHurt{192, 1, 16, 24};
inline constexpr Sprite kWalker[2] = {{209, 1, 16, 16}, {226, 1, 16, 16}};
inline constexpr Sprite kTurretClosed{1, 26, 16, 16};
inline constexpr Sprite kTurretOpen{18, 26, 16, 16};
inline constexpr Sprite kBossWalk[2] = {{35, 26, 32, 32}, {68, 26, 32, 32}};
inline constexpr Sprite kBossAir{101, 26, 32, 32};
inline constexpr Sprite kBossGuard{134, 26, 32, 32};
inline constexpr Sprite kBossCracks{167, 26, 32, 32};
inline constexpr Sprite kShot[2] = {{200, 26, 8, 3}, {209, 26, 8, 3}};
inline constexpr Sprite kChargedShot[2] = {{218, 26, 16, 12}, {235, 26, 16, 12}};
inline constexpr Sprite kEnemyShot[2] = {{1, 59, 8, 8}, {10, 59, 8, 8}};
inline constexpr Sprite kExplosion[5] = {{19, 59, 24, 24}, {44, 59, 24, 24}, {69, 59, 24, 24}, {94, 59, 24, 24}, {119, 59, 24, 24}};
inline constexpr Sprite kSpark[2] = {{144, 59, 3, 3}, {148, 59, 3, 3}};
inline constexpr Sprite kStone[32] = {{152, 59, 16, 16}, {169, 59, 16, 16}, {186, 59, 16, 16}, {203, 59, 16, 16}, {220, 59, 16, 16}, {237, 59, 16, 16}, {1, 84, 16, 16}, {18, 84, 16, 16}, {35, 84, 16, 16}, {52, 84, 16, 16}, {69, 84, 16, 16}, {86, 84, 16, 16}, {103, 84, 16, 16}, {120, 84, 16, 16}, {137, 84, 16, 16}, {154, 84, 16, 16}, {171, 84, 16, 16}, {188, 84, 16, 16}, {205, 84, 16, 16}, {222, 84, 16, 16}, {239, 84, 16, 16}, {1, 101, 16, 16}, {18, 101, 16, 16}, {35, 101, 16, 16}, {52, 101, 16, 16}, {69, 101, 16, 16}, {86, 101, 16, 16}, {103, 101, 16, 16}, {120, 101, 16, 16}, {137, 101, 16, 16}, {154, 101, 16, 16}, {171, 101, 16, 16}};
inline constexpr Sprite kBack[3] = {{188, 101, 16, 16}, {205, 101, 16, 16}, {222, 101, 16, 16}};
inline constexpr Sprite kBackShadow{239, 101, 16, 4};
inline constexpr Sprite kPlatformLeft{1, 118, 16, 8};
inline constexpr Sprite kPlatformMid{18, 118, 16, 8};
inline constexpr Sprite kPlatformRight{35, 118, 16, 8};
inline constexpr Sprite kDoorPost{52, 118, 3, 16};
inline constexpr Sprite kShutter{56, 118, 12, 4};
inline constexpr Sprite kShutterLocked{69, 118, 12, 4};
inline constexpr Sprite kShutterRim{82, 118, 12, 2};
inline constexpr Sprite kShutterRimLocked{95, 118, 12, 2};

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
