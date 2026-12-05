#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Dungeon.h"
#include "Loom/ScriptRuntime.h"
#include "GameData.h"
#include "Loom/Diagnostic.h"
#include "Loom/StdLib.h"
#include "Loom/Value.h"

namespace game {

inline constexpr int kTickRate = 60;
inline constexpr int kMapWidth = kRoomWidth;
inline constexpr int kMapHeight = kRoomHeight;
inline constexpr int kRoomSlideTicks = 20;
inline constexpr size_t kMaxRelicSlots = 6;
inline constexpr int kMaxFloors = 3;

inline constexpr int kPlayerAttackCooldownTicks = 24;
inline constexpr int kPlayerAttackVisualTicks = 10;
inline constexpr int kInputBufferTicks = 8;
inline constexpr int kAttackLungeTicks = 4;
inline constexpr float kAttackLungeSpeed = 6.5f;
inline constexpr float kPlayerAttackArcCos = 0.38268343f;  // 전방 135도 부채꼴(cos 67.5도)
inline constexpr float kPlayerAttackHalfWidth = 0.9f;
inline constexpr float kPlayerAttackForwardOffset = 0.45f;
inline constexpr float kPlayerBeamSpeed = 9.5f;
inline constexpr float kPlayerBeamMaxDistance = 6.5f;
inline constexpr float kPlayerBeamRadius = 0.48f;

inline constexpr float kGuardMoveSpeedScale = 0.5f;
inline constexpr float kShieldFrontDotMin = 0.15f;
inline constexpr int kBaseParryWindowTicks = 10;
inline constexpr int kMinParryWindowTicks = 2;
inline constexpr int kParryDecayStepTicks = 3;
inline constexpr int kParryRecoveryTicks = 45;

inline constexpr int kRollDurationTicks = 14;
inline constexpr int kRollIFrameTicks = 10;
inline constexpr float kRollSpeedScale = 2.2f;
inline constexpr float kRollRecoverySpeedScale = 0.5f;
inline constexpr int kRollCooldownTicks = 40;

inline constexpr int kBaseGuardStamina = 3;
inline constexpr int kGuardStaminaRegenDelayTicks = 120;
inline constexpr int kGuardBreakStunTicks = 36;
inline constexpr int kGuardBreakDamage = 1;

inline constexpr int kParryCounterTicks = 120;
inline constexpr int kParryCounterDamageBonus = 1;
inline constexpr float kParryCounterBeamRangeScale = 1.5f;

inline constexpr int kHurtFlashTicks = 8;
inline constexpr int kGuardFlashTicks = 8;
inline constexpr int kParryFlashTicks = 12;
inline constexpr int kPlayerInvulnTicks = 24;
inline constexpr int kEnemyAttackFlashTicks = 10;

inline constexpr int kSwordHitstopTicks = 3;
inline constexpr int kParryHitstopTicks = 6;
inline constexpr int kPlayerHurtHitstopTicks = 3;

inline constexpr int kKnockbackTicks = 10;
inline constexpr float kKnockbackDecay = 0.80f;
inline constexpr float kSwordKnockbackSpeed = 11.0f;
inline constexpr float kGuardKnockbackSpeed = 8.0f;
inline constexpr float kHurtKnockbackSpeed = 9.0f;
inline constexpr float kParryEnemyKnockbackSpeed = 13.0f;
inline constexpr int kParryStunTicks = 48;

inline constexpr float kReflectedProjectileSpeedScale = 1.4f;
inline constexpr int kReflectedProjectileDamageBonus = 1;

inline constexpr float kRelicPickupRange = 1.35f;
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
};

constexpr int ParryWindowForDecay(int decayCount) {
    int reduced = kBaseParryWindowTicks - (decayCount > 0 ? decayCount : 0) * kParryDecayStepTicks;
    return reduced > kMinParryWindowTicks ? reduced : kMinParryWindowTicks;
}

struct Input {
    float moveX = 0.0f;
    float moveY = 0.0f;
    bool attack = false;
    bool guard = false;
    bool guardPressed = false;
    bool roll = false;
    bool skill = false;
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
    int stamina = kBaseGuardStamina;
    int maxStamina = kBaseGuardStamina;
    int staminaRegenTicks = 0;
    int breakTicks = 0;
};

