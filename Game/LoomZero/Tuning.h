#pragma once

namespace loomzero {

// LoomZero 물리 튜닝 값. 길이는 월드 픽셀, 속도는 px/s, 가속도는 px/s², 시간 길이는 틱이다(Docs/coordinates.md).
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
    // 플레이어 피격 판정(World::PlayerHurtBox). 지형 몸통 안에서 가로 가운데에 두고 아래끝을 발에서 playerHurtFootGap 위에 둔다.
    // 그림의 색 실루엣(외곽선 제외) 몸통 안쪽에 맞춰, 적 탄·잡몹이 그림에 눈에 띄게 겹쳐야 맞는다
    float playerHurtWidth = 8.0f;
    float playerHurtHeight = 18.0f;
    float playerHurtFootGap = 2.0f;
    float mobWidth = 14.0f;
    float mobHeight = 14.0f;
    // 화면을 좌우로 cullMargin, 위아래로 cullMarginY 만큼 넓힌 범위가 잡몹이 사는 범위다. 밖으로 나간 잡몹을 지우고,
    // 안으로 들어온 스폰 지점에서 띄운다
    float cullMargin = 16.0f;
    float cullMarginY = 16.0f;
    // 문 전환: 셔터가 열리고 닫히는 틱, 카메라가 새 방으로 한 화면 흐르는 틱
    int doorTicks = 12;
    int scrollTicks = 48;
    // 샷. 화면에 maxShots 발까지 있을 수 있다. 차지샷은 크기와 피해가 다르다
    float shotSpeed = 240.0f;
    int maxShots = 3;
    float shotRadius = 3.0f;
    int shotDamage = 1;
    float chargedShotRadius = 6.0f;
    int chargedShotDamage = 3;
    // 잡몹이 쏘는 탄의 판정 반지름(지형·플레이어). 그린 탄의 밝은 심지 크기라 바깥 고리와 블룸은 판정 밖이다.
    // 속도와 피해는 스크립트가 쏠 때 정한다
    float enemyShotRadius = 2.0f;
    // 세이버 패링(연습 설정 saberParry). 베기의 공격 상자가 처음 켜진 판정부터 parryWindowTicks 번의 판정(히트스톱 틱은 세지 않는다) 안에
    // 상자에 닿은 적 탄은 parryShotSpeed 로 되돌아가 플레이어 샷처럼 잡몹을 parryShotDamage 만큼 맞히고, 그 뒤에 닿은 탄은 지워진다.
    // 되돌리면 parryHitstopTicks 히트스톱을 건다
    int parryWindowTicks = 4;
    float parryShotSpeed = 240.0f;
    int parryShotDamage = 3;
    int parryHitstopTicks = 4;
    // 저스트 대시(연습 설정 justDash). 대시를 시작한 판정부터 justDashWindowTicks 번의 판정 동안 대시가 이어지면 적에게 맞지 않고, 그동안 적 탄·
    // 잡몹(몸통·공격 상자)이 피격 판정에 겹치면 성공이다. 성공하면 justDashInvulnTicks 번의 판정 동안 더 맞지 않고 justDashHitstopTicks 히트스톱을 건다.
    // 창은 앞 대시가 끝난 뒤 justDashCooldownTicks 틱이 지나야 다시 열리고, 성공 무적 동안은 이 간격이 줄지 않는다
    int justDashWindowTicks = 8;
    int justDashCooldownTicks = 20;
    int justDashInvulnTicks = 30;
    int justDashHitstopTicks = 6;
    // 맞은 잡몹이 번쩍이는 틱, 쓰러진 자리의 폭발이 남는 틱, 샷을 낸 버스터 끝에 머즐 플래시가 남는 틱, 맞힌 자리에 불꽃이 남는 틱,
    // 저스트 대시에 성공한 자리에 잔상이 남는 틱
    int hitFlashTicks = 6;
    int explosionTicks = 18;
    int muzzleFlashTicks = 6;
    int hitSparkTicks = 9;
    int dodgeGhostTicks = 24;
    // 움직임 먼지. 땅에서 대시하면 시작 틱부터 dashDustInterval 틱마다 발 뒤에, 벽에 붙어 미끄러지면 첫 틱부터 wallSlideDustInterval
    // 틱마다 벽에 닿은 발에, 낙하 속도 landDustSpeed(px/s) 이상으로 내려앉으면 발밑에, 벽점프하면 벽에 닿은 발에 남고 dustTicks 틱 동안 그린다
    int dustTicks = 12;
    int dashDustInterval = 6;
    int wallSlideDustInterval = 5;
    float landDustSpeed = 180.0f;
    // 히트스톱(월드를 멈추는 틱). 세이버가 잡몹을 맞히면 saberHitstopTicks + 베기 피해 × saberHitstopPerDamage, 차지샷이나 되돌린 적 탄이 맞히면
    // chargedShotHitstopTicks, 플레이어가 맞거나 가시에 쓰러지면 hurtHitstopTicks, 보스가 쓰러지면 bossDefeatHitstopTicks 다.
    // 일반 샷은 멈추지 않는다. 겹치면 긴 쪽을 쓴다
    int saberHitstopTicks = 2;
    int saberHitstopPerDamage = 1;
    int chargedShotHitstopTicks = 4;
    int hurtHitstopTicks = 4;
    int bossDefeatHitstopTicks = 20;
    // 화면 흔들림 세기(캔버스 픽셀)와 길이(틱). 약: 차지샷·되돌린 적 탄·차지 베기 명중, 중: 플레이어 피격(가시 포함), 강: 보스 처치
    float shakeLightPx = 1.0f;
    int shakeLightTicks = 6;
    float shakeMediumPx = 2.0f;
    int shakeMediumTicks = 10;
    float shakeHeavyPx = 3.0f;
    int shakeHeavyTicks = 24;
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
    // 체력이 다하거나 구덩이에 떨어져 쓰러진 뒤 방 입구에서 다시 시작하기까지의 틱
    int respawnTicks = 90;
};

// 튜닝 기본값. 컴파일 시간 상수가 꼭 필요한 곳만 이 값을 쓴다
inline constexpr Tuning kDefaultTuning{};

// 실행 중 바꿀 수 있는 튜닝 저장소. 읽는 쪽은 kTuning 을 그대로 읽고, 쓰는 쪽은 디버그 패널뿐이다(테스트는 되돌리는 보호 객체로만 쓴다)
inline Tuning gTuningStorage{};
inline Tuning& MutableTuning() { return gTuningStorage; }
inline const Tuning& kTuning = gTuningStorage;

}  // namespace loomzero
