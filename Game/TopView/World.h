#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Dungeon.h"
#include "Framework/ChoicePrompt.h"
#include "Framework/ObjectTable.h"
#include "Framework/ScreenFx.h"
#include "Framework/ScriptSlot.h"
#include "Loom/ScriptRuntime.h"
#include "GameData.h"
#include "MetaProgress.h"
#include "Loom/Diagnostic.h"
#include "Loom/StdLib.h"
#include "Loom/Value.h"

namespace game {

inline constexpr int kMapWidth = kRoomWidth;
inline constexpr int kMapHeight = kRoomHeight;
inline constexpr int kRoomSlideTicks = 20;
inline constexpr size_t kMaxRelicSlots = 6;
inline constexpr int kMaxFloors = 3;

// 전투 밸런스 수치는 GameData::combat(Data/combat.json)이 단일 원본이다. 여기에는 데이터로 빼지 않은 연출·입력 상수만 둔다.
// 길이는 월드 픽셀, 속도는 px/s, 시간은 틱이다(Docs/framework.md "월드 좌표와 틱")
inline constexpr int kInputBufferTicks = 8;
inline constexpr int kAttackLungeTicks = 4;
inline constexpr float kAttackLungeSpeed = 104.0f;
inline constexpr float kPlayerAttackHalfWidth = 16.0f;
inline constexpr float kPlayerAttackForwardOffset = 7.2f;
inline constexpr float kCornerNudgeMax = 4.8f;  // 코너 슬라이딩이 비켜 줄 수 있는 최대 걸림 깊이

inline constexpr int kHurtFlashTicks = 8;
inline constexpr int kGuardFlashTicks = 8;
inline constexpr int kParryFlashTicks = 12;
inline constexpr int kPlayerInvulnTicks = 24;
inline constexpr int kEnemyAttackFlashTicks = 10;

// 화면 흔들림 세기(px)와 길이(틱). 약: 평타 명중, 중: 피격·가드, 강: 패링·벽꿍·기둥 파괴·회전 베기
inline constexpr float kShakeLightPx = 1.5f;
inline constexpr int kShakeLightTicks = 4;
inline constexpr float kShakeMediumPx = 2.5f;
inline constexpr int kShakeMediumTicks = 6;
inline constexpr float kShakeHeavyPx = 4.0f;
inline constexpr int kShakeHeavyTicks = 10;
inline constexpr size_t kMaxParticles = 64;
// 부하 시험 적(World::SpawnStressEnemies)을 띄우지 않는 플레이어 둘레 반지름
inline constexpr float kStressClearRadius = 48.0f;

inline constexpr float kRelicPickupRange = 21.6f;
inline constexpr float kNpcTalkRange = 25.6f;
inline constexpr float kGoldMagnetRange = 40.0f;   // 플레이어가 이 거리 안에 오면 바닥 골드가 끌려온다
inline constexpr float kGoldMagnetSpeed = 144.0f;  // 끌려오는 속도(px/s)
inline constexpr float kGoldPickupRange = 7.2f;    // 이 거리 안에서 줍는다
inline constexpr float kSwiftBootsSpeedScale = 1.15f;
inline constexpr int kAegisParryBonusTicks = 3;
inline constexpr int kRunEndRestartDelayTicks = 30;
inline constexpr int kBossMaxHp = 16;

// 런 진행 상태. Dead/Victory 시 일정 틱 대기 후 새 시드로 1층부터 재시작한다
enum class RunState : uint8_t { Playing, Dead, Victory };

// 헤드리스 시뮬레이션에서 AudioSystem으로 전달하는 효과음 식별자
enum class SfxId : uint8_t {
    SwordSwing,
    SwordBeam,
    EnemyHit,
    EnemyDie,
    PlayerHurt,
    ShieldGuard,
    ParrySuccess,
    EnemyShoot,
    DoorLock,
    DoorUnlock,
    RelicPickup,
    RoomTransition,
    BossPhase2,
    Victory,
    GameOver,
    Roll,
    TelegraphNormal,
    TelegraphUnparryable,
    GuardBreak,
    WallSlam,
    PillarCrash,
    Clank,
    ChargeReady,
    SpinSlash,
    CoinPickup,
    DialogueAdvance,
    Shatter,
};

// 연속 가드 입력 횟수(decayCount)만큼 줄어든 패링 창 길이. 하한은 minParryWindowTicks
constexpr int ParryWindowForDecay(int decayCount, const CombatConfig& combat) {
    int reduced = combat.baseParryWindowTicks - (decayCount > 0 ? decayCount : 0) * combat.parryDecayStepTicks;
    return reduced > combat.minParryWindowTicks ? reduced : combat.minParryWindowTicks;
}

struct Input {
    float moveX = 0.0f;
    float moveY = 0.0f;
    bool attack = false;
    bool guard = false;
    bool guardPressed = false;
    bool roll = false;
    bool skill = false;
    bool attackHeld = false;  // A 를 누르고 있는지(누른 첫 틱 포함). 차지에 쓴다
    int choice = -1;          // 터치로 고른 대화 선택지의 인자 자리(DialogueLayout.h 의 ApplyDialogueTap). -1 이면 없다
};

struct AttackHitbox {
    float minX = 0.0f;
    float minY = 0.0f;
    float maxX = 0.0f;
    float maxY = 0.0f;
};

enum class Faction : uint8_t { Player, Enemy };
enum class TelegraphKind : uint8_t { None = 0, Normal = 1, Unparryable = 2 };

struct KnockbackState {
    float vx = 0.0f;
    float vy = 0.0f;
    int ticks = 0;
    bool wallSlamTriggered = false;
    bool fromParry = false;
};

struct AttackState {
    int cooldownTicks = 0;
    int visualTicks = 0;
    int lungeTicks = 0;
    float lungeVx = 0.0f;
    float lungeVy = 0.0f;
    uint64_t serial = 0;
    // 마지막 근접 휘두르기 상자의 앞쪽 끝(플레이어 가운데에서 잰 거리). 0 이면 아직 휘두르지 않았다. 휘두르기 연출 길이에 쓴다
    float range = 0.0f;
};

struct GuardState {
    bool active = false;
    bool justStarted = false;
    int flashTicks = 0;
    int parryTicks = 0;
    int parryFlashTicks = 0;
    int parryDecayCount = 0;
    int parryRecoveryTicks = 0;
    int parryWindowBonusTicks = 0;
    int stamina = 0;  // 플레이어는 Reset 에서 전투 데이터로 채운다
    int maxStamina = 0;
    int staminaRegenTicks = 0;
    int breakTicks = 0;
};

struct RollState {
    int ticks = 0;
    int cooldownTicks = 0;
    int durationTicks = 0;  // 플레이어는 Reset 에서 전투 데이터로 채운다
    int iFrameTicks = 0;
    float dirX = 0.0f;
    float dirY = 0.0f;
    bool dodgeTriggered = false;
};

struct MoveState {
    float scale = 1.0f;
    bool lockFacing = false;
    bool hasTarget = false;
    bool arrived = false;
    float targetX = 0.0f;
    float targetY = 0.0f;
    float speed = 0.0f;
    float chaseVx = 0.0f;
    float chaseVy = 0.0f;
};

struct DashState {
    bool active = false;
    bool hitPlayer = false;
    bool unparryable = false;
    float vx = 0.0f;
    float vy = 0.0f;
    int ticks = 0;
    int damage = 1;
};

// 바닥 드랍 종류. 값은 호스트 enum DropKind 와 같다
enum class DropKind : uint8_t { ShieldHeart = 0, AttackOrb = 1, SpeedOrb = 2 };

// 강화 구슬 효과. 주운 방이 아닌 방을 하나 클리어하면 끝난다. 새 구슬을 주우면 종류와 주운 방을 갈아 끼운다
struct PowerOrbBuff {
    bool active = false;
    DropKind kind = DropKind::AttackOrb;
    int pickupRoom = -1;  // 층을 옮기면 -1 로 지워 새 층의 첫 클리어에서 끝난다
};

struct PlayerMods {
    bool spikeImmune = false;
    bool waterImmune = false;
    bool lavaImmune = false;
    int enemySpikeDamageBonus = 0;
    float knockbackScaleBonus = 0.0f;
    int wallSlamDamageBonus = 0;
    float rollCooldownScale = 0.0f;
    float skillCooldownScale = 0.0f;
};

// x·y 는 충돌 원의 가운데(월드 픽셀), speed 는 기본 이동 속도(px/s)다
struct Actor {
    int instance = -1;
    Faction faction = Faction::Enemy;
    std::string defId;

