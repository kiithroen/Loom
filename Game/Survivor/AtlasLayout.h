// 생성 파일이다. Tools/generate_survivor_atlas.py 를 고치고 다시 돌린다. 손으로 고치지 않는다
#pragma once

namespace survivor::atlas {

// 아틀라스 안의 사각형(픽셀). flashX < 0 이면 흰 실루엣 사본이 없다. 사본은 같은 크기다
struct Sprite {
    int x;
    int y;
    int w;
    int h;
    int flashX;
    int flashY;
};

struct Rgba {
    unsigned char r;
    unsigned char g;
    unsigned char b;
    unsigned char a;
};

inline constexpr int kWidth = 256;
inline constexpr int kHeight = 256;

inline constexpr Sprite kPlayerIdle = {199, 33, 16, 16, 216, 33};
inline constexpr Sprite kPlayerWalk[2] = {{233, 33, 16, 16, 17, 66}, {0, 66, 16, 16, 34, 66}};
inline constexpr Sprite kBat[2] = {{51, 66, 16, 16, 85, 66}, {68, 66, 16, 16, 102, 66}};
inline constexpr Sprite kZombie[2] = {{119, 66, 16, 16, 153, 66}, {136, 66, 16, 16, 170, 66}};
inline constexpr Sprite kBrute[2] = {{99, 33, 24, 24, 149, 33}, {124, 33, 24, 24, 174, 33}};
inline constexpr Sprite kKnight[2] = {{187, 66, 16, 16, 221, 66}, {204, 66, 16, 16, 238, 66}};
inline constexpr Sprite kKnightWindup = {0, 83, 16, 16, 17, 83};
inline constexpr Sprite kSkeleton[2] = {{34, 83, 16, 16, 68, 83}, {51, 83, 16, 16, 85, 83}};
inline constexpr Sprite kSkeletonThrow = {102, 83, 16, 16, 119, 83};
inline constexpr Sprite kLich[2] = {{0, 0, 32, 32, 66, 0}, {33, 0, 32, 32, 99, 0}};
inline constexpr Sprite kLichCast = {132, 0, 32, 32, 165, 0};
inline constexpr Sprite kLichRage[2] = {{198, 0, 32, 32, 33, 33}, {0, 33, 32, 32, 66, 33}};
inline constexpr Sprite kGemSmall[2] = {{204, 100, 8, 8, -1, -1}, {213, 100, 8, 8, -1, -1}};
inline constexpr Sprite kGemMid[2] = {{222, 100, 8, 8, -1, -1}, {231, 100, 8, 8, -1, -1}};
inline constexpr Sprite kGemLarge[2] = {{240, 100, 8, 8, -1, -1}, {0, 117, 8, 8, -1, -1}};
inline constexpr Sprite kChest[2] = {{136, 83, 16, 16, -1, -1}, {153, 83, 16, 16, -1, -1}};
inline constexpr Sprite kDeathPoof[3] = {{170, 83, 16, 16, -1, -1}, {187, 83, 16, 16, -1, -1}, {204, 83, 16, 16, -1, -1}};
inline constexpr Sprite kBoltH = {9, 117, 8, 8, -1, -1};
inline constexpr Sprite kBoltD = {18, 117, 8, 8, -1, -1};
inline constexpr Sprite kBoltV = {27, 117, 8, 8, -1, -1};
inline constexpr Sprite kBlade[4] = {{221, 83, 16, 16, -1, -1}, {238, 83, 16, 16, -1, -1}, {0, 100, 16, 16, -1, -1}, {17, 100, 16, 16, -1, -1}};
inline constexpr Sprite kBottle[4] = {{36, 117, 8, 8, -1, -1}, {45, 117, 8, 8, -1, -1}, {54, 117, 8, 8, -1, -1}, {63, 117, 8, 8, -1, -1}};
inline constexpr Sprite kShot[2] = {{72, 117, 8, 8, -1, -1}, {81, 117, 8, 8, -1, -1}};
inline constexpr Sprite kBoneShot[4] = {{90, 117, 8, 8, -1, -1}, {99, 117, 8, 8, -1, -1}, {108, 117, 8, 8, -1, -1}, {117, 117, 8, 8, -1, -1}};
inline constexpr Sprite kAuraRune[4] = {{126, 117, 8, 8, -1, -1}, {135, 117, 8, 8, -1, -1}, {144, 117, 8, 8, -1, -1}, {153, 117, 8, 8, -1, -1}};
inline constexpr Sprite kAuraMote[2] = {{99, 126, 4, 4, -1, -1}, {104, 126, 4, 4, -1, -1}};
inline constexpr Sprite kFlame[3] = {{34, 100, 16, 16, -1, -1}, {51, 100, 16, 16, -1, -1}, {68, 100, 16, 16, -1, -1}};
inline constexpr Sprite kFlameSmall[3] = {{162, 117, 8, 8, -1, -1}, {171, 117, 8, 8, -1, -1}, {180, 117, 8, 8, -1, -1}};
inline constexpr Sprite kScorch = {189, 117, 8, 8, -1, -1};
inline constexpr Sprite kBurstCore[3] = {{85, 100, 16, 16, -1, -1}, {102, 100, 16, 16, -1, -1}, {119, 100, 16, 16, -1, -1}};
inline constexpr Sprite kBurstPuff[3] = {{198, 117, 8, 8, -1, -1}, {207, 117, 8, 8, -1, -1}, {216, 117, 8, 8, -1, -1}};
inline constexpr Sprite kSlashH[2] = {{225, 117, 8, 8, -1, -1}, {234, 117, 8, 8, -1, -1}};
inline constexpr Sprite kSlashD[2] = {{243, 117, 8, 8, -1, -1}, {0, 126, 8, 8, -1, -1}};
inline constexpr Sprite kSlashV[2] = {{9, 126, 8, 8, -1, -1}, {18, 126, 8, 8, -1, -1}};
inline constexpr Sprite kTelegraph[2] = {{27, 126, 8, 8, -1, -1}, {36, 126, 8, 8, -1, -1}};
inline constexpr Sprite kGroundTile[4] = {{136, 100, 16, 16, -1, -1}, {153, 100, 16, 16, -1, -1}, {170, 100, 16, 16, -1, -1}, {187, 100, 16, 16, -1, -1}};
inline constexpr Sprite kGroundDecor[6] = {{45, 126, 8, 8, -1, -1}, {54, 126, 8, 8, -1, -1}, {63, 126, 8, 8, -1, -1}, {72, 126, 8, 8, -1, -1}, {81, 126, 8, 8, -1, -1}, {90, 126, 8, 8, -1, -1}};

namespace palette {
inline constexpr Rgba kInk = {13, 10, 20, 255};
inline constexpr Rgba kNight = {26, 22, 42, 255};
inline constexpr Rgba kGroundDark = {31, 40, 46, 255};
inline constexpr Rgba kGroundMid = {40, 53, 54, 255};
inline constexpr Rgba kGroundLight = {62, 84, 66, 255};
inline constexpr Rgba kBone = {214, 202, 170, 255};
inline constexpr Rgba kWhite = {245, 243, 235, 255};
inline constexpr Rgba kSkin = {226, 170, 128, 255};
inline constexpr Rgba kCloak = {70, 96, 176, 255};
inline constexpr Rgba kCloakDark = {40, 52, 110, 255};
inline constexpr Rgba kViolet = {140, 78, 184, 255};
inline constexpr Rgba kRot = {128, 164, 88, 255};
inline constexpr Rgba kRotDark = {72, 104, 60, 255};
inline constexpr Rgba kBlood = {178, 34, 52, 255};
inline constexpr Rgba kSteel = {138, 146, 170, 255};
inline constexpr Rgba kSteelDark = {70, 74, 100, 255};
inline constexpr Rgba kSoul = {72, 222, 190, 255};
inline constexpr Rgba kMagic = {140, 214, 255, 255};
inline constexpr Rgba kFire = {238, 118, 40, 255};
inline constexpr Rgba kEmber = {255, 214, 92, 255};
inline constexpr Rgba kGold = {214, 158, 44, 255};
inline constexpr Rgba kGemGreen = {96, 222, 104, 255};
inline constexpr Rgba kWood = {122, 78, 48, 255};
inline constexpr Rgba kPink = {240, 112, 190, 255};
}  // namespace palette

}  // namespace survivor::atlas
