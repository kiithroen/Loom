// 서바이버 샘플 헤드리스 테스트. 기대값은 Game/Survivor/Tuning.h 의 튜닝 값으로 계산하고, 시간은 틱 수로 잰다.
// 호스트 원시 기능은 테스트가 쓴 짧은 스크립트로, 스킬은 Game/Survivor/Scripts 의 실제 스크립트로 확인한다

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "Game/Survivor/Tuning.h"
#include "Game/Survivor/World.h"
#include "TestSupport.h"

namespace {

using survivor::Enemy;
using survivor::Hitbox;
using survivor::HitboxLook;
using survivor::Input;
using survivor::kEnemyKinds;
using survivor::kTuning;
using survivor::Stat;
using survivor::World;

constexpr int kBat = 0;
constexpr int kBrute = 2;
constexpr float kTolerance = 0.01f;

const fs::path& ScriptDir() {
    static const fs::path dir = fs::path(LOOM_SURVIVOR_DIR) / "Scripts";
    return dir;
}

// 실제 스크립트 파일 몇 개를 이어 붙인 소스. 함수·레코드·스크립트는 모두 맨 바깥 선언이라 이어 붙여도 된다
std::string GameScripts(std::initializer_list<std::string_view> names) {
    std::string source;
    for (std::string_view name : names) {
        source += ReadAll(ScriptDir() / (std::string(name) + ".loom"));
        source += "\n";
    }
    return source;
}

// 시작할 때 스킬 하나를 주는 레벨업 스크립트. 웨이브가 없어 적은 테스트가 띄운 것뿐이다
std::string GrantOnStart(std::string_view skill) {
    return "script Progression { initial state Run { enter { GrantSkill(\"" + std::string(skill) + "\"); } } }\n";
}

bool Load(World& world, const std::string& source, std::string& reason) {
    std::string error;
    if (!world.LoadSource(source, error)) {
        reason = "스크립트 컴파일 실패: " + error;
        return false;
    }
    return true;
}

bool NoRuntimeErrors(const World& world, std::string& reason) {
    if (!world.RuntimeErrors().empty()) {
        reason = "런타임 오류: " + world.RuntimeErrors().front().message;
        return false;
    }
    return true;
}

void StepIdle(World& world, int ticks) {
    for (int i = 0; i < ticks; ++i) {
        world.Step({});
    }
}

const Enemy* FindEnemy(const World& world, int id) {
    for (const Enemy& e : world.Enemies()) {
        if (e.id == id) {
            return &e;
        }
    }
    return nullptr;
}

std::vector<const Hitbox*> HitboxesOf(const World& world, HitboxLook look) {
    std::vector<const Hitbox*> out;
    for (const Hitbox& h : world.Hitboxes()) {
        if (h.look == look) {
            out.push_back(&h);
        }
    }
    return out;
}

// 원을 그리며 걷고 선택 화면이 뜨면 바로 첫 선택지를 고르는 봇. 쓰러지면 confirm 으로 다시 시작한다
Input CircleBot(const World& world, int tick) {
    Input in;
    const float t = static_cast<float>(tick) * 0.01f;
    in.moveX = std::cos(t);
    in.moveY = std::sin(t);
    in.confirmPressed = world.CurrentChoice().open || world.PlayerState().dead;
    return in;
}

constexpr std::string_view kIdleScript = "script Idle { initial state S { } }\n";

bool RunPlayerMoveTest(std::string& reason) {
    World world;
    if (!Load(world, std::string(kIdleScript), reason)) {
        return false;
    }
    constexpr int kTicks = 30;
    Input right;
    right.moveX = 1.0f;
    for (int i = 0; i < kTicks; ++i) {
        world.Step(right);
    }
    const float expected = kTuning.playerSpeed * kTicks;
    if (std::abs(world.PlayerState().x - expected) > kTolerance || world.PlayerState().y != 0.0f) {
        reason = "오른쪽 이동 거리가 다르다: " + std::to_string(world.PlayerState().x);
        return false;
    }
    // 대각 키 입력도 한 틱에 playerSpeed 만큼만 간다
    Input diagonal;
    diagonal.moveX = -1.0f;
    diagonal.moveY = 1.0f;
    const float x0 = world.PlayerState().x;
    const float y0 = world.PlayerState().y;
    world.Step(diagonal);
    const float moved = std::hypot(world.PlayerState().x - x0, world.PlayerState().y - y0);
    if (std::abs(moved - kTuning.playerSpeed) > kTolerance) {
        reason = "대각 이동 속도가 다르다: " + std::to_string(moved);
        return false;
    }
    const float inv = 1.0f / std::sqrt(2.0f);
    if (std::abs(world.PlayerState().aimX + inv) > kTolerance || std::abs(world.PlayerState().aimY - inv) > kTolerance) {
        reason = "바라보는 쪽이 마지막 이동 쪽이 아니다";
        return false;
    }
    return true;
}

bool RunEnemyChaseTest(std::string& reason) {
    World world;
    if (!Load(world, std::string(kIdleScript), reason)) {
        return false;
    }
    constexpr float kStart = 100.0f;
    constexpr int kTicks = 40;
    world.SpawnEnemy(kBat, kStart, 0.0f);
    StepIdle(world, kTicks);
    const Enemy& bat = *world.Enemies().begin();
    const float expected = kStart - kEnemyKinds[kBat].speed * kTicks;
    if (std::abs(bat.x - expected) > kTolerance || std::abs(bat.y) > kTolerance) {
        reason = "추적 거리가 다르다: " + std::to_string(bat.x) + " (기대 " + std::to_string(expected) + ")";
        return false;
    }
    return true;
}

bool RunSeparationTest(std::string& reason) {
    // 같은 자리에 겹친 적 셋이 밀려나 흩어진다. 같은 입력이면 두 월드의 결과가 같다
    auto run = [](World& world) {
        world.SpawnEnemy(kBrute, 150.0f, 0.0f);
        world.SpawnEnemy(kBrute, 150.0f, 0.0f);
        world.SpawnEnemy(kBrute, 150.0f, 0.0f);
        StepIdle(world, 60);
    };
    World a;
    World b;
    if (!Load(a, std::string(kIdleScript), reason) || !Load(b, std::string(kIdleScript), reason)) {
        return false;
    }
    run(a);
    run(b);
    std::vector<const Enemy*> ea;
    for (const Enemy& e : a.Enemies()) {
        ea.push_back(&e);
    }
    const float minDist = kEnemyKinds[kBrute].radius * 2.0f;
    for (size_t i = 0; i < ea.size(); ++i) {
        for (size_t j = i + 1; j < ea.size(); ++j) {
            const float d = std::hypot(ea[i]->x - ea[j]->x, ea[i]->y - ea[j]->y);
            if (d < minDist * 0.8f) {
                reason = "겹친 적이 흩어지지 않았다: " + std::to_string(d);
                return false;
            }
        }
    }
    auto ia = a.Enemies().begin();
    for (const Enemy& e : b.Enemies()) {
        if (e.x != (*ia).x || e.y != (*ia).y) {
            reason = "같은 입력인데 결과가 다르다";
            return false;
        }
        ++ia;
    }
    return true;
}

bool RunContactDamageTest(std::string& reason) {
    World world;
    if (!Load(world, std::string(kIdleScript), reason)) {
        return false;
    }
    world.SpawnEnemy(kBrute, 0.0f, 0.0f);
    world.Step({});
    const int damage = kEnemyKinds[kBrute].damage;
    if (world.PlayerState().hp != kTuning.playerMaxHp - damage) {
        reason = "겹친 적의 피해를 받지 않았다";
        return false;
    }
    // 무적 틱 동안은 다시 맞지 않고, 끝나면 다시 맞는다
    StepIdle(world, kTuning.invulnTicks);
    if (world.PlayerState().hp != kTuning.playerMaxHp - damage) {
        reason = "무적 틱 안에 다시 맞았다";
        return false;
    }
    world.Step({});
    if (world.PlayerState().hp != kTuning.playerMaxHp - damage * 2) {
        reason = "무적이 끝난 뒤 다시 맞지 않았다";
        return false;
    }
    world.DamagePlayer(kTuning.playerMaxHp);
    if (!world.PlayerState().dead || world.PlayerState().hp != 0) {
        reason = "체력이 다해도 쓰러지지 않았다";
        return false;
    }
    Input confirm;
    confirm.confirmPressed = true;
    world.Step(confirm);
    if (world.PlayerState().dead || world.PlayerState().hp != kTuning.playerMaxHp || world.EnemyCount() != 0) {
        reason = "쓰러진 뒤 확인을 눌러도 처음부터 시작하지 않았다";
        return false;
    }
    return true;
}

bool RunHitboxPierceTest(std::string& reason) {
    // 오른쪽으로 가는 관통 2 히트박스가 한 줄로 선 적 셋 중 앞의 둘만 때리고 사라진다
    constexpr std::string_view kSource = R"(
script Shooter
{
    initial state S
    {
        enter
        {
            int h = SpawnHitbox(HitboxLook.Bolt, vec2(20.0, 0.0), 2.0, 1, 0);
            SetHitboxVelocity(h, vec2(2.0, 0.0));
            SetHitboxPierce(h, 2);
        }
    }
}
script Progression { initial state S { enter { GrantSkill("Shooter"); } } }
)";
    World world;
    if (!Load(world, std::string(kSource), reason)) {
        return false;
    }
    world.TeleportPlayer(0.0f, -200.0f);
    const int a = world.Enemies()[world.SpawnEnemy(kBrute, 60.0f, 0.0f)].id;
    const int b = world.Enemies()[world.SpawnEnemy(kBrute, 90.0f, 0.0f)].id;
    const int c = world.Enemies()[world.SpawnEnemy(kBrute, 120.0f, 0.0f)].id;
    StepIdle(world, 90);
    const int full = kEnemyKinds[kBrute].hp;
    if (FindEnemy(world, a)->hp != full - 1 || FindEnemy(world, b)->hp != full - 1 || FindEnemy(world, c)->hp != full) {
        reason = "관통 수대로 때리지 않았다";
        return false;
    }
    if (!world.Hitboxes().empty()) {
        reason = "관통 수를 다 쓴 히트박스가 남았다";
        return false;
    }
    return NoRuntimeErrors(world, reason);
}

