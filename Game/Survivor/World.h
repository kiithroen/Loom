#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Framework/ChoicePrompt.h"
#include "Framework/ObjectTable.h"
#include "Framework/ScriptSlot.h"
#include "Framework/WorldSpace.h"
#include "Loom/RuntimeTools.h"
#include "Loom/ScriptRuntime.h"
#include "Loom/StdLib.h"
#include "Tuning.h"

namespace loom {
class StandardRandom;
}

namespace survivor {

// 위치·속도·시간 단위는 Docs/framework.md "월드 좌표와 틱" 규약이다(월드 픽셀, 가운데 기준, px/s, 틱). 틱 레이트는 framework::kTickRate 다
inline constexpr int kVirtualWidth = 320;
inline constexpr int kVirtualHeight = 180;
inline constexpr int kHudHeight = 12;

// 적의 이번 틱 움직임을 누가 정하는지. 히트박스 판정·밀어내기·보석은 층과 상관없이 같은 코드가 맡는다
enum class Brain : uint8_t {
    Swarm,     // C++ 이 종류 표대로 플레이어를 쫓는다. 스크립트 없음
    Squad,     // 무리 스크립트가 정한 무리 목표(가운데·반지름·속도)로 C++ 이 몬다. 스크립트 없음
    Scripted,  // 적마다 붙은 스크립트가 SetMove 로 속도를 정한다
};

// 무리 층 적이 속한 무리와 대형 안 자리
struct SquadSlot {
    int id = 0;          // 속한 무리의 id
    float dirX = 1.0f;   // 무리 가운데에서 본 이 적의 자리 쪽(단위 벡터)
    float dirY = 0.0f;
};

// 개체 층 적의 스크립트와 그 스크립트가 정한 이동
struct ScriptedMove {
    int script = -1;     // 스크립트 이름(World::scriptNames_ 인덱스). 핫 리로드 때 이 이름으로 다시 띄운다
    float moveX = 0.0f;  // SetMove 로 정한 속도(초당 픽셀). 다시 정할 때까지 그대로 간다
    float moveY = 0.0f;
    int warnTicks = 0;   // Telegraph 로 건 예고의 남은 틱(그리기용)
};

// 적. 테이블(framework::ObjectTable)에 넣는 값이다. 군체·무리 적은 스크립트 없이(Add), 개체 적은 스크립트와 함께(Spawn) 넣는다.
// 층별 필드는 하위 구조체로 묶는다. 그 층이 아니면 기본값 그대로다
struct Enemy {
    int instance = -1;
    int id = 0;    // 런 안에서 겹치지 않는 번호. 히트박스의 재타격 기록이 이것으로 적을 가리킨다(Compact 가 인덱스를 바꾼다)
    int kind = 0;  // kEnemyKinds 인덱스
    float x = 0.0f;  // 가운데(픽셀)
    float y = 0.0f;
    float radius = 0.0f;
    float speed = 0.0f;  // 플레이어를 쫓는 속도(초당 픽셀)
    float knockX = 0.0f;  // 넉백 속도(초당 픽셀). 틱마다 knockbackDecay 배로 줄어든다
    float knockY = 0.0f;
    int hp = 0;
    int damage = 0;
    int xp = 0;
    int flashTicks = 0;  // 맞고 번쩍이는 남은 틱(그리기용)
    int shotCooldown = 0;  // 종류 표 원거리 공격(ranged)까지 남은 틱. 스크립트 없는 적만 쓴다
    int attackPoseTicks = 0;
    Brain brain = Brain::Swarm;
    SquadSlot squad;
    ScriptedMove scripted;
};

// 무리. 무리 스크립트 하나가 무리 목표를 정하고, C++ 이 구성원을 저마다 대형 자리로 몬다.
// 구성원 자리 = 가운데 + (slotX, slotY) × radius. 구성원이 모두 쓰러지면 틱 끝에 스크립트와 함께 없앤다
struct Squad {
    int instance = -1;
    int id = 0;  // 런 안에서 겹치지 않는 번호. 늘어나는 순서로 테이블에 들어가므로 테이블 안에서 정렬되어 있다
    std::string script;
    int kind = 0;
    float centerX = 0.0f;
    float centerY = 0.0f;
    bool follow = true;   // 켜면 가운데가 매 틱 플레이어 위치다
    float radius = 0.0f;  // 대형 반지름(픽셀)
    float speed = 0.0f;   // 구성원이 자리로 가는 속도(초당 픽셀)
    int members = 0;      // 살아 있는 구성원 수. 띄울 때 늘리고 틱 끝에 다시 센다
};

// 히트박스가 어느 적을 언제 다시 때릴 수 있는지
struct HitRecord {
    int enemyId = 0;
    int64_t readyTick = 0;  // 이 틱부터 다시 때린다. 재타격 간격이 0 이면 다시 때리지 않는다
};

// 스킬이 띄우는 판정 원. 스크립트 없는 호스트 오브젝트이고, 띄운 스크립트 인스턴스(owner)가 없어지면 함께 지운다.
// 적 탄(hostile)은 적 대신 플레이어를 판정하고, 맞히면 사라진다
struct Hitbox {
    int id = 0;      // 런 안에서 겹치지 않는 번호. 스크립트가 이 번호로 가리킨다
    int owner = -1;  // 띄운 스크립트 인스턴스. 없으면 -1
    loom::ObjectHandle ownerHandle;  // owner 의 세대까지 담은 핸들. 번호를 다시 쓴 새 인스턴스와 가린다
    HitboxLook look = HitboxLook::Bolt;
    float x = 0.0f;  // 가운데(월드 픽셀). 따라가기·궤도면 매 틱 플레이어 기준으로 다시 정한다
    float y = 0.0f;
    float vx = 0.0f;  // 초당 픽셀. 따라가기면 오프셋을 옮긴다
    float vy = 0.0f;
    float radius = 0.0f;
    int damage = 0;   // 0 이하면 적을 판정하지 않는다(날아가는 병처럼 보이기만 하는 것)
    int ticks = -1;   // 남은 틱. -1 이면 지울 때까지 산다
    int pierce = -1;  // 남은 맞힐 수. -1 이면 끝이 없다
    int rehit = 0;    // 같은 적을 다시 때리기까지의 틱. 0 이면 적마다 한 번
    float knockback = 0.0f;  // 맞은 적을 히트박스 가운데 반대쪽으로 미는 속도(초당 픽셀)
    bool follow = false;     // 켜면 offset 이 플레이어 기준 위치다
    float offsetX = 0.0f;
    float offsetY = 0.0f;
    bool orbit = false;      // 켜면 플레이어 둘레를 orbitRadius 반지름으로 orbitSpeed(초당 라디안)로 돈다
    float orbitRadius = 0.0f;
    float orbitAngle = 0.0f;
    float orbitSpeed = 0.0f;
    bool hostile = false;  // 켜면 적 탄이다
    bool dead = false;  // 지울 표시. 틱 끝에 걷어 낸다
    std::vector<HitRecord> hits;
};

// 보물 상자. 플레이어가 닿으면 밀린 상자 수를 늘리고, 여는 일은 레벨업 스크립트가 한다
struct Chest {
    float x = 0.0f;
    float y = 0.0f;
};

// 화면 가운데에 잠깐 띄우는 알림(Announce)
struct Banner {
    std::string text;
    int ticks = 0;  // 남은 틱. 0 이면 없다
};

// 경험치 보석
struct Gem {
    float x = 0.0f;
    float y = 0.0f;
    int value = 0;
    bool attracted = false;  // 한 번 자석 범위에 들면 줍힐 때까지 끌려온다
    float speed = 0.0f;      // 끌려오는 속도(초당 픽셀)
};

// 그리기 전용 효과(쓰러진 자리)
struct Effect {
    float x = 0.0f;
    float y = 0.0f;
    float radius = 0.0f;
    int ticks = 0;  // 남은 틱
};

// 보정치. 호스트 enum Stat 의 멤버다. 값은 백분율 보너스(MaxHp 는 더하는 체력)다
enum class Stat { Might, Haste, Area, Speed, Magnet, MaxHp, Count };
inline constexpr int kStatCount = static_cast<int>(Stat::Count);

// 스킬 스크립트가 제 수치에 적용하는 보정치(Common.loom 의 Damage·Cooldown·Area). 이 합이 바뀔 때만 스킬에 StatsChanged 를 보낸다.
// 나머지(Speed·Magnet·MaxHp)는 C++ 이 직접 적용하므로 스킬을 다시 시작시키지 않는다
inline constexpr bool IsSkillStat(Stat stat) { return stat == Stat::Might || stat == Stat::Haste || stat == Stat::Area; }

// 플레이어가 가진 스킬. 레벨은 호스트가 갖고 스크립트 인스턴스는 그 이름의 스크립트다
struct Skill {
    std::string name;
    int level = 0;
    framework::ScriptSlot script;
};

struct Player {
    float x = 0.0f;  // 가운데(월드 픽셀)
    float y = 0.0f;
    float aimX = 1.0f;  // 마지막으로 움직인 쪽(단위 벡터)
    float aimY = 0.0f;
    int hp = 0;
    int invulnTicks = 0;
    int level = 1;
    bool moving = false;  // 이번 틱에 이동 입력이 있었다(걷기 애니메이션용)
    int xp = 0;  // 이번 레벨에서 모은 경험치
    bool dead = false;
    bool cleared = false;  // 런 스크립트가 ClearRun 으로 끝낸 런
};

// 한 틱의 입력. ...Pressed 는 누른 틱에만 참이다
struct Input {
    float moveX = 0.0f;  // -1 ~ 1
    float moveY = 0.0f;
    bool upPressed = false;
    bool downPressed = false;
    bool confirmPressed = false;
};

// 서바이버 샘플의 헤드리스 시뮬레이션. 플레이어 이동·피격, 적 이동·밀어내기, 히트박스 판정, 보석·레벨과 레벨업 선택 화면을 맡고,
// 스킬·웨이브·레벨업 후보는 .loom 스크립트가 호스트 동사로 정한다
class World {
public:
    World();
    ~World();

