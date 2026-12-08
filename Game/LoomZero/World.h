#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "CharacterAnim.h"
#include "Framework/ObjectTable.h"
#include "Framework/ScreenFx.h"
#include "Framework/SpriteAnim.h"
#include "Framework/WorldSpace.h"
#include "Loom/RuntimeTools.h"
#include "Loom/ScriptRuntime.h"
#include "Loom/StdLib.h"
#include "Room.h"
#include "Sound.h"

namespace loomzero {

// 캔버스는 위 kHudHeight 줄의 HUD 와 그 아래 카메라가 방을 비추는 kVirtualWidth x kViewHeight 영역이다
inline constexpr int kHudHeight = 20;
inline constexpr int kVirtualWidth = kViewTilesX * kTileSize;
inline constexpr int kViewHeight = kViewTilesY * kTileSize;
inline constexpr int kVirtualHeight = kHudHeight + kViewHeight;

// 스크립트가 HasAbility 로 묻는 어빌리티. 연습 설정이 켜고 끄며, 진행(보상) 체계가 생기기 전까지 모두 켜져 있다
enum class Ability { Buster, ChargeShot, Dash, WallJump, Saber, SaberCombo, AirSlash, ChargeSaber };
inline constexpr int kAbilityCount = 8;
// 호스트 enum Ability 의 멤버 이름이자 패널 표시 이름
const char* AbilityName(Ability ability);

// 연습용 표적(Dummy 스크립트)이 쏘는 방식
enum class DummyFire { None, Straight, Aimed, Spread };
inline constexpr int kDummyFireCount = 4;
const char* DummyFireName(DummyFire fire);

// 적 탄의 종류. 값이 호스트 enum ShotKind 의 멤버 값이고 이름은 ShotKindName 이다. Hard 는 베기 상자에 지워지지 않는다(World::CutShots)
enum class ShotKind : uint8_t { Normal, Hard };
inline constexpr int kShotKindCount = 2;
const char* ShotKindName(ShotKind kind);

// 연습 설정. World 가 들고 Reset·Respawn·스크립트 다시 읽기에도 그대로 둔다. Dummy 스크립트는 호스트 getter 로 이 값을 읽는다.
// 기본값은 여기 한 곳에서 정한다
struct PracticeSettings {
    // 켜면 잡몹·공격 상자·적 탄·가시가 플레이어에게 피해를 주지 않는다. 구덩이 낙사는 그대로 쓰러뜨린다
    bool godMode = false;
    // 켜면 잡몹 피격은 번쩍임과 피해 기록만 남기고 체력을 깎지 않는다
    bool mobsInvincible = false;
    // 차별점 저스트 대시. 켜면 대시를 시작한 직후 짧은 창 동안 적에게 맞지 않고, 그 창에 적 탄·잡몹이 겹치면 성공한다(World::CheckPlayerHits).
    // 끄면 대시는 보통대로 맞는다
    bool justDash = true;
    // 차별점 즉시 풀차지. 켜면 저스트 대시에 성공할 때 플레이어 스크립트에 JustDodge 이벤트를 보내 버스터를 다 모은 상태로 만든다. 끄면 보내지 않는다
    bool instantCharge = true;
    // 차별점 표식 격발. 켜면 차지샷이 맞힌 잡몹에 표식을 걸고, 표식이 남은 잡몹을 세이버가 맞히면 터져 추가 피해를 준다. 끄면 표식을 걸지 않는다
    bool markBurst = true;
    int dummyHp = 20;
    int dummyContactDamage = 0;
    DummyFire dummyFire = DummyFire::None;
    int dummyFireIntervalTicks = 60;
    float dummyShotSpeed = 90.0f;  // px/s
    int dummyShotDamage = 1;
    ShotKind dummyShotKind = ShotKind::Normal;
    int dummySpreadCount = 3;
    float dummySpreadDeg = 20.0f;
};

// 잡몹 피해의 출처(피해 기록). Mark 는 세이버에 터진 표식의 추가 피해다
enum class DamageSource { Shot, ChargedShot, Saber, Mark, Debug };

// 잡몹 피해 기록 한 건. mobInstance 는 맞은 잡몹의 인스턴스 번호다
struct DamageRecord {
    int64_t tick = 0;
    int damage = 0;
    DamageSource source = DamageSource::Shot;
    int mobInstance = -1;
};
// 피해 기록이 남는 틱 수. DPS 계기판(10초 창)을 채우고도 남는 길이다
inline constexpr int64_t kDamageLogTicks = 15 * framework::kTickRate;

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
};

