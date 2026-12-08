// LoomZero 화면 확인용 캡처 도구(데스크톱 전용). 숨긴 창에서 정해진 입력으로 월드를 돌려 정해진 틱의 화면을 한 장의 PNG 시트로 모은다.
// 게임과 같은 HDR 캔버스·블룸 설정(BloomSettings)과 UI 레이어(kUiScale)로 그리고 화면 배율 kFrameScale 에서 최종 패스를 거친 화면을 찍는다.
// 사용: loom_loomzero_capture [slash|saber|shot|hurt|climb|pit|turret|boss|spike|practice|cut|justdash|mark|zoom|outdoor] <출력.png>. 장면을 주지 않으면 시작 방을 오른쪽으로 달리고(막히면 점프·벽점프, 정해진 틱에 대시,
// 바로 앞에 잡몹이 있으면 베기를 연달아 누른다), slash 는 Stage2 왼쪽 문 앞에 서서 다가오는 잡몹을 땅 베기 2연타로 쓰러뜨린 뒤 뛰어
// 공중 베기를 하고, 베기 태그·프레임이 바뀌거나 잡몹이 맞을 때마다 판정 테두리를 덧그려 찍는다.
// saber 는 고정한 작은 방에서 땅 베기 3연타, 대시 베기, 버스터와 함께 모은 차지 베기, 벽 베기를 차례로 쓰고, 그 베기 태그·프레임이 바뀔 때와
// 충전 단계가 오를 때, 다 모은 뒤 불꽃이 도는 동안 판정 테두리를 덧그려 찍는다.
// shot 은 같은 자리에서 일반 샷을 몇 발 쏜 뒤 샷 키를 눌러 모았다가 떼어 차지샷을 내는 모습을 정해진 틱에 찍는다.
// hurt 는 시작점에서 베기 없이 오른쪽으로 달려 잡몹과 부딪히고, 처음 맞은 틱부터 정해진 틱 뒤의 화면(피격 색수차가 줄어드는 모습)을 찍는다.
// climb 은 Stage2 오른쪽 문으로 세로로 긴 Shaft 에 들어가 오른쪽 벽을 벽점프로 올라 위쪽 턱에 선 뒤 턱에서 떨어져 바닥으로 내려오고,
// 전환 스크롤과 카메라가 위아래로 일정 거리 움직일 때마다 찍는다. pit 은 Shaft 위쪽 출구로 Stage3 에 들어가 바닥 구덩이에 떨어져
// 쓰러지고 방 입구에서 다시 시작하는 모습을 찍는다. turret 은 고정한 작은 방에서 닫힌 포대에 샷을 쏴 튕겨 내고, 가까이 가 포대가 열려
// 탄을 쏘고 그 탄에 맞는 모습(적 탄이 날아오는 장과 맞은 장은 판정 테두리와 함께)을 찍는다. boss 는 Boss 방 왼쪽 문 앞에서 보스에게 샷을 쏘며 뛰어 피하고 보스가 뿔로 찌르게 한 뒤 보스를 쓰러뜨리고,
// 보스 등장(체력 칸)과 등장 줌, 적 탄이 날아가는 모습, 뿔 찌르기(판정 테두리와 함께), 폭발, 처치 뒤 문이 열린 모습을 찍는다.
// spike 는 고정한 작은 방(바닥·천장·벽 가시 띠)에서 오른쪽으로 달려 바닥 가시 위로 뛰어 내려앉아 쓰러지고 다시 시작하는 모습을 찍는다.
// practice 는 프로젝트의 Practice 방으로 워프해(WarpToRoom) 표적이 플레이어를 겨냥해 쏘게 하고(godMode·무적 켬), 디버그로 Walker 와 Turret 을 띄운 뒤
// 플레이어가 Walker 에게 다가가 샷과 베기를 하는 모습을 찍는다(방 전체, 날아가는 적 탄, 맞는 모습).
// cut 은 고정한 작은 방에서 표적이 곧은 탄을 쏘게 하고, 탄이 몸통 앞에 올 때마다 베어 Normal 탄을 몇 번 지운 뒤 못 베는 Hard 탄으로 바꿔
// 같은 식으로 벤다. Normal 탄을 지운 틱과 처음 지운 뒤 불꽃이 퍼지는 모습, Hard 탄이 베기 상자에 튕긴 틱과 상자를 지나 몸으로 가는 모습,
// Hard 탄에 맞은 틱을 찍는다(지운 틱·튕긴 틱·맞은 틱은 판정 테두리와 함께).
// justdash 는 고정한 작은 방에서 표적이 곧은 탄을 쏘게 하고, 첫 탄은 가까이 왔을 때 탄 쪽으로 대시해 회피 창 안에 겹치게 해 저스트 대시에 성공하고,
// 성공 무적·창 간격이 끝난 뒤 오는 탄은 멀 때 일찍 대시해 창이 지난 뒤 겹치게 해 맞는다. 성공 전에는 샷 키를 누르지 않고, 성공으로 쥔 다 모은 충전
// (즉시 풀차지)은 잔상을 다 찍은 뒤 샷 키를 한 번 눌러 차지샷으로 쏜다. 두 대시를 시작한 틱, 성공한 틱과 히트스톱, 히트스톱이 끝나 충전을 쥔 틱,
// 옅어지는 잔상(성공 무적 반짝임), 쥔 충전을 쏜 직후, 둘째 대시의 창이 닫힌 틱, 맞은 틱을 찍는다.
// mark 는 고정한 작은 방에서 쏘지 않는 표적에게 차지샷을 맞혀 표식을 걸고, 걸어가 베어 표식을 격발한 뒤, 그 자리에서 다시 차지샷으로 표식을 걸고
// 베지 않고 기다린다. 표식이 걸린 틱과 조준 틀이 숨 쉬는 모습, 격발한 틱과 격발 불꽃이 퍼지는 모습, 기다린 표식이 깜빡이는 구간과 꺼진 뒤를 찍는다.
// zoom 은 시작 방에서 연출 카메라를 시험한다: 멀리서 원래 화면으로 들어오는 줌 아웃, 달리다 잡몹(없으면 플레이어)을 당겨 보는 줌 인과 되돌아오기,
// 방 밖까지 보이는 큰 줌 아웃을 로직 화면 테두리와 함께 찍는다.
// outdoor 는 원경이 있는 야외 방 Outdoor 로 워프해 원경을 시험한다: 축소 배율에서 원래 화면으로 들어온 뒤 오른쪽으로 달려 언덕을 넘고
// (레이어가 깊이마다 다르게 흐르고 카메라를 따라 위아래로 움직인다), 달리는 채로 크게 줄였다가 돌아오는 모습을 찍는다.
// saber·turret·pit·climb·boss·spike·practice·cut·justdash·mark·zoom·outdoor 는 기대한 움직임이 나오지 않으면 실패(종료 코드 1)다
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Framework/App.h"
#include "Framework/AssetDir.h"
#include "Framework/DebugFont.h"
#include "Framework/FrameSheet.h"
#include "Renderer.h"
#include "Tuning.h"
#include "World.h"
#include "raylib.h"

