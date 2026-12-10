#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "CameraRig.h"
#include "CharacterAnim.h"
#include "Entities.h"
#include "Feedback.h"
#include "Framework/DevBuild.h"
#include "Framework/ObjectTable.h"
#include "Framework/ScreenFx.h"
#include "Framework/SpriteAnim.h"
#include "Framework/TileCollision.h"
#include "Framework/WorldSpace.h"
#include "Loom/RuntimeTools.h"
#include "Loom/ScriptRuntime.h"
#include "Loom/StdLib.h"
#include "Room.h"
#include "Sound.h"
#include "Tuning.h"

namespace loomzero {

// 플레이어 샷이 나가고 머즐 플래시를 그리는 높이(월드 y). 몸통 발에서 busterHeight 위다
inline float BusterY(const Body& b) { return Bottom(b) - kTuning.busterHeight; }
// 버스터 끝(월드 x). 샷의 뒤끝과 머즐 플래시의 뒤끝이 여기다. 바라보는 쪽 몸통 끝에서 busterReach 앞이다
inline float BusterX(const Body& b) {
    return (b.facing > 0 ? Right(b) : Left(b)) + static_cast<float>(b.facing) * kTuning.busterReach;
}

// 스크립트가 HasAbility 로 묻는 어빌리티. 연습 설정이 켜고 끄며, 진행(보상) 체계가 생기기 전까지 모두 켜져 있다
enum class Ability { Buster, ChargeShot, Dash, WallJump, Saber, SaberCombo, AirSlash, AirDash };
inline constexpr int kAbilityCount = 8;
// 호스트 enum Ability 의 멤버 이름이자 패널 표시 이름
const char* AbilityName(Ability ability);

// 기믹 Struck·잡몹 Guarded·Hit 이벤트의 인자(호스트 enum StrikeKind). 일반 샷, 차지샷, 베기
enum class StrikeKind { Shot, ChargedShot, Slash, Count };
inline constexpr std::array<std::string_view, static_cast<size_t>(StrikeKind::Count)> kStrikeKindNames{"Shot", "ChargedShot", "Slash"};

// 연습용 표적(Dummy 스크립트)이 쏘는 방식
enum class DummyFire { None, Straight, Aimed, Spread };
inline constexpr int kDummyFireCount = 4;
const char* DummyFireName(DummyFire fire);

// 연습 설정. World 가 들고 Reset·Respawn·스크립트 다시 읽기에도 그대로 둔다. Dummy 스크립트는 호스트 getter 로 이 값을 읽는다.
// 기본값은 여기 한 곳에서 정하고, 출시 구성은 이 기본값만 상수로 쓴다(World::Practice). 필드를 더하면 개발 변수 표(DevVars.cpp)에도 더한다
struct PracticeSettings {
    // 켜면 잡몹·공격 상자·적 탄·가시가 플레이어에게 피해를 주지 않는다. 구덩이 낙사는 그대로 쓰러뜨린다
    bool godMode = false;
    // 켜면 잡몹 피격은 번쩍임과 피해 기록만 남기고 체력을 깎지 않는다
    bool mobsInvincible = false;
    int dummyHp = 60;
    int dummyContactDamage = 0;
    DummyFire dummyFire = DummyFire::None;
    int dummyFireIntervalTicks = 60;
    float dummyShotSpeed = 90.0f;  // px/s
    int dummyShotDamage = 1;
    ShotKind dummyShotKind = ShotKind::Normal;
    int dummySpreadCount = 3;
    float dummySpreadDeg = 20.0f;
};

// 잡몹 피해의 출처(피해 기록)
enum class DamageSource { Shot, ChargedShot, Saber, Debug };

#ifdef LOOM_DEV
// 잡몹 피해 기록 한 건(개발 구성 전용, DPS 계기판). mobInstance 는 맞은 잡몹의 인스턴스 번호다
struct DamageRecord {
    int64_t tick = 0;
    int damage = 0;
    DamageSource source = DamageSource::Shot;
    int mobInstance = -1;
};
// 피해 기록이 남는 틱 수. DPS 계기판(10초 창)을 채우고도 남는 길이다
inline constexpr int64_t kDamageLogTicks = 15 * framework::kTickRate;
#endif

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
    // Scrolling 부터: 옛 방을 나갈 때 지운 기믹의 마지막 모습(옛 방 좌표). 스크립트·물리 없이 옛 방과 함께 그리기만 한다
    std::vector<Gimmick> prevGimmicks;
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
    // 핫 리로드. 플레이어 몸통은 두고 스크립트 인스턴스를 새 모듈로 다시 띄운다. 잡몹은 스폰 지점에서, 기믹은 처음 자리에서 새로 띄운다
    bool ReloadScripts(const std::filesystem::path& dir, std::string& error,
                       loom::FolderReader read = loom::ReadFolderFiles);
    // 방 묶음을 바꾸고 시작 방에서 처음 상태로 되돌린다. 연결 검사(LinkRooms)나 지금 튜닝의 플레이어 몸통으로 하는 다시 시작 자리 검사
    // (CheckSpawnSpotsClear)에 실패하면 돌던 묶음을 그대로 두고,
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

