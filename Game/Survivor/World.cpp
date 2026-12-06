#include "World.h"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "Framework/Profiler.h"
#include "Loom/StdLib.h"
#include "Tuning.h"

namespace survivor {

namespace {

constexpr float kPi = 3.14159265358979f;
// 겹친 적이 거의 같은 자리일 때 밀어낼 쪽을 정하는 황금각. 인덱스마다 다른 쪽으로 흩어진다
constexpr float kGoldenAngle = 2.39996323f;
// 격자 한 변의 칸 수 한도. 적이 넓게 흩어지면 칸을 키운다
constexpr int kMaxGridSide = 256;
// 모듈에 있으면 Reset 이 띄우는 런 스크립트. 띄우는 순서가 스크립트 실행 순서다
constexpr std::array<std::string_view, 2> kRunScripts{"Director", "Progression"};
// 넉백 속도(두 축 절댓값 합, 초당 픽셀)가 이보다 작아지면 0 으로 끊는다
constexpr float kKnockbackStop = 0.6f;

float Len(float x, float y) { return std::sqrt(x * x + y * y); }

}  // namespace

World::World() {
    RegisterHost();
    player_.hp = MaxHp();
}

World::~World() = default;

bool World::LoadScripts(const std::filesystem::path& dir, std::string& error) {
    if (!runtime_.LoadDirectory(dir, error, framework::kTickRate)) {
        return false;
    }
    ForgetInstances();
    Reset();
    return true;
}

bool World::LoadSource(std::string_view source, std::string& error) {
    if (!runtime_.LoadSource(source, error, framework::kTickRate)) {
        return false;
    }
    ForgetInstances();
    Reset();
    return true;
}

bool World::LoadUnits(std::span<const loom::SourceUnit> units, std::string& error) {
    if (!runtime_.LoadUnits(units, error, framework::kTickRate)) {
        return false;
    }
    ForgetInstances();
    Reset();
    return true;
}

bool World::ReloadScripts(const std::filesystem::path& dir, std::string& error) {
    if (!runtime_.LoadDirectory(dir, error, framework::kTickRate)) {
        return false;
    }
    ForgetInstances();
    forceNotifyStats_ = true;
    for (Skill& skill : skills_) {
        SpawnSkillScript(skill);
    }
    SpawnRunScripts();
    RebuildEntityTables(true);
    return true;
}

void World::ForgetInstances() {
    // 오브젝트는 두고 옛 스케줄러의 번호 대응만 버린다
    RebuildEntityTables(false);
    for (Skill& skill : skills_) {
        skill.instance = -1;
    }
    runInstances_.clear();
    std::erase_if(hitboxes_, [](const Hitbox& h) { return h.owner >= 0; });
    endedHitboxes_.clear();
    stats_.clear();
    CloseChoice();
}

void World::Reset() {
    if (loom::Scheduler* sched = runtime_.Scheduler()) {
        for (const Skill& skill : skills_) {
            if (skill.instance >= 0) {
                sched->Despawn(skill.instance);
            }
        }
        for (int instance : runInstances_) {
            sched->Despawn(instance);
        }
    }
    enemies_.DespawnAll(runtime_.Scheduler());
    squads_.DespawnAll(runtime_.Scheduler());
    scriptNames_.clear();
    CloseChoice();
    skills_.clear();
    stats_.clear();
    notifiedStats_ = {};
    runInstances_.clear();
    runtime_.ClearRuntimeErrors();
    hitboxes_.clear();
    endedHitboxes_.clear();
    gems_.clear();
    effects_.clear();
    chests_.clear();
    banner_ = {};
    pendingChests_ = 0;
    player_ = {};
    player_.hp = MaxHp();
    pendingLevelUps_ = 0;
    nextEnemyId_ = 1;
    nextHitboxId_ = 1;
    nextSquadId_ = 1;
    kills_ = 0;
    runTicks_ = 0;
    tick_ = 0;
    rng_.Seed(seed_);
    scriptRandom_->Reset();
    SpawnRunScripts();
}

void World::RebuildEntityTables(bool spawnScripts) {
    loom::Scheduler* sched = spawnScripts ? runtime_.Scheduler() : nullptr;
    const loom::Module* module = runtime_.Module();
    auto canSpawn = [&](const std::string& name) { return sched && module && module->FindScript(name) >= 0; };

    std::vector<Squad> squads;
    for (const Squad& squad : squads_) {
        squads.push_back(squad);
    }
    squads_.Clear();
    for (Squad& squad : squads) {
        squad.instance = -1;
        const std::string name = squad.script;
        if (canSpawn(name) && squads_.Spawn(*sched, name, {}, squad) >= 0) {
            continue;
        }
        squads_.Add(std::move(squad));
    }

    std::vector<Enemy> enemies;
    for (const Enemy& enemy : enemies_) {
        enemies.push_back(enemy);
    }
    enemies_.Clear();
    for (Enemy& enemy : enemies) {
        enemy.instance = -1;
        if (enemy.brain == Brain::Scripted) {
            const std::string name = scriptNames_[static_cast<size_t>(enemy.scripted.script)];
            if (canSpawn(name) && enemies_.Spawn(*sched, name, {}, enemy) >= 0) {
                continue;
            }
            if (spawnScripts) {
                enemy.brain = Brain::Swarm;
                enemy.scripted.moveX = 0.0f;
                enemy.scripted.moveY = 0.0f;
            }
        }
        enemies_.Add(std::move(enemy));
    }
}

int World::InternScript(std::string_view name) {
    for (size_t i = 0; i < scriptNames_.size(); ++i) {
        if (scriptNames_[i] == name) {
            return static_cast<int>(i);
        }
    }
    scriptNames_.emplace_back(name);
    return static_cast<int>(scriptNames_.size()) - 1;
}

void World::SpawnRunScripts() {
    loom::Scheduler* sched = runtime_.Scheduler();
    const loom::Module* module = runtime_.Module();
    if (!sched || !module) {
        return;
    }
    for (std::string_view name : kRunScripts) {
        if (module->FindScript(name) >= 0) {
            runInstances_.push_back(sched->SpawnScript(name));
        }
    }
}

void World::SpawnSkillScript(Skill& skill) {
    loom::Scheduler* sched = runtime_.Scheduler();
    skill.instance = sched ? sched->SpawnScript(skill.name) : -1;
}

void World::Send(int instance, std::string_view event, std::span<const loom::Value> args) {
    loom::Scheduler* sched = runtime_.Scheduler();
    if (sched && instance >= 0 && sched->IsAlive(instance)) {
        sched->SendEvent(instance, event, args);
    }
}

void World::SendToSkills(std::string_view event, std::span<const loom::Value> args) {
    for (const Skill& skill : skills_) {
        Send(skill.instance, event, args);
    }
}

bool World::GrantSkill(std::string_view name) {
    for (Skill& skill : skills_) {
        if (skill.name == name) {
            skill.level++;
            const loom::Value level = loom::Value::Int(skill.level);
            Send(skill.instance, "Upgraded", {&level, 1});
            return true;
        }
    }
    const loom::Module* module = runtime_.Module();
    if (!module || module->FindScript(name) < 0) {
        return false;
    }
    skills_.push_back({std::string(name), 1, -1});
    SpawnSkillScript(skills_.back());
    return true;
}

bool World::EvolveSkill(std::string_view from, std::string_view to) {
    const loom::Module* module = runtime_.Module();
    if (!module || module->FindScript(to) < 0 || SkillLevel(to) > 0) {
        return false;
    }
    for (Skill& skill : skills_) {
        if (skill.name != from) {
            continue;
        }
        // 옛 인스턴스의 히트박스·보정치 기여는 틱 끝 정리가 주인 핸들로 걷어 낸다
        if (loom::Scheduler* sched = runtime_.Scheduler(); sched && skill.instance >= 0) {
            sched->Despawn(skill.instance);
        }
        skill.name = std::string(to);
        SpawnSkillScript(skill);
        return true;
    }
    return false;
}

int World::SkillLevel(std::string_view name) const {
    for (const Skill& skill : skills_) {
        if (skill.name == name) {
            return skill.level;
        }
    }
    return 0;
}

void World::Step(const Input& input) {
    ++tick_;
    if (RunOver()) {
        if (input.confirmPressed) {
            Reset();
        }
        return;
    }
    if (choice_.open) {
        StepChoice(input);
        return;
    }
    ++runTicks_;
    MovePlayer(input);
    {
        LOOM_PROFILE_SCOPE("Script");
        const auto scriptStart = std::chrono::steady_clock::now();
        runtime_.Tick();
        lastScriptTickNs_ =
            std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - scriptStart).count();
    }
    {
        LOOM_PROFILE_SCOPE("MoveEnemies");
        MoveEnemies();
    }
    {
        LOOM_PROFILE_SCOPE("EnemyShots");
        EnemyShots();
    }
    {
        LOOM_PROFILE_SCOPE("Hitboxes");
        StepHitboxes();
    }
    {
        LOOM_PROFILE_SCOPE("Contact");
        ContactDamage();
    }
    {
        LOOM_PROFILE_SCOPE("Pickups");
        StepGems();
        StepChests();
    }
    {
        LOOM_PROFILE_SCOPE("Cleanup");
        Cleanup();
    }
}

