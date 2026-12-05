#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Framework/ObjectTable.h"
#include "Loom/ScriptRuntime.h"

namespace loom {
class StandardRandom;
}

namespace survivor {

inline constexpr int kTickRate = 60;
inline constexpr int kVirtualWidth = 320;
inline constexpr int kVirtualHeight = 180;
inline constexpr int kHudHeight = 12;

// 적. 테이블(framework::ObjectTable)에 넣는 값이다. 군체 적은 스크립트 없이(Add) 넣는다
struct Enemy {
    int instance = -1;
    int id = 0;    // 런 안에서 겹치지 않는 번호. 히트박스의 재타격 기록이 이것으로 적을 가리킨다(Compact 가 인덱스를 바꾼다)
    int kind = 0;  // kEnemyKinds 인덱스
    float x = 0.0f;  // 가운데(픽셀)
    float y = 0.0f;
    float radius = 0.0f;
    float speed = 0.0f;  // 플레이어를 쫓는 속도(틱당 픽셀)
    float knockX = 0.0f;  // 넉백 속도. 틱마다 knockbackDecay 배로 줄어든다
    float knockY = 0.0f;
    int hp = 0;
    int damage = 0;
    int xp = 0;
    int flashTicks = 0;  // 맞고 번쩍이는 남은 틱(그리기용)
};

// 히트박스 모양. 그리기만 다르고 판정은 모두 원이다. 호스트 enum HitboxLook 의 멤버다
enum class HitboxLook { Bolt, Blade, Aura, Flame, Slash, Count };

// 히트박스가 어느 적을 언제 다시 때릴 수 있는지
struct HitRecord {
    int enemyId = 0;
    int64_t readyTick = 0;  // 이 틱부터 다시 때린다. 재타격 간격이 0 이면 다시 때리지 않는다
};

// 스킬이 띄우는 판정 원. 스크립트 없는 호스트 오브젝트이고, 띄운 스크립트 인스턴스(owner)가 없어지면 함께 지운다
struct Hitbox {
    int id = 0;      // 런 안에서 겹치지 않는 번호. 스크립트가 이 번호로 가리킨다
    int owner = -1;  // 띄운 스크립트 인스턴스. 없으면 -1
    loom::ObjectHandle ownerHandle;  // owner 의 세대까지 담은 핸들. 번호를 다시 쓴 새 인스턴스와 가린다
    HitboxLook look = HitboxLook::Bolt;
    float x = 0.0f;  // 가운데(월드 픽셀). 따라가기·궤도면 매 틱 플레이어 기준으로 다시 정한다
    float y = 0.0f;
    float vx = 0.0f;  // 틱당 픽셀. 따라가기면 오프셋을 옮긴다
    float vy = 0.0f;
    float radius = 0.0f;
    int damage = 0;
    int ticks = -1;   // 남은 틱. -1 이면 지울 때까지 산다
    int pierce = -1;  // 남은 맞힐 수. -1 이면 끝이 없다
    int rehit = 0;    // 같은 적을 다시 때리기까지의 틱. 0 이면 적마다 한 번
    float knockback = 0.0f;  // 맞은 적을 히트박스 가운데 반대쪽으로 미는 속도
    bool follow = false;     // 켜면 offset 이 플레이어 기준 위치다
    float offsetX = 0.0f;
    float offsetY = 0.0f;
    bool orbit = false;      // 켜면 플레이어 둘레를 orbitRadius 반지름으로 틱마다 orbitSpeed 라디안씩 돈다
    float orbitRadius = 0.0f;
    float orbitAngle = 0.0f;
    float orbitSpeed = 0.0f;
    bool dead = false;  // 지울 표시. 틱 끝에 걷어 낸다
    std::vector<HitRecord> hits;
};

// 경험치 보석
struct Gem {
    float x = 0.0f;
    float y = 0.0f;
    int value = 0;
    bool attracted = false;  // 한 번 자석 범위에 들면 줍힐 때까지 끌려온다
    float speed = 0.0f;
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

// 플레이어가 가진 스킬. 레벨은 호스트가 갖고 스크립트 인스턴스는 그 이름의 스크립트다
struct Skill {
    std::string name;
    int level = 0;
    int instance = -1;
};

// 레벨업 선택 화면. 떠 있는 동안 월드와 스크립트가 멈춘다
struct Choice {
    bool open = false;
    uint64_t serial = 0;               // 열 때마다 늘린다. 기다리는 쪽이 자기 질문인지 가린다
    std::vector<std::string> options;  // 빈 문자열은 숨긴 선택지. 줄바꿈 앞은 제목, 뒤는 설명이다
    int cursor = 0;
    bool answered = false;
};

struct Player {
    float x = 0.0f;  // 가운데(월드 픽셀)
    float y = 0.0f;
    float aimX = 1.0f;  // 마지막으로 움직인 쪽(단위 벡터)
    float aimY = 0.0f;
    int hp = 0;
    int invulnTicks = 0;
    int level = 1;
    int xp = 0;  // 이번 레벨에서 모은 경험치
    bool dead = false;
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

    // 스크립트를 컴파일해 바꾸고 처음 상태로 되돌린다. 실패하면 돌던 모듈·상태를 그대로 둔다
    bool LoadScripts(const std::filesystem::path& dir, std::string& error);
    bool LoadSource(std::string_view source, std::string& error);
    // 핫 리로드. 플레이어·적·보석·스킬 레벨은 두고 스크립트 인스턴스만 새 모듈로 다시 띄운다
    bool ReloadScripts(const std::filesystem::path& dir, std::string& error);