namespace {

constexpr int kSheetColumns = 3;
constexpr int kFrameScale = 2;
constexpr std::array<int, 12> kRunTicks{1, 60, 120, 180, 240, 300, 360, 420, 480, 540, 600, 660};
// hurt 장면은 처음 맞은 틱에서 이만큼 지난 틱을 찍는다. kHurtTickLimit 틱 안에 맞지 않으면 실패다
constexpr std::array<int, 6> kHurtOffsets{0, 2, 4, 6, 8, 30};
constexpr int kHurtTickLimit = 900;
// 이 틱에 대시를 누른다(땅에 있을 때만 나간다)
constexpr std::array<int, 2> kDashTicks{30, 280};
// 달리기 장면은 잡몹 몸통이 플레이어 몸통 앞 이 거리(픽셀) 안에 있으면 kAttackPeriod 틱마다 베기를 누른다
constexpr float kAttackReach = 20.0f;
constexpr int kAttackPeriod = 8;
// slash 장면: 잡몹 몸통이 플레이어 몸통 앞 kSlashTrigger 안에 오면 베고 kComboDelay 틱 뒤에 한 번 더 누른다. 벤 잡몹이 쓰러지고 베기가 끝난 뒤
// kJumpDelay 틱에 뛰고, 뛴 뒤 kAirSlashDelay 틱에 공중에서 벤다. kSlashTickLimit 안에 공중 베기까지 끝내지 않으면 실패다
constexpr float kSlashTrigger = 10.0f;
constexpr int kComboDelay = 6;
constexpr int kJumpDelay = 10;
constexpr int kAirSlashDelay = 8;
constexpr int kSlashTickLimit = 900;
constexpr std::string_view kSlashRoom = "Stage2";
constexpr std::array<std::string_view, 3> kAttackTags{"slash1", "slash2", "airslash"};
// shot 장면: kShotPressTicks 에 일반 샷을 한 발씩 쏘고, kChargeStart 부터 kChargeRelease 직전까지 샷 키를 누르고 있다가 뗀다.
// 누르고 있는 틱 수는 스크립트의 CHARGE_FULL 보다 넉넉하다. 이어 kShotWalkTick 부터 오른쪽으로 걸어 왼쪽 문에서 떨어진 뒤(문에 붙어 왼쪽을
// 누르면 전환이 시작된다) kShotTurnTick 한 틱 왼쪽을 눌러 돌아서고 kShotLeftTick 에 왼쪽으로 한 발 쏜다.
// kShotTicks 의 화면을 찍는다: 첫 샷·차지샷·왼쪽 샷을 낸 틱부터 두 틱마다 세 장(머즐 플래시 세 프레임과 자라는 꼬리), 일반 샷 세 발이
// 날아가는 장면, 다 모은 충전, 날아가는 차지샷
constexpr std::array<int, 3> kShotPressTicks{10, 16, 22};
constexpr int kChargeStart = 50;
constexpr int kChargeRelease = 140;
constexpr int kShotWalkTick = 160;
constexpr int kShotTurnTick = 180;
constexpr int kShotLeftTick = 182;
constexpr std::array<int, 12> kShotTicks{10, 12, 14, 26, 130, 140, 142, 144, 156, 182, 184, 186};
// climb·pit 장면: 전환 스크롤은 kScrollCaptureEvery 틱마다, climb 은 그 밖에 카메라 y 가 지난 장면보다 kClimbCaptureStep 픽셀 이상 움직이면 찍는다.
// 오르고 내릴 때 카메라 y 가 각각 화면 높이의 절반 이상 움직여야 한다. 바닥에 내려선 뒤 kClimbSettleTicks 틱에 끝낸다
constexpr std::string_view kClimbFromRoom = "Stage2";
constexpr std::string_view kClimbRoom = "Shaft";
constexpr int kScrollCaptureEvery = 16;
constexpr int kClimbCaptureStep = 40;
constexpr int kClimbSettleTicks = 20;
constexpr int kClimbTickLimit = 1500;
// pit 장면: Shaft 오른쪽 문에서 Stage3 로 들어가 구덩이에 떨어진다. 떨어지는 동안 kPitFallEvery 틱마다, 쓰러진 틱에서 kPitDeathOffsets 뒤,
// 다시 시작한 틱에서 kPitRespawnOffsets 뒤를 찍는다
constexpr std::string_view kPitRoom = "Stage3";
constexpr int kPitFallEvery = 4;
constexpr std::array<int, 3> kPitDeathOffsets{0, 6, 12};
constexpr std::array<int, 2> kPitRespawnOffsets{0, 10};
constexpr int kPitTickLimit = 900;
// turret 장면: 시작점은 포대가 여는 거리 밖이다. kTurretShotTicks 에 일반 샷을 쏘고(포대가 닫혀 있어 튕긴다), kTurretWalkTick 부터 포대가
// 열릴 때까지 오른쪽으로 걷는다. 샷이 처음 튕긴 틱과 그 kTurretBounceAfter 틱 뒤, 포대가 열린 kTurretOpenAfter 틱 뒤, 적 탄이 처음 나온 틱과
// kTurretShotAfter 틱 뒤, 처음 맞은 틱을 찍고 kTurretHitSettle 틱 뒤에 끝낸다
constexpr std::string_view kTurretRoomText =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.P..........t.....#\n"
    "####################\n";
constexpr std::array<int, 3> kTurretShotTicks{20, 36, 52};
constexpr int kTurretWalkTick = 90;
constexpr int kTurretBounceAfter = 8;
constexpr int kTurretOpenAfter = 4;
constexpr int kTurretShotAfter = 25;
constexpr int kTurretHitSettle = 16;
constexpr int kTurretTickLimit = 900;

// practice 장면: Practice 방의 표적(Dummy)은 kPracticeFireInterval 틱마다 플레이어를 겨냥해 쏜다. 플레이어는 Walker 몸통 왼쪽 kPracticeReach 안까지
// 다가가 kPracticeShotPeriod 틱마다 샷을, kPracticeAttackPeriod 틱마다 베기를 누른다. 첫 틱, 적 탄이 처음 나온 kPracticeShotAfter 틱 뒤,
// 잡몹이 처음 맞은 틱과 kPracticeHitAfter 틱 뒤를 찍고 kPracticeTickLimit 안에 적 탄이 나가지 않으면 실패다
// cut 장면: kCutRoomText 의 표적(Dummy)이 kCutFireInterval 틱마다 플레이어 쪽으로 곧은 탄(샷 속도의 절반)을 쏜다. 베지 않는 동안
// 적 탄 앞끝과 몸통 앞끝 사이가 kCutReach 안에 오면 베기를 눌러 켜진 베기 상자에 닿게 한다. 처음 kCutCount 발은 Normal 탄이라 지워지고,
// 그 뒤로는 Hard 탄이라 상자에 튕긴 뒤 지나가 플레이어를 맞힌다(Hard 구간에서는 맞는 것이 정상이다). 처음 지운 틱부터 kCutOffsets 틱 뒤,
// 나머지 지운 틱, Hard 탄이 처음 튕긴 틱부터 kDeflectOffsets 틱 뒤, 튕긴 뒤 처음 맞은 틱을 찍는다(지운 틱·튕긴 틱·맞은 틱은 판정 테두리와 함께).
// kCutTickLimit 안에 Normal 탄을 kCutCount 번 지우지 못하거나 그 사이 맞거나, Hard 탄이 지워지거나 튕기지 않거나 튕긴 뒤 맞히지 않으면 실패다
constexpr std::string_view kCutRoomText =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.P..........d.....#\n"
    "####################\n";
constexpr int kCutFireInterval = 50;
constexpr float kCutReach = 20.0f;
constexpr std::array<int, 3> kCutOffsets{0, 3, 6};
constexpr size_t kCutCount = 3;
constexpr std::array<int, 3> kDeflectOffsets{0, 2, 4};
constexpr int kCutTickLimit = 600;
// justdash 장면: kJustDashRoomText 의 표적(Dummy)이 kJustDashFireInterval 틱마다 플레이어 쪽으로 곧은 탄(샷 속도의 절반)을 쏜다. 땅에 선 채
// 적 탄 앞끝과 피격 판정 앞끝 사이가 kJustDashNearReach 안에 오면 탄 쪽으로 대시해 회피 창 안에 겹치게 하고(성공), 성공 무적·대시·창 간격이
// 다 끝난 뒤에는 kJustDashLateReach 안에 오면 바로 대시해 창이 지난 뒤 겹치게 한다(맞음). 첫 대시 틱, 성공한 틱(판정 테두리), 히트스톱 가운데,
// 히트스톱이 끝난 틱부터 kJustDashGhostOffsets 틱 뒤, 둘째 대시 틱과 그 창이 닫힌 틱, 맞은 틱(판정 테두리)을 찍는다. 잔상 장끼리의 간격을
// 4로 나눈 나머지가 2라서 4틱 주기 성공 무적 반짝임이 켜진 장과 꺼진 장이 함께 나온다. 즉시 풀차지: 히트스톱이 끝난 다음 틱에 충전이 다 모인
// 상태(charge 2)가 되는 틱을 찍고, 마지막 잔상 장 다음 틱(InstantShotTick)에 샷 키를 한 번 눌러 kInstantShotAfter 틱 뒤를 찍는다.
// kJustDashTickLimit 안에 성공이 꼭 한 번이 아니거나, 둘째 대시 전에 체력이 줄거나, 둘째 대시의 창이 열리지 않거나 창이 지난 뒤 맞지 않으면 실패다.
// 충전을 쥔 틱이 히트스톱 다음 틱이 아니거나 그때 플레이어 샷이 있거나, 누른 틱에 차지샷이 새로 나가 충전이 비지 않거나, 그 뒤 장에서 차지샷이
// 날아가지 않거나 충전이 다시 차 있어도 실패다
constexpr std::string_view kJustDashRoomText =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.P............d...#\n"
    "####################\n";
constexpr int kJustDashFireInterval = 120;
constexpr float kJustDashNearReach = 16.0f;
constexpr float kJustDashLateReach = 64.0f;
constexpr std::array<int, 3> kJustDashGhostOffsets{3, 9, 15};
constexpr int kJustDashTickLimit = 600;
constexpr int kInstantShotAfter = 2;
// mark 장면: kMarkRoomText 의 표적(Dummy)은 쏘지 않고 체력이 kMarkDummyHp 다. kMarkStartTick 부터 샷 키를 눌러 다 모이면 떼어 차지샷으로 표식을 걸고,
// 표식이 걸리면 표적 피격 판정 앞 kMarkSlashGap 안까지 걸어가 벤다(격발). 베기가 끝나면 그 자리에서 다시 모아 차지샷으로 표식을 걸고 기다린다.
// 첫 표식이 걸린 틱부터 kMarkOffsets 틱 뒤, 격발한 틱과 그 히트스톱이 끝난 틱부터 kBurstOffsets 틱 뒤, 기다린 표식이 깜빡이는 구간(남은 틱이
// markTicks 의 3분의 1 아래)에 든 틱부터 kMarkBlinkOffsets 틱 뒤, 꺼진 틱부터 kMarkGoneAfter 틱 뒤를 찍는다(걸린 틱·격발한 틱은 판정 테두리와 함께).
// kMarkOffsets·kMarkBlinkOffsets 의 두 장은 간격이 조준 틀의 숨 쉬기(8틱)·깜빡임(4틱) 반주기라서 두 모습이 함께 나온다.
// kMarkTickLimit 안에 표식이 걸리지 않거나, 격발(MarkBurst 소리와 Mark 피해 기록)이 없거나, 기다린 표식이 정한 틱에 꺼지지 않으면 실패다
constexpr std::string_view kMarkRoomText =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.P.......d........#\n"
    "####################\n";
constexpr int kMarkDummyHp = 60;
constexpr int kMarkStartTick = 10;
constexpr float kMarkSlashGap = 4.0f;
constexpr std::array<int, 3> kMarkOffsets{0, 4, 12};
constexpr std::array<int, 2> kBurstOffsets{2, 5};
constexpr std::array<int, 2> kMarkBlinkOffsets{0, 4};
constexpr int kMarkGoneAfter = 2;
constexpr int kMarkTickLimit = 700;
constexpr std::string_view kPracticeRoom = "Practice";
constexpr int kPracticeFireInterval = 30;
constexpr float kPracticeReach = 4.0f;
constexpr int kPracticeShotPeriod = 20;
constexpr int kPracticeAttackPeriod = 14;
constexpr int kPracticeShotAfter = 14;
constexpr int kPracticeHitAfter = 8;
constexpr int kPracticeTickLimit = 600;
// 디버그로 띄우는 잡몹의 칸 열(Walker 는 플레이어 진입점 가까이, Turret 은 오른쪽 끝 바닥)
constexpr int kPracticeWalkerTx = 13;
constexpr int kPracticeTurretTx = 33;

// spike 장면: 고정한 작은 방의 바닥 줄에 가시 띠가 있고 천장 가시 띠와 오른쪽 벽 가시 띠가 따로 있다. 플레이어는 오른쪽으로 달리다 몸통 오른쪽 끝이
// kSpikeJumpGap 안으로 바닥 가시에 다가오면 뛰어 가시 위로 내려앉아 쓰러진다. 첫 틱, 뛴 kSpikeAirAfter 틱 뒤, 쓰러진 틱의 kSpikeDeathOffsets 뒤,
// 다시 시작한 틱의 kSpikeRespawnAfter 뒤를 찍는다. 체력이 가득한 채 방 안(구덩이가 아니라 가시)에서 쓰러지고 다시 시작하지 않으면 실패다
constexpr std::string_view kSpikeRoomText =
    "####################\n"
    "#.*..^^^^^^^^....*.#\n"
    "#..................#\n"
    "#.................^#\n"
    "#.................^#\n"
    "#.................^#\n"
    "#.................^#\n"
    "#..................#\n"
    "#.P................#\n"
    "########^^^^^^^#####\n";
constexpr float kSpikeStartX = 8.0f * 16.0f;
constexpr float kSpikeJumpGap = 24.0f;
constexpr int kSpikeAirAfter = 14;
constexpr std::array<int, 3> kSpikeDeathOffsets{0, 6, 14};
constexpr int kSpikeRespawnAfter = 10;
constexpr int kSpikeTickLimit = 600;

// saber 장면: 고정한 작은 방(오른쪽에 벽 턱)에서 단계마다 기술 하나를 쓰고, 그 베기가 끝나 kSaberGapTicks 틱 쉰 뒤 다음 단계로 넘어간다.
// 3연타는 단계 시작에서 kSaberComboTicks 틱에 누르고 2타 중에 한 번 더 누른다. 차지 베기는 베기와 샷을 함께 눌러 둘 다 다 모인 뒤
// kSaberChargeHoldTicks 틱 더 누르고 있다가 함께 뗀다. 벽 베기는 오른쪽 벽까지 걸어가 뛰어 벽 미끄럼 중에 벤다.
// kSaberTags 의 태그·프레임이 바뀔 때, 세이버 충전 단계가 오를 때, 다 모은 뒤 kSaberSparkEvery 틱마다 찍는다. kSaberTickLimit 안에
// 네 베기가 모두 나오고 버스터와 세이버가 함께 다 모이지 않으면 실패다
constexpr std::string_view kSaberRoomText =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.............######\n"
    "#.............######\n"
    "#.............######\n"
    "#.............######\n"
    "#.P...........######\n"
    "####################\n";
constexpr std::array<int, 2> kSaberComboTicks{10, 16};
constexpr int kSaberGapTicks = 12;
constexpr int kSaberChargeHoldTicks = 13;
constexpr int kSaberSparkEvery = 4;
constexpr int kSaberTickLimit = 1200;
// 단계 순서(SaberBot::Phase)대로 그 단계에서 나와야 하는 베기 태그
constexpr std::array<std::string_view, 4> kSaberTags{"slash3", "dashslash", "chargeslash", "wallslash"};

// zoom 장면: 첫 틱에 kZoomIntroFrom 배율에서 kZoomIntroTicks 틱 동안 1 로 들어오고, kZoomRunTick 부터 오른쪽으로 달린다.
// kZoomFocusTick 에 첫 잡몹(없으면 플레이어)으로 kZoomFocusTicks 틱 동안 kZoomFocusZoom 배 당기고, kZoomReturnTick 에 같은 틱 수로 되돌아온다.
// kZoomWideTick 에 kZoomWide 배로 바로 줄였다가 다음 틱에 1 로 되돌린다. kZoomTicks 의 화면을 찍는다
constexpr float kZoomIntroFrom = 0.5f;
constexpr int kZoomIntroTicks = 90;
constexpr int kZoomRunTick = 100;
constexpr int kZoomFocusTick = 130;
constexpr float kZoomFocusZoom = 2.0f;
constexpr int kZoomFocusTicks = 30;
constexpr int kZoomReturnTick = 190;
constexpr int kZoomWideTick = 240;
constexpr float kZoomWide = 0.3f;
constexpr std::array<int, 12> kZoomTicks{1, 30, 60, 91, 131, 145, 161, 191, 205, 221, 240, 241};
// outdoor 장면: 첫 틱에 kOutdoorIntroFrom 배율에서 kOutdoorIntroTicks 틱 동안 1 로 들어오고 kOutdoorRunTick 부터 오른쪽으로 달린다.
// kOutdoorWideTick 에 kOutdoorWideTicks 틱 동안 kOutdoorWide 배로 줄이고 kOutdoorBackTick 에 같은 틱 수로 1 로 되돌린다. kOutdoorTicks 의 화면을 찍는다
constexpr std::string_view kOutdoorRoom = "Outdoor";
constexpr float kOutdoorIntroFrom = 0.5f;
constexpr int kOutdoorIntroTicks = 60;
constexpr int kOutdoorRunTick = 70;
constexpr int kOutdoorWideTick = 300;
constexpr int kOutdoorWideTicks = 30;
constexpr float kOutdoorWide = 0.6f;
constexpr int kOutdoorBackTick = 360;
constexpr std::array<int, 12> kOutdoorTicks{1, 30, 61, 100, 130, 160, 190, 220, 260, 331, 360, 400};

// boss 장면: Boss 방 왼쪽 문 앞에서 시작해 kBossShotPeriod 틱마다 샷을 쏘고, 보스가 가까우면 뛴다. 걷는 보스 앞에 플레이어를 세워 뿔 찌르기를
// 끌어내고, 공격 상자가 처음 켜진 뒤 kBossFinishAfterArmed 틱(또는 kBossFinishTick)에 보스의 남은 체력만큼 피해를 준다. 그 전에 플레이어가 쓰러지면 실패다. 등장(kBossIntroTick)과 등장 줌(kBossIntroZoomTicks), 적 탄이 처음 나온 틱과 kBossShotAfter 틱 뒤, 뿔 찌르기가 시작된 틱과
// 공격 상자가 처음 켜진 틱(둘 다 판정 테두리를 덧그린다), 쓰러진 틱의 kBossDefeatOffsets 뒤, kBossOpenAfter 틱 뒤(폭발이 끝나고 문이 열린 뒤)를 찍는다
constexpr std::string_view kBossRoom = "Boss";
constexpr int kBossTickLimit = 1200;
constexpr int kBossShotPeriod = 24;
constexpr float kBossJumpDistance = 40.0f;
constexpr int kBossFinishTick = 700;
constexpr int kBossIntroTick = 2;
// 보스 등장 연출(Boss 스크립트의 카메라 줌)이 다 당겨진 틱과 되돌아오는 중인 틱
constexpr std::array<int, 2> kBossIntroZoomTicks{20, 48};
constexpr int kBossShotAfter = 20;
constexpr std::array<int, 3> kBossDefeatOffsets{0, 6, 14};
constexpr int kBossOpenAfter = 90;
constexpr std::string_view kBossRamTag = "ram";
// 보스가 걷는 동안 플레이어를 보스가 보는 쪽 몸통 끝에서 이 거리(픽셀) 앞에 세워 걷기를 멈출 때 사거리 안이 되게 한다
constexpr float kBossRamGap = 6.0f;
// 공격 상자가 처음 켜진 틱에서 이만큼 지나면 보스를 쓰러뜨려 플레이어가 맞아 쓰러지기 전에 장면을 끝낸다
constexpr int kBossFinishAfterArmed = 30;

// 바라보는 쪽 앞에서 가장 가까운 살아 있는 잡몹 몸통까지의 틈(픽셀). 높이가 겹치는 잡몹만 보고, 없으면 큰 값이다
float GapToMobAhead(const loomzero::World& world) {
    const loomzero::Body& p = world.PlayerState().body;
    float best = 1.0e9f;
    for (const loomzero::Mob& mob : world.Mobs()) {
        const loomzero::Body& m = mob.body;
        if (loomzero::Bottom(m) <= loomzero::Top(p) || loomzero::Top(m) >= loomzero::Bottom(p)) {
            continue;
        }
        const float gap = p.facing > 0 ? loomzero::Left(m) - loomzero::Right(p) : loomzero::Left(p) - loomzero::Right(m);
        if (gap >= -m.w) {
            best = std::min(best, gap);
        }
    }
    return best;
}

bool IsAttackTag(std::string_view tag) { return std::find(kAttackTags.begin(), kAttackTags.end(), tag) != kAttackTags.end(); }

// 오른쪽으로 달리다 앞으로 나아가지 못하면 점프를 누른다. 땅에서는 점프, 벽에 붙은 공중에서는 벽점프가 된다. 점프 키는 계속 누르고 있는다.
// 바로 앞에 잡몹이 있으면 kAttackPeriod 틱마다 베기를 누른다(땅이면 2연타로 이어진다)
loomzero::Input RunRightBot(const loomzero::World& world, float lastX, int tick) {
    const loomzero::Body& body = world.PlayerState().body;
    loomzero::Input in;
    in.moveX = 1;
    in.jumpPressed = body.x <= lastX && !world.IsSwinging();
    in.jumpHeld = true;
    for (int at : kDashTicks) {
        in.dashPressed = in.dashPressed || tick == at;
    }
    in.attackPressed = GapToMobAhead(world) <= kAttackReach && tick % kAttackPeriod == 0;
    return in;
}

// 베기 없이 오른쪽으로 달리다 앞으로 나아가지 못하면 점프를 누른다
loomzero::Input HurtBot(const loomzero::World& world, float lastX, int /*tick*/) {
    loomzero::Input in;
    in.moveX = 1;
    in.jumpPressed = world.PlayerState().body.x <= lastX;
    in.jumpHeld = true;
    return in;
}

// shot 장면의 입력. 제자리에 서서 일반 샷은 누른 틱에만 누르고 다음 틱에 떼고, 차지샷은 오래 누르고 있다가 뗀다. 끝에 왼쪽으로 돌아 한 발 쏜다
loomzero::Input ShotBot(int tick) {
    loomzero::Input in;
    for (int at : kShotPressTicks) {
        in.shotPressed = in.shotPressed || tick == at;
    }
    in.moveX = tick == kShotTurnTick ? -1 : (tick >= kShotWalkTick && tick < kShotTurnTick ? 1 : 0);
    in.shotPressed = in.shotPressed || tick == kChargeStart || tick == kShotLeftTick;
    in.shotHeld = in.shotPressed || (tick >= kChargeStart && tick < kChargeRelease);
    return in;
}

// slash 장면의 입력. 다가오는 잡몹을 땅 베기 2연타로 쓰러뜨리고, 베기가 끝나면 뛰어서 공중 베기를 한다
struct SlashBot {
    int firstSlash = -1;  // 땅 베기를 처음 누른 틱
    int jumpTick = -1;    // 뛴 틱
    int idleSince = -1;   // 벤 잡몹이 쓰러지고 베지 않게 된 틱
    size_t mobsAtSlash = 0;  // 땅 베기를 처음 누를 때의 잡몹 수