    float x = 0.0f;
    float y = 0.0f;
    float radius = 5.6f;
    float speed = 32.0f;
    Direction facing = Direction::South;
    int hp = 3;
    int maxHp = 3;
    int damage = 1;
    bool dead = false;

    int hurtFlashTicks = 0;
    int attackFlashTicks = 0;
    int invulnTicks = 0;
    int stunTicks = 0;
    int spikeInvulnTicks = 0;
    uint64_t lastHitAttackId = 0;

    KnockbackState knockback;
    AttackState attack;
    GuardState guard;
    RollState roll;
    MoveState move;
    DashState dash;

    TelegraphKind telegraph = TelegraphKind::None;
    // 예고가 켜진 뒤 히트스톱이 아닌 틱 수와 스크립트가 알린 예고 길이(0 이면 모름). 렌더러가 후퇴·스쿼시 진행률로 쓴다
    int telegraphTicks = 0;
    int telegraphTotalTicks = 0;
    bool isBoss = false;
    int phase = 1;

    bool IsRolling() const { return roll.ticks > 0; }
    bool IsRollInvuln() const { return roll.ticks > (roll.durationTicks - roll.iFrameTicks); }
};

// 플레이어 근접 판정의 지속 구간. PlayerMeleeBox(전방 상자)나 회전 베기(원)가 열고, 남은 틱 동안 현재 위치에서
// 같은 판정을 매 틱 다시 본다. 같은 스윙(attack.serial)에 이미 맞은 적은 건너뛴다. 피해·넉백은 연 순간에 정한다
struct MeleeSweep {
    int ticks = 0;
    int totalTicks = 0;
    int64_t startTick = -1;  // 연 틱. 그 틱에는 다시 보지 않는다
    bool radial = false;     // true 면 플레이어 중심 원(radius), 아니면 바라보는 쪽 상자
    float forwardOffset = 0.0f;
    float range = 0.0f;
    float halfWidth = 0.0f;
    float radius = 0.0f;
    int damage = 0;
    float knockbackSpeed = 0.0f;
    bool clanked = false;  // 이번 스윙에서 칼끝이 벽·기둥에 이미 튕겼는지
};

// A 홀드 차지. 스크립트가 BeginCharge 로 열고 히트스톱이 아닌 틱마다 ticks 가 늘며, combat.chargeTicks 에 닿으면 ready 가 선다
struct ChargeState {
    bool active = false;
    bool ready = false;
    int ticks = 0;
};

struct Player : Actor {
    Player() {
        faction = Faction::Player;
        x = 160.0f;
        y = 88.0f;
        radius = 5.6f;
        speed = 80.0f;
        hp = 5;
        maxHp = 5;
        damage = 1;
    }

    float attackRange = 16.0f;
    MeleeSweep sweep;
    ChargeState charge;
    bool prevGuardInput = false;
    int parryCounterTicks = 0;
    bool lastAttackWasCounter = false;

    int gold = 0;
    std::string equippedSkillId;
    std::string equippedWeaponId;
    int skillCooldownTicks = 0;
    int skillMaxCooldownTicks = 0;
    int skillVisualTicks = 0;

    // 파란 하트 수. 피해를 체력보다 먼저 받고 런 끝까지 남는다(최대 combat.maxShield)
    int shield = 0;
    PowerOrbBuff orb;

    // 체급 강화가 곱해 둔 구르기 쿨타임 배율. 유물 보정(mods)과 달리 유물을 바꿔도 지워지지 않고 런 끝까지 남는다
    float rollCooldownScale = 1.0f;

    PlayerMods mods;
};

// 마지막 MeleeAttack 의 방향·사거리. 판정은 이미 끝났고 렌더러가 attackFlashTicks 동안 런지와 베기 호를 그릴 때만 쓴다
struct EnemyStrike {
    float dirX = 0.0f;
    float dirY = 1.0f;
    float range = 0.0f;
    bool unparryable = false;
};

struct Enemy : Actor {
    Enemy() {
        faction = Faction::Enemy;
        x = 184.0f;
        y = 104.0f;
        radius = 6.08f;
        speed = 32.0f;
        hp = 3;
        maxHp = 3;
        damage = 1;
    }

