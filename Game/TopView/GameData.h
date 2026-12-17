#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Loom/Proto.h"
#include "Loom/RuntimeTools.h"

namespace game {

// 데이터 파일 하나. name 은 데이터 폴더 기준 파일 이름(종류를 가린다), modDir 은 모드에서 온 파일이면 그 모드 데이터 폴더(오류 앞에 붙인다)
struct GameDataUnit {
    std::string name;
    std::string content;
    std::string modDir;
};

enum class EnemySpriteStyle : uint8_t {
    Generic,
    Slime,
    Archer,
    Knight,
    Boss,
    BogToad,
    SporeMage,
    CinderImp,
    AbyssalWarden,
    MireHydra,
    AbyssalLord,
};

// Data/enemies.json의 적 정의 1건
struct EnemyFieldOverride {
    enum class Kind : uint8_t { Int, Float, Bool };
    std::string name;
    Kind kind = Kind::Int;
    int64_t intValue = 0;
    double floatValue = 0.0;
    bool boolValue = false;

    // 스폰할 때 스크립트 필드 초기값으로 넣는 값. kind 가 값의 타입이다
    loom::Value ToValue() const {
        switch (kind) {
            case Kind::Float: return loom::Value::Float(floatValue);
            case Kind::Bool: return loom::Value::Bool(boolValue);
            case Kind::Int: break;
        }
        return loom::Value::Int(intValue);
    }
};

// speed 는 px/s, radius 는 월드 픽셀이다
struct EnemyDef {
    std::string id;
    std::string script;
    int hp = 3;
    float speed = 32.0f;
    int damage = 1;
    float radius = 6.08f;
    bool isBoss = false;
    bool ignoresWater = false;
    bool ignoresLava = false;
    int spriteRow = 2;
    EnemySpriteStyle spriteStyle = EnemySpriteStyle::Generic;
    std::vector<EnemyFieldOverride> fields;
    // 패링 기절(보스는 그로기) 틱. 0 이면 combat.json 의 knockback.parryStunTicks 를 쓴다(World::ParryStunTicksOf)
    int parryStunTicks = 0;
};

struct EncounterEntry {
    int floor = 1;
    std::string tier;
    int slots = 2;
    std::vector<std::vector<std::string>> variants;
};

// Data/relics.json의 유물 정의. 정적 스탯 보너스와 선택적 Loom 훅 스크립트를 함께 가진다
struct RelicDef {
    std::string id;
    std::string name;
    std::string color = "gold";
    int atlasCol = 0;
    int maxHpBonus = 0;
    int healOnPickup = 0;
    int attackDamageBonus = 0;
    float speedScale = 1.0f;
    int parryWindowBonusTicks = 0;
    int guardStaminaBonus = 0;
    std::string script;
};

// Data/skills.json 의 스킬 1건. atlasCol 은 아틀라스 9행 스킬 아이콘 칸(0~15, 필수)이다
struct SkillDef {
    std::string id;
    std::string name;
    std::string script;
    int cooldownTicks = 120;
    int atlasCol = -1;
};

// Data/weapons.json 의 무기 1건. atlasCol 은 아틀라스 무기 아이콘 행의 열이고, parryWindowBonusTicks 는 이 무기를 든 동안
// 패링 창에 더하는 틱이다(유물 보너스와 더한다)
struct WeaponDef {
    std::string id;
    std::string name;
    std::string script;
    int cooldownTicks = 24;
    int atlasCol = 3;
    int parryWindowBonusTicks = 0;
};

// Data/shop.json 의 상점 물건 1건. shelf 번호가 같은 물건 가운데 하나가 그 번호의 진열대에 오른다.
// 효과 필드는 산 순간 한 번 적용한다(heal 은 maxHp 를 올린 뒤 채우고, shield 는 combat.json drops.maxShield 에서 멈추고,
// rollCooldownScale 은 구르기 쿨타임 배율에 곱한다). price 는 1층 가격이고 층이 오르면 ShopPriceOnFloor 로 올린다
struct ShopItemDef {
    std::string id;
    std::string name;
    int shelf = 0;
    int price = 1;
    int heal = 0;
    int maxHp = 0;
    int guardStamina = 0;
    int shield = 0;
    float rollCooldownScale = 1.0f;
    int atlasCol = 0;
};

// Data/upgrades.json 의 체급 강화 1건. 보스 처치 보상 받침대에서 집는 순간 한 번 적용하고 런이 끝날 때까지 남는다.
// heal 은 maxHp 를 올린 뒤 채우고, rollCooldownScale 은 구르기 쿨타임에 곱한다(1 이면 그대로). 아이콘은 아틀라스 8행 atlasCol 칸이다
struct UpgradeDef {
    std::string id;
    std::string name;
    int atlasCol = 0;
    int attackDamage = 0;
    int maxHp = 0;
    int heal = 0;
    int guardStamina = 0;
    float rollCooldownScale = 1.0f;
};

// 체급 강화 효과를 화면 안내용 짧은 영어 문구로 만든다(예: "ATK +1, Max HP +2"). 효과가 없는 필드는 건너뛴다
std::string DescribeUpgrade(const UpgradeDef& def);

// 진열대 번호에 맞는 물건이 하나도 없으면 그 진열대는 유물을 relicPrice(1층 가격)에 판다.
// floorPriceStep 은 한 층 오를 때마다 1층 가격에 더하는 비율이다
struct ShopConfig {
    int relicPrice = 25;
    float floorPriceStep = 0.0f;
    std::vector<ShopItemDef> items;
};

// floorNumber 층의 가격: round(basePrice x (1 + floorPriceStep x (floorNumber - 1))), 1 이상
int ShopPriceOnFloor(const ShopConfig& shop, int basePrice, int floorNumber);

// 상점 물건 효과를 화면 안내용 짧은 영어 문구로 만든다(예: "Shield +2"). DescribeUpgrade 와 같은 표기를 쓴다
std::string DescribeShopItem(const ShopItemDef& def);

// Data/unlocks.json 의 해금 1건. 목록에 오른 유물·무기·스킬은 해금하기 전까지 보상 풀(보물·보상 방 유물, 상점 유물,
// 보스 보상, 시작 방 무기 거치대)에서 빠진다. 기본 무기·기본 스킬은 올릴 수 없다
enum class UnlockKind : uint8_t { Relic, Weapon, Skill };

struct UnlockDef {
    std::string id;
    UnlockKind kind = UnlockKind::Relic;
    int cost = 1;
};

// 메타 성장 설정. 런이 끝나면 shardsPerRoom x 클리어한 전투 방 수 + shardsPerBoss x 쓰러뜨린 보스 수만큼 영혼 조각을 준다.
// 시작 방 해금 제단은 unlocks 순서대로 아직 해금하지 않은 것부터 올린다
struct MetaConfig {
    int shardsPerRoom = 1;
    int shardsPerBoss = 5;
    std::vector<UnlockDef> unlocks;
};

// Data/curse.json. 2층부터 층 시작 방의 저주 제단이 최대 체력 hpCost 를 받고 relics 중 하나 또는 골드를 준다.
// 유물은 층 시드로 섞은 relics 순서에서 가지지 않았고 해금한 첫째, 골드는 gold(1층 값)를 ShopPriceOnFloor 로 올린 값이다.
// relics 가 비어 있으면 제단을 두지 않는다
struct CurseConfig {
    int hpCost = 1;
    int gold = 0;
    std::vector<std::string> relics;
};

// Data/combat.json. 길이는 월드 픽셀, 속도는 px/s, 시간은 틱이다(Docs/framework.md "월드 좌표와 틱")
struct CombatConfig {
    // player
    int playerMaxHp = 5;
    float playerSpeed = 80.0f;
    float playerRadius = 5.6f;
    int playerAttackDamage = 1;
    float playerAttackRange = 16.0f;
    int playerGuardStamina = 3;
    std::string defaultSkill = "DashStrike";
    std::string defaultWeapon = "Sword";