    // 시작 방으로 돌아가 플레이어를 시작점에 두고, 잡몹을 모두 지운 뒤 플레이어 스크립트와 그 방의 기믹을 다시 띄운다.
    // 스크립트 난수(RandomInt 등)를 SetSeed 로 정한 시드로 되돌린다. 쓰러진 뒤 다시 시작(Respawn)은 시드를 건드리지 않는다
    void Reset();
    // 다음 Reset 부터 쓸 스크립트 난수 시드. 같은 시드와 같은 입력이면 같은 판이 된다. 실행 파일은 판마다 새 시드를 넣고, 테스트·캡처는 기본값으로 고정한다
    void SetSeed(uint64_t seed) { seed_ = seed; }
    uint64_t Seed() const { return seed_; }
    // 한 틱: 입력 이벤트 → 스크립트 → 효과 틱 → 몸통 물리(기믹 → 플레이어 → 잡몹) → 문 → 카메라(선행 오프셋, 로직 카메라) → 체크포인트 → 구덩이 낙사·가시 → 샷 → 베기 →
    // 피격 → 화면 밖·방 아래 잡몹 정리와 스폰. 문 전환 중에는 전환만, 히트스톱 중에는 남은 히트스톱 틱만 진행한다. 쓰러져 있는 동안은
    // 플레이어 입력·물리·문·체크포인트·피격을 건너뛰고, respawnTicks 가 지나면 Respawn 한다
    void Step(const Input& input);
    // 방 이름의 인덱스. 없으면 -1
    int FindRoomIndex(std::string_view name) const;
    // 어빌리티. 기본은 모두 켜져 있고 Reset·다시 시작·스크립트 다시 읽기에도 그대로다
    bool HasAbility(Ability ability) const { return (abilities_ & (1u << static_cast<uint32_t>(ability))) != 0; }
    void SetAbility(Ability ability, bool on);
    // 속성 칩. 보상 칩(Mob::rewardChip)을 가진 잡몹을 쓰러뜨리면 해금하고 바로 끼운다. 해금과 끼운 칩은 Reset 이 지우고
    // 다시 시작·문 전환은 그대로 둔다(보스 처치 기록과 같은 수명). EquipChip 은 None 은 늘 받고 그 밖에는 해금한 칩만 받으며 받았는지 돌려준다
    bool ChipUnlocked(Element element) const;
    Element EquippedChip() const { return equippedChip_; }
    bool EquipChip(Element element);
#ifdef LOOM_DEV
    // 연습 설정. 디버그 패널과 개발 변수(DevVars.h)가 MutablePractice 로 쓴다
    const PracticeSettings& Practice() const { return practice_; }
#else
    // 출시 구성의 연습 설정은 구조체 기본값 상수다. 시뮬레이션의 연습 분기(godMode 등)가 상수로 접힌다
    const PracticeSettings& Practice() const { return kShipPractice; }
#endif

#ifdef LOOM_DEV
    // 개발용(테스트·디버그 패널·연습 방). 출시 구성에는 없다. 정의는 WorldDev.cpp
    PracticeSettings& MutablePractice() { return practice_; }
    // 최근 kDamageLogTicks 틱의 잡몹 피해 기록(오래된 것이 앞). Reset 이 지운다(다시 시작·문 전환은 지우지 않는다)
    const std::vector<DamageRecord>& DamageLog() const { return damageLog_; }
    void ClearDamageLog() { damageLog_.clear(); }
    // LDtk 레벨 필드 Dev 가 참인 방(개발 전용 방)을 다음 방 읽기(LoadLdtkRooms·LoadRoomDirectory)부터 읽을지. 기본은 kDevBuild 다
    // (개발 구성은 읽고 출시 구성은 건너뛴다). 테스트가 출시 구성의 건너뛰기를 검사할 때 끈다
    void SetIncludeDevRooms(bool include) { includeDevRooms_ = include; }
    // 테스트·디버그용. 플레이어 몸통 가운데를 (x, y)로 옮기고 멈춘다. 카메라와 스폰은 다음 Step 에서 따라온다
    void TeleportPlayer(float x, float y);
    // 테스트·디버그용. roomIndex 방의 (x, y)(몸통의 가운데)를 다시 시작 자리로 삼고 그 자리에서 다시 시작한다
    void WarpTo(int roomIndex, float x, float y);
    // roomIndex 방으로 플레이어를 옮기고 그 자리를 다시 시작 자리로 삼는다(WarpTo). 자리는 Entry 점, 없으면 플레이어 시작점, 없으면 왼쪽 문 안쪽,
    // 없으면 오른쪽 문 안쪽, 없으면 방 아래 가운데 줄 바닥이다. 범위 밖 인덱스면 아무것도 하지 않는다
    void WarpToRoom(int roomIndex);
    // 테스트·디버그용. index 칸 잡몹이 베기에 맞은 것처럼 체력을 깎는다(번쩍임, 쓰러짐 포함)
    void DamageMob(size_t index, int damage);
    // 테스트·디버그용. index 칸 잡몹의 브레이크 게이지를 남은 만큼 깎아 브레이크에 빠뜨린다(DamagePoise 와 같은 소리·Broken 이벤트).
    // 게이지가 없거나 이미 브레이크 중이거나 살아 있지 않은 칸이면 아무것도 하지 않는다
    void BreakMob(size_t index);
    // 연습 방 디버그. script(SpawnGlyphs 표의 스크립트)의 잡몹을 몸통 가운데 x, 발 높이 feetY 에 띄운다. 플레이어 쪽을 보고,
    // 스폰 지점에 묶이지 않으며(debug 표시), 화면 밖으로 나가도 지우지 않는다. 표의 보스 스크립트면 boss 로 띄워 HUD 체력 게이지가 나오지만
    // 방에 보스 스폰이 없으므로 문은 잠기지 않고 쓰러져도 보스 처치 기록은 남기지 않는다. 표에 없거나 모듈에 없는 스크립트면 false 다
    bool SpawnDebugMob(std::string_view script, float x, float feetY);
    // 부하 시험용. 지금 화면에서 설 수 있는 빈칸(아래가 고체·원웨이)을 왼쪽 위부터 돌아가며 Walker 를 count 마리 띄운다.
    // 스폰 지점에 묶이지 않고 상한도 보지 않는다. 띄운 수를 돌려준다(설 칸이 없거나 스크립트가 없으면 0)
    int SpawnStressMobs(int count);
    // 잡몹을 폭발 없이 모두 지운다. 스폰 지점은 범위를 벗어났다 들어와야 다시 띄운다
    void DespawnAllMobs();
    // 잡몹을 모두 쓰러진 것처럼 지운다(폭발, 보스 스폰의 처치 기록). 피해 기록에는 남기지 않는다
    void KillAllMobs();
    // index 칸 잡몹 하나를 쓰러진 것처럼 지운다(폭발, 보스 스폰의 처치 기록). 연습 설정의 무적과 상관없고 피해 기록에는 남기지 않는다.
    // 살아 있지 않은 칸이면 아무것도 하지 않는다
    void KillMobAt(size_t index);
    // 지금 방에 살아 있는 보스를 KillMobAt 처럼 쓰러뜨린다(보스 스폰이면 처치 기록, 문 열림). 보스가 없으면 아무것도 하지 않고 false
    bool KillBoss();
    // index 칸 잡몹의 체력을 hp(1 이상으로 자른다)로 정한다. 최대 체력은 hp 보다 작으면 hp 로 올린다
    void SetMobHp(size_t index, int hp);
    // 살아 있는 플레이어의 체력을 1..playerMaxHp 로 잘라 정한다. 쓰러져 있으면 아무것도 하지 않는다
    void SetPlayerHp(int hp);
    // 마지막 다시 시작 자리에서 지금 튜닝(체력·몸 크기)으로 플레이어를 다시 시작한다. 잡몹·샷은 지우고 범위 안 스폰 지점에서 새로 띄운다
    void RespawnPlayer();
    // 지금 방의 지금 플레이어 자리(몸통 가운데 x, 발 높이, 바라보는 쪽)를 다시 시작 자리로 삼는다. 문 전환 중에는 아무것도 하지 않는다
    void SetRespawnHere();
    // 속성 칩 해금을 켜고 끈다(None 은 무시한다). 끄는 칩을 끼우고 있었으면 칩을 뺀다
    void SetChipUnlocked(Element element, bool unlocked);
    // 지금 돌고 있는 컴파일한 모듈(스크립트를 읽지 않았으면 nullptr). 테스트가 스크립트 상수를 이름으로 읽는다(Docs/scripts.md 상수 읽기)
    const loom::Module* ScriptModule() const { return runtime_.Module(); }
    // 개발용 끝
#endif