// ---- 레벨업 선택 화면 ----

namespace {

// options 에서 from 다음(step 방향)의 보이는 선택지. 끝에서 반대쪽 끝으로 돈다. 보이는 것이 없으면 from
int StepVisible(const std::vector<std::string>& options, int from, int step) {
    const int n = static_cast<int>(options.size());
    for (int i = 1; i <= n; ++i) {
        const int index = ((from + step * i) % n + n) % n;
        if (!options[static_cast<size_t>(index)].empty()) {
            return index;
        }
    }
    return from;
}

}  // namespace

void World::StepChoice(const Input& input) {
    if (input.upPressed) {
        choice_.cursor = StepVisible(choice_.options, choice_.cursor, -1);
    }
    if (input.downPressed) {
        choice_.cursor = StepVisible(choice_.options, choice_.cursor, 1);
    }
    if (input.confirmPressed && !choice_.options[static_cast<size_t>(choice_.cursor)].empty()) {
        choice_.answered = true;
        choice_.open = false;
    }
}

uint64_t World::OpenChoice(std::vector<std::string> options) {
    choice_.serial++;
    choice_.open = true;
    choice_.answered = false;
    choice_.options = std::move(options);
    choice_.cursor = StepVisible(choice_.options, -1, 1);
    return choice_.serial;
}