    // LoadScripts·ReloadScripts 가 스크립트 폴더 위에 얹을 모드 스크립트 폴더(framework::ModScriptDirs, ScriptRuntime::LoadDirectory 의 mods)
    void SetScriptMods(std::vector<std::filesystem::path> mods) { scriptMods_ = std::move(mods); }
    // dir 의 스크립트를 read 로 읽어 컴파일해 바꾸고 처음 상태로 되돌린다. 실패하면 돌던 모듈·상태를 그대로 둔다
    bool LoadScripts(const std::filesystem::path& dir, std::string& error, loom::FolderReader read = loom::ReadFolderFiles);
    bool LoadSource(std::string_view source, std::string& error);
    // 핫 리로드. 플레이어·적·보석·스킬 레벨은 두고 스크립트 인스턴스만 새 모듈로 다시 띄운다
    bool ReloadScripts(const std::filesystem::path& dir, std::string& error,
                       loom::FolderReader read = loom::ReadFolderFiles);

    // 처음 상태로 되돌린다: 적·히트박스·보석·스킬을 비우고 두 난수를 시드로 맞춘 뒤 런 스크립트(Director·Progression)를 띄운다
    void Reset();
    // 다음 Reset 부터 쓰는 시드. 월드 난수와 스크립트 난수(RandomInt 등)가 모두 이 시드에서 정해진다
    void SetSeed(uint64_t seed) { seed_ = seed; }
    // 한 틱. 런이 끝났거나(쓰러짐·클리어) 선택 화면이 떠 있으면 그 입력만 처리한다. 끝난 런은 확정 입력으로 Reset 한다
    void Step(const Input& input);