    const Room& CurrentRoom() const { return rooms_[static_cast<size_t>(current_)]; }
    // 지형 판정 격자. 지금 방 칸(Room::ShapeAt) 위에 Solid 기믹이 덮어쓴 칸을 얹은 것이고, 몸통 이동·벽·낭떠러지·바닥 질의·적 탄·시야가 모두 본다.
    // 그리기 오토타일과 방 데이터 검사는 방 칸만 본다. World 를 소유하지 않으므로 World 보다 오래 두지 않는다
    framework::TileGrid Grid() const;
    // 몸통 가운데에서 side 쪽(음수 왼쪽, 아니면 오른쪽)으로 가로로 잰 Grid 고체(꽉 찬 칸·경사·문)까지의 거리(월드 픽셀). reach 안에 없으면 -1,
    // 가운데가 이미 고체 안이면 0 이다. 가운데에서 그쪽으로 d 만큼 뻗은 선분(LineOfSight)은 d 가 이 거리보다 크면 막히고 작으면 막히지 않는다
    double WallDistance(const Body& body, int side, double reach) const;
    int CurrentRoomIndex() const { return current_; }
    const std::vector<Room>& Rooms() const { return rooms_; }
    const Transition& CurrentTransition() const { return transition_; }
    // 지금 방에 쓰러뜨리지 않은 보스 스폰이 있으면 문이 잠긴다(전환이 시작되지 않는다)
    bool DoorsLocked() const;
    bool BossDefeated(int roomIndex) const { return bossDefeated_[static_cast<size_t>(roomIndex)] != 0; }
    // 쓰러진 뒤 다시 시작할 자리(몸통 가운데 x 와 발 높이, 바라보는 쪽). Reset 은 시작점으로, 문 전환이 끝나면 들어온 자리로, 체크포인트를 밟으면
    // 그 체크포인트 자리로 정한다(마지막에 지난 쪽이 이긴다). checkpoint 는 이 자리를 정한 room 의 체크포인트 인덱스이고, 시작점·문·개발 API 가 정했으면 -1 이다
    struct RespawnPoint {
        int room = 0;
        float x = 0.0f;
        float feetY = 0.0f;
        int facing = 1;
        int checkpoint = -1;
    };
    const RespawnPoint& CurrentRespawn() const { return respawn_; }
    // roomIndex 방의 index 번 체크포인트를 밟아 켰는지. 켜진 상태는 다시 시작에도 남고 Reset 이 끈다. 범위 밖이면 false 다
    bool CheckpointActive(int roomIndex, int index) const;
    // 플레이어가 쓰러진 횟수(체력·가시·구덩이 모두). Reset 이 0 으로 되돌리고, 개발 API RespawnPlayer 는 세지 않는다
    int RetryCount() const { return retryCount_; }
    // 지금 방에 살아 있는 보스. 없으면 nullptr
    const Mob* FindBoss() const;
    // 잡몹이 브레이크가 끝나기 전 예고 구간인지(남은 브레이크 틱이 1 이상 breakWarnTicks 이하). 렌더러가 깜빡임에 쓴다
    static bool BreakWarning(const Mob& mob);
    // 확정 딜 타임이 끝나기 전 punishWarnTicks 틱 안인지(숨 고르기 김을 끊는다)
    static bool PunishWarning(const Mob& mob);
    // 숨 고르기 김이 피어오르는 자리(월드 픽셀)와 덩이를 펼칠 가로 폭. SetSteamSpot 으로 정했으면 그 자리(바라보는 쪽 기준), 아니면
    // 몸통 윗변 가운데이고 폭은 몸통 폭의 2/3 다
    struct SteamSource {
        float x = 0.0f;
        float y = 0.0f;
        float width = 0.0f;
    };
    static SteamSource SteamSourceOf(const Mob& mob);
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
    // 플레이어 샷과 베기가 피해를 줄 수 있는 잡몹 부위. 장갑 잡몹(Mob::armored)은 시트 피격 상자가 켜진 프레임에만 그 상자를 out 에 넣고 true 이고,
    // 꺼져 있으면 맞는 곳이 없어 false 다. 장갑이 아니면 늘 MobHurtBox 를 넣고 true 다
    bool MobHurtRegion(const Mob& mob, HitBox& out) const;
    // 베는 중이고 플레이어 시트의 공격 상자(kAttackBox)가 지금 프레임에서 켜져 있으면 out 에 월드 사각형을 넣고 true 다.
    // 시트 피벗을 몸통 아래 가운데에 두고 그림과 같이 뒤집는다. 베는 중이 아니거나 상자가 꺼져 있으면 false 이고 out 은 그대로다
    bool PlayerAttackBox(HitBox& out) const;
    // 잡몹 시트의 공격 상자(kAttackBox)가 지금 프레임에서 켜져 있으면 out 에 월드 사각형을 넣고 true 다.
    // 시트 피벗을 몸통 아래 가운데에 두고 그림과 같이 뒤집는다. 시트가 없거나 꺼져 있으면 false 이고 out 은 그대로다
    bool MobAttackBox(const Mob& mob, HitBox& out) const;
    // 읽은 캐릭터 시트(LoadSprites). 플레이어, SpawnGlyphs 순서다. 읽기 전에는 비어 있다
    const std::vector<CharacterSheet>& Sprites() const { return sprites_; }
    const framework::ObjectTable<Mob>& Mobs() const { return mobs_; }
    // 지금 방의 기믹. 방 gimmicks 순서로 띄운다. Player::gimmick 이 이 테이블의 인덱스다
    const framework::ObjectTable<Gimmick>& Gimmicks() const { return gimmicks_; }
    const std::vector<Shot>& Shots() const { return shots_; }
    const std::vector<EnemyShot>& EnemyShots() const { return enemyShots_; }
    // 그리기·소리 전용 연출 상태(Feedback)
    const std::vector<Explosion>& Explosions() const { return feedback_.Explosions(); }
    const std::vector<HitSpark>& HitSparks() const { return feedback_.HitSparks(); }
    const std::vector<Dust>& Dusts() const { return feedback_.Dusts(); }
    const DodgeGhost& Ghost() const { return feedback_.Ghost(); }
    // 지난 ConsumeSfxEvents 뒤로 난 효과음을 난 순서로 돌려주고 비운다. 실행 파일이 틱마다 가져가 튼다. Reset 이 비운다
    std::vector<Sfx> ConsumeSfxEvents() { return feedback_.ConsumeSfxEvents(); }
    const std::vector<Sfx>& PendingSfx() const { return feedback_.PendingSfx(); }
    // 지금 되풀이해 틀 루프 효과음. 플레이어의 버스터 충전 단계(charge)가 모으는 중이면 Charging,
    // 다 모았으면 Charged, 없으면 None 이다(쓰러지면 충전이 지워져 None 이 된다)
    SfxLoop CurrentLoop() const;
    // 피격 색수차 세기(캔버스 픽셀). 렌더링 쪽이 Amplitude() 를 캔버스 출력에 넘긴다
    const framework::FxPulse& Aberration() const { return feedback_.Aberration(); }
    // 화면 흔들림. 렌더러가 Offset() 을 그리기 카메라에만 더한다(HUD·UI 는 흔들지 않는다)
    const framework::ScreenShake& Shake() const { return feedback_.Shake(); }
    // 남은 히트스톱 틱. 0 보다 크면 다음 Step 들은 스크립트·물리·샷·피격·애니메이션을 멈추고 이 값만 줄인다
    int HitstopTicks() const { return feedback_.HitstopTicks(); }
    // 캔버스 왼쪽 끝에 오는 월드 x(정수 픽셀). 잡몹이 사는 범위와 샷이 사라지는 화면(가로)도 이 값으로 정한다
    int CameraX() const { return camera_.X(); }
    // HUD 바로 아래(방 영역 맨 위)에 오는 월드 y(정수 픽셀). 잡몹이 사는 범위와 샷이 사라지는 화면(세로)도 이 값으로 정한다
    int CameraY() const { return camera_.Y(); }
    // 로직 카메라의 가로 선행 오프셋(월드 픽셀). 카메라 목표 x 는 몸통 가운데 x 에 이 값을 더한 점이다(CameraRig)
    float CameraLead() const { return camera_.Lead(); }
    // 플레이어 몸통 가운데가 든 카메라 고정 구역(지금 방 cameraLocks 인덱스, 없으면 -1)과 그 구역으로 섞여 옮겨지는 중인지
    int CameraLockZone() const { return camera_.LockZone(); }
    bool CameraLockBlending() const { return camera_.LockBlending(); }
    // 연출 카메라. 스크립트(CameraZoom·CameraFocus·CameraFollow)와 디버그 패널이 쓴다. 그리기 카메라만 바꾸고 로직 카메라(잡몹 범위·샷 화면)는
    // 그대로다. Reset·다시 시작이 배율 1, 플레이어 추적으로 되돌리고, 문 전환에는 그대로 이어 간다.
    // ZoomCamera 는 배율을 kMinCameraZoom..kMaxCameraZoom 으로 잘라 ticks 틱 동안 옮긴다
    void ZoomCamera(float zoom, int ticks) { camera_.Zoom(zoom, ticks); }
    // 그리기 카메라 가운데를 월드 점 (x, y) 로 ticks 틱 동안 옮긴다. 이미 초점이 있으면 그 점에서 새 점으로 옮긴다
    void FocusCamera(float x, float y, int ticks) { camera_.Focus(x, y, ticks); }
    // 그리기 카메라 가운데를 ticks 틱 동안 로직 카메라 가운데(플레이어 추적)로 되돌린다
    void FollowCamera(int ticks) { camera_.Follow(ticks); }
    // 마지막으로 정한 배율(보간이 끝나면 될 값)
    float CameraZoomTarget() const { return camera_.ZoomTarget(); }
    // 배율이나 초점이 옮겨지는 중인지
    bool CameraMoving() const { return camera_.Moving(); }
    // 지금 그리기 카메라. 축마다 방이 보이는 폭보다 넓으면 방 밖을 비추지 않게 자르고, 좁으면 방을 가운데 둔다(방 밖 칸은 렌더러가 메운다).
    // 문 전환 스크롤 중에는 자르지 않는다. 배율 1 이고 초점이 없으면 로직 카메라 그대로다
    RenderCamera ViewCamera() const { return camera_.View(CurrentRoom(), transition_.phase == TransitionPhase::Scrolling); }
    int64_t TickCount() const { return tick_; }
    // 스크립트 시계(호스트 속성 Now). 스크립트가 돈 틱마다 하나씩 늘어 wait 와 같이 히트스톱·문 전환 중에는 멈춘다. Reset 이 0 으로 되돌린다
    int64_t ScriptTicks() const { return scriptTicks_; }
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

