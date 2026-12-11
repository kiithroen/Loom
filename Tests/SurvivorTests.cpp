// 서바이버 샘플 헤드리스 테스트. 기대값은 Game/Survivor/Tuning.h 의 튜닝 값으로 계산하고, 시간은 틱 수로 잰다.
// 속도는 초당(Docs/framework.md "월드 좌표와 틱")이라 한 틱 이동 거리는 framework::PerTick 으로 바꿔 계산한다.
// 호스트 원시 기능은 테스트가 쓴 짧은 스크립트로, 스킬은 Game/Survivor/Scripts 의 실제 스크립트로 확인한다

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "Framework/WorldSpace.h"
#include "Game/Survivor/Bench.h"
#include "Game/Survivor/Controls.h"
#include "Game/Survivor/Tuning.h"
#include "Game/Survivor/World.h"
#include "InputTestSupport.h"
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
using framework::PerTick;

constexpr int kBat = 0;
constexpr int kBrute = 2;
constexpr float kTolerance = 0.01f;

const fs::path& ScriptDir() {
    static const fs::path dir = fs::path(LOOM_SURVIVOR_DIR) / "Scripts";
    return dir;
}

// 실제 스크립트 파일 몇 개를 이어 붙인 소스. 이름은 Scripts 아래 상대 경로에서 .loom 을 뺀 것이다. 함수·레코드·스크립트는 모두 맨 바깥 선언이라 이어 붙여도 된다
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
    const float expected = PerTick(kTuning.playerSpeed) * kTicks;
    if (std::abs(world.PlayerState().x - expected) > kTolerance || world.PlayerState().y != 0.0f) {
        reason = "오른쪽 이동 거리가 다르다: " + std::to_string(world.PlayerState().x);
        return false;
    }
    // 대각 키 입력도 한 축과 같은 속도로 간다
    Input diagonal;
    diagonal.moveX = -1.0f;
    diagonal.moveY = 1.0f;
    const float x0 = world.PlayerState().x;
    const float y0 = world.PlayerState().y;
    world.Step(diagonal);
    const float moved = std::hypot(world.PlayerState().x - x0, world.PlayerState().y - y0);
    if (std::abs(moved - PerTick(kTuning.playerSpeed)) > kTolerance) {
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
    const float expected = kStart - PerTick(kEnemyKinds[kBat].speed) * kTicks;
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

bool RunSeparationMixedTest(std::string& reason) {
    // 크기가 다른 적을 촘촘히 깔고 한 틱 움직인 결과를 모든 쌍을 보는 계산과 견준다. 격자가 이웃을 빠뜨리면 어긋난다
    constexpr int kCount = 40;
    constexpr float kBoxX = 120.0f;
    constexpr float kBoxY = 40.0f;
    constexpr float kBoxSize = 50.0f;
    constexpr float kTolerance = 1e-3f;
    World world;
    if (!Load(world, std::string(kIdleScript), reason)) {
        return false;
    }
    uint32_t lcg = 12345u;
    auto next = [&lcg]() {
        lcg = lcg * 1664525u + 1013904223u;
        return static_cast<float>(lcg >> 8) / static_cast<float>(1u << 24);
    };
    for (int i = 0; i < kCount; ++i) {
        const int kind = i % static_cast<int>(kEnemyKinds.size());
        world.SpawnEnemy(kind, kBoxX + next() * kBoxSize, kBoxY + next() * kBoxSize);
    }
    std::vector<Enemy> before;
    for (const Enemy& e : world.Enemies()) {
        before.push_back(e);
    }
    const survivor::Player& p = world.PlayerState();
    const float px = p.x;
    const float py = p.y;
    StepIdle(world, 1);
    std::vector<Enemy> after;
    for (const Enemy& e : world.Enemies()) {
        after.push_back(e);
    }
    if (after.size() != before.size()) {
        reason = "적 수가 바뀌었다";
        return false;
    }
    int overlaps = 0;
    for (size_t i = 0; i < before.size(); ++i) {
        const Enemy& e = before[i];
        float ex = 0.0f;
        float ey = 0.0f;
        const float tx = px - e.x;
        const float ty = py - e.y;
        const float dist = std::hypot(tx, ty);
        const float move = std::min(PerTick(e.speed), dist);
        ex += tx / dist * move;
        ey += ty / dist * move;
        for (size_t j = 0; j < before.size(); ++j) {
            const Enemy& o = before[j];
            const float ox = e.x - o.x;
            const float oy = e.y - o.y;
            const float d = std::hypot(ox, oy);
            const float minDist = e.radius + o.radius;
            if (j == i || d >= minDist) {
                continue;
            }
            ++overlaps;
            const float push = (minDist - d) * kTuning.separationStrength * 0.5f;
            ex += ox / d * push;
            ey += oy / d * push;
        }
        const float dx = after[i].x - e.x;
        const float dy = after[i].y - e.y;
        if (std::abs(dx - ex) > kTolerance || std::abs(dy - ey) > kTolerance) {
            reason = "적 " + std::to_string(i) + " 의 이동이 모든 쌍 계산과 다르다: (" + std::to_string(dx) + ", " +
                     std::to_string(dy) + ") 기대 (" + std::to_string(ex) + ", " + std::to_string(ey) + ")";
            return false;
        }
    }
    if (overlaps == 0) {
        reason = "겹친 쌍이 없어 검사가 되지 않았다";
        return false;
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

bool RunGridReachTest(std::string& reason) {
    // 가장 큰 적은 가운데가 조회 반경 밖이어도 몸이 닿으면 플레이어·히트박스와 겹친 것이다
    constexpr float kInside = 0.9f;
    constexpr float kHitboxRadius = 1.0f;
    constexpr float kHitboxY = 100.0f;
    int big = 0;
    for (size_t i = 0; i < kEnemyKinds.size(); ++i) {
        big = kEnemyKinds[i].radius > kEnemyKinds[static_cast<size_t>(big)].radius ? static_cast<int>(i) : big;
    }
    const float r = kEnemyKinds[static_cast<size_t>(big)].radius;
    {
        World world;
        if (!Load(world, std::string(kIdleScript), reason)) {
            return false;
        }
        world.SpawnEnemy(big, (kTuning.playerRadius + r) * kInside, 0.0f);
        world.Step({});
        if (world.PlayerState().hp != kTuning.playerMaxHp - kEnemyKinds[static_cast<size_t>(big)].damage) {
            reason = "몸이 닿은 큰 적의 피해를 받지 않았다";
            return false;
        }
    }
    const std::string source = R"(
script Poker
{
    initial state S
    {
        enter { SpawnHitbox(HitboxLook.Bolt, vec2(0.0, )" + std::to_string(kHitboxY) + R"(), )" +
                               std::to_string(kHitboxRadius) + R"(, 1, 0); }
    }
}
script Progression { initial state S { enter { GrantSkill("Poker"); } } }
)";
    World world;
    if (!Load(world, source, reason)) {
        return false;
    }
    world.TeleportPlayer(0.0f, -200.0f);
    const int id = world.Enemies()[world.SpawnEnemy(big, (kHitboxRadius + r) * kInside, kHitboxY)].id;
    StepIdle(world, 2);
    const Enemy* e = FindEnemy(world, id);
    if (e == nullptr || e->hp != kEnemyKinds[static_cast<size_t>(big)].hp - 1) {
        reason = "몸이 닿은 큰 적을 히트박스가 때리지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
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
            SetHitboxVelocity(h, vec2(120.0, 0.0));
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
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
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
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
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
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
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
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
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
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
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
    const framework::ChoicePrompt& choice = world.CurrentChoice();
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
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunSkillEventsTest(std::string& reason) {
    // Level 은 부른 스킬의 레벨이고, 다시 주면 Upgraded 가 가며, 스킬 보정치(여기서는 Area) 합이 바뀌면 모든 스킬이 StatsChanged 를 받는다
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
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunBoltKillsTest(std::string& reason) {
    World world;
    if (!Load(world, GameScripts({"Common", "Skills/Bolt"}) + GrantOnStart("Bolt"), reason)) {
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
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunOrbitUpgradeTest(std::string& reason) {
    World world;
    if (!Load(world, GameScripts({"Common", "Skills/Orbit"}) + GrantOnStart("Orbit"), reason)) {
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
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunAuraFollowsTest(std::string& reason) {
    World world;
    if (!Load(world, GameScripts({"Common", "Skills/Aura"}) + GrantOnStart("Aura"), reason)) {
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
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunPassiveStatTest(std::string& reason) {
    World world;
    if (!Load(world, GameScripts({"Common", "Skills/Passives"}) + GrantOnStart("Might"), reason)) {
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
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunSkillStatRestartTest(std::string& reason) {
    // 공격 스킬은 스킬 보정치(Might·Haste·Area)가 바뀔 때만 처음부터 다시 돈다. C++ 이 적용하는 Speed·Magnet·MaxHp 패시브를 골라도
    // 돌던 칼날·오라가 그대로 남고(쉬는 시간·재타격 간격이 초기화되지 않는다), 최대 체력이 는 만큼 체력은 찬다
    World world;
    const std::string grant = "script Progression { initial state Run { enter { GrantSkill(\"Orbit\"); GrantSkill(\"Aura\"); } } }\n";
    if (!Load(world, GameScripts({"Common", "Skills/Orbit", "Skills/Aura", "Skills/Passives"}) + grant, reason)) {
        return false;
    }
    auto hitboxIds = [&world]() {
        std::vector<int> ids;
        for (const Hitbox& h : world.Hitboxes()) {
            ids.push_back(h.id);
        }
        return ids;
    };
    StepIdle(world, 3);
    if (HitboxesOf(world, HitboxLook::Blade).empty() || HitboxesOf(world, HitboxLook::Aura).size() != 1) {
        reason = "검사 배치가 틀렸다: 칼날·오라가 뜨지 않았다";
        return false;
    }
    const std::vector<int> before = hitboxIds();
    for (std::string_view passive : {"Swift", "Magnet", "Vigor"}) {
        world.GrantSkill(passive);
        StepIdle(world, 2);
        if (hitboxIds() != before) {
            reason = std::string(passive) + " 를 골랐는데 칼날·오라가 다시 떴다(스킬이 처음부터 다시 돌았다)";
            return false;
        }
    }
    if (world.StatTotal(Stat::MaxHp) <= 0 || world.PlayerState().hp != world.MaxHp()) {
        reason = "Vigor 로 는 최대 체력만큼 체력이 차지 않았다";
        return false;
    }
    // 스킬 보정치가 바뀌면 다시 시작해 새 수치로 다시 띄운다
    world.GrantSkill("Might");
    StepIdle(world, 2);
    const std::vector<int> after = hitboxIds();
    if (after.empty() || std::ranges::any_of(after, [&before](int id) { return std::ranges::find(before, id) != before.end(); })) {
        reason = "Might 를 골랐는데 칼날·오라가 새로 뜨지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunScriptSeedTest(std::string& reason) {
    // Reset 은 스크립트 난수를 SetSeed 로 정한 시드에서 맞춘다: 같은 시드로 다시 시작하면 같은 수열이고, 다른 시드면 다른 수열이다
    World world;
    std::vector<int64_t> values;
    world.Host().Bind("RecordRandom", [&values](int64_t value) { values.push_back(value); });
    const std::string source =
        "script Progression { initial state Run { enter { for (int i = 0; i < 4; i++) { RecordRandom(RandomInt(0, 1000000000)); } } } }\n";
    if (!Load(world, source, reason)) {
        return false;
    }
    auto restart = [&](uint64_t seed) {
        values.clear();
        world.SetSeed(seed);
        world.Reset();
        world.Step({});
        return values;
    };
    const std::vector<int64_t> first = restart(7);
    const std::vector<int64_t> again = restart(7);
    const std::vector<int64_t> other = restart(8);
    if (first.size() != 4) {
        reason = "검사 배치가 틀렸다: 다시 시작한 Progression 이 난수를 넷 남기지 않았다(" + std::to_string(first.size()) + "개)";
        return false;
    }
    if (again != first) {
        reason = "같은 시드로 다시 시작했는데 스크립트 난수 수열이 달랐다";
        return false;
    }
    if (other == first) {
        reason = "다른 시드로 다시 시작했는데 스크립트 난수 수열이 같았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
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
    for (int tick = 0; tick < 125 * framework::kTickRate; ++tick) {
        world.Step(CircleBot(world, tick));
        maxLevel = std::max(maxLevel, world.PlayerState().level);
        maxSkills = std::max(maxSkills, world.Skills().size());
        maxEnemies = std::max(maxEnemies, world.EnemyCount());
        kills = std::max(kills, world.Kills());
        if (!world.RuntimeErrors().empty()) {
            break;
        }
    }
    if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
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
    for (int tick = 0; tick < 40 * framework::kTickRate; ++tick) {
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
            !world.Skills()[i].script.IsAlive(world.ScriptScheduler())) {
            reason = "핫 리로드 뒤 스킬 " + before[i].name + " 의 레벨이 바뀌었거나 인스턴스가 없다";
            return false;
        }
    }
    if (world.EnemyCount() < enemies) {
        reason = "핫 리로드가 적을 지웠다";
        return false;
    }
    for (int tick = 0; tick < 5 * framework::kTickRate; ++tick) {
        world.Step(CircleBot(world, tick));
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunDeterminismTest(std::string& reason) {
    World a;
    World b;
    if (!LoadGame(a, reason) || !LoadGame(b, reason)) {
        return false;
    }
    for (int tick = 0; tick < 30 * framework::kTickRate; ++tick) {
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
    return NoRuntimeErrors(a.RuntimeErrors(), reason);
}

// ---- 무리·개체 층 ----

const fs::path& BenchDir() {
    static const fs::path dir = fs::path(LOOM_SURVIVOR_DIR) / "Bench";
    return dir;
}

float DistanceTo(const Enemy& e, float x, float y) { return std::sqrt((e.x - x) * (e.x - x) + (e.y - y) * (e.y - y)); }

// 거리 dist 를 속도 speed(초당 픽셀)로 가는 틱에 여유(1초)를 더한다
int TicksToCover(float dist, float speed) {
    return static_cast<int>(std::ceil(dist / PerTick(speed))) + framework::kTickRate;
}

bool RunSquadCenterTest(std::string& reason) {
    // 무리 스크립트가 가운데를 한 자리에 두고 반지름을 0 으로 하면 구성원이 플레이어가 아니라 그 자리로 모인다
    constexpr float kGoalX = 100.0f;
    constexpr float kGoalY = 0.0f;
    World world;
    const std::string script = "script Hold { initial state S { enter { SetSquadCenter(vec2(" + std::to_string(kGoalX) +
                               ", " + std::to_string(kGoalY) + ")); SetSquadRadius(0.0); } } }\n";
    if (!Load(world, script, reason)) {
        return false;
    }
    const int squad = world.CreateSquad("Hold", kBat);
    if (squad < 0) {
        reason = "무리를 만들지 못했다";
        return false;
    }
    const float starts[][2] = {{0.0f, -50.0f}, {0.0f, 50.0f}, {150.0f, 40.0f}};
    float far = 0.0f;
    for (const auto& p : starts) {
        world.SpawnSquadMember(squad, p[0], p[1], 0.0f);
        far = std::max(far, std::sqrt((p[0] - kGoalX) * (p[0] - kGoalX) + (p[1] - kGoalY) * (p[1] - kGoalY)));
    }
    StepIdle(world, TicksToCover(far, kEnemyKinds[kBat].speed));
    // 셋이 한 자리로 모이며 서로 밀어내므로 자리에서 반지름 두 배 안에 있으면 모인 것이다
    const float slack = kEnemyKinds[kBat].radius * 2.0f;
    for (const Enemy& e : world.Enemies()) {
        if (e.brain != survivor::Brain::Squad || DistanceTo(e, kGoalX, kGoalY) > slack) {
            reason = "구성원이 무리 가운데로 모이지 않았다: " + std::to_string(DistanceTo(e, kGoalX, kGoalY));
            return false;
        }
    }
    if (world.Squads()[0].members != 3) {
        reason = "구성원 수가 3 이 아니다: " + std::to_string(world.Squads()[0].members);
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunSquadRingTest(std::string& reason) {
    // SpawnSquad 는 스폰 고리에 고르게 띄우고, 따라가기 무리가 반지름을 줄이면 구성원이 플레이어 둘레 그 반지름 원에 선다
    constexpr float kRing = 40.0f;
    constexpr int kCount = 8;
    World world;
    const std::string script =
        "script Ring { initial state S { enter { SetSquadRadius(" + std::to_string(kRing) + "); } } }\n";
    if (!Load(world, script, reason)) {
        return false;
    }
    if (world.SpawnSquad("Ring", kBat, kCount) != kCount) {
        reason = "구성원을 모두 띄우지 못했다";
        return false;
    }
    for (const Enemy& e : world.Enemies()) {
        if (std::abs(DistanceTo(e, 0.0f, 0.0f) - kTuning.spawnRingRadius) > kTolerance) {
            reason = "구성원이 스폰 고리에 있지 않다";
            return false;
        }
    }
    StepIdle(world, TicksToCover(kTuning.spawnRingRadius - kRing, kEnemyKinds[kBat].speed));
    for (const Enemy& e : world.Enemies()) {
        if (std::abs(DistanceTo(e, 0.0f, 0.0f) - kRing) > kTolerance) {
            reason = "구성원이 대형 반지름에 서지 않았다: " + std::to_string(DistanceTo(e, 0.0f, 0.0f));
            return false;
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunScriptedEnemyTest(std::string& reason) {
    // 개체 적의 스크립트가 self 속성을 읽고 SetMove 로 정한 속도대로 간다
    constexpr float kStartX = 200.0f;
    constexpr float kStartY = 50.0f;
    constexpr float kPosScale = 2.0f;
    World world;
    const std::string source = "script Stats { initial state S { enter { SetMove(vec2(self.Speed, self.Hp)); } } }\n"
                               "script Where { initial state S { enter { SetMove(self.Pos / " +
                               std::to_string(kPosScale) + "); } } }\n";
    if (!Load(world, source, reason)) {
        return false;
    }
    const int stats = world.SpawnScriptedEnemy("Stats", kBrute, -kStartX, kStartY);
    const int where = world.SpawnScriptedEnemy("Where", kBat, kStartX, kStartY);
    if (stats < 0 || where < 0 || world.SpawnScriptedEnemy("Missing", kBat, 0.0f, 0.0f) >= 0) {
        reason = "개체 적 띄우기 결과가 틀렸다";
        return false;
    }
    const int statsId = world.Enemies()[static_cast<size_t>(stats)].id;
    const int whereId = world.Enemies()[static_cast<size_t>(where)].id;
    world.Step({});
    const Enemy* s = FindEnemy(world, statsId);
    const Enemy* w = FindEnemy(world, whereId);
    if (!s || !w) {
        reason = "개체 적이 없어졌다";
        return false;
    }
    if (std::abs(s->scripted.moveX - kEnemyKinds[kBrute].speed) > kTolerance ||
        std::abs(s->scripted.moveY - static_cast<float>(kEnemyKinds[kBrute].hp)) > kTolerance) {
        reason = "self.Speed·self.Hp 가 종류 표와 다르다";
        return false;
    }
    if (std::abs(w->scripted.moveX - kStartX / kPosScale) > kTolerance || std::abs(w->scripted.moveY - kStartY / kPosScale) > kTolerance) {
        reason = "self.Pos 가 띄운 자리와 다르다";
        return false;
    }
    // 정한 속도는 다시 정할 때까지 이어진다
    constexpr int kTicks = 10;
    StepIdle(world, kTicks);
    w = FindEnemy(world, whereId);
    const float expectX = kStartX + PerTick(kStartX / kPosScale) * static_cast<float>(kTicks + 1);
    if (!w || std::abs(w->x - expectX) > kTolerance) {
        reason = "개체 적이 정한 속도로 가지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunTierKillTest(std::string& reason) {
    // 무리 구성원과 개체 적이 쓰러지면 개체 스크립트가 없어지고, 구성원이 다 쓰러진 무리도 스크립트와 함께 없어진다
    World world;
    const std::string source = "script Hold { initial state S { } }\n"
                               "script Walker { initial state S { } }\n"
                               "script Killer { initial state S { enter { SpawnHitbox(HitboxLook.Aura, PlayerPos, "
                               "500.0, 99999, 0); } } }\n";
    if (!Load(world, source, reason)) {
        return false;
    }
    const int squad = world.CreateSquad("Hold", kBat);
    world.SpawnSquadMember(squad, 60.0f, 0.0f, 0.0f);
    world.SpawnSquadMember(squad, -60.0f, 0.0f, 0.0f);
    const int walker = world.SpawnScriptedEnemy("Walker", kBat, 0.0f, 60.0f);
    const int squadInstance = world.Squads()[0].instance;
    const int walkerInstance = world.Enemies()[static_cast<size_t>(walker)].instance;
    StepIdle(world, 1);
    if (world.SquadCount() != 1) {
        reason = "구성원이 있는 무리가 없어졌다";
        return false;
    }
    world.GrantSkill("Killer");
    StepIdle(world, 2);
    loom::Scheduler* sched = world.ScriptScheduler();
    if (world.EnemyCount() != 0 || world.SquadCount() != 0 || sched->IsAlive(squadInstance) ||
        sched->IsAlive(walkerInstance)) {
        reason = "쓰러진 적·빈 무리의 스크립트가 남았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunTierReloadTest(std::string& reason) {
    // 핫 리로드 뒤에도 무리 구성원과 개체 적은 층을 지키고, 스크립트를 새 모듈로 다시 띄워 계속 쫓는다
    World world;
    std::string error;
    if (!world.LoadScripts(BenchDir(), error)) {
        reason = "벤치 스크립트 로드 실패: " + error;
        return false;
    }
    const int squad = world.CreateSquad("BenchSquad", kBat);
    world.SpawnSquadMember(squad, 150.0f, 0.0f, 0.0f);
    world.SpawnSquadMember(squad, 0.0f, 150.0f, 0.0f);
    world.SpawnScriptedEnemy("BenchChaser", kBat, -150.0f, 0.0f);
    StepIdle(world, 10);
    if (!world.ReloadScripts(BenchDir(), error)) {
        reason = "핫 리로드 실패: " + error;
        return false;
    }
    loom::Scheduler* sched = world.ScriptScheduler();
    if (world.SquadCount() != 1 || world.Squads()[0].instance < 0 || !sched->IsAlive(world.Squads()[0].instance)) {
        reason = "핫 리로드 뒤 무리 스크립트가 없다";
        return false;
    }
    std::vector<float> before;
    for (const Enemy& e : world.Enemies()) {
        const bool scripted = e.brain == survivor::Brain::Scripted;
        if (scripted && (e.instance < 0 || !sched->IsAlive(e.instance))) {
            reason = "핫 리로드 뒤 개체 적의 스크립트가 없다";
            return false;
        }
        if (!scripted && e.brain != survivor::Brain::Squad) {
            reason = "핫 리로드가 무리 구성원의 층을 바꿨다";
            return false;
        }
        before.push_back(DistanceTo(e, 0.0f, 0.0f));
    }
    if (before.size() != 3) {
        reason = "핫 리로드가 적 수를 바꿨다";
        return false;
    }
    StepIdle(world, framework::kTickRate);
    size_t i = 0;
    for (const Enemy& e : world.Enemies()) {
        if (DistanceTo(e, 0.0f, 0.0f) >= before[i++] - kTolerance) {
            reason = "핫 리로드 뒤 적이 플레이어를 쫓지 않는다";
            return false;
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunBenchTiersTest(std::string& reason) {
    // 벤치 시나리오: 세 층이 같은 입력에서 같은 만큼 쫓고, 스크립트 수·명령 수가 층 구조대로이며 다시 돌려도 같다
    survivor::BenchConfig base;
    base.enemies = 60;
    base.warmupTicks = 30;
    base.ticks = 300;
    survivor::BenchResult results[3];
    const survivor::BenchTier tiers[3] = {survivor::BenchTier::Swarm, survivor::BenchTier::Squad,
                                          survivor::BenchTier::Scripted};
    for (int t = 0; t < 3; ++t) {
        survivor::BenchConfig config = base;
        config.tier = tiers[t];
        std::string error;
        if (!survivor::RunBench(BenchDir(), config, results[t], error)) {
            reason = std::string(survivor::BenchTierName(tiers[t])) + ": " + error;
            return false;
        }
        if (results[t].endDistance >= results[t].startDistance) {
            reason = std::string(survivor::BenchTierName(tiers[t])) + " 층이 플레이어를 쫓지 않았다";
            return false;
        }
    }
    // 개체 층은 스크립트가 첫 틱에 아직 속도를 정하지 않아 한 틱 늦게 출발한다. 그만큼만 차이를 허용한다
    float fastest = 0.0f;
    for (const survivor::EnemyKindInfo& kind : kEnemyKinds) {
        fastest = std::max(fastest, kind.speed);
    }
    const float slack = 2.0f * PerTick(fastest);
    for (int t = 1; t < 3; ++t) {
        if (std::abs(results[t].endDistance - results[0].endDistance) > slack) {
            reason = std::string(survivor::BenchTierName(tiers[t])) + " 층의 끝 거리가 군체와 다르다: " +
                     std::to_string(results[t].endDistance) + " / " + std::to_string(results[0].endDistance);
            return false;
        }
    }
    const int squads = (base.enemies + base.squadSize - 1) / base.squadSize;
    if (results[0].scripts != 0 || results[1].scripts != squads || results[2].scripts != base.enemies) {
        reason = "층별 스크립트 수가 틀렸다";
        return false;
    }
    if (results[0].totalInstructions != 0 || results[1].totalInstructions <= 0 ||
        results[2].totalInstructions <= results[1].totalInstructions) {
        reason = "층별 명령 수 순서가 틀렸다";
        return false;
    }
    survivor::BenchConfig again = base;
    again.tier = survivor::BenchTier::Scripted;
    survivor::BenchResult repeat;
    std::string error;
    if (!survivor::RunBench(BenchDir(), again, repeat, error) ||
        repeat.totalInstructions != results[2].totalInstructions || repeat.endDistance != results[2].endDistance) {
        reason = "같은 시나리오를 다시 돌렸는데 결과가 다르다";
        return false;
    }
    return true;
}

bool RunDirectorSquadWaveTest(std::string& reason) {
    // 실제 웨이브 시간표에서 포위 무리가 나오고, 스폰 고리에서 안쪽으로 좁혀 들어온다. 스킬이 없어 적이 줄지 않고 선택 화면도 없다
    World world;
    if (!Load(world, GameScripts({"Run/Director", "Enemies/Encircle"}), reason)) {
        return false;
    }
    world.SetGodMode(true);
    constexpr int kSearchTicks = 180 * framework::kTickRate;
    int squadId = -1;
    for (int tick = 0; tick < kSearchTicks && squadId < 0; ++tick) {
        world.Step({});
        if (world.SquadCount() > 0) {
            squadId = (*world.Squads().begin()).id;
        }
    }
    if (squadId < 0) {
        reason = "웨이브 시간표에 포위 무리가 나오지 않았다";
        return false;
    }
    auto meanDistance = [&world, squadId](int& members) {
        double sum = 0.0;
        members = 0;
        for (const Enemy& e : world.Enemies()) {
            if (e.brain == survivor::Brain::Squad && e.squad.id == squadId) {
                sum += DistanceTo(e, world.PlayerState().x, world.PlayerState().y);
                members++;
            }
        }
        return members > 0 ? static_cast<float>(sum / members) : 0.0f;
    };
    int members = 0;
    // 같은 틱에 띄운 다른 적과 겹치면 밀어내기로 조금 밀린다
    if (std::abs(meanDistance(members) - kTuning.spawnRingRadius) > kEnemyKinds[kBat].radius || members == 0) {
        reason = "포위 무리가 스폰 고리에서 시작하지 않았다";
        return false;
    }
    constexpr int kCloseTicks = 30 * framework::kTickRate;
    for (int tick = 0; tick < kCloseTicks; ++tick) {
        world.Step({});
        if (meanDistance(members) < kTuning.spawnRingRadius * 0.5f && members > 0) {
            return NoRuntimeErrors(world.RuntimeErrors(), reason);
        }
    }
    reason = "포위 무리가 안쪽으로 좁혀 오지 않았다";
    return false;
}

// ---- 스킬 확장·진화 ----

bool RunSlashTracksTest(std::string& reason) {
    // 베기는 레벨이 오르면 바라보는 쪽과 반대쪽을 두 트랙이 엇박으로 벤다(같은 틱에 두 쪽이 함께 나오지 않는다)
    World world;
    if (!Load(world, GameScripts({"Common", "Skills/Slash"}) + GrantOnStart("Slash"), reason)) {
        return false;
    }
    StepIdle(world, 1);
    constexpr int kMaxGrants = 10;
    constexpr int kWatchTicks = 4 * framework::kTickRate;
    const float aimX = world.PlayerState().aimX;
    const float aimY = world.PlayerState().aimY;
    for (int grant = 0; grant < kMaxGrants; ++grant) {
        std::vector<int> seen;
        std::vector<int64_t> frontTicks;
        std::vector<int64_t> backTicks;
        for (int t = 0; t < kWatchTicks; ++t) {
            world.Step({});
            for (const Hitbox* h : HitboxesOf(world, HitboxLook::Slash)) {
                if (std::find(seen.begin(), seen.end(), h->id) != seen.end()) {
                    continue;
                }
                seen.push_back(h->id);
                const float side = h->offsetX * aimX + h->offsetY * aimY;
                (side > 0.0f ? frontTicks : backTicks).push_back(world.TickCount());
            }
        }
        if (frontTicks.empty()) {
            reason = "바라보는 쪽을 베지 않았다";
            return false;
        }
        if (!backTicks.empty()) {
            for (int64_t t : backTicks) {
                if (std::find(frontTicks.begin(), frontTicks.end(), t) != frontTicks.end()) {
                    reason = "두 쪽을 같은 틱에 벴다(엇박이 아니다)";
                    return false;
                }
            }
            return NoRuntimeErrors(world.RuntimeErrors(), reason);
        }
        world.GrantSkill("Slash");
    }
    reason = "레벨을 올려도 반대쪽을 베지 않았다";
    return false;
}

bool RunFirebombChainTest(std::string& reason) {
    // 화염병: 피해 없는 병이 적 쪽으로 날아가고, 병이 없어진 다음 틱에 병의 마지막 자리에 불 장판이 생겨 적을 태운다
    World world;
    if (!Load(world, GameScripts({"Common", "Skills/Firebomb"}) + GrantOnStart("Firebomb"), reason)) {
        return false;
    }
    const int target = world.SpawnEnemy(kBrute, 60.0f, 0.0f);
    const int targetId = world.Enemies()[static_cast<size_t>(target)].id;
    const int fullHp = kEnemyKinds[kBrute].hp;
    constexpr int kLimit = 5 * framework::kTickRate;
    bool sawBottle = false;
    float lastX = 0.0f;
    float lastY = 0.0f;
    float prevX = 0.0f;
    float prevY = 0.0f;
    float throwX = 0.0f;
    float throwY = 0.0f;
    for (int t = 0; t < kLimit; ++t) {
        world.Step({});
        const Enemy* e = FindEnemy(world, targetId);
        const std::vector<const Hitbox*> bottles = HitboxesOf(world, HitboxLook::Bottle);
        const std::vector<const Hitbox*> flames = HitboxesOf(world, HitboxLook::Flame);
        if (!flames.empty()) {
            if (!sawBottle) {
                reason = "병 없이 불 장판이 생겼다";
                return false;
            }
            // 병은 지워지기 전 마지막 틱에 한 번 더 움직였다
            const float endX = lastX + (lastX - prevX);
            const float endY = lastY + (lastY - prevY);
            const Hitbox* fire = flames.front();
            if (std::abs(fire->x - endX) > kTolerance || std::abs(fire->y - endY) > kTolerance) {
                reason = "불 장판이 병의 마지막 자리에 생기지 않았다";
                return false;
            }
            if (std::abs(fire->x - throwX) > 1.0f || std::abs(fire->y - throwY) > 1.0f) {
                reason = "병이 던질 때의 적 자리로 날아가지 않았다";
                return false;
            }
            StepIdle(world, 2);
            e = FindEnemy(world, targetId);
            if (!e || e->hp >= fullHp) {
                reason = "불 장판이 적을 태우지 않았다";
                return false;
            }
            return NoRuntimeErrors(world.RuntimeErrors(), reason);
        }
        if (!bottles.empty()) {
            if (!sawBottle && e) {
                throwX = e->x;
                throwY = e->y;
            }
            sawBottle = true;
            prevX = lastX;
            prevY = lastY;
            lastX = bottles.front()->x;
            lastY = bottles.front()->y;
        }
        if (e && (e->hp != fullHp || e->flashTicks > 0)) {
            reason = "피해 없는 병이 적을 때렸다";
            return false;
        }
    }
    reason = sawBottle ? "병이 떨어진 뒤 불 장판이 생기지 않았다" : "병을 던지지 않았다";
    return false;
}

bool RunWaitHitboxEndTest(std::string& reason) {
    // WaitHitboxEnd 는 수명이 끝나지 않아도 지워진 때의 자리를 돌려준다
    World world;
    const std::string source =
        "script Director { initial state S { enter {\n"
        "    int h = SpawnHitbox(HitboxLook.Bolt, vec2(30.0, 0.0), 2.0, 0, 0);\n"
        "    SetHitboxVelocity(h, vec2(60.0, 30.0));\n"
        "    track { wait 5; RemoveHitbox(h); }\n"
        "    track { vec2 p = WaitHitboxEnd(h); SpawnHitbox(HitboxLook.Flame, p, 3.0, 0, 0); }\n"
        "} } }\n";
    if (!Load(world, source, reason)) {
        return false;
    }
    float lastX = 0.0f;
    float lastY = 0.0f;
    for (int t = 0; t < framework::kTickRate; ++t) {
        world.Step({});
        const std::vector<const Hitbox*> bolts = HitboxesOf(world, HitboxLook::Bolt);
        const std::vector<const Hitbox*> flames = HitboxesOf(world, HitboxLook::Flame);
        if (!flames.empty()) {
            if (std::abs(flames.front()->x - lastX) > kTolerance || std::abs(flames.front()->y - lastY) > kTolerance) {
                reason = "지운 히트박스의 자리를 돌려주지 않았다";
                return false;
            }
            return NoRuntimeErrors(world.RuntimeErrors(), reason);
        }
        if (!bolts.empty()) {
            lastX = bolts.front()->x;
            lastY = bolts.front()->y;
        }
    }
    reason = "WaitHitboxEnd 가 풀리지 않았다";
    return false;
}

bool RunMorePassivesTest(std::string& reason) {
    // 범위·이동 속도·자석·최대 체력 패시브가 보정치를 걸고, C++ 이 쓰는 보정치는 바로 적용된다
    World world;
    const std::string progression =
        "script Progression { initial state Run { enter { GrantSkill(\"Reach\"); GrantSkill(\"Swift\"); "
        "GrantSkill(\"Magnet\"); GrantSkill(\"Vigor\"); } } }\n";
    if (!Load(world, GameScripts({"Skills/Passives"}) + progression, reason)) {
        return false;
    }
    StepIdle(world, 2);
    if (world.StatTotal(Stat::Area) <= 0 || world.StatTotal(Stat::Speed) <= 0 || world.StatTotal(Stat::Magnet) <= 0 ||
        world.StatTotal(Stat::MaxHp) <= 0) {
        reason = "패시브가 보정치를 걸지 않았다";
        return false;
    }
    if (world.MoveSpeed() <= kTuning.playerSpeed || world.MagnetRange() <= kTuning.magnetRadius ||
        world.MaxHp() != kTuning.playerMaxHp + world.StatTotal(Stat::MaxHp) || world.PlayerState().hp != world.MaxHp()) {
        reason = "이동 속도·자석·최대 체력 보정치가 적용되지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunEvolutionTest(std::string& reason) {
    // 최대 레벨 Bolt 와 Might 를 가지면 진화가 첫 후보로 나오고, 고르면 같은 레벨의 HolyBolt 로 갈아 끼운다.
    // 진화한 뒤에는 원래 스킬도 진화도 다시 후보에 나오지 않는다
    World world;
    if (!Load(world, GameScripts({"Common", "Skills/Bolt", "Skills/Passives", "Run/Progression"}), reason)) {
        return false;
    }
    StepIdle(world, 1);
    constexpr int kGrants = 10;  // 최대 레벨을 넘길 만큼 올린다(최대 레벨은 Progression 의 표가 정한다)
    for (int i = 0; i < kGrants; ++i) {
        world.GrantSkill("Bolt");
    }
    world.GrantSkill("Might");
    const int boltLevel = world.SkillLevel("Bolt");
    world.AddXp(world.XpToNext());
    StepIdle(world, 2);
    if (!world.CurrentChoice().open || world.CurrentChoice().options.empty() ||
        world.CurrentChoice().options[0].rfind("EVOLVE", 0) != 0) {
        reason = "진화가 첫 후보로 나오지 않았다";
        return false;
    }
    Input confirm;
    confirm.confirmPressed = true;
    world.Step(confirm);
    StepIdle(world, 2);
    if (world.SkillLevel("Bolt") != 0 || world.SkillLevel("HolyBolt") != boltLevel) {
        reason = "진화가 Bolt 를 같은 레벨의 HolyBolt 로 갈아 끼우지 않았다";
        return false;
    }
    for (const survivor::Skill& skill : world.Skills()) {
        if (skill.name == "HolyBolt" && !skill.script.IsAlive(world.ScriptScheduler())) {
            reason = "HolyBolt 스크립트가 돌지 않는다";
            return false;
        }
    }
    constexpr int kMoreLevels = 6;
    for (int i = 0; i < kMoreLevels; ++i) {
        world.AddXp(world.XpToNext());
        StepIdle(world, 2);
        if (!world.CurrentChoice().open) {
            continue;  // 줄 것이 없으면 회복으로 대신한다
        }
        for (const std::string& option : world.CurrentChoice().options) {
            if (option.find("Magic Bolt") != std::string::npos || option.find("Holy Bolt") != std::string::npos) {
                reason = "진화한 뒤 원래 스킬이나 같은 진화가 다시 후보에 나왔다: " + option;
                return false;
            }
        }
        world.Step(confirm);
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

struct VolleyStats {
    int count = 0;
    float radius = 0.0f;
    int pierce = 0;
};

// 첫 사격 한 번 동안 띄운 탄 수와 크기·관통. 표적은 멀리 둔 덩치 하나라 첫 사격 안에 쓰러지지 않는다
bool FirstVolley(std::string_view skill, VolleyStats& out, std::string& reason) {
    World world;
    if (!Load(world, GameScripts({"Common", "Skills/Bolt"}) + GrantOnStart(skill), reason)) {
        return false;
    }
    world.SetGodMode(true);
    world.SpawnEnemy(kBrute, 100.0f, 0.0f);
    std::vector<int> seen;
    constexpr int kWindow = framework::kTickRate / 2;  // 연사가 끝나고 다음 사격 전
    for (int t = 0; t < kWindow; ++t) {
        world.Step({});
        for (const Hitbox* h : HitboxesOf(world, HitboxLook::Bolt)) {
            if (std::find(seen.begin(), seen.end(), h->id) == seen.end()) {
                seen.push_back(h->id);
                out.radius = h->radius;
                out.pierce = h->pierce;
            }
        }
    }
    out.count = static_cast<int>(seen.size());
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunHolyBoltOverrideTest(std::string& reason) {
    // 상속한 진화 스킬은 필드 초기값(크기·관통)과 함수(ShotCount)를 덮어써 같은 레벨에서 원래 스킬보다 세다
    VolleyStats bolt;
    VolleyStats holy;
    if (!FirstVolley("Bolt", bolt, reason) || !FirstVolley("HolyBolt", holy, reason)) {
        return false;
    }
    if (bolt.count == 0 || holy.count <= bolt.count) {
        reason = "ShotCount 덮어쓰기가 발 수를 늘리지 않았다: " + std::to_string(bolt.count) + " / " + std::to_string(holy.count);
        return false;
    }
    if (holy.radius <= bolt.radius || holy.pierce <= bolt.pierce) {
        reason = "필드 덮어쓰기가 크기·관통을 바꾸지 않았다";
        return false;
    }
    return true;
}

bool RunKillReactionTest(std::string& reason) {
    // 처치 반응: HolyBolt 탄이 적을 쓰러뜨린 자리에서 터지고, SoulAura 가 쓰러뜨리면 체력이 찬다
    {
        World world;
        if (!Load(world, GameScripts({"Common", "Skills/Bolt"}) + GrantOnStart("HolyBolt"), reason)) {
            return false;
        }
        world.SetGodMode(true);
        const int bat = world.SpawnEnemy(kBat, 50.0f, 0.0f);
        const int batId = world.Enemies()[static_cast<size_t>(bat)].id;
        float lastX = 0.0f;
        float lastY = 0.0f;
        bool killed = false;
        for (int t = 0; t < 3 * framework::kTickRate && !killed; ++t) {
            world.Step({});
            if (const Enemy* e = FindEnemy(world, batId)) {
                lastX = e->x;
                lastY = e->y;
            } else {
                killed = true;
            }
        }
        if (!killed) {
            reason = "HolyBolt 가 박쥐를 쓰러뜨리지 못했다";
            return false;
        }
        StepIdle(world, 1);
        bool burst = false;
        for (const Hitbox* h : HitboxesOf(world, HitboxLook::Burst)) {
            // 쓰러진 틱에 한 번 더 움직였을 수 있다
            burst = burst ||
                    std::abs(h->x - lastX) + std::abs(h->y - lastY) <= 2.0f * PerTick(kEnemyKinds[kBat].speed) + kTolerance;
        }
        if (!burst) {
            reason = "쓰러진 자리에서 터지지 않았다";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    World world;
    if (!Load(world, GameScripts({"Common", "Skills/Aura"}) + GrantOnStart("SoulAura"), reason)) {
        return false;
    }
    constexpr int kHurt = 30;
    world.DamagePlayer(kHurt);
    world.SetGodMode(true);
    const int hurtHp = world.PlayerState().hp;
    constexpr int kBats = 4;
    for (int i = 0; i < kBats; ++i) {
        world.SpawnEnemy(kBat, 8.0f * static_cast<float>(i % 2 == 0 ? 1 : -1), 8.0f * static_cast<float>(i / 2 == 0 ? 1 : -1));
    }
    StepIdle(world, 3 * framework::kTickRate);
    if (world.Kills() == 0 || world.PlayerState().hp <= hurtHp) {
        reason = "SoulAura 처치가 체력을 채우지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// ---- 엘리트·보스·상자·클리어 ----

int KindIndex(std::string_view name) {
    for (size_t i = 0; i < kEnemyKinds.size(); ++i) {
        if (name == kEnemyKinds[i].name) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

// 테이블에서 그 종류의 첫 적. 없으면 nullptr
const Enemy* FirstOfKind(const World& world, int kind) {
    for (const Enemy& e : world.Enemies()) {
        if (e.kind == kind) {
            return &e;
        }
    }
    return nullptr;
}

int CountOfKind(const World& world, int kind) {
    int count = 0;
    for (const Enemy& e : world.Enemies()) {
        count += e.kind == kind ? 1 : 0;
    }
    return count;
}

bool RunEliteDashTest(std::string& reason) {
    // 돌격 기사: 다가오다 멈춰 예고하고, 예고를 시작할 때 본 쪽으로 종류 속도보다 훨씬 빠르게 돌진한다.
    // 예고 동안 플레이어가 비켜서도 쪽은 바뀌지 않는다
    World world;
    if (!Load(world, GameScripts({"Common", "Enemies/Charger"}), reason)) {
        return false;
    }
    world.SetGodMode(true);
    const int knight = KindIndex("Knight");
    const int index = world.SpawnScriptedEnemy("Charger", knight, 120.0f, 0.0f);
    if (index < 0) {
        reason = "기사를 띄우지 못했다";
        return false;
    }
    const int id = world.Enemies()[static_cast<size_t>(index)].id;
    const float speed = PerTick(kEnemyKinds[static_cast<size_t>(knight)].speed);  // 한 틱 이동 거리
    bool warned = false;
    bool moved = false;
    float lastX = 120.0f;
    float lastY = 0.0f;
    for (int t = 0; t < 10 * framework::kTickRate; ++t) {
        world.Step({});
        const Enemy* e = FindEnemy(world, id);
        if (!e) {
            reason = "기사가 사라졌다";
            return false;
        }
        const float dx = e->x - lastX;
        const float dy = e->y - lastY;
        lastX = e->x;
        lastY = e->y;
        if (!warned && e->scripted.warnTicks == 0) {
            moved = moved || std::abs(dx) > speed * 0.5f;
        }
        if (e->scripted.warnTicks > 0) {
            if (!warned) {
                // 예고를 시작한 틱에 플레이어가 위로 비켜선다
                world.TeleportPlayer(0.0f, -100.0f);
            }
            warned = true;
            if (std::abs(dx) + std::abs(dy) > speed * 0.5f) {
                reason = "예고 동안 멈추지 않았다";
                return false;
            }
            continue;
        }
        if (warned && std::abs(dx) + std::abs(dy) > speed * 2.0f) {
            // 처음 플레이어가 있던 쪽(-x)으로 간다
            if (dx >= 0.0f || std::abs(dy) > std::abs(dx) * 0.2f) {
                reason = "돌진 쪽이 예고를 시작할 때의 쪽이 아니다";
                return false;
            }
            if (!moved) {
                reason = "예고 전에 다가오지 않았다";
                return false;
            }
            return NoRuntimeErrors(world.RuntimeErrors(), reason);
        }
    }
    reason = warned ? "예고 뒤에 돌진하지 않았다" : "가까워져도 예고하지 않았다";
    return false;
}

// 첫 Step 에 (x, y) 를 덮는 큰 피해 히트박스를 한 틱 띄우는 웨이브 스크립트
std::string KillAtStart(float x, float y) {
    return "script Director { initial state S { enter { SpawnHitbox(HitboxLook.Burst, vec2(" + std::to_string(x) + ", " +
           std::to_string(y) + "), 20.0, 1000000, 1); } } }\n";
}

bool RunEliteChestTest(std::string& reason) {
    // 상자 플래그가 있는 종류는 쓰러진 자리에 상자를 떨어뜨리고, 없는 종류는 떨어뜨리지 않는다. 닿으면 밀린 상자가 된다
    const int knight = KindIndex("Knight");
    int plain = -1;
    for (size_t i = 0; i < kEnemyKinds.size() && plain < 0; ++i) {
        plain = kEnemyKinds[i].chest ? -1 : static_cast<int>(i);
    }
    if (knight < 0 || !kEnemyKinds[static_cast<size_t>(knight)].chest || plain < 0) {
        reason = "종류 표에 상자를 떨어뜨리는 종류와 아닌 종류가 함께 있어야 한다";
        return false;
    }
    constexpr float kAt = 40.0f;
    for (int kind : {plain, knight}) {
        World world;
        if (!Load(world, KillAtStart(kAt, 0.0f), reason)) {
            return false;
        }
        world.SpawnEnemy(kind, kAt, 0.0f);
        StepIdle(world, 2);
        if (world.Kills() != 1) {
            reason = "적을 쓰러뜨리지 못했다";
            return false;
        }
        const bool expect = kEnemyKinds[static_cast<size_t>(kind)].chest;
        if (static_cast<int>(world.Chests().size()) != (expect ? 1 : 0)) {
            reason = std::string(kEnemyKinds[static_cast<size_t>(kind)].name) + " 의 상자 드랍이 종류 표와 다르다";
            return false;
        }
        if (!expect) {
            continue;
        }
        const survivor::Chest chest = world.Chests().front();
        if (std::abs(chest.x - kAt) > PerTick(kEnemyKinds[static_cast<size_t>(kind)].speed) * 2.0f + kTolerance ||
            world.PendingChests() != 0) {
            reason = "상자가 쓰러진 자리에 있지 않거나 닿기 전에 주웠다";
            return false;
        }
        world.TeleportPlayer(chest.x, chest.y);
        StepIdle(world, 1);
        if (!world.Chests().empty() || world.PendingChests() != 1) {
            reason = "닿아도 상자를 줍지 않았다";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    return true;
}

bool RunChestOpensTest(std::string& reason) {
    // 상자는 선택 화면 없이 열린다. 진화 조건이 맞으면 진화하고, 아니면 가진 스킬 하나가 한 레벨 오른다
    for (bool evolve : {true, false}) {
        World world;
        if (!Load(world, GameScripts({"Common", "Skills/Bolt", "Skills/Passives", "Run/Progression"}) + KillAtStart(40.0f, 0.0f), reason)) {
            return false;
        }
        const int knight = KindIndex("Knight");
        world.SpawnEnemy(knight, 40.0f, 0.0f);
        StepIdle(world, 2);
        if (evolve) {
            constexpr int kGrants = 10;  // 최대 레벨을 넘길 만큼(최대 레벨은 Progression 의 표가 정한다)
            for (int i = 0; i < kGrants; ++i) {
                world.GrantSkill("Bolt");
            }
            world.GrantSkill("Might");
        }
        const int boltBefore = world.SkillLevel("Bolt");
        const int mightBefore = world.SkillLevel("Might");
        if (world.Chests().empty()) {
            reason = "기사가 상자를 떨어뜨리지 않았다";
            return false;
        }
        world.TeleportPlayer(world.Chests().front().x, world.Chests().front().y);
        // 기사의 보석도 함께 주워 레벨업 선택 화면이 뜰 수 있다. 상자는 그 답을 기다리지 않고 먼저 열린다
        StepIdle(world, 3);
        if (world.PendingChests() != 0) {
            reason = "상자가 열리지 않았다";
            return false;
        }
        if (world.CurrentBanner().ticks <= 0 || world.CurrentBanner().text.rfind("Chest", 0) != 0) {
            reason = "상자를 연 알림이 없다";
            return false;
        }
        if (evolve) {
            if (world.SkillLevel("HolyBolt") != boltBefore || world.SkillLevel("Bolt") != 0) {
                reason = "진화 조건이 맞았는데 상자가 진화시키지 않았다";
                return false;
            }
        } else if (world.SkillLevel("Bolt") + world.SkillLevel("Might") != boltBefore + mightBefore + 1) {
            reason = "상자가 가진 스킬 하나를 한 레벨 올리지 않았다";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    return true;
}

bool RunEnemyShotTest(std::string& reason) {
    // 적 탄은 플레이어만 맞히고 맞히면 사라진다. 적과 겹쳐도 지나가고, 무적인 플레이어도 지나간다
    constexpr int kDamage = 7;
    constexpr float kSpeed = 60.0f;  // 초당 픽셀
    constexpr float kRadius = 2.0f;
    constexpr int kLimit = 2 * framework::kTickRate;
    {
        World world;
        if (!Load(world, std::string(kIdleScript), reason)) {
            return false;
        }
        const int full = world.PlayerState().hp;
        world.SpawnShot(0.0f, 30.0f, 0.0f, -kSpeed, kRadius, kDamage, 0);
        int t = 0;
        while (t < kLimit && world.PlayerState().hp == full) {
            world.Step({});
            ++t;
        }
        if (world.PlayerState().hp != full - kDamage || !HitboxesOf(world, HitboxLook::Shot).empty()) {
            reason = "적 탄이 플레이어를 한 번 맞히고 사라지지 않았다";
            return false;
        }
    }
    {
        World world;
        if (!Load(world, std::string(kIdleScript), reason)) {
            return false;
        }
        world.DamagePlayer(1);
        const int hurt = world.PlayerState().hp;
        world.SpawnShot(0.0f, 8.0f, 0.0f, -kSpeed, kRadius, kDamage, 0);
        StepIdle(world, std::min(kTuning.invulnTicks - 1, 20));
        if (world.PlayerState().hp != hurt || HitboxesOf(world, HitboxLook::Shot).empty()) {
            reason = "무적인 플레이어를 적 탄이 맞혔다";
            return false;
        }
    }
    World world;
    if (!Load(world, std::string(kIdleScript), reason)) {
        return false;
    }
    // 플레이어에게서 먼 덩치의 앞을 가로지르는 탄
    const int brute = world.SpawnEnemy(kBrute, 100.0f, 0.0f);
    const int bruteId = world.Enemies()[static_cast<size_t>(brute)].id;
    world.SpawnShot(100.0f, 30.0f, 0.0f, -kSpeed, kRadius, kDamage, 0);
    bool overlapped = false;
    for (int t = 0; t < kLimit; ++t) {
        world.Step({});
        const Enemy* e = FindEnemy(world, bruteId);
        if (!e || e->hp != kEnemyKinds[kBrute].hp || e->flashTicks > 0) {
            reason = "적 탄이 적을 때렸다";
            return false;
        }
        for (const Hitbox* h : HitboxesOf(world, HitboxLook::Shot)) {
            overlapped = overlapped || DistanceTo(*e, h->x, h->y) < e->radius + h->radius;
        }
    }
    if (!overlapped) {
        reason = "적 탄이 적과 겹치지 않아 확인하지 못했다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunRangedSwarmTest(std::string& reason) {
    // 종류 표 원거리 공격: 군체 적이 멈춰 서는 거리까지만 다가가고, 띄운 뒤 쿨타임이 지나면 쿨타임마다 플레이어 쪽으로
    // 적 탄을 쏘며, 탄이 맞으면 그 피해만큼 준다. 원거리 공격이 없는 종류는 쏘지 않는다. 기대는 모두 종류 표에서 계산한다
    int kind = -1;
    for (size_t i = 0; i < kEnemyKinds.size(); ++i) {
        if (kEnemyKinds[i].ranged.range > 0.0f && kEnemyKinds[i].ranged.holdDistance > 0.0f) {
            kind = static_cast<int>(i);
            break;
        }
    }
    if (kind < 0) {
        reason = "원거리 공격과 멈춰 서는 거리가 있는 종류가 없다";
        return false;
    }
    const survivor::EnemyKindInfo& info = kEnemyKinds[static_cast<size_t>(kind)];
    const survivor::RangedAttack& r = info.ranged;
    if (r.holdDistance > r.range || r.holdDistance <= info.radius + kTuning.playerRadius || r.cooldown <= 0 ||
        kEnemyKinds[kBrute].ranged.range > 0.0f) {
        reason = "종류 표가 이 테스트의 전제(멈춰 서는 거리가 사거리 안이고 몸이 닿지 않음, 덩치는 근접)와 다르다";
        return false;
    }
    constexpr float kBeyondRange = 30.0f;
    constexpr float kBruteStart = -300.0f;
    constexpr int kShots = 3;
    World world;
    if (!Load(world, std::string(kIdleScript), reason)) {
        return false;
    }
    const float start = r.range + kBeyondRange;
    const int id = world.Enemies()[static_cast<size_t>(world.SpawnEnemy(kind, start, 0.0f))].id;
    world.SpawnEnemy(kBrute, kBruteStart, 0.0f);
    const int full = world.PlayerState().hp;
    const int settleTicks = static_cast<int>(std::ceil((start - r.holdDistance) / PerTick(info.speed))) + 1;
    const int total = std::max(settleTicks, r.cooldown) + r.cooldown * kShots;
    std::vector<int> seen;
    std::vector<int> fireTicks;
    int firstHitTick = -1;
    for (int t = 1; t <= total; ++t) {
        world.Step({});
        const Enemy* e = FindEnemy(world, id);
        if (!e) {
            reason = "원거리 적이 사라졌다";
            return false;
        }
        const float dist = DistanceTo(*e, 0.0f, 0.0f);
        if (dist < r.holdDistance - kTolerance) {
            reason = "멈춰 서는 거리 안으로 다가왔다: " + std::to_string(dist);
            return false;
        }
        if (t >= settleTicks && dist > r.holdDistance + kTolerance) {
            reason = "멈춰 서는 거리까지 다가가지 않았다: " + std::to_string(dist);
            return false;
        }
        if (!HitboxesOf(world, HitboxLook::Shot).empty()) {
            reason = "원거리 공격이 없는 종류가 쐈다";
            return false;
        }
        for (const Hitbox* h : HitboxesOf(world, r.shotLook)) {
            if (std::find(seen.begin(), seen.end(), h->id) != seen.end()) {
                continue;
            }
            seen.push_back(h->id);
            fireTicks.push_back(t);
            const float speed = std::hypot(h->vx, h->vy);
            if (!h->hostile || std::abs(speed - r.shotSpeed) > kTolerance || h->vx >= 0.0f ||
                std::abs(h->vy) > kTolerance || h->radius != r.shotRadius || h->damage != r.shotDamage) {
                reason = "적 탄의 속도·방향·크기·피해가 종류 표와 다르다";
                return false;
            }
            if (dist > r.range + kTolerance) {
                reason = "사거리 밖에서 쐈다: " + std::to_string(dist);
                return false;
            }
        }
        if (firstHitTick < 0 && world.PlayerState().hp != full) {
            firstHitTick = t;
            if (world.PlayerState().hp != full - r.shotDamage) {
                reason = "적 탄 피해가 종류 표와 다르다";
                return false;
            }
        }
    }
    if (fireTicks.size() < static_cast<size_t>(kShots) || fireTicks.front() < r.cooldown) {
        reason = "띄운 뒤 쿨타임이 지나 쏘지 않았다(쏜 수 " + std::to_string(fireTicks.size()) + ")";
        return false;
    }
    for (size_t i = 1; i < fireTicks.size(); ++i) {
        if (fireTicks[i] - fireTicks[i - 1] != r.cooldown) {
            reason = "쏘는 간격이 쿨타임과 다르다: " + std::to_string(fireTicks[i] - fireTicks[i - 1]);
            return false;
        }
    }
    if (firstHitTick < 0 || firstHitTick <= fireTicks.front()) {
        reason = "적 탄이 플레이어를 맞히지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunBossPhasesTest(std::string& reason) {
    // 보스: 체력이 절반보다 많으면 예고한 뒤 한 틱에 여러 탄을 사방으로 뿌리고 박쥐를 부르지 않는다.
    // 절반 아래로 깎이면 화를 내고(알림) 박쥐를 부르며 탄을 계속 쏜다
    const int lich = KindIndex("Lich");
    const int lichHp = kEnemyKinds[static_cast<size_t>(lich)].hp;
    const int cut = lichHp * 6 / 10;
    constexpr int kCutSecond = 8;
    // 정해진 시각에 보스 자리에 체력의 6할을 깎는 히트박스를 띄운다
    const std::string cutter = "script Director { initial state S { enter { wait until RunTicks >= " + std::to_string(kCutSecond) +
                               "s; SpawnHitbox(HitboxLook.Burst, NearestEnemyPos(1000.0), 30.0, " + std::to_string(cut) +
                               ", 1); } } }\n";
    World world;
    if (!Load(world, GameScripts({"Common", "Bosses/Lich"}) + cutter, reason)) {
        return false;
    }
    world.SetGodMode(true);
    world.SpawnScriptedEnemy("Lich", lich, 150.0f, 0.0f);
    bool warned = false;
    int maxVolley = 0;
    for (int t = 1; t < kCutSecond * framework::kTickRate; ++t) {
        const size_t shotsBefore = HitboxesOf(world, HitboxLook::Shot).size();
        world.Step({});
        const Enemy* boss = FirstOfKind(world, lich);
        if (!boss) {
            reason = "보스가 사라졌다";
            return false;
        }
        warned = warned || boss->scripted.warnTicks > 0;
        const int added = static_cast<int>(HitboxesOf(world, HitboxLook::Shot).size()) - static_cast<int>(shotsBefore);
        if (added > 0 && !warned) {
            reason = "예고 없이 탄을 쏘았다";
            return false;
        }
        maxVolley = std::max(maxVolley, added);
        if (world.EnemyCount() != 1) {
            reason = "첫 페이즈에 박쥐를 불렀다";
            return false;
        }
    }
    constexpr int kMinVolley = 4;
    if (maxVolley < kMinVolley) {
        reason = "첫 페이즈에 탄을 사방으로 뿌리지 않았다";
        return false;
    }
    bool banner = false;
    for (int t = 0; t < 8 * framework::kTickRate; ++t) {
        world.Step({});
        banner = banner || world.CurrentBanner().ticks > 0;
        const Enemy* boss = FirstOfKind(world, lich);
        if (!boss || boss->hp * 2 >= lichHp) {
            reason = "보스 체력이 절반 아래로 깎이지 않았다";
            return false;
        }
        if (banner && CountOfKind(world, kBat) > 0 && !HitboxesOf(world, HitboxLook::Shot).empty()) {
            return NoRuntimeErrors(world.RuntimeErrors(), reason);
        }
    }
    reason = banner ? "화난 뒤 박쥐를 부르거나 탄을 쏘지 않았다" : "화내는 알림이 없다";
    return false;
}

bool RunClearRunTest(std::string& reason) {
    // ClearRun 이면 결과 화면으로 넘어가 런 시간이 멈추고, 확정 입력으로 처음부터 다시 한다
    World world;
    constexpr int kClearTick = 10;
    if (!Load(world, "script Director { initial state S { enter { wait " + std::to_string(kClearTick) + "; ClearRun(); } } }\n",
              reason)) {
        return false;
    }
    StepIdle(world, kClearTick + 2);
    if (!world.PlayerState().cleared || !world.RunOver()) {
        reason = "ClearRun 이 런을 끝내지 않았다";
        return false;
    }
    const int64_t frozen = world.RunTicks();
    StepIdle(world, 30);
    if (world.RunTicks() != frozen) {
        reason = "클리어 뒤에도 런 시간이 흘렀다";
        return false;
    }
    Input confirm;
    confirm.confirmPressed = true;
    world.Step(confirm);
    if (world.RunOver() || world.RunTicks() != 0) {
        reason = "확정 입력으로 다시 시작하지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunDirectorRunRulesTest(std::string& reason) {
    // 실제 웨이브 시간표: 엘리트가 먼저 오고, 보스가 알림과 함께 나온 뒤, 시간이 되면 런을 클리어로 끝낸다.
    // 적 수를 낮게 두려고 매 틱 잡몹만 쓰러뜨리는 히트박스를 띄운다(피해 = 상자·보스가 아닌 종류의 최대 체력이라
    // 엘리트·보스는 한 틱에 쓰러지지 않는다)
    int sweep = 0;
    for (const survivor::EnemyKindInfo& kind : kEnemyKinds) {
        if (!kind.chest && !kind.boss) {
            sweep = std::max(sweep, kind.hp);
        }
    }
    const std::string sweeper = "script Progression { initial state S { update { SpawnHitbox(HitboxLook.Burst, PlayerPos, 1000.0, " +
                                std::to_string(sweep) + ", 1); } } }\n";
    World world;
    if (!Load(world, GameScripts({"Common", "Run/Director", "Enemies/Encircle", "Enemies/Charger", "Bosses/Lich"}) + sweeper, reason)) {
        return false;
    }
    world.SetGodMode(true);
    const int knight = KindIndex("Knight");
    const int lich = KindIndex("Lich");
    int64_t knightTick = -1;
    int64_t lichTick = -1;
    bool lichBanner = false;
    constexpr int kLimit = 10 * 60 * framework::kTickRate;
    for (int t = 0; t < kLimit && !world.RunOver(); ++t) {
        world.Step({});
        if (knightTick < 0 && FirstOfKind(world, knight)) {
            knightTick = world.RunTicks();
        }
        if (lichTick < 0 && FirstOfKind(world, lich)) {
            lichTick = world.RunTicks();
            lichBanner = world.CurrentBanner().ticks > 0;
        }
        if (!world.RuntimeErrors().empty()) {
            break;
        }
    }
    if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
        return false;
    }
    if (knightTick < 0 || lichTick < 0 || !world.PlayerState().cleared) {
        reason = "엘리트·보스·클리어 가운데 일어나지 않은 것이 있다";
        return false;
    }
    if (!(knightTick < lichTick && lichTick < world.RunTicks()) || !lichBanner) {
        reason = "엘리트 → 보스(알림) → 클리어 순서가 아니다";
        return false;
    }
    return true;
}


// World::LoadScripts·ReloadScripts 는 폴더 읽기 함수 포인터만 받으므로 테스트가 고른 스크립트 묶음을 정적 목록으로 넘긴다
std::vector<loom::FolderFile>& DirectorFiles() {
    static std::vector<loom::FolderFile> files;
    return files;
}

bool ReadDirectorFiles(const fs::path&, std::string_view, std::string_view, std::vector<loom::FolderFile>& out, std::string&) {
    out = DirectorFiles();
    return true;
}

bool RunDirectorReloadTest(std::string& reason) {
    // 웨이브 스폰 칸은 런 시각(RunTicks)에서 계산하므로, 런 중간에 핫 리로드로 Director 를 다시 띄워도 리로드하지 않은 런과 같은 틱에
    // 같은 수만큼 스폰한다(엘리트가 한 번 더 나오거나 물결 박자가 밀리지 않는다). 첫 기사가 나온 틱 바로 뒤와 물결 박자에서 벗어난 틱에
    // 한 번씩 리로드한다. 적 수가 상한에 닿지 않게 매 틱 잡몹을 쓰러뜨리는 히트박스를 띄우므로 틱마다 처치 수가 곧 그 틱에 스폰한 잡몹 수다
    int sweep = 0;
    for (const survivor::EnemyKindInfo& kind : kEnemyKinds) {
        if (!kind.chest && !kind.boss) {
            sweep = std::max(sweep, kind.hp);
        }
    }
    // reload 하면 run 스크립트의 update 는 다음 틱부터 돌므로 enter 의 고리로 매 틱 띄운다
    const std::string sweeper = "script Progression { initial state S { enter { while (true) { SpawnHitbox(HitboxLook.Burst, PlayerPos, 1000.0, " +
                                std::to_string(sweep) + ", 1); wait 1; } } } }\n";
    // 읽기 함수 계약대로 상대 경로 오름차순이다
    DirectorFiles() = {
        {"Common.loom", ReadAll(ScriptDir() / "Common.loom")},
        {"Enemies/Charger.loom", ReadAll(ScriptDir() / "Enemies/Charger.loom")},
        {"Enemies/Encircle.loom", ReadAll(ScriptDir() / "Enemies/Encircle.loom")},
        {"Run/Director.loom", ReadAll(ScriptDir() / "Run/Director.loom")},
        {"Sweeper.loom", sweeper},
    };
    World plain;
    World reloaded;
    for (World* w : {&plain, &reloaded}) {
        std::string error;
        w->SetSeed(7);
        if (!w->LoadScripts(ScriptDir(), error, ReadDirectorFiles)) {
            reason = "스크립트 로드 실패: " + error;
            return false;
        }
        w->SetGodMode(true);
    }
    const int knight = KindIndex("Knight");
    // 기사마다 처음 본 런 틱
    auto watchKnights = [knight](const World& w, std::vector<int>& seen, std::vector<int64_t>& at) {
        for (const Enemy& e : w.Enemies()) {
            if (e.kind == knight && std::ranges::find(seen, e.id) == seen.end()) {
                seen.push_back(e.id);
                at.push_back(w.RunTicks());
            }
        }
    };
    std::vector<int> seenPlain;
    std::vector<int> seenReloaded;
    std::vector<int64_t> knightsPlain;
    std::vector<int64_t> knightsReloaded;
    constexpr size_t kKnights = 2;      // 리로드 뒤 다음 기사가 나올 때까지 본다
    constexpr int kOffBeatTicks = 613;  // 두 번째 리로드는 첫 리로드 뒤 이만큼 지나서 한다. 소수라 물결 간격과 박자가 맞지 않는다(자리 잡기 값)
    constexpr int kLimit = 10 * 60 * framework::kTickRate;
    int firstReload = -1;
    int reloads = 0;
    for (int t = 0; t < kLimit && knightsPlain.size() < kKnights; ++t) {
        plain.Step({});
        reloaded.Step({});
        watchKnights(plain, seenPlain, knightsPlain);
        watchKnights(reloaded, seenReloaded, knightsReloaded);
        if (plain.Kills() != reloaded.Kills() || plain.EnemyCount() != reloaded.EnemyCount() || knightsPlain != knightsReloaded) {
            reason = "리로드한 런의 스폰이 리로드하지 않은 런과 다르다(런 틱 " + std::to_string(plain.RunTicks()) + ", 리로드 " +
                     std::to_string(reloads) + "번, 처치 " + std::to_string(plain.Kills()) + "/" + std::to_string(reloaded.Kills()) +
                     ", 기사 " + std::to_string(knightsPlain.size()) + "/" + std::to_string(knightsReloaded.size()) + ")";
            return false;
        }
        const bool reloadNow = (firstReload < 0 && knightsPlain.size() == 1) || (firstReload >= 0 && reloads == 1 && t == firstReload + kOffBeatTicks);
        if (reloadNow) {
            std::string error;
            if (!reloaded.ReloadScripts(ScriptDir(), error, ReadDirectorFiles)) {
                reason = "핫 리로드 실패: " + error;
                return false;
            }
            firstReload = firstReload < 0 ? t : firstReload;
            reloads++;
        }
    }
    if (knightsPlain.size() != kKnights || reloads != 2) {
        reason = "검사 배치가 틀렸다: 기사 " + std::to_string(knightsPlain.size()) + "명, 리로드 " + std::to_string(reloads) + "번";
        return false;
    }
    return NoRuntimeErrors(plain.RuntimeErrors(), reason) && NoRuntimeErrors(reloaded.RuntimeErrors(), reason);
}


// 조작 배치 표가 샘플 게임 셋의 배치(input_test::SampleLayout)와 같은지
bool RunControlBindingsTest(std::string& reason) {
    const std::string diff = input_test::FirstDifference(survivor::ControlBindings(), input_test::SampleLayout());
    if (!diff.empty()) {
        reason = "샘플 배치와 다른 칸: " + diff;
        return false;
    }
    return true;
}

}  // namespace

void RunSurvivorTests(int& passed, int& failed) {
    RunTest("Survivor/player_move", RunPlayerMoveTest, passed, failed);
    RunTest("Survivor/enemy_chase", RunEnemyChaseTest, passed, failed);
    RunTest("Survivor/separation", RunSeparationTest, passed, failed);
    RunTest("Survivor/separation_mixed", RunSeparationMixedTest, passed, failed);
    RunTest("Survivor/grid_reach", RunGridReachTest, passed, failed);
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
    RunTest("Survivor/skill_stat_restart", RunSkillStatRestartTest, passed, failed);
    RunTest("Survivor/game_scripts", RunGameScriptsTest, passed, failed);
    RunTest("Survivor/reload_keeps_progress", RunReloadKeepsProgressTest, passed, failed);
    RunTest("Survivor/determinism", RunDeterminismTest, passed, failed);
    RunTest("Survivor/squad_center", RunSquadCenterTest, passed, failed);
    RunTest("Survivor/squad_ring", RunSquadRingTest, passed, failed);
    RunTest("Survivor/scripted_enemy", RunScriptedEnemyTest, passed, failed);
    RunTest("Survivor/tier_kill", RunTierKillTest, passed, failed);
    RunTest("Survivor/tier_reload", RunTierReloadTest, passed, failed);
    RunTest("Survivor/bench_tiers", RunBenchTiersTest, passed, failed);
    RunTest("Survivor/director_squad_wave", RunDirectorSquadWaveTest, passed, failed);
    RunTest("Survivor/slash_tracks", RunSlashTracksTest, passed, failed);
    RunTest("Survivor/firebomb_chain", RunFirebombChainTest, passed, failed);
    RunTest("Survivor/wait_hitbox_end", RunWaitHitboxEndTest, passed, failed);
    RunTest("Survivor/more_passives", RunMorePassivesTest, passed, failed);
    RunTest("Survivor/evolution", RunEvolutionTest, passed, failed);
    RunTest("Survivor/holybolt_override", RunHolyBoltOverrideTest, passed, failed);
    RunTest("Survivor/kill_reaction", RunKillReactionTest, passed, failed);
    RunTest("Survivor/elite_dash", RunEliteDashTest, passed, failed);
    RunTest("Survivor/elite_chest", RunEliteChestTest, passed, failed);
    RunTest("Survivor/chest_opens", RunChestOpensTest, passed, failed);
    RunTest("Survivor/enemy_shot", RunEnemyShotTest, passed, failed);
    RunTest("Survivor/ranged_swarm", RunRangedSwarmTest, passed, failed);
    RunTest("Survivor/boss_phases", RunBossPhasesTest, passed, failed);
    RunTest("Survivor/clear_run", RunClearRunTest, passed, failed);
    RunTest("Survivor/director_run_rules", RunDirectorRunRulesTest, passed, failed);
    RunTest("Survivor/director_reload", RunDirectorReloadTest, passed, failed);
    RunTest("Survivor/script_seed", RunScriptSeedTest, passed, failed);
    RunTest("Survivor/control_bindings", RunControlBindingsTest, passed, failed);
}