bool RunHitboxRehitTest(std::string& reason) {
    // 지울 때까지 사는 원이 같은 적을 재타격 간격마다 때린다
    constexpr std::string_view kSource = R"(
script Zone
{
    initial state S
    {
        enter
        {
            int h = SpawnHitbox(HitboxLook.Aura, vec2(100.0, 0.0), 30.0, 1, 0);
            SetHitboxRehit(h, 10);
        }
    }
}
script Progression { initial state S { enter { GrantSkill("Zone"); } } }
)";
    World world;
    if (!Load(world, std::string(kSource), reason)) {
        return false;
    }
    // 적이 재배치 거리 안에 남도록 플레이어를 둔다
    world.TeleportPlayer(0.0f, -250.0f);
    const int id = world.Enemies()[world.SpawnEnemy(kBrute, 100.0f, 0.0f)].id;
    // 첫 틱에 스크립트가 원을 띄우고 같은 틱에 때린다. 그 뒤 10틱마다 한 번
    StepIdle(world, 31);
    const int hits = kEnemyKinds[kBrute].hp - FindEnemy(world, id)->hp;
    if (hits != 4) {
        reason = "재타격 횟수가 다르다: " + std::to_string(hits);
        return false;
    }
    return NoRuntimeErrors(world, reason);
}