    // World.cpp: 읽기·처음 상태·틱 진행·애니메이션·조회
    void RegisterHost();  // WorldHost.cpp
    // 모듈을 바꾼 뒤 부른다. 새 스케줄러는 인스턴스 번호를 처음부터 매기므로 옛 번호를 Despawn 없이 버린다
    void ForgetInstances();
    void SpawnPlayerScript();
    void Send(int instance, std::string_view event);
    // 마지막 다시 시작 자리에서 체력을 채운 플레이어로 시작한다. 잡몹·기믹·샷·적 탄·폭발을 지우고 그 방의 기믹을 처음 자리에, 범위 안 스폰 지점에서
    // 잡몹을 새로 띄운다
    void Respawn();
    // 잡몹 번쩍임·보스 샷 간격·브레이크와 연출 효과(Feedback::StepEffects)의 남은 틱을 줄인다. 브레이크가 끝나면 게이지를 채운다
    void UpdateEffects();
    // 로직 카메라가 플레이어 몸통 가운데(선행 오프셋·고정 구역 포함)를 한 틱 따라가게 한다(CameraRig::Update)
    void UpdateCamera() { camera_.Update(CurrentRoom(), player_.body.x, player_.body.y); }
    // 선행 오프셋을 한 틱 옮긴다(CameraRig::StepLead). driven(이번 틱 물리 전에 살아 있고 밀리지 않았음)이고 가로 속력이 cameraLeadMinSpeed 이상일
    // 때만 vx 부호 쪽으로 움직이는 것으로 넘긴다. 몸통 물리(막히면 vx 가 0 이다) 뒤, UpdateCamera 앞에 부른다
    void StepCameraLead(bool driven);
    // 살아 있는 플레이어의 지형 몸통이 겹친 지금 방 체크포인트로 다시 시작 자리를 옮기고 그 체크포인트를 켠다. 겹친 체크포인트 하나가 이미
    // 다시 시작 자리면 아무것도 하지 않는다(문을 지난 뒤 다시 밟으면 다시 옮긴다). 카메라 뒤, 구덩이·가시 앞에 부른다(밟은 틱에 쓰러져도 그 자리에서 다시 시작한다)
    void TouchCheckpoints();
    Player* FindPlayer(int instance);
    // name 시트. 없으면 nullptr
    const framework::SpriteAnimSet* SheetFor(std::string_view name) const;
    // 틱 끝에 플레이어·잡몹 재생기에 지금 상태의 태그(스크립트가 덮었으면 그 태그)를 틀고 한 틱 진행한다
    void UpdateAnimations();
    Body* FindBody(int instance);
    // 스크립트 인스턴스의 플레이어·잡몹 애니메이션 상태. 없으면 nullptr
    CharacterAnim* FindAnim(int instance);
    // 스크립트 인스턴스의 기믹. 없으면 nullptr
    Gimmick* FindGimmick(int instance) { return gimmicks_.Find(instance); }
    // 기믹 전용 호스트 함수를 기믹이 아닌 스크립트가 불렀을 때의 런타임 오류 문구
    static std::string GimmickOnlyError(std::string_view verb);
    // 칸 덮어쓰기(tileOverrides_)를 지금 방 크기로 비우고 살아 있는 Solid 기믹의 사각형 칸을 고체로 다시 채운다. 기믹을 띄우거나 지우거나
    // 모양을 바꾼 뒤 부른다. 기믹끼리 겹쳐도 남은 Solid 기믹 칸은 지워지지 않는다
    void RebuildTileOverrides();
    // Solid 기믹 g 에 Struck(kind) 이벤트를 보낸다. 이벤트는 다음 틱 스크립트 단계에서 처리된다
    void StrikeGimmick(const Gimmick& g, StrikeKind kind);

