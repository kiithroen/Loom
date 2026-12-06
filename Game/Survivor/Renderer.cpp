#include "Renderer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

#include "Art.h"
#include "Framework/ErrorStrip.h"
#include "Framework/Profiler.h"
#include "Framework/SceneShader.h"
#include "Framework/WorldSpace.h"
#include "Tuning.h"
#include "raylib.h"

namespace survivor {

namespace {

constexpr int kFont = 10;

// 걷기·날갯짓 한 프레임의 틱
constexpr int kWalkFrameTicks = 8;
// 반짝이는 픽업(보석·상자) 한 프레임의 틱
constexpr int kGlintFrameTicks = 16;
// 빠르게 도는 투사체(칼날·병)·불꽃 한 프레임의 틱
constexpr int kSpinFrameTicks = 3;
constexpr int kFlameFrameTicks = 5;
// 바닥 무늬 칸 크기(픽셀)와 장식이 놓이는 비율(칸 n 개에 하나)
constexpr int kGroundTile = 16;
constexpr uint32_t kDecorChance = 13;
// 예고 불똥 수, 몸에서 떨어진 거리, 도는 각속도(초당 라디안)
constexpr int kTelegraphSparks = 8;
constexpr float kTelegraphGap = 5.0f;
constexpr float kTelegraphSpin = 3.0f;
// 오라 티끌·룬이 도는 각속도(초당 라디안)
constexpr float kAuraMoteSpin = 0.6f;
constexpr float kAuraRuneSpin = 1.2f;
// 개체 적의 가로 속도(초당 픽셀)가 이보다 작으면 스스로 움직이지 않는 것으로 보고 플레이어 쪽을 본다
constexpr float kFacingMinSpeed = 0.6f;
// 베기 호가 사라져 가는 그림으로 바뀌는 남은 틱
constexpr int kSlashFadeTicks = 4;
// 원거리 적이 쏜 뒤 던지는 자세로 그리는 틱
constexpr int kThrowPoseTicks = 10;
// 범위 효과 조각 사이 간격(원 둘레 픽셀)
constexpr float kRuneSpacing = 14.0f;
constexpr float kPuffSpacing = 9.0f;
constexpr float kStreakSpacing = 6.0f;
// 범위 효과 넓이당 조각 수(픽셀² 하나당)
constexpr float kMotesPerArea = 1.0f / 200.0f;
constexpr float kFlamesPerArea = 1.0f / 110.0f;
constexpr float kSmallFlamesPerArea = 1.0f / 70.0f;
constexpr float kGoldenAngle = 2.39996323f;
constexpr float kTau = 6.2831853f;

// 빛나는 효과의 머티리얼 밝기(알베도 배율). 1.0 을 넘은 픽셀이 블룸으로 번진다. 모양마다 하나다
constexpr float kLookBrightness[] = {
    2.0f,  // Bolt
    1.0f,  // Blade
    1.4f,  // Aura
    1.5f,  // Flame
    1.5f,  // Slash
    1.0f,  // Bottle
    2.0f,  // Burst
    1.8f,  // Shot
    1.0f,  // Bone
};
static_assert(std::size(kLookBrightness) == static_cast<size_t>(HitboxLook::Count));
constexpr float kTelegraphBrightness = 2.0f;
// 덮는 판·흐린 글자의 알파. 블렌딩이 선형 공간이라 sRGB 공간에서 섞던 때와 같은 어둡기·흐림을 내는 값이다
constexpr float kBannerBackAlpha = 0.87f;
constexpr float kChoiceBackAlpha = 0.9f;
constexpr float kResultBackAlpha = 0.95f;
constexpr float kSkillTextAlpha = 0.72f;
constexpr float kBossBarFrameAlpha = 0.37f;
constexpr float kBottomStripAlpha = 0.99f;

constexpr Color kHudBack = ToColor(atlas::palette::kInk);
constexpr Color kHudText = ToColor(atlas::palette::kWhite);
constexpr Color kXpBack = ToColor(atlas::palette::kNight);
constexpr Color kXpFill = ToColor(atlas::palette::kMagic);
constexpr Color kError = ToColor(atlas::palette::kBlood);
constexpr Color kHpBack = ToColor(atlas::palette::kInk);
constexpr Color kHpFill = ToColor(atlas::palette::kGemGreen);

// 캔버스 왼쪽 위에 오는 월드 정수 픽셀(raylib 의 Camera 와 이름이 겹치지 않게 한다). 그릴 자리는 framework::ToScreen 이다
struct FieldView {
    int x = 0;
    int y = 0;
};

// 플레이어를 필드(HUD 아래) 가운데에 둔다
FieldView MakeView(const Player& player) {
    const float centerY = kHudHeight + (kVirtualHeight - kHudHeight) / 2.0f;
    return {framework::SnapToPixel(player.x - kVirtualWidth / 2.0f), framework::SnapToPixel(player.y - centerY)};
}

// 컬링용. 월드 좌표에서 카메라를 뺀 실수 화면 좌표로 본다
bool OnScreen(float sx, float sy, float margin) {
    return sx > -margin && sx < kVirtualWidth + margin && sy > kHudHeight - margin && sy < kVirtualHeight + margin;
}

// 그림 가운데에서 잰 상대 오프셋·길이의 반올림(0 을 두고 대칭). 월드 좌표는 framework::ToScreen 으로 바꾼다
int Round(float v) { return static_cast<int>(std::lround(v)); }

// 월드 칸 좌표의 그리기용 해시. 바닥 변형·장식을 카메라와 상관없이 칸마다 고정한다
uint32_t CellHash(int x, int y) {
    uint32_t h = static_cast<uint32_t>(x) * 0x8da6b343u ^ static_cast<uint32_t>(y) * 0xd8163841u;
    h ^= h >> 13;
    h *= 0x5bd1e995u;
    h ^= h >> 15;
    return h;
}

template <size_t N>
const atlas::Sprite& Frame(const atlas::Sprite (&frames)[N], int64_t index) {
    return frames[static_cast<size_t>(((index % static_cast<int64_t>(N)) + static_cast<int64_t>(N)) % static_cast<int64_t>(N))];
}

// 방향 그림 셋(H 오른쪽, D 오른쪽 위, V 위)과 뒤집기로 여덟 방향을 만든다. dy 는 화면 아래가 양수다
struct DirSprite {
    const atlas::Sprite* sprite;
    bool flipX;
    bool flipY;
};

DirSprite PickDirection(float dx, float dy, const atlas::Sprite& h, const atlas::Sprite& d, const atlas::Sprite& v) {
    const float angle = std::atan2(-dy, dx);
    const int octant = ((static_cast<int>(std::lround(angle / (kTau / 8.0f))) % 8) + 8) % 8;
    switch (octant) {
        case 0: return {&h, false, false};
        case 1: return {&d, false, false};
        case 2: return {&v, false, false};
        case 3: return {&d, true, false};
        case 4: return {&h, true, false};
        case 5: return {&d, true, true};
        case 6: return {&v, false, true};
        default: return {&d, false, true};
    }
}

// 적 종류마다 쓰는 그림. 종류 표 이름으로 고르므로 표 순서가 바뀌어도 맞는다
struct EnemyArt {
    const atlas::Sprite* walk = atlas::kZombie;
    const atlas::Sprite* warn = nullptr;  // 예고 중(개체 적)
    const atlas::Sprite* rage = nullptr;  // 체력이 반 아래(보스)
    const atlas::Sprite* attack = nullptr;  // 원거리 공격(종류 표 ranged)을 쏜 직후
};

const EnemyArt& ArtForKind(int kind) {
    static const std::array<EnemyArt, kEnemyKinds.size()> table = [] {
        std::array<EnemyArt, kEnemyKinds.size()> out{};
        for (size_t i = 0; i < kEnemyKinds.size(); ++i) {
            const std::string_view name = kEnemyKinds[i].name;
            if (name == "Bat") {
                out[i].walk = atlas::kBat;
            } else if (name == "Brute") {
                out[i].walk = atlas::kBrute;
            } else if (name == "Knight") {
                out[i].walk = atlas::kKnight;
                out[i].warn = &atlas::kKnightWindup;
            } else if (name == "Lich") {
                out[i].walk = atlas::kLich;
                out[i].warn = &atlas::kLichCast;
                out[i].rage = atlas::kLichRage;
            } else if (name == "Skeleton") {
                out[i].walk = atlas::kSkeleton;
                out[i].attack = &atlas::kSkeletonThrow;
            }
        }
        return out;
    }();
    return table[static_cast<size_t>(std::clamp(kind, 0, static_cast<int>(kEnemyKinds.size()) - 1))];
}

void UseBrightness(float k) {
    framework::SpriteMaterial material;
    material.brightness = k;
    framework::SetSpriteMaterial(material);
}

void DrawGround(const SpriteSheet& art, const FieldView& cam) {
    framework::ClearCanvas(ToColor(atlas::palette::kNight));
    const int tx0 = framework::WorldToTile(static_cast<float>(cam.x), kGroundTile);
    const int ty0 = framework::WorldToTile(static_cast<float>(cam.y + kHudHeight), kGroundTile);
    const int tx1 = framework::WorldToTile(static_cast<float>(cam.x + kVirtualWidth), kGroundTile);
    const int ty1 = framework::WorldToTile(static_cast<float>(cam.y + kVirtualHeight), kGroundTile);
    for (int ty = ty0; ty <= ty1; ++ty) {
        for (int tx = tx0; tx <= tx1; ++tx) {
            const uint32_t h = CellHash(tx, ty);
            const int sx = framework::ToScreen(framework::TileOrigin(tx, kGroundTile), cam.x);
            const int sy = framework::ToScreen(framework::TileOrigin(ty, kGroundTile), cam.y);
            art.Draw(Frame(atlas::kGroundTile, h), sx + kGroundTile / 2, sy + kGroundTile / 2);
            if ((h >> 8) % kDecorChance == 0) {
                const int ox = static_cast<int>((h >> 16) & 7u);
                const int oy = static_cast<int>((h >> 19) & 7u);
                art.Draw(Frame(atlas::kGroundDecor, h >> 22), sx + 4 + ox, sy + 4 + oy);
            }
        }
    }
}

void DrawGems(const World& world, const SpriteSheet& art, const FieldView& cam) {
    const int64_t glint = world.TickCount() / kGlintFrameTicks;
    int index = 0;
    for (const Gem& g : world.Gems()) {
        const float sx = g.x - cam.x;
        const float sy = g.y - cam.y;
        ++index;
        if (!OnScreen(sx, sy, 4.0f)) {
            continue;
        }
        const atlas::Sprite* frames = g.value <= 1 ? atlas::kGemSmall : (g.value <= 4 ? atlas::kGemMid : atlas::kGemLarge);
        art.Draw(frames[(glint + index) % 2], framework::ToScreen(g.x, cam.x), framework::ToScreen(g.y, cam.y));
    }
}

void DrawEffects(const World& world, const SpriteSheet& art, const FieldView& cam) {
    const int full = std::max(1, kTuning.deathFxTicks);
    constexpr int kFrames = static_cast<int>(std::size(atlas::kDeathPoof));
    for (const Effect& e : world.Effects()) {
        const float sx = e.x - cam.x;
        const float sy = e.y - cam.y;
        if (!OnScreen(sx, sy, 8.0f)) {
            continue;
        }
        const int elapsed = std::clamp(full - e.ticks, 0, full - 1);
        art.Draw(atlas::kDeathPoof[elapsed * kFrames / full], framework::ToScreen(e.x, cam.x),
                 framework::ToScreen(e.y, cam.y));
    }
}

void DrawChests(const World& world, const SpriteSheet& art, const FieldView& cam) {
    const int64_t glint = world.TickCount() / kGlintFrameTicks;
    for (const Chest& c : world.Chests()) {
        const float sx = c.x - cam.x;
        const float sy = c.y - cam.y;
        if (!OnScreen(sx, sy, 10.0f)) {
            continue;
        }
        art.Draw(Frame(atlas::kChest, glint), framework::ToScreen(c.x, cam.x), framework::ToScreen(c.y, cam.y));
    }
}

// 적은 화면 아래쪽(y 가 큰 쪽)일수록 나중에 그려 앞에 보이게 한다. 같은 y 는 테이블 순서다
void DrawEnemies(const World& world, const SpriteSheet& art, const FieldView& cam) {
    static std::vector<const Enemy*> order;
    order.clear();
    for (const Enemy& e : world.Enemies()) {
        if (OnScreen(e.x - cam.x, e.y - cam.y, 20.0f)) {
            order.push_back(&e);
        }
    }
    std::stable_sort(order.begin(), order.end(), [](const Enemy* a, const Enemy* b) { return a->y < b->y; });
    framework::Profiler::Instance().SetCounter("enemies drawn", static_cast<int64_t>(order.size()));
    const Player& p = world.PlayerState();
    const int64_t tick = world.TickCount();
    for (const Enemy* ep : order) {
        const Enemy& e = *ep;
        const int ix = framework::ToScreen(e.x, cam.x);
        const int iy = framework::ToScreen(e.y, cam.y);
        const EnemyArt& kindArt = ArtForKind(e.kind);
        const EnemyKindInfo& info = kEnemyKinds[static_cast<size_t>(e.kind)];
        const bool warning = e.scripted.warnTicks > 0;
        const bool raging = kindArt.rage != nullptr && e.hp * 2 < info.hp;
        const bool scriptless = e.brain != Brain::Scripted;
        const bool threw = scriptless && kindArt.attack != nullptr && info.ranged.range > 0.0f && e.attackPoseTicks > 0;
        // 멈춰 서는 거리 안의 군체 원거리 적은 걷지 않으므로 첫 프레임에 둔다
        const bool holding = e.brain == Brain::Swarm && info.ranged.holdDistance > 0.0f &&
                             std::hypot(p.x - e.x, p.y - e.y) <= info.ranged.holdDistance + 1.0f;
        const atlas::Sprite* sprite = &kindArt.walk[holding ? 0 : (tick / kWalkFrameTicks + e.id) % 2];
        if (warning && kindArt.warn != nullptr) {
            sprite = kindArt.warn;
        } else if (threw) {
            sprite = kindArt.attack;
        } else if (raging) {
            sprite = &kindArt.rage[(tick / kWalkFrameTicks + e.id) % 2];
        }
        // 개체 적이 스스로 움직이면 그 쪽을, 아니면 플레이어 쪽을 본다
        const bool movesItself = e.brain == Brain::Scripted && std::abs(e.scripted.moveX) > kFacingMinSpeed;
        const bool faceLeft = movesItself ? e.scripted.moveX < 0.0f : p.x < e.x;
        art.Draw(*sprite, ix, iy, faceLeft, false, e.flashTicks > 0);
    }
}

// 예고: 몸 둘레를 도는 경고 불똥. 빛나는 머티리얼로 모아 그리려고 적을 다 그린 뒤 따로 그린다(모든 적 위에 온다).
// 맞아 번쩍여도 보이도록 끄지 않는다
void DrawTelegraphs(const World& world, const SpriteSheet& art, const FieldView& cam) {
    const int64_t tick = world.TickCount();
    UseBrightness(kTelegraphBrightness);
    for (const Enemy& e : world.Enemies()) {
        if (e.scripted.warnTicks <= 0 || !OnScreen(e.x - cam.x, e.y - cam.y, 20.0f)) {
            continue;
        }
        const int ix = framework::ToScreen(e.x, cam.x);
        const int iy = framework::ToScreen(e.y, cam.y);
        const float r = e.radius + kTelegraphGap;
        for (int i = 0; i < kTelegraphSparks; ++i) {
            const float a = kTau * static_cast<float>(i) / kTelegraphSparks +
                            static_cast<float>(tick) * framework::PerTick(kTelegraphSpin);
            art.Draw(Frame(atlas::kTelegraph, tick / 4 + i), ix + Round(std::cos(a) * r), iy + Round(std::sin(a) * r));
        }
    }
    framework::ResetSpriteMaterial();
}

// 원 둘레에 조각 그림을 같은 간격으로 늘어놓는다. 조각 수는 둘레 길이로 정한다
template <typename DrawPiece>
void ForEachOnRing(float radius, float spacing, float phase, DrawPiece&& draw) {
    const int n = std::max(6, static_cast<int>(std::lround(kTau * radius / spacing)));
    for (int i = 0; i < n; ++i) {
        const float a = phase + kTau * static_cast<float>(i) / static_cast<float>(n);
        draw(i, std::cos(a) * radius, std::sin(a) * radius, a);
    }
}

// 원판 안에 조각을 황금각 나선으로 고르게 흩뿌린다. 조각 수는 넓이로 정한다
template <typename DrawPiece>
void ForEachInDisc(float radius, float perArea, float phase, DrawPiece&& draw) {
    const int n = std::max(1, static_cast<int>(std::lround(3.14159265f * radius * radius * perArea)));
    for (int i = 0; i < n; ++i) {
        const float rr = radius * std::sqrt((static_cast<float>(i) + 0.5f) / static_cast<float>(n));
        const float a = phase + kGoldenAngle * static_cast<float>(i);
        draw(i, std::cos(a) * rr, std::sin(a) * rr);
    }
}

void DrawHitbox(const Hitbox& h, const World& world, const SpriteSheet& art, const FieldView& cam) {
    const float sx = h.x - cam.x;
    const float sy = h.y - cam.y;
    if (!OnScreen(sx, sy, h.radius + 8.0f)) {
        return;
    }
    const int ix = framework::ToScreen(h.x, cam.x);
    const int iy = framework::ToScreen(h.y, cam.y);
    const int64_t tick = world.TickCount();
    const float seed = static_cast<float>(h.id) * kGoldenAngle;
    switch (h.look) {
        case HitboxLook::Bolt: {
            const DirSprite d = PickDirection(h.vx, h.vy, atlas::kBoltH, atlas::kBoltD, atlas::kBoltV);
            art.Draw(*d.sprite, ix, iy, d.flipX, d.flipY);
            break;
        }
        case HitboxLook::Blade:
            art.Draw(Frame(atlas::kBlade, tick / kSpinFrameTicks), ix, iy);
            break;
        case HitboxLook::Bottle:
            art.Draw(Frame(atlas::kBottle, tick / kSpinFrameTicks + h.id), ix, iy);
            break;
        case HitboxLook::Shot:
            art.Draw(Frame(atlas::kShot, tick / 6 + h.id), ix, iy);
            break;
        case HitboxLook::Bone:
            art.Draw(Frame(atlas::kBoneShot, tick / kSpinFrameTicks + h.id), ix, iy);
            break;
        case HitboxLook::Aura: {
            ForEachInDisc(h.radius * 0.9f, kMotesPerArea, seed + static_cast<float>(tick) * framework::PerTick(kAuraMoteSpin),
                          [&](int i, float dx, float dy) {
                              art.Draw(Frame(atlas::kAuraMote, tick / 10 + i), ix + Round(dx), iy + Round(dy));
                          });
            ForEachOnRing(h.radius - 3.0f, kRuneSpacing, static_cast<float>(tick) * framework::PerTick(kAuraRuneSpin),
                          [&](int i, float dx, float dy, float) {
                              art.Draw(Frame(atlas::kAuraRune, tick / 6 + i), ix + Round(dx), iy + Round(dy));
                          });
            break;
        }
        case HitboxLook::Flame: {
            ForEachInDisc(h.radius * 0.9f, kSmallFlamesPerArea, seed, [&](int i, float dx, float dy) {
                const atlas::Sprite& s = i % 3 == 0 ? atlas::kScorch : Frame(atlas::kFlameSmall, tick / kFlameFrameTicks + i);
                art.Draw(s, ix + Round(dx), iy + Round(dy));
            });
            ForEachInDisc(h.radius * 0.6f, kFlamesPerArea, seed + 1.0f, [&](int i, float dx, float dy) {
                art.Draw(Frame(atlas::kFlame, tick / kFlameFrameTicks + i), ix + Round(dx), iy + Round(dy));
            });
            break;
        }
        case HitboxLook::Burst: {
            ForEachOnRing(h.radius * 0.85f, kPuffSpacing, seed, [&](int i, float dx, float dy, float) {
                art.Draw(Frame(atlas::kBurstPuff, tick / kSpinFrameTicks + i), ix + Round(dx), iy + Round(dy));
            });
            art.Draw(Frame(atlas::kBurstCore, tick / kSpinFrameTicks), ix, iy);
            break;
        }
        case HitboxLook::Slash: {
            // 플레이어 반대쪽으로 볼록한 반원 호를 칼바람 조각으로 잇는다. 조각 방향은 호의 접선이다
            const Player& p = world.PlayerState();
            float ax = h.x - p.x;
            float ay = h.y - p.y;
            const float len = std::sqrt(ax * ax + ay * ay);
            if (len < 0.01f) {
                ax = p.aimX;
                ay = p.aimY;
            } else {
                ax /= len;
                ay /= len;
            }
            const float base = std::atan2(ay, ax);
            const float arcR = h.radius * 0.75f;
            const int n = std::max(3, static_cast<int>(std::lround(3.14159265f * arcR / kStreakSpacing)));
            const int frame = h.ticks > kSlashFadeTicks ? 0 : 1;
            for (int i = 0; i < n; ++i) {
                const float t = static_cast<float>(i) / static_cast<float>(n - 1);
                const float a = base - kTau / 4.0f + t * (kTau / 2.0f);
                const DirSprite d = PickDirection(-std::sin(a), std::cos(a), atlas::kSlashH[frame], atlas::kSlashD[frame],
                                                  atlas::kSlashV[frame]);
                art.Draw(*d.sprite, ix + Round(std::cos(a) * arcR), iy + Round(std::sin(a) * arcR), d.flipX, d.flipY);
            }
            break;
        }
        case HitboxLook::Count:
            break;
    }
}

// 히트박스를 모양별로 모아 모양의 밝기로 그린다(머티리얼을 바꿀 때마다 배치가 끊긴다). 순서는 모양 순서, 같은 모양은 테이블 순서다
void DrawHitboxes(const World& world, const SpriteSheet& art, const FieldView& cam) {
    static std::array<std::vector<const Hitbox*>, static_cast<size_t>(HitboxLook::Count)> byLook;
    for (std::vector<const Hitbox*>& list : byLook) {
        list.clear();
    }
    for (const Hitbox& h : world.Hitboxes()) {
        const size_t look = static_cast<size_t>(h.look);
        if (look < byLook.size()) {
            byLook[look].push_back(&h);
        }
    }
    for (size_t look = 0; look < byLook.size(); ++look) {
        if (byLook[look].empty()) {
            continue;
        }
        UseBrightness(kLookBrightness[look]);
        for (const Hitbox* h : byLook[look]) {
            DrawHitbox(*h, world, art, cam);
        }
    }
    framework::ResetSpriteMaterial();
}

void DrawPlayer(const World& world, const SpriteSheet& art, const FieldView& cam) {
    const Player& p = world.PlayerState();
    const int sx = framework::ToScreen(p.x, cam.x);
    const int sy = framework::ToScreen(p.y, cam.y);
    const int64_t tick = world.TickCount();
    const bool blinkOff = p.invulnTicks > 0 && (tick / 3) % 2 == 0;
    if (!blinkOff) {
        const atlas::Sprite& sprite = p.moving ? Frame(atlas::kPlayerWalk, tick / kWalkFrameTicks) : atlas::kPlayerIdle;
        art.Draw(sprite, sx, sy, p.aimX < 0.0f);
    }
    const int maxHp = std::max(1, world.MaxHp());
    const float ratio = std::clamp(static_cast<float>(p.hp) / static_cast<float>(maxHp), 0.0f, 1.0f);
    const int barY = sy + atlas::kPlayerIdle.h / 2 + 1;
    DrawRectangle(sx - 8, barY, 16, 2, kHpBack);
    DrawRectangle(sx - 8, barY, Round(16.0f * ratio), 2, kHpFill);
}

std::string FormatTime(int64_t ticks) {
    const int64_t seconds = ticks / framework::kTickRate;
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%02d:%02d", static_cast<int>(seconds / 60), static_cast<int>(seconds % 60));
    return buf;
}

void DrawTextCentered(const std::string& text, int centerX, int y, Color color) {
    DrawText(text.c_str(), centerX - MeasureText(text.c_str(), kFont) / 2, y, kFont, color);
}

void DrawHud(const World& world) {
    const Player& p = world.PlayerState();
    DrawRectangle(0, 0, kVirtualWidth, kHudHeight, kHudBack);
    DrawRectangle(0, 0, kVirtualWidth, 3, kXpBack);
    const float ratio = std::clamp(static_cast<float>(p.xp) / static_cast<float>(std::max(1, world.XpToNext())), 0.0f, 1.0f);
    DrawRectangle(0, 0, static_cast<int>(std::lround(kVirtualWidth * ratio)), 3, kXpFill);

    const std::string level = "Lv " + std::to_string(p.level);
    const std::string kills = "Kills " + std::to_string(world.Kills());
    DrawText(level.c_str(), 3, 3, kFont, kHudText);
    DrawTextCentered(FormatTime(world.RunTicks()), kVirtualWidth / 2, 3, kHudText);
    DrawText(kills.c_str(), kVirtualWidth - 3 - MeasureText(kills.c_str(), kFont), 3, kFont, kHudText);

    // HUD 바로 아래 왼쪽에 가진 스킬을 한 줄씩 적는다. 아래쪽은 오류 줄이 쓴다
    constexpr int kMaxSkillLines = 8;
    const std::vector<Skill>& skills = world.Skills();
    const int lines = std::min<int>(kMaxSkillLines, static_cast<int>(skills.size()));
    for (int i = 0; i < lines; ++i) {
        const std::string line = skills[static_cast<size_t>(i)].name + " " + std::to_string(skills[static_cast<size_t>(i)].level);
        DrawText(line.c_str(), 3, kHudHeight + 3 + i * kFont, kFont, Fade(kHudText, kSkillTextAlpha));
    }

    // 보스가 살아 있으면 HUD 바로 아래 오른쪽에 체력 막대
    for (const Enemy& e : world.Enemies()) {
        const EnemyKindInfo& kind = kEnemyKinds[static_cast<size_t>(e.kind)];
        if (!kind.boss) {
            continue;
        }
        constexpr int kBarW = 120;
        const int x = kVirtualWidth - kBarW - 4;
        const int y = kHudHeight + 4;
        const float hp = std::clamp(static_cast<float>(e.hp) / static_cast<float>(std::max(1, kind.hp)), 0.0f, 1.0f);
        DrawText(kind.name, x - MeasureText(kind.name, kFont) - 4, y - 1, kFont, kHudText);
        DrawRectangle(x, y, kBarW, 6, kHpBack);
        DrawRectangle(x, y, static_cast<int>(std::lround(kBarW * hp)), 6, {200, 60, 200, 255});
        DrawRectangleLines(x, y, kBarW, 6, Fade(kHudText, kBossBarFrameAlpha));
        break;
    }
}

void DrawBanner(const World& world) {
    const Banner& banner = world.CurrentBanner();
    if (banner.ticks <= 0 || banner.text.empty()) {
        return;
    }
    const int w = MeasureText(banner.text.c_str(), kFont) + 16;
    const int y = kHudHeight + 30;
    DrawRectangle((kVirtualWidth - w) / 2, y - 4, w, kFont + 8, Fade(BLACK, kBannerBackAlpha));
    DrawTextCentered(banner.text, kVirtualWidth / 2, y, {255, 220, 90, 255});
}

void DrawChoicePanel(const World& world) {
    const framework::ChoicePrompt& choice = world.CurrentChoice();
    DrawRectangle(0, kHudHeight, kVirtualWidth, kVirtualHeight - kHudHeight, Fade(BLACK, kChoiceBackAlpha));
    DrawTextCentered("LEVEL UP", kVirtualWidth / 2, 24, {255, 220, 90, 255});

    constexpr int kBoxW = 220;
    constexpr int kBoxH = 28;
    constexpr int kBoxGap = 6;
    int y = 44;
    for (size_t i = 0; i < choice.options.size(); ++i) {
        const std::string& option = choice.options[i];
        if (option.empty()) {
            continue;
        }
        const size_t cut = option.find('\n');
        const std::string title = option.substr(0, cut);
        const std::string desc = cut == std::string::npos ? std::string() : option.substr(cut + 1);
        const bool selected = static_cast<int>(i) == choice.cursor;
        const int x = (kVirtualWidth - kBoxW) / 2;
        DrawRectangle(x, y, kBoxW, kBoxH, selected ? Color{50, 60, 100, 255} : Color{24, 26, 40, 255});
        DrawRectangleLines(x, y, kBoxW, kBoxH, selected ? Color{255, 220, 90, 255} : Color{80, 84, 110, 255});
        DrawText(title.c_str(), x + 6, y + 4, kFont, selected ? WHITE : Color{200, 200, 215, 255});
        DrawText(desc.c_str(), x + 6, y + 16, kFont, Color{150, 155, 175, 255});
        y += kBoxH + kBoxGap;
    }
    DrawTextCentered("Up/Down + A", kVirtualWidth / 2, kVirtualHeight - 14, Color{170, 170, 190, 255});
}

// 런 결과: 쓰러짐·클리어 제목, 시간·처치 수·레벨, 가진 스킬 두 줄
void DrawResult(const World& world) {
    DrawRectangle(0, kHudHeight, kVirtualWidth, kVirtualHeight - kHudHeight, Fade(BLACK, kResultBackAlpha));
    const int cx = kVirtualWidth / 2;
    const bool cleared = world.PlayerState().cleared;
    DrawTextCentered(cleared ? "CLEAR" : "GAME OVER", cx, 36, cleared ? Color{255, 220, 90, 255} : kError);
    DrawTextCentered("Time " + FormatTime(world.RunTicks()) + "   Kills " + std::to_string(world.Kills()) + "   Lv " +
                         std::to_string(world.PlayerState().level),
                     cx, 58, kHudText);
    std::string lines[2];
    int line = 0;
    for (const Skill& skill : world.Skills()) {
        std::string item = skill.name + " " + std::to_string(skill.level);
        std::string& target = lines[line];
        const std::string next = target.empty() ? item : target + "  " + item;
        if (MeasureText(next.c_str(), kFont) > kVirtualWidth - 16 && !target.empty() && line == 0) {
            line = 1;
            lines[1] = item;
            continue;
        }
        target = next;
    }
    DrawTextCentered(lines[0], cx, 84, Color{190, 195, 215, 255});
    DrawTextCentered(lines[1], cx, 96, Color{190, 195, 215, 255});
    DrawTextCentered("Press A or R to restart", cx, 124, Color{200, 200, 215, 255});
}

void DrawBottomStrip(std::string_view text, Color color) {
    framework::DrawErrorStrip(text, kVirtualWidth, kVirtualHeight, 12, kFont, Fade(kHudBack, kBottomStripAlpha), color);
}

}  // namespace

framework::PostFxSettings BloomSettings() {
    framework::PostFxSettings settings;
    return settings;
}

void RenderWorld(const World& world, const SpriteSheet& art, const RenderOverlay& overlay) {
    const FieldView cam = MakeView(world.PlayerState());
    {
        LOOM_PROFILE_SCOPE("Ground");
        DrawGround(art, cam);
    }
    {
        LOOM_PROFILE_SCOPE("Pickups");
        DrawGems(world, art, cam);
        DrawEffects(world, art, cam);
        DrawChests(world, art, cam);
    }
    {
        LOOM_PROFILE_SCOPE("Enemies");
        DrawEnemies(world, art, cam);
        DrawTelegraphs(world, art, cam);
    }
    {
        LOOM_PROFILE_SCOPE("Hitboxes");
        DrawHitboxes(world, art, cam);
    }
    LOOM_PROFILE_SCOPE("Hud");
    DrawPlayer(world, art, cam);
    DrawHud(world);
    DrawBanner(world);

    if (world.RunOver()) {
        DrawResult(world);
    } else if (world.CurrentChoice().open) {
        DrawChoicePanel(world);
    }
    if (overlay.paused) {
        DrawTextCentered("PAUSED", kVirtualWidth / 2, kVirtualHeight / 2 - 5, WHITE);
    }
    if (!overlay.loadError.empty()) {
        DrawBottomStrip(overlay.loadError, kError);
    } else if (!world.RuntimeErrors().empty()) {
        DrawBottomStrip(loom::FormatDiagnostic(world.RuntimeErrors().front()), kError);
    }
}

}  // namespace survivor
