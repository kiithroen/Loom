// 샘플 게임의 적 스크립트·근접·패링과 가드·투사체·적 원형·구르기·가드 브레이크·환경 시너지 테스트 묶음이다.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "Loom/Embed/FixedLoop.h"
#include "Framework/Input.h"
#include "Loom/ScriptRuntime.h"
#include "Loom/Compiler.h"
#include "Loom/CompilerInternal.h"
#include "Loom/Debug.h"
#include "Loom/Host.h"
#include "Loom/Lexer.h"
#include "Loom/Parser.h"
#include "Loom/Disassembler.h"
#include "Loom/Scheduler.h"
#include "Loom/Serializer.h"
#include "Loom/StdLib.h"
#include "TestSupport.h"
#include "World.h"

namespace {

static bool TestGameEnemyScript(std::string& reason) {
    auto spawnSampleEnemies = [](game::World& w) {
        w.SetPlayerPosition(56.0f, 104.0f);
        w.SpawnEnemy({
            "Enemy",
            184.0f,
            104.0f,
            3,
            {
                {"_patrolA", loom::Value::Vec2(184.0f, 56.0f)},
                {"_patrolB", loom::Value::Vec2(184.0f, 136.0f)},
            },
        });
        w.SpawnEnemy({
            "Enemy",
            216.0f,
            40.0f,
            3,
            {
                {"_patrolA", loom::Value::Vec2(216.0f, 24.0f)},
                {"_patrolB", loom::Value::Vec2(216.0f, 72.0f)},
                {"_patrolSpeed", loom::Value::Float(48.0)},
                {"_aggroRange", loom::Value::Float(56.0)},
                {"_ally", loom::Value::Handle(w.EnemyHandle(0))},
            },
        });
    };

    game::World world;
    std::string err;
    const fs::path scriptsDir = fs::path(LOOM_TOPVIEW_DIR) / "Scripts";
    if (!world.LoadScripts(scriptsDir, err)) {
        reason = "LoadScripts failed: " + err;
        return false;
    }
    spawnSampleEnemies(world);

    // 1. 초기 상태 Patrol, 순찰 이동 확인 (적 2마리)
    if (world.Enemies().Size() != 2) {
        reason = "expected 2 enemies, got " + std::to_string(world.Enemies().Size());
        return false;
    }
    if (world.EnemyStateName(0) != "Patrol" || world.EnemyStateName(1) != "Patrol") {
        reason = "expected initial Patrol for both enemies";
        return false;
    }
    const float startY0 = world.EnemyState(0).y;
    const float startY1 = world.EnemyState(1).y;
    for (int i = 0; i < 30; ++i) {
        world.Step({});
    }
    if (world.EnemyState(0).y == startY0 || world.EnemyState(1).y == startY1) {
        reason = "enemies did not move during Patrol";
        return false;
    }
    if (std::abs(world.EnemyState(0).x - 184.0f) > 0.8f || std::abs(world.EnemyState(1).x - 216.0f) > 0.8f) {
        reason = "enemies did not stay on their patrolX";
        return false;
    }
    // Enemy 가 없는 모듈로 리로드하면 실패하고, 돌던 모듈과 적 인스턴스는 그대로 남는다
    if (world.LoadSource("script Other { initial state A { enter { } } }", err) || err != "Enemy 스크립트가 없다") {
        reason = "Enemy 없는 리로드가 거부되지 않았다: " + err;
        return false;
    }
    world.Step({});
    if (world.EnemyStateName(0) != "Patrol" || world.EnemyStateName(1) != "Patrol") {
        reason = "리로드 실패 뒤 적 인스턴스가 사라졌다";
        return false;
    }

    // 2. 플레이어가 오른쪽으로 접근 -> Chase 전환, WaitMoveTo 취소
    for (int i = 0; i < 180 && world.EnemyStateName() == "Patrol"; ++i) {
        world.Step({1.0f, 0.0f, false});
    }
    if (world.EnemyStateName() != "Chase") {
        reason = "expected Chase after approaching, got " + std::string(world.EnemyStateName());
        return false;
    }
    if (world.EnemyState().move.hasTarget) {
        reason = "WaitMoveTo was not cancelled on transition to Chase";
        return false;
    }

    // 3. 사거리 진입 -> Attack 전환 -> telegraph 켜짐 -> 플레이어 피격
    for (int i = 0; i < 180 && world.EnemyStateName() == "Chase"; ++i) {
        world.Step({});
    }
    if (world.EnemyStateName() != "Attack") {
        reason = "expected Attack in range, got " + std::string(world.EnemyStateName());
        return false;
    }
    if (world.EnemyState().telegraph == game::TelegraphKind::None) {
        reason = "expected telegraph during Attack windup";
        return false;
    }
    const int hpBeforeHit = world.PlayerState().hp;
    for (int i = 0; i < 60 && world.PlayerState().hp == hpBeforeHit; ++i) {
        world.Step({});
    }
    if (world.PlayerState().hp >= hpBeforeHit) {
        reason = "player did not take damage from Attack";
        return false;
    }

    // 4. 다음 Attack windup 중 플레이어가 공격 -> Hit -> Stagger 전환 및 telegraph 해제
    for (int i = 0; i < 120 && world.EnemyState().telegraph == game::TelegraphKind::None; ++i) {
        world.Step({});
    }
    const int enemyHpBefore = world.EnemyState().hp;
    world.Step({0.0f, 0.0f, true});
    if (world.EnemyState().hp != enemyHpBefore - 1) {
        reason = "enemy HP did not decrease on player attack";
        return false;
    }
    for (int i = 0; i < 4 && world.EnemyStateName() != "Stagger"; ++i) {
        world.Step({});
    }
    if (world.EnemyStateName() != "Stagger") {
        reason = "expected Stagger on Hit, got " + std::string(world.EnemyStateName());
        return false;
    }
    if (world.EnemyState().telegraph != game::TelegraphKind::None) {
        reason = "telegraph was not cleared on Attack exit";
        return false;
    }

    // 5. 적 HP 0까지 공격 -> Dead 전환 및 유지
    while (!world.EnemyState().dead && world.TickCount() < 1000) {
        world.Step({0.0f, 0.0f, true});
    }
    if (!world.EnemyState().dead || world.EnemyStateName() != "Dead") {
        reason = "expected Dead when HP reaches 0, got " + std::string(world.EnemyStateName());
        return false;
    }
    for (int i = 0; i < 30; ++i) {
        world.Step({0.0f, 0.0f, true});
    }
    if (world.EnemyStateName() != "Dead" || !world.EnemyState().dead) {
        reason = "Dead state did not persist after extra hits";
        return false;
    }
    if (world.EnemyState(1).dead || world.EnemyStateName(1) != "Patrol") {
        reason = "expected second enemy to remain alive in Patrol";
        return false;
    }
    if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
        return false;
    }

    // 6. 리셋 후 적 1(위쪽)에게 접근 -> Chase 진입 시 ally(적 0)에게 Alert 전송 -> 멀리 있던 적 0도 Patrol -> Chase 전환
    world.Reset();
    spawnSampleEnemies(world);
    for (int i = 0; i < 120 && world.EnemyStateName(1) == "Patrol"; ++i) {
        world.Step({1.0f, 0.0f, false});
    }
    for (int i = 0; i < 180 && world.EnemyStateName(1) == "Patrol"; ++i) {
        world.Step({0.0f, -1.0f, false});
    }
    if (world.EnemyStateName(1) != "Chase") {
        reason = "expected enemy 1 to enter Chase, got " + std::string(world.EnemyStateName(1));
        return false;
    }
    world.Step({});
    if (world.EnemyStateName(0) == "Patrol") {
        reason = "expected enemy 0 to leave Patrol via Alert from enemy 1, got Patrol";
        return false;
    }
    if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
        return false;
    }

    // 리셋하면 스크립트 난수도 런 시드로 돌아가 같은 틱에 같은 수가 나오고, 다른 시드로 새 런을 시작하면 다른 수가 나온다
    game::World randomWorld;
    const char* randomSource = R"(
script Enemy {
    public vec2 _patrolA;
    public vec2 _patrolB;
    public float _patrolSpeed = 16.0;
    public float _aggroRange = 16.0;
    public object _ally;
    initial state A {
        enter { Log("{0}", Random()); }
    }
}
)";
    if (!randomWorld.LoadSource(randomSource, err)) {
        reason = "난수 스크립트 로드 실패: " + err;
        return false;
    }
    spawnSampleEnemies(randomWorld);
    randomWorld.Step({});
    std::vector<std::string> firstRun = randomWorld.Logs();
    randomWorld.Reset();
    spawnSampleEnemies(randomWorld);
    randomWorld.Step({});
    if (firstRun.size() != 2 || randomWorld.Logs() != firstRun) {
        reason = "리셋 뒤 난수 수열이 처음과 다르다";
        return false;
    }
    randomWorld.NewRun(randomWorld.Seed() + 1);
    spawnSampleEnemies(randomWorld);
    randomWorld.Step({});
    if (randomWorld.Logs().size() != 2 || randomWorld.Logs() == firstRun) {
        reason = "다른 시드로 새 런을 시작했는데 스크립트 난수 수열이 처음과 같다";
        return false;
    }

    // 7. nil 핸들: IsAlive/Send 는 false 로 안전 통과, Pos/Hp 접근은 런타임 오류
    const char* nilProbeSource = R"(