    loomzero::Input Next(const loomzero::World& world, int tick) {
        loomzero::Input in;
        in.jumpHeld = jumpTick >= 0;
        if (firstSlash < 0) {
            if (GapToMobAhead(world) <= kSlashTrigger) {
                firstSlash = tick;
                mobsAtSlash = world.Mobs().Size();
                in.attackPressed = true;
            }
            return in;
        }
        if (tick == firstSlash + kComboDelay) {
            in.attackPressed = true;
            return in;
        }
        if (jumpTick < 0) {
            const bool idle = world.Mobs().Size() < mobsAtSlash && !world.IsSwinging();
            if (!idle) {
                idleSince = -1;
            } else if (idleSince < 0) {
                idleSince = tick;
            } else if (tick >= idleSince + kJumpDelay) {
                jumpTick = tick;
                in.jumpPressed = true;
                in.jumpHeld = true;
            }
            return in;
        }
        in.attackPressed = tick == jumpTick + kAirSlashDelay;
        return in;
    }
};

// saber 장면의 입력. 단계마다 kSaberTags 의 그 단계 베기를 쓰고, 그 베기가 끝나고(대시도 끝나고) kSaberGapTicks 틱이 지나면 다음 단계로 넘어간다
struct SaberBot {
    enum class Phase { Combo, Dash, Charge, Wall, Done };
    Phase phase = Phase::Combo;
    int phaseStart = 0;    // 이 단계를 시작한 틱
    int finishedAt = -1;   // 이 단계의 베기가 끝난 틱
    bool used = false;     // 이 단계의 베기가 나왔는지
    bool queued3 = false;  // Combo: 2타 중에 3타를 눌렀는지
    int fullSince = -1;    // Charge: 버스터와 세이버가 모두 다 모인 틱
    float lastX = -1.0f;   // Wall: 지난 틱의 몸통 x

    loomzero::Input Next(const loomzero::World& world, int tick) {
        const loomzero::Player& p = world.PlayerState();
        const bool swinging = world.IsSwinging();
        const std::string_view tag = swinging ? std::string_view(p.swing.tag) : std::string_view{};
        if (phase == Phase::Done) {
            return {};
        }
        used = used || tag == kSaberTags[static_cast<size_t>(phase)];
        if (used && finishedAt < 0 && !swinging && p.dashTicks == 0) {
            finishedAt = tick;
        }
        if (finishedAt >= 0) {
            if (tick < finishedAt + kSaberGapTicks) {
                return {};
            }
            phase = static_cast<Phase>(static_cast<int>(phase) + 1);
            phaseStart = tick;
            finishedAt = -1;
            used = false;
        }
        const int t = tick - phaseStart;
        loomzero::Input in;
        switch (phase) {
            case Phase::Combo:
                in.attackPressed = t == kSaberComboTicks[0] || t == kSaberComboTicks[1];
                if (tag == "slash2" && !queued3) {
                    queued3 = true;
                    in.attackPressed = true;
                }
                break;
            case Phase::Dash:
                in.moveX = t == 0 ? 1 : 0;
                in.dashPressed = t == 0;
                in.attackPressed = t == 1;
                break;
            case Phase::Charge: {
                if (p.saberCharge == 2 && p.charge == 2 && fullSince < 0) {
                    fullSince = tick;
                }
                const bool hold = !used && (fullSince < 0 || tick < fullSince + kSaberChargeHoldTicks);
                in.attackPressed = in.shotPressed = t == 0;
                in.attackHeld = in.shotHeld = hold;
                break;
            }
            case Phase::Wall:
                in.moveX = 1;
                in.jumpHeld = true;
                in.jumpPressed = p.body.grounded && p.body.x <= lastX && !swinging;
                in.attackPressed = p.wallSliding && !used;
                lastX = p.body.x;
                break;
            case Phase::Done:
                break;
        }
        return in;
    }
};

// turret 장면의 입력. 정해진 틱에 일반 샷을 한 발씩 쏘고(누른 틱에만 누른다), 정해진 틱부터 포대가 열릴 때까지 오른쪽으로 걷는다
loomzero::Input TurretBot(const loomzero::World& world, int tick) {
    loomzero::Input in;
    for (int at : kTurretShotTicks) {
        in.shotPressed = in.shotPressed || tick == at;
    }
    in.shotHeld = in.shotPressed;
    const bool closed = world.Mobs().Size() > 0 && (*world.Mobs().begin()).guarded;
    in.moveX = tick >= kTurretWalkTick && closed ? 1 : 0;
    return in;
}

// spike 장면의 입력. 쓰러질 때까지 오른쪽으로 달리고, 바닥 가시에 가까워지면 한 번 뛴다. 쓰러진 뒤에는 서 있는다.
// jumpTick 은 뛴 틱을 받아 적는다
loomzero::Input SpikeBot(const loomzero::World& world, int tick, bool dead, int& jumpTick) {
    loomzero::Input in;
    in.moveX = dead ? 0 : 1;
    const loomzero::Body& p = world.PlayerState().body;
    if (!dead && jumpTick < 0 && loomzero::Right(p) >= kSpikeStartX - kSpikeJumpGap) {
        jumpTick = tick;
        in.jumpPressed = true;
    }
    in.jumpHeld = !dead && jumpTick >= 0 && tick < jumpTick + 20;
    return in;
}

// cut 장면의 입력. 베지 않는 동안 적 탄 앞끝이 몸통 오른쪽 끝 앞 reach 안에 오면 베기를 한 틱 누른다
loomzero::Input CutBot(const loomzero::World& world, float reach) {
    loomzero::Input in;
    if (world.IsSwinging()) {
        return in;
    }
    const loomzero::Body& p = world.PlayerState().body;
    for (const loomzero::EnemyShot& s : world.EnemyShots()) {
        const float gap = s.x - s.radius - loomzero::Right(p);
        in.attackPressed = in.attackPressed || (gap >= 0.0f && gap <= reach);
    }
    in.attackHeld = in.attackPressed;
    return in;
}

// 지금 방의 첫 살아 있는 잡몹. 없으면 nullptr
const loomzero::Mob* FirstMob(const loomzero::World& world) {
    auto it = world.Mobs().begin();
    return it != world.Mobs().end() ? &*it : nullptr;
}

// justdash 장면: 성공 틱이 dodgeTick 일 때 즉시 풀차지로 쥔 충전을 쏘려고 샷 키를 한 번 누르는 틱. 마지막 잔상 장의 다음 틱이고, 성공 전이면 -1 이다
int InstantShotTick(int dodgeTick) {
    return dodgeTick < 0 ? -1 : dodgeTick + loomzero::kTuning.justDashHitstopTicks + kJustDashGhostOffsets.back() + 1;
}

// mark 장면의 입력. 샷 키를 눌러 버스터가 다 모이면 떼어 차지샷을 쏘고, 표식이 걸리면 표적 앞까지 걸어가 한 번 벤다.
// 베기와 히트스톱이 끝나면 그 자리에서 다시 모아 쏘고 그 뒤로는 아무것도 누르지 않는다
struct MarkBot {
    enum class Phase { Charge, WaitMark, Approach, Slash, Recharge, Idle };
    Phase phase = Phase::Charge;
    bool holding = false;  // 샷 키를 누르고 있는지

    loomzero::Input Next(const loomzero::World& world, int tick) {
        const loomzero::Player& p = world.PlayerState();
        const loomzero::Mob* dummy = FirstMob(world);
        loomzero::Input in;
        if (tick < kMarkStartTick || dummy == nullptr) {
            return in;
        }
        switch (phase) {
            case Phase::Charge:
            case Phase::Recharge:
                // 다 모인 것을 본 다음 틱에 떼면 스크립트가 차지샷을 낸다
                if (holding && p.charge == 2) {
                    holding = false;
                    phase = phase == Phase::Charge ? Phase::WaitMark : Phase::Idle;
                    break;
                }
                in.shotPressed = !holding;
                in.shotHeld = true;
                holding = true;
                break;
            case Phase::WaitMark:
                phase = dummy->markTicks > 0 ? Phase::Approach : phase;
                break;
            case Phase::Approach:
                if (loomzero::Left(world.MobHurtBox(*dummy)) - loomzero::Right(p.body) > kMarkSlashGap) {
                    in.moveX = 1;
                } else {
                    in.attackPressed = true;
                    phase = Phase::Slash;
                }
                break;
            case Phase::Slash:
                phase = !world.IsSwinging() && world.HitstopTicks() == 0 ? Phase::Recharge : phase;
                break;
            case Phase::Idle:
                break;
        }
        return in;
    }
};

// justdash 장면의 입력. 땅에 선 채 다가오는 적 탄 앞끝이 피격 판정 오른쪽 끝 앞 reach 안에 오면 오른쪽(탄 쪽)으로 대시를 한 틱 누른다.
// 첫 대시 뒤에는 성공 무적·대시·창 간격·히트스톱이 다 끝날 때까지 기다렸다가 둘째 대시를 한 번 더 누른다
struct JustDashBot {
    enum class Phase { Near, Wait, Late, Done };
    Phase phase = Phase::Near;
    int nearTick = -1;  // 첫 대시를 누른 틱
    int lateTick = -1;  // 둘째 대시를 누른 틱

