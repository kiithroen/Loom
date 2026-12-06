// 생성 파일이다. Tools/generate_survivor_atlas.py 를 고치고 다시 돌린다. 손으로 고치지 않는다
#pragma once

namespace survivor::atlas {

// 아틀라스 안의 사각형(픽셀)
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
inline constexpr int kHeight = 256;

inline constexpr Sprite kPlayerIdle = {215, 0, 16, 16};
inline constexpr Sprite kPlayerWalk[2] = {{232, 0, 16, 16}, {0, 33, 16, 16}};
inline constexpr Sprite kBat[2] = {{17, 33, 16, 16}, {34, 33, 16, 16}};
inline constexpr Sprite kZombie[2] = {{51, 33, 16, 16}, {68, 33, 16, 16}};
inline constexpr Sprite kBrute[2] = {{165, 0, 24, 24}, {190, 0, 24, 24}};
inline constexpr Sprite kKnight[2] = {{85, 33, 16, 16}, {102, 33, 16, 16}};
inline constexpr Sprite kKnightWindup = {119, 33, 16, 16};
inline constexpr Sprite kSkeleton[2] = {{136, 33, 16, 16}, {153, 33, 16, 16}};
inline constexpr Sprite kSkeletonThrow = {170, 33, 16, 16};
inline constexpr Sprite kLich[2] = {{0, 0, 32, 32}, {33, 0, 32, 32}};
inline constexpr Sprite kLichCast = {66, 0, 32, 32};
inline constexpr Sprite kLichRage[2] = {{99, 0, 32, 32}, {132, 0, 32, 32}};
inline constexpr Sprite kGemSmall[2] = {{0, 67, 8, 8}, {9, 67, 8, 8}};
inline constexpr Sprite kGemMid[2] = {{18, 67, 8, 8}, {27, 67, 8, 8}};
inline constexpr Sprite kGemLarge[2] = {{36, 67, 8, 8}, {45, 67, 8, 8}};
inline constexpr Sprite kChest[2] = {{187, 33, 16, 16}, {204, 33, 16, 16}};
inline constexpr Sprite kDeathPoof[3] = {{221, 33, 16, 16}, {238, 33, 16, 16}, {0, 50, 16, 16}};
inline constexpr Sprite kBoltH = {54, 67, 8, 8};
inline constexpr Sprite kBoltD = {63, 67, 8, 8};
inline constexpr Sprite kBoltV = {72, 67, 8, 8};
inline constexpr Sprite kBlade[4] = {{17, 50, 16, 16}, {34, 50, 16, 16}, {51, 50, 16, 16}, {68, 50, 16, 16}};
inline constexpr Sprite kBottle[4] = {{81, 67, 8, 8}, {90, 67, 8, 8}, {99, 67, 8, 8}, {108, 67, 8, 8}};
inline constexpr Sprite kShot[2] = {{117, 67, 8, 8}, {126, 67, 8, 8}};
inline constexpr Sprite kBoneShot[4] = {{135, 67, 8, 8}, {144, 67, 8, 8}, {153, 67, 8, 8}, {162, 67, 8, 8}};
inline constexpr Sprite kAuraRune[4] = {{171, 67, 8, 8}, {180, 67, 8, 8}, {189, 67, 8, 8}, {198, 67, 8, 8}};
inline constexpr Sprite kAuraMote[2] = {{144, 76, 4, 4}, {149, 76, 4, 4}};
inline constexpr Sprite kFlame[3] = {{85, 50, 16, 16}, {102, 50, 16, 16}, {119, 50, 16, 16}};
inline constexpr Sprite kFlameSmall[3] = {{207, 67, 8, 8}, {216, 67, 8, 8}, {225, 67, 8, 8}};
inline constexpr Sprite kScorch = {234, 67, 8, 8};
inline constexpr Sprite kBurstCore[3] = {{136, 50, 16, 16}, {153, 50, 16, 16}, {170, 50, 16, 16}};
inline constexpr Sprite kBurstPuff[3] = {{243, 67, 8, 8}, {0, 76, 8, 8}, {9, 76, 8, 8}};
inline constexpr Sprite kSlashH[2] = {{18, 76, 8, 8}, {27, 76, 8, 8}};
inline constexpr Sprite kSlashD[2] = {{36, 76, 8, 8}, {45, 76, 8, 8}};
inline constexpr Sprite kSlashV[2] = {{54, 76, 8, 8}, {63, 76, 8, 8}};
inline constexpr Sprite kTelegraph[2] = {{72, 76, 8, 8}, {81, 76, 8, 8}};
inline constexpr Sprite kGroundTile[4] = {{187, 50, 16, 16}, {204, 50, 16, 16}, {221, 50, 16, 16}, {238, 50, 16, 16}};
inline constexpr Sprite kGroundDecor[6] = {{90, 76, 8, 8}, {99, 76, 8, 8}, {108, 76, 8, 8}, {117, 76, 8, 8}, {126, 76, 8, 8}, {135, 76, 8, 8}};

namespace palette {
inline constexpr Rgba kInk = {13, 10, 20, 255};
inline constexpr Rgba kNight = {26, 22, 42, 255};
inline constexpr Rgba kGroundDark = {17, 27, 34, 255};
inline constexpr Rgba kGroundMid = {23, 38, 39, 255};
inline constexpr Rgba kGroundLight = {37, 62, 42, 255};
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