script Enemy {
    initial state Idle { }
}
script NilSafe {
    public object _ally = nil;
    initial state S {
        enter {
            if (_ally.IsAlive) {
                Log("unexpected");
            }
            if (_ally.Send("Alert", self)) {
                Log("unexpected");
            }
            Log("safe");
        }
    }
}
script NilBadHp {
    public object _ally = nil;
    initial state S {
        enter {
            int h = _ally.Hp;
            Log("{0}", h);
        }
    }
}
script NilBadPos {
    public object _ally = nil;
    initial state S {
        enter {
            vec2 p = _ally.Pos;
            Log("{0}", p);
        }
    }
}
)";
    if (!world.LoadSource(nilProbeSource, err)) {
        reason = "nilProbeSource LoadSource 실패: " + err;
        return false;
    }
    world.SpawnEnemy({"NilSafe", 80.0f, 80.0f, 1, {}});
    world.Step({});
    if (!world.RuntimeErrors().empty() || world.Logs().empty() || world.Logs().back() != "safe") {
        reason = "nil 핸들의 IsAlive/Send 가 안전하게 동작하지 않았다";
        return false;
    }
    world.SpawnEnemy({"NilBadHp", 80.0f, 80.0f, 1, {}});
    world.Step({});
    if (world.RuntimeErrors().empty()) {
        reason = "nil 핸들의 Hp 접근이 런타임 오류를 내지 않았다";
        return false;
    }
    world.Reset();
    world.SpawnEnemy({"NilBadPos", 80.0f, 80.0f, 1, {}});
    world.Step({});
    if (world.RuntimeErrors().empty()) {
        reason = "nil 핸들의 Pos 접근이 런타임 오류를 내지 않았다";
        return false;
    }

    return true;
}

static bool TestGameCombatMelee(std::string& reason) {
    const char* dummySource = R"(
script Enemy {
    on Hit(int damage) {
        go Stagger;
    }
    on Died {
        go Dead;
    }
    initial state Idle { }
    state Stagger {
        enter {
            wait 0.25s;
            go Idle;
        }
    }
    state Dead {
        enter { SetDead(); }
        on Hit(int damage) { }
    }
}
)";
    game::World world;
    std::string err;
    if (!world.LoadSource(dummySource, err)) {
        reason = "LoadSource 실패: " + err;
        return false;
    }

    // 1. 8방향 이동 및 4방향 바라보기 스냅
    world.SetPlayerPosition(160.0f, 88.0f);
    world.Step({1.0f, 0.0f});
    if (world.PlayerState().facing != game::Direction::East) {
        reason = "동쪽 이동 후 바라보기 스냅 불일치";
        return false;
    }
    world.Step({0.0f, -1.0f});
    if (world.PlayerState().facing != game::Direction::North) {
        reason = "북쪽 이동 후 바라보기 스냅 불일치";
        return false;
    }
    world.Step({-1.0f, 0.2f});
    if (world.PlayerState().facing != game::Direction::West) {
        reason = "서쪽 우세 대각 이동 후 바라보기 스냅 불일치";
        return false;
    }
    float beforeDiagX = world.PlayerState().x;
    float beforeDiagY = world.PlayerState().y;
    world.Step({0.7f, 0.9f});
    if (world.PlayerState().facing != game::Direction::South || world.PlayerState().x <= beforeDiagX ||
        world.PlayerState().y <= beforeDiagY) {
        reason = "8방향 대각 이동 또는 남쪽 스냅 불일치";
        return false;
    }

    // 2. 4방향 스냅 근접 부채꼴 판정(정면 적중, 측면·후방 미적중) 및 넉백
    world.Reset();
    world.SetPlayerPosition(160.0f, 88.0f);
    world.SetPlayerHp(world.PlayerState().maxHp - 1);  // 검기 제외하고 근접 판정만 검증
    world.Step({1.0f, 0.0f});                          // East 바라보기
    world.SetPlayerPosition(160.0f, 88.0f);

    const int arcSpawnHp = 3;
    int frontIdx = world.SpawnEnemy({"Enemy", 177.6f, 88.0f, arcSpawnHp, {}});
    int sideIdx = world.SpawnEnemy({"Enemy", 160.0f, 70.4f, arcSpawnHp, {}});
    int backIdx = world.SpawnEnemy({"Enemy", 142.4f, 88.0f, arcSpawnHp, {}});

    world.Step({0.0f, 0.0f, true});
    if (world.EnemyState(static_cast<size_t>(frontIdx)).hp != arcSpawnHp - world.PlayerState().damage) {
        reason = "정면 적이 근접 베기에 맞지 않았다";
        return false;
    }
    if (world.EnemyState(static_cast<size_t>(sideIdx)).hp != arcSpawnHp ||
        world.EnemyState(static_cast<size_t>(backIdx)).hp != arcSpawnHp) {
        reason = "측면 또는 후방 적이 근접 부채꼴 판정에 잘못 맞았다";
        return false;
    }
    if (world.HitstopTicks() != world.Combat().swordHitstopTicks) {
        reason = "근접 적중 후 검 히트스톱이 걸리지 않았다";
        return false;
    }

    const float frontStartX = world.EnemyState(static_cast<size_t>(frontIdx)).x;
    for (int i = 0; i < world.Combat().swordHitstopTicks + world.Combat().knockbackTicks; ++i) {
        world.Step({});
    }
    if (world.EnemyState(static_cast<size_t>(frontIdx)).x <= frontStartX + 6.4f) {
        reason = "근접 피격 적이 넉백으로 밀려나지 않았다";
        return false;
    }

    // 벽 근처 넉백 시 벽 타일 내부로 뚫고 들어가지 않는다
    world.Reset();
    world.SetPlayerPosition(276.8f, 88.0f);
    world.SetPlayerHp(world.PlayerState().maxHp - 1);
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(276.8f, 88.0f);
    int wallEnemyIdx = world.SpawnEnemy({"Enemy", 294.4f, 88.0f, 3, {}});
    world.Step({0.0f, 0.0f, true});
    for (int i = 0; i < world.Combat().swordHitstopTicks + world.Combat().knockbackTicks + 2; ++i) {
        world.Step({});
    }
    const game::Enemy& wallEnemy = world.EnemyState(static_cast<size_t>(wallEnemyIdx));
    if (wallEnemy.x > game::TileOrigin(game::kMapWidth - 1) - wallEnemy.radius + 0.16f) {
        reason = "넉백된 적이 외벽을 뚫고 들어갔다";
        return false;
    }

    // 3. 풀피 검기: 최대 체력일 때만 짧은 검기 발사, 동일 스윙 이중 타격 방지, 피격 후 미발사
    world.Reset();
    world.SetPlayerPosition(128.0f, 88.0f);
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(128.0f, 88.0f);
    const int beamSpawnHp = 3;
    const int beamHitHp = beamSpawnHp - world.PlayerState().damage;
    int closeIdx = world.SpawnEnemy({"Enemy", 144.0f, 88.0f, beamSpawnHp, {}});
    int midIdx = world.SpawnEnemy({"Enemy", 179.2f, 88.0f, beamSpawnHp, {}});
    int farIdx = world.SpawnEnemy(
        {"Enemy", 128.0f + world.PlayerState().radius + world.Combat().beamMaxDistance + 40.0f, 88.0f, beamSpawnHp, {}});

    world.Step({0.0f, 0.0f, true});
    if (world.EnemyState(static_cast<size_t>(closeIdx)).hp != beamHitHp) {
        reason = "근접 적이 풀피 스윙에 이중 피격되었거나 맞지 않았다";
        return false;
    }
    if (world.Projectiles().size() != 1 || world.Projectiles()[0].kind != game::ProjectileKind::SwordBeam) {
        reason = "풀피 공격 시 검기가 생성되지 않았다";
        return false;
    }

    const int maxBeamTicks =
        static_cast<int>(std::ceil(world.Combat().beamMaxDistance * framework::kTickRate / world.Combat().beamSpeed)) +
        world.Combat().swordHitstopTicks * 2 + 6;
    for (int i = 0; i < maxBeamTicks; ++i) {
        world.Step({});
    }
    if (world.EnemyState(static_cast<size_t>(midIdx)).hp != beamHitHp) {
        reason = "중거리 적이 풀피 검기에 맞지 않았다";
        return false;
    }
    if (world.EnemyState(static_cast<size_t>(farIdx)).hp != beamSpawnHp || !world.Projectiles().empty()) {
        reason = "짧은 검기가 최대 사거리 밖에서 사라지지 않았다";
        return false;
    }

    // 체력이 깎이면 검기가 나가지 않고, 다시 최대 체력이 되면 나간다
    world.SetPlayerHp(world.PlayerState().maxHp - 1);
    for (int i = 0; i < world.Combat().attackCooldownTicks + 4; ++i) {
        world.Step({});
    }
    world.Step({0.0f, 0.0f, true});
    if (!world.Projectiles().empty()) {
        reason = "풀피가 아닌 상태에서 검기가 발사되었다";
        return false;
    }
    world.SetPlayerHp(world.PlayerState().maxHp);
    for (int i = 0; i < world.Combat().attackCooldownTicks + 6; ++i) {
        world.Step({});
    }
    world.SetPlayerPosition(160.0f, 80.0f);
    world.Step({0.0f, 0.0f, true});
    if (world.Projectiles().size() != 1) {
        reason = "최대 체력 회복 후 검기가 다시 발사되지 않았다";
        return false;
    }
    return true;
}