// 플레이어. 스크립트 동사는 아래 틱 수와 플래그만 바꾸고, 좌우 속도는 물리 단계가 피격 밀림 → 대시 → 벽점프 밀림 → 서서 베기 → 입력 순으로 정한다
struct Player {
    int instance = -1;
    Body body;
    int moveX = 0;             // 이번 틱의 좌우 입력(-1, 0, 1)
    bool downHeld = false;     // 이번 틱에 아래를 누르고 있는지
    bool attackHeld = false;   // 이번 틱에 베기 키를 누르고 있는지(세이버 충전)
    bool shotHeld = false;     // 이번 틱에 샷 키를 누르고 있는지(버스터 충전)
    int dashTicks = 0;         // 남은 대시 틱. 벽에 막히면 0 이 된다
    int kickTicks = 0;         // 벽점프 뒤 입력을 무시하고 밀려나는 남은 틱
    bool dashJump = false;     // 대시 중에 뛴 점프. 착지할 때까지 공중 좌우 속도가 dashSpeed 다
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
    int charge = 0;            // 그리기용 버스터 충전 단계(0 없음, 1 모으는 중, 2 다 모음). 스크립트가 SetCharge 로 정한다
    int saberCharge = 0;       // 그리기용 세이버 충전 단계(charge 와 같은 뜻). 스크립트가 SetSaberCharge 로 정한다
    int64_t muzzleTick = -1;   // 그리기용 머즐 플래시: 마지막으로 샷을 낸 월드 틱(-1 은 아직 없음). 그 틱부터 muzzleFlashTicks 틱 동안 그린다
    bool muzzleCharged = false;  // 마지막으로 낸 샷이 차지샷인지(머즐 플래시 모양)
    CharacterAnim anim;        // World 가 틱 끝마다 PlayerAnimTag(스크립트가 덮었으면 그 태그)를 틀고 한 틱 진행한다
};

// 잡몹. 테이블(framework::ObjectTable)에 넣는 값이다
struct Mob {
    int instance = -1;
    Body body;
    float walkSpeed = 0.0f;  // 바라보는 쪽으로 걷는 속도(px/s). 스크립트가 Walk 로 정한다
    int spawnPoint = -1;     // 띄운 방 스폰 지점의 인덱스
    int hp = 1;              // 스크립트가 SetHp 로 정한다. 0 이하가 되면 쓰러진다
    int flashTicks = 0;      // 맞고 번쩍이는 남은 틱(그리기용)
    int markTicks = 0;       // 차지샷이 건 표식의 남은 틱. 0 이면 표식이 없다. 효과 틱이 줄이고 세이버에 맞으면 터져 0 이 된다
    int maxHp = 1;           // SetHp 가 hp 와 함께 정한다(보스 체력 칸, 페이즈 조건, 금 그림)
    int contactDamage = 0;   // 플레이어와 겹치면 주는 피해. 스크립트가 SetContactDamage 로 정한다
    bool boss = false;       // 보스 스폰에서 띄웠는지. 보스는 화면 밖으로 나가도 지우지 않는다
    bool debug = false;      // 디버그로 띄웠는지(SpawnDebugMob). 스폰 지점이 없고 화면 밖으로 나가도 지우지 않지만 방 아래로 빠지면 지운다
    std::string_view script;  // 띄운 스크립트 이름(SpawnGlyphs 표나 부하 시험의 정적 문자열). 시트 이름이기도 하다
    bool guarded = false;    // 켜져 있으면 맞은 플레이어 샷을 피해 없이 튕겨 낸다. 베기에는 듣지 않는다. 스크립트가 SetGuard 로 정한다
    bool stress = false;     // 부하 시험으로 띄운 Walker. 스폰 지점이 없다(spawnPoint = -1)
    CharacterAnim anim;      // 띄운 스크립트 이름의 시트로 묶고, World 가 틱 끝마다 MobAnimTag(스크립트가 덮었으면 그 태그)를 튼다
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
    bool deflected = false;  // 막는 잡몹에 튕겨 나간 샷. 더는 잡몹을 맞히지 않는다
    float startX = 0.0f;     // 낸 자리의 가운데 x(그리기용). 꼬리를 낸 자리 뒤로 늘이지 않는다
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
    bool clanged = false;  // Hard 탄이 베기 상자에 닿아 튕김 불꽃을 냈다. 불꽃과 소리는 탄마다 한 번만 낸다
};

// 몸통과 따로 재는 판정 사각형(베기·공격 상자, 피격 판정). 위치는 사각형 가운데(월드 픽셀)다
struct HitBox {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
};

// 잡몹이 쓰러진 자리의 폭발. 그리기 전용이다
struct Explosion {
    float x = 0.0f;  // 가운데(월드 픽셀)
    float y = 0.0f;
    int ticks = 0;   // 남은 틱
};

// 플레이어 움직임이 일으키는 먼지의 종류. 땅 대시, 착지, 벽 미끄럼(벽에 긁히는 불꽃), 벽차기
enum class DustKind : uint8_t { Dash, Land, WallSlide, WallKick };

// 플레이어 움직임이 일으키는 먼지. 그리기 전용이고 맞힌 자리 불꽃과 같은 수명 규칙을 따른다(dustTicks 틱)
struct Dust {
    float x = 0.0f;  // 기준점(월드 픽셀). 대시 먼지는 발 뒤 끝, 착지 먼지는 발밑 가운데, 벽 먼지·불꽃은 몸통이 벽에 닿은 발이다
    float y = 0.0f;
    DustKind kind = DustKind::Land;
    int facing = 1;  // 그때 플레이어가 보는 쪽. 대시 먼지는 그 뒤로, 벽 먼지·불꽃은 벽 반대쪽으로 그린다
    int ticks = 0;   // 남은 틱
};

// 맞힌 자리 불꽃의 종류. 세이버 명중, 일반 샷 명중, 차지샷 명중, 막는 잡몹에 튕긴 샷, 베어 지운 적 탄, 세이버에 터진 표식
enum class HitSparkKind : uint8_t { Saber, Shot, ChargedShot, Deflect, Cut, MarkBurst };