    EnemyStrike strike;
};

enum class SpikePhase : uint8_t { Retracted = 0, Warning = 1, Active = 2 };

struct SpikeTrap {
    int instance = -1;
    int tx = 0;
    int ty = 0;
    SpikePhase phase = SpikePhase::Retracted;
};

enum class ProjectileFaction : uint8_t { Player, Enemy };
enum class ProjectileKind : uint8_t { SwordBeam, Arrow };

struct Projectile {
    ProjectileFaction faction = ProjectileFaction::Enemy;
    ProjectileKind kind = ProjectileKind::Arrow;
    float x = 0.0f;
    float y = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    float radius = 2.56f;
    int damage = 1;
    float maxDistance = 384.0f;
    float distanceTraveled = 0.0f;
    int lifeTicks = 180;
    int sourceEnemyInstance = -1;
    uint64_t ignorePlayerAttackId = 0;
    bool reflected = false;
    bool empowered = false;
    bool alive = true;
};

struct ProjectileSpawnDesc {
    ProjectileFaction faction = ProjectileFaction::Enemy;
    ProjectileKind kind = ProjectileKind::Arrow;
    float x = 0.0f;
    float y = 0.0f;
    float dirX = 1.0f;
    float dirY = 0.0f;
    float speed = 112.0f;
    float radius = 2.56f;
    int damage = 1;
    float maxDistance = 384.0f;
    int lifeTicks = 180;
    int sourceEnemyInstance = -1;
    uint64_t ignorePlayerAttackId = 0;
    bool empowered = false;
};

struct EnemySpawnDesc {
    std::string scriptName = "Enemy";
    float x = 184.0f;
    float y = 104.0f;
    int hp = 0;
    std::vector<loom::FieldInit> fields;
    std::string defId;
};

struct RelicPedestal {
    int roomIndex = -1;
    int tx = 0;
    int ty = 0;
    std::string relicId;
    bool taken = false;
};

// choiceGroup 이 0 이상인 스킬·무기·체급 받침대는 한 묶음이다. 하나를 집으면 같은 번호의 나머지는 사라진다(보스 처치 보상)
struct SkillPedestal {
    int roomIndex = -1;
    int tx = 0;
    int ty = 0;
    std::string skillId;
    bool taken = false;
    int choiceGroup = -1;
};

// 집으면 든 무기와 맞바꾸고 받침대에는 내려놓은 무기가 남는다. 묶음의 다른 받침대가 사라진 뒤에도 다시 바꿀 수 있다
struct WeaponPedestal {
    int roomIndex = -1;
    int tx = 0;
    int ty = 0;
    std::string weaponId;
    bool taken = false;
    int choiceGroup = -1;
};

// 체급 강화(Data/upgrades.json) 받침대. 집으면 효과를 바로 적용하고 사라진다
struct UpgradePedestal {
    int roomIndex = -1;
    int tx = 0;
    int ty = 0;
    std::string upgradeId;
    bool taken = false;
    int choiceGroup = -1;
};

struct FloorStairs {
    int roomIndex = -1;
    int tx = 0;
    int ty = 0;
    bool active = false;
};

// 끌려와 바로 적용하는 바닥 드랍(파란 하트·강화 구슬). 방 단위로 남고, 골드와 같은 거리에서 끌려와 주워진다.
// 방어막이 가득 찼으면 파란 하트는 끌려오지 않고 남는다
struct DropPickup {
    int roomIndex = -1;
    float x = 0.0f;
    float y = 0.0f;
    DropKind kind = DropKind::ShieldHeart;
    bool taken = false;
};

struct HeartPickup {
    int roomIndex = -1;
    float x = 0.0f;
    float y = 0.0f;
    bool taken = false;
};

// 바닥 골드 한 닢. 방 단위로 남고, 플레이어가 kGoldMagnetRange 안에 오면 끌려와 kGoldPickupRange 에서 줍는다
struct GoldPickup {
    int roomIndex = -1;
    float x = 0.0f;
    float y = 0.0f;
    int amount = 1;
    bool taken = false;
};

// 방에 남겨 둔 바닥 픽업. heart 는 하트·파란 하트, gold 는 골드다. 미니맵이 다녀간 방에 점으로 표시한다
struct RoomLeftovers {
    bool heart = false;
    bool gold = false;
};

// 상점 진열대. 방 템플릿의 '$' 하나이고 slot 은 읽는 순서의 번호다. itemId 가 비어 있으면 relicId 의 유물을 판다.
// 팔 것이 없는 진열대는 처음부터 sold 다
struct ShopShelf {
    int roomIndex = -1;
    int tx = 0;
    int ty = 0;
    int slot = 0;
    std::string itemId;
    std::string relicId;
    int price = 0;
    bool sold = false;
};

// 말을 거는 스크립트 오브젝트(상인). 방에 들어갈 때 템플릿의 'N' 자리에 만들고 방을 나가면 없앤다. 플레이어가 몸을 지나가지 못한다
struct Npc {
    int instance = -1;
    float x = 0.0f;
    float y = 0.0f;
    float radius = 6.4f;
};

// BuyShopItem 의 결과. 값은 호스트 enum BuyResult 와 같다
enum class BuyResult : uint8_t { Bought = 0, NotEnoughGold = 1, SoldOut = 2, CannotCarry = 3 };

// 시작 방 해금 제단. 1층 시작 방을 처음 떠나기 전까지만 있고, Data/unlocks.json 순서대로 아직 해금하지 않은 것을 올린다
struct UnlockAltar {
    int roomIndex = -1;
    int tx = 0;
    int ty = 0;
    std::string unlockId;
};

// UnlockAtAltar 의 결과. 값은 호스트 enum UnlockResult 와 같다
enum class UnlockResult : uint8_t { Unlocked = 0, NotEnoughShards = 1, NotAvailable = 2 };

// 저주 제단. 2층부터 층 시작 방에 하나 있고 한 번 쓰면 꺼진다. roomIndex 가 -1 이면 이 층에 없다.
// relicOrder 는 층 시드로 섞은 curse.json relics 이고, 내놓는 유물은 그중 가지지 않았고 해금한 첫째다
struct CurseAltar {
    int roomIndex = -1;
    int tx = 0;
    int ty = 0;
    std::vector<std::string> relicOrder;
    bool used = false;
};

// 이번 런의 통계. NewRun·RetryRun 이 지우고 런 결과 화면이 보인다. ticks 는 Playing 상태로 돈 월드 틱이다
struct RunStats {
    int kills = 0;
    int parries = 0;
    int ticks = 0;
};

// 런 결과 화면의 고르기. 값은 화면 순서와 같다
enum class RunEndChoice : uint8_t { RetrySeed = 0, NewSeed = 1 };

// 저주 제단에서 받을 것과 결과. 값은 호스트 enum CurseChoice·CurseResult 와 같다
enum class CurseChoice : uint8_t { Relic = 0, Gold = 1 };
enum class CurseResult : uint8_t { Accepted = 0, TooWeak = 1, Unavailable = 2, CannotCarry = 3 };

// 대화창. WaitSay 가 연 대사나 WaitChoose 가 연 선택지 하나를 보여 주고 플레이어의 답을 받는다.
// 답한 질문 뒤에 같은 틱에 새 질문이 오지 않으면 그 틱 끝에 닫힌다
struct DialogueState {
    bool active = false;
    bool choosing = false;             // 선택지를 띄웠는지. 바로 앞 대사(text)는 함께 남는다
    std::string speaker;
    std::string text;
    int textLength = 0;                // 대사의 글자(UTF-8 코드포인트) 수
    int revealed = 0;                  // 지금까지 드러낸 글자 수. 한 틱에 한 글자씩 는다
    int navPrev = 0;                   // 지난 틱의 위아래 입력(-1, 0, 1). 2 면 아직 모른다(처음 입력은 커서를 옮기지 않는다)
    framework::ChoicePrompt prompt;    // 지금 질문(대사면 선택지가 비어 있다). serial 은 대사와 선택지가 함께 쓴다
};

// 연출 전용 픽셀 파티클. 게임 판정에는 쓰지 않는다. life 가 0 이면 빈 칸이다
// Shard 는 항아리 조각(주황), BoneChip 은 해골 더미 조각(뼈색)이다
enum class ParticleKind : uint8_t { Spark, GoldSpark, Dust, ParryCross, Debris, HitFlash, Shard, BoneChip };

struct Particle {
    ParticleKind kind = ParticleKind::Spark;
    float x = 0.0f;
    float y = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    int life = 0;
    int maxLife = 0;
};

struct RoomTransition {
    bool active = false;
    int fromRoom = -1;
    int toRoom = -1;
    Direction direction = Direction::North;
    int tick = 0;
    int durationTicks = kRoomSlideTicks;
    float fromX = 0.0f;
    float fromY = 0.0f;
    float toX = 0.0f;
    float toY = 0.0f;
};

// raylib과 독립된 헤드리스 탑다운 던전 시뮬레이션. 창 루프와 결정적 틱 테스트가 공유한다
class World {
public:
    World();