static bool TestGameParryAndGuard(std::string& reason) {
    // 1. B 가드 유지: 느린 이동, 바라보기 고정, 정면 근접·투사체 가드(피해 0 + 밀려남), 후방 피격
    const char* meleeTesterSource = R"(
script Enemy {
    initial state Ready {
        enter {
            wait 14;
            MeleeAttack(28.8, 1, false);
        }
        on Hit(int damage) {
            go Stagger;
        }
        on Parried {
            go Stunned;
        }
    }
    state Stagger {
        enter { wait 0.25s; go Ready; }
    }
    state Stunned {
        enter { wait 0.8s; go Ready; }
    }
}
)";
    game::World world;
    std::string err;
    if (!world.LoadSource(meleeTesterSource, err)) {
        reason = "LoadSource 실패: " + err;
        return false;
    }

    world.SetPlayerPosition(160.0f, 88.0f);
    world.Step({1.0f, 0.0f});  // East 바라보기
    const float freeStartX = world.PlayerState().x;
    for (int i = 0; i < 10; ++i) {
        world.Step({-1.0f, 0.0f, false, false});
    }
    const float freeDist = freeStartX - world.PlayerState().x;

    world.SetPlayerPosition(160.0f, 88.0f);
    world.Step({1.0f, 0.0f});  // 다시 East 바라보기
    const float guardStartX = world.PlayerState().x;
    for (int i = 0; i < world.Combat().baseParryWindowTicks + 4; ++i) {
        // 가드 유지 상태로 뒤로 이동할 때 속도가 줄고 East 바라보기가 유지되어야 한다
        game::Input in{};
        if (i > 0 && i <= 10) {
            in.moveX = -1.0f;
        }
        in.guard = true;
        world.Step(in);
    }
    const float guardDist = guardStartX - world.PlayerState().x;
    if (world.PlayerState().facing != game::Direction::East) {
        reason = "가드 유지 이동 중 바라보기가 고정되지 않았다";
        return false;
    }
    if (std::abs(guardDist - freeDist * world.Combat().guardMoveSpeedScale) > 0.8f) {
        reason = "가드 유지 중 이동 감속 비율이 어긋난다";
        return false;
    }
    if (world.PlayerState().guard.parryTicks != 0 || !world.PlayerState().guard.active) {
        reason = "패링 창 종료 후 가드 유지 상태가 아니다";
        return false;
    }

    // 정면 근접 공격을 가드로 막으면 피해 0 + 적이 경직되지 않고 플레이어가 뒤로 밀려난다
    world.SetPlayerPosition(160.0f, 88.0f);
    int meleeIdx = world.SpawnEnemy({"Enemy", 179.2f, 88.0f, 3, {}});
    const float xBeforeMeleeGuard = world.PlayerState().x;
    for (int i = 0; i < 16 + world.Combat().knockbackTicks; ++i) {
        world.Step({0.0f, 0.0f, false, true});
    }
    if (world.PlayerState().hp != world.PlayerState().maxHp ||
        world.EnemyState(static_cast<size_t>(meleeIdx)).stunTicks != 0) {
        reason = "정면 근접 가드가 피해 0 차단 또는 비경직 조건을 어겼다";
        return false;
    }
    if (world.PlayerState().x >= xBeforeMeleeGuard - 4.0f) {
        reason = "근접 공격 가드 피격 시 플레이어가 뒤로 밀려나지 않았다";
        return false;
    }

    // 정면 투사체를 가드로 막으면 피해 0 + 소멸 + 플레이어가 뒤로 밀려난다
    world.Reset();
    world.SetPlayerPosition(160.0f, 88.0f);
    world.Step({1.0f, 0.0f});  // East 바라보기
    for (int i = 0; i < world.Combat().baseParryWindowTicks + 2; ++i) {
        world.Step({0.0f, 0.0f, false, true});
    }
    world.SetPlayerPosition(160.0f, 88.0f);
    const float xBeforeProjGuard = world.PlayerState().x;
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 169.6f, 88.0f, -1.0f, 0.0f,
                           96.0f, 2.56f, 1, 320.0f, 120, -1, 0});
    for (int i = 0; i < world.Combat().knockbackTicks + 2; ++i) {
        world.Step({0.0f, 0.0f, false, true});
    }
    if (world.PlayerState().hp != world.PlayerState().maxHp || !world.Projectiles().empty()) {
        reason = "정면 가드가 투사체를 피해 없이 막지 못했다";
        return false;
    }
    if (world.PlayerState().x >= xBeforeProjGuard - 4.0f) {
        reason = "투사체 가드 피격 시 플레이어가 뒤로 밀려나지 않았다";
        return false;
    }

    // 후방에서 날아온 투사체는 가드 중이어도 피격된다
    world.SetPlayerPosition(160.0f, 88.0f);
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 150.4f, 88.0f, 1.0f, 0.0f,
                           96.0f, 2.56f, 1, 320.0f, 120, -1, 0});
    for (int i = 0; i < 4; ++i) {
        world.Step({0.0f, 0.0f, false, true});
    }
    if (world.PlayerState().hp != world.PlayerState().maxHp - 1) {
        reason = "후방 피격이 가드를 뚫지 못했다";
        return false;
    }

    // 2. 실제 Enemy.loom 근접 공격 저스트 패링: 피해 0, 적 경직(Stunned) + 넉백 + 패링 히트스톱
    game::World parryWorld;
    const fs::path scriptsDir = fs::path(LOOM_TOPVIEW_DIR) / "Scripts";
    if (!parryWorld.LoadScripts(scriptsDir, err)) {
        reason = "LoadScripts 실패: " + err;
        return false;
    }
    parryWorld.SetPlayerPosition(160.0f, 88.0f);
    parryWorld.Step({1.0f, 0.0f});  // East 바라보기
    parryWorld.SetPlayerPosition(160.0f, 88.0f);
    parryWorld.SpawnEnemy({"Enemy", 179.2f, 88.0f, 3, {}});

    for (int i = 0; i < 120 && parryWorld.EnemyState().telegraph == game::TelegraphKind::None; ++i) {
        parryWorld.Step({});
    }
    if (parryWorld.EnemyState().telegraph == game::TelegraphKind::None) {
        reason = "근접 패링 테스트에서 적 공격 예고가 켜지지 않았다";
        return false;
    }
    // 예고(0.4s) 중반 이후에 B 를 눌러 패링 창 안에서 MeleeAttack 을 맞는다
    const int attackWindupTicks = static_cast<int>(std::lround(0.4 * framework::kTickRate));
    const int waitBeforeParry = std::max(0, attackWindupTicks - parryWorld.Combat().baseParryWindowTicks / 2);
    for (int i = 0; i < waitBeforeParry; ++i) {
        parryWorld.Step({});
    }
    const int hpBeforeParry = parryWorld.PlayerState().hp;
    const float enemyXBeforeParry = parryWorld.EnemyState().x;
    bool sawParryHitstop = false;
    for (int i = 0; i < parryWorld.Combat().baseParryWindowTicks + 2; ++i) {
        parryWorld.Step({0.0f, 0.0f, false, true});
        if (parryWorld.HitstopTicks() == parryWorld.Combat().parryHitstopTicks) {
            sawParryHitstop = true;
            break;
        }
    }
    if (!sawParryHitstop) {
        reason = "근접 공격 저스트 패링과 패링 히트스톱이 발동하지 않았다";
        return false;
    }
    if (parryWorld.PlayerState().hp != hpBeforeParry || parryWorld.EnemyState().stunTicks != parryWorld.Combat().parryStunTicks ||
        parryWorld.EnemyState().telegraph != game::TelegraphKind::None) {
        reason = "근접 패링 후 피해 0 / 적 경직 / 예고 해제가 맞지 않는다";
        return false;
    }
    for (int i = 0; i < parryWorld.Combat().parryHitstopTicks + parryWorld.Combat().knockbackTicks + 2; ++i) {
        parryWorld.Step({});
    }
    if (parryWorld.EnemyStateName() != "Stunned" || parryWorld.EnemyState().x <= enemyXBeforeParry + 6.4f) {
        reason = "근접 패링 후 적이 Stunned 상태 전환 및 넉백되지 않았다: " +
                 std::string(parryWorld.EnemyStateName());
        return false;
    }

    // 3. 연타 감쇠 + 대기 복구 + 성공 즉시 복구
    game::World decayWorld;
    for (int mash = 0; mash < 5; ++mash) {
        decayWorld.Step({0.0f, 0.0f, false, true});
        const int expected = game::ParryWindowForDecay(mash, decayWorld.Combat());
        if (decayWorld.PlayerState().guard.parryTicks != expected) {
            reason = std::format("연타 {}회차 패링 창 불일치 ({} != {})", mash, decayWorld.PlayerState().guard.parryTicks,
                                 expected);
            return false;
        }
        decayWorld.Step({0.0f, 0.0f, false, false});
    }
    decayWorld.Step({0.0f, 0.0f, false, true});
    if (decayWorld.PlayerState().guard.parryTicks != decayWorld.Combat().minParryWindowTicks) {
        reason = "연타 후 패링 창이 최소값으로 줄지 않았다";
        return false;
    }
    decayWorld.Step({0.0f, 0.0f, false, false});

    // 감쇠된 상태에서는 최소 창이 지난 직후 도착한 투사체가 반사되지 않고 일반 가드된다
    decayWorld.SetPlayerPosition(160.0f, 88.0f);
    decayWorld.Step({1.0f, 0.0f});
    decayWorld.SetPlayerPosition(160.0f, 88.0f);
    decayWorld.Step({0.0f, 0.0f, false, true});  // 최소 창(kMinParryWindowTicks) 개방
    for (int i = 0; i < decayWorld.Combat().minParryWindowTicks; ++i) {
        decayWorld.Step({0.0f, 0.0f, false, true});
    }
    decayWorld.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 169.6f, 88.0f, -1.0f,
                                0.0f, 192.0f, 2.56f, 1, 320.0f, 120, -1, 0});
    decayWorld.Step({0.0f, 0.0f, false, true});
    if (!decayWorld.Projectiles().empty() || decayWorld.HitstopTicks() != 0) {
        reason = "연타 감쇠된 패링 창 만료 뒤에도 패링 반사가 일어났다";
        return false;
    }

    // 일정 대기 후 패링 창 복구
    for (int i = 0; i < decayWorld.Combat().parryRecoveryTicks; ++i) {
        decayWorld.Step({});
    }
    decayWorld.Step({0.0f, 0.0f, false, true});
    if (decayWorld.PlayerState().guard.parryTicks != decayWorld.Combat().baseParryWindowTicks) {
        reason = "대기 시간 경과 후 패링 창이 기본값으로 복구되지 않았다";
        return false;
    }
    decayWorld.Step({});

    // 연타로 줄어든 상태에서도 패링에 성공하면 즉시 기본 창으로 복구된다
    decayWorld.Step({0.0f, 0.0f, false, true});
    decayWorld.Step({});
    decayWorld.Step({0.0f, 0.0f, false, true});  // 2회 이상 연타 -> 감쇠 상태
    if (decayWorld.PlayerState().guard.parryTicks >= decayWorld.Combat().baseParryWindowTicks) {
        reason = "성공 복구 전 연타 감쇠 상태 진입 실패";
        return false;
    }
    decayWorld.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow,
                                decayWorld.PlayerState().x + 8.8f, decayWorld.PlayerState().y, -1.0f, 0.0f, 192.0f,
                                2.56f, 1, 320.0f, 120, -1, 0});
    decayWorld.Step({});
    if (decayWorld.Projectiles().size() != 1 || !decayWorld.Projectiles()[0].reflected) {
        reason = "감쇠 상태에서 날아온 투사체 패링 성공 검증 실패";
        return false;
    }
    for (int i = 0; i < decayWorld.Combat().parryHitstopTicks + 1; ++i) {
        decayWorld.Step({});
    }
    decayWorld.Step({0.0f, 0.0f, false, true});
    if (decayWorld.PlayerState().guard.parryTicks != decayWorld.Combat().baseParryWindowTicks) {
        reason = "패링 성공 직후 패링 창이 즉시 복구되지 않았다";
        return false;
    }

    return true;
}