    // attack
    int attackCooldownTicks = 16;
    int attackVisualTicks = 10;
    int attackSweepTicks = 6;

    // charge (A 홀드 차지와 회전 베기)
    int chargeTicks = 30;
    float chargeMoveSpeedScale = 0.75f;
    int spinTicks = 12;
    float spinRadius = 32.0f;
    int spinDamageScale = 2;
    float spinKnockbackScale = 1.6f;
    float attackArcCos = 0.38268343f;
    float beamSpeed = 184.0f;
    float beamMaxDistance = 72.0f;
    float beamRadius = 3.52f;

    // guard
    float guardMoveSpeedScale = 0.5f;
    float shieldFrontDotMin = 0.15f;
    int baseParryWindowTicks = 10;
    int minParryWindowTicks = 2;
    int parryDecayStepTicks = 3;
    int parryRecoveryTicks = 45;
    int guardStaminaRegenDelayTicks = 120;
    int guardBreakStunTicks = 36;
    int guardBreakDamage = 1;
    int parryCounterTicks = 120;
    int parryCounterDamageBonus = 1;
    float parryCounterBeamRangeScale = 1.5f;

    // roll
    int rollDurationTicks = 14;
    int rollIFrameTicks = 10;
    float rollSpeedScale = 2.2f;
    float rollRecoverySpeedScale = 0.5f;
    int rollCooldownTicks = 40;