// 맞힌 자리에 잠깐 남는 불꽃. 그리기 전용이고 폭발과 같은 수명 규칙을 따른다(효과 틱이 줄이고, 히트스톱 중에는 멈춘다)
struct HitSpark {
    float x = 0.0f;  // 가운데(월드 픽셀). 맞은 잡몹 피격 판정 안의 닿은 자리다
    float y = 0.0f;
    HitSparkKind kind = HitSparkKind::Shot;
    int facing = 1;  // 그림을 뒤집는 쪽. 세이버는 플레이어가 보는 쪽, 샷은 날아가던 쪽이다
    int ticks = 0;   // 남은 틱
};

// 저스트 대시에 성공한 자리에 남는 플레이어 잔상. 그리기 전용이고 맞힌 자리 불꽃과 같은 수명 규칙을 따른다(dodgeGhostTicks 틱).
// 성공한 틱의 몸통과 플레이어 시트 프레임을 그대로 지닌다
struct DodgeGhost {
    Body body;
    int frame = -1;  // 플레이어 시트의 프레임 번호. 시트가 없었으면 -1 이다
    int ticks = 0;   // 남은 틱. 0 이면 없다
};

// Body·HitBox·Shot·EnemyShot 은 프레임워크의 가운데 기준 사각형이다. 타일 판정은 모서리로 한다
using framework::BoxesOverlap;
using framework::Bottom;
using framework::Left;
using framework::Right;
using framework::Top;

// 실행 파일이 가져가지 않은 효과음은 이 개수까지만 쌓고 나머지는 버린다(헤드리스 실행이 끝없이 쌓지 않게)
inline constexpr size_t kMaxPendingSfx = 256;

// 한 틱의 입력. ...Pressed 는 누른 틱에만 참이다
struct Input {
    int moveX = 0;
    bool jumpPressed = false;
    bool jumpHeld = false;
    bool downHeld = false;
    bool dashPressed = false;
    bool shotPressed = false;
    bool shotHeld = false;
    bool attackPressed = false;
    bool attackHeld = false;
};

// 방 텍스트 하나(테스트 고정 데이터). name 은 문 연결에 쓰는 방 이름이다
struct RoomSource {
    std::string name;
    std::string text;
};

// 연출 카메라의 배율 범위. 1 보다 크면 확대, 작으면 축소다
inline constexpr float kMinCameraZoom = 0.25f;
inline constexpr float kMaxCameraZoom = 4.0f;

// 틱 단위 연출 보간. Start 하면 지금 값에서 target 까지 durationTicks 틱 동안 smoothstep 으로 옮기고(0 이하면 바로 바꾼다),
// 끝나면 Value 는 정확히 target 이다
struct CameraTween {
    float from = 0.0f;
    float to = 0.0f;
    int ticks = 0;
    int elapsed = 0;

    float Value() const;
    bool Done() const { return elapsed >= ticks; }
    void Start(float target, int durationTicks);
    void Step() { elapsed = elapsed < ticks ? elapsed + 1 : elapsed; }
};

// 그리기 카메라. 월드 (x, y) 가 HUD 아래 방 영역의 왼쪽 위에 오고, 그 영역에 가로 Width(), 세로 Height() 월드 픽셀이 보인다.
// 연출 줌·초점이 꺼져 있으면 로직 카메라(World::CameraX·CameraY)와 같고 zoom 은 1 이다
struct RenderCamera {
    float x = 0.0f;
    float y = 0.0f;
    float zoom = 1.0f;

    float Width() const { return static_cast<float>(kVirtualWidth) / zoom; }
    float Height() const { return static_cast<float>(kViewHeight) / zoom; }
    // 방 영역 왼쪽 위에서 잰 캔버스 좌표(배율이 곱해진 픽셀)의 월드 좌표
    float WorldX(float areaX) const { return x + areaX / zoom; }
    float WorldY(float areaY) const { return y + areaY / zoom; }
};

// 문 전환 단계. Opening 옛 방 문이 열린다 → Scrolling 카메라가 새 방으로 한 화면 흐르고 플레이어가 문을 지난다 → Closing 새 방 문이 닫힌다.
// 전환 중에는 스크립트와 몸통 물리가 멈춘다
enum class TransitionPhase { None, Opening, Scrolling, Closing };

struct Transition {
    TransitionPhase phase = TransitionPhase::None;
    int tick = 0;              // 이 단계에서 지난 틱
    int side = 0;              // 나가는 문 쪽(옛 방 기준). 1 이면 옛 방 오른쪽 문으로 나가 새 방 왼쪽 문으로 들어온다
    int fromRoom = -1;
    int toRoom = -1;
    float prevOffsetX = 0.0f;  // Scrolling 부터: 새 방 좌표에서 옛 방 왼쪽 끝의 x
    float prevOffsetY = 0.0f;  // Scrolling 부터: 새 방 좌표에서 옛 방 위 끝의 y. 두 문 아래끝이 같은 높이에 오게 붙인다
    float startX = 0.0f;       // Scrolling 중 플레이어 몸통 가운데 x 의 처음과 끝(새 방 좌표)
    float endX = 0.0f;
    // Scrolling 중 카메라의 처음(옛 방 화면)과 끝(새 방 화면)(새 방 좌표). 틱마다 두 축을 같은 비율로 옮기고 정수 픽셀로 반올림한다
    float startCameraX = 0.0f;
    float endCameraX = 0.0f;
    float startCameraY = 0.0f;
    float endCameraY = 0.0f;
};

