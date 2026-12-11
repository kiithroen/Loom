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

namespace sideview {

inline constexpr int kHudHeight = 20;
inline constexpr int kVirtualWidth = kViewTilesX * kTileSize;
inline constexpr int kVirtualHeight = kHudHeight + kRoomHeight * kTileSize;

// 타일과 부딪는 몸통. 위치는 사각형 가운데(월드 픽셀), 속도는 초당 픽셀이다(Docs/framework.md "월드 좌표와 틱")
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

// 그리기용 충전 단계. 호스트 enum ChargeLevel 이고 스크립트가 SetCharge 로 정한다
enum class ChargeLevel { None, Charging, Full, Count };
inline constexpr int kChargeLevelCount = static_cast<int>(ChargeLevel::Count);

// 플레이어. 스크립트 동사는 아래 틱 수와 플래그만 바꾸고, 좌우 속도는 물리 단계가 피격 밀림 → 슬라이드 → 대시 → 벽점프 밀림 → 입력 순으로 정한다
struct Player {
    int instance = -1;
    Body body;
    int moveX = 0;             // 이번 틱의 좌우 입력(-1, 0, 1)
    bool downHeld = false;     // 이번 틱에 아래를 누르고 있는지
    int dashTicks = 0;         // 남은 대시 틱. 벽에 막히면 0 이 된다
    int kickTicks = 0;         // 벽점프 뒤 입력을 무시하고 밀려나는 남은 틱
    bool dashJump = false;     // 대시 중에 뛴 점프. 착지할 때까지 공중 좌우 속도가 dashSpeed 다
    bool wallSliding = false;  // 켜져 있으면 낙하 속도를 wallSlideSpeed 로 자르고 벽 반대쪽을 본다
    ChargeLevel charge = ChargeLevel::None;  // 그리기용 충전 단계. 스크립트가 SetCharge 로 정한다
    int hp = 0;                // Reset·Respawn 이 playerMaxHp 로 채운다
    int hurtTicks = 0;         // 맞고 입력 대신 밀려나는 남은 틱
    int invulnTicks = 0;       // 다시 맞지 않는 남은 틱(깜박임)
    int deadTicks = 0;         // 쓰러진 뒤 다시 시작하기까지 남은 틱. 0 보다 크면 쓰러져 있고 스크립트 인스턴스가 없다
    bool sliding = false;      // 슬라이드 중이면 몸통 키가 slideHeight 다. 머리 위가 비어야 물리 단계가 일으켜 세운다
    int slideTicks = 0;        // 남은 슬라이드 틱. 0 인데 sliding 이면 낮은 천장 밑을 기어가는 중이다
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
    int maxHp = 1;           // SetHp 가 hp 와 함께 정한다(보스 체력 칸, 페이즈 조건)
    int contactDamage = 0;   // 플레이어와 겹치면 주는 피해. 스크립트가 SetContactDamage 로 정한다
    bool boss = false;       // 보스 스폰에서 띄웠는지. 보스는 화면 밖으로 나가도 지우지 않는다
    bool guarded = false;    // 켜져 있으면 맞은 샷을 피해 없이 튕겨 낸다. 스크립트가 SetGuard 로 정한다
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
};

// 잡몹이 쏜 탄. 스크립트 없이 호스트가 곧게 옮기고 플레이어를 맞힌다. 판정은 원이다
struct EnemyShot {
    float x = 0.0f;  // 가운데(월드 픽셀)
    float y = 0.0f;
    float radius = 0.0f;
    float vx = 0.0f;  // 초당 픽셀
    float vy = 0.0f;
    int damage = 0;
};

// 몸통 밖 판정 사각형(잡몹의 공격 상자). 위치는 사각형 가운데(월드 픽셀)다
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

// Body·Shot·EnemyShot 은 프레임워크의 가운데 기준 사각형이다. 타일 판정은 모서리로 한다
using framework::BoxesOverlap;
using framework::Bottom;
using framework::Left;
using framework::Right;
using framework::Top;

// 한 틱의 입력. ...Pressed 는 누른 틱에만 참이다
struct Input {
    int moveX = 0;
    bool jumpPressed = false;
    bool jumpHeld = false;
    bool downHeld = false;
    bool dashPressed = false;
    bool shotPressed = false;
    bool shotHeld = false;
};

// 방 텍스트 하나(테스트 고정 데이터). name 은 문 연결에 쓰는 방 이름이다
struct RoomSource {
    std::string name;
    std::string text;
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
    float startX = 0.0f;       // Scrolling 중 플레이어 몸통 가운데 x 의 처음과 끝(새 방 좌표)
    float endX = 0.0f;
    float startCamera = 0.0f;  // Scrolling 중 카메라 x 의 처음과 끝(새 방 좌표). 틱마다 정수 픽셀로 반올림해 카메라에 둔다
    float endCamera = 0.0f;
};

// 횡스크롤 샘플의 헤드리스 시뮬레이션. 셔터 문으로 이어진 방 묶음, 타일 충돌(고체·원웨이), 플레이어·잡몹 몸통 물리, 카메라,
// 화면 밖 잡몹 정리와 문 전환을 맡고, 행동(점프·대시·벽점프의 시작과 끝, 순찰·방향 전환)은 .loom 스크립트가 호스트 동사로 정한다
class World {
public:
    World();
    World(const World&) = delete;
    World& operator=(const World&) = delete;