    // 처음 상태로 되돌린다: 적·히트박스·보석·스킬을 비우고 두 난수를 처음 상태로 돌린 뒤 런 스크립트(Director·Progression)를 띄운다
    void Reset();
    // 다음 Reset 부터 쓰는 월드 난수 시드
    void SetSeed(uint64_t seed) { seed_ = seed; }
    // 한 틱. 쓰러져 있거나 선택 화면이 떠 있으면 그 입력만 처리한다
    void Step(const Input& input);

    // 테스트·벤치용
    int SpawnEnemy(int kind, float x, float y);
    void TeleportPlayer(float x, float y);
    bool GrantSkill(std::string_view name);
    void AddXp(int amount);
    void DamagePlayer(int amount);

    const Player& PlayerState() const { return player_; }
    const framework::ObjectTable<Enemy>& Enemies() const { return enemies_; }
    int EnemyCount() const;
    const std::vector<Hitbox>& Hitboxes() const { return hitboxes_; }
    const std::vector<Gem>& Gems() const { return gems_; }
    const std::vector<Effect>& Effects() const { return effects_; }
    const std::vector<Skill>& Skills() const { return skills_; }
    int SkillLevel(std::string_view name) const;
    const Choice& CurrentChoice() const { return choice_; }
    int PendingLevelUps() const { return pendingLevelUps_; }
    int XpToNext() const;
    int StatTotal(Stat stat) const;
    int MaxHp() const;
    float MoveSpeed() const;
    float MagnetRange() const;
    int Kills() const { return kills_; }
    int64_t RunTicks() const { return runTicks_; }
    int64_t TickCount() const { return tick_; }
    loom::Host& Host() { return runtime_.Host(); }
    loom::Scheduler* ScriptScheduler() { return runtime_.Scheduler(); }
    const std::vector<loom::Diagnostic>& RuntimeErrors() const { return runtime_.RuntimeErrors(); }

private:
    // 공간 격자. 칸마다 적 인덱스를 테이블 순서대로 담는다(계수 정렬)
    struct Grid {
        float originX = 0.0f;
        float originY = 0.0f;
        float cell = 32.0f;
        int cols = 0;
        int rows = 0;
        std::vector<int> start;    // 칸 c 의 인덱스는 items[start[c] .. start[c + 1])
        std::vector<int> items;
    };

    struct StatContribution {
        loom::ObjectHandle owner;
        Stat stat = Stat::Might;
        int value = 0;
    };

    void RegisterHost();
    // 모듈을 바꾼 뒤 부른다. 새 스케줄러는 인스턴스 번호를 처음부터 매기므로 옛 번호를 Despawn 없이 버린다
    void ForgetInstances();
    void SpawnRunScripts();
    void SpawnSkillScript(Skill& skill);
    void Send(int instance, std::string_view event, std::span<const loom::Value> args = {});
    void SendToSkills(std::string_view event, std::span<const loom::Value> args = {});

    void StepChoice(const Input& input);
    uint64_t OpenChoice(std::vector<std::string> options);
    void CloseChoice();
    void MovePlayer(const Input& input);
    void MoveEnemies();
    void StepHitboxes();
    void PlaceAttachedHitbox(Hitbox& hitbox) const;
    bool HitEnemy(Hitbox& hitbox, Enemy& enemy);
    void KillEnemy(Enemy& enemy, int killer);
    void ContactDamage();
    void StepGems();
    void DropGem(float x, float y, int value);
    void Cleanup();
    void RelocateFarEnemies();
    void RemoveOwnerState(int owner);
    void NotifyStatsIfChanged();

    void BuildGrid();
    // 원과 겹칠 수 있는 칸의 적 인덱스를 오름차순으로 out 에 담는다
    void QueryGrid(float x, float y, float radius, std::vector<int>& out) const;
    void RingPosition(float angle, float& x, float& y) const;
    float NextRandom();  // [0, 1)
    Hitbox* FindHitbox(int64_t id);
    const Enemy* NearestEnemy(float range) const;
    int SpawnRing(int kind, int count);

    loom::ScriptRuntime runtime_;
    std::shared_ptr<loom::StandardRandom> scriptRandom_;
    uint64_t seed_ = 1;
    uint64_t rng_ = 1;
    Player player_;
    framework::ObjectTable<Enemy> enemies_;
    std::vector<Hitbox> hitboxes_;  // 띄운 순서
    std::vector<Gem> gems_;
    std::vector<Effect> effects_;
    std::vector<Skill> skills_;     // 얻은 순서
    std::vector<StatContribution> stats_;
    std::array<int, kStatCount> notifiedStats_{};  // 스킬에 StatsChanged 로 알린 마지막 합
    std::vector<int> runInstances_;  // Director·Progression
    Choice choice_;
    Grid grid_;
    mutable std::vector<int> queryScratch_;
    int pendingLevelUps_ = 0;
    int nextEnemyId_ = 1;
    int nextHitboxId_ = 1;
    int kills_ = 0;
    int64_t runTicks_ = 0;
    int64_t tick_ = 0;
};

}  // namespace survivor