    // 폴더를 읽는 Load* 는 read 로 파일을 읽는다(웹·안드로이드는 framework::ReadAssetFolder)
    bool LoadRooms(const std::filesystem::path& dir, std::string& error, loom::FolderReader read = loom::ReadFolderFiles);
    bool LoadRoomUnits(std::span<const RoomTemplateUnit> units, std::string& error);
    bool LoadData(const std::filesystem::path& dir, std::string& error, loom::FolderReader read = loom::ReadFolderFiles);
    // 처음 읽기: 데이터와 스크립트를 모드를 얹어 읽는다. 어느 한쪽이라도 오류가 나면 데이터·스크립트 모두 모드를 빼고 다시 읽는다
    // (모드 하나의 데이터와 스크립트는 서로를 기대할 수 있어 한쪽만 빼지 않는다). 그때 모드 목록을 비우고 error 에 "모드를 빼고 읽었다: <모드 오류>" 를 남긴다
    bool LoadDataAndScripts(const std::filesystem::path& dataDir, const std::filesystem::path& scriptsDir, std::string& error,
                            loom::FolderReader read = loom::ReadFolderFiles);
    // LoadData·LoadDataAndScripts·ReloadDataAndScripts 가 데이터 폴더 위에 얹을 모드 데이터 폴더(framework::ModDirs(.., "Data"))
    void SetDataMods(std::vector<std::filesystem::path> mods) { dataMods_ = std::move(mods); }
    bool LoadDataUnits(std::span<const GameDataUnit> units, std::string& error);
    // 핫 리로드용: 데이터와 스크립트를 함께 검증하고, 실패하면 이전 데이터를 그대로 둔다
    bool ReloadDataAndScripts(const std::filesystem::path& dataDir, const std::filesystem::path& scriptsDir,
                              std::string& error, loom::FolderReader read = loom::ReadFolderFiles);
    const GameData& Data() const { return data_; }
    const EnemyDef* FindEnemyDef(std::string_view id) const { return data_.FindEnemy(id); }

    void SetGameMode(std::string scriptName);
    std::string_view GameMode() const { return gameModeScript_; }

    // LoadScripts·ReloadScripts 가 스크립트 폴더 위에 얹을 모드 스크립트 폴더(framework::ModDirs, ScriptRuntime::LoadDirectory 의 mods)
    void SetScriptMods(std::vector<std::filesystem::path> mods) { scriptMods_ = std::move(mods); }
    bool ReloadScripts(const std::filesystem::path& dir, std::string& error,
                       loom::FolderReader read = loom::ReadFolderFiles);
    bool LoadScript(const std::filesystem::path& path, std::string& error);
    bool LoadScripts(const std::filesystem::path& dir, std::string& error, loom::FolderReader read = loom::ReadFolderFiles);
    bool LoadSource(std::string_view source, std::string& error);
    bool LoadBytecode(std::span<const uint8_t> bytes, std::string& error);

    // seed 로 1층부터 새 런을 시작한다. 던전·보상과 스크립트 난수(RandomInt 등)가 모두 이 시드에서 정해진다
    void NewRun(uint64_t seed);
    // 지금 시드로 1층부터 다시 시작한다
    void Reset();
    void Step(const Input& input);

    void SetPlayerPosition(float x, float y);
    void SetPlayerHp(int hp);
    void SetPlayerMaxHp(int maxHp);
    void SetGodMode(bool enabled) { godMode_ = enabled; }
    bool GodMode() const { return godMode_; }
    void SetNoCooldown(bool enabled);
    bool NoCooldown() const { return noCooldown_; }
    void GrantParryCounter();
    bool RemoveRelic(std::string_view relicId);
    void ClearRelics();
    void KillAllEnemies();
    void SetDoorsLocked(bool locked);
    // 현재 방 한 칸의 타일을 바꾼다(테스트·디버그용). 문 칸과 방 밖은 바꾸지 않는다
    void SetTile(int tx, int ty, TileKind kind);
    // 게임 모드 스크립트 인스턴스의 필드를 덮어쓴다(테스트·디버그용). 인스턴스나 필드가 없으면 false
    bool SetGameModeField(std::string_view name, loom::Value value);
    // 현재 방 (tx, ty) 의 항아리·해골 더미를 부순다. 그 칸을 바닥으로 바꾸고 파편·효과음을 낸 뒤
    // 게임 모드에 BreakableBroken(칸 가운데 좌표)를 보낸다(드랍은 게임 모드 스크립트가 정한다). 부서질 것이 없으면 false
    bool BreakTile(int tx, int ty);
    void ForceClearRoom();
    // 개발·테스트용 순간이동. 걸어 들어간 것처럼 방을 다녀간 것으로 표시하고 입장 처리를 한다
    bool TeleportToRoom(int roomIndex);
    bool JumpToFloor(int floorNumber);
    int SpawnEnemyById(std::string_view enemyId, float x, float y);
    int SpawnEnemyNearPlayer(std::string_view enemyId);
    int SpawnEnemy(const EnemySpawnDesc& desc);
    // 부하 시험용. 지금 방의 바닥 칸 중 플레이어에서 kStressClearRadius 밖인 칸을 왼쪽 위부터 돌아가며 보스가 아닌 적을
    // 데이터 순서대로 번갈아 count 마리 띄운다. 방 스크립트·적 상한과 무관하다. 띄운 수를 돌려준다(방 전환 중이거나 설 칸이 없으면 0)
    int SpawnStressEnemies(int count);
    int SpawnProjectile(const ProjectileSpawnDesc& desc);
    // 적 몸 둘레에서 (dirX, dirY) 단위 방향으로 적 화살을 쏜다. 둘레가 벽에 묻히면 적 중심에서 쏜다
    void SpawnEnemyArrow(const Enemy& enemy, int sourceInstance, float dirX, float dirY, float speed, int damage);
    loom::ObjectHandle EnemyHandle(size_t index) const;