void World::CloseChoice() {
    choice_.open = false;
    choice_.answered = false;
    choice_.serial++;
}

// ---- 플레이어 ----

void World::MovePlayer(const Input& input) {
    float mx = std::clamp(input.moveX, -1.0f, 1.0f);
    float my = std::clamp(input.moveY, -1.0f, 1.0f);
    const float len = Len(mx, my);
    player_.moving = len > 0.01f;
    if (len > 0.01f) {
        player_.aimX = mx / len;
        player_.aimY = my / len;
    }
    // 대각 키 입력(1, 1)도 한 축과 같은 속도로 간다. 아날로그 스틱은 기울인 만큼 느리다
    if (len > 1.0f) {
        mx /= len;
        my /= len;
    }
    const float step = framework::PerTick(MoveSpeed());
    player_.x += mx * step;
    player_.y += my * step;
}

void World::TeleportPlayer(float x, float y) {
    player_.x = x;
    player_.y = y;
}

void World::DamagePlayer(int amount) {
    if (player_.dead || amount <= 0 || godMode_) {
        return;
    }
    player_.hp -= amount;
    player_.invulnTicks = kTuning.invulnTicks;
    const loom::Value damage = loom::Value::Int(amount);
    SendToSkills("PlayerHurt", {&damage, 1});
    if (player_.hp <= 0) {
        player_.hp = 0;
        player_.dead = true;
    }
}

// 맞은 틱 다음부터 invulnTicks 틱 동안은 다시 맞지 않는다
void World::ContactDamage() {
    if (player_.invulnTicks > 0) {
        player_.invulnTicks--;
        return;
    }
    if (player_.dead) {
        return;
    }
    QueryGrid(player_.x, player_.y, kTuning.playerRadius + grid_.maxRadius, queryScratch_);
    for (int index : queryScratch_) {
        if (!enemies_.IsLive(static_cast<size_t>(index))) {
            continue;
        }
        const Enemy& e = enemies_[static_cast<size_t>(index)];
        if (Len(e.x - player_.x, e.y - player_.y) < kTuning.playerRadius + e.radius) {
            DamagePlayer(e.damage);
            return;
        }
    }
}

// ---- 적 ----

namespace {

int ClampKind(int kind) { return std::clamp(kind, 0, static_cast<int>(kEnemyKinds.size()) - 1); }

}  // namespace

Enemy World::MakeEnemy(int kind, float x, float y) {
    const int k = ClampKind(kind);
    const EnemyKindInfo& info = kEnemyKinds[static_cast<size_t>(k)];
    Enemy e;
    e.id = nextEnemyId_++;
    e.kind = k;
    e.x = x;
    e.y = y;
    e.radius = info.radius;
    e.speed = info.speed;
    e.hp = info.hp;
    e.damage = info.damage;
    e.xp = info.xp;
    e.shotCooldown = info.ranged.cooldown;
    return e;
}

int World::SpawnEnemy(int kind, float x, float y) { return enemies_.Add(MakeEnemy(kind, x, y)); }

int World::CreateSquad(std::string_view script, int kind) {
    loom::Scheduler* sched = runtime_.Scheduler();
    if (!sched) {
        return -1;
    }
    Squad squad;
    squad.id = nextSquadId_++;
    squad.script = std::string(script);
    squad.kind = ClampKind(kind);
    squad.centerX = player_.x;
    squad.centerY = player_.y;
    squad.radius = kTuning.spawnRingRadius;
    squad.speed = kEnemyKinds[static_cast<size_t>(squad.kind)].speed;
    const int id = squad.id;
    return squads_.Spawn(*sched, script, {}, std::move(squad)) >= 0 ? id : -1;
}

int World::SpawnSquadMember(int squadId, float x, float y, float slotAngle) {
    const int index = SquadIndex(squadId);
    if (index < 0 || !squads_.IsLive(static_cast<size_t>(index))) {
        return -1;
    }
    Squad& squad = squads_[static_cast<size_t>(index)];
    Enemy e = MakeEnemy(squad.kind, x, y);
    e.brain = Brain::Squad;
    e.squad.id = squadId;
    e.squad.dirX = std::cos(slotAngle);
    e.squad.dirY = std::sin(slotAngle);
    squad.members++;
    return enemies_.Add(std::move(e));
}

int World::SpawnSquad(std::string_view script, int kind, int count) {
    const int n = std::min(count, kTuning.maxEnemies - EnemyCount());
    if (n <= 0) {
        return 0;
    }
    const int id = CreateSquad(script, kind);
    if (id < 0) {
        return 0;
    }
    // 자리 쪽을 띄운 쪽과 같게 두어, 무리 스크립트가 대형을 바꾸기 전에는 띄운 자리에 서 있다
    const float base = rng_.NextFloat() * 2.0f * kPi;
    for (int i = 0; i < n; ++i) {
        const float angle = base + 2.0f * kPi * static_cast<float>(i) / static_cast<float>(n);
        float x = 0.0f;
        float y = 0.0f;
        RingPosition(angle, x, y);
        SpawnSquadMember(id, x, y, angle);
    }
    return n;
}