    // 테스트·벤치용. 띄운 적의 테이블 인덱스를 돌려준다(실패하면 -1)
    int SpawnEnemy(int kind, float x, float y);
    // 그 이름의 무리 스크립트를 띄우고 무리 id 를 돌려준다. 스크립트가 없으면 -1. 구성원은 SpawnSquadMember 로 넣는다
    // (구성원 없이 틱 끝을 맞으면 없어진다)
    int CreateSquad(std::string_view script, int kind);
    int SpawnSquadMember(int squadId, float x, float y, float slotAngle);
    // 플레이어 둘레 스폰 고리에 구성원을 고르게 띄운 무리 하나. 띄운 구성원 수(적 상한을 넘지 않는다)
    int SpawnSquad(std::string_view script, int kind, int count);
    int SpawnScriptedEnemy(std::string_view script, int kind, float x, float y);
    // 켜면 플레이어가 피해를 받지 않는다(벤치용)
    void SetGodMode(bool on) { godMode_ = on; }
    void TeleportPlayer(float x, float y);
    bool GrantSkill(std::string_view name);
    // 가진 스킬 from 을 스크립트 to 로 갈아 끼운다(진화). 레벨은 그대로 두고 옛 인스턴스와 그 히트박스는 없앤다.
    // from 이 없거나, to 를 이미 가졌거나, 모듈에 to 가 없으면 거짓
    bool EvolveSkill(std::string_view from, std::string_view to);
    void AddXp(int amount);
    void DamagePlayer(int amount);
    // 런을 클리어로 끝낸다. 결과 화면으로 넘어가고 월드는 멈춘다
    void ClearRun();
    // (x, y) 에서 속도 (vx, vy)(초당 픽셀)로 가는 적 탄. 띄운 히트박스 번호를 돌려준다. owner 가 없어지면 함께 지운다(-1 이면 주인 없음)
    int SpawnShot(float x, float y, float vx, float vy, float radius, int damage, int ticks, int owner = -1,
                  loom::ObjectHandle ownerHandle = {}, HitboxLook look = HitboxLook::Shot);