bool RunHitboxDeferTest(std::string& reason) {
    // 상태를 나가면 defer 가 히트박스를 지운다
    constexpr std::string_view kSource = R"(
script Holder
{
    initial state Hold
    {
        enter
        {
            int h = SpawnHitbox(HitboxLook.Blade, PlayerPos, 4.0, 1, 0);
            defer RemoveHitbox(h);
            while (true) { wait 60; }
        }
    }
    state Idle { }
    on Upgraded(int level) { go Idle; }
}
script Progression { initial state S { enter { GrantSkill("Holder"); } } }
)";
    World world;
    if (!Load(world, std::string(kSource), reason)) {
        return false;
    }
    StepIdle(world, 3);
    if (world.Hitboxes().size() != 1) {
        reason = "히트박스가 하나 떠 있지 않다";
        return false;
    }
    world.GrantSkill("Holder");
    StepIdle(world, 2);
    if (!world.Hitboxes().empty()) {
        reason = "상태를 나가도 히트박스가 남았다";
        return false;
    }
    return NoRuntimeErrors(world, reason);
}

bool RunKillDropsGemTest(std::string& reason) {
    // 히트박스로 적을 쓰러뜨리면 보석이 떨어지고, 주인 스크립트가 Killed 를 받아 그 자리에 불을 띄운다
    constexpr std::string_view kSource = R"(
script Killer
{
    initial state S
    {
        enter { SpawnHitbox(HitboxLook.Bolt, vec2(60.0, 0.0), 4.0, 999, 0); }
        on Killed(vec2 pos) { SpawnHitbox(HitboxLook.Flame, pos, 8.0, 0, 30); }
    }
}
script Progression { initial state S { enter { GrantSkill("Killer"); } } }
)";
    World world;
    if (!Load(world, std::string(kSource), reason)) {
        return false;
    }
    // 보석이 자석 범위 밖에 남게 플레이어를 멀리 둔다
    world.TeleportPlayer(0.0f, -200.0f);
    world.SpawnEnemy(kBat, 60.0f, 0.0f);
    StepIdle(world, 3);
    if (world.Kills() != 1 || world.EnemyCount() != 0) {
        reason = "적이 쓰러지지 않았다";
        return false;
    }
    if (world.Gems().size() != 1 || world.Gems()[0].value != kEnemyKinds[kBat].xp) {
        reason = "종류의 경험치만큼 보석이 떨어지지 않았다";
        return false;
    }
    const std::vector<const Hitbox*> flames = HitboxesOf(world, HitboxLook::Flame);
    if (flames.size() != 1 || std::abs(flames[0]->x - world.Gems()[0].x) > kTolerance ||
        std::abs(flames[0]->y - world.Gems()[0].y) > kTolerance) {
        reason = "Killed 이벤트로 쓰러진 자리에 불이 뜨지 않았다";
        return false;
    }
    return NoRuntimeErrors(world, reason);
}