// LoomZero 의 헤드리스 시뮬레이션. 셔터 문으로 이어진 방 묶음, 타일 충돌(고체·원웨이·경사), 플레이어·잡몹 몸통 물리, 샷·베기 판정, 카메라,
// 화면 밖 잡몹 정리와 문 전환을 맡고, 행동(점프·대시·벽점프·샷·베기의 시작과 끝, 순찰·방향 전환)은 .loom 스크립트가 호스트 동사로 정한다
class World {
public:
    World();
    World(const World&) = delete;
    World& operator=(const World&) = delete;

    // dir 의 스크립트를 read 로 읽어 컴파일해 바꾸고 방을 처음 상태로 되돌린다. 실패하면 돌던 모듈·상태를 그대로 둔다
    bool LoadScripts(const std::filesystem::path& dir, std::string& error, loom::FolderReader read = loom::ReadFolderFiles);
    bool LoadSource(std::string_view source, std::string& error);
    // 핫 리로드. 플레이어 몸통은 두고 스크립트 인스턴스를 새 모듈로 다시 띄운다. 잡몹은 스폰 지점에서 새로 띄운다
    bool ReloadScripts(const std::filesystem::path& dir, std::string& error,
                       loom::FolderReader read = loom::ReadFolderFiles);
    // 방 묶음을 바꾸고 시작 방에서 처음 상태로 되돌린다. 연결 검사(LinkRooms)에 실패하면 돌던 묶음을 그대로 두고,
    // 지금 묶음과 같으면 아무것도 하지 않는다(핫 리로드가 방을 다시 읽어도 진행을 두게)
    bool SetRooms(std::vector<Room> rooms, std::string& error);
    // 방 텍스트들을 ParseRoom 으로 읽어 SetRooms 한다. 읽기에 실패하면 돌던 묶음을 그대로 둔다
    bool LoadRooms(const std::vector<RoomSource>& sources, std::string& error);
    // LDtk 프로젝트 JSON 하나의 레벨들을 방으로 읽어(AppendLdtkRooms) SetRooms 한다. source 는 오류 앞에 붙는 파일 이름이다
    bool LoadLdtkRooms(std::string_view source, std::string_view json, std::string& error);
    // dir 의 *.ldtk 를 read 로 파일 이름 순서대로 읽고, 파일마다 레벨 순서대로 방을 이어 SetRooms 한다
    bool LoadRoomDirectory(const std::filesystem::path& dir, std::string& error,
                           loom::FolderReader read = loom::ReadFolderFiles);
    // 방 하나짜리 묶음
    bool LoadRoomText(std::string_view name, std::string_view text, std::string& error);
    // dir 의 캐릭터 시트를 read 로 읽어(LoadCharacterSheets) 바꾸고 플레이어·잡몹의 재생기를 새 시트로 다시 묶는다(같은 이름 태그를 처음부터).
    // 실패하면 돌던 시트를 그대로 둔다. 시트를 읽지 않으면 재생기가 비어 있고 스크립트의 WaitAnim 은 기다리지 않고 바로 끝난다
    bool LoadSprites(const std::filesystem::path& dir, std::string& error, loom::FolderReader read = loom::ReadFolderFiles);