struct RollState {
    int ticks = 0;
    int cooldownTicks = 0;
    int durationTicks = kRollDurationTicks;
    int iFrameTicks = kRollIFrameTicks;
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

struct Actor {
    int instance = -1;
    Faction faction = Faction::Enemy;
    std::string defId;

    float x = 0.0f;
    float y = 0.0f;
    float radius = 0.35f;
    float speed = 2.0f;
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
    bool isBoss = false;
    int phase = 1;

    bool IsRolling() const { return roll.ticks > 0; }
    bool IsRollInvuln() const { return roll.ticks > (roll.durationTicks - roll.iFrameTicks); }
};

struct Player : Actor {
    Player() {
        faction = Faction::Player;
        x = 10.0f;
        y = 5.5f;
        radius = 0.35f;
        speed = 5.0f;
        hp = 5;
        maxHp = 5;
        damage = 1;
    }

    float attackRange = 1.6f;
    bool prevGuardInput = false;
    int parryCounterTicks = 0;
    bool lastAttackWasCounter = false;

    std::string equippedSkillId;
    std::string equippedWeaponId;
    int skillCooldownTicks = 0;
    int skillMaxCooldownTicks = 0;
    int skillVisualTicks = 0;

    PlayerMods mods;
};

struct Enemy : Actor {
    Enemy() {
        faction = Faction::Enemy;
        x = 11.5f;
        y = 6.5f;
        radius = 0.38f;
        speed = 2.0f;
        hp = 3;
        maxHp = 3;
        damage = 1;
    }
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
    float radius = 0.16f;
    int damage = 1;
    float maxDistance = 24.0f;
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
    float speed = 7.0f;
    float radius = 0.16f;
    int damage = 1;
    float maxDistance = 24.0f;
    int lifeTicks = 180;
    int sourceEnemyInstance = -1;
    uint64_t ignorePlayerAttackId = 0;
    bool empowered = false;
};

struct EnemySpawnDesc {
    std::string scriptName = "Enemy";
    float x = 11.5f;
    float y = 6.5f;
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

struct SkillPedestal {
    int roomIndex = -1;
    int tx = 0;
    int ty = 0;
    std::string skillId;
    bool taken = false;
};

struct WeaponPedestal {
    int roomIndex = -1;
    int tx = 0;
    int ty = 0;
    std::string weaponId;
    bool taken = false;
};

struct FloorStairs {
    int roomIndex = -1;
    int tx = 0;
    int ty = 0;
    bool active = false;
};

struct HeartPickup {
    int roomIndex = -1;
    float x = 0.0f;
    float y = 0.0f;
    bool taken = false;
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

    bool LoadRooms(const std::filesystem::path& dir, std::string& error);
    bool LoadRoomUnits(std::span<const RoomTemplateUnit> units, std::string& error);
    bool LoadData(const std::filesystem::path& dir, std::string& error);
    bool LoadDataUnits(std::span<const GameDataUnit> units, std::string& error);
    const GameData& Data() const { return data_; }
    const EnemyDef* FindEnemyDef(std::string_view id) const { return data_.FindEnemy(id); }

    void SetGameMode(std::string scriptName);
    std::string_view GameMode() const { return gameModeScript_; }

    bool ReloadScripts(const std::filesystem::path& dir, std::string& error);
    bool LoadScript(const std::filesystem::path& path, std::string& error);
    bool LoadScripts(const std::filesystem::path& dir, std::string& error);
    bool LoadUnits(std::span<const loom::SourceUnit> units, std::string& error);
    bool LoadSource(std::string_view source, std::string& error);
    bool LoadBytecode(std::span<const uint8_t> bytes, std::string& error);