bool RunGemMagnetLevelTest(std::string& reason) {
    World world;
    if (!Load(world, std::string(kIdleScript), reason)) {
        return false;
    }
    // 레벨 계산: 필요량을 넘긴 만큼은 다음 레벨로 넘어가고, 레벨마다 밀린 레벨업이 하나씩 쌓인다
    const int need1 = world.XpToNext();
    const int need2 = need1 + kTuning.xpGrowth;
    world.AddXp(need1 + need2 + 1);
    if (world.PlayerState().level != 3 || world.PlayerState().xp != 1 || world.PendingLevelUps() != 2) {
        reason = "경험치 넘김·레벨 계산이 다르다";
        return false;
    }
    if (world.XpToNext() != kTuning.xpBase + kTuning.xpGrowth * 2) {
        reason = "다음 레벨 필요량이 식과 다르다";
        return false;
    }
    return true;
}

bool RunGemPickupTest(std::string& reason) {
    // 자석 범위 안에서 쓰러진 적의 보석이 끌려와 경험치가 된다
    constexpr std::string_view kSource = R"(
script Killer
{
    initial state S { enter { SpawnHitbox(HitboxLook.Bolt, vec2(20.0, 0.0), 4.0, 999, 0); } }
}
script Progression { initial state S { enter { GrantSkill("Killer"); } } }
)";
    World world;
    if (!Load(world, std::string(kSource), reason)) {
        return false;
    }
    world.SpawnEnemy(kBat, 20.0f, 0.0f);
    StepIdle(world, 60);
    if (!world.Gems().empty() || world.PlayerState().xp != kEnemyKinds[kBat].xp) {
        reason = "보석이 끌려와 경험치가 되지 않았다";
        return false;
    }
    return NoRuntimeErrors(world, reason);
}