    // 시작 방으로 돌아가 플레이어를 시작점에 두고, 잡몹을 모두 지운 뒤 플레이어 스크립트를 다시 띄운다.
    // 스크립트 난수(RandomInt 등)를 SetSeed 로 정한 시드로 되돌린다. 쓰러진 뒤 다시 시작(Respawn)은 시드를 건드리지 않는다
    void Reset();
    // 다음 Reset 부터 쓸 스크립트 난수 시드. 같은 시드와 같은 입력이면 같은 판이 된다. 실행 파일은 판마다 새 시드를 넣고, 테스트·캡처는 기본값으로 고정한다
    void SetSeed(uint64_t seed) { seed_ = seed; }
    uint64_t Seed() const { return seed_; }
    // 한 틱: 입력 이벤트 → 스크립트 → 효과 틱 → 몸통 물리 → 문 → 카메라 → 구덩이 낙사·가시 → 샷 → 베기 → 피격 →
    // 화면 밖·방 아래 잡몹 정리와 스폰. 문 전환 중에는 전환만, 히트스톱 중에는 남은 히트스톱 틱만 진행한다. 쓰러져 있는 동안은
    // 플레이어 입력·물리·문·피격을 건너뛰고, respawnTicks 가 지나면 Respawn 한다
    void Step(const Input& input);
    // 테스트·디버그용. 플레이어 몸통 가운데를 (x, y)로 옮기고 멈춘다. 카메라와 스폰은 다음 Step 에서 따라온다
    void TeleportPlayer(float x, float y);
    // 테스트·디버그용. roomIndex 방의 (x, y)(몸통의 가운데)를 다시 시작 자리로 삼고 그 자리에서 다시 시작한다
    void WarpTo(int roomIndex, float x, float y);
    // 테스트·디버그용. index 칸 잡몹이 베기에 맞은 것처럼 체력을 깎는다(번쩍임, 쓰러짐 포함)
    void DamageMob(size_t index, int damage);
    // 연습 방 디버그. script(SpawnGlyphs 표의 스크립트)의 잡몹을 몸통 가운데 x, 발 높이 feetY 에 띄운다. 플레이어 쪽을 보고,
    // 스폰 지점에 묶이지 않으며(debug 표시), 화면 밖으로 나가도 지우지 않는다. 표의 보스 스크립트면 boss 로 띄워 HUD 체력 칸이 나오지만
    // 방에 보스 스폰이 없으므로 문은 잠기지 않고 쓰러져도 보스 처치 기록은 남기지 않는다. 표에 없거나 모듈에 없는 스크립트면 false 다
    bool SpawnDebugMob(std::string_view script, float x, float feetY);
    // 잡몹을 폭발 없이 모두 지운다. 스폰 지점은 범위를 벗어났다 들어와야 다시 띄운다
    void DespawnAllMobs();
    // 잡몹을 모두 쓰러진 것처럼 지운다(폭발, 보스 스폰의 처치 기록). 피해 기록에는 남기지 않는다
    void KillAllMobs();
    // index 칸 잡몹 하나를 쓰러진 것처럼 지운다(폭발, 보스 스폰의 처치 기록). 연습 설정의 무적과 상관없고 피해 기록에는 남기지 않는다.
    // 살아 있지 않은 칸이면 아무것도 하지 않는다
    void KillMobAt(size_t index);
    // 마지막 다시 시작 자리에서 지금 튜닝(체력·몸 크기)으로 플레이어를 다시 시작한다. 잡몹·샷은 지우고 범위 안 스폰 지점에서 새로 띄운다
    void RespawnPlayer() { Respawn(); }
    // index 칸 잡몹의 체력을 hp(1 이상으로 자른다)로 정한다. 최대 체력은 hp 보다 작으면 hp 로 올린다
    void SetMobHp(size_t index, int hp);
    // 살아 있는 플레이어의 체력을 1..playerMaxHp 로 잘라 정한다. 쓰러져 있으면 아무것도 하지 않는다
    void SetPlayerHp(int hp);
    // 지금 방의 지금 플레이어 자리(몸통 가운데 x, 발 높이, 바라보는 쪽)를 다시 시작 자리로 삼는다. 문 전환 중에는 아무것도 하지 않는다
    void SetRespawnHere();
    // 방 이름의 인덱스. 없으면 -1
    int FindRoomIndex(std::string_view name) const;
    // roomIndex 방으로 플레이어를 옮기고 그 자리를 다시 시작 자리로 삼는다(WarpTo). 자리는 Entry 점, 없으면 플레이어 시작점, 없으면 왼쪽 문 안쪽,
    // 없으면 오른쪽 문 안쪽, 없으면 방 아래 가운데 줄 바닥이다. 범위 밖 인덱스면 아무것도 하지 않는다
    void WarpToRoom(int roomIndex);
    // 어빌리티. 기본은 모두 켜져 있고 Reset·다시 시작·스크립트 다시 읽기에도 그대로다
    bool HasAbility(Ability ability) const { return (abilities_ & (1u << static_cast<uint32_t>(ability))) != 0; }
    void SetAbility(Ability ability, bool on);
    // 연습 설정. 디버그 패널이 MutablePractice 로 쓴다
    const PracticeSettings& Practice() const { return practice_; }
    PracticeSettings& MutablePractice() { return practice_; }
    // 최근 kDamageLogTicks 틱의 잡몹 피해 기록(오래된 것이 앞). Reset 이 지운다(다시 시작·문 전환은 지우지 않는다)
    const std::vector<DamageRecord>& DamageLog() const { return damageLog_; }
    void ClearDamageLog() { damageLog_.clear(); }
    // 부하 시험용. 지금 화면에서 설 수 있는 빈칸(아래가 고체·원웨이)을 왼쪽 위부터 돌아가며 Walker 를 count 마리 띄운다.
    // 스폰 지점에 묶이지 않고 상한도 보지 않는다. 띄운 수를 돌려준다(설 칸이 없거나 스크립트가 없으면 0)
    int SpawnStressMobs(int count);