    void NewRun(uint64_t seed);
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
    void ForceClearRoom();
    bool TeleportToRoom(int roomIndex);
    bool JumpToFloor(int floorNumber);
    int SpawnEnemyById(std::string_view enemyId, float x, float y);
    int SpawnEnemyNearPlayer(std::string_view enemyId);
    int SpawnEnemy(const EnemySpawnDesc& desc);
    int SpawnProjectile(const ProjectileSpawnDesc& desc);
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
    bool GrantRelic(std::string_view relicId);
    bool HasRelic(std::string_view relicId) const;
    int RelicCount() const;
    bool EquipSkill(std::string_view skillId);
    bool EquipWeapon(std::string_view weaponId);
    const CombatConfig& Combat() const { return data_.combat; }
    const std::vector<RelicPedestal>& Pedestals() const { return pedestals_; }
    const std::vector<SkillPedestal>& SkillPedestals() const { return skillPedestals_; }
    const std::vector<WeaponPedestal>& WeaponPedestals() const { return weaponPedestals_; }
    const FloorStairs& Stairs() const { return stairs_; }
    int FloorNumber() const { return floorNumber_; }
    bool IsNearStairs() const;
    const std::vector<HeartPickup>& HeartPickups() const { return heartPickups_; }
    const RelicPedestal* PedestalAt(int roomIndex, int tx, int ty) const;
    const RelicPedestal* NearbyPedestal() const;
    const SkillPedestal* NearbySkillPedestal() const;
    const WeaponPedestal* NearbyWeaponPedestal() const;

    const Player& PlayerState() const { return player_; }
    AttackHitbox PlayerAttackHitbox() const;
    const std::vector<Enemy>& Enemies() const { return enemies_; }
    const Enemy& EnemyState(size_t index = 0) const { return enemies_.at(index); }
    const std::vector<Projectile>& Projectiles() const { return projectiles_; }
    const std::vector<SpikeTrap>& SpikeTraps() const { return spikeTraps_; }
    SpikePhase SpikePhaseAt(int tx, int ty) const;
    int AliveEnemyCount() const;
    std::string_view EnemyStateName(size_t index = 0) const;
    std::string_view PlayerStateName() const;
    std::string_view PlayerScriptName() const;
    loom::ObjectHandle PlayerHandle() const;
    int HitstopTicks() const { return hitstopTicks_; }
    bool IsWall(int tx, int ty) const;
    bool IsRoomWall(int roomIndex, int tx, int ty) const;
    int64_t TickCount() const { return tick_; }
    const std::vector<std::string>& Logs() const { return logs_; }
    std::vector<SfxId> ConsumeSfxEvents();
    const std::vector<SfxId>& PendingSfxEvents() const { return sfxEvents_; }
    const std::vector<loom::Diagnostic>& RuntimeErrors() const { return runtime_.RuntimeErrors(); }
    const loom::Module* ScriptModule() const { return runtime_.Module(); }
    const loom::Host& Host() const { return runtime_.Host(); }
    const loom::Scheduler* ScriptScheduler() const { return runtime_.Scheduler(); }
    void SetTraceHooks(loom::TraceHooks hooks) { runtime_.SetTraceHooks(std::move(hooks)); }

private:
    enum class IncomingHitResult : uint8_t { Hit, Guarded, Parried, Ignored };