bool RunLevelUpChoiceTest(std::string& reason) {
    // 선택 화면이 떠 있는 동안 월드가 멈추고, 숨긴 선택지를 건너뛰어 고른 번호가 스크립트로 돌아간다
    constexpr std::string_view kSource = R"(
script SkillA { initial state S { } }
script SkillC { initial state S { } }
script Progression
{
    initial state S
    {
        enter
        {
            wait until PendingLevelUps > 0;
            int pick = WaitChooseSkill("A\nfirst", "", "C\nthird");
            GrantSkill(pick == 2 ? "SkillC" : "SkillA");
            ConsumeLevelUp();
        }
    }
}
)";
    World world;
    if (!Load(world, std::string(kSource), reason)) {
        return false;
    }
    const int enemy = world.Enemies()[world.SpawnEnemy(kBat, 100.0f, 0.0f)].id;
    world.AddXp(world.XpToNext());
    world.Step({});
    const survivor::Choice& choice = world.CurrentChoice();
    if (!choice.open || choice.options.size() != 3 || choice.cursor != 0) {
        reason = "선택 화면이 첫 선택지에 커서를 두고 뜨지 않았다";
        return false;
    }
    const float enemyX = FindEnemy(world, enemy)->x;
    const int64_t runTicks = world.RunTicks();
    Input down;
    down.downPressed = true;
    world.Step(down);
    StepIdle(world, 10);
    if (choice.cursor != 2) {
        reason = "숨긴 선택지를 건너뛰지 않았다";
        return false;
    }
    if (FindEnemy(world, enemy)->x != enemyX || world.RunTicks() != runTicks) {
        reason = "선택 화면이 떠 있는데 월드가 움직였다";
        return false;
    }
    Input confirm;
    confirm.confirmPressed = true;
    world.Step(confirm);
    if (choice.open) {
        reason = "확인을 눌러도 선택 화면이 닫히지 않았다";
        return false;
    }
    world.Step({});
    if (world.SkillLevel("SkillC") != 1 || world.SkillLevel("SkillA") != 0 || world.PendingLevelUps() != 0) {
        reason = "고른 번호가 스크립트로 돌아가지 않았다";
        return false;
    }
    return NoRuntimeErrors(world, reason);
}

bool RunSkillEventsTest(std::string& reason) {
    // Level 은 부른 스킬의 레벨이고, 다시 주면 Upgraded 가 가며, 보정치 합이 바뀌면 모든 스킬이 StatsChanged 를 받는다
    constexpr std::string_view kSource = R"(
script Grower
{
    initial state S
    {
        enter { SetStat(Stat.Speed, Level); }
        on Upgraded(int level) { SetStat(Stat.Area, level * 10); }
    }
}
script Listener
{
    int _seen = 0;
    initial state S
    {
        on StatsChanged { _seen++; SetStat(Stat.Magnet, _seen); }
    }
}
script Progression { initial state S { enter { GrantSkill("Grower"); GrantSkill("Listener"); } } }
)";
    World world;
    if (!Load(world, std::string(kSource), reason)) {
        return false;
    }
    StepIdle(world, 3);
    if (world.SkillLevel("Grower") != 1 || world.StatTotal(Stat::Speed) != 1) {
        reason = "Level 이 스킬 레벨이 아니다";
        return false;
    }
    world.GrantSkill("Grower");
    StepIdle(world, 3);
    if (world.SkillLevel("Grower") != 2 || world.StatTotal(Stat::Area) != 20) {
        reason = "다시 준 스킬이 Upgraded 를 받지 않았다";
        return false;
    }
    if (world.StatTotal(Stat::Magnet) < 1) {
        reason = "보정치가 바뀌었는데 StatsChanged 가 가지 않았다";
        return false;
    }
    return NoRuntimeErrors(world, reason);
}

bool RunBoltKillsTest(std::string& reason) {
    World world;
    if (!Load(world, GameScripts({"Common", "Bolt"}) + GrantOnStart("Bolt"), reason)) {
        return false;
    }
    world.SpawnEnemy(kBat, 60.0f, 0.0f);
    for (int i = 0; i < 180 && world.Kills() == 0; ++i) {
        world.Step({});
    }
    if (world.Kills() != 1) {
        reason = "마법탄이 가까운 적을 쓰러뜨리지 않았다";
        return false;
    }
    return NoRuntimeErrors(world, reason);
}