    loomzero::Input Next(const loomzero::World& world, int tick) {
        const loomzero::Player& p = world.PlayerState();
        if (phase == Phase::Wait && p.dashTicks == 0 && p.dodgeInvulnTicks == 0 && p.dodgeCooldownTicks == 0 && world.HitstopTicks() == 0) {
            phase = Phase::Late;
        }
        loomzero::Input in;
        if ((phase != Phase::Near && phase != Phase::Late) || !p.body.grounded) {
            return in;
        }
        const float reach = phase == Phase::Near ? kJustDashNearReach : kJustDashLateReach;
        const float front = loomzero::Right(world.PlayerHurtBox());
        for (const loomzero::EnemyShot& s : world.EnemyShots()) {
            const float gap = s.x - s.radius - front;
            in.dashPressed = in.dashPressed || (gap >= 0.0f && gap <= reach);
        }
        if (in.dashPressed) {
            in.moveX = 1;
            (phase == Phase::Near ? nearTick : lateTick) = tick;
            phase = phase == Phase::Near ? Phase::Wait : Phase::Done;
        }
        return in;
    }
};

// practice 장면의 입력. Walker 몸통 왼쪽까지 걸어가 서고, 주기마다 샷과 베기를 누른다
loomzero::Input PracticeBot(const loomzero::World& world, int tick) {
    loomzero::Input in;
    const loomzero::Body& p = world.PlayerState().body;
    for (const loomzero::Mob& mob : world.Mobs()) {
        if (world.MobScript(mob) == "Walker") {
            in.moveX = loomzero::Right(p) < loomzero::Left(mob.body) - kPracticeReach ? 1 : 0;
        }
    }
    in.shotPressed = tick % kPracticeShotPeriod == 0;
    in.shotHeld = in.shotPressed;
    in.attackPressed = in.moveX == 0 && tick % kPracticeAttackPeriod == 0;
    return in;
}

// 이름이 name 인 방의 side 쪽(-1 왼쪽, 1 오른쪽) 문 앞으로 옮기고 그 자리를 다시 시작 자리로 삼는다. 방이나 그쪽 문이 없으면 false
bool WarpToDoor(loomzero::World& world, std::string_view name, int side) {
    const auto& rooms = world.Rooms();
    for (size_t i = 0; i < rooms.size(); ++i) {
        const loomzero::Room& room = rooms[i];
        const loomzero::Door* door = room.name == name ? room.DoorOn(side) : nullptr;
        if (door == nullptr) {
            continue;
        }
        // 몸통 옆면을 문 칸의 안쪽 면에, 발을 문 아래끝 바로 아래 칸의 윗면에 둔다
        const float w = loomzero::kTuning.playerWidth;
        const float x = side < 0 ? framework::CenterFromMinEdge(framework::TileOrigin(1, loomzero::kTileSize), w)
                                 : framework::CenterFromMaxEdge(framework::TileOrigin(room.width - 1, loomzero::kTileSize), w);
        const float feet = framework::TileOrigin(door->ty1 + 1, loomzero::kTileSize);
        world.WarpTo(static_cast<int>(i), x, feet - loomzero::kTuning.playerHeight * 0.5f);
        return true;
    }
    return false;
}

// climb 장면의 입력. 오른쪽으로 달려 문을 지나 kClimbRoom 에 들어가고, 오른쪽 벽에 막히면 점프를 눌러 벽점프로 오른다.
// 방 위쪽 절반에 서면(턱) 왼쪽으로 걸어 턱에서 떨어지고, 공중에서는 손을 떼 벽에 붙지 않고 바닥까지 떨어진다
struct ClimbBot {
    enum class Phase { Enter, Climb, Descend, Settle };
    Phase phase = Phase::Enter;
    float lastX = -1.0f;
    int settledAt = -1;  // 바닥에 내려선 틱