    const Room& CurrentRoom() const { return rooms_[static_cast<size_t>(current_)]; }
    int CurrentRoomIndex() const { return current_; }
    const std::vector<Room>& Rooms() const { return rooms_; }
    const Transition& CurrentTransition() const { return transition_; }
    // 지금 방에 쓰러뜨리지 않은 보스 스폰이 있으면 문이 잠긴다(전환이 시작되지 않는다)
    bool DoorsLocked() const;
    bool BossDefeated(int roomIndex) const { return bossDefeated_[static_cast<size_t>(roomIndex)] != 0; }
    // 지금 방에 살아 있는 보스. 없으면 nullptr
    const Mob* FindBoss() const;
    // 그릴 때 쓰는 문 열림 정도(0 닫힘 ~ 1 열림). 지금 전환이 지나는 문만 열린다
    float DoorOpenAmount(int roomIndex, int side) const;
    const Player& PlayerState() const { return player_; }
    // 잡몹을 띄운 스크립트 이름(시트 이름). Mob::script 다. 부하 시험 잡몹은 Walker 다
    std::string_view MobScript(const Mob& mob) const;
    // 잡몹 그림을 좌우로 뒤집어 그리는지(시트는 오른쪽을 보고 그려져 있다). 포대는 늘 플레이어 쪽을 보고, 나머지는 바라보는 쪽을 본다
    bool MobDrawnFlipped(const Mob& mob) const;
    // 플레이어가 베는 중인지. 베기 태그를 스크립트 덮어쓰기(Once)로 돌리고 있고 아직 끝나지 않았다
    bool IsSwinging() const;
    // 지금 방에서 몸통 아래 가운데를 그릴 월드 정수 y. 그림의 x 는 SnapToPixel(body.x + offsetX) 다. 경사에 선 몸통은 발을 그 x 까지
    // 빗면을 따라 옮긴 뒤 반올림해(framework::SnapFootY) 경사를 오르내릴 때 발이 1픽셀씩 떴다 앉지 않는다
    int DrawnFootY(const Body& body, float offsetX = 0.0f) const;
    // 플레이어 피격 판정. 적 탄·잡몹 몸통·잡몹 공격 상자는 이 사각형에 겹쳐야 맞힌다(가시·구덩이는 지형 몸통으로 잰다).
    // 플레이어 시트의 피격 상자(kHurtBox)가 지금 프레임에서 켜져 있으면 그 상자(피벗을 몸통 아래 가운데에 두고 그림과 같이 뒤집는다)다.
    // 아니면 몸통 가운데 x 에 두고 아래끝을 발에서 playerHurtFootGap 위에 둔 튜닝 크기 상자이되 몸통을 넘지 않는다
    HitBox PlayerHurtBox() const;
    // 잡몹 피격 판정. 플레이어 샷과 베기 상자는 이 사각형에 겹쳐야 맞힌다(잡몹이 주는 접촉 피해는 몸통과 공격 상자로 잰다).
    // 잡몹 시트의 피격 상자(kHurtBox)가 지금 프레임에서 켜져 있으면 그 상자(PlayerHurtBox 와 같은 규칙, 뒤집기는 MobDrawnFlipped), 아니면 몸통이다
    HitBox MobHurtBox(const Mob& mob) const;
    // 베는 중이고 플레이어 시트의 공격 상자(kAttackBox)가 지금 프레임에서 켜져 있으면 out 에 월드 사각형을 넣고 true 다.
    // 시트 피벗을 몸통 아래 가운데에 두고 그림과 같이 뒤집는다. 베는 중이 아니거나 상자가 꺼져 있으면 false 이고 out 은 그대로다
    bool PlayerAttackBox(HitBox& out) const;
    // 잡몹 시트의 공격 상자(kAttackBox)가 지금 프레임에서 켜져 있으면 out 에 월드 사각형을 넣고 true 다.
    // 시트 피벗을 몸통 아래 가운데에 두고 그림과 같이 뒤집는다. 시트가 없거나 꺼져 있으면 false 이고 out 은 그대로다
    bool MobAttackBox(const Mob& mob, HitBox& out) const;
    // 읽은 캐릭터 시트(LoadSprites). 플레이어, SpawnGlyphs 순서다. 읽기 전에는 비어 있다
    const std::vector<CharacterSheet>& Sprites() const { return sprites_; }
    const framework::ObjectTable<Mob>& Mobs() const { return mobs_; }
    const std::vector<Shot>& Shots() const { return shots_; }
    const std::vector<EnemyShot>& EnemyShots() const { return enemyShots_; }
    const std::vector<Explosion>& Explosions() const { return explosions_; }
    const std::vector<HitSpark>& HitSparks() const { return hitSparks_; }
    const std::vector<Dust>& Dusts() const { return dusts_; }
    const DodgeGhost& Ghost() const { return dodgeGhost_; }
    // 지난 ConsumeSfxEvents 뒤로 난 효과음을 난 순서로 돌려주고 비운다. 실행 파일이 틱마다 가져가 튼다. Reset 이 비운다
    std::vector<Sfx> ConsumeSfxEvents();
    const std::vector<Sfx>& PendingSfx() const { return sfxEvents_; }
    // 지금 되풀이해 틀 루프 효과음. 플레이어의 버스터·세이버 충전 단계(charge·saberCharge) 가운데 높은 쪽이 모으는 중이면 Charging,
    // 다 모았으면 Charged, 없으면 None 이다(쓰러지면 충전이 지워져 None 이 된다)
    SfxLoop CurrentLoop() const;
    // 피격 색수차 세기(캔버스 픽셀). 렌더링 쪽이 Amplitude() 를 캔버스 출력에 넘긴다
    const framework::FxPulse& Aberration() const { return aberration_; }
    // 화면 흔들림. 렌더러가 Offset() 을 그리기 카메라에만 더한다(HUD·UI 는 흔들지 않는다)
    const framework::ScreenShake& Shake() const { return shake_; }
    // 남은 히트스톱 틱. 0 보다 크면 다음 Step 들은 스크립트·물리·샷·피격·애니메이션을 멈추고 이 값만 줄인다
    int HitstopTicks() const { return hitstopTicks_; }
    // 캔버스 왼쪽 끝에 오는 월드 x(정수 픽셀). 잡몹이 사는 범위와 샷이 사라지는 화면(가로)도 이 값으로 정한다
    int CameraX() const { return cameraX_; }
    // HUD 바로 아래(방 영역 맨 위)에 오는 월드 y(정수 픽셀). 잡몹이 사는 범위와 샷이 사라지는 화면(세로)도 이 값으로 정한다
    int CameraY() const { return cameraY_; }
    // 연출 카메라. 스크립트(CameraZoom·CameraFocus·CameraFollow)와 디버그 패널이 쓴다. 그리기 카메라만 바꾸고 로직 카메라(잡몹 범위·샷 화면)는
    // 그대로다. Reset·다시 시작이 배율 1, 플레이어 추적으로 되돌리고, 문 전환에는 그대로 이어 간다.
    // ZoomCamera 는 배율을 kMinCameraZoom..kMaxCameraZoom 으로 잘라 ticks 틱 동안 옮긴다
    void ZoomCamera(float zoom, int ticks);
    // 그리기 카메라 가운데를 월드 점 (x, y) 로 ticks 틱 동안 옮긴다. 이미 초점이 있으면 그 점에서 새 점으로 옮긴다
    void FocusCamera(float x, float y, int ticks);
    // 그리기 카메라 가운데를 ticks 틱 동안 로직 카메라 가운데(플레이어 추적)로 되돌린다
    void FollowCamera(int ticks);
    // 마지막으로 정한 배율(보간이 끝나면 될 값)
    float CameraZoomTarget() const { return zoom_.to; }
    // 배율이나 초점이 옮겨지는 중인지
    bool CameraMoving() const { return !zoom_.Done() || !focusWeight_.Done() || !focusX_.Done() || !focusY_.Done(); }
    // 지금 그리기 카메라. 축마다 방이 보이는 폭보다 넓으면 방 밖을 비추지 않게 자르고, 좁으면 방을 가운데 둔다(방 밖 칸은 렌더러가 메운다).
    // 문 전환 스크롤 중에는 자르지 않는다. 배율 1 이고 초점이 없으면 로직 카메라 그대로다
    RenderCamera ViewCamera() const;
    int64_t TickCount() const { return tick_; }
    loom::Host& Host() { return runtime_.Host(); }
    loom::Scheduler* ScriptScheduler() { return runtime_.Scheduler(); }
    const std::vector<loom::Diagnostic>& RuntimeErrors() const { return runtime_.RuntimeErrors(); }
    // 런타임 오류가 생길 때마다 한 번씩 부른다(로그용)
    void SetRuntimeErrorSink(std::function<void(const loom::Diagnostic&)> sink) { runtime_.SetRuntimeErrorSink(std::move(sink)); }

private:
    struct SpawnState {
        int instance = -1;       // 이 지점에서 띄워 아직 살아 있는 잡몹. 없으면 -1
        bool wasInView = false;  // 지난 판정 때 범위 안이었는지. 밖에서 안으로 들어올 때만 띄운다
    };