    // WorldPhysics.cpp: 몸통 물리와 지형 판정
    void MoveBody(Body& body, float maxFallSpeed) const;
    void MovePlayer();
    // 플레이어 몸통을 중력과 함께 옮기고(MoveBody 와 같은 규칙) 기믹에 태우고 내려앉힌다. 지난 물리 단계 끝에 기믹 윗면에 서 있었고 아직 땅에
    // 있으면 그 기믹이 이번 틱에 옮겨진 거리를 이동에 더하고(벽에 막히면 밀려난다), 타일 이동 뒤 원웨이 기믹 윗면에 내려앉았는지 본다
    void MovePlayerBody(float maxFallSpeed);
    // 기믹을 타일과 상관없이 한 틱 옮기고 옮겨진 거리(dx, dy)를 남긴다. 플레이어보다 먼저 옮긴다
    void MoveGimmicks();
    // 비행 잡몹(Mob::flying)을 중력 없이 타일 충돌(MoveBox)을 지키며 한 틱 옮긴다. WaitFlyTo 이동(Mob::fly) 중이면 목표 쪽으로, 아니면 가로는
    // Walk 속도·세로는 0 으로 옮긴다. 이동 중 어느 축이든 지형에 막히거나 목표에 닿으면 그 틱에 이동을 끝내고 속도를 0 으로 둔다
    void MoveFlyingMob(Mob& mob) const;
    bool WallAt(const Body& body, int side) const;
    // side 쪽(-1 왼쪽, 1 오른쪽) 몸통 끝 바로 앞이 낭떠러지인지. LedgeAhead 는 바라보는 쪽이다
    bool LedgeAt(const Body& body, int side) const;
    bool LedgeAhead(const Body& body) const;
    // x 아래, 발 높이 근처의 바닥 높이(경사에서는 빗면). 바닥이 없으면 발 높이다
    float FootFloorY(const Body& body, float x) const;
    int PushingWall(const Player& player) const;
    // 몸통 바로 옆에 붙은 벽 쪽(-1, 1). 누르는 쪽 벽을 먼저 보고, 없으면 오른쪽, 왼쪽 순서다. 붙은 벽이 없으면 0
    int AdjacentWall(const Player& player) const;
    bool WallJump(Player& player) const;
    // 원웨이 발판(타일·기믹) 위에 서 있으면 몸통을 살짝 내려 다음 물리 단계에서 지나 떨어지게 한다. 내려갔는지 돌려준다
    bool DropThrough(Player& player) const;
    // 플레이어 몸통이 가시 칸의 면에 닿는지. 몸통을 위아래나 좌우로 1픽셀 넓힌 사각형(다른 축은 그대로)이 가시 칸과 겹치면 닿은 것이고,
    // 모서리만 맞닿은 대각선 접촉은 닿지 않은 것이다
    bool TouchesSpike() const;