    uint64_t Seed() const { return seed_; }
    const RoomTemplateSet& RoomTemplates() const { return roomTemplates_; }
    const DungeonFloor& Floor() const { return floor_; }
    const DungeonRoom& CurrentRoom() const { return floor_.rooms.at(static_cast<size_t>(currentRoomIndex_)); }
    int CurrentRoomIndex() const { return currentRoomIndex_; }
    const RoomTransition& Transition() const { return transition_; }
    const std::array<std::string, kMaxRelicSlots>& Relics() const { return relicSlots_; }
    RunState State() const { return runState_; }
    bool CanRestartByAction() const {
        return runState_ != RunState::Playing && runEndTicks_ >= kRunEndRestartDelayTicks;
    }
    const RunStats& Stats() const { return runStats_; }
    RunEndChoice EndChoice() const { return endChoice_; }
    // 런 결과 화면 입력. 재시작 대기가 끝난 뒤 새로 누른 방향 입력이 고르기를 바꾸고, A 를 누르면 고른 쪽으로 다시 시작해
    // true 를 돌려준다. 런이 끝날 때 누르고 있던 방향은 한 번 뗀 뒤부터 받는다
    bool StepEndMenu(const Input& input);
    // 같은 시드로 1층부터 다시 한다. 보상 풀은 끝난 런의 해금 목록(시작 방을 떠날 때 정해진 것)으로 만들고 해금 제단은 두지 않는다.
    // 그동안 메타 진행에서 더 해금했어도 같은 런이 나온다
    void RetryRun();
    bool IsReplay() const { return replay_; }
    bool GrantRelic(std::string_view relicId);
    bool HasRelic(std::string_view relicId) const;
    int RelicCount() const;
    bool EquipSkill(std::string_view skillId);
    bool EquipWeapon(std::string_view weaponId);
    const CombatConfig& Combat() const { return data_.combat; }
    const std::vector<RelicPedestal>& Pedestals() const { return pedestals_; }
    const std::vector<SkillPedestal>& SkillPedestals() const { return skillPedestals_; }
    const std::vector<WeaponPedestal>& WeaponPedestals() const { return weaponPedestals_; }
    const std::vector<UpgradePedestal>& UpgradePedestals() const { return upgradePedestals_; }
    // Data/upgrades.json 의 체급 강화를 바로 적용한다. 받침대 줍기와 디버그 UI 가 쓴다. 정의가 없으면 false
    bool ApplyUpgrade(std::string_view upgradeId);
    const FloorStairs& Stairs() const { return stairs_; }
    int FloorNumber() const { return floorNumber_; }
    bool IsNearStairs() const;
    const std::vector<HeartPickup>& HeartPickups() const { return heartPickups_; }
    const std::vector<GoldPickup>& GoldPickups() const { return goldPickups_; }
    const std::vector<DropPickup>& DropPickups() const { return dropPickups_; }
    // 현재 방 (x, y) 에 드랍 하나를 놓는다
    void SpawnDrop(DropKind kind, float x, float y);
    // 강화 구슬을 반영한 플레이어 공격력과 이동 속도. 근접·검기·회전 베기·PlayerAttackDamage 와 걷기·구르기가 쓴다
    int PlayerAttackPower() const;
    float PlayerMoveSpeed() const;
    int Gold() const { return player_.gold; }
    void SetGold(int gold) { player_.gold = gold > 0 ? gold : 0; }
    // (x, y) 둘레에 1 골드짜리 동전 amount 개를 흩어 놓는다. 벽에 묻히는 자리는 (x, y) 에 둔다
    void SpawnGold(float x, float y, int amount);
    const std::vector<ShopShelf>& ShopShelves() const { return shopShelves_; }
    const ShopShelf* NearbyShopShelf() const;
    // 진열대 이름·가격. 없는 번호면 빈 이름·0
    std::string_view ShopShelfName(const ShopShelf& shelf) const;
    // 현재 방 slot 번호 진열대의 물건을 산다. 골드를 빼고 효과를 적용하고 sold 로 둔다
    BuyResult BuyShopItem(int slot);
    const framework::ObjectTable<Npc>& Npcs() const { return npcs_; }
    const Npc* NearbyNpc() const;
    const DialogueState& Dialogue() const { return dialogue_; }
    const RelicPedestal* PedestalAt(int roomIndex, int tx, int ty) const;
    const RelicPedestal* NearbyPedestal() const;

    // 메타 진행(영혼 조각·해금 목록). 다음 NewRun 부터 보상 풀과 제단에 쓰이고, 런이 끝날 때와 제단에서 해금할 때 바뀐다
    void SetMetaProgress(MetaProgress progress) { meta_ = std::move(progress); }
    const MetaProgress& Meta() const { return meta_; }
    // 마지막으로 부른 뒤 메타 진행이 바뀌었으면 true 를 돌려주고 표시를 지운다. 창 루프가 이것으로 저장 시점을 안다
    bool ConsumeMetaChanged();
    // unlocks.json 에 없거나 이미 해금한 id 면 true. 보상 풀은 이것이 true 인 것만 담는다
    bool IsUnlocked(std::string_view id) const;
    const std::vector<UnlockAltar>& UnlockAltars() const { return unlockAltars_; }
    const UnlockAltar* NearbyUnlockAltar() const;
    // 제단의 해금을 산다. 조각을 빼고 해금 목록에 더한 뒤, 1층 보상 풀·무기 거치대·제단을 새 해금 목록으로 다시 만든다.
    // 시작 방을 떠나기 전에만 제단이 있으므로 결과는 그 해금 목록으로 NewRun 한 런과 같다
    UnlockResult UnlockAtAltar(const UnlockAltar& altar);
    // 이번 런에서 지금까지 번 영혼 조각. 런이 사망·클리어로 끝나는 순간 Meta().shards 에 한 번 더한다
    int RunShards() const;
    RoomLeftovers LeftoversInRoom(int roomIndex) const;

    const CurseAltar& CurseAltarState() const { return curseAltar_; }
    // 지금 방에 쓰지 않은 저주 제단이 있고 플레이어가 그 앞에 있으면 true
    bool NearCurseAltar() const;
    // 저주 제단이 내놓는 유물 id(없으면 빈 문자열)와 골드(없으면 0)
    std::string CurseRelicOffer() const;
    int CurseGoldOffer() const;
    // 최대 체력 hpCost 를 바치고 고른 것을 받는다. 바친 뒤 최대 체력이 1 미만이 되면 TooWeak, 내놓은 것이 없거나 쓴 제단이면
    // Unavailable, 유물 슬롯이 가득 차면 CannotCarry 이고 이때는 아무것도 바꾸지 않는다
    CurseResult AcceptCurse(CurseChoice choice);
    const SkillPedestal* NearbySkillPedestal() const;
    const WeaponPedestal* NearbyWeaponPedestal() const;
    const UpgradePedestal* NearbyUpgradePedestal() const;