    // 쓰러진 뒤 다시 시작할 자리(몸통 가운데 x 와 발 높이). Reset 은 시작점으로, 문 전환이 끝나면 들어온 자리로 정한다
    struct RespawnPoint {
        int room = 0;
        float x = 0.0f;
        float feetY = 0.0f;
        int facing = 1;
    };

    void RegisterHost();
    // 모듈을 바꾼 뒤 부른다. 새 스케줄러는 인스턴스 번호를 처음부터 매기므로 옛 번호를 Despawn 없이 버린다
    void ForgetInstances();
    void SpawnPlayerScript();
    void Send(int instance, std::string_view event);
    void MoveBody(Body& body, float maxFallSpeed) const;
    void MovePlayer();
    bool WallAt(const Body& body, int side) const;
    bool LedgeAhead(const Body& body) const;
    // x 아래, 발 높이 근처의 바닥 높이(경사에서는 빗면). 바닥이 없으면 발 높이다
    float FootFloorY(const Body& body, float x) const;
    int PushingWall(const Player& player) const;
    bool WallJump(Player& player) const;
    bool DropThrough(Body& body) const;
    // 베기 상자가 켜져 있으면 닿은 적 탄을 지운 뒤(CutShots) 이번 베기에 아직 맞지 않은 잡몹을 잡몹 테이블 순서로 모두 맞힌다
    void PlayerAttack();
    // 베기 상자 box 에 닿은 적 탄을 쏜 순서로 모두 지운다. Hard 탄은 지우지 않고 처음 닿을 때 튕김 불꽃과 소리만 낸다
    void CutShots(const HitBox& box);
    // 세이버에 맞은 표식 잡몹 index 의 표식을 터뜨린다. 격발 불꽃·소리·히트스톱·약한 흔들림을 내고, 베기에 쓰러지지 않았으면(died 가 거짓)
    // 표식을 지우고 markBurstDamage 를 출처 Mark 로 준다. 잡몹이 쓰러져 있으면(베기에든 격발에든) 참이다
    bool MarkBurst(size_t index, const HitBox& hurt, bool died);
    // 플레이어 샷을 낸다. 일반 샷이 화면에 maxShots 발이면 내지 않고 false 다. 나가면 머즐 플래시 틱(muzzleTick)을 지금 틱으로 둔다
    bool Fire(Player& player, bool charged);
    void MoveShots();
    void MoveEnemyShots();
    bool OutOfView(float x, float y, float radius) const;
    // 잡몹에 damage 를 주고 피해 기록에 남긴다(무적이면 체력은 그대로). 쓰러졌으면 KillMob 하고 true 다
    bool HitMob(size_t index, int damage, DamageSource source);
    // 폭발을 남기고(보스는 귀퉁이까지, 보스 스폰이면 처치 기록) 잡몹을 지운다. 지운 칸은 부른 쪽이 Compact 로 걷어 낸다
    void KillMob(size_t index);
    void LogDamage(int damage, DamageSource source, int mobInstance);
    void CheckPlayerHits();
    void HurtPlayer(int damage, float sourceCenterX);
    // 저스트 대시 성공: 회피 창을 닫고 성공 무적·잔상·효과음·히트스톱을 건다
    void JustDodge();
    // 히트스톱을 건다. 남은 틱보다 길 때만 늘린다
    void Hitstop(int ticks);
    // 맞힌 자리에 불꽃을 남긴다. (x, y) 를 맞은 잡몹의 피격 판정 안으로 당겨 닿은 자리로 쓴다
    void AddHitSpark(const HitBox& target, float x, float y, HitSparkKind kind, int facing);
    // 움직임 먼지를 dustTicks 로 남긴다
    void AddDust(DustKind kind, float x, float y, int facing);
    // 플레이어가 맞거나 가시에 쓰러질 때의 연출: 피격 색수차, 중간 흔들림, 피격 히트스톱
    void HurtFeedback();
    // 효과음을 난 순서로 쌓는다. kMaxPendingSfx 개가 쌓여 있으면 버린다
    void EmitSfx(Sfx sfx);
    // 플레이어 몸통이 가시 칸의 면에 닿는지. 몸통을 위아래나 좌우로 1픽셀 넓힌 사각형(다른 축은 그대로)이 가시 칸과 겹치면 닿은 것이고,
    // 모서리만 맞닿은 대각선 접촉은 닿지 않은 것이다
    bool TouchesSpike() const;
    // 플레이어를 쓰러뜨린다. 폭발은 (explosionX, explosionY) 에 남긴다
    void KillPlayer(float explosionX, float explosionY);
    // 마지막 다시 시작 자리에서 체력을 채운 플레이어로 시작한다. 잡몹·샷·적 탄·폭발을 지우고 그 방의 범위 안 스폰 지점에서 잡몹을 새로 띄운다
    void Respawn();
    void UpdateEffects();
    void TryEnterDoor();
    void StepTransition();
    void BeginScroll();
    void UpdateCamera();
    void CullAndSpawnMobs();
    void SpawnMob(size_t spawnIndex);
    Player* FindPlayer(int instance);
    // name 시트. 없으면 nullptr
    const framework::SpriteAnimSet* SheetFor(std::string_view name) const;
    // 틱 끝에 플레이어·잡몹 재생기에 지금 상태의 태그(스크립트가 덮었으면 그 태그)를 틀고 한 틱 진행한다
    void UpdateAnimations();
    Body* FindBody(int instance);
    // 스크립트 인스턴스의 플레이어·잡몹 애니메이션 상태. 없으면 nullptr
    CharacterAnim* FindAnim(int instance);