bool RunOrbitUpgradeTest(std::string& reason) {
    World world;
    if (!Load(world, GameScripts({"Common", "Orbit"}) + GrantOnStart("Orbit"), reason)) {
        return false;
    }
    StepIdle(world, 3);
    std::vector<const Hitbox*> blades = HitboxesOf(world, HitboxLook::Blade);
    if (blades.empty()) {
        reason = "칼날이 뜨지 않았다";
        return false;
    }
    // 칼날은 모두 플레이어에게서 같은 거리에 있다
    const float r0 = std::hypot(blades[0]->x - world.PlayerState().x, blades[0]->y - world.PlayerState().y);
    int oldMaxId = 0;
    for (const Hitbox* b : blades) {
        const float r = std::hypot(b->x - world.PlayerState().x, b->y - world.PlayerState().y);
        if (r0 <= 0.0f || std::abs(r - r0) > kTolerance) {
            reason = "칼날이 궤도에 있지 않다";
            return false;
        }
        oldMaxId = std::max(oldMaxId, b->id);
    }
    const size_t level1 = blades.size();
    // 레벨업하면 상태를 다시 시작하며 defer 가 옛 칼날을 지우고 새 칼날을 띄운다
    world.GrantSkill("Orbit");
    StepIdle(world, 2);
    blades = HitboxesOf(world, HitboxLook::Blade);
    if (blades.size() < level1) {
        reason = "레벨업 뒤 칼날이 줄었다";
        return false;
    }
    for (const Hitbox* b : blades) {
        if (b->id <= oldMaxId) {
            reason = "레벨업 뒤 옛 칼날이 남았다";
            return false;
        }
    }
    return NoRuntimeErrors(world, reason);
}

bool RunAuraFollowsTest(std::string& reason) {
    World world;
    if (!Load(world, GameScripts({"Common", "Aura"}) + GrantOnStart("Aura"), reason)) {
        return false;
    }
    Input right;
    right.moveX = 1.0f;
    for (int i = 0; i < 20; ++i) {
        world.Step(right);
    }
    const std::vector<const Hitbox*> auras = HitboxesOf(world, HitboxLook::Aura);
    if (auras.size() != 1 || std::abs(auras[0]->x - world.PlayerState().x) > kTolerance ||
        std::abs(auras[0]->y - world.PlayerState().y) > kTolerance) {
        reason = "오라가 플레이어를 따라가지 않는다";
        return false;
    }
    return NoRuntimeErrors(world, reason);
}

bool RunPassiveStatTest(std::string& reason) {
    World world;
    if (!Load(world, GameScripts({"Common", "Passives"}) + GrantOnStart("Might"), reason)) {
        return false;
    }
    StepIdle(world, 2);
    const int level1 = world.StatTotal(Stat::Might);
    if (level1 <= 0) {
        reason = "패시브가 보정치를 걸지 않았다";
        return false;
    }
    // 레벨만큼 곱해 덮어쓰므로 다시 들어와도 두 번 걸리지 않는다
    world.GrantSkill("Might");
    StepIdle(world, 2);
    if (world.StatTotal(Stat::Might) != level1 * 2) {
        reason = "레벨 2 보정치가 레벨 1 의 두 배가 아니다: " + std::to_string(world.StatTotal(Stat::Might));
        return false;
    }
    return NoRuntimeErrors(world, reason);
}

bool LoadGame(World& world, std::string& reason) {
    std::string error;
    world.SetSeed(7);
    if (!world.LoadScripts(ScriptDir(), error)) {
        reason = "게임 스크립트 로드 실패: " + error;
        return false;
    }
    return true;
}

bool RunGameScriptsTest(std::string& reason) {
    // 실제 스크립트로 2분 남짓 돌린다. 웨이브가 적을 띄우고, 레벨이 오르고, 고른 스킬이 늘어나야 한다
    World world;
    if (!LoadGame(world, reason)) {
        return false;
    }
    int maxLevel = 1;
    size_t maxSkills = 0;
    int maxEnemies = 0;
    int kills = 0;
    for (int tick = 0; tick < 125 * survivor::kTickRate; ++tick) {
        world.Step(CircleBot(world, tick));
        maxLevel = std::max(maxLevel, world.PlayerState().level);
        maxSkills = std::max(maxSkills, world.Skills().size());
        maxEnemies = std::max(maxEnemies, world.EnemyCount());
        kills = std::max(kills, world.Kills());
        if (!world.RuntimeErrors().empty()) {
            break;
        }
    }
    if (!NoRuntimeErrors(world, reason)) {
        return false;
    }
    if (maxEnemies == 0 || kills == 0 || maxLevel < 3 || maxSkills < 2) {
        reason = "적 " + std::to_string(maxEnemies) + ", 처치 " + std::to_string(kills) + ", 레벨 " +
                 std::to_string(maxLevel) + ", 스킬 " + std::to_string(maxSkills);
        return false;
    }
    return true;
}