    const Player& PlayerState() const { return player_; }
    AttackHitbox PlayerAttackHitbox() const;
    const framework::ObjectTable<Enemy>& Enemies() const { return enemies_; }
    const Enemy& EnemyState(size_t index = 0) const { return enemies_.At(index); }
    const std::vector<Projectile>& Projectiles() const { return projectiles_; }
    const framework::ObjectTable<SpikeTrap>& SpikeTraps() const { return spikeTraps_; }
    SpikePhase SpikePhaseAt(int tx, int ty) const;
    int AliveEnemyCount() const;
    std::string_view EnemyStateName(size_t index = 0) const;
    std::string_view PlayerStateName() const;
    std::string_view PlayerScriptName() const;
    loom::ObjectHandle PlayerHandle() const;
    int HitstopTicks() const { return hitstopTicks_; }
    // 방 렌더링 흔들림. 렌더러가 Offset() 을 방 원점에만 더한다
    const framework::ScreenShake& Shake() const { return shake_; }
    const std::array<Particle, kMaxParticles>& Particles() const { return particles_; }
    int LiveParticleCount() const;
    bool IsWall(int tx, int ty) const;
    bool IsRoomWall(int roomIndex, int tx, int ty) const;
    int64_t TickCount() const { return tick_; }
    const std::vector<std::string>& Logs() const { return logs_; }
    std::vector<SfxId> ConsumeSfxEvents();
    const std::vector<SfxId>& PendingSfxEvents() const { return sfxEvents_; }
    const std::vector<loom::Diagnostic>& RuntimeErrors() const { return runtime_.RuntimeErrors(); }
    // 런타임 오류가 생길 때마다 한 번씩 부른다(로그용)
    void SetRuntimeErrorSink(std::function<void(const loom::Diagnostic&)> sink) { runtime_.SetRuntimeErrorSink(std::move(sink)); }
    const loom::Module* ScriptModule() const { return runtime_.Module(); }
    const loom::Host& Host() const { return runtime_.Host(); }
    const loom::Scheduler* ScriptScheduler() const { return runtime_.Scheduler(); }
    void SetTraceHooks(loom::TraceHooks hooks) { runtime_.SetTraceHooks(std::move(hooks)); }

private:
    enum class IncomingHitResult : uint8_t { Hit, Guarded, Parried, Ignored };