    // LoadScripts·ReloadScripts 가 스크립트 폴더 위에 얹을 모드 스크립트 폴더(framework::ModScriptDirs, ScriptRuntime::LoadDirectory 의 mods)
    void SetScriptMods(std::vector<std::filesystem::path> mods) { scriptMods_ = std::move(mods); }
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
    // 한 틱: 입력 이벤트 → 스크립트 → 몸통 물리 → 문 → 카메라 → 효과 틱 → 샷 → 피격 → 화면 밖 잡몹 정리·스폰.
    // 문 전환 중에는 전환만 진행한다. 쓰러져 있는 동안은 플레이어 입력·물리·문·피격을 건너뛰고, respawnTicks 가 지나면 Respawn 한다
    void Step(const Input& input);
    // 테스트·디버그용. 플레이어 몸통 가운데를 (x, y)로 옮기고 멈춘다. 카메라와 스폰은 다음 Step 에서 따라온다
    void TeleportPlayer(float x, float y);
    // 테스트·디버그용. roomIndex 방의 (x, y)(선 키 몸통의 가운데)를 다시 시작 자리로 삼고 그 자리에서 다시 시작한다. 진행(쓰러뜨린 보스)은 그대로다
    void WarpTo(int roomIndex, float x, float y);
    // 테스트·디버그용. 막기와 상관없이 index 칸 잡몹이 샷에 맞은 것처럼 체력을 깎는다(번쩍임, 쓰러짐, 보스 처치 포함)
    void DamageMob(size_t index, int damage);
    // 부하 시험용. 지금 화면에서 설 수 있는 빈칸(아래가 고체·원웨이)을 왼쪽 위부터 돌아가며 Walker 를 count 마리 띄운다.
    // 스폰 지점에 묶이지 않고 상한도 보지 않는다. 띄운 수를 돌려준다(설 칸이 없거나 스크립트가 없으면 0)
    int SpawnStressMobs(int count);
    // 어빌리티를 얻는다. 처음 얻으면 알림을 띄운다. 얻은 어빌리티는 다시 시작해도 남고 Reset 이 지운다.
    // 보상이 있는 방의 보스가 쓰러질 때 부르고, 테스트·디버그에서도 부른다
    void UnlockAbility(Ability ability);
    bool HasAbility(Ability ability) const { return (abilities_ & AbilityBit(ability)) != 0; }
    // 어빌리티 알림이 남은 틱과 그 어빌리티. 틱이 0 이면 알림이 없다
    int AbilityBannerTicks() const { return bannerTicks_; }
    Ability BannerAbility() const { return bannerAbility_; }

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
    // 잡몹을 띄운 스크립트 이름(시트 이름). 부하 시험 잡몹은 Walker 다
    std::string_view MobScript(const Mob& mob) const;
    // 잡몹 그림을 좌우로 뒤집어 그리는지(시트는 오른쪽을 보고 그려져 있다). 포탑은 늘 플레이어 쪽을, 나머지는 바라보는 쪽을 본다
    bool MobDrawnFlipped(const Mob& mob) const;
    // 지금 방에서 몸통 아래 가운데를 그릴 월드 정수 y. 그림의 x 는 SnapToPixel(body.x + offsetX) 다. 경사에 선 몸통은 발을 그 x 까지
    // 빗면을 따라 옮긴 뒤 반올림해(framework::SnapFootY) 경사를 오르내릴 때 발이 1픽셀씩 떴다 앉지 않는다
    int DrawnFootY(const Body& body, float offsetX = 0.0f) const;
    // 잡몹 시트의 공격 상자(kAttackBox)가 지금 프레임에서 켜져 있으면 out 에 월드 사각형을 넣고 true 다.
    // 시트 피벗을 몸통 아래 가운데에 두고 그림과 같이 뒤집는다. 시트가 없거나 꺼져 있으면 false 이고 out 은 그대로다
    bool MobAttackBox(const Mob& mob, HitBox& out) const;
    // 읽은 캐릭터 시트(LoadSprites). 플레이어, SpawnGlyphs 순서다. 읽기 전에는 비어 있다
    const std::vector<CharacterSheet>& Sprites() const { return sprites_; }
    const framework::ObjectTable<Mob>& Mobs() const { return mobs_; }
    const std::vector<Shot>& Shots() const { return shots_; }
    const std::vector<EnemyShot>& EnemyShots() const { return enemyShots_; }
    const std::vector<Explosion>& Explosions() const { return explosions_; }
    // 피격 색수차 세기(캔버스 픽셀). 렌더링 쪽이 Amplitude() 를 캔버스 출력에 넘긴다
    const framework::FxPulse& Aberration() const { return aberration_; }
    // 캔버스 왼쪽 끝에 오는 월드 x(정수 픽셀). 잡몹이 사는 범위와 샷이 사라지는 화면도 이 값으로 정한다
    int CameraX() const { return cameraX_; }
    int64_t TickCount() const { return tick_; }
    loom::Host& Host() { return runtime_.Host(); }
    // 지금 스크립트 모듈. 테스트가 스크립트 상수를 원본에서 읽는다. 읽기 전에는 nullptr
    const loom::Module* ScriptModule() const { return runtime_.Module(); }
    loom::Scheduler* ScriptScheduler() { return runtime_.Scheduler(); }
    const std::vector<loom::Diagnostic>& RuntimeErrors() const { return runtime_.RuntimeErrors(); }
    // 런타임 오류가 생길 때마다 한 번씩 부른다(로그용)
    void SetRuntimeErrorSink(std::function<void(const loom::Diagnostic&)> sink) { runtime_.SetRuntimeErrorSink(std::move(sink)); }

private:
    struct SpawnState {
        int instance = -1;       // 이 지점에서 띄워 아직 살아 있는 잡몹. 없으면 -1
        bool wasInView = false;  // 지난 판정 때 범위 안이었는지. 밖에서 안으로 들어올 때만 띄운다
    };