    // knockback & hitstop
    int knockbackTicks = 10;
    float knockbackDecay = 0.80f;
    float swordKnockbackSpeed = 176.0f;
    float guardKnockbackSpeed = 128.0f;
    float hurtKnockbackSpeed = 144.0f;
    float parryEnemyKnockbackSpeed = 208.0f;
    // 적 기절 틱. 기절(Actor::stunTicks)의 길이는 C++ 이 정하고 스크립트는 self.IsStunned 가 꺼질 때까지 기다린다.
    // parryStunTicks 는 적 정의에 값이 없을 때의 패링 기절, pillarCrashStunTicks 는 보스 기둥 충돌 기절, wallSlamStunTicks 는 기절 중 벽꿍 연장이다
    int parryStunTicks = 48;
    int pillarCrashStunTicks = 132;
    int wallSlamStunTicks = 30;
    float reflectedProjectileSpeedScale = 1.4f;
    int reflectedProjectileDamageBonus = 1;
    int swordHitstopTicks = 3;
    int parryHitstopTicks = 6;
    int playerHurtHitstopTicks = 3;

    // drops (파란 하트 방어막·강화 구슬)
    int maxShield = 3;
    int orbAttackBonus = 1;
    float orbSpeedScale = 1.25f;
};

struct GameData {
    std::vector<EnemyDef> enemies;
    std::vector<EncounterEntry> encounters;
    std::vector<RelicDef> relics;
    std::vector<SkillDef> skills;
    std::vector<WeaponDef> weapons;
    CombatConfig combat;
    ShopConfig shop;
    std::vector<UpgradeDef> upgrades;
    MetaConfig meta;
    CurseConfig curse;

    static GameData BuiltinDefaults();

    // dir 의 *.json 위에 mods(모드 데이터 폴더 Mods/<모드>/Data)를 차례로 얹어 LoadUnits 에 넘긴다. 같은 이름 파일은 뒤 폴더 것으로
    // 바꾸고, 앞선 층과 대소문자만 다른 이름(loom::CheckModOverlay)이 있으면 모드 폴더를 붙인 사유로 실패한다
    bool LoadDirectory(const std::filesystem::path& dir, std::string& error,
                       loom::FolderReader read = loom::ReadFolderFiles, std::span<const std::filesystem::path> mods = {});
    bool LoadUnits(std::span<const GameDataUnit> units, std::string& error);

    // 적 정의의 fields 가 그 정의 스크립트에 있는 필드이고 타입이 맞는지 module 에 대조한다. 맞지 않으면 첫 오류를, 맞으면 빈 문자열을 돌려준다.
    // 정의 스크립트가 module 에 없는 정의는 건너뛴다
    std::string CheckEnemyFields(const loom::Module& module) const;

    const EnemyDef* FindEnemy(std::string_view id) const;
    const RelicDef* FindRelic(std::string_view id) const;
    const SkillDef* FindSkill(std::string_view id) const;
    const WeaponDef* FindWeapon(std::string_view id) const;
    const ShopItemDef* FindShopItem(std::string_view id) const;
    const UpgradeDef* FindUpgrade(std::string_view id) const;
    const UnlockDef* FindUnlock(std::string_view id) const;
    // 해금 대상의 표시 이름(유물·무기·스킬 정의의 name). 정의가 없으면 id
    std::string_view UnlockName(const UnlockDef& def) const;
    std::vector<std::string> PickEncounter(std::string_view tier, size_t slotCount, uint64_t variantSeed) const;
    std::vector<std::string> PickEncounter(int floor, std::string_view tier, size_t slotCount,
                                           uint64_t variantSeed) const;
};

}  // namespace game