    void RegisterHost();
    void RegisterObjectHost();
    void RegisterEnemyHost();
    void RegisterRoomHost();
    void RegisterPlayerStatHost();
    void RegisterLogHost();
    void RegisterEnemyWaitHost();
    void RegisterPlayerActionHost();
    // 상점·골드·대화(WaitSay·WaitChoose) 바인딩. RegisterHost 의 맨 끝에 둔다
    void RegisterShopHost();
    bool HasScript(std::string_view name) const;
    // 층의 상점 방 진열대에 물건을 올린다. 같은 층 시드면 언제나 같은 물건이다
    void PopulateShops();
    // 템플릿을 바꾼 뒤 진열대를 새 위치로 다시 만든다. 팔린 번호는 그대로 팔린 상태로 둔다
    void RefreshShops();
    // 상점 방에 들어갈 때, 그 사이 다른 곳에서 얻은 유물을 진열대에서 아직 없는 유물로 바꾼다
    void RestockOwnedRelics();
    void SpawnRoomNpcs();
    // 근처 진열대가 있으면 상인에게 Browse(slot) 을, 근처 상인이 있으면 Talk 을 보낸다
    bool TryShopInteract();
    // 대화창이 열린 틱의 입력 처리. 대사를 한 글자 더 드러내고, A 로 대사를 다 보이거나 넘기고, 위아래로 커서를 옮긴다
    void StepDialogueInput(const Input& input);
    // 스크립트 틱 뒤에 부른다. 답한 질문 뒤에 새 질문이 오지 않았으면 대화창을 닫는다
    void CloseAnsweredDialogue();
    uint64_t OpenDialogueLine(std::string speaker, std::string text);
    uint64_t OpenDialogueChoice(std::vector<std::string> options);
    void CloseDialogue();
    void UpdateGoldPickups();
    // 현재 방 드랍을 끌어당기고 닿으면 적용한다
    void UpdateDropPickups();
    void ApplyDrop(DropKind kind);
    // 방을 처음 클리어한 순간. 게임 모드에 RoomCleared 를 보내고 다른 방에서 주운 강화 구슬을 끝낸다
    void OnRoomCleared();
    // 플레이어가 상인 몸과 겹치면 겹친 만큼 밀어낸다. 벽 쪽으로는 밀지 않는다
    void ResolveNpcOverlap();
    void PopulatePedestals();
    void RefreshPedestals();
    bool TryPickupNearbyRelic();
    bool TryPickupNearbySkill();
    bool TryPickupNearbyWeapon();
    bool TryPickupNearbyUpgrade();
    // 근처 제단이 있으면 제단 스크립트(Altar.loom)에 Offer(제단 번호)를 보낸다. 해금은 스크립트가 대화창에서 확인받은 뒤 한다
    bool TryUnlockNearbyAltar();
    // 제단이 있는 시작 방에 들어갈 때 제단 스크립트를 하나 띄운다(1층은 해금 제단 Altar, 2층부터는 저주 제단 CurseAltar).
    // 방을 나가면 ClearEnemies 가 지운다
    void SpawnAltarScript();
    // 근처에 쓰지 않은 저주 제단이 있으면 CurseAltar.loom 에 Offer 를 보낸다. 바치기는 스크립트가 대화창에서 확인받은 뒤 한다
    bool TryCurseNearbyAltar();
    // 2층부터 층 시작 방에 저주 제단을 놓는다. 1층이거나 curse.json relics 가 비었으면 비운다
    void PopulateCurseAltar();
    // 받침대 줍기를 우선순위(유물, 스킬, 무기, 체급, 해금 제단) 순서로 시도한다. A 입력과 TryPlayerInteract 가 같이 쓴다
    bool TryPickupNearbyReward();
    // 1층 시작 방에 해금 제단을 놓는다. 다른 방·층이면 비운다
    void PopulateUnlockAltars();
    // 런이 사망·클리어로 끝나는 순간 이번 런의 영혼 조각을 메타 진행에 더한다
    void AwardRunShards();
    // choiceGroup 묶음의 받침대를 모두 집은 것으로 둔다. keep 은 방금 맞바꾼 무기 받침대라 남긴다
    void ResolveChoiceGroup(int group, const WeaponPedestal* keep = nullptr);
    bool TryUseStairs();
    void AdvanceToNextFloor();
    // 새 층을 만들고 시작 방에 들어간다. 이전 층의 적·보상·투사체, 플레이어 일시 상태·입력 버퍼를 비우고 런 상태를 Playing 으로 둔다
    void EnterFloor(int floorNumber);
    // 방·층을 옮길 때 이어지면 안 되는 플레이어 일시 상태(가드·구르기·공격 연출·런지·넉백)와 입력 버퍼를 비운다
    void ResetPlayerTransientState();
    void OnBossFloorCleared();
    void OpenFloorStairs();
    // 보스 처치 보상 받침대. 계단 기준 자리에 놓고 choiceGroup 으로 묶는다
    void SpawnSkillReward(int choiceGroup);
    void SpawnWeaponReward(int choiceGroup);
    void SpawnUpgradeReward(int choiceGroup);
    void PopulateStartWeapons();
    void SpawnRelicChoice(int count);
    void TriggerVictory();
    void RestoreGuardStamina(int amount);
    void UpdateHazardTiles();
    void ApplyCurrentRoomSpawn();
    // 지금 방. 층을 세우기 전이거나 번호가 범위 밖이면 nullptr 다
    DungeonRoom* CurrentRoomOrNull() {
        return (currentRoomIndex_ >= 0 && static_cast<size_t>(currentRoomIndex_) < floor_.rooms.size())
                   ? &floor_.rooms[static_cast<size_t>(currentRoomIndex_)]
                   : nullptr;
    }
    const DungeonRoom* CurrentRoomOrNull() const {
        return (currentRoomIndex_ >= 0 && static_cast<size_t>(currentRoomIndex_) < floor_.rooms.size())
                   ? &floor_.rooms[static_cast<size_t>(currentRoomIndex_)]
                   : nullptr;
    }
    void SpawnGameMode();
    void NotifyGameMode(std::string_view eventName, std::span<const loom::Value> args = {});
    void NotifyRelics(std::string_view eventName, std::span<const loom::Value> args = {});
    // 유물 스크립트가 enter 에서 건 효과(mods)를 지우고 장착한 유물 스크립트를 슬롯 순서대로 다시 띄운다
    void RespawnRelicScripts();
    // 슬롯에 돌던 유물 스크립트 인스턴스를 없애고 그 슬롯 유물의 스크립트를 새로 띄운다
    void SpawnRelicScript(size_t slot);
    // 화면 로그에 한 줄을 더한다. 최근 8줄만 남긴다
    void PushLog(std::string line);
    void SpawnPlayerScript();
    // 플레이어 패링 창에 더하는 틱. 유물 보너스(guard.parryWindowBonusTicks)와 든 무기의 parryWindowBonusTicks 를 더한다
    int PlayerParryBonusTicks() const;
    void SendPlayerEvent(std::string_view eventName);
    void StepPlayerPhysics(const Input& activeInput, float mx, float my, float len);
    // 구르기 한 틱 이동. 구르는 앞쪽에 닿는 항아리·해골 더미를 먼저 부수고 지나간다
    void StepPlayerRollMove();
    // 플레이어 구르기를 끝내고 유물 보정을 반영한 쿨타임을 건다. 다 굴렀을 때와 도중에 끊었을 때 모두 거친다
    void FinishPlayerRoll();
    // 액터의 구르기를 끊는다(EndRoll·WaitRoll 취소). 구르던 중이 아니면 아무것도 하지 않는다
    void CancelRoll(Actor& actor);
    // 장착 스킬 스크립트를 새로 띄우고(돌던 스킬 인스턴스는 먼저 없앤다) 유물 보정을 반영한 쿨타임을 건다
    void CastEquippedSkill();
    void StepPlayerLegacy(const Input& activeInput, bool attackPressed, bool guardRisingEdge, bool rollPressed,
                          bool skillPressed, float mx, float my, float len);
    void EnterCurrentRoom();
    void ClearEnemies();
    void UpdateSpikeTraps();
    void TryStartRoomTransition();
    void StartTransition(Direction dir, float toX, float toY);
    void EnsurePlayerOutsideWalls();
    void PerformPlayerAttack();
    // 근접 판정을 연다. 연 틱에 한 번 보고, 남은 combat.attackSweepTicks - 1 틱은 StepPlayerMeleeSweep 이 본다
    void PlayerMeleeBox(float forwardOffset, float range, float halfWidth, int damageBonus, float knockbackScale,
                        int lungeTicks, float lungeSpeed);
    // 플레이어 현재 위치·바라보기로 스윕 상자를 만들어 아직 맞지 않은 적을 때리고, 칼끝이 벽·기둥에 닿으면 한 번 튕긴다
    void EvaluatePlayerMeleeSweep();
    void StepPlayerMeleeSweep();
    // 회전 베기를 연다. 새 스윙 번호로 플레이어 중심 원 판정을 combat.spinTicks 동안 유지한다
    void StartPlayerSpin();
    // 차지 중이면 한 틱 채우고, 다 찬 틱에 알림음과 섬광을 낸다
    void StepPlayerCharge();
    void FirePlayerSwordBeam(bool empowered);
    void UpdateProjectiles();
    // 적 넉백·기절·돌진·목표 이동·추적 속도를 적용한다. 스크립트 틱 뒤에 부른다
    void MoveEnemies();
    void DamageEnemy(Enemy& enemy, int damage, float knockDirX, float knockDirY, float knockSpeed, int hitstopTicks);
    IncomingHitResult ResolvePlayerIncomingHit(Enemy* attacker, float shieldDirX, float shieldDirY, float knockDirX,
                                               float knockDirY, int damage, bool unparryable = false);
    bool IsFrontOfShield(float towardSourceX, float towardSourceY) const;
    void OnParrySuccess();
    void ApplyPlayerKnockback(float dirX, float dirY, float speed);
    // 모든 플레이어 피격 경로(적 공격·가드 브레이크·용암·가시)가 거치는 피해 적용. 게임 모드와 유물에 PlayerDamaged 를 보내고
    // 체력이 0 이 되면 플레이어 스크립트에 Died 를 보낸다. 갓 모드이거나 이미 죽었으면 아무것도 하지 않고 false
    bool ApplyPlayerDamage(int damage);
    void ApplyEnemyKnockback(Enemy& enemy, float dirX, float dirY, float speed, bool fromParry = false);
    // 이 적의 패링 기절 틱. 적 정의의 parryStunTicks 가 있으면 그것, 없으면 combat.json 의 knockback.parryStunTicks 다
    int ParryStunTicksOf(const Enemy& enemy) const;
    void StepKnockback(float& x, float& y, float radius, float& vx, float& vy, int& ticks,
                       bool blockDoors = false) const;
    void StepEnemyKnockback(Enemy& enemy);
    void ApplyDirectEnemyDamage(Enemy& enemy, int damage);
    bool FindCollidingPillar(float cx, float cy, float radius, int& outTx, int& outTy) const;
    // 원·사각형과 겹치는 현재 방의 항아리·해골 더미를 위 줄부터, 왼쪽부터 모두 부수고 부순 개수를 돌려준다
    int BreakTilesInCircle(float cx, float cy, float radius);
    int BreakTilesInBox(const AttackHitbox& box);
    void UpdatePlayerDistanceField();
    bool HasLineOfSight(float ax, float ay, float bx, float by, float radius) const;
    Actor* FindActorByInstance(int instance);
    const Actor* FindActorByInstance(int instance) const;
    Enemy* FindEnemyByInstance(int instance);
    const Enemy* FindEnemyByInstance(int instance) const;
    SpikeTrap* FindSpikeByInstance(int instance);
    const SpikeTrap* FindSpikeByInstance(int instance) const;
    // 이동을 반지름의 절반 이하 조각으로 나눠 조각마다 축별 충돌을 본다. 막힌 축은 벽 앞까지만 가고 다른 축은 계속 간다
    // (모서리를 지나 다시 열리면 남은 조각에서 다시 간다)
    void TryMove(float& x, float& y, float radius, float dx, float dy, bool blockDoors = false) const;
    // 플레이어 이동·구르기. 거의 한 축으로 움직이다 벽·기둥 모서리에 kCornerNudgeMax 이하로 걸려 멈추면,
    // 한쪽만 열린 수직 방향으로 같은 속도만큼 미끄러뜨린다. 대각 입력과 평평한 벽은 건드리지 않는다
    void MovePlayer(float dx, float dy);
    // TryMove·적 넉백이 한 틱 이동을 나눌 조각 수. 1 이상, 상한이 있다
    static int MoveSubsteps(float dx, float dy, float radius);
    bool CollidesCircleWithMap(float cx, float cy, float radius, bool blockDoors = false) const;
    void EmitSfx(SfxId sfx);
    // (dirX, dirY) 를 중심으로 ±spreadRad 범위에 count 개를 뿌린다. 방향이 0 이면 사방으로 뿌린다.
    // 풀이 차면 가장 오래 전에 쓴 칸부터 덮어쓴다. 연출 전용 난수(fxRng_)만 쓰므로 게임 난수 순서에 영향이 없다
    void SpawnParticles(ParticleKind kind, float x, float y, int count, float dirX, float dirY, float spreadRad,
                        float speedMin, float speedMax, int life);
    void StepParticles();
    float FxRandom01();
    // 사건별 연출 묶음. 파티클과 화면 흔들림을 함께 건다. 좌표는 월드 픽셀이다
    void FxEnemyHit(float x, float y, float dirX, float dirY, bool shake);
    void FxGuard(float x, float y, float dirX, float dirY);
    void FxParry(float x, float y);
    void FxWallSlam(float x, float y);
    void FxPillarCrash(float x, float y);
    void FxShatter(float x, float y, TileKind kind);
    void FxRollDust(float x, float y, float dirX, float dirY);
    void FxClank(float x, float y, float dirX, float dirY);
    void FxSpin(float x, float y);