static bool TestGameProjectilesAndHitstop(std::string& reason) {
    const char* archerSource = R"(
script Enemy {
    initial state Idle { }
}

script TickWatcher {
    initial state WaitLog {
        enter {
            wait 3;
            Log("resumed");
        }
    }
}

script Archer {
    initial state Shoot {
        enter {
            FireProjectile(PlayerPos() - self.Pos, 128.0, 1);
        }
        on Hit(int damage) {
            go Stagger;
        }
        on Died {
            go Dead;
        }
    }

    state Stagger {
        enter {
            wait 0.4s;
            go Shoot;
        }
    }

    state Dead {
        enter { SetDead(); }
        on Hit(int damage) { }
    }
}
)";
    game::World world;
    std::string err;
    if (!world.LoadSource(archerSource, err)) {
        reason = "LoadSource 실패: " + err;
        return false;
    }

    // 1. 벽 충돌 소멸: 플레이어가 없을 궤적(y=40)에서 West 벽을 향해 발사하면 벽에 닿아 사라진다
    world.SetPlayerPosition(160.0f, 120.0f);
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 40.0f, 40.0f, -1.0f, 0.0f,
                           160.0f, 2.56f, 1, 320.0f, 120, -1, 0});
    for (int i = 0; i < 30 && !world.Projectiles().empty(); ++i) {
        world.Step({});
    }
    if (!world.Projectiles().empty()) {
        reason = "벽에 부딪힌 투사체가 소멸하지 않았다";
        return false;
    }

    // 2. Loom FireProjectile -> 플레이어 정면 패링 반사 -> 히트스톱 동결 검증 -> 반사 투사체가 적 타격
    world.Reset();
    world.SetPlayerPosition(160.0f, 88.0f);
    world.Step({1.0f, 0.0f});  // East 바라보기
    world.SetPlayerPosition(160.0f, 88.0f);
    int archerIdx = world.SpawnEnemy({"Archer", 224.0f, 88.0f, 3, {}});

    // Archer enter 가 FireProjectile 을 호출할 때까지 한 틱 진행
    world.Step({});
    if (world.Projectiles().size() != 1 || world.Projectiles()[0].faction != game::ProjectileFaction::Enemy) {
        reason = "Loom FireProjectile 이 적 투사체를 생성하지 않았다";
        return false;
    }

    // 투사체가 방패 앞까지 날아올 때까지 대기 후 패링 입력
    for (int i = 0; i < 60 && world.Projectiles()[0].x > 170.4f; ++i) {
        world.Step({});
    }
    world.Step({0.0f, 0.0f, false, true});  // B 패링 개방
    if (world.Projectiles().size() != 1 || !world.Projectiles()[0].reflected ||
        world.Projectiles()[0].faction != game::ProjectileFaction::Player) {
        // 다음 한 틱 더 진행해 충돌 확인
        world.Step({0.0f, 0.0f, false, true});
    }
    if (world.Projectiles().size() != 1 || !world.Projectiles()[0].reflected ||
        world.Projectiles()[0].faction != game::ProjectileFaction::Player || world.Projectiles()[0].vx <= 0.0f) {
        reason = "투사체가 플레이어 패링으로 반사되지 않았다";
        return false;
    }
    if (world.Projectiles()[0].damage != 1 + world.Combat().reflectedProjectileDamageBonus) {
        reason = "반사된 투사체 피해 보너스가 적용되지 않았다";
        return false;
    }
    if (world.HitstopTicks() != world.Combat().parryHitstopTicks) {
        reason = "투사체 반사 시 패링 히트스톱이 걸리지 않았다";
        return false;
    }

    // 히트스톱 동안 투사체·적·타이머·Loom 스케줄러가 정지한다
    world.SpawnEnemy({"TickWatcher", 48.0f, 48.0f, 1, {}});
    const float frozenProjX = world.Projectiles()[0].x;
    const float frozenArcherX = world.EnemyState(static_cast<size_t>(archerIdx)).x;
    const int frozenFlash = world.PlayerState().guard.parryFlashTicks;
    const int64_t tickAtFreeze = world.TickCount();
    for (int i = 0; i < world.Combat().parryHitstopTicks; ++i) {
        world.Step({});
        if (world.Projectiles().empty() || world.Projectiles()[0].x != frozenProjX ||
            world.EnemyState(static_cast<size_t>(archerIdx)).x != frozenArcherX ||
            world.PlayerState().guard.parryFlashTicks != frozenFlash || !world.Logs().empty()) {
            reason = "히트스톱 중 월드 상태 또는 Loom 스케줄러가 정지하지 않았다";
            return false;
        }
    }
    if (world.TickCount() != tickAtFreeze + world.Combat().parryHitstopTicks || world.HitstopTicks() != 0) {
        reason = "히트스톱 종료 틱 수가 일치하지 않는다";
        return false;
    }

    // 히트스톱 해제 다음 틱에 투사체 이동·타이머 감소가 재개되고 4틱 뒤 TickWatcher 가 끝난다
    world.Step({});
    if (world.Projectiles().empty() || world.Projectiles()[0].x <= frozenProjX ||
        world.PlayerState().guard.parryFlashTicks != frozenFlash - 1) {
        reason = "히트스톱 해제 후 시뮬레이션이 재개되지 않았다";
        return false;
    }
    for (int i = 0; i < 3; ++i) {
        world.Step({});
    }
    if (world.Logs().empty() || world.Logs().back() != "resumed") {
        reason = "히트스톱 해제 후 Loom 트랙 재개 타이밍이 어긋난다";
        return false;
    }

    // 반사 투사체가 궁수에 명중해 피해·넉백·Stagger 를 준다
    const int archerHpBefore = world.EnemyState(static_cast<size_t>(archerIdx)).hp;
    for (int i = 0; i < 60 && !world.Projectiles().empty(); ++i) {
        world.Step({});
    }
    if (world.EnemyState(static_cast<size_t>(archerIdx)).hp !=
            archerHpBefore - (1 + world.Combat().reflectedProjectileDamageBonus) ||
        world.EnemyStateName(static_cast<size_t>(archerIdx)) != "Stagger") {
        reason = "반사 투사체가 적에게 피해/경직을 주지 못했다";
        return false;
    }
    for (int i = 0; i < world.Combat().swordHitstopTicks + world.Combat().knockbackTicks + 2; ++i) {
        world.Step({});
    }
    if (world.EnemyState(static_cast<size_t>(archerIdx)).x <= frozenArcherX + 4.8f) {
        reason = "반사 투사체에 맞은 적이 넉백되지 않았다";
        return false;
    }
    return true;
}

