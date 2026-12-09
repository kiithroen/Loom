#pragma once

namespace loomzero {

// LoomZero 물리 튜닝 값. 길이는 월드 픽셀, 속도는 px/s, 가속도는 px/s², 시간 길이는 틱이다(Docs/coordinates.md).
// 값의 원본은 Data/tuning.json 이고 LoadTuning(TuningData.h)이 읽어 넣는다. 필드를 더하면 TuningData.cpp 의 표에도 한 줄 더한다.
// 테스트는 이 값을 읽어 기대를 계산한다
struct Tuning {
    float gravity;
    float maxFallSpeed;
    float runSpeed;
    // 점프를 시작할 때의 위쪽 속도
    float jumpSpeed;
    // 오르는 중에 점프 키를 떼면 위쪽 속도를 이 값까지 줄인다
    float jumpCutSpeed;
    // 대시는 dashTicks 틱 동안 입력 대신 바라보는 쪽으로 dashSpeed 로 달린다. 대시 중에 뛰면 착지할 때까지 공중 좌우 속도가 dashSpeed 다
    float dashSpeed;
    int dashTicks;
    // 벽 미끄럼 중 낙하 속도의 한도
    float wallSlideSpeed;
    // 벽점프의 위쪽 속도. 뛴 뒤 wallKickTicks 틱 동안은 입력을 무시하고 벽 반대쪽으로 runSpeed 로 밀려난다
    float wallJumpSpeed;
    int wallKickTicks;
    float playerWidth;
    float playerHeight;
    // 플레이어 피격 판정(World::PlayerHurtBox). 지형 몸통 안에서 가로 가운데에 두고 아래끝을 발에서 playerHurtFootGap 위에 둔다.
    // 그림의 색 실루엣(외곽선 제외) 몸통 안쪽에 맞춰, 적 탄·잡몹이 그림에 눈에 띄게 겹쳐야 맞는다
    float playerHurtWidth;
    float playerHurtHeight;
    float playerHurtFootGap;
    float mobWidth;
    float mobHeight;
    // 화면을 좌우로 cullMargin, 위아래로 cullMarginY 만큼 넓힌 범위가 잡몹이 사는 범위다. 밖으로 나간 잡몹을 지우고,
    // 안으로 들어온 스폰 지점에서 띄운다
    float cullMargin;
    float cullMarginY;
    // 로직 카메라 선행(CameraRig). 플레이어가 살아 있고 밀리지 않으며 가로 속력이 cameraLeadMinSpeed 이상이면 그 쪽으로 움직이는 것으로 보고,
    // 지금 선행 방향과 반대쪽으로 cameraLeadTurnTicks 틱 이어 움직여야 선행 방향을 바꾼다(톡 쳐서 뒤돌아 쏘면 그대로다).
    // 가로 오프셋은 방향 × cameraLead 로 cameraLeadSpeed(px/s)로 다가간다
    float cameraLead;
    float cameraLeadSpeed;
    float cameraLeadMinSpeed;
    int cameraLeadTurnTicks;
    // 카메라 고정 구역(Room::cameraLocks)에 들거나 나가면 로직 카메라가 이 틱 동안 섞여 옮겨진다(0 이면 바로 옮긴다)
    int cameraLockBlendTicks;
    // 문 전환: 셔터가 열리고 닫히는 틱, 카메라가 새 방으로 한 화면 흐르는 틱
    int doorTicks;
    int scrollTicks;
    // 샷. 화면에 maxShots 발까지 있을 수 있다. 차지샷은 크기와 피해가 다르다. 플레이어 샷(일반·차지)은 앞 샷이 나간 뒤
    // shotFireInterval 틱이 지나야 다시 나가고, 그 안에 누른 샷은 하나만 기억했다가 간격이 끝나는 틱에 낸다(World::Fire)
    float shotSpeed;
    // 샷이 나가는 높이(몸통 발에서 위로 잰 px). 앞으로 뻗은 팔의 버스터 높이다. 서서 쏜 샷은 꼭대기가 이 높이 - shotRadius 보다 낮은 잡몹에 닿지 않는다
    float busterHeight;
    int maxShots;
    int shotFireInterval;
    float shotRadius;
    int shotDamage;
    float chargedShotRadius;
    int chargedShotDamage;
    // 잡몹이 쏘는 탄의 판정 반지름(지형·플레이어). 그린 탄의 밝은 심지 크기라 바깥 고리와 블룸은 판정 밖이다.
    // 속도와 피해는 스크립트가 쏠 때 정한다
    float enemyShotRadius;
    // 막기 밀림. 앞쪽 막기(GuardSide::Front)가 플레이어 샷을 튕기면 그 잡몹이 샷이 날아가던 쪽으로 guardPushSpeed(px/s)로 밀린다.
    // 일반 샷은 guardPushTicks, 차지샷은 chargedGuardPushTicks 물리 틱 동안이다
    float guardPushSpeed;
    int guardPushTicks;
    int chargedGuardPushTicks;
    // 저스트 대시(기능 토글 justDash). 대시를 시작한 판정부터 justDashWindowTicks 번의 판정 동안 대시가 이어지면 적에게 맞지 않고, 그동안 적 탄·
    // 잡몹(몸통·공격 상자)이 피격 판정에 겹치면 성공이다. 성공하면 justDashInvulnTicks 번의 판정 동안 더 맞지 않고 justDashHitstopTicks 히트스톱을 건다.
    // 창은 앞 대시가 끝난 뒤 justDashCooldownTicks 틱이 지나야 다시 열리고, 성공 무적 동안은 이 간격이 줄지 않는다
    int justDashWindowTicks;
    int justDashCooldownTicks;
    int justDashInvulnTicks;
    int justDashHitstopTicks;
    // 표식 격발(기능 토글 markBurst). 차지샷이 맞히고 살아남은 잡몹에 markTicks 틱 동안 표식을 건다(다시 맞히면 처음부터 다시 센다).
    // 표식이 남은 잡몹을 땅 콤보 3타(kComboFinishTag)가 맞히면 표식이 터져 markBurstHitstopTicks 히트스톱을 걸고, 베기에 쓰러지지 않았으면
    // markBurstDamage 를 더 준다. 1·2타가 맞히면 터지지 않고 남은 틱을 markHoldTicks 까지 늘려 콤보를 끝낼 동안 표식이 남게 한다
    int markTicks;
    int markHoldTicks;
    int markBurstDamage;
    int markBurstHitstopTicks;
    // 브레이크 게이지. 세이버 땅 콤보 마지막 타가 poiseComboFinish, 표식 격발이 poiseMarkBurst 만큼 깎는다(스크립트 DamagePoise 도 깎는다).
    // 0 이 되면 breakTicks 틱 동안 브레이크이고, 그 마지막 breakWarnTicks 틱 동안 깜빡여 끝나기 전을 알린다
    int poiseComboFinish;
    int poiseMarkBurst;
    int breakTicks;
    int breakWarnTicks;
    // 확정 딜 타임(OpenPunishWindow)이 끝나기 전 punishWarnTicks 틱 동안은 숨 고르기 김을 끊어 접촉 피해가 곧 돌아오는 것을 알린다
    int punishWarnTicks;
    // 맞은 잡몹이 번쩍이는 틱, 쓰러진 자리의 폭발이 남는 틱, 샷을 낸 버스터 끝에 머즐 플래시가 남는 틱, 맞힌 자리에 불꽃이 남는 틱,
    // 저스트 대시에 성공한 자리에 잔상이 남는 틱, 잡몹 막기가 샷·베기를 막고 번쩍이는 틱
    int hitFlashTicks;
    int explosionTicks;
    int muzzleFlashTicks;
    int hitSparkTicks;
    int dodgeGhostTicks;
    int guardFlashTicks;
    // 움직임 먼지. 땅에서 대시하면 시작 틱부터 dashDustInterval 틱마다 발 뒤에, 벽에 붙어 미끄러지면 첫 틱부터 wallSlideDustInterval
    // 틱마다 벽에 닿은 발에, 낙하 속도 landDustSpeed(px/s) 이상으로 내려앉으면 발밑에, 벽점프하면 벽에 닿은 발에 남고 dustTicks 틱 동안 그린다
    int dustTicks;
    int dashDustInterval;
    int wallSlideDustInterval;
    float landDustSpeed;
    // 히트스톱(월드를 멈추는 틱). 세이버가 잡몹을 맞히면 saberHitstopTicks + 베기 피해 ÷ saberHitstopDamagePerTick(나머지 버림), 차지샷이 맞히면
    // chargedShotHitstopTicks, 표식이 터지면 markBurstHitstopTicks, 플레이어가 맞거나 가시에 쓰러지면 hurtHitstopTicks, 보스가 쓰러지면 bossDefeatHitstopTicks 다.
    // 일반 샷은 멈추지 않는다. 겹치면 긴 쪽을 쓴다
    int saberHitstopTicks;
    int saberHitstopDamagePerTick;
    int chargedShotHitstopTicks;
    int hurtHitstopTicks;
    int bossDefeatHitstopTicks;
    // 화면 흔들림 세기(캔버스 픽셀)와 길이(틱). 약: 차지샷 명중과 표식 격발, 중: 플레이어 피격(가시 포함), 강: 보스 처치
    float shakeLightPx;
    int shakeLightTicks;
    float shakeMediumPx;
    int shakeMediumTicks;
    float shakeHeavyPx;
    int shakeHeavyTicks;
    // 플레이어 체력과 피격. 맞으면 hurtTicks 틱 동안 입력 대신 맞은 쪽 반대로 hurtKnockSpeed 로 밀리고(처음에 위로 hurtLiftSpeed 로 튄다),
    // 맞은 뒤 invulnTicks 틱 동안 다시 맞지 않는다
    int playerMaxHp;
    float hurtKnockSpeed;
    float hurtLiftSpeed;
    int hurtTicks;
    int invulnTicks;
    // 피격 색수차. 맞으면(쓰러지는 피격 포함) 화면 색수차가 hurtAberrationPx(캔버스 픽셀)에서 hurtAberrationTicks 틱 동안 0 까지 줄어든다
    float hurtAberrationPx;
    int hurtAberrationTicks;
    // 체력이 다하거나 구덩이에 떨어져 쓰러진 뒤 방 입구에서 다시 시작하기까지의 틱
    int respawnTicks;
    // 기능 토글(차별점). justDash: 켜면 대시를 시작한 직후 짧은 창 동안 적에게 맞지 않고, 그 창에 적 탄·잡몹이 겹치면 성공한다
    // (World::CheckPlayerHits). 끄면 대시는 보통대로 맞는다
    bool justDash;
    // markBurst: 켜면 차지샷이 맞힌 잡몹에 표식을 걸고, 표식이 남은 잡몹을 땅 콤보 3타가 맞히면 터져 추가 피해를 준다. 끄면 표식을 걸지 않는다
    bool markBurst;
};

// 실행 중 바꿀 수 있는 튜닝 저장소. 읽는 쪽은 kTuning 을 그대로 읽고, 쓰는 쪽은 LoadTuning 과 디버그 패널뿐이다(테스트는 되돌리는 보호 객체로만 쓴다).
// LoadTuning 전에는 모든 필드가 0 이다
inline Tuning gTuningStorage{};
inline Tuning& MutableTuning() { return gTuningStorage; }
inline const Tuning& kTuning = gTuningStorage;

}  // namespace loomzero