    loom::ScriptRuntime runtime_;
    std::vector<std::filesystem::path> scriptMods_;
    std::vector<std::filesystem::path> dataMods_;
    std::shared_ptr<loom::StandardRandom> random_;  // 스크립트 표준 라이브러리 난수. Reset 이 런 시드로 맞춘다
    GameData data_ = GameData::BuiltinDefaults();
    std::string gameModeScript_ = "StandardMode";
    framework::ScriptSlot gameMode_;
    // 유물 슬롯마다 그 유물 스크립트. 스크립트가 없는 유물이면 비어 있다
    std::array<framework::ScriptSlot, kMaxRelicSlots> relicScripts_{};
    framework::ScriptSlot skillScript_;
    Input currentInput_{};
    AttackHitbox lastAttackHitbox_{};
    RoomTemplateSet roomTemplates_;
    DungeonFloor floor_;
    int floorNumber_ = 1;
    uint64_t seed_ = 1;
    int currentRoomIndex_ = 0;
    RoomTransition transition_{};
    std::array<std::string, kMaxRelicSlots> relicSlots_{};
    RunState runState_ = RunState::Playing;
    int runEndTicks_ = 0;
    std::vector<RelicPedestal> pedestals_;
    std::vector<SkillPedestal> skillPedestals_;
    std::vector<WeaponPedestal> weaponPedestals_;
    std::vector<UpgradePedestal> upgradePedestals_;
    FloorStairs stairs_{};
    std::vector<HeartPickup> heartPickups_;
    std::vector<GoldPickup> goldPickups_;
    std::vector<DropPickup> dropPickups_;
    std::vector<ShopShelf> shopShelves_;
    std::vector<UnlockAltar> unlockAltars_;
    MetaProgress meta_;
    bool metaChanged_ = false;
    framework::ScriptSlot altarScript_;  // 지금 방의 제단 스크립트(Altar 또는 CurseAltar)
    CurseAltar curseAltar_;
    int runRoomsCleared_ = 0;   // 이번 런에서 클리어한 전투 방 수
    int runBossesKilled_ = 0;
    bool runShardsAwarded_ = false;
    RunStats runStats_;
    RunEndChoice endChoice_ = RunEndChoice::NewSeed;
    bool endMenuMoveHeld_ = true;
    // 이번 런의 해금 목록. Reset 이 메타 진행에서 복사하고(RetryRun 이면 그대로 두고) 제단에서 해금하면 더한다. 보상 풀은 이것만 본다
    std::vector<std::string> runUnlocks_;
    bool replay_ = false;
    framework::ObjectTable<Npc> npcs_;  // 방 단위. 방을 나갈 때 비운다
    DialogueState dialogue_;
    bool roomDamaged_ = false;
    std::vector<int> playerDistField_;
    std::vector<int> playerDistQueue_;
    bool playerDistFieldDirty_ = true;

    Player player_;
    framework::ObjectTable<Enemy> enemies_;  // 방 단위. 죽은 적은 시체로 남고 방을 나갈 때 비운다
    framework::ObjectTable<SpikeTrap> spikeTraps_;
    framework::ScriptSlot roomController_;
    std::vector<Projectile> projectiles_;
    int hitstopTicks_ = 0;
    framework::ScreenShake shake_{};
    std::array<Particle, kMaxParticles> particles_{};
    size_t nextParticle_ = 0;
    uint32_t fxRng_ = 1;
    bool bufferedAttack_ = false;
    bool bufferedGuardPress_ = false;
    bool bufferedRoll_ = false;
    bool bufferedSkill_ = false;
    int attackBufferTicks_ = 0;
    int rollBufferTicks_ = 0;
    int guardBufferTicks_ = 0;
    int64_t tick_ = 0;
    bool godMode_ = false;
    bool noCooldown_ = false;
    std::vector<std::string> logs_;
    std::vector<SfxId> sfxEvents_;
};

}  // namespace game