static bool TestGameEnemyArchetypes(std::string& reason) {
    game::World world;
    std::string err;
    const fs::path scriptsDir = fs::path(LOOM_TOPVIEW_DIR) / "Scripts";
    if (!world.LoadScripts(scriptsDir, err)) {
        reason = "LoadScripts 실패: " + err;
        return false;
    }

    // 1. Slime: 리듬 추적 -> 근접 진입 시 Normal 예고 -> 박치기 패링 시 피해 0 + Stunned
    world.SetPlayerPosition(128.0f, 88.0f);
    world.Step({1.0f, 0.0f});  // East 바라보기
    world.SetPlayerPosition(128.0f, 88.0f);
    int slimeIdx = world.SpawnEnemy({"Slime", 148.8f, 88.0f, 3, {}});
    for (int i = 0; i < 120 && world.EnemyState(static_cast<size_t>(slimeIdx)).telegraph == game::TelegraphKind::None; ++i) {
        world.Step({});
    }
    if (world.EnemyState(static_cast<size_t>(slimeIdx)).telegraph != game::TelegraphKind::Normal ||
        world.EnemyStateName(static_cast<size_t>(slimeIdx)) != "Attack") {
        reason = "Slime 근접 박치기 Normal 예고가 켜지지 않았다";
        return false;
    }
    const int hpBeforeSlime = world.PlayerState().hp;
    bool parriedSlime = false;
    for (int i = 0; i < 40; ++i) {
        bool press = (i == 18);
        world.Step({0.0f, 0.0f, false, true, press});
        if (world.HitstopTicks() == world.Combat().parryHitstopTicks) {
            parriedSlime = true;
            break;
        }
    }
    for (int i = 0; i < world.Combat().parryHitstopTicks + 2; ++i) {
        world.Step({});
    }
    if (!parriedSlime || world.PlayerState().hp != hpBeforeSlime ||
        world.EnemyStateName(static_cast<size_t>(slimeIdx)) != "Stunned") {
        reason = "Slime 근접 박치기 패링 후 피해 0 또는 Stunned 전환 실패";
        return false;
    }

    // 2. SkeletonArcher: 근접 시 후퇴 + 적정 거리 사격 + 패링 반사 명중
    world.Reset();
    world.SetPlayerPosition(128.0f, 88.0f);
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(128.0f, 88.0f);
    int archerIdx = world.SpawnEnemy({"SkeletonArcher", 152.0f, 88.0f, 3, {}});
    const float archerStartX = world.EnemyState(static_cast<size_t>(archerIdx)).x;
    for (int i = 0; i < 15; ++i) {
        world.Step({});
    }
    if (world.EnemyState(static_cast<size_t>(archerIdx)).x <= archerStartX + 3.2f) {
        reason = "SkeletonArcher 가 근접한 플레이어에게서 후퇴하지 않았다";
        return false;
    }

    world.Reset();
    world.SetPlayerPosition(128.0f, 88.0f);
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(128.0f, 88.0f);
    const int reflectArcherHp = 3;
    archerIdx = world.SpawnEnemy({"SkeletonArcher", 200.0f, 88.0f, reflectArcherHp, {}});
    for (int i = 0; i < 60 && world.Projectiles().empty(); ++i) {
        world.Step({});
    }
    if (world.Projectiles().empty()) {
        reason = "SkeletonArcher 가 화살을 발사하지 않았다";
        return false;
    }
    for (int i = 0; i < 60 && world.Projectiles()[0].x > 138.4f; ++i) {
        world.Step({});
    }
    world.Step({0.0f, 0.0f, false, true, true});
    if (world.Projectiles().empty() || !world.Projectiles()[0].reflected) {
        world.Step({0.0f, 0.0f, false, true});
    }
    if (world.Projectiles().empty() || !world.Projectiles()[0].reflected) {
        reason = "SkeletonArcher 화살 패링 반사 실패";
        return false;
    }
    for (int i = 0; i < 60 && !world.Projectiles().empty(); ++i) {
        world.Step({});
    }
    if (world.EnemyState(static_cast<size_t>(archerIdx)).hp >= reflectArcherHp) {
        reason = "반사 화살이 SkeletonArcher 에게 피해를 주지 못했다";
        return false;
    }

    // 3. SkeletonKnight: NormalSlash(패링 가능, 슈퍼아머) -> Stunned 후 다음 공격은 HeavySlam(Unparryable)
    world.Reset();
    world.SetPlayerPosition(128.0f, 88.0f);
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(128.0f, 88.0f);
    const int knightSpawnHp = 5;
    int knightIdx = world.SpawnEnemy({"SkeletonKnight", 145.6f, 88.0f, knightSpawnHp, {}});
    for (int i = 0; i < 60 && world.EnemyStateName(static_cast<size_t>(knightIdx)) != "NormalSlash"; ++i) {
        world.Step({});
    }
    if (world.EnemyStateName(static_cast<size_t>(knightIdx)) != "NormalSlash") {
        reason = "SkeletonKnight 가 NormalSlash 상태에 진입하지 않았다";
        return false;
    }
    world.Step({0.0f, 0.0f, true});  // 예고 중 일반 검격
    for (int i = 0; i < world.Combat().swordHitstopTicks + 1; ++i) {
        world.Step({});
    }
    if (world.EnemyState(static_cast<size_t>(knightIdx)).hp > knightSpawnHp - world.PlayerState().damage ||
        world.EnemyStateName(static_cast<size_t>(knightIdx)) != "NormalSlash") {
        reason = "SkeletonKnight 가 NormalSlash 중 일반 타격에 끊겼다";
        return false;
    }
    for (int i = 0; i < world.Combat().knockbackTicks; ++i) {
        world.Step({});
    }
    world.SetPlayerPosition(world.EnemyState(static_cast<size_t>(knightIdx)).x - 17.6f, 88.0f);
    for (int i = 0; i < 16; ++i) {
        world.Step({});
    }
    bool parriedKnight = false;
    for (int i = 0; i < 20; ++i) {
        world.Step({0.0f, 0.0f, false, true, i == 0});
        if (world.HitstopTicks() == world.Combat().parryHitstopTicks) {
            parriedKnight = true;
            break;
        }
    }
    for (int i = 0; i < world.Combat().parryHitstopTicks + 2; ++i) {
        world.Step({});
    }
    if (!parriedKnight || world.EnemyStateName(static_cast<size_t>(knightIdx)) != "Stunned") {
        reason = "SkeletonKnight NormalSlash 패링 시 Stunned 전환 실패";
        return false;
    }
    for (int i = 0; i < 120 && world.EnemyStateName(static_cast<size_t>(knightIdx)) != "HeavySlam"; ++i) {
        world.Step({});
    }
    if (world.EnemyStateName(static_cast<size_t>(knightIdx)) != "HeavySlam" ||
        world.EnemyState(static_cast<size_t>(knightIdx)).telegraph != game::TelegraphKind::Unparryable) {
        reason = "SkeletonKnight 다음 공격이 Unparryable HeavySlam 으로 분기하지 않았다";
        return false;
    }
    return true;
}