    // WorldCombat.cpp: 샷·베기·피격
    // 베기 상자가 켜져 있으면 이번 베기에 아직 맞지 않은 잡몹을 잡몹 테이블 순서로 모두 맞힌다. 적 탄은 건드리지 않는다
    void PlayerAttack();
    // 막는 잡몹 mob 이 플레이어 샷 shot 을 막는지. 막기가 꺼져 있으면 거짓이고, All 이면 늘 막는다. Front 는 샷 가로 속도가 잡몹이 보는 쪽에서
    // 몸 쪽으로 올 때(vx 와 facing 의 부호가 반대)만 막고, 가로 속도가 0 이면 막지 않는다
    static bool GuardBlocksShot(const Mob& mob, const Shot& shot);
    // 막는 잡몹 mob 이 지금 플레이어 베기를 막는지. Front 막기이고 플레이어 몸통 가운데가 잡몹 몸통 가운데보다 잡몹이 보는 쪽에 있을 때만 막는다
    // (가로 자리가 같으면 막지 않는다). All 은 베기를 막지 않는다
    bool GuardBlocksSlash(const Mob& mob) const;
    // 막기가 샷·베기를 막았다: 막기 번쩍임 틱을 걸고 잡몹 스크립트에 Guarded(kind) 이벤트를 보낸다(다음 틱 스크립트 단계에서 처리된다)
    void GuardHit(Mob& mob, StrikeKind kind);
    // 잡몹의 브레이크 게이지를 amount 만큼 깎는다. 게이지가 없거나(poiseMax 0) 브레이크 중이면 아무것도 하지 않는다. 0 이 되면 breakTicks 로
    // 브레이크에 빠지고 브레이크 소리를 내며 잡몹 스크립트에 Broken 이벤트를 보낸다(다음 틱 스크립트 단계에서 처리된다)
    void DamagePoise(Mob& mob, int amount);
    // 플레이어 샷을 낸다. 발사 간격(fireCooldownTicks)이 남았으면 내지 않고 한 발을 기억해 두며(queuedShot) false 다.
    // 지금 나갔으면 true 다(FireNow)
    bool Fire(Player& player, bool charged);
    // 기억한 샷을 발사 간격이 끝난 틱에 낸다. 한 틱의 입력 이벤트보다 먼저 돈다
    void FireQueuedShot();
    // 간격과 상관없이 지금 샷을 낸다. 일반 샷이 화면에 maxShots 발이면 내지 않고 false 다. 나가면 발사 간격을 채우고
    // 머즐 플래시 틱(muzzleTick)을 지금 틱으로 둔다
    bool FireNow(Player& player, bool charged);
    void MoveShots();
    // 샷 하나를 지금 자리에서 Solid 기믹 → 잡몹 순서로 잰다. 사라지면 true(MoveShots·CrossBusterGap 이 쓴다)
    bool CollideShot(Shot& shot, bool& killed);
    // 갓 낸 샷이 몸통 끝 ~ 버스터 끝 틈을 지나며 CollideShot 으로 잰다. 사라지면 true 다
    bool CrossBusterGap(Shot& shot, bool& killed);
    void MoveEnemyShots();
    bool OutOfView(float x, float y, float radius) const;
    // 잡몹에 damage 를 주고 피해 기록에 남긴다(무적이면 체력은 그대로). 쓰러졌으면 KillMob 하고 true 다
    bool HitMob(size_t index, int damage, DamageSource source);
    // 폭발을 남기고(보스는 귀퉁이까지, 보스 스폰이면 처치 기록) 잡몹을 지운다. 지운 칸은 부른 쪽이 Compact 로 걷어 낸다
    void KillMob(size_t index);
    // 피해 기록에 한 건 더한다. 출시 구성에는 기록이 없어 아무것도 하지 않는다
#ifdef LOOM_DEV
    void LogDamage(int damage, DamageSource source, int mobInstance);
#else
    void LogDamage(int, DamageSource, int) {}
#endif
    void CheckPlayerHits();
    void HurtPlayer(int damage, float sourceCenterX);
    // 저스트 대시 성공: 회피 창을 닫고 성공 무적·잔상·효과음·히트스톱을 건다
    void JustDodge();
    // 플레이어가 맞거나 가시에 쓰러질 때의 연출: 피격 색수차, 중간 흔들림, 피격 히트스톱
    void HurtFeedback();
    // 플레이어를 쓰러뜨린다. 폭발은 (explosionX, explosionY) 에 남긴다
    void KillPlayer(float explosionX, float explosionY);