int World::SpawnScriptedEnemy(std::string_view script, int kind, float x, float y) {
    loom::Scheduler* sched = runtime_.Scheduler();
    if (!sched) {
        return -1;
    }
    Enemy e = MakeEnemy(kind, x, y);
    e.brain = Brain::Scripted;
    e.scripted.script = InternScript(script);
    return enemies_.Spawn(*sched, script, {}, std::move(e));
}

int World::SquadIndex(int id) const {
    size_t lo = 0;
    size_t hi = squads_.Size();
    while (lo < hi) {
        const size_t mid = (lo + hi) / 2;
        if (squads_[mid].id < id) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo < squads_.Size() && squads_[lo].id == id ? static_cast<int>(lo) : -1;
}

int World::SquadCount() const {
    int count = 0;
    for (const Squad& squad : squads_) {
        (void)squad;
        count++;
    }
    return count;
}

void World::CountSquadMembers() {
    for (Squad& squad : squads_) {
        squad.members = 0;
    }
    for (const Enemy& e : enemies_) {
        if (e.brain != Brain::Squad) {
            continue;
        }
        const int index = SquadIndex(e.squad.id);
        if (index >= 0 && squads_.IsLive(static_cast<size_t>(index))) {
            squads_[static_cast<size_t>(index)].members++;
        }
    }
}

int World::EnemyCount() const {
    int count = 0;
    for (const Enemy& e : enemies_) {
        (void)e;
        count++;
    }
    return count;
}

void World::RingPosition(float angle, float& x, float& y) const {
    x = player_.x + std::cos(angle) * kTuning.spawnRingRadius;
    y = player_.y + std::sin(angle) * kTuning.spawnRingRadius;
}

int World::SpawnRing(int kind, int count) {
    const int room = kTuning.maxEnemies - EnemyCount();
    const int n = std::min(count, room);
    if (n <= 0) {
        return 0;
    }
    const float base = rng_.NextFloat() * 2.0f * kPi;
    for (int i = 0; i < n; ++i) {
        const float jitter = (rng_.NextFloat() - 0.5f) * (kPi / static_cast<float>(n));
        float x = 0.0f;
        float y = 0.0f;
        RingPosition(base + 2.0f * kPi * static_cast<float>(i) / static_cast<float>(n) + jitter, x, y);
        SpawnEnemy(kind, x, y);
    }
    return n;
}

const Enemy* World::RandomEnemy(float range) {
    int count = 0;
    for (const Enemy& e : enemies_) {
        if (Len(e.x - player_.x, e.y - player_.y) <= range) {
            count++;
        }
    }
    if (count == 0) {
        return nullptr;
    }
    int target = std::min(count - 1, static_cast<int>(scriptRandom_->NextDouble() * count));
    for (const Enemy& e : enemies_) {
        if (Len(e.x - player_.x, e.y - player_.y) <= range && target-- == 0) {
            return &e;
        }
    }
    return nullptr;
}

const Enemy* World::NearestEnemy(float range) const {
    const Enemy* best = nullptr;
    float bestDist = range;
    for (const Enemy& e : enemies_) {
        const float d = Len(e.x - player_.x, e.y - player_.y);
        if (d <= bestDist) {
            bestDist = d;
            best = &e;
        }
    }
    return best;
}

// 이번 틱 시작 위치로 바라는 이동과 밀어내기를 모두 계산한 뒤 한꺼번에 옮긴다. 그래서 결과가 처리 순서에 기대지 않는다.
// 바라는 이동은 층마다 다르다: 군체는 플레이어 쪽, 무리는 대형 자리 쪽(무리 속도), 개체는 스크립트가 정한 속도 그대로
void World::MoveEnemies() {
    {
        LOOM_PROFILE_SCOPE("Grid");
        BuildGrid();
    }
    // 무리 목표는 이번 틱 스크립트가 정한 값을 무리마다 한 번 풀어 둔다(따라가기면 지금 플레이어 위치)
    squadGoalsScratch_.resize(squads_.Size());
    for (size_t s = 0; s < squads_.Size(); ++s) {
        if (!squads_.IsLive(s)) {
            squadGoalsScratch_[s] = {};
            continue;
        }
        const Squad& q = squads_[s];
        squadGoalsScratch_[s] = {q.follow ? player_.x : q.centerX, q.follow ? player_.y : q.centerY, q.radius, q.speed};
    }
    const size_t n = enemies_.Size();
    stepXScratch_.assign(n, 0.0f);
    stepYScratch_.assign(n, 0.0f);
    auto& goals = squadGoalsScratch_;
    auto& stepX = stepXScratch_;
    auto& stepY = stepYScratch_;
    {
        LOOM_PROFILE_SCOPE("Separation");
        AccumulateSeparation(stepX, stepY);
    }
    for (size_t i = 0; i < n; ++i) {
        if (!enemies_.IsLive(i)) {
            continue;
        }
        const Enemy& e = enemies_[i];
        float sx = 0.0f;
        float sy = 0.0f;
        if (e.brain == Brain::Scripted) {
            sx = framework::PerTick(e.scripted.moveX);
            sy = framework::PerTick(e.scripted.moveY);
        } else {
            float gx = player_.x;
            float gy = player_.y;
            float speed = e.speed;
            // 군체 원거리 적은 플레이어에게서 holdDistance 만큼 떨어진 자리까지만 간다
            float hold = e.brain == Brain::Swarm ? kEnemyKinds[static_cast<size_t>(e.kind)].ranged.holdDistance : 0.0f;
            if (e.brain == Brain::Squad) {
                const int s = SquadIndex(e.squad.id);
                if (s >= 0 && squads_.IsLive(static_cast<size_t>(s))) {
                    const SquadGoal& g = goals[static_cast<size_t>(s)];
                    gx = g.x + e.squad.dirX * g.radius;
                    gy = g.y + e.squad.dirY * g.radius;
                    speed = g.speed;
                }
            }
            const float tx = gx - e.x;
            const float ty = gy - e.y;
            const float dist = Len(tx, ty);
            if (dist > hold && dist > 0.001f) {
                const float move = std::min(framework::PerTick(speed), dist - hold);
                sx = tx / dist * move;
                sy = ty / dist * move;
            }
        }
        stepX[i] += sx + framework::PerTick(e.knockX);
        stepY[i] += sy + framework::PerTick(e.knockY);
    }
    for (size_t i = 0; i < n; ++i) {
        if (!enemies_.IsLive(i)) {
            continue;
        }
        Enemy& e = enemies_[i];
        e.x += stepX[i];
        e.y += stepY[i];
        e.knockX *= kTuning.knockbackDecay;
        e.knockY *= kTuning.knockbackDecay;
        if (std::abs(e.knockX) + std::abs(e.knockY) < kKnockbackStop) {
            e.knockX = 0.0f;
            e.knockY = 0.0f;
        }
        if (e.flashTicks > 0) {
            e.flashTicks--;
        }
        if (e.scripted.warnTicks > 0) {
            e.scripted.warnTicks--;
        }
    }
}

// 스크립트 없는 원거리 적(종류 표 ranged.range > 0)의 쿨타임을 줄이고, 끝났으면 플레이어가 사거리 안일 때 플레이어 쪽으로
// 적 탄을 쏜다. 쿨타임이 끝난 적은 사거리에 들어오는 틱에 바로 쏜다. 테이블 순서로 돌아 탄 번호가 결정적이다
void World::EnemyShots() {
    for (size_t i = 0; i < enemies_.Size(); ++i) {
        if (!enemies_.IsLive(i)) {
            continue;
        }
        Enemy& e = enemies_[i];
        const RangedAttack& r = kEnemyKinds[static_cast<size_t>(e.kind)].ranged;
        if (e.brain == Brain::Scripted || r.range <= 0.0f) {
            continue;
        }
        if (e.shotCooldown > 0) {
            --e.shotCooldown;
        }
        if (e.shotCooldown > 0) {
            continue;
        }
        const float dx = player_.x - e.x;
        const float dy = player_.y - e.y;
        const float dist = Len(dx, dy);
        if (dist > r.range || dist < 0.001f) {
            continue;
        }
        SpawnShot(e.x, e.y, dx / dist * r.shotSpeed, dy / dist * r.shotSpeed, r.shotRadius, r.shotDamage, r.shotTicks,
                  -1, {}, r.shotLook);
        e.shotCooldown = r.cooldown;
    }
}

void World::StepShot(Hitbox& shot) {
    shot.x += framework::PerTick(shot.vx);
    shot.y += framework::PerTick(shot.vy);
    if (!player_.dead && player_.invulnTicks == 0 &&
        Len(shot.x - player_.x, shot.y - player_.y) < shot.radius + kTuning.playerRadius) {
        DamagePlayer(shot.damage);
        shot.dead = true;
        return;
    }
    if (shot.ticks > 0 && --shot.ticks == 0) {
        shot.dead = true;
    }
}

int World::SpawnShot(float x, float y, float vx, float vy, float radius, int damage, int ticks, int owner,
                     loom::ObjectHandle ownerHandle, HitboxLook look) {
    Hitbox h;
    h.id = nextHitboxId_++;
    h.owner = owner;
    h.ownerHandle = ownerHandle;
    h.look = look;
    h.hostile = true;
    h.x = x;
    h.y = y;
    h.vx = vx;
    h.vy = vy;
    h.radius = radius;
    h.damage = damage;
    h.ticks = ticks > 0 ? ticks : -1;
    hitboxes_.push_back(std::move(h));
    return hitboxes_.back().id;
}

void World::ClearRun() {
    if (!player_.dead) {
        player_.cleared = true;
        CloseChoice();
    }
}

void World::KillEnemy(Enemy& enemy, loom::ObjectHandle killer) {
    DropGem(enemy.x, enemy.y, enemy.xp);
    if (kEnemyKinds[static_cast<size_t>(enemy.kind)].chest) {
        chests_.push_back({enemy.x, enemy.y});
    }
    effects_.push_back({enemy.x, enemy.y, enemy.radius, kTuning.deathFxTicks});
    kills_++;
    if (killer.IsValid()) {
        if (loom::Scheduler* sched = runtime_.Scheduler(); sched && sched->IsAlive(killer)) {
            const loom::Value pos = loom::Value::Vec2(enemy.x, enemy.y);
            sched->SendEvent(killer, "Killed", {&pos, 1});
        }
    }
}

// 플레이어에게서 너무 멀어진 적을 플레이어가 가는 쪽 스폰 고리로 옮긴다. 뒤처진 적이 다시 앞에서 나타난다
void World::RelocateFarEnemies() {
    const float aim = std::atan2(player_.aimY, player_.aimX);
    for (Enemy& e : enemies_) {
        if (Len(e.x - player_.x, e.y - player_.y) <= kTuning.relocateDistance) {
            continue;
        }
        RingPosition(aim + (rng_.NextFloat() - 0.5f) * (kPi * 0.5f), e.x, e.y);
        e.knockX = 0.0f;
        e.knockY = 0.0f;
    }
}

// ---- 공간 격자 ----

void World::BuildGrid() {
    Grid& g = grid_;
    g.cols = 0;
    g.rows = 0;
    bool any = false;
    float minX = 0.0f;
    float minY = 0.0f;
    float maxX = 0.0f;
    float maxY = 0.0f;
    for (const Enemy& e : enemies_) {
        if (!any) {
            minX = maxX = e.x;
            minY = maxY = e.y;
            any = true;
            continue;
        }
        minX = std::min(minX, e.x);
        minY = std::min(minY, e.y);
        maxX = std::max(maxX, e.x);
        maxY = std::max(maxY, e.y);
    }
    if (!any) {
        return;
    }
    g.cell = std::max(kTuning.gridCell, std::max(maxX - minX, maxY - minY) / static_cast<float>(kMaxGridSide - 1));
    g.originX = minX;
    g.originY = minY;
    g.cols = static_cast<int>((maxX - minX) / g.cell) + 1;
    g.rows = static_cast<int>((maxY - minY) / g.cell) + 1;
    const size_t cells = static_cast<size_t>(g.cols) * static_cast<size_t>(g.rows);
    g.start.assign(cells + 1, 0);
    auto cellOf = [&g](const Enemy& e) {
        const int cx = std::min(g.cols - 1, static_cast<int>((e.x - g.originX) / g.cell));
        const int cy = std::min(g.rows - 1, static_cast<int>((e.y - g.originY) / g.cell));
        return static_cast<size_t>(cy) * static_cast<size_t>(g.cols) + static_cast<size_t>(cx);
    };
    for (size_t i = 0; i < enemies_.Size(); ++i) {
        if (enemies_.IsLive(i)) {
            g.start[cellOf(enemies_[i]) + 1]++;
        }
    }
    for (size_t c = 0; c < cells; ++c) {
        g.start[c + 1] += g.start[c];
    }
    g.items.assign(static_cast<size_t>(g.start[cells]), 0);
    g.bodies.resize(g.items.size());
    g.maxRadius = 0.0f;
    gridFillScratch_.assign(g.start.begin(), g.start.end() - 1);
    for (size_t i = 0; i < enemies_.Size(); ++i) {
        if (enemies_.IsLive(i)) {
            const Enemy& e = enemies_[i];
            const size_t k = static_cast<size_t>(gridFillScratch_[cellOf(e)]++);
            g.items[k] = static_cast<int>(i);
            g.bodies[k] = {e.x, e.y, e.radius, static_cast<int>(i)};
            g.maxRadius = std::max(g.maxRadius, e.radius);
        }
    }
}

// 칸마다 그 칸의 적을 차례로 두고, 둘레 칸의 bodies 를 칸 순서대로 더한다. 더하는 순서는 위치와 테이블 순서로만 정해진다
void World::AccumulateSeparation(std::vector<float>& pushX, std::vector<float>& pushY) const {
    const Grid& g = grid_;
    const float half = kTuning.separationStrength * 0.5f;
    for (int cy = 0; cy < g.rows; ++cy) {
        for (int cx = 0; cx < g.cols; ++cx) {
            const size_t c = static_cast<size_t>(cy) * static_cast<size_t>(g.cols) + static_cast<size_t>(cx);
            for (int k = g.start[c]; k < g.start[c + 1]; ++k) {
                const GridBody& a = g.bodies[static_cast<size_t>(k)];
                const float reach = a.radius + g.maxRadius;
                const int qx0 = std::max(0, static_cast<int>(std::floor((a.x - reach - g.originX) / g.cell)));
                const int qy0 = std::max(0, static_cast<int>(std::floor((a.y - reach - g.originY) / g.cell)));
                const int qx1 = std::min(g.cols - 1, static_cast<int>(std::floor((a.x + reach - g.originX) / g.cell)));
                const int qy1 = std::min(g.rows - 1, static_cast<int>(std::floor((a.y + reach - g.originY) / g.cell)));
                float sx = 0.0f;
                float sy = 0.0f;
                for (int qy = qy0; qy <= qy1; ++qy) {
                    const size_t row = static_cast<size_t>(qy) * static_cast<size_t>(g.cols);
                    const int b0 = g.start[row + static_cast<size_t>(qx0)];
                    const int b1 = g.start[row + static_cast<size_t>(qx1) + 1];
                    // 한 줄의 칸들은 bodies 에서 이어져 있다
                    for (int m = b0; m < b1; ++m) {
                        const GridBody& o = g.bodies[static_cast<size_t>(m)];
                        if (m == k) {
                            continue;
                        }
                        float ox = a.x - o.x;
                        float oy = a.y - o.y;
                        const float minDist = a.radius + o.radius;
                        const float d2 = ox * ox + oy * oy;
                        if (d2 >= minDist * minDist) {
                            continue;
                        }
                        float d = std::sqrt(d2);
                        if (d < 0.001f) {
                            const float ang = kGoldenAngle * static_cast<float>(a.index);
                            ox = std::cos(ang);
                            oy = std::sin(ang);
                            d = 1.0f;
                        }
                        const float push = (minDist - d) * half;
                        sx += ox / d * push;
                        sy += oy / d * push;
                    }
                }
                pushX[static_cast<size_t>(a.index)] += sx;
                pushY[static_cast<size_t>(a.index)] += sy;
            }
        }
    }
}

void World::QueryGrid(float x, float y, float radius, std::vector<int>& out) const {
    out.clear();
    const Grid& g = grid_;
    if (g.cols == 0) {
        return;
    }
    const int cx0 = std::max(0, static_cast<int>(std::floor((x - radius - g.originX) / g.cell)));
    const int cy0 = std::max(0, static_cast<int>(std::floor((y - radius - g.originY) / g.cell)));
    const int cx1 = std::min(g.cols - 1, static_cast<int>(std::floor((x + radius - g.originX) / g.cell)));
    const int cy1 = std::min(g.rows - 1, static_cast<int>(std::floor((y + radius - g.originY) / g.cell)));
    for (int cy = cy0; cy <= cy1; ++cy) {
        for (int cx = cx0; cx <= cx1; ++cx) {
            const size_t c = static_cast<size_t>(cy) * static_cast<size_t>(g.cols) + static_cast<size_t>(cx);
            for (int k = g.start[c]; k < g.start[c + 1]; ++k) {
                out.push_back(g.items[static_cast<size_t>(k)]);
            }
        }
    }
    std::sort(out.begin(), out.end());
}

// ---- 히트박스 ----

Hitbox* World::FindHitbox(int64_t id) {
    for (Hitbox& h : hitboxes_) {
        if (h.id == id && !h.dead) {
            return &h;
        }
    }
    return nullptr;
}

void World::PlaceAttachedHitbox(Hitbox& h) const {
    if (h.orbit) {
        h.x = player_.x + std::cos(h.orbitAngle) * h.orbitRadius;
        h.y = player_.y + std::sin(h.orbitAngle) * h.orbitRadius;
    } else if (h.follow) {
        h.x = player_.x + h.offsetX;
        h.y = player_.y + h.offsetY;
    }
}

// 히트박스마다 옮기고, 겹친 적을 인덱스 순으로 때리고, 수명을 줄인다. 관통 수를 다 쓰면 그 자리에서 멈춘다
void World::StepHitboxes() {
    BuildGrid();
    loom::Scheduler* sched = runtime_.Scheduler();
    for (Hitbox& h : hitboxes_) {
        if (h.dead) {
            continue;
        }
        if (h.owner >= 0 && (!sched || !sched->IsAlive(h.ownerHandle))) {
            h.dead = true;
            continue;
        }
        if (h.hostile) {
            StepShot(h);
            continue;
        }
        if (h.rehit > 0 && h.hits.size() >= 64) {
            std::erase_if(h.hits, [this](const HitRecord& r) { return r.readyTick <= runTicks_; });
        }
        if (h.orbit) {
            h.orbitAngle += framework::PerTick(h.orbitSpeed);
        } else if (h.follow) {
            h.offsetX += framework::PerTick(h.vx);
            h.offsetY += framework::PerTick(h.vy);
        } else {
            h.x += framework::PerTick(h.vx);
            h.y += framework::PerTick(h.vy);
        }
        PlaceAttachedHitbox(h);
        if (h.damage <= 0) {
            queryScratch_.clear();
        } else {
            QueryGrid(h.x, h.y, h.radius + grid_.maxRadius, queryScratch_);
        }
        for (int index : queryScratch_) {
            const size_t i = static_cast<size_t>(index);
            if (!enemies_.IsLive(i)) {
                continue;
            }
            Enemy& e = enemies_[i];
            if (Len(e.x - h.x, e.y - h.y) >= h.radius + e.radius || !HitEnemy(h, e)) {
                continue;
            }
            if (e.hp <= 0) {
                KillEnemy(e, h.ownerHandle);
                enemies_.Despawn(runtime_.Scheduler(), i);
            }
            if (h.pierce > 0 && --h.pierce == 0) {
                h.dead = true;
                break;
            }
        }
        if (!h.dead && h.ticks > 0 && --h.ticks == 0) {
            h.dead = true;
        }
    }
}

bool World::HitEnemy(Hitbox& h, Enemy& e) {
    auto record = std::find_if(h.hits.begin(), h.hits.end(), [&e](const HitRecord& r) { return r.enemyId == e.id; });
    if (record != h.hits.end()) {
        if (h.rehit <= 0 || runTicks_ < record->readyTick) {
            return false;
        }
        record->readyTick = runTicks_ + h.rehit;
    } else {
        h.hits.push_back({e.id, runTicks_ + h.rehit});
    }
    e.hp -= h.damage;
    e.flashTicks = kTuning.hitFlashTicks;
    if (h.knockback > 0.0f) {
        const float dx = e.x - h.x;
        const float dy = e.y - h.y;
        const float d = Len(dx, dy);
        if (d > 0.001f) {
            e.knockX = dx / d * h.knockback;
            e.knockY = dy / d * h.knockback;
        }
    }
    return true;
}

// ---- 보석·레벨 ----

void World::DropGem(float x, float y, int value) {
    if (value <= 0) {
        return;
    }
    if (static_cast<int>(gems_.size()) < kTuning.maxGems) {
        gems_.push_back({x, y, value, false, 0.0f});
        return;
    }
    // 보석이 너무 많으면 가장 가까운 보석에 합친다
    Gem* nearest = &gems_.front();
    float best = Len(nearest->x - x, nearest->y - y);
    for (Gem& g : gems_) {
        const float d = Len(g.x - x, g.y - y);
        if (d < best) {
            best = d;
            nearest = &g;
        }
    }
    nearest->value += value;
}

void World::StepGems() {
    if (player_.dead) {
        return;
    }
    const float magnet = MagnetRange();
    const float pickup = kTuning.playerRadius + kTuning.gemRadius;
    for (Gem& g : gems_) {
        float dx = player_.x - g.x;
        float dy = player_.y - g.y;
        float d = Len(dx, dy);
        if (!g.attracted && d <= magnet) {
            g.attracted = true;
        }
        if (g.attracted) {
            g.speed = std::min(g.speed + framework::PerTick(kTuning.gemAccel), kTuning.gemMaxSpeed);
            const float step = framework::PerTick(g.speed);
            if (d <= step) {
                g.x = player_.x;
                g.y = player_.y;
                d = 0.0f;
            } else {
                g.x += dx / d * step;
                g.y += dy / d * step;
                d -= step;
            }
        }
        if (d <= pickup) {
            AddXp(g.value);
            g.value = 0;
        }
    }
    std::erase_if(gems_, [](const Gem& g) { return g.value == 0; });
}

void World::AddXp(int amount) {
    player_.xp += amount;
    for (int need = XpToNext(); player_.xp >= need; need = XpToNext()) {
        player_.xp -= need;
        player_.level++;
        pendingLevelUps_++;
    }
}

void World::StepChests() {
    if (player_.dead) {
        return;
    }
    const size_t before = chests_.size();
    std::erase_if(chests_, [this](const Chest& c) {
        return Len(c.x - player_.x, c.y - player_.y) <= kTuning.chestPickupRadius;
    });
    pendingChests_ += static_cast<int>(before - chests_.size());
}

int World::XpToNext() const { return kTuning.xpBase + kTuning.xpGrowth * (player_.level - 1); }

// ---- 보정치 ----

int World::StatTotal(Stat stat) const {
    int total = 0;
    for (const StatContribution& c : stats_) {
        if (c.stat == stat) {
            total += c.value;
        }
    }
    return total;
}

int World::MaxHp() const { return kTuning.playerMaxHp + StatTotal(Stat::MaxHp); }

float World::MoveSpeed() const {
    return kTuning.playerSpeed * static_cast<float>(100 + StatTotal(Stat::Speed)) / 100.0f;
}

float World::MagnetRange() const {
    return kTuning.magnetRadius * static_cast<float>(100 + StatTotal(Stat::Magnet)) / 100.0f;
}

// 합이 바뀌었으면 최대 체력이 늘어난 만큼 체력을 채우고 모든 스킬에 StatsChanged 를 보낸다
void World::NotifyStatsIfChanged() {
    std::array<int, kStatCount> now{};
    for (int s = 0; s < kStatCount; ++s) {
        now[static_cast<size_t>(s)] = StatTotal(static_cast<Stat>(s));
    }
    if (now == notifiedStats_ && !forceNotifyStats_) {
        return;
    }
    forceNotifyStats_ = false;
    const size_t maxHp = static_cast<size_t>(Stat::MaxHp);
    const int hpGain = now[maxHp] - notifiedStats_[maxHp];
    if (hpGain > 0 && !player_.dead) {
        player_.hp += hpGain;
    }
    player_.hp = std::min(player_.hp, MaxHp());
    notifiedStats_ = now;
    SendToSkills("StatsChanged");
}

// ---- 틱 끝 정리 ----

void World::Cleanup() {
    enemies_.Compact();
    // 구성원이 모두 쓰러진 무리는 스크립트와 함께 없앤다
    CountSquadMembers();
    for (size_t i = 0; i < squads_.Size(); ++i) {
        if (squads_.IsLive(i) && squads_[i].members == 0) {
            squads_.Despawn(runtime_.Scheduler(), i);
        }
    }
    squads_.Compact();
    // 주인이 없어진 히트박스와 보정치 기여를 버린다. 번호는 다시 쓰이므로 세대까지 담은 핸들로 본다
    const loom::Scheduler* sched = runtime_.Scheduler();
    auto ended = [sched](const Hitbox& h) {
        return h.dead || (h.owner >= 0 && (!sched || !sched->IsAlive(h.ownerHandle)));
    };
    endedHitboxes_.clear();
    for (const Hitbox& h : hitboxes_) {
        if (ended(h)) {
            endedHitboxes_.push_back({h.id, h.x, h.y});
        }
    }
    std::erase_if(hitboxes_, ended);
    std::erase_if(stats_, [sched](const StatContribution& c) { return !sched || !sched->IsAlive(c.owner); });
    for (Effect& fx : effects_) {
        fx.ticks--;
    }
    std::erase_if(effects_, [](const Effect& fx) { return fx.ticks <= 0; });
    if (banner_.ticks > 0) {
        banner_.ticks--;
    }
    RelocateFarEnemies();
    NotifyStatsIfChanged();
}

}  // namespace survivor