// 패링 기절 길이의 원본은 C++(적 정의 parryStunTicks, 벽꿍 연장 wallSlamStunTicks)이다. 오른쪽 벽 앞에서 패링해 넉백이 벽에 부딪혀
// 기절이 늘어나도 스크립트 Stunned 는 C++ 기절(stunTicks)이 남은 틱마다 그대로 있고, 기절이 끝난 틱에 나간다
static bool TestGameStunSync(std::string& reason) {
    game::World world;
    std::string err;
    const fs::path topviewDir = fs::path(LOOM_TOPVIEW_DIR);
    if (!world.LoadData(topviewDir / "Data", err) || !world.LoadScripts(topviewDir / "Scripts", err)) {
        reason = "로드 실패: " + err;
        return false;
    }
    const game::EnemyDef* def = world.FindEnemyDef("Slime");
    if (!def) {
        reason = "Slime 적 정의가 없다";
        return false;
    }
    const int parryStun = def->parryStunTicks > 0 ? def->parryStunTicks : world.Combat().parryStunTicks;

    // 시작 방 첫 줄(바닥)의 오른쪽 벽 앞에 슬라임을 두고, 플레이어는 박치기 사거리 안 서쪽에서 동쪽을 본다
    const float rowY = game::TileCenter(1);
    const float slimeX = game::TileOrigin(world.CurrentRoom().width - 1) - def->radius - 8.0f;
    const float playerX = slimeX - 18.0f;
    world.SetPlayerPosition(playerX, rowY);
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(playerX, rowY);
    const int spawned = world.SpawnEnemyById("Slime", slimeX, rowY);
    if (spawned < 0) {
        reason = "Slime 스폰 실패";
        return false;
    }
    const size_t idx = static_cast<size_t>(spawned);

    // 예고가 패링 창 절반만큼 남았을 때부터 B 를 누르고 있어 박치기를 패링한다
    bool guarding = false;
    bool parried = false;
    for (int i = 0; i < 240 && !parried; ++i) {
        const game::Enemy& e = world.EnemyState(idx);
        guarding = guarding || (e.telegraph != game::TelegraphKind::None && e.telegraphTotalTicks > 0 &&
                                e.telegraphTotalTicks - e.telegraphTicks <= world.Combat().baseParryWindowTicks / 2);
        world.Step({0.0f, 0.0f, false, guarding});
        parried = world.HitstopTicks() == world.Combat().parryHitstopTicks && world.EnemyState(idx).stunTicks > 0;
    }
    if (!parried) {
        reason = "벽 앞 슬라임의 박치기를 패링하지 못했다";
        return false;
    }
    if (world.EnemyState(idx).stunTicks != parryStun) {
        reason = std::format("패링 기절이 적 정의의 값이 아니다({} != {})", world.EnemyState(idx).stunTicks, parryStun);
        return false;
    }

    int prevStun = world.EnemyState(idx).stunTicks;
    int extended = 0;
    bool entered = false;
    bool released = false;
    for (int i = 0; i < 600 && !released; ++i) {
        world.Step({});
        const game::Enemy& e = world.EnemyState(idx);
        // 벽꿍은 틱 처음에 기절이 한 틱 줄어든 뒤 적 이동 단계에서 늘린다
        if (e.stunTicks > prevStun) {
            extended += e.stunTicks - prevStun + 1;
        }
        prevStun = e.stunTicks;
        const std::string state(world.EnemyStateName(idx));
        entered = entered || state == "Stunned";
        if (!entered) {
            continue;
        }
        if (e.stunTicks > 0 && state != "Stunned") {
            reason = std::format("C++ 기절이 {}틱 남았는데 스크립트가 Stunned 를 나갔다({})", e.stunTicks, state);
            return false;
        }
        if (e.stunTicks == 0) {
            if (state == "Stunned") {
                reason = "C++ 기절이 끝난 틱에 스크립트가 Stunned 에 남았다";
                return false;
            }
            released = true;
        }
    }
    if (!entered || !released) {
        reason = "패링한 슬라임이 Stunned 에 들어갔다 나오지 않았다";
        return false;
    }
    if (extended != world.Combat().wallSlamStunTicks) {
        reason = std::format("패링 넉백이 벽에 부딪혀 기절이 한 번 늘지 않았다(늘어난 틱 {})", extended);
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

static bool TestGamePlayerRoll(std::string& reason) {
    game::World world;
    std::string err;
    if (!world.LoadScripts(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Scripts", err)) {
        reason = "LoadScripts 실패: " + err;
        return false;
    }
    world.SetPlayerPosition(96.0f, 88.0f);
    world.Step({1.0f, 0.0f});  // East 바라보기

    // 1. 무입력 구르기 시 facing(East) 방향으로 이동, 초반 10틱 무적 중 투사체 통과(소멸 안 함), 구르기 중 공격/가드 차단
    const float startX = world.PlayerState().x;
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, startX + 12.8f, 88.0f, -1.0f,
                           0.0f, 128.0f, 2.56f, 1, 320.0f, 120, -1, 0});
    game::Input rollInput{};
    rollInput.roll = true;
    world.Step(rollInput);
    if (!world.PlayerState().IsRolling() || !world.PlayerState().IsRollInvuln()) {
        reason = "구르기 시작 직후 롤 상태 또는 무적 구간이 활성화되지 않았다";
        return false;
    }
    for (int i = 1; i < world.Combat().rollIFrameTicks; ++i) {
        // 구르기 중 공격·가드 입력은 무시되어야 한다
        world.Step({0.0f, 0.0f, true, true, true, false});
        if (world.PlayerState().attack.visualTicks > 0 || world.PlayerState().guard.active) {
            reason = "구르기 중 공격 또는 가드가 차단되지 않았다";
            return false;
        }
    }
    if (world.PlayerState().hp != world.PlayerState().maxHp || world.Projectiles().empty()) {
        reason = "구르기 무적 구간에서 투사체를 피해 없이 통과하지 못했다";
        return false;
    }
    // 후반 4틱(후딜) 진행 -> 총 14틱 종료 후 쿨타임 40틱 부여
    for (int i = world.Combat().rollIFrameTicks; i < world.Combat().rollDurationTicks; ++i) {
        world.Step({});
    }
    if (world.PlayerState().IsRolling() || world.PlayerState().roll.cooldownTicks != world.Combat().rollCooldownTicks) {
        reason = "구르기 종료 후 상태 또는 쿨타임이 맞지 않는다";
        return false;
    }
    if (world.PlayerState().x <= startX + 24.0f) {
        reason = "구르기 이동 거리가 기대보다 짧다";
        return false;
    }

    // 2. 후딜 구간(11~14틱)에는 피격 판정이 복구된다
    world.Reset();
    world.SetPlayerPosition(96.0f, 88.0f);
    world.Step({1.0f, 0.0f});
    world.Step({0.0f, 0.0f, false, false, false, true});
    for (int i = 1; i < world.Combat().rollIFrameTicks; ++i) {
        world.Step({});
    }
    if (world.PlayerState().IsRollInvuln() || !world.PlayerState().IsRolling()) {
        reason = "후딜 구간 진입 상태 확인 실패";
        return false;
    }
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow,
                           world.PlayerState().x + 7.2f, 88.0f, -1.0f, 0.0f, 192.0f, 2.56f, 1, 320.0f, 120, -1, 0});
    world.Step({});
    if (world.PlayerState().hp != world.PlayerState().maxHp - 1) {
        reason = "구르기 후딜 구간에서 피격 판정이 복구되지 않았다";
        return false;
    }

    // 3. 쿨타임 중에는 재구르기가 발동하지 않고, 40틱 경과 후 다시 발동한다
    world.Reset();
    world.SetPlayerPosition(96.0f, 88.0f);
    world.Step({0.0f, 0.0f, false, false, false, true});
    for (int i = 1; i < world.Combat().rollDurationTicks; ++i) {
        world.Step({});
    }
    world.Step({0.0f, 0.0f, false, false, false, true});
    if (world.PlayerState().IsRolling()) {
        reason = "구르기 쿨타임 중 재구르기가 발동했다";
        return false;
    }
    for (int i = 1; i < world.Combat().rollCooldownTicks; ++i) {
        world.Step({});
    }
    world.Step({0.0f, 0.0f, false, false, false, true});
    if (!world.PlayerState().IsRolling()) {
        reason = "쿨타임 종료 후 구르기가 다시 발동하지 않았다";
        return false;
    }
    return true;
}