    // WorldRooms.cpp: 문 전환과 잡몹 스폰
    void TryEnterDoor();
    void StepTransition();
    void BeginScroll();
    void CullAndSpawnMobs();
    void SpawnMob(size_t spawnIndex);
    // 지금 방의 기믹을 방 gimmicks 순서로 모두 처음 자리에 띄우고 칸 덮어쓰기를 다시 채운다. 스크립트 모듈이 없으면 스크립트 없이 넣어 제자리에 둔다
    void SpawnGimmicks();
    // 기믹을 모두 지우고 칸 덮어쓰기를 비우며 플레이어가 선 기믹을 잊는다
    void DespawnGimmicks();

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
    framework::ObjectTable<Gimmick> gimmicks_;  // 지금 방의 기믹. 방에 들어올 때 모두 띄우고 나갈 때 모두 지운다
    // 지금 방의 칸 덮어쓰기(행 우선, 방 크기). 값이 있으면 그 칸은 방 칸 대신 그 모양이다. 크기가 지금 방과 다르면 Grid 가 쓰지 않는다
    std::vector<std::optional<framework::TileShape>> tileOverrides_;
    std::vector<Shot> shots_;            // 쏜 순서
    std::vector<EnemyShot> enemyShots_;  // 쏜 순서
    Feedback feedback_;                  // 폭발·불꽃·먼지·잔상·효과음·색수차·흔들림·히트스톱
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
#ifdef LOOM_DEV
    PracticeSettings practice_;
    std::vector<DamageRecord> damageLog_;
    bool includeDevRooms_ = framework::kDevBuild;  // 방을 읽을 때 Dev 레벨을 읽을지(SetIncludeDevRooms)
#else
    static constexpr PracticeSettings kShipPractice{};
    static constexpr bool includeDevRooms_ = framework::kDevBuild;
#endif
    std::vector<uint8_t> bossDefeated_ = {0};  // rooms_ 와 같은 순서. Reset 이 지운다
    uint32_t chipsUnlocked_ = 0;               // 해금한 속성 칩 비트(1 << Element). Reset 이 지운다
    Element equippedChip_ = Element::None;     // 끼운 속성 칩. Reset 이 뺀다
    std::vector<std::vector<uint8_t>> checkpointsActive_;  // rooms_ 와 같은 순서, 방마다 checkpoints 순서. Reset 이 끈다
    int retryCount_ = 0;                                   // KillPlayer 가 센다. Reset 이 0 으로 되돌린다
    CameraRig camera_;  // 로직 카메라와 연출 카메라
    bool jumpWasHeld_ = false;
    bool shotWasHeld_ = false;
    bool attackWasHeld_ = false;
    int64_t tick_ = 0;
    int64_t scriptTicks_ = 0;  // 지난 스크립트 틱 수. 스크립트 틱 동안 Now 가 읽는 값이고, 첫 스크립트 틱에는 0 이다
};

}  // namespace loomzero