bool RunReloadKeepsProgressTest(std::string& reason) {
    World world;
    if (!LoadGame(world, reason)) {
        return false;
    }
    for (int tick = 0; tick < 40 * survivor::kTickRate; ++tick) {
        world.Step(CircleBot(world, tick));
    }
    const std::vector<survivor::Skill> before = world.Skills();
    const int enemies = world.EnemyCount();
    const int level = world.PlayerState().level;
    std::string error;
    if (!world.ReloadScripts(ScriptDir(), error)) {
        reason = "핫 리로드 실패: " + error;
        return false;
    }
    world.Step({});
    if (world.Skills().size() != before.size() || world.PlayerState().level != level) {
        reason = "핫 리로드가 진행을 버렸다";
        return false;
    }
    for (size_t i = 0; i < before.size(); ++i) {
        if (world.Skills()[i].name != before[i].name || world.Skills()[i].level != before[i].level ||
            world.Skills()[i].instance < 0) {
            reason = "핫 리로드 뒤 스킬 " + before[i].name + " 의 레벨이 바뀌었거나 인스턴스가 없다";
            return false;
        }
    }
    if (world.EnemyCount() < enemies) {
        reason = "핫 리로드가 적을 지웠다";
        return false;
    }
    for (int tick = 0; tick < 5 * survivor::kTickRate; ++tick) {
        world.Step(CircleBot(world, tick));
    }
    return NoRuntimeErrors(world, reason);
}

bool RunDeterminismTest(std::string& reason) {
    World a;
    World b;
    if (!LoadGame(a, reason) || !LoadGame(b, reason)) {
        return false;
    }
    for (int tick = 0; tick < 30 * survivor::kTickRate; ++tick) {
        a.Step(CircleBot(a, tick));
        b.Step(CircleBot(b, tick));
    }
    double sumA = 0.0;
    double sumB = 0.0;
    for (const Enemy& e : a.Enemies()) {
        sumA += e.x * 3.0 + e.y;
    }
    for (const Enemy& e : b.Enemies()) {
        sumB += e.x * 3.0 + e.y;
    }
    if (a.EnemyCount() != b.EnemyCount() || a.Kills() != b.Kills() || a.PlayerState().xp != b.PlayerState().xp ||
        a.Hitboxes().size() != b.Hitboxes().size() || sumA != sumB) {
        reason = "같은 시드·입력인데 결과가 다르다";
        return false;
    }
    return NoRuntimeErrors(a, reason);
}

}  // namespace

void RunSurvivorTests(int& passed, int& failed) {
    RunTest("Survivor/player_move", RunPlayerMoveTest, passed, failed);
    RunTest("Survivor/enemy_chase", RunEnemyChaseTest, passed, failed);
    RunTest("Survivor/separation", RunSeparationTest, passed, failed);
    RunTest("Survivor/contact_damage", RunContactDamageTest, passed, failed);
    RunTest("Survivor/hitbox_pierce", RunHitboxPierceTest, passed, failed);
    RunTest("Survivor/hitbox_rehit", RunHitboxRehitTest, passed, failed);
    RunTest("Survivor/hitbox_defer", RunHitboxDeferTest, passed, failed);
    RunTest("Survivor/kill_drops_gem", RunKillDropsGemTest, passed, failed);
    RunTest("Survivor/xp_level", RunGemMagnetLevelTest, passed, failed);
    RunTest("Survivor/gem_pickup", RunGemPickupTest, passed, failed);
    RunTest("Survivor/level_up_choice", RunLevelUpChoiceTest, passed, failed);
    RunTest("Survivor/skill_events", RunSkillEventsTest, passed, failed);
    RunTest("Survivor/bolt_kills", RunBoltKillsTest, passed, failed);
    RunTest("Survivor/orbit_upgrade", RunOrbitUpgradeTest, passed, failed);
    RunTest("Survivor/aura_follows", RunAuraFollowsTest, passed, failed);
    RunTest("Survivor/passive_stat", RunPassiveStatTest, passed, failed);
    RunTest("Survivor/game_scripts", RunGameScriptsTest, passed, failed);
    RunTest("Survivor/reload_keeps_progress", RunReloadKeepsProgressTest, passed, failed);
    RunTest("Survivor/determinism", RunDeterminismTest, passed, failed);
}