    const Player& PlayerState() const { return player_; }
    const framework::ObjectTable<Enemy>& Enemies() const { return enemies_; }
    int EnemyCount() const;
    const framework::ObjectTable<Squad>& Squads() const { return squads_; }
    int SquadCount() const;
    const std::vector<Hitbox>& Hitboxes() const { return hitboxes_; }
    const std::vector<Gem>& Gems() const { return gems_; }
    const std::vector<Effect>& Effects() const { return effects_; }
    const std::vector<Chest>& Chests() const { return chests_; }
    int PendingChests() const { return pendingChests_; }
    const Banner& CurrentBanner() const { return banner_; }
    bool RunOver() const { return player_.dead || player_.cleared; }
    const std::vector<Skill>& Skills() const { return skills_; }
    int SkillLevel(std::string_view name) const;
    // 레벨업 선택 화면(WaitChooseSkill). 선택지의 줄바꿈 앞은 제목, 뒤는 설명이다
    const framework::ChoicePrompt& CurrentChoice() const { return choice_; }
    int PendingLevelUps() const { return pendingLevelUps_; }
    int XpToNext() const;
    int StatTotal(Stat stat) const;
    int MaxHp() const;
    float MoveSpeed() const;  // 초당 픽셀
    float MagnetRange() const;
    int Kills() const { return kills_; }
    int64_t RunTicks() const { return runTicks_; }
    int64_t TickCount() const { return tick_; }
    // 지난 Step 의 스크립트 틱(ScriptRuntime::Tick)에 걸린 벽시계 시간. 벤치 출력용이고 시뮬레이션은 쓰지 않는다
    int64_t LastScriptTickNs() const { return lastScriptTickNs_; }
    loom::Host& Host() { return runtime_.Host(); }
    loom::Scheduler* ScriptScheduler() { return runtime_.Scheduler(); }
    const std::vector<loom::Diagnostic>& RuntimeErrors() const { return runtime_.RuntimeErrors(); }
    // 런타임 오류가 생길 때마다 한 번씩 부른다(로그용)
    void SetRuntimeErrorSink(std::function<void(const loom::Diagnostic&)> sink) { runtime_.SetRuntimeErrorSink(std::move(sink)); }

private:
    // 밀어내기가 읽는 적의 뜨거운 값만 모은 사본. 격자를 만들 때 칸 순서로 채운다
    struct GridBody {
        float x = 0.0f;
        float y = 0.0f;
        float radius = 0.0f;
        int index = 0;  // enemies_ 인덱스
    };

    // 공간 격자. 칸마다 적 인덱스를 테이블 순서대로 담는다(계수 정렬). bodies 는 items 와 같은 순서다
    struct Grid {
        float originX = 0.0f;
        float originY = 0.0f;
        float cell = 32.0f;
        int cols = 0;
        int rows = 0;
        float maxRadius = 0.0f;    // 격자에 든 적 반지름의 최댓값. 겹침 조회 반경을 이것으로 잡는다
        std::vector<int> start;    // 칸 c 의 인덱스는 items[start[c] .. start[c + 1])
        std::vector<int> items;
        std::vector<GridBody> bodies;
    };

    // 지난 틱 끝에 지운 히트박스의 마지막 자리. WaitHitboxEnd 가 다음 틱에 읽는다
    struct EndedHitbox {
        int id = 0;
        float x = 0.0f;
        float y = 0.0f;
    };

    struct StatContribution {
        loom::ObjectHandle owner;
        Stat stat = Stat::Might;
        int value = 0;
    };

    void RegisterHost();
    // 모듈을 바꾼 뒤 부른다. 새 스케줄러는 인스턴스 번호를 처음부터 매기므로 옛 번호를 Despawn 없이 버린다
    void ForgetInstances();
    // 무리·적 테이블을 넣은 순서대로 다시 채운다. spawnScripts 면 무리와 개체 적의 스크립트를 새 모듈로 다시 띄우고,
    // 아니면 스크립트 없이 넣는다. 개체 적의 스크립트가 새 모듈에 없으면 군체로 내린다
    void RebuildEntityTables(bool spawnScripts);
    int InternScript(std::string_view name);
    // 무리 id 의 테이블 인덱스(비운 칸 포함). 없으면 -1. id 가 테이블 안에서 늘어나는 순서라 이분 탐색한다
    int SquadIndex(int id) const;
    void CountSquadMembers();
    void SpawnRunScripts();
    void SpawnSkillScript(Skill& skill);
    void SendToSkills(std::string_view event, std::span<const loom::Value> args = {});