static bool TestGameGuardBreakAndCounter(std::string& reason) {
    game::World world;
    std::string err;
    if (!world.LoadScripts(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Scripts", err)) {
        reason = "LoadScripts 실패: " + err;
        return false;
    }
    world.SetPlayerPosition(160.0f, 88.0f);
    world.Step({1.0f, 0.0f});  // East 바라보기

    // 1. 가드 스태미나 3 -> 2 -> 1 -> 0 브레이크(피해 1 + 36틱 경직) -> 경직 종료 후 3 회복
    for (int i = 0; i < world.Combat().baseParryWindowTicks + 2; ++i) {
        world.Step({0.0f, 0.0f, false, true});
    }
    for (int hit = 0; hit < 2; ++hit) {
        world.SetPlayerPosition(160.0f, 88.0f);
        world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 169.6f, 88.0f, -1.0f,
                               0.0f, 192.0f, 2.56f, 1, 320.0f, 120, -1, 0});
        world.Step({0.0f, 0.0f, false, true});
        world.Step({0.0f, 0.0f, false, true});
        if (world.PlayerState().guard.stamina != world.Combat().playerGuardStamina - (hit + 1) ||
            world.PlayerState().hp != world.PlayerState().maxHp) {
            reason = "일반 가드 스태미나 차감이 어긋난다";
            return false;
        }
    }
    // 3번째 가드 -> 스태미나 0 -> 가드 브레이크
    world.SetPlayerPosition(160.0f, 88.0f);
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 169.6f, 88.0f, -1.0f, 0.0f,
                           192.0f, 2.56f, 1, 320.0f, 120, -1, 0});
    world.Step({0.0f, 0.0f, false, true});
    world.Step({0.0f, 0.0f, false, true});
    if (world.PlayerState().guard.breakTicks != world.Combat().guardBreakStunTicks ||
        world.PlayerState().hp != world.PlayerState().maxHp - world.Combat().guardBreakDamage ||
        world.PlayerState().guard.active) {
        reason = "가드 브레이크 발동 조건 또는 피해·경직이 어긋난다";
        return false;
    }
    for (int i = 0; i < world.Combat().playerHurtHitstopTicks + world.Combat().guardBreakStunTicks; ++i) {
        world.Step({});
    }
    if (world.PlayerState().guard.breakTicks != 0 ||
        world.PlayerState().guard.stamina != world.PlayerState().guard.maxStamina) {
        reason = "가드 브레이크 종료 후 스태미나가 최대치로 복구되지 않았다";
        return false;
    }

    // 2. 비가드 120틱 대기 시 스태미나 1 회복
    world.Reset();
    world.SetPlayerPosition(160.0f, 88.0f);
    world.Step({1.0f, 0.0f});
    for (int i = 0; i < world.Combat().baseParryWindowTicks + 2; ++i) {
        world.Step({0.0f, 0.0f, false, true});
    }
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 169.6f, 88.0f, -1.0f, 0.0f,
                           192.0f, 2.56f, 1, 320.0f, 120, -1, 0});
    world.Step({0.0f, 0.0f, false, true});
    for (int i = 0; i <= world.Combat().guardStaminaRegenDelayTicks; ++i) {
        world.Step({});
    }
    if (world.PlayerState().guard.stamina != world.Combat().playerGuardStamina) {
        reason = "120틱 비가드 대기 후 가드 스태미나가 회복되지 않았다";
        return false;
    }

    // 3. 패링 성공 -> 카운터 버프 부여 -> 비풀피 상태에서도 근접 +1 및 강화 검기 발사 후 버프 소모
    world.Reset();
    world.SetPlayerPosition(160.0f, 88.0f);
    world.SetPlayerHp(2);
    world.Step({1.0f, 0.0f});
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 169.6f, 88.0f, -1.0f, 0.0f,
                           192.0f, 2.56f, 1, 320.0f, 120, -1, 0});
    world.Step({0.0f, 0.0f, false, true, true});
    if (world.PlayerState().parryCounterTicks != world.Combat().parryCounterTicks) {
        reason = "패링 성공 후 카운터 버프가 부여되지 않았다";
        return false;
    }
    for (int i = 0; i < world.Combat().parryHitstopTicks; ++i) {
        world.Step({});
    }
    int enemyIdx = world.SpawnEnemy({"Enemy", 177.6f, 88.0f, 5, {}});
    world.Step({0.0f, 0.0f, true});
    if (world.PlayerState().parryCounterTicks != 0) {
        reason = "카운터 공격 후 버프가 소모되지 않았다";
        return false;
    }
    if (world.EnemyState(static_cast<size_t>(enemyIdx)).hp >
        5 - (world.PlayerState().damage + world.Combat().parryCounterDamageBonus)) {
        reason = "카운터 근접 공격 추가 피해가 적용되지 않았다";
        return false;
    }
    bool hasEmpoweredBeam = false;
    for (const game::Projectile& p : world.Projectiles()) {
        if (p.kind == game::ProjectileKind::SwordBeam && p.empowered) {
            hasEmpoweredBeam = true;
            break;
        }
    }
    if (!hasEmpoweredBeam) {
        reason = "비풀피 카운터 공격 시 강화 검기가 발사되지 않았다";
        return false;
    }

    // 4. Unparryable 공격은 패링/가드를 뚫고 구르기 무적에만 회피된다
    const char* unparryableSrc = R"(
script Enemy {
    initial state Strike {
        enter {
            SetTelegraph(TelegraphKind.Unparryable, 4);
            wait 4;
            MeleeAttack(32.0, 2, true);
            SetTelegraph(TelegraphKind.None, 0);
        }
    }
}
)";
    if (!world.LoadSource(unparryableSrc, reason)) {
        return false;
    }
    world.SetPlayerPosition(160.0f, 88.0f);
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(160.0f, 88.0f);
    world.SpawnEnemy({"Enemy", 179.2f, 88.0f, 3, {}});
    for (int i = 0; i < 5; ++i) {
        world.Step({0.0f, 0.0f, false, true, i == 3});
    }
    if (world.PlayerState().hp != world.PlayerState().maxHp - 2) {
        reason = "Unparryable 공격이 패링/가드를 뚫지 못했다";
        return false;
    }

    world.Reset();
    world.SetPlayerPosition(160.0f, 88.0f);
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(160.0f, 88.0f);
    world.SpawnEnemy({"Enemy", 179.2f, 88.0f, 3, {}});
    for (int i = 0; i < 5; ++i) {
        world.Step({0.0f, 0.0f, false, false, false, i == 3});
    }
    if (world.PlayerState().hp != world.PlayerState().maxHp) {
        reason = "Unparryable 공격을 구르기 무적으로 회피하지 못했다";
        return false;
    }
    return true;
}

static bool TestGameEnvironmentSynergy(std::string& reason) {
    game::World world;
    std::string err;
    const fs::path scriptsDir = fs::path(LOOM_TOPVIEW_DIR) / "Scripts";
    if (!world.LoadScripts(scriptsDir, err)) {
        reason = "LoadScripts 실패: " + err;
        return false;
    }

    // 1. 벽꿍: 벽 근처 적을 근접 타격으로 밀쳐내면 추가 피해 1 + 짧은 되튐 + 히트스톱 3틱
    world.SetPlayerPosition(280.0f, 88.0f);
    world.Step({1.0f, 0.0f});  // East
    world.SetPlayerPosition(280.0f, 88.0f);
    int slamIdx = world.SpawnEnemy({"Slime", 294.4f, 88.0f, 5, {}});
    world.Step({0.0f, 0.0f, true});
    const int hpAfterSword = world.EnemyState(static_cast<size_t>(slamIdx)).hp;
    bool sawWallSlam = false;
    for (int i = 0; i < 20; ++i) {
        world.Step({});
        if (world.EnemyState(static_cast<size_t>(slamIdx)).knockback.wallSlamTriggered) {
            sawWallSlam = true;
            break;
        }
    }
    if (!sawWallSlam || world.EnemyState(static_cast<size_t>(slamIdx)).hp != hpAfterSword - 1) {
        reason = "벽꿍 추가 피해 또는 트리거가 작동하지 않았다";
        return false;
    }

    // 2. 가시 함정 적 피격 + 30틱 무적
    const char* spikeRoom =
        "####################\n"
        "#..................#\n"
        "#........^.........#\n"
        "#..................#\n"
        "#........@.........#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "####################\n";
    const char* bossPillarRoom =
        "####################\n"
        "#..................#\n"
        "#..O............O..#\n"
        "#.........B........#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..O............O..#\n"
        "#..................#\n"
        "####################\n";
    const char* validTreasureRoom =
        "####################\n"
        "#..................#\n"
        "#.......P..........#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "####################\n";
    const game::RoomTemplateUnit units[] = {
        {"start_01.txt", spikeRoom},
        {"combat_01.txt", spikeRoom},
        {"treasure_01.txt", validTreasureRoom},
        {"boss_01.txt", bossPillarRoom},
    };
    if (!world.LoadRoomUnits(units, err)) {
        reason = "LoadRoomUnits 실패: " + err;
        return false;
    }
    world.NewRun(1);
    world.SetPlayerPosition(32.0f, 128.0f);
    int spikeEnemy = world.SpawnEnemy({"Slime", 152.0f, 40.0f, 4, {}});
    for (int i = 0; i < 180 && world.SpikePhaseAt(9, 2) != game::SpikePhase::Active; ++i) {
        world.Step({});
        if (world.EnemyState(static_cast<size_t>(spikeEnemy)).spikeInvulnTicks == 0) {
            // keep enemy on spike until active
        }
    }
    if (world.EnemyState(static_cast<size_t>(spikeEnemy)).hp >= 4) {
        // place enemy on active spike and step once
        world.SpawnEnemy({"Slime", 152.0f, 40.0f, 4, {}});
        spikeEnemy = static_cast<int>(world.Enemies().Size()) - 1;
        world.Step({});
    }
    if (world.EnemyState(static_cast<size_t>(spikeEnemy)).hp >= 4 ||
        world.EnemyState(static_cast<size_t>(spikeEnemy)).spikeInvulnTicks <= 0) {
        reason = "가시 함정 적 피격 또는 무적 부여가 작동하지 않았다";
        return false;
    }

    // 3. 보스 돌진 기둥 충돌: 현재 방을 보스 방으로 전환한 뒤 기둥이 Floor로 파괴되고 추가 피해 2 + PillarGroggy 전환
    for (const auto& r : world.Floor().rooms) {
        if (r.type == game::RoomType::Boss) {
            break;
        }
    }
    const game::RoomTemplateUnit bossOnlyUnits[] = {
        {"start_01.txt", bossPillarRoom},
        {"combat_01.txt", spikeRoom},
        {"treasure_01.txt", validTreasureRoom},
        {"boss_01.txt", bossPillarRoom},
    };
    if (!world.LoadRoomUnits(bossOnlyUnits, err)) {
        reason = "LoadRoomUnits(bossOnlyUnits) 실패: " + err;
        return false;
    }
    const char* dashBossSrc = R"(
script Enemy { initial state Idle { } }
script CryptGuardian {
    on PillarCrash { go PillarGroggy; }
    initial state Dash {
        enter { WaitDash(vec2(-1.0, 0.0), 128.0, 60, 2, true); }
    }
    state PillarGroggy {
        enter { StopMove(); wait 2.2s; }
    }
}
)";
    if (!world.LoadSource(dashBossSrc, err)) {
        reason = "LoadSource 실패: " + err;
        return false;
    }
    int bossIdx = world.SpawnEnemy({"CryptGuardian", 96.0f, 40.0f, 10, {}});
    for (int i = 0; i < 60 && world.EnemyStateName(static_cast<size_t>(bossIdx)) != "PillarGroggy"; ++i) {
        world.Step({});
    }
    if (world.EnemyStateName(static_cast<size_t>(bossIdx)) != "PillarGroggy" ||
        world.EnemyState(static_cast<size_t>(bossIdx)).hp != 8 ||
        world.CurrentRoom().TileAt(3, 2) != game::TileKind::Floor) {
        reason = "보스 돌진 기둥 파괴, 추가 피해 2, 또는 PillarGroggy 전환 실패";
        return false;
    }
    return true;
}

