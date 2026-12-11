#pragma once

#include <array>

namespace survivor {

// 히트박스 모양. 그리기만 다르고 판정은 모두 원이다. 호스트 enum HitboxLook 의 멤버다
enum class HitboxLook { Bolt, Blade, Aura, Flame, Slash, Bottle, Burst, Shot, Bone, Count };

// 스크립트 없는 적(군체·무리)의 원거리 공격. range 가 0 이면 쏘지 않고 몸통 박치기만 한다.
// 쿨타임이 끝났고 플레이어가 range 안이면 플레이어 쪽으로 적 탄을 하나 쏜다. 군체 적은 holdDistance 안으로 다가가지 않는다
struct RangedAttack {
    float range = 0.0f;         // 쏘기 시작하는 거리(가운데끼리)
    float holdDistance = 0.0f;  // 군체 적이 멈춰 서는 거리. 0 이면 끝까지 쫓는다
    int cooldown = 0;           // 쏘는 간격(틱). 띄운 뒤 첫 발도 이만큼 기다린다
    float shotSpeed = 0.0f;     // 초당 픽셀
    float shotRadius = 0.0f;
    int shotDamage = 0;
    int shotTicks = 0;          // 탄 수명(틱)
    HitboxLook shotLook = HitboxLook::Shot;
};

// 적 종류. 호스트 enum EnemyKind 의 멤버가 이 표의 이름과 순서다. 어느 층으로 띄우든 이 수치로 시작한다
struct EnemyKindInfo {
    const char* name;
    float radius;  // 픽셀
    float speed;   // 초당 픽셀
    int hp;        // 시작 체력이자 최대 체력
    int damage;    // 플레이어와 겹치면 주는 피해
    int xp;        // 쓰러지면 떨어뜨리는 보석의 경험치
    bool chest = false;  // 쓰러지면 보물 상자를 떨어뜨린다
    bool boss = false;   // 살아 있으면 화면 위에 체력 막대를 그린다
    RangedAttack ranged{};  // 스크립트 없는 적의 원거리 공격. 개체 적은 스크립트가 쏜다
};

inline constexpr std::array<EnemyKindInfo, 6> kEnemyKinds{{
    {"Bat", 4.0f, 45.0f, 3, 1, 1},
    {"Zombie", 6.0f, 24.0f, 12, 2, 3},
    {"Brute", 9.0f, 18.0f, 40, 4, 10},
    {"Knight", 8.0f, 30.0f, 150, 6, 20, true},
    {"Lich", 14.0f, 21.0f, 2500, 10, 50, false, true},
    {"Skeleton", 6.0f, 27.0f, 8, 2, 4, false, false, {110.0f, 80.0f, 150, 84.0f, 3.0f, 3, 120, HitboxLook::Bone}},
}};

// 서바이버 튜닝 값. 단위는 Docs/framework.md "월드 좌표와 틱" 규약이다(길이 픽셀, 속도 px/s, 가속도 px/s², 시간 길이 틱).
// 테스트는 이 값을 읽어 기대를 계산한다
struct Tuning {
    float playerRadius = 5.0f;
    float playerSpeed = 66.0f;
    int playerMaxHp = 100;
    // 맞은 뒤 다시 맞지 않는 틱
    int invulnTicks = 30;

    // 적이 이만큼 넘게 멀어지면 플레이어 앞쪽 스폰 고리로 옮긴다
    float relocateDistance = 320.0f;
    // 스폰 고리 반지름. 화면 대각선 절반보다 조금 크다
    float spawnRingRadius = 200.0f;
    int maxEnemies = 400;
    // 겹친 적끼리 한 틱에 밀어내는 비율(겹친 길이에 곱한다). 1 이면 한 틱에 겹침을 다 푼다
    float separationStrength = 0.4f;
    // 넉백 속도에 틱마다 곱하는 비율
    float knockbackDecay = 0.8f;
    // 맞은 적이 번쩍이는 틱
    int hitFlashTicks = 6;
    // 쓰러진 자리의 효과가 남는 틱
    int deathFxTicks = 12;
    // 보물 상자를 줍는 거리(플레이어 가운데에서)
    float chestPickupRadius = 10.0f;

    float gemRadius = 2.0f;
    // 보석이 끌려오기 시작하는 거리(Magnet 보정치 백분율을 곱한다). 끌려오는 속도는 gemAccel(px/s²)로 늘어 gemMaxSpeed(px/s)까지다
    float magnetRadius = 28.0f;
    float gemAccel = 540.0f;
    float gemMaxSpeed = 240.0f;
    int maxGems = 300;

    // 레벨 n 에서 n+1 로 가는 데 필요한 경험치 = xpBase + xpGrowth * (n - 1)
    int xpBase = 5;
    int xpGrowth = 4;

    // 공간 격자 칸 크기
    float gridCell = 16.0f;
};

inline constexpr Tuning kTuning{};

}  // namespace survivor