    void StepChoice(const Input& input);
    uint64_t OpenChoice(std::vector<std::string> options);
    void CloseChoice();
    void MovePlayer(const Input& input);
    Enemy MakeEnemy(int kind, float x, float y);
    void MoveEnemies();
    void EnemyShots();
    void StepHitboxes();
    void PlaceAttachedHitbox(Hitbox& hitbox) const;
    bool HitEnemy(Hitbox& hitbox, Enemy& enemy);
    void KillEnemy(Enemy& enemy, loom::ObjectHandle killer);
    void ContactDamage();
    void StepGems();
    void StepChests();
    void DropGem(float x, float y, int value);
    // 적 탄을 옮기고 플레이어와 겹치면 피해를 주고 지운다. 무적이면 지나간다
    void StepShot(Hitbox& shot);
    void Cleanup();
    void RelocateFarEnemies();
    void NotifyStatsIfChanged();

    void BuildGrid();
    // 원과 겹칠 수 있는 칸의 적 인덱스를 오름차순으로 out 에 담는다
    void QueryGrid(float x, float y, float radius, std::vector<int>& out) const;
    // 겹친 적끼리 밀어내는 이동을 push 에 더한다(인덱스별). 격자를 칸 순서로 돌며 bodies 만 읽는다
    void AccumulateSeparation(std::vector<float>& pushX, std::vector<float>& pushY) const;
    void RingPosition(float angle, float& x, float& y) const;
    Hitbox* FindHitbox(int64_t id);
    const Enemy* NearestEnemy(float range) const;
    // 범위 안 적 가운데 하나를 표준 라이브러리 난수로 고른다(테이블 순서로 센다). 없으면 nullptr
    const Enemy* RandomEnemy(float range);
    int SpawnRing(int kind, int count);

    loom::ScriptRuntime runtime_;
    std::vector<std::filesystem::path> scriptMods_;
    std::shared_ptr<loom::StandardRandom> scriptRandom_;
    uint64_t seed_ = 1;
    loom::StandardRandom rng_{1};  // 월드 난수. C++ 이 정하는 스폰 위치에만 쓴다(스크립트 난수와 따로 둔다)
    Player player_;
    framework::ObjectTable<Enemy> enemies_;
    framework::ObjectTable<Squad> squads_;
    std::vector<std::string> scriptNames_;  // 개체 적의 스크립트 이름. Enemy::script 가 가리킨다
    std::vector<Hitbox> hitboxes_;  // 띄운 순서
    std::vector<EndedHitbox> endedHitboxes_;
    std::vector<Gem> gems_;
    std::vector<Effect> effects_;
    std::vector<Chest> chests_;
    Banner banner_;
    std::vector<Skill> skills_;     // 얻은 순서
    std::vector<StatContribution> stats_;
    std::array<int, kStatCount> notifiedStats_{};  // 지난 틱 끝에 본 보정치 합. 최대 체력 채우기와 StatsChanged 판단의 기준이다
    bool forceNotifyStats_ = false;  // 핫 리로드 뒤 첫 틱 끝에는 합이 그대로여도 StatsChanged 를 보낸다
    std::vector<int> runInstances_;  // Director·Progression
    framework::ChoicePrompt choice_;  // 떠 있는 동안 월드와 스크립트가 멈춘다
    Grid grid_;
    mutable std::vector<int> queryScratch_;
    struct SquadGoal {
        float x = 0.0f;
        float y = 0.0f;
        float radius = 0.0f;
        float speed = 0.0f;
    };
    std::vector<SquadGoal> squadGoalsScratch_;
    std::vector<float> stepXScratch_;
    std::vector<float> stepYScratch_;
    std::vector<int> gridFillScratch_;
    int pendingLevelUps_ = 0;
    int pendingChests_ = 0;
    int nextEnemyId_ = 1;
    int nextHitboxId_ = 1;
    int nextSquadId_ = 1;
    bool godMode_ = false;
    bool bossSpawned_ = false;
    int64_t lastScriptTickNs_ = 0;
    int kills_ = 0;
    int64_t runTicks_ = 0;
    int64_t tick_ = 0;
};

}  // namespace survivor