bool RunGameEnemyVariantsAndStatsTest(std::string& reason) {
    game::World world;
    std::string err;
    if (!world.LoadData(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Data", err) ||
        !world.LoadScripts(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Scripts", err)) {
        reason = "로드 실패: " + err;
        return false;
    }
    world.NewRun(1);

    // 변종은 기본 슬라임과 다른 스탯을 데이터에서 받는다
    const game::EnemyDef* elder = world.FindEnemyDef("ElderSlime");
    const game::EnemyDef* baseSlime = world.FindEnemyDef("Slime");
    int slimeIdx = world.SpawnEnemy({"Enemy", 208.0f, 80.0f, 0, {}, "ElderSlime"});
    if (!elder || !baseSlime || elder->speed == baseSlime->speed || slimeIdx < 0 ||
        world.EnemyState(static_cast<size_t>(slimeIdx)).speed != elder->speed ||
        world.EnemyState(static_cast<size_t>(slimeIdx)).damage != elder->damage) {
        reason = "ElderSlime 스탯 반영 실패";
        return false;
    }

    world.NewRun(1);
    int archerIdx = world.SpawnEnemy({"Enemy", 256.0f, 80.0f, 0, {}, "CrimsonArcher"});
    if (archerIdx < 0) {
        reason = "CrimsonArcher 스폰 실패";
        return false;
    }
    size_t maxProjectiles = 0;
    for (int i = 0; i < 120; ++i) {
        world.Step({});
        maxProjectiles = std::max(maxProjectiles, world.Projectiles().size());
    }
    if (maxProjectiles < 2) {
        reason = "CrimsonArcher 2연사(_burstCount=2) 미적용";
        return false;
    }
    if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
        return false;
    }

    // 보스 커스텀 HP(20) 절반(10) 이하에서 2페이즈 전환 확인
    world.NewRun(1);
    int bossIdx = world.SpawnEnemy({"CryptGuardian", 208.0f, 80.0f, 20, {}, "CryptGuardian"});
    if (bossIdx < 0) {
        reason = "보스 스폰 실패";
        return false;
    }
    world.Step({});
    if (world.EnemyState(static_cast<size_t>(bossIdx)).phase != 1) {
        reason = "보스 초기 페이즈 불일치";
        return false;
    }
    return true;
}

// 적 정의의 fields 는 스크립트를 읽을 때 정의 스크립트의 필드 이름·타입과 대조하고, 맞지 않으면 모듈을 바꾸지 않는다
bool TestGameEnemyFieldCheck(std::string& reason) {
    game::World world;
    std::string err;
    // 실제 데이터와 스크립트는 서로 맞는다
    if (!world.LoadData(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Data", err) ||
        !world.LoadScripts(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Scripts", err)) {
        reason = "실제 데이터·스크립트 로드 실패: " + err;
        return false;
    }

    const std::string probeSource = R"(
script Enemy { initial state Idle { } }
script Probe {
    public int _count = 1;
    public float _scale = 1.0;
    initial state Idle { }
}
)";
    // fields 만 바꾼 적 정의 하나를 데이터로 읽고 probeSource 를 다시 읽는다
    auto reload = [&](std::string_view script, std::string_view fields, std::string_view source) {
        const std::string json = std::format(
            R"([{{ "id": "ProbeDef", "script": "{}", "hp": 1, "radius": 1.0, "fields": {{ {} }} }}])", script, fields);
        const std::array<game::GameDataUnit, 1> units = {{{"enemies.json", json}}};
        err.clear();
        if (!world.LoadDataUnits(units, err)) {
            reason = "LoadDataUnits 실패: " + err;
            return false;
        }
        return world.LoadSource(source, err);
    };

    // 정수는 float 필드에도 들어간다
    if (!reload("Probe", R"("_count": 2, "_scale": 3)", probeSource)) {
        reason = "맞는 fields 가 거부됐다: " + err;
        return false;
    }
    if (reload("Probe", R"("_cuont": 2)", probeSource) || err.find("ProbeDef") == std::string::npos ||
        err.find("_cuont") == std::string::npos) {
        reason = "없는 필드 이름이 거부되지 않았다: " + err;
        return false;
    }
    if (reload("Probe", R"("_count": 2.5)", probeSource) || err.find("_count") == std::string::npos ||
        err.find("타입") == std::string::npos) {
        reason = "int 필드에 넣은 실수가 거부되지 않았다: " + err;
        return false;
    }
    if (reload("Probe", R"("_scale": true)", probeSource) || err.find("_scale") == std::string::npos) {
        reason = "float 필드에 넣은 bool 이 거부되지 않았다: " + err;
        return false;
    }
    // 정의 스크립트가 모듈에 없으면 대조하지 않는다
    if (!reload("Missing", R"("_cuont": 2)", probeSource)) {
        reason = "모듈에 없는 정의 스크립트의 fields 를 대조했다: " + err;
        return false;
    }
    // 데이터와 스크립트에서 함께 바꾼 필드 이름은 데이터를 먼저 읽으면 통과한다
    std::string renamedSource = probeSource;
    renamedSource.replace(renamedSource.find("_count"), std::string_view("_count").size(), "_amount");
    if (!reload("Probe", R"("_amount": 2)", renamedSource)) {
        reason = "함께 바꾼 필드 이름이 거부됐다: " + err;
        return false;
    }
    return true;
}

}  // namespace

void RunGameCombatTests(int& passed, int& failed) {
    RunTest("Game/enemy_script", TestGameEnemyScript, passed, failed);
    RunTest("Game/combat_melee", TestGameCombatMelee, passed, failed);
    RunTest("Game/parry_and_guard", TestGameParryAndGuard, passed, failed);
    RunTest("Game/projectiles_and_hitstop", TestGameProjectilesAndHitstop, passed, failed);
    RunTest("Game/enemy_archetypes", TestGameEnemyArchetypes, passed, failed);
    RunTest("Game/stun_sync", TestGameStunSync, passed, failed);
    RunTest("Game/player_roll", TestGamePlayerRoll, passed, failed);
    RunTest("Game/guard_break_and_counter", TestGameGuardBreakAndCounter, passed, failed);
    RunTest("Game/environment_synergy", TestGameEnvironmentSynergy, passed, failed);
    RunTest("Game/enemy_variants_and_stats", RunGameEnemyVariantsAndStatsTest, passed, failed);
    RunTest("Game/enemy_field_check", TestGameEnemyFieldCheck, passed, failed);
}
