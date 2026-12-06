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
inline constexpr int kHeight = 232;
// 모든 스프라이트는 이만큼 아래에 흰 실루엣 사본이 있다
inline constexpr int kFlashOffsetY = 116;

inline constexpr Sprite kPlayerIdle[2] = {{0, 0, 16, 24}, {16, 0, 16, 24}};
inline constexpr Sprite kPlayerRun[4] = {{32, 0, 16, 24}, {48, 0, 16, 24}, {64, 0, 16, 24}, {80, 0, 16, 24}};
inline constexpr Sprite kPlayerJump{96, 0, 16, 24};
inline constexpr Sprite kPlayerFall{112, 0, 16, 24};
inline constexpr Sprite kPlayerWall{128, 0, 16, 24};
inline constexpr Sprite kPlayerDash{144, 0, 16, 24};
inline constexpr Sprite kPlayerSlide{160, 0, 20, 14};
inline constexpr Sprite kPlayerHurt{180, 0, 16, 24};
inline constexpr Sprite kWalker[2] = {{196, 0, 16, 16}, {212, 0, 16, 16}};
inline constexpr Sprite kTurretClosed{228, 0, 16, 16};
inline constexpr Sprite kTurretOpen{0, 24, 16, 16};
inline constexpr Sprite kBossWalk[2] = {{16, 24, 32, 32}, {48, 24, 32, 32}};
inline constexpr Sprite kBossAir{80, 24, 32, 32};
inline constexpr Sprite kBossGuard{112, 24, 32, 32};
inline constexpr Sprite kBossCracks{144, 24, 32, 32};
inline constexpr Sprite kShot[2] = {{176, 24, 8, 3}, {184, 24, 8, 3}};
inline constexpr Sprite kChargedShot[2] = {{192, 24, 16, 12}, {208, 24, 16, 12}};
inline constexpr Sprite kEnemyShot[2] = {{224, 24, 8, 8}, {232, 24, 8, 8}};
inline constexpr Sprite kExplosion[5] = {{0, 56, 24, 24}, {24, 56, 24, 24}, {48, 56, 24, 24}, {72, 56, 24, 24}, {96, 56, 24, 24}};
inline constexpr Sprite kSpark[2] = {{120, 56, 3, 3}, {123, 56, 3, 3}};
inline constexpr Sprite kStone[32] = {{126, 56, 16, 16}, {142, 56, 16, 16}, {158, 56, 16, 16}, {174, 56, 16, 16}, {190, 56, 16, 16}, {206, 56, 16, 16}, {222, 56, 16, 16}, {238, 56, 16, 16}, {0, 80, 16, 16}, {16, 80, 16, 16}, {32, 80, 16, 16}, {48, 80, 16, 16}, {64, 80, 16, 16}, {80, 80, 16, 16}, {96, 80, 16, 16}, {112, 80, 16, 16}, {128, 80, 16, 16}, {144, 80, 16, 16}, {160, 80, 16, 16}, {176, 80, 16, 16}, {192, 80, 16, 16}, {208, 80, 16, 16}, {224, 80, 16, 16}, {240, 80, 16, 16}, {0, 96, 16, 16}, {16, 96, 16, 16}, {32, 96, 16, 16}, {48, 96, 16, 16}, {64, 96, 16, 16}, {80, 96, 16, 16}, {96, 96, 16, 16}, {112, 96, 16, 16}};
inline constexpr Sprite kBack[3] = {{128, 96, 16, 16}, {144, 96, 16, 16}, {160, 96, 16, 16}};
inline constexpr Sprite kBackShadow{176, 96, 16, 4};
inline constexpr Sprite kPlatformLeft{192, 96, 16, 8};
inline constexpr Sprite kPlatformMid{208, 96, 16, 8};
inline constexpr Sprite kPlatformRight{224, 96, 16, 8};
inline constexpr Sprite kDoorPost{240, 96, 3, 16};
inline constexpr Sprite kShutter{243, 96, 12, 4};
inline constexpr Sprite kShutterLocked{0, 112, 12, 4};
inline constexpr Sprite kShutterRim{12, 112, 12, 2};
inline constexpr Sprite kShutterRimLocked{24, 112, 12, 2};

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
