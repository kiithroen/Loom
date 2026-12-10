#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "CharacterAnim.h"
#include "Framework/WorldSpace.h"
#include "Room.h"

// LoomZero 시뮬레이션의 엔티티 값 구조체. 행동은 .loom 스크립트와 호스트 바인딩이 정하고, 여기에는 필드만 둔다
namespace loomzero {

// 적 탄의 종류. 값이 호스트 enum ShotKind 의 멤버 값이고 이름은 ShotKindName 이다. 종류는 그림만 가르고(ShotLook 안의 변형)
// 이동·지형·피격 판정은 같다
enum class ShotKind : uint8_t { Normal, Hard };
inline constexpr int kShotKindCount = 2;
const char* ShotKindName(ShotKind kind);

// 적 탄의 그림. 값이 호스트 enum ShotLook 의 멤버 값이다. 렌더러만 읽고 판정에는 쓰지 않는다.
// Plain 은 종류별 기본 탄(Normal 분홍 구슬, Hard 보라 가시 별), Volt 는 전기 탄(Normal 전기 구슬, Hard 낮은 전기 불꽃)이다
enum class ShotLook : uint8_t { Plain, Volt, Count };
inline constexpr std::array<std::string_view, static_cast<size_t>(ShotLook::Count)> kShotLookNames{"Plain", "Volt"};

// 속성 칩의 속성. 값이 호스트 enum Element 의 멤버 값이다. None 은 칩을 끼지 않은 상태이고, 해금 비트는 1 << 값이다(World::ChipUnlocked).
// 끼운 칩의 속성이 차지샷에 실린다(Shot::element)
enum class Element : uint8_t { None, Volt, Count };
inline constexpr std::array<std::string_view, static_cast<size_t>(Element::Count)> kElementNames{"None", "Volt"};

// 그리기용 버스터 충전 단계. 값이 호스트 enum ChargeLevel 의 멤버 값이고 스크립트가 SetCharge 로 정한다. 루프 효과음(World::CurrentLoop)과
// 충전 불꽃이 따르고, Full 로 바뀌는 틱에 ChargeReady 소리가 난다
enum class ChargeLevel : uint8_t { None, Charging, Full, Count };
inline constexpr std::array<std::string_view, static_cast<size_t>(ChargeLevel::Count)> kChargeLevelNames{"None", "Charging", "Full"};

// 타일과 부딪는 몸통. 위치는 사각형 가운데(월드 픽셀), 속도는 초당 픽셀이다(Docs/coordinates.md)
struct Body {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    int facing = 1;  // -1 왼쪽, 1 오른쪽
    bool grounded = false;
};

// 베기 동안의 좌우 이동. WaitAttack 이 시작할 때 플레이어 상태로 정한다
enum class SwingMove {
    Free,   // 공중에서 시작했다. 입력대로 좌우로 움직인다
    Stand,  // 땅에서(대시 없이) 또는 벽 미끄럼 중에 시작했다. 좌우로 움직이지 않는다
    Dash,   // 땅에서 대시 중에 시작했다(대시 베기). 남은 대시를 이어 달리고, 대시가 끝나면 서서 벤다
};

// 플레이어의 베기 한 번. 스크립트가 WaitAttack 으로 시작하고, 재생기가 그 태그를 스크립트 덮어쓰기로 돌리는 동안만 살아 있다(IsSwinging).
// 판정 상자는 시트의 공격 상자(kAttackBox)이고, 베기 태그 프레임 가운데 같은 이름 이벤트가 있는 프레임에서만 켜진다
struct Swing {
    std::string tag;                   // 베기 태그. 비어 있으면 베는 중이 아니다
    int damage = 0;                    // 맞은 잡몹이 잃는 체력
    SwingMove move = SwingMove::Free;  // 베는 동안의 좌우 이동
    std::vector<int> hitMobs;          // 이번 베기에 맞은 잡몹 인스턴스 번호. 한 베기는 같은 잡몹을 한 번만 맞힌다
    std::vector<int> hitGimmicks;      // 이번 베기에 닿은 Solid 기믹 인스턴스 번호. 한 베기는 같은 기믹에 Struck 을 한 번만 보낸다
};

// 발사 간격 안에 눌러 기억해 둔 플레이어 샷(World::Fire). 둘이 겹치면 차지샷이 이긴다
enum class QueuedShot : uint8_t { None, Normal, Charged };

// 플레이어. 스크립트 동사는 아래 틱 수와 플래그만 바꾸고, 좌우 속도는 물리 단계가 피격 밀림 → 대시 → 벽점프 밀림 → 서서 베기 → 입력 순으로 정한다
struct Player {
    int instance = -1;
    Body body;
    int moveX = 0;             // 이번 틱의 좌우 입력(-1, 0, 1)
    bool downHeld = false;     // 이번 틱에 아래를 누르고 있는지
    bool shotHeld = false;     // 이번 틱에 샷 키를 누르고 있는지(버스터 충전)
    int dashTicks = 0;         // 남은 대시 틱. 벽에 막히면 0 이 된다
    int kickTicks = 0;         // 벽점프 뒤 입력을 무시하고 밀려나는 남은 틱
    bool dashJump = false;     // 대시 중에 뛴 점프. 착지할 때까지 공중 좌우 속도가 dashSpeed 다
    bool airDash = false;      // 공중 대시 중. 대시 틱이 남은 동안 중력 없이 높이를 지킨다. 대시가 끝나거나 땅에 서면 꺼진다
    bool wallSliding = false;  // 켜져 있으면 낙하 속도를 wallSlideSpeed 로 자르고 벽 반대쪽을 본다
    int wallSlideTicks = 0;    // 벽에 붙어 미끄러져 내려간 틱(벽 불꽃 주기용). 미끄럼이 끊기면 0 이다
    int hp = 0;                // Reset·Respawn 이 playerMaxHp 로 채운다
    int hurtTicks = 0;         // 맞고 입력 대신 밀려나는 남은 틱
    int invulnTicks = 0;       // 다시 맞지 않는 남은 틱(깜박임)
    // 저스트 대시. dodgeTicks 는 남은 회피 창(맞지 않고, 적이 겹치면 성공), dodgeInvulnTicks 는 성공한 뒤 더 맞지 않는 남은 판정 수다.
    // 둘 다 적(잡몹·공격 상자·적 탄)에게만 듣고 가시·구덩이는 막지 않는다. 대시가 끝나거나 베기로 바뀌면 창이 닫힌다.
    // dodgeCooldownTicks 는 창이 다시 열리기까지 남은 틱이고 대시하는 동안은 justDashCooldownTicks 로 채워 두며 성공 무적 동안은 줄지 않는다
    int dodgeTicks = 0;
    int dodgeInvulnTicks = 0;
    int dodgeCooldownTicks = 0;
    int deadTicks = 0;         // 쓰러진 뒤 다시 시작하기까지 남은 틱. 0 보다 크면 쓰러져 있고 스크립트 인스턴스가 없다
    Swing swing;               // 지금 베기. 맞거나 쓰러지거나 문을 지나면 버린다
    ChargeLevel charge = ChargeLevel::None;  // 그리기용 버스터 충전 단계. 스크립트가 SetCharge 로 정한다
    // 발사 간격. fireCooldownTicks 는 다음 샷이 나갈 수 있기까지 남은 틱이다(샷이 나가면 shotFireInterval 로 채우고 효과 틱이 줄인다).
    // queuedShot 은 간격 안에 누른 샷 하나이고 간격이 끝나는 틱에 나간다(World::Fire·FireQueuedShot)
    int fireCooldownTicks = 0;
    QueuedShot queuedShot = QueuedShot::None;
    // 그리기용: 마지막으로 샷을 낸 월드 틱(-1 은 아직 없음). 그 틱부터 muzzleFlashTicks 틱 동안 머즐 플래시를, shootPoseTicks 틱 동안 사격 자세(PlayerShootPose)를 그린다
    int64_t muzzleTick = -1;
    bool muzzleCharged = false;  // 마지막으로 낸 샷이 차지샷인지(머즐 플래시 모양)
    Element muzzleElement = Element::None;  // 마지막으로 낸 샷의 속성(Shot::element, 차지 머즐 플래시의 모양·빛 색)
    // 지난 물리 단계 끝에 윗면에 서 있던 기믹의 테이블 인덱스(World::Gimmicks). 없으면 -1 이다. 서 있는 동안 그 기믹이 움직인 만큼 함께 옮겨진다
    int gimmick = -1;
    CharacterAnim anim;        // World 가 틱 끝마다 StepPlayerAnim 으로 상태 태그나 그 사격 변형(스크립트가 덮었으면 그 태그)을 틀고 한 틱 진행한다
};

// 잡몹 막기가 막는 쪽. 값이 호스트 enum GuardSide 의 멤버 값이다. All 은 어느 쪽에서 온 플레이어 샷이든 튕기고 베기는 막지 않는다.
// Front 는 잡몹이 보는 쪽(앞)에서 온 샷과 베기만 막는다(앞인지는 World::GuardBlocksShot·GuardBlocksSlash)
enum class GuardSide : uint8_t { All, Front, Count };
inline constexpr std::array<std::string_view, static_cast<size_t>(GuardSide::Count)> kGuardSideNames{"All", "Front"};

// 잡몹. 테이블(framework::ObjectTable)에 넣는 값이다
struct Mob {
    int instance = -1;
    Body body;
    float walkSpeed = 0.0f;  // 바라보는 쪽으로 걷는 속도(px/s). 스크립트가 Walk 로 정한다
    int spawnPoint = -1;     // 띄운 방 스폰 지점의 인덱스
    int hp = 1;              // 스크립트가 SetHp 로 정한다. 0 이하가 되면 쓰러진다
    int flashTicks = 0;      // 맞고 번쩍이는 남은 틱(그리기용)
    int maxHp = 1;           // SetHp 가 hp 와 함께 정한다(보스 체력 칸, 페이즈 조건, 금 그림)
    int contactDamage = 0;   // 플레이어와 겹치면 주는 피해. 스크립트가 SetContactDamage 로 정한다
    bool boss = false;       // 보스 스폰에서 띄웠는지. 보스는 화면 밖으로 나가도 지우지 않는다
    bool debug = false;      // 디버그로 띄웠는지(SpawnDebugMob). 스폰 지점이 없고 화면 밖으로 나가도 지우지 않지만 방 아래로 빠지면 지운다
    std::string_view script;  // 띄운 스크립트 이름(SpawnGlyphs 표나 부하 시험의 정적 문자열). 시트 이름이기도 하다
    bool guarded = false;    // 켜져 있으면 guardSide 쪽에서 온 플레이어 샷(Front 면 베기도)을 피해 없이 막는다. 스크립트가 SetGuard 로 정한다
    GuardSide guardSide = GuardSide::All;  // 막기가 막는 쪽. 스크립트가 SetGuardSide 로 정한다
    int guardFlashTicks = 0;  // 막기가 샷·베기를 막고 번쩍이는 남은 틱(그리기용, 시트의 guardflash 태그를 겹친다)
    // 브레이크 게이지. poiseMax 는 스크립트가 SetPoise 로 정하고(0 이면 브레이크가 없다) poise 는 지금 값이다. poise 가 0 이 되면
    // breakTicks 로 브레이크에 빠지고, 효과 틱이 줄여 0 이 되면 poise 를 다시 채운다(World::DamagePoise·UpdateEffects)
    int poiseMax = 0;
    int poise = 0;
    int breakTicks = 0;        // 브레이크의 남은 틱. 0 보다 큰 동안 접촉 피해(몸통·공격 상자)가 꺼지고 게이지가 깎이지 않는다
    bool contactHeld = false;  // 브레이크·확정 딜 타임이 끝난 틱부터 플레이어 피격 판정과 접촉 판정의 겹침이 풀릴 때까지 접촉 피해를 꺼 둔다
    // 확정 딜 타임(큰 패턴 뒤 숨 고르기). 스크립트 OpenPunishWindow 가 punishTicks·punishLength 를 정하고 효과 틱이 punishTicks 를 줄인다.
    // 0 보다 큰 동안 접촉 피해가 꺼지고, 0 이 된 틱부터는 브레이크처럼 contactHeld 로 겹침이 풀릴 때까지 꺼 둔다. punishLength 는 연 길이(그리기용)다
    int punishTicks = 0;
    int punishLength = 0;
    // 숨 고르기 김이 피어오르는 자리(SetSteamSpot, 그리기용). steamSpot 이 켜져 있으면 몸통 가운데에서 바라보는 쪽으로 steamForward,
    // 아래로 steamDown 옮긴 곳에서 steamWidth 폭으로 피어오르고, 꺼져 있으면 몸통 윗변에서 피어오른다(World::SteamSourceOf)
    bool steamSpot = false;
    float steamForward = 0.0f;
    float steamDown = 0.0f;
    float steamWidth = 0.0f;
    // 막기 밀림. 앞쪽 막기가 플레이어 샷을 튕기면 pushTicks 물리 틱 동안 걷기 속도 대신 pushVx(샷이 날아가던 쪽)로 밀린다(World::MoveShots).
    // 벽에 막히면 그 자리에 서고, 땅에 선 채 미는 쪽 앞이 낭떠러지면 더 밀리지 않는다
    int pushTicks = 0;
    float pushVx = 0.0f;
    bool stress = false;     // 부하 시험으로 띄운 Walker. 스폰 지점이 없다(spawnPoint = -1)
    // 장갑. 켜져 있으면 시트 피격 상자가 켜진 프레임에만 맞고(World::MobHurtRegion), 그 밖에 몸통에 닿은 플레이어 샷은 피해 없이 튕기며
    // 베기는 피해가 없다. 스크립트가 SetArmor 로 정한다
    bool armored = false;
    // 비행. 켜져 있으면 중력을 받지 않고 바닥에 붙여 옮기지 않는다(World::MoveFlyingMob). 스크립트가 SetFlying 으로 정한다
    bool flying = false;
    // WaitFlyTo 가 건 곧은 비행. active 동안 물리 단계가 (x, y) 쪽으로 speed(px/s)로 옮기고, 남은 거리가 한 틱 이동 이하인 틱에 그 자리에 놓거나
    // 지형에 막힌 틱에 속도를 0 으로 끄고 끝낸다. 비행 중이 아니면 쓰지 않는다
    struct FlyMove {
        bool active = false;
        float x = 0.0f;
        float y = 0.0f;
        float speed = 0.0f;
    } fly;
    ShotLook shotLook = ShotLook::Plain;  // 이 잡몹이 쏘는 적 탄의 그림. 스크립트가 SetShotLook 으로 정한다
    // 쓰러지면 해금하고 끼우는 속성 칩(World::KillMob). None 이면 보상이 없고 디버그로 띄운 잡몹은 주지 않는다. 스크립트가 SetRewardChip 으로 정한다
    Element rewardChip = Element::None;
    CharacterAnim anim;      // 띄운 스크립트 이름의 시트로 묶고, World 가 틱 끝마다 MobAnimTag(스크립트가 덮었으면 그 태그)를 튼다
};

// 기믹의 그리기 상태. 스크립트가 SetLook 으로 정하고 렌더러만 읽는다(판정에 쓰지 않는다). Shake 는 좌우로 떤다
enum class GimmickLook : uint8_t { Still, Shake, Count };
inline constexpr std::array<std::string_view, static_cast<size_t>(GimmickLook::Count)> kGimmickLookNames{"Still", "Shake"};

// 방에 놓인 기믹(움직이는 발판·무너지는 발판·부서지는 벽) 하나. 테이블(framework::ObjectTable)에 넣는 값이다. 종류마다 구조체를 따로 두지 않고
// 움직임·모양·그리기 상태는 스크립트가 호스트 동사(WaitMoveTo·SetVelocity·SetShape·SetVisible·SetLook·WarpHome·Explode)로 정한다. 방에 들어오면
// 방의 기믹을 모두 띄우고 나가면 모두 지우며, 화면 밖에서도 살아 있다. 위치는 사각형 가운데(월드 픽셀), 속도는 초당 픽셀이다. 타일과 부딪지 않는다.
// Solid 인 기믹은 움직이지 않고 사각형 칸을 고체로 덮어쓴다(World::Grid)
struct Gimmick {
    int instance = -1;
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    GimmickShape shape = GimmickShape::None;
    float homeX = 0.0f;    // 처음 자리 가운데(Room::gimmicks 의 처음 자리 사각형)
    float homeY = 0.0f;
    float targetX = 0.0f;  // 경로 끝 가운데. 경로 끝을 적지 않았으면 처음 자리다
    float targetY = 0.0f;
    int spot = -1;             // 지금 방 gimmicks 목록의 인덱스
    std::string_view script;   // 띄운 스크립트 이름(GimmickKinds 표의 정적 문자열)
    // WaitMoveTo 가 건 곧은 이동. active 동안 물리 단계가 (x, y) 쪽으로 speed 로 옮기고, 남은 거리가 한 틱 이동 이하인 틱에 그 자리에 놓고
    // 속도를 0 으로 끈다. 꺼져 있으면 (vx, vy) 로 옮긴다
    struct Move {
        bool active = false;
        float x = 0.0f;
        float y = 0.0f;
        float speed = 0.0f;
    } move;
    float dx = 0.0f;  // 이번 틱 물리 단계에서 옮겨진 거리(월드 픽셀). 윗면에 선 몸통을 같은 만큼 옮긴다
    float dy = 0.0f;
    GimmickArt art = GimmickArt::Platform;  // 종류 표(GimmickKinds)의 그림
    bool visible = true;                    // 거짓이면 그리지 않는다. 판정은 shape 만 본다
    GimmickLook look = GimmickLook::Still;
    int lookTicks = 0;                      // look 을 바꾼 뒤 지난 물리 단계 수. 흔들림 오프셋을 틱 수로 고르는 데 쓴다
};

// 플레이어 샷. 스크립트 없이 호스트가 옮기고 맞힌다. 판정은 원이다
struct Shot {
    float x = 0.0f;  // 가운데(월드 픽셀)
    float y = 0.0f;
    float radius = 0.0f;
    float vx = 0.0f;  // 초당 픽셀
    float vy = 0.0f;  // 튕겨 나간 샷만 0 이 아니다
    int damage = 0;
    bool charged = false;
    Element element = Element::None;  // 실린 속성. 차지샷은 나가는 틱에 끼운 칩이고 일반 샷은 늘 None 이다. 피해·판정에는 쓰지 않는다
    bool deflected = false;  // 막는 잡몹에 튕겨 나간 샷. 더는 잡몹을 맞히지 않는다
    float startX = 0.0f;     // 낸 자리의 가운데 x(그리기용). 꼬리를 낸 자리 뒤로 늘이지 않는다
    float reach = 0.0f;      // 갓 낸 샷이 이번 틱 이동 전에 지나며 잴 몸통 끝 ~ 버스터 끝 틈(px). 잰 뒤에는 0 이다(World::CrossBusterGap)
};

// 잡몹이 쏜 탄. 스크립트 없이 호스트가 곧게 옮기고 플레이어를 맞힌다. 판정은 원이다
struct EnemyShot {
    float x = 0.0f;  // 가운데(월드 픽셀)
    float y = 0.0f;
    float radius = 0.0f;
    float vx = 0.0f;  // 초당 픽셀
    float vy = 0.0f;
    int damage = 0;
    ShotKind kind = ShotKind::Normal;
    ShotLook look = ShotLook::Plain;  // 쏜 잡몹의 Mob::shotLook
};

// 몸통과 따로 재는 판정 사각형(베기·공격 상자, 피격 판정). 위치는 사각형 가운데(월드 픽셀)다
struct HitBox {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
};

// Body·HitBox·Gimmick·Shot·EnemyShot 은 프레임워크의 가운데 기준 사각형이다. 타일 판정은 모서리로 한다
using framework::BoxesOverlap;
using framework::Bottom;
using framework::Left;
using framework::Right;
using framework::Top;

}  // namespace loomzero