    loomzero::Input Next(const loomzero::World& world, int tick) {
        const loomzero::Body& body = world.PlayerState().body;
        const bool upperHalf = loomzero::Bottom(body) < world.CurrentRoom().PixelHeight() * 0.5f;
        const bool inRoom = world.CurrentTransition().phase == loomzero::TransitionPhase::None && world.CurrentRoom().name == kClimbRoom;
        if (phase == Phase::Enter && inRoom) {
            phase = Phase::Climb;
            lastX = body.x - 1.0f;  // 들어오자마자 막힌 것으로 보지 않는다
        } else if (phase == Phase::Climb && body.grounded && upperHalf) {
            phase = Phase::Descend;
        } else if (phase == Phase::Descend && body.grounded && !upperHalf) {
            phase = Phase::Settle;
            settledAt = tick;
        }
        loomzero::Input in;
        switch (phase) {
            case Phase::Enter: in.moveX = 1; break;
            case Phase::Climb:
                in.moveX = 1;
                in.jumpPressed = body.x <= lastX;
                in.jumpHeld = true;
                break;
            case Phase::Descend: in.moveX = body.grounded ? -1 : 0; break;
            case Phase::Settle: break;
        }
        lastX = body.x;
        return in;
    }
};

// boss 장면의 입력. 제자리에서 kBossShotPeriod 틱마다 샷을 쏘고, 보스가 가까이 오면 점프로 피한다
loomzero::Input BossBot(const loomzero::World& world, int tick) {
    const loomzero::Body& body = world.PlayerState().body;
    loomzero::Input in;
    in.shotPressed = tick % kBossShotPeriod == 0;
    in.shotHeld = in.shotPressed;
    in.jumpHeld = true;
    if (const loomzero::Mob* boss = world.FindBoss()) {
        const float gap = boss->body.x - body.x;
        in.jumpPressed = gap < kBossJumpDistance && gap > -kBossJumpDistance;
    }
    return in;
}

// zoom 장면의 연출 카메라 명령. 그 틱의 Step 전에 건다
void ZoomDirector(loomzero::World& world, int tick) {
    if (tick == 1) {
        world.ZoomCamera(kZoomIntroFrom, 0);
        world.ZoomCamera(1.0f, kZoomIntroTicks);
    } else if (tick == kZoomFocusTick) {
        const loomzero::Body* target = &world.PlayerState().body;
        if (auto it = world.Mobs().begin(); it != world.Mobs().end()) {
            target = &(*it).body;
        }
        world.FocusCamera(target->x, target->y, kZoomFocusTicks);
        world.ZoomCamera(kZoomFocusZoom, kZoomFocusTicks);
    } else if (tick == kZoomReturnTick) {
        world.FollowCamera(kZoomFocusTicks);
        world.ZoomCamera(1.0f, kZoomFocusTicks);
    } else if (tick == kZoomWideTick) {
        world.ZoomCamera(kZoomWide, 0);
    } else if (tick == kZoomWideTick + 1) {
        world.ZoomCamera(1.0f, 0);
    }
}

// outdoor 장면의 연출 카메라 명령. 그 틱의 Step 전에 건다
void OutdoorDirector(loomzero::World& world, int tick) {
    if (tick == 1) {
        world.ZoomCamera(kOutdoorIntroFrom, 0);
        world.ZoomCamera(1.0f, kOutdoorIntroTicks);
    } else if (tick == kOutdoorWideTick) {
        world.ZoomCamera(kOutdoorWide, kOutdoorWideTicks);
    } else if (tick == kOutdoorBackTick) {
        world.ZoomCamera(1.0f, kOutdoorWideTicks);
    }
}

// 살아 있는 보스의 남은 체력만큼 피해를 준다
void FinishBoss(loomzero::World& world) {
    const auto& mobs = world.Mobs();
    for (size_t i = 0; i < mobs.Size(); ++i) {
        if (mobs.IsLive(i) && mobs[i].boss) {
            world.DamageMob(i, mobs[i].hp);
            return;
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    const std::string_view scene = argc == 3 ? std::string_view(argv[1]) : std::string_view{};
    const bool slashScene = scene == "slash";
    const bool saberScene = scene == "saber";
    const bool shotScene = scene == "shot";
    const bool hurtScene = scene == "hurt";
    const bool climbScene = scene == "climb";
    const bool pitScene = scene == "pit";
    const bool turretScene = scene == "turret";
    const bool bossScene = scene == "boss";
    const bool spikeScene = scene == "spike";
    const bool practiceScene = scene == "practice";
    const bool cutScene = scene == "cut";
    const bool justDashScene = scene == "justdash";
    const bool markScene = scene == "mark";
    const bool zoomScene = scene == "zoom";
    const bool outdoorScene = scene == "outdoor";
    if (argc < 2 || argc > 3 || (argc == 3 && !slashScene && !saberScene && !shotScene && !hurtScene && !climbScene && !pitScene && !turretScene &&
                                 !bossScene && !spikeScene && !practiceScene && !cutScene && !justDashScene && !markScene && !zoomScene && !outdoorScene)) {
        std::fprintf(stderr, "사용: loom_loomzero_capture [slash|saber|shot|hurt|climb|pit|turret|boss|spike|practice|cut|justdash|mark|zoom|outdoor] <출력.png>\n");
        return 2;
    }
    const char* outPath = argv[argc - 1];
    std::span<const int> captureTicks = kRunTicks;
    if (slashScene || saberScene || hurtScene || climbScene || pitScene || turretScene || bossScene || spikeScene || practiceScene ||
        cutScene || justDashScene || markScene) {
        captureTicks = {};
    }
    if (shotScene) {
        captureTicks = kShotTicks;
    }
    if (zoomScene) {
        captureTicks = kZoomTicks;
    }
    if (outdoorScene) {
        captureTicks = kOutdoorTicks;
    }
    loomzero::RenderOverlay overlay;
    overlay.hitBoxes = slashScene;
    overlay.logicFrame = zoomScene;
    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(FLAG_WINDOW_HIDDEN);
    InitWindow(loomzero::kVirtualWidth, loomzero::kVirtualHeight, "loom_loomzero_capture");
    framework::LoadDebugFont();  // 게임처럼 오류 띠를 한글 디버그 글꼴로 그린다

    loomzero::World world;
    std::string err;
    const std::filesystem::path dir = framework::DesktopAssetDir(LOOM_LOOMZERO_DIR);
    loomzero::SpriteSheet art;
    // saber·turret·spike·cut·justdash·mark 장면은 프로젝트 방 대신 고정한 작은 방 하나를 쓴다
    const bool roomsLoaded =
        saberScene || turretScene || spikeScene || cutScene || justDashScene || markScene ? true : world.LoadRoomDirectory(dir / "Rooms", err);
    if (!roomsLoaded || !world.LoadScripts(dir / "Scripts", err) || (turretScene && !world.LoadRoomText("Turret", kTurretRoomText, err)) ||
        (spikeScene && !world.LoadRoomText("Spike", kSpikeRoomText, err)) || (saberScene && !world.LoadRoomText("Saber", kSaberRoomText, err)) ||
        (cutScene && !world.LoadRoomText("Cut", kCutRoomText, err)) ||
        (justDashScene && !world.LoadRoomText("JustDash", kJustDashRoomText, err)) ||
        (markScene && !world.LoadRoomText("Mark", kMarkRoomText, err)) ||
        !world.LoadSprites(dir / "Assets", err) || !art.Load(dir, world.Sprites(), err)) {
        std::fprintf(stderr, "리소스 로드 실패: %s\n", err.c_str());
        framework::UnloadDebugFont();
        CloseWindow();
        return 1;
    }
    // climb 은 Stage2 오른쪽 문 앞, pit 은 Shaft 오른쪽 문 앞(위쪽 턱)에서 시작해 오른쪽으로 달려 다음 방으로 넘어간다
    const std::string_view warpRoom = climbScene ? kClimbFromRoom : (pitScene ? kClimbRoom : kSlashRoom);
    const int warpSide = climbScene || pitScene ? 1 : -1;
    if (bossScene && !WarpToDoor(world, kBossRoom, -1)) {
        std::fprintf(stderr, "%s 방이나 그 왼쪽 문이 없다\n", std::string(kBossRoom).c_str());
        art.Unload();
        framework::UnloadDebugFont();
        CloseWindow();
        return 1;
    }
    if (practiceScene) {
        // 표적이 플레이어를 겨냥해 쏘게 하고, 플레이어가 쓰러지거나 잡몹이 쓰러져 장면이 끊기지 않게 godMode 와 무적을 켠다
        const int practiceIndex = world.FindRoomIndex(kPracticeRoom);
        if (practiceIndex >= 0) {
            world.WarpToRoom(practiceIndex);
        }
        loomzero::PracticeSettings& settings = world.MutablePractice();
        settings.godMode = true;
        settings.mobsInvincible = true;
        settings.dummyFire = loomzero::DummyFire::Aimed;
        settings.dummyFireIntervalTicks = kPracticeFireInterval;
        settings.dummyShotSpeed = loomzero::kTuning.shotSpeed * 0.5f;
        const float feet = framework::TileOrigin(world.CurrentRoom().height - 1, loomzero::kTileSize);
        const bool spawned =
            practiceIndex >= 0 && world.CurrentRoomIndex() == practiceIndex &&
            world.SpawnDebugMob("Walker", framework::TileCenter(kPracticeWalkerTx, loomzero::kTileSize), feet) &&
            world.SpawnDebugMob("Turret", framework::TileCenter(kPracticeTurretTx, loomzero::kTileSize), feet);
        if (!spawned) {
            std::fprintf(stderr, "practice 장면: %s 방으로 워프하거나 디버그 잡몹을 띄우지 못했다\n", std::string(kPracticeRoom).c_str());
            art.Unload();
            framework::UnloadDebugFont();
            CloseWindow();
            return 1;
        }
    }
    if (cutScene) {
        loomzero::PracticeSettings& settings = world.MutablePractice();
        settings.dummyFire = loomzero::DummyFire::Straight;
        settings.dummyFireIntervalTicks = kCutFireInterval;
        settings.dummyShotSpeed = loomzero::kTuning.shotSpeed * 0.5f;
    }
    if (justDashScene) {
        loomzero::PracticeSettings& settings = world.MutablePractice();
        settings.justDash = true;
        settings.instantCharge = true;
        // 차지샷이 표적에 표식을 걸어 둘째 시도 장을 어지럽히지 않게 끈다
        settings.markBurst = false;
        settings.dummyFire = loomzero::DummyFire::Straight;
        settings.dummyFireIntervalTicks = kJustDashFireInterval;
        settings.dummyShotSpeed = loomzero::kTuning.shotSpeed * 0.5f;
    }
    if (markScene) {
        loomzero::PracticeSettings& settings = world.MutablePractice();
        settings.markBurst = true;
        settings.dummyFire = loomzero::DummyFire::None;
        settings.dummyHp = kMarkDummyHp;
    }
    if (outdoorScene) {
        const int outdoorIndex = world.FindRoomIndex(kOutdoorRoom);
        if (outdoorIndex >= 0) {
            world.WarpToRoom(outdoorIndex);
        }
        if (outdoorIndex < 0 || world.CurrentRoomIndex() != outdoorIndex || world.CurrentRoom().backdrop.empty()) {
            std::fprintf(stderr, "outdoor 장면: 원경이 있는 %s 방으로 워프하지 못했다\n", std::string(kOutdoorRoom).c_str());
            art.Unload();
            framework::UnloadDebugFont();
            CloseWindow();
            return 1;
        }
    }
    if ((slashScene || shotScene || climbScene || pitScene) && !WarpToDoor(world, warpRoom, warpSide)) {
        std::fprintf(stderr, "%s 방이나 그 문이 없다\n", std::string(warpRoom).c_str());
        art.Unload();
        framework::UnloadDebugFont();
        CloseWindow();
        return 1;
    }

    int code = 0;
    RenderTexture2D screen = LoadRenderTexture(loomzero::kVirtualWidth * kFrameScale, loomzero::kVirtualHeight * kFrameScale);
    {
        framework::Canvas canvas(loomzero::kVirtualWidth, loomzero::kVirtualHeight, true, loomzero::BloomSettings());
        canvas.SetUiScale(loomzero::kUiScale);
        framework::FrameSheet sheet(kSheetColumns, 1);
        float lastX = -1.0f;
        std::vector<int> hurtCaptureTicks;  // hurt 장면: 처음 맞은 틱에 kHurtOffsets 를 더한 틱. 맞기 전에는 비어 있다
        SlashBot slashBot;
        SaberBot saberBot;
        std::array<bool, kSaberTags.size()> saberSeen{};  // saber 장면: kSaberTags 의 베기가 나왔는지
        bool saberBothFull = false;         // saber 장면: 버스터와 세이버가 함께 다 모였는지
        int saberFullTick = -1;             // saber 장면: 세이버가 다 모인 틱
        int lastSaberCharge = 0;            // saber 장면: 지난 틱의 세이버 충전 단계
        int kills = 0;                      // slash 장면: 쓰러뜨린 잡몹 수
        bool airSlashDone = false;          // slash 장면: 공중 베기가 끝났는지
        std::string lastTag;                // slash 장면: 지난 틱의 플레이어 태그와 프레임
        int lastFrame = -1;
        bool sawShot = false;               // shot 장면: 일반 샷과 차지샷이 화면에 있었는지
        bool sawCharged = false;
        ClimbBot climbBot;
        int startCameraY = 0;               // climb 장면: Shaft 에 들어와 오르기 시작할 때의 카메라 y
        int minCameraY = 0;                 // climb 장면: 오르는 동안 가장 위의 카메라 y
        int lastShotCameraY = 0;            // climb 장면: 지난 장면의 카메라 y
        bool climbing = false;
        ClimbBot::Phase lastClimbPhase = climbBot.phase;
        int pitDeathTick = -1;              // pit 장면: 쓰러진 틱
        int pitRespawnTick = -1;            // pit 장면: 다시 시작한 틱
        bool pitDeathAtFullHp = false;      // pit 장면: 체력이 가득한 채 쓰러졌는지(체력이 아니라 구덩이로 쓰러졌는지)
        int turretBounceTick = -1;          // turret 장면: 샷이 처음 튕긴 틱
        int turretOpenTick = -1;            // turret 장면: 포대가 처음 열린 틱
        int turretShotTick = -1;            // turret 장면: 적 탄이 처음 나온 틱
        int turretHitTick = -1;             // turret 장면: 플레이어가 처음 맞은 틱
        bool bossSeen = false;              // boss 장면: 보스가 나왔는지
        bool lockedWhileAlive = true;       // boss 장면: 보스가 살아 있는 동안 늘 문이 잠겨 있었는지
        bool bossWasAlive = false;
        int bossShotTick = -1;              // boss 장면: 적 탄이 처음 나온 틱
        int bossRamTick = -1;               // boss 장면: 뿔 찌르기가 처음 시작된 틱
        int bossArmedTick = -1;             // boss 장면: 보스 공격 상자가 처음 켜진 틱
        int bossDefeatTick = -1;            // boss 장면: 보스가 쓰러진 틱
        bool bossPlayerDied = false;        // boss 장면: 보스가 쓰러지기 전에 플레이어가 쓰러졌는지
        int spikeJumpTick = -1;             // spike 장면: 뛴 틱
        int spikeDeathTick = -1;            // spike 장면: 쓰러진 틱
        int spikeRespawnTick = -1;          // spike 장면: 다시 시작한 틱
        bool spikeDeathOnSpike = false;     // spike 장면: 체력이 가득하고 방 안에서(구덩이가 아니라) 쓰러졌는지
        int practiceShotTick = -1;          // practice 장면: 적 탄이 처음 나온 틱
        int practiceHitTick = -1;           // practice 장면: 잡몹이 처음 맞은 틱
        std::vector<int> cutTicks;          // cut 장면: Normal 탄을 지운 틱(지운 순서, kCutCount 개까지)
        bool cutHurt = false;               // cut 장면: Normal 탄을 kCutCount 번 지우기 전에 맞았는지
        int cutFired = 0;                   // cut 장면: 표적이 쏜 탄 수
        bool hardCut = false;               // cut 장면: Normal 탄을 다 지운 뒤(Hard 탄만 남은 뒤) 지우기가 났는지
        int deflectTick = -1;               // cut 장면: Hard 탄이 처음 튕긴 틱
        int hardHitTick = -1;               // cut 장면: Hard 탄이 튕긴 뒤 처음 맞은 틱
        JustDashBot justDashBot;
        MarkBot markBot;
        int markTick = -1;                  // mark 장면: 첫 표식이 걸린 틱
        int burstTick = -1;                 // mark 장면: 첫 격발 틱(MarkBurst 소리)
        bool burstDamage = false;           // mark 장면: 격발 틱에 Mark 피해 기록이 생겼는지
        int remarkTick = -1;                // mark 장면: 격발 뒤 다시 표식이 걸린 틱
        int blinkTick = -1;                 // mark 장면: 다시 건 표식이 깜빡이는 구간에 든 틱
        int goneTick = -1;                  // mark 장면: 다시 건 표식이 꺼진 틱
        int dodgeTick = -1;                 // justdash 장면: 처음 저스트 대시에 성공한 틱
        int dodgeCount = 0;                 // justdash 장면: 저스트 대시에 성공한 횟수
        int lateHitTick = -1;               // justdash 장면: 둘째 대시를 누른 뒤 처음 맞은 틱
        bool lateWindowOpened = false;      // justdash 장면: 둘째 대시에서 회피 창이 열렸는지
        bool hurtBeforeLate = false;        // justdash 장면: 둘째 대시를 누르기 전에 체력이 줄었는지
        int bankTick = -1;                  // justdash 장면: 성공 뒤 충전이 처음 다 모인 상태(charge 2)가 된 틱
        bool bankClean = false;             // justdash 장면: 그 틱에 플레이어 샷이 하나도 없었는지(샷 키를 누르지 않았다)
        bool instantFired = false;          // justdash 장면: 샷 키를 누른 틱에 차지샷이 새로 나가고 충전이 비었는지
        bool instantFlying = false;         // justdash 장면: 그 kInstantShotAfter 틱 뒤에 차지샷이 날아가고 충전이 비어 있는지
        bool zoomIntroSeen = false;         // zoom 장면: 들어오는 동안 배율이 1 보다 작았는지
        bool zoomIntroLanded = false;       // zoom 장면: 들어온 뒤 그리기 카메라가 로직 카메라와 같았는지
        bool zoomFocusReached = false;      // zoom 장면: 당긴 배율에 닿았는지
        bool zoomReturned = false;          // zoom 장면: 되돌아온 뒤 그리기 카메라가 로직 카메라와 같았는지
        const int outdoorStartCameraY = world.CameraY();
        bool outdoorRose = false;           // outdoor 장면: 달리는 동안 로직 카메라가 처음보다 위로 올라갔는지(언덕)
        bool outdoorWideReached = false;    // outdoor 장면: 줄인 배율에 닿았는지
        bool outdoorReturned = false;       // outdoor 장면: 되돌아온 뒤 그리기 카메라가 로직 카메라와 같았는지
        bool sceneDone = false;
        for (int tick = 1; !airSlashDone && !sceneDone; ++tick) {
            int limit = slashScene ? kSlashTickLimit : (hurtScene && hurtCaptureTicks.empty() ? kHurtTickLimit : 0);
            limit = climbScene ? kClimbTickLimit : (pitScene ? kPitTickLimit : (turretScene ? kTurretTickLimit : limit));
            limit = bossScene ? kBossTickLimit : (spikeScene ? kSpikeTickLimit : limit);
            limit = practiceScene ? kPracticeTickLimit : limit;
            limit = cutScene ? kCutTickLimit : limit;
            limit = justDashScene ? kJustDashTickLimit : limit;
            limit = markScene ? kMarkTickLimit : limit;
            limit = saberScene ? kSaberTickLimit : limit;
            if (tick > (limit > 0 ? limit : captureTicks.back())) {
                break;
            }
            loomzero::Input in;
            if (slashScene) {
                in = slashBot.Next(world, tick);
            } else if (saberScene) {
                in = saberBot.Next(world, tick);
            } else if (shotScene) {
                in = ShotBot(tick);
            } else if (hurtScene) {
                in = HurtBot(world, lastX, tick);
            } else if (climbScene) {
                in = climbBot.Next(world, tick);
            } else if (turretScene) {
                in = TurretBot(world, tick);
            } else if (bossScene) {
                in = BossBot(world, tick);
            } else if (spikeScene) {
                in = SpikeBot(world, tick, spikeDeathTick >= 0, spikeJumpTick);
            } else if (practiceScene) {
                in = PracticeBot(world, tick);
            } else if (cutScene) {
                in = CutBot(world, kCutReach);
            } else if (justDashScene) {
                in = justDashBot.Next(world, tick);
                in.shotPressed = in.shotHeld = tick == InstantShotTick(dodgeTick);
            } else if (markScene) {
                in = markBot.Next(world, tick);
            } else if (zoomScene) {
                in = tick >= kZoomRunTick ? RunRightBot(world, lastX, tick) : loomzero::Input{};
            } else if (outdoorScene) {
                in = tick >= kOutdoorRunTick ? RunRightBot(world, lastX, tick) : loomzero::Input{};
            } else if (pitScene) {
                // 구덩이에 떨어져 쓰러질 때까지 오른쪽으로 달리고, 다시 시작한 뒤에는 서 있는다
                in.moveX = pitDeathTick < 0 ? 1 : 0;
            } else {
                in = RunRightBot(world, lastX, tick);
            }
            if (bossScene && bossRamTick < 0) {
                // 걷는 보스 바로 앞에 세워 두면 걷기를 멈출 때 사거리 안이라 뿔로 찌른다. 찌르기가 시작되면 그 자리에 둔다
                const loomzero::Mob* boss = world.FindBoss();
                if (boss != nullptr && boss->walkSpeed != 0.0f) {
                    const loomzero::Body& b = boss->body;
                    const loomzero::Body& p = world.PlayerState().body;
                    const float edge = b.x + static_cast<float>(b.facing) * b.w * 0.5f;
                    world.TeleportPlayer(edge + static_cast<float>(b.facing) * (kBossRamGap + p.w * 0.5f), p.y);
                }
            }
            lastX = world.PlayerState().body.x;
            const int hpBefore = world.PlayerState().hp;
            const bool deadBefore = world.PlayerState().deadTicks > 0;
            const loomzero::TransitionPhase phaseBefore = world.CurrentTransition().phase;
            const size_t explosionsBefore = world.Explosions().size();
            const int dodgeInvulnBefore = world.PlayerState().dodgeInvulnTicks;  // justdash 장면: 성공 무적이 새로 걸렸는지 본다
            // justdash 장면: 차지샷이 새로 나갔는지 본다
            const auto chargedBefore = std::count_if(world.Shots().begin(), world.Shots().end(), [](const loomzero::Shot& s) { return s.charged; });
            const int markBefore = FirstMob(world) != nullptr ? FirstMob(world)->markTicks : 0;  // mark 장면: 표식이 새로 걸리거나 꺼졌는지 본다
            int flashBefore = 0;
            for (const loomzero::Mob& mob : world.Mobs()) {
                flashBefore += mob.flashTicks;
            }
            if (zoomScene) {
                ZoomDirector(world, tick);
            }
            if (outdoorScene) {
                OutdoorDirector(world, tick);
            }
            world.Step(in);
            if (outdoorScene) {
                const loomzero::RenderCamera cam = world.ViewCamera();
                const bool onLogic = cam.zoom == 1.0f && cam.x == static_cast<float>(world.CameraX()) &&
                                     cam.y == static_cast<float>(world.CameraY());
                outdoorRose = outdoorRose || world.CameraY() < outdoorStartCameraY;
                outdoorWideReached = outdoorWideReached || (tick < kOutdoorBackTick && cam.zoom == kOutdoorWide);
                outdoorReturned = outdoorReturned || (tick > kOutdoorBackTick + kOutdoorWideTicks && onLogic);
            }
            if (zoomScene) {
                const loomzero::RenderCamera cam = world.ViewCamera();
                const bool onLogic = cam.zoom == 1.0f && cam.x == static_cast<float>(world.CameraX()) &&
                                     cam.y == static_cast<float>(world.CameraY());
                zoomIntroSeen = zoomIntroSeen || (tick < kZoomIntroTicks && cam.zoom < 1.0f);
                zoomIntroLanded = zoomIntroLanded || (tick > kZoomIntroTicks && tick < kZoomFocusTick && onLogic);
                zoomFocusReached = zoomFocusReached || (tick > kZoomFocusTick + kZoomFocusTicks && tick < kZoomReturnTick &&
                                                        cam.zoom == kZoomFocusZoom);
                zoomReturned = zoomReturned || (tick > kZoomReturnTick + kZoomFocusTicks && tick < kZoomWideTick && onLogic);
            }
            if (hurtScene && hurtCaptureTicks.empty() && world.PlayerState().hp < hpBefore) {
                for (int offset : kHurtOffsets) {
                    hurtCaptureTicks.push_back(tick + offset);
                }
                captureTicks = hurtCaptureTicks;
            }
            bool capture = std::find(captureTicks.begin(), captureTicks.end(), tick) != captureTicks.end();
            const loomzero::Player& player = world.PlayerState();
            const std::string tag(player.anim.animator.Current());
            const int frame = player.anim.animator.ClipFrame();
            // 이번 틱에 잡몹이 맞았는지(번쩍임이 새로 켜졌거나 쓰러져 폭발이 생겼다)
            int flashAfter = 0;
            for (const loomzero::Mob& mob : world.Mobs()) {
                flashAfter += mob.flashTicks;
            }
            const bool killed = world.Explosions().size() > explosionsBefore;
            const bool hit = killed || flashAfter > flashBefore;
            for (const loomzero::Shot& shot : world.Shots()) {
                (shot.charged ? sawCharged : sawShot) = true;
            }
            if (slashScene) {
                kills += killed ? 1 : 0;
                const bool attacking = IsAttackTag(tag) && world.IsSwinging();
                capture = (attacking && (tag != lastTag || frame != lastFrame)) || hit;
                if (lastTag == "airslash" && !(tag == "airslash" && world.IsSwinging())) {
                    airSlashDone = true;
                    capture = true;
                }
                lastTag = world.IsSwinging() ? tag : std::string{};
                lastFrame = frame;
            }
            const loomzero::Transition& transition = world.CurrentTransition();
            // 전환 스크롤의 첫 틱부터 kScrollCaptureEvery 틱마다, 그리고 전환이 끝난 틱
            const bool scrollShot = (transition.phase == loomzero::TransitionPhase::Scrolling && transition.tick % kScrollCaptureEvery == 1) ||
                                    (phaseBefore != loomzero::TransitionPhase::None && transition.phase == loomzero::TransitionPhase::None);
            if (climbScene) {
                const bool justEntered = !climbing && climbBot.phase == ClimbBot::Phase::Climb;
                if (justEntered) {
                    climbing = true;
                    startCameraY = minCameraY = world.CameraY();
                }
                if (climbing && climbBot.phase == ClimbBot::Phase::Climb) {
                    minCameraY = std::min(minCameraY, world.CameraY());
                }
                const bool moved = climbing && std::abs(world.CameraY() - lastShotCameraY) >= kClimbCaptureStep;
                const bool settled = climbBot.phase == ClimbBot::Phase::Settle && tick >= climbBot.settledAt + kClimbSettleTicks;
                // 턱에 올라선 틱
                const bool onLedge = climbBot.phase == ClimbBot::Phase::Descend && lastClimbPhase == ClimbBot::Phase::Climb;
                lastClimbPhase = climbBot.phase;
                capture = tick == 1 || scrollShot || onLedge || moved || settled;
                sceneDone = settled;
                lastShotCameraY = capture ? world.CameraY() : lastShotCameraY;
            }
            if (pitScene) {
                const bool dead = player.deadTicks > 0;
                if (dead && !deadBefore) {
                    pitDeathTick = tick;
                    pitDeathAtFullHp = hpBefore == loomzero::kTuning.playerMaxHp;
                }
                if (!dead && deadBefore) {
                    pitRespawnTick = tick;
                }
                const bool falling = !dead && pitDeathTick < 0 && world.CurrentRoom().name == kPitRoom &&
                                     loomzero::Bottom(player.body) > world.CurrentRoom().PixelHeight() - loomzero::kTileSize &&
                                     tick % kPitFallEvery == 0;
                bool marked = false;
                for (int offset : kPitDeathOffsets) {
                    marked = marked || (pitDeathTick >= 0 && tick == pitDeathTick + offset);
                }
                for (int offset : kPitRespawnOffsets) {
                    marked = marked || (pitRespawnTick >= 0 && tick == pitRespawnTick + offset);
                }
                capture = tick == 1 || scrollShot || falling || marked;
                sceneDone = pitRespawnTick >= 0 && tick >= pitRespawnTick + kPitRespawnOffsets.back();
            }
            bool showBoxes = slashScene || saberScene;
            if (turretScene) {
                const bool open = world.Mobs().Size() > 0 && !(*world.Mobs().begin()).guarded;
                const bool bounced = std::any_of(world.Shots().begin(), world.Shots().end(), [](const loomzero::Shot& s) { return s.deflected; });
                if (bounced && turretBounceTick < 0) {
                    turretBounceTick = tick;
                }
                if (open && turretOpenTick < 0) {
                    turretOpenTick = tick;
                }
                if (!world.EnemyShots().empty() && turretShotTick < 0) {
                    turretShotTick = tick;
                }
                if (player.hp < hpBefore && turretHitTick < 0) {
                    turretHitTick = tick;
                }
                auto at = [tick](int from, int after) { return from >= 0 && tick == from + after; };
                capture = tick == 1 || at(turretBounceTick, 0) || at(turretBounceTick, kTurretBounceAfter) ||
                          at(turretOpenTick, kTurretOpenAfter) || at(turretShotTick, 0) || at(turretShotTick, kTurretShotAfter) ||
                          at(turretHitTick, 0);
                // 적 탄이 날아오는 두 장과 맞은 장에는 판정을 덧그려 피격 판정과 탄 판정 원을 보인다
                showBoxes = at(turretShotTick, 0) || at(turretShotTick, kTurretShotAfter) || at(turretHitTick, 0);
                sceneDone = turretHitTick >= 0 && tick >= turretHitTick + kTurretHitSettle;
            }
            if (spikeScene) {
                const bool dead = player.deadTicks > 0;
                if (dead && !deadBefore) {
                    spikeDeathTick = tick;
                    spikeDeathOnSpike = hpBefore == loomzero::kTuning.playerMaxHp &&
                                        loomzero::Top(player.body) < world.CurrentRoom().PixelHeight();
                }
                if (!dead && deadBefore) {
                    spikeRespawnTick = tick;
                }
                auto at = [tick](int from, int after) { return from >= 0 && tick == from + after; };
                bool marked = false;
                for (int offset : kSpikeDeathOffsets) {
                    marked = marked || at(spikeDeathTick, offset);
                }
                capture = tick == 1 || at(spikeJumpTick, kSpikeAirAfter) || marked || at(spikeRespawnTick, kSpikeRespawnAfter);
                sceneDone = spikeRespawnTick >= 0 && tick >= spikeRespawnTick + kSpikeRespawnAfter;
            }
            if (saberScene) {
                const bool swinging = world.IsSwinging();
                bool newTag = false;
                for (size_t i = 0; i < kSaberTags.size(); ++i) {
                    const bool now = swinging && tag == kSaberTags[i];
                    saberSeen[i] = saberSeen[i] || now;
                    newTag = newTag || now;
                }
                saberBothFull = saberBothFull || (player.saberCharge == 2 && player.charge == 2);
                saberFullTick = player.saberCharge == 2 ? (saberFullTick < 0 ? tick : saberFullTick) : -1;
                const bool spark = saberFullTick >= 0 && tick > saberFullTick && (tick - saberFullTick) % kSaberSparkEvery == 0;
                sceneDone = saberBot.phase == SaberBot::Phase::Done;
                capture = (newTag && (tag != lastTag || frame != lastFrame)) || player.saberCharge > lastSaberCharge || spark || sceneDone;
                lastTag = swinging ? tag : std::string{};
                lastFrame = frame;
                lastSaberCharge = player.saberCharge;
            }
            if (practiceScene) {
                if (!world.EnemyShots().empty() && practiceShotTick < 0) {
                    practiceShotTick = tick;
                }
                if (hit && practiceHitTick < 0) {
                    practiceHitTick = tick;
                }
                auto at = [tick](int from, int after) { return from >= 0 && tick == from + after; };
                capture = tick == 1 || at(practiceShotTick, kPracticeShotAfter) || at(practiceHitTick, 0) || at(practiceHitTick, kPracticeHitAfter);
                sceneDone = practiceHitTick >= 0 && practiceShotTick >= 0 && tick >= std::max(practiceHitTick + kPracticeHitAfter,
                                                                                               practiceShotTick + kPracticeShotAfter);
            }
            if (cutScene) {
                // 사건은 효과음으로 센다: 표적이 쏠 때 EnemyShot, Normal 탄을 지울 때 Cut, Hard 탄이 처음 튕길 때 Deflect 를 탄마다 하나씩 낸다.
                // 효과음 대기열은 넘치면 버리므로 틱마다 비워 이번 틱 것만 센다
                const std::vector<loomzero::Sfx> sfx = world.ConsumeSfxEvents();
                const auto heard = [&sfx](loomzero::Sfx s) { return std::find(sfx.begin(), sfx.end(), s) != sfx.end(); };
                cutFired += static_cast<int>(std::count(sfx.begin(), sfx.end(), loomzero::Sfx::EnemyShot));
                // 탄 종류는 쏠 때 정해지므로 Normal 탄 kCutCount 발을 쏜 뒤 바꾼다. 그래서 그 kCutCount 번을 지운 뒤 나는 지우기는 Hard 탄이 지워진 것이다
                if (cutFired >= static_cast<int>(kCutCount)) {
                    world.MutablePractice().dummyShotKind = loomzero::ShotKind::Hard;
                }
                const bool normalDone = cutTicks.size() >= kCutCount;
                if (heard(loomzero::Sfx::Cut)) {
                    if (normalDone) {
                        hardCut = true;
                    } else {
                        cutTicks.push_back(tick);
                    }
                }
                const bool hurt = player.hp < hpBefore;
                cutHurt = cutHurt || (hurt && !normalDone);
                if (heard(loomzero::Sfx::Deflect) && deflectTick < 0) {
                    deflectTick = tick;
                }
                if (hurt && deflectTick >= 0 && hardHitTick < 0) {
                    hardHitTick = tick;
                }
                auto at = [tick](int from, int after) { return from >= 0 && tick == from + after; };
                const bool cutNow = !cutTicks.empty() && tick == cutTicks.back();
                bool marked = cutNow || at(hardHitTick, 0);
                for (int offset : kCutOffsets) {
                    marked = marked || (!cutTicks.empty() && at(cutTicks.front(), offset));
                }
                for (int offset : kDeflectOffsets) {
                    marked = marked || at(deflectTick, offset);
                }
                capture = marked;
                showBoxes = cutNow || at(deflectTick, 0) || at(hardHitTick, 0);
                sceneDone = hardHitTick >= 0 && tick >= std::max(hardHitTick, deflectTick + kDeflectOffsets.back());
            }
            if (justDashScene) {
                const bool dodged = dodgeInvulnBefore == 0 && player.dodgeInvulnTicks > 0;
                const bool hurt = player.hp < hpBefore;
                dodgeCount += dodged ? 1 : 0;
                if (dodged && dodgeTick < 0) {
                    dodgeTick = tick;
                }
                // 둘째 대시를 누른 틱에는 창이 열려 있어야 한다(그 틱에 바로 성공했으면 JustDodge 가 창을 닫았다)
                if (tick == justDashBot.lateTick) {
                    lateWindowOpened = player.dodgeTicks > 0 || dodged;
                }
                hurtBeforeLate = hurtBeforeLate || (hurt && justDashBot.lateTick < 0);
                if (hurt && justDashBot.lateTick >= 0 && lateHitTick < 0) {
                    lateHitTick = tick;
                }
                auto at = [tick](int from, int after) { return from >= 0 && tick == from + after; };
                // 잔상은 히트스톱 동안 줄지 않으므로 히트스톱이 끝난 틱부터 잰다
                const int stopTicks = loomzero::kTuning.justDashHitstopTicks;
                bool marked = at(justDashBot.nearTick, 0) || at(dodgeTick, 0) || at(dodgeTick, std::max(1, stopTicks / 2)) ||
                              at(justDashBot.lateTick, 0) || at(justDashBot.lateTick, loomzero::kTuning.justDashWindowTicks) ||
                              at(lateHitTick, 0);
                for (int offset : kJustDashGhostOffsets) {
                    marked = marked || at(dodgeTick, stopTicks + offset);
                }
                // 즉시 풀차지: 쥔 충전은 샷 키를 누르기 전까지 쏘지 않고, 누른 틱에 차지샷으로 나간다
                const auto chargedNow =
                    std::count_if(world.Shots().begin(), world.Shots().end(), [](const loomzero::Shot& s) { return s.charged; });
                if (dodgeTick >= 0 && bankTick < 0 && player.charge == 2) {
                    bankTick = tick;
                    bankClean = world.Shots().empty();
                }
                const int pressTick = InstantShotTick(dodgeTick);
                if (at(pressTick, 0)) {
                    instantFired = chargedNow > chargedBefore && player.charge == 0;
                }
                if (at(pressTick, kInstantShotAfter)) {
                    instantFlying = chargedNow > 0 && player.charge == 0;
                }
                marked = marked || at(bankTick, 0) || at(pressTick, kInstantShotAfter);
                capture = marked;
                showBoxes = at(dodgeTick, 0) || at(lateHitTick, 0);
                sceneDone = lateHitTick >= 0;
            }
            if (markScene) {
                // 격발은 효과음으로 센다. 효과음 대기열은 넘치면 버리므로 틱마다 비워 이번 틱 것만 본다
                const std::vector<loomzero::Sfx> sfx = world.ConsumeSfxEvents();
                const bool burst = std::find(sfx.begin(), sfx.end(), loomzero::Sfx::MarkBurst) != sfx.end();
                const loomzero::Mob* dummy = FirstMob(world);
                const int markNow = dummy != nullptr ? dummy->markTicks : 0;
                // 차지샷이 건 틱에는 표식이 markTicks 로 가득 차 있다(효과 틱이 샷보다 먼저 돈다)
                const bool marked = markBefore < markNow && markNow == loomzero::kTuning.markTicks;
                if (burst && burstTick < 0 && markTick >= 0) {
                    burstTick = tick;
                    const std::vector<loomzero::DamageRecord>& log = world.DamageLog();
                    burstDamage = std::any_of(log.begin(), log.end(), [&world](const loomzero::DamageRecord& r) {
                        return r.source == loomzero::DamageSource::Mark && r.tick == world.TickCount();
                    });
                }
                if (marked && markTick < 0) {
                    markTick = tick;
                } else if (marked && burstTick >= 0 && remarkTick < 0) {
                    remarkTick = tick;
                }
                if (remarkTick >= 0 && blinkTick < 0 && markNow > 0 && markNow * 3 < loomzero::kTuning.markTicks) {
                    blinkTick = tick;
                }
                if (remarkTick >= 0 && goneTick < 0 && markBefore > 0 && markNow == 0) {
                    goneTick = tick;
                }
                auto at = [tick](int from, int after) { return from >= 0 && tick == from + after; };
                const int burstStop = burstTick >= 0 ? burstTick + loomzero::kTuning.markBurstHitstopTicks : -1;
                bool shot = at(burstTick, 0) || at(goneTick, kMarkGoneAfter);
                for (int offset : kMarkOffsets) {
                    shot = shot || at(markTick, offset);
                }
                for (int offset : kBurstOffsets) {
                    shot = shot || at(burstStop, offset);
                }
                for (int offset : kMarkBlinkOffsets) {
                    shot = shot || at(blinkTick, offset);
                }
                capture = shot;
                showBoxes = at(markTick, 0) || at(burstTick, 0);
                sceneDone = goneTick >= 0 && tick >= goneTick + kMarkGoneAfter;
            }
            if (bossScene) {
                if (world.PlayerState().deadTicks > 0 && bossDefeatTick < 0) {
                    bossPlayerDied = true;
                }
                if (tick == kBossFinishTick || (bossArmedTick >= 0 && tick == bossArmedTick + kBossFinishAfterArmed)) {
                    FinishBoss(world);
                }
                const loomzero::Mob* boss = world.FindBoss();
                if (boss != nullptr) {
                    bossSeen = true;
                    lockedWhileAlive = lockedWhileAlive && world.DoorsLocked();
                }
                if (bossWasAlive && boss == nullptr && bossDefeatTick < 0 && world.BossDefeated(world.CurrentRoomIndex())) {
                    bossDefeatTick = tick;
                }
                bossWasAlive = boss != nullptr;
                const bool ramming = boss != nullptr && boss->anim.animator.Current() == kBossRamTag;
                loomzero::HitBox attack;
                const bool armed = boss != nullptr && world.MobAttackBox(*boss, attack);
                if (!world.EnemyShots().empty() && bossShotTick < 0) {
                    bossShotTick = tick;
                }
                bool ramShot = false;
                if (ramming && bossRamTick < 0) {
                    bossRamTick = tick;
                    ramShot = true;
                }
                if (armed && bossArmedTick < 0) {
                    bossArmedTick = tick;
                    ramShot = true;
                }
                auto at = [tick](int from, int after) { return from >= 0 && tick == from + after; };
                bool defeatShot = false;
                for (int offset : kBossDefeatOffsets) {
                    defeatShot = defeatShot || at(bossDefeatTick, offset);
                }
                const bool introZoomShot =
                    std::find(kBossIntroZoomTicks.begin(), kBossIntroZoomTicks.end(), tick) != kBossIntroZoomTicks.end();
                capture = tick == kBossIntroTick || introZoomShot || at(bossShotTick, 0) || at(bossShotTick, kBossShotAfter) || ramShot || defeatShot ||
                          at(bossDefeatTick, kBossOpenAfter);
                showBoxes = ramShot;
                sceneDone = bossDefeatTick >= 0 && tick >= bossDefeatTick + kBossOpenAfter;
            }
            if (capture) {
                overlay.hitBoxes = showBoxes;
                canvas.SetAberration(world.Aberration().Amplitude());
                canvas.Begin();
                loomzero::RenderWorld(world, art, overlay);
                canvas.End();
                canvas.BeginUi();
                loomzero::RenderUi(world, overlay);
                canvas.EndUi();
                canvas.ApplyPostFx();
                BeginTextureMode(screen);
                canvas.PresentTo(screen.texture.width, screen.texture.height, BLACK, true);
                EndTextureMode();
                // D 대시(대시 점프 포함), W 벽 미끄럼, X 베는 중, 문 전환 중이면 O 열림·S 스크롤·C 닫힘
                const char* motion = player.dashTicks > 0 || player.dashJump ? " D" : (player.wallSliding ? " W" : "");
                if (world.IsSwinging()) {
                    motion = " X";
                }
                switch (world.CurrentTransition().phase) {
                    case loomzero::TransitionPhase::Opening: motion = " O"; break;
                    case loomzero::TransitionPhase::Scrolling: motion = " S"; break;
                    case loomzero::TransitionPhase::Closing: motion = " C"; break;
                    case loomzero::TransitionPhase::None: break;
                }
                char label[64];
                loomzero::HitBox box;
                if (saberScene) {
                    // 세이버 장면: 베는 중이면 태그와 태그 안 프레임, 베기 상자가 켜졌으면 A, 세이버·버스터 충전 단계, 움직임
                    std::snprintf(label, sizeof(label), "t%d %s f%d%s sc%d bc%d%s", tick, world.IsSwinging() ? tag.c_str() : "-", frame,
                                  world.PlayerAttackBox(box) ? " A" : "", player.saberCharge, player.charge, motion);
                } else if (slashScene) {
                    // 베기 장면: 태그와 태그 안 프레임, 베기 상자가 켜졌으면 A, 잡몹이 맞았으면 H, 남은 잡몹 수
                    std::snprintf(label, sizeof(label), "t%d %s f%d%s%s mobs %zu", tick, tag.c_str(), frame,
                                  world.PlayerAttackBox(box) ? " A" : "", hit ? " H" : "", world.Mobs().Size());
                } else if (shotScene) {
                    // 샷 장면: 화면의 샷 수와 충전 단계
                    std::snprintf(label, sizeof(label), "t%d shots %zu charge %d", tick, world.Shots().size(), player.charge);
                } else if (hurtScene) {
                    // 피격 장면: 처음 맞은 틱부터 지난 틱, 체력, 피격 색수차 세기와 흔들림 오프셋(캔버스 픽셀), 남은 히트스톱 틱
                    const auto [shakeX, shakeY] = world.Shake().Offset();
                    std::snprintf(label, sizeof(label), "t%d hit+%d hp %d ab %.1f sh %+.0f,%+.0f hs %d", tick,
                                  tick - hurtCaptureTicks.front(), player.hp, world.Aberration().Amplitude(), std::round(shakeX),
                                  std::round(shakeY), world.HitstopTicks());
                } else if (climbScene) {
                    // 오르기 장면: 카메라 x, y 와 몸통 발 높이
                    std::snprintf(label, sizeof(label), "t%d cam %d,%d foot %d%s", tick, world.CameraX(), world.CameraY(),
                                  static_cast<int>(loomzero::Bottom(player.body)), motion);
                } else if (turretScene) {
                    // 포대 장면: 플레이어 샷 수(튕긴 샷 수), 적 탄 수, 체력. 포대가 닫혀 있으면 G
                    const bool bouncedNow = std::count_if(world.Shots().begin(), world.Shots().end(),
                                                          [](const loomzero::Shot& s) { return s.deflected; }) > 0;
                    const bool closed = world.Mobs().Size() > 0 && (*world.Mobs().begin()).guarded;
                    std::snprintf(label, sizeof(label), "t%d shots %zu%s enemy %zu hp %d%s", tick, world.Shots().size(),
                                  bouncedNow ? " B" : "", world.EnemyShots().size(), player.hp, closed ? " G" : "");
                } else if (bossScene) {
                    // 보스 장면: 보스 체력/최대 체력(없으면 -), 문이 잠겼으면 L, 막는 중이면 G, 공격 상자가 켜졌으면 A, 적 탄 수, 플레이어 체력
                    const loomzero::Mob* boss = world.FindBoss();
                    loomzero::HitBox attack;
                    const bool armed = boss != nullptr && world.MobAttackBox(*boss, attack);
                    std::snprintf(label, sizeof(label), "t%d boss %d/%d%s%s%s enemy %zu hp %d", tick, boss ? boss->hp : -1,
                                  boss ? boss->maxHp : -1, world.DoorsLocked() ? " L" : "", boss && boss->guarded ? " G" : "",
                                  armed ? " A" : "", world.EnemyShots().size(), player.hp);
                } else if (cutScene) {
                    // 지우기 장면: 베는 중이면 태그와 태그 안 프레임, 베기 상자가 켜졌으면 A, 적 탄 수와 그중 Hard 탄 수, Normal 탄을 지운 횟수, 체력
                    const auto hard = std::count_if(world.EnemyShots().begin(), world.EnemyShots().end(),
                                                    [](const loomzero::EnemyShot& s) { return s.kind == loomzero::ShotKind::Hard; });
                    std::snprintf(label, sizeof(label), "t%d %s f%d%s enemy %zu hard %d cuts %zu hp %d", tick,
                                  world.IsSwinging() ? tag.c_str() : "-", frame, world.PlayerAttackBox(box) ? " A" : "",
                                  world.EnemyShots().size(), static_cast<int>(hard), cutTicks.size(), player.hp);
                } else if (justDashScene) {
                    // 저스트 대시 장면: 남은 회피 창(dodgeTicks), 남은 성공 무적(dodgeInvulnTicks), 남은 히트스톱, 적 탄 수, 플레이어 체력, 움직임
                    std::snprintf(label, sizeof(label), "t%d win %d inv %d hs %d enemy %zu hp %d ch %d shots %zu%s", tick, player.dodgeTicks,
                                  player.dodgeInvulnTicks, world.HitstopTicks(), world.EnemyShots().size(), player.hp, player.charge,
                                  world.Shots().size(), motion);
                } else if (markScene) {
                    // 표식 장면: 표적의 표식 남은 틱과 체력, 버스터 충전 단계, 베는 중이면 태그, 움직임
                    const loomzero::Mob* dummy = FirstMob(world);
                    std::snprintf(label, sizeof(label), "t%d mark %d dummy %d charge %d %s%s", tick, dummy ? dummy->markTicks : -1,
                                  dummy ? dummy->hp : -1, player.charge, world.IsSwinging() ? tag.c_str() : "-", motion);
                } else if (practiceScene) {
                    // 연습 장면: 카메라 x, 적 탄 수, 플레이어 샷 수, 잡몹 수, 잡몹이 맞았으면 H
                    std::snprintf(label, sizeof(label), "t%d cam %d enemy %zu shots %zu mobs %zu%s", tick, world.CameraX(),
                                  world.EnemyShots().size(), world.Shots().size(), world.Mobs().Size(), hit ? " H" : "");
                } else if (zoomScene || outdoorScene) {
                    // 줌·야외 장면: 그리기 카메라 배율과 왼쪽 위, 로직 카메라
                    const loomzero::RenderCamera cam = world.ViewCamera();
                    std::snprintf(label, sizeof(label), "t%d zoom %.2f view %.0f,%.0f cam %d,%d", tick, cam.zoom, cam.x, cam.y,
                                  world.CameraX(), world.CameraY());
                } else if (spikeScene) {
                    // 가시 장면: 체력. 쓰러져 있으면 다시 시작까지 남은 틱
                    if (player.deadTicks > 0) {
                        std::snprintf(label, sizeof(label), "t%d hp %d dead %d", tick, player.hp, player.deadTicks);
                    } else {
                        std::snprintf(label, sizeof(label), "t%d hp %d x %d%s", tick, player.hp, static_cast<int>(player.body.x), motion);
                    }
                } else if (pitScene) {
                    // 구덩이 장면: 카메라 x, y, 발 높이, 체력. 쓰러져 있으면 다시 시작까지 남은 틱
                    if (player.deadTicks > 0) {
                        std::snprintf(label, sizeof(label), "t%d cam %d,%d dead %d", tick, world.CameraX(), world.CameraY(),
                                      player.deadTicks);
                    } else {
                        std::snprintf(label, sizeof(label), "t%d cam %d,%d foot %d hp %d%s", tick, world.CameraX(), world.CameraY(),
                                      static_cast<int>(loomzero::Bottom(player.body)), player.hp, motion);
                    }
                } else {
                    std::snprintf(label, sizeof(label), "t%d cam %d mobs %zu%s", tick, world.CameraX(), world.Mobs().Size(), motion);
                }
                sheet.Add(screen, label);
            }
        }
        if (saberScene && (!sceneDone || !saberBothFull || std::find(saberSeen.begin(), saberSeen.end(), false) != saberSeen.end())) {
            std::fprintf(stderr, "saber 장면: %d 틱 안에 3타(%s)·대시 베기(%s)·차지 베기(%s)·벽 베기(%s)를 모두 쓰지 못했거나 버스터와 세이버를 함께 다 모으지(%s) 못했다\n",
                         kSaberTickLimit, saberSeen[0] ? "예" : "아니오", saberSeen[1] ? "예" : "아니오", saberSeen[2] ? "예" : "아니오",
                         saberSeen[3] ? "예" : "아니오", saberBothFull ? "예" : "아니오");
            code = 1;
        }
        if (shotScene && (!sawShot || !sawCharged)) {
            std::fprintf(stderr, "shot 장면: 일반 샷(%s)과 차지샷(%s)이 모두 나가지 않았다\n", sawShot ? "나감" : "안 나감",
                         sawCharged ? "나감" : "안 나감");
            code = 1;
        }
        if (turretScene && (turretBounceTick < 0 || turretShotTick < 0)) {
            std::fprintf(stderr, "turret 장면: 닫힌 포대가 샷을 튕기고(%s) 열려 탄을 쏘지(%s) 못했다\n", turretBounceTick >= 0 ? "튕김" : "안 튕김",
                         turretShotTick >= 0 ? "쏨" : "안 쏨");
            code = 1;
        }
        if (practiceScene && (practiceShotTick < 0 || practiceHitTick < 0)) {
            std::fprintf(stderr, "practice 장면: 표적이 적 탄을 쏘고(%s) 잡몹이 맞는(%s) 모습을 보지 못했다\n", practiceShotTick >= 0 ? "쏨" : "안 쏨",
                         practiceHitTick >= 0 ? "맞음" : "안 맞음");
            code = 1;
        }
        if (cutScene && (cutTicks.size() < kCutCount || cutHurt || hardCut || deflectTick < 0 || hardHitTick < 0)) {
            std::fprintf(stderr,
                         "cut 장면: %d 틱 안에 Normal 탄 %zu 번 지우기(%zu 번), 그동안 맞지 않기(%s), Hard 탄이 지워지지 않기(%s), "
                         "Hard 탄 튕김(%s), 튕긴 뒤 맞기(%s)가 나오지 않았다\n",
                         kCutTickLimit, kCutCount, cutTicks.size(), cutHurt ? "아니오" : "예", hardCut ? "아니오" : "예",
                         deflectTick >= 0 ? "예" : "아니오", hardHitTick >= 0 ? "예" : "아니오");
            code = 1;
        }
        if (justDashScene) {
            // 둘째 대시 뒤의 피격은 창(justDashWindowTicks 번의 판정)이 지난 뒤여야 한다
            const bool lateHit = lateHitTick >= 0 && lateHitTick >= justDashBot.lateTick + loomzero::kTuning.justDashWindowTicks;
            if (dodgeTick < 0 || dodgeCount != 1 || hurtBeforeLate || !lateWindowOpened || !lateHit) {
                std::fprintf(stderr,
                             "justdash 장면: 저스트 대시 성공(%d번, 한 번이어야 한다), 둘째 대시 전까지 체력 유지(%s), 둘째 대시의 창 열림(%s), "
                             "창이 지난 뒤 맞기(%s)가 나오지 않았다(첫 대시 %d, 성공 %d, 둘째 대시 %d, 맞음 %d)\n",
                             dodgeCount, hurtBeforeLate ? "아니오" : "예", lateWindowOpened ? "예" : "아니오", lateHit ? "예" : "아니오",
                             justDashBot.nearTick, dodgeTick, justDashBot.lateTick, lateHitTick);
                code = 1;
            }
            // 즉시 풀차지: JustDodge 이벤트는 히트스톱이 끝난 다음 스크립트 틱에 받는다
            const int expectedBank = dodgeTick >= 0 ? dodgeTick + loomzero::kTuning.justDashHitstopTicks + 1 : -1;
            if (bankTick < 0 || bankTick != expectedBank || !bankClean || !instantFired || !instantFlying) {
                std::fprintf(stderr,
                             "justdash 장면: 히트스톱 다음 틱(%d)에 충전 쥐기(%d), 그때 샷 없음(%s), 누른 틱(%d)에 차지샷 발사와 충전 비움(%s), "
                             "%d 틱 뒤 차지샷 비행(%s)이 나오지 않았다\n",
                             expectedBank, bankTick, bankClean ? "예" : "아니오", InstantShotTick(dodgeTick), instantFired ? "예" : "아니오",
                             kInstantShotAfter, instantFlying ? "예" : "아니오");
                code = 1;
            }
        }
        if (markScene) {
            // 효과 틱은 히트스톱 동안 멈추므로 다시 건 표식은 그 틱의 차지샷 히트스톱만큼 늦게, markTicks 틱 뒤에 꺼져야 한다
            const int expectedGone =
                remarkTick >= 0 ? remarkTick + loomzero::kTuning.chargedShotHitstopTicks + loomzero::kTuning.markTicks : -1;
            if (markTick < 0 || burstTick < 0 || !burstDamage || remarkTick < 0 || goneTick != expectedGone) {
                std::fprintf(stderr,
                             "mark 장면: %d 틱 안에 표식 걸기(%d), 격발(%d, Mark 피해 %s), 다시 걸기(%d), 정한 틱(%d)에 꺼지기(%d)가 나오지 않았다\n",
                             kMarkTickLimit, markTick, burstTick, burstDamage ? "있음" : "없음", remarkTick, expectedGone, goneTick);
                code = 1;
            }
        }
        if (zoomScene && (!zoomIntroSeen || !zoomIntroLanded || !zoomFocusReached || !zoomReturned)) {
            std::fprintf(stderr, "zoom 장면: 줌 아웃(%s) 뒤 원래 화면(%s), 당기기(%s), 되돌아오기(%s)가 나오지 않았다\n", zoomIntroSeen ? "예" : "아니오",
                         zoomIntroLanded ? "예" : "아니오", zoomFocusReached ? "예" : "아니오", zoomReturned ? "예" : "아니오");
            code = 1;
        }
        if (outdoorScene && (!outdoorRose || !outdoorWideReached || !outdoorReturned)) {
            std::fprintf(stderr, "outdoor 장면: 언덕에서 카메라 오르기(%s), 줄이기(%s), 되돌아오기(%s)가 나오지 않았다\n", outdoorRose ? "예" : "아니오",
                         outdoorWideReached ? "예" : "아니오", outdoorReturned ? "예" : "아니오");
            code = 1;
        }
        if (spikeScene && (spikeDeathTick < 0 || !spikeDeathOnSpike || spikeRespawnTick < 0 ||
                           world.PlayerState().hp != loomzero::kTuning.playerMaxHp)) {
            std::fprintf(stderr, "spike 장면: 가시에 닿아 쓰러지고(쓰러짐 %d, 방 안·체력 가득 %s) 다시 시작하지(%d) 못했다\n", spikeDeathTick,
                         spikeDeathOnSpike ? "예" : "아니오", spikeRespawnTick);
            code = 1;
        }
        if (bossScene) {
            if (bossPlayerDied) {
                std::fprintf(stderr, "boss 장면: 보스가 쓰러지기 전에 플레이어가 쓰러졌다\n");
                code = 1;
            }
            if (!bossSeen || !lockedWhileAlive || bossDefeatTick < 0 || world.DoorsLocked() ||
                !world.BossDefeated(world.CurrentRoomIndex())) {
                std::fprintf(stderr, "boss 장면: 보스가 나오고(%s) 살아 있는 동안 문이 잠기고(%s) 쓰러져 처치가 적혀 문이 열리지(%s) 못했다\n",
                             bossSeen ? "나옴" : "안 나옴", lockedWhileAlive ? "잠김" : "안 잠김", bossDefeatTick >= 0 ? "열림" : "안 열림");
                code = 1;
            }
            if (bossRamTick < 0) {
                std::fprintf(stderr, "boss 장면: 뿔 찌르기를 보지 못해 그 장면은 건너뛰었다\n");
            }
        }
        if (hurtScene && hurtCaptureTicks.empty()) {
            std::fprintf(stderr, "hurt 장면: %d 틱 안에 맞지 않았다\n", kHurtTickLimit);
            code = 1;
        }
        if (climbScene) {
            // 오르면서 카메라가 화면 높이 절반 이상 올라가고, 내려와서 다시 그만큼 내려가야 한다
            const int rise = startCameraY - minCameraY;
            const int fall = world.CameraY() - minCameraY;
            if (!sceneDone || world.CurrentRoom().name != kClimbRoom || rise * 2 < loomzero::kViewHeight ||
                fall * 2 < loomzero::kViewHeight) {
                std::fprintf(stderr, "climb 장면: %s 에서 오르고 내려오지 못했다(끝남 %s, 카메라 오름 %d, 내림 %d)\n",
                             std::string(kClimbRoom).c_str(), sceneDone ? "예" : "아니오", rise, fall);
                code = 1;
            }
        }
        if (pitScene) {
            const loomzero::Player& player = world.PlayerState();
            if (pitDeathTick < 0 || !pitDeathAtFullHp || pitRespawnTick < 0 || world.CurrentRoom().name != kPitRoom ||
                player.hp != loomzero::kTuning.playerMaxHp) {
                std::fprintf(stderr, "pit 장면: %s 구덩이에 떨어져 쓰러지고 방 입구에서 다시 시작하지 못했다(쓰러짐 %d, 다시 시작 %d)\n",
                             std::string(kPitRoom).c_str(), pitDeathTick, pitRespawnTick);
                code = 1;
            }
        }
        if (slashScene && (kills == 0 || !airSlashDone)) {
            std::fprintf(stderr, "slash 장면: %d 틱 안에 잡몹을 쓰러뜨리고(%d) 공중 베기를 끝내지(%s) 못했다\n", kSlashTickLimit, kills,
                         airSlashDone ? "끝냄" : "못 끝냄");
            code = 1;
        }
        if (!world.RuntimeErrors().empty()) {
            std::fprintf(stderr, "런타임 오류: %s\n", loom::FormatDiagnostic(world.RuntimeErrors().front()).c_str());
            code = 1;
        }
        if (!sheet.Export(outPath)) {
            std::fprintf(stderr, "PNG 저장 실패: %s\n", outPath);
            code = 1;
        } else {
            std::printf("저장: %s\n", outPath);
        }
    }
    UnloadRenderTexture(screen);
    art.Unload();
    framework::UnloadDebugFont();
    CloseWindow();
    return code;
}
