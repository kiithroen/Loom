#pragma once

#include <array>

namespace survivor {

// 적 종류. 호스트 enum EnemyKind 의 멤버가 이 표의 이름과 순서다. 어느 층으로 띄우든 이 수치로 시작한다
struct EnemyKindInfo {
    const char* name;
    float radius;  // 픽셀
    float speed;   // 틱당 픽셀
    int hp;        // 시작 체력이자 최대 체력
    int damage;    // 플레이어와 겹치면 주는 피해
    int xp;        // 쓰러지면 떨어뜨리는 보석의 경험치
    bool chest = false;  // 쓰러지면 보물 상자를 떨어뜨린다
    bool boss = false;   // 살아 있으면 화면 위에 체력 막대를 그린다
};

inline constexpr std::array<EnemyKindInfo, 5> kEnemyKinds{{
    {"Bat", 4.0f, 0.75f, 3, 1, 1},
    {"Zombie", 6.0f, 0.4f, 12, 2, 3},
    {"Brute", 9.0f, 0.3f, 40, 4, 10},
    {"Knight", 8.0f, 0.5f, 150, 6, 20, true},
    {"Lich", 14.0f, 0.35f, 2500, 10, 50, false, true},
}};

// 서바이버 튜닝 값. 길이는 픽셀, 속도는 틱당 픽셀이다. 테스트는 이 값을 읽어 기대를 계산한다
struct Tuning {
    float playerRadius = 5.0f;
    float playerSpeed = 1.1f;
    int playerMaxHp = 100;
    // 맞은 뒤 다시 맞지 않는 틱
    int invulnTicks = 30;

    // 적이 이만큼 넘게 멀어지면 플레이어 앞쪽 스폰 고리로 옮긴다
    float relocateDistance = 320.0f;
    // 스폰 고리 반지름. 화면 대각선 절반보다 조금 크다
    float spawnRingRadius = 200.0f;
    int maxEnemies = 400;
    // 겹친 적끼리 밀어내는 비율(겹친 길이에 곱한다). 1 이면 한 틱에 겹침을 다 푼다
    float separationStrength = 0.4f;
    // 넉백 속도가 틱마다 줄어드는 비율
    float knockbackDecay = 0.8f;
    // 맞은 적이 번쩍이는 틱
    int hitFlashTicks = 6;
    // 쓰러진 자리의 효과가 남는 틱
    int deathFxTicks = 12;
    // 보물 상자를 줍는 거리(플레이어 가운데에서)
    float chestPickupRadius = 10.0f;

    float gemRadius = 2.0f;
    // 보석이 끌려오기 시작하는 거리(Magnet 보정치 백분율을 곱한다). 끌려오는 속도는 틱마다 gemAccel 씩 늘어 gemMaxSpeed 까지다
    float magnetRadius = 28.0f;
    float gemAccel = 0.15f;
    float gemMaxSpeed = 4.0f;
    int maxGems = 300;

    // 레벨 n 에서 n+1 로 가는 데 필요한 경험치 = xpBase + xpGrowth * (n - 1)
    int xpBase = 5;
    int xpGrowth = 4;

    // 공간 격자 칸 크기
    float gridCell = 16.0f;
};

inline constexpr Tuning kTuning{};

}  // namespace survivor