    void RegisterHost();
    bool HasScript(std::string_view name) const;
    void PopulatePedestals();
    void RefreshPedestals();
    bool TryPickupNearbyRelic();
    bool TryPickupNearbySkill();
    bool TryPickupNearbyWeapon();
    bool TryUseStairs();
    void AdvanceToNextFloor();
    // 새 층을 만들고 시작 방에 들어간다. 이전 층의 적·보상·투사체, 플레이어 일시 상태·입력 버퍼를 비우고 런 상태를 Playing 으로 둔다
    void EnterFloor(int floorNumber);
    // 방·층을 옮길 때 이어지면 안 되는 플레이어 일시 상태(가드·구르기·공격 연출·런지·넉백)와 입력 버퍼를 비운다
    void ResetPlayerTransientState();
    void OnBossFloorCleared();
    void OpenFloorStairs();
    void SpawnSkillReward();
    void SpawnWeaponReward();
    void PopulateStartWeapons();
    void SpawnRelicChoice(int count);
    void TriggerVictory();
    void RestoreGuardStamina(int amount);
    void UpdateHazardTiles();
    void ApplyCurrentRoomSpawn();
    void SpawnGameMode();
    void NotifyGameMode(std::string_view eventName);
    void NotifyRelics(std::string_view eventName, std::span<const loom::Value> args = {});
    // 유물 스크립트가 enter 에서 건 효과(mods)를 지우고 장착한 유물 스크립트를 슬롯 순서대로 다시 띄운다
    void RespawnRelicScripts();
    // 슬롯에 돌던 유물 스크립트 인스턴스를 없애고 그 슬롯 유물의 스크립트를 새로 띄운다
    void SpawnRelicScript(size_t slot);
    // 화면 로그에 한 줄을 더한다. 최근 8줄만 남긴다
    void PushLog(std::string line);
    void SpawnPlayerScript();
    void SendPlayerEvent(std::string_view eventName);
    void StepPlayerPhysics(const Input& activeInput, float mx, float my, float len);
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
    void PlayerMeleeBox(float forwardOffset, float range, float halfWidth, int damageBonus, float knockbackScale,
                        int lungeTicks, float lungeSpeed);
    void FirePlayerSwordBeam(bool empowered);
    void UpdateProjectiles();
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
    void StepKnockback(float& x, float& y, float radius, float& vx, float& vy, int& ticks,
                       bool blockDoors = false) const;
    void StepEnemyKnockback(Enemy& enemy);
    void ApplyDirectEnemyDamage(Enemy& enemy, int damage);
    bool FindCollidingPillar(float cx, float cy, float radius, int& outTx, int& outTy) const;
    void UpdatePlayerDistanceField();
    bool HasLineOfSight(float ax, float ay, float bx, float by, float radius) const;
    Actor* FindActorByInstance(int instance);
    const Actor* FindActorByInstance(int instance) const;
    Actor* FindActorByHandle(loom::ObjectHandle handle);
    const Actor* FindActorByHandle(loom::ObjectHandle handle) const;
    Enemy* FindEnemyByInstance(int instance);
    const Enemy* FindEnemyByInstance(int instance) const;
    SpikeTrap* FindSpikeByInstance(int instance);
    const SpikeTrap* FindSpikeByInstance(int instance) const;
    Enemy* FindEnemyByHandle(loom::ObjectHandle handle);
    const Enemy* FindEnemyByHandle(loom::ObjectHandle handle) const;
    // 이동을 반지름의 절반 이하 조각으로 나눠 조각마다 축별 충돌을 본다. 막힌 축은 벽 앞까지만 가고 다른 축은 계속 간다
    // (모서리를 지나 다시 열리면 남은 조각에서 다시 간다)
    void TryMove(float& x, float& y, float radius, float dx, float dy, bool blockDoors = false) const;
    // TryMove·적 넉백이 한 틱 이동을 나눌 조각 수. 1 이상, 상한이 있다
    static int MoveSubsteps(float dx, float dy, float radius);
    bool CollidesCircleWithMap(float cx, float cy, float radius, bool blockDoors = false) const;
    void EmitSfx(SfxId sfx);

    loom::ScriptRuntime runtime_;
    std::shared_ptr<loom::StandardRandom> random_;
    GameData data_ = GameData::BuiltinDefaults();
    std::string gameModeScript_ = "StandardMode";
    int gameModeInstance_ = -1;
    // 슬롯마다 그 유물 스크립트 인스턴스 번호. 스크립트가 없으면 -1
    std::array<int, kMaxRelicSlots> relicInstances_ = MakeEmptyRelicInstances();
    static constexpr std::array<int, kMaxRelicSlots> MakeEmptyRelicInstances() {
        std::array<int, kMaxRelicSlots> out{};
        out.fill(-1);
        return out;
    }
    int skillInstance_ = -1;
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
    FloorStairs stairs_{};
    std::vector<HeartPickup> heartPickups_;
    bool roomDamaged_ = false;
    std::vector<int> playerDistField_;
    bool playerDistFieldDirty_ = true;

    Player player_;
    std::vector<Enemy> enemies_;
    std::vector<int> instanceToEnemy_;
    std::vector<SpikeTrap> spikeTraps_;
    std::vector<int> instanceToSpike_;
    int roomControllerInstance_ = -1;
    std::vector<Projectile> projectiles_;
    int hitstopTicks_ = 0;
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
