#pragma once

namespace sideview {

// 횡스크롤 물리 튜닝 값. 길이는 월드 픽셀, 속도는 px/s, 가속도는 px/s², 시간 길이는 틱이다(Docs/coordinates.md).
// 테스트는 이 값을 읽어 기대를 계산한다
struct Tuning {
    float gravity = 900.0f;
    float maxFallSpeed = 300.0f;
    float runSpeed = 90.0f;
    // 점프를 시작할 때의 위쪽 속도
    float jumpSpeed = 300.0f;
    // 오르는 중에 점프 키를 떼면 위쪽 속도를 이 값까지 줄인다
    float jumpCutSpeed = 90.0f;
    // 대시는 dashTicks 틱 동안 입력 대신 바라보는 쪽으로 dashSpeed 로 달린다. 대시 중에 뛰면 착지할 때까지 공중 좌우 속도가 dashSpeed 다
    float dashSpeed = 180.0f;
    int dashTicks = 24;
    // 벽 미끄럼 중 낙하 속도의 한도
    float wallSlideSpeed = 60.0f;
    // 벽점프의 위쪽 속도. 뛴 뒤 wallKickTicks 틱 동안은 입력을 무시하고 벽 반대쪽으로 runSpeed 로 밀려난다
    float wallJumpSpeed = 270.0f;
    int wallKickTicks = 8;
    float playerWidth = 12.0f;
    float playerHeight = 22.0f;
    float mobWidth = 14.0f;
    float mobHeight = 14.0f;
    // 화면 좌우로 이만큼 넓힌 범위가 잡몹이 사는 범위다. 밖으로 나간 잡몹을 지우고, 안으로 들어온 스폰 지점에서 띄운다
    float cullMargin = 16.0f;
    // 문 전환: 셔터가 열리고 닫히는 틱, 카메라가 새 방으로 한 화면 흐르는 틱
    int doorTicks = 12;
    int scrollTicks = 48;
    // 샷. 화면에 maxShots 발까지 있을 수 있다. 차지샷은 크기와 피해가 다르다
    float shotSpeed = 240.0f;
    int maxShots = 3;
    float shotWidth = 6.0f;
    float shotHeight = 4.0f;
    int shotDamage = 1;
    float chargedShotWidth = 12.0f;
    float chargedShotHeight = 10.0f;
    int chargedShotDamage = 3;
    // 잡몹이 쏘는 탄의 한 변(정사각형). 속도와 피해는 스크립트가 쏠 때 정한다
    float enemyShotSize = 6.0f;
    // 맞은 잡몹이 번쩍이는 틱, 쓰러진 자리의 폭발이 남는 틱
    int hitFlashTicks = 6;
    int explosionTicks = 18;
    // 플레이어 체력과 피격. 맞으면 hurtTicks 틱 동안 입력 대신 맞은 쪽 반대로 hurtKnockSpeed 로 밀리고(처음에 위로 hurtLiftSpeed 로 튄다),
    // 맞은 뒤 invulnTicks 틱 동안 다시 맞지 않는다
    int playerMaxHp = 10;
    float hurtKnockSpeed = 60.0f;
    float hurtLiftSpeed = 120.0f;
    int hurtTicks = 16;
    int invulnTicks = 60;
    // 피격 색수차. 맞으면(쓰러지는 피격 포함) 화면 색수차가 hurtAberrationPx(캔버스 픽셀)에서 hurtAberrationTicks 틱 동안 0 까지 줄어든다
    float hurtAberrationPx = 2.0f;
    int hurtAberrationTicks = 20;
    // 체력이 다한 뒤 방 입구에서 다시 시작하기까지의 틱
    int respawnTicks = 90;
    // 슬라이드는 slideTicks 틱 동안 바라보는 쪽으로 slideSpeed 로 미끄러지고, 그동안 몸통 키가 slideHeight 다(발은 그대로).
    // 시간이 다 돼도 머리 위가 막혀 있으면 일어서지 못하고 같은 속도로 기어간다
    float slideSpeed = 150.0f;
    int slideTicks = 20;
    float slideHeight = 12.0f;
    // 어빌리티를 얻었을 때 화면 가운데 알림이 남는 틱
    int abilityBannerTicks = 150;
};

inline constexpr Tuning kTuning{};

}  // namespace sideview