    // 쓰러진 뒤 다시 시작할 자리(몸통 가운데 x 와 발 높이). Reset 은 시작점으로, 문 전환이 끝나면 들어온 자리로 정한다.
    // 발 높이로 적어 두어 슬라이드 중에 들어온 자리에서도 서서 다시 시작할 때 발이 같은 높이에 온다
    struct RespawnPoint {
        int room = 0;
        float x = 0.0f;
        float feetY = 0.0f;
        int facing = 1;
    };

    static uint32_t AbilityBit(Ability ability) { return 1u << static_cast<uint32_t>(ability); }

    void RegisterHost();
    // 모듈을 바꾼 뒤 부른다. 새 스케줄러는 인스턴스 번호를 처음부터 매기므로 옛 번호를 Despawn 없이 버린다
    void ForgetInstances();
    void SpawnPlayerScript();
    void Send(int instance, std::string_view event);
    void MoveBody(Body& body, float maxFallSpeed) const;
    void MovePlayer();
    // 발을 그대로 두고 몸통 키를 바꾼다
    static void SetPlayerHeight(Body& body, float height);
    // 발을 그대로 둔 채 선 키(playerHeight)로 고체와 겹치지 않는지
    bool CanStand(const Body& body) const;
    void StartSlide(Player& player);
    bool WallAt(const Body& body, int side) const;
    bool LedgeAhead(const Body& body) const;
    int PushingWall(const Player& player) const;
    bool WallJump(Player& player) const;
    bool DropThrough(Body& body) const;
    bool Fire(const Player& player, bool charged);
    void MoveShots();
    void MoveEnemyShots();
    bool OutOfView(float x, float y, float radius) const;
    bool HitMob(size_t index, int damage);
    void CheckPlayerHits();
    void HurtPlayer(int damage, float sourceCenterX);
    void KillPlayer();
    // 마지막 다시 시작 자리에서 체력을 채운 플레이어로 시작한다. 잡몹·샷·폭발을 지우고 그 방의 범위 안 스폰 지점에서 잡몹을 새로 띄운다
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
    std::vector<std::filesystem::path> scriptMods_;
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
    framework::FxPulse aberration_;      // 문 전환 중에도 줄어든다. Respawn 이 지운다
    std::vector<SpawnState> spawnStates_;  // 지금 방 spawns 와 같은 순서
    RespawnPoint respawn_;
    std::vector<uint8_t> bossDefeated_ = {0};  // rooms_ 와 같은 순서. Reset 이 지운다
    uint32_t abilities_ = 0;                   // 얻은 어빌리티 비트(AbilityBit). Reset 이 지운다
    int bannerTicks_ = 0;
    Ability bannerAbility_ = Ability::Slide;
    int cameraX_ = 0;
    bool jumpWasHeld_ = false;
    bool shotWasHeld_ = false;
    int64_t tick_ = 0;
    // 스크립트 시계(호스트 속성 Now): 지난 스크립트 틱 수라 첫 스크립트 틱에 0 이다. 스크립트가 돈 틱에만 늘어 문 전환 중에는 멈추고 Reset 이 0 으로 되돌린다
    int64_t scriptTicks_ = 0;
};

}  // namespace sideview