    loom::ScriptRuntime runtime_;
    std::shared_ptr<loom::StandardRandom> scriptRandom_;  // 스크립트 표준 라이브러리 난수. Reset 이 seed_ 로 되돌린다
    uint64_t seed_ = 1;
    std::vector<CharacterSheet> sprites_;  // 재생기가 가리키므로 플레이어·잡몹보다 먼저 만들고 늦게 없앤다
    std::vector<Room> rooms_{Room{}};  // 방을 읽기 전에도 지금 방이 있게 빈 방 하나로 시작한다
    int start_ = 0;
    int current_ = 0;
    Transition transition_;
    Player player_;
    framework::ObjectTable<Mob> mobs_;
    std::vector<Shot> shots_;            // 쏜 순서
    std::vector<EnemyShot> enemyShots_;  // 쏜 순서
    std::vector<Explosion> explosions_;  // 생긴 순서
    std::vector<HitSpark> hitSparks_;    // 생긴 순서. 폭발과 같은 때 지운다
    std::vector<Dust> dusts_;            // 생긴 순서. 폭발과 같은 때 지운다
    DodgeGhost dodgeGhost_;              // 폭발과 같은 때 지운다
    std::vector<Sfx> sfxEvents_;         // 난 순서. 실행 파일이 ConsumeSfxEvents 로 가져간다
    framework::FxPulse aberration_;      // 문 전환 중에도 줄어든다. Respawn 이 지운다
    framework::ScreenShake shake_;       // 문 전환·히트스톱 중에도 줄어든다. Respawn 이 지운다
    int hitstopTicks_ = 0;               // 문 전환이 시작되거나 Respawn 하면 지운다
    // 히트스톱 동안 누른 키. 히트스톱이 끝난 첫 틱에 누른 이벤트로 보낸다
    struct HeldPresses {
        bool jump = false;
        bool dash = false;
        bool shot = false;
        bool attack = false;
    };
    HeldPresses hitstopPresses_;
    std::vector<SpawnState> spawnStates_;  // 지금 방 spawns 와 같은 순서
    RespawnPoint respawn_;
    uint32_t abilities_ = (1u << kAbilityCount) - 1;  // 켜진 어빌리티 비트
    PracticeSettings practice_;
    std::vector<DamageRecord> damageLog_;
    std::vector<uint8_t> bossDefeated_ = {0};  // rooms_ 와 같은 순서. Reset 이 지운다
    int cameraX_ = 0;
    int cameraY_ = 0;
    // 연출 카메라. 그리기 가운데는 로직 카메라 가운데와 초점 (focusX_, focusY_) 를 focusWeight_(0 추적 ~ 1 초점) 로 섞은 점이다
    CameraTween zoom_{1.0f, 1.0f};
    CameraTween focusWeight_;
    CameraTween focusX_;
    CameraTween focusY_;
    bool jumpWasHeld_ = false;
    bool shotWasHeld_ = false;
    bool attackWasHeld_ = false;
    int64_t tick_ = 0;
};

}  // namespace loomzero
