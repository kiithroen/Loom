// 샘플 게임의 유물·보스·보상·스킬·무기·데이터·모드·오디오·디버그 API·플레이어 스크립트·입력 테스트 묶음이다.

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

#include "Framework/FixedLoop.h"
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

static bool NavigateToRoomType(game::World& world, game::RoomType targetType, std::string& reason) {
    const auto& rooms = world.Floor().rooms;
    int targetRoom = -1;
    for (const auto& r : rooms) {
        if (r.type == targetType) {
            targetRoom = r.index;
            break;
        }
    }
    if (targetRoom < 0) {
        reason = "목표 방 유형을 찾지 못했다";
        return false;
    }

    std::vector<int> parent(rooms.size(), -1);
    std::vector<int> parentDir(rooms.size(), -1);
    std::vector<int> queue;
    int start = world.CurrentRoomIndex();
    parent[static_cast<size_t>(start)] = start;
    queue.push_back(start);
    for (size_t head = 0; head < queue.size(); ++head) {
        int cur = queue[head];
        if (cur == targetRoom) break;
        for (int d = 0; d < 4; ++d) {
            int nb = rooms[static_cast<size_t>(cur)].neighbors[static_cast<size_t>(d)];
            if (nb >= 0 && parent[static_cast<size_t>(nb)] < 0) {
                parent[static_cast<size_t>(nb)] = cur;
                parentDir[static_cast<size_t>(nb)] = d;
                queue.push_back(nb);
            }
        }
    }
    if (parent[static_cast<size_t>(targetRoom)] < 0) {
        reason = "목표 방까지의 경로를 찾지 못했다";
        return false;
    }

    std::vector<game::Direction> dirs;
    for (int cur = targetRoom; cur != start; cur = parent[static_cast<size_t>(cur)]) {
        dirs.push_back(static_cast<game::Direction>(parentDir[static_cast<size_t>(cur)]));
    }
    std::reverse(dirs.begin(), dirs.end());

    for (game::Direction dir : dirs) {
        world.Step({});
        if (world.CurrentRoom().doorsLocked) {
            for (int i = 0; i < 40 && world.AliveEnemyCount() == 0; ++i) {
                world.Step({});
            }
            for (size_t ei = 0; ei < world.Enemies().Size(); ++ei) {
                if (world.EnemyState(ei).dead) continue;
                for (int hit = 0; hit < 10 && !world.EnemyState(ei).dead; ++hit) {
                    const game::Enemy& e = world.EnemyState(ei);
                    world.SetPlayerHp(world.PlayerState().maxHp);
                    const bool attackFromRight = e.x < 2.2f;
                    const float px = attackFromRight ? e.x + 0.9f : e.x - 0.9f;
                    const float faceX = attackFromRight ? -1.0f : 1.0f;
                    world.SetPlayerPosition(px, e.y);
                    world.Step({faceX, 0.0f});
                    world.SetPlayerPosition(px, e.y);
                    world.Step({0.0f, 0.0f, true});
                    for (int w = 0; w < world.Combat().attackCooldownTicks + 2; ++w) {
                        world.Step({});
                    }
                }
            }
            for (int i = 0; i < 40 && world.CurrentRoom().doorsLocked; ++i) {
                world.Step({});
            }
            if (world.CurrentRoom().doorsLocked) {
                reason = "경로상 전투 방 문이 열리지 않았다";
                return false;
            }
        }

        auto [odx, ody] = game::DirectionDelta(dir);
        world.SetPlayerPosition(static_cast<float>(world.CurrentRoom().width) * 0.5f,
                               static_cast<float>(world.CurrentRoom().height) * 0.5f);
        for (int i = 0; i < 180 && !world.Transition().active; ++i) {
            world.Step({static_cast<float>(odx), static_cast<float>(ody)});
        }
        if (!world.Transition().active) {
            reason = "경로 이동 중 방 전환이 시작되지 않았다";
            return false;
        }
        while (world.Transition().active) {
            world.Step({});
        }
    }
    return world.CurrentRoom().type == targetType;
}

static bool TestGameTreasureRelics(std::string& reason) {
    game::World world;
    std::string err;
    const fs::path roomsDir = fs::path(LOOM_TOPVIEW_DIR) / "Rooms";
    const fs::path scriptsDir = fs::path(LOOM_TOPVIEW_DIR) / "Scripts";
    if (!world.LoadRooms(roomsDir, err) || !world.LoadScripts(scriptsDir, err)) {
        reason = "에셋 로드 실패: " + err;
        return false;
    }
    world.NewRun(1);

    if (!NavigateToRoomType(world, game::RoomType::Treasure, reason)) {
        return false;
    }

    const int treasRoomIdx = world.CurrentRoomIndex();
    const auto& pedCoords = world.CurrentRoom().pedestals;
    if (pedCoords.size() < 2) {
        reason = "보물 방 받침대가 2개 미만이다";
        return false;
    }
    const game::RelicPedestal* p0 = world.PedestalAt(treasRoomIdx, pedCoords[0].x, pedCoords[0].y);
    const game::RelicPedestal* p1 = world.PedestalAt(treasRoomIdx, pedCoords[1].x, pedCoords[1].y);
    if (!p0 || !p1 || p0->relicId.empty() || p1->relicId.empty() || p0->relicId == p1->relicId) {
        reason = "보물 방 받침대에 서로 다른 유물이 배치되지 않았다";
        return false;
    }

    // 첫 번째 받침대 근처에서 A 입력 -> 검 베기 없이 유물 획득 + 나머지 받침대 비움
    const std::string chosen = p0->relicId;
    world.SetPlayerPosition(static_cast<float>(p0->tx) + 0.5f, static_cast<float>(p0->ty) + 1.0f);
    world.Step({0.0f, 0.0f, true});
    if (world.PlayerState().attack.visualTicks != 0) {
        reason = "받침대 근처 A 입력 시 검 베기가 발동했다";
        return false;
    }
    if (!world.HasRelic(chosen) || world.RelicCount() != 1 || !p0->taken || !p1->taken) {
        reason = "유물 획득 또는 보물 방 받침대 택1 처리가 실패했다";
        return false;
    }

    // 이웃 방으로 나갔다 돌아와도 받침대가 비어 있어야 한다
    int exitDir = -1;
    for (int d = 0; d < 4; ++d) {
        if (world.CurrentRoom().neighbors[static_cast<size_t>(d)] >= 0) {
            exitDir = d;
            break;
        }
    }
    auto [edx, edy] = game::DirectionDelta(static_cast<game::Direction>(exitDir));
    world.SetPlayerPosition(static_cast<float>(world.CurrentRoom().width) * 0.5f,
                           static_cast<float>(world.CurrentRoom().height) * 0.5f);
    for (int i = 0; i < 180 && !world.Transition().active; ++i) {
        world.Step({static_cast<float>(edx), static_cast<float>(edy)});
    }
    while (world.Transition().active) world.Step({});

    auto [bdx, bdy] = game::DirectionDelta(game::Opposite(static_cast<game::Direction>(exitDir)));
    world.SetPlayerPosition(static_cast<float>(world.CurrentRoom().width) * 0.5f,
                           static_cast<float>(world.CurrentRoom().height) * 0.5f);
    for (int i = 0; i < 180 && !world.Transition().active; ++i) {
        world.Step({static_cast<float>(bdx), static_cast<float>(bdy)});
    }
    while (world.Transition().active) world.Step({});
    if (world.CurrentRoomIndex() != treasRoomIdx || !p0->taken || !p1->taken) {
        reason = "보물 방 재진입 시 받침대 상태가 유지되지 않았다";
        return false;
    }

    // 방 템플릿을 핫 리로드하면 받침대가 새 위치로 옮겨지고, 이미 집은 방은 집은 상태로 남는다
    {
        std::vector<fs::path> roomPaths;
        for (const auto& entry : fs::directory_iterator(roomsDir)) {
            if (entry.path().extension() == ".txt") {
                roomPaths.push_back(entry.path());
            }
        }
        std::sort(roomPaths.begin(), roomPaths.end());
        std::vector<std::string> names;
        std::vector<std::string> texts;
        for (const fs::path& path : roomPaths) {
            std::ifstream in(path, std::ios::binary);
            std::ostringstream ss;
            ss << in.rdbuf();
            names.push_back(path.filename().string());
            texts.push_back(ss.str());
        }
        const game::TileCoord oldPed = world.CurrentRoom().pedestals[0];
        bool moved = false;
        for (size_t i = 0; i < names.size(); ++i) {
            if (names[i].rfind("treasure", 0) != 0) {
                continue;
            }
            // 첫 받침대를 왼쪽 빈 칸으로 한 칸 옮긴다
            std::istringstream lines(texts[i]);
            std::string line;
            std::string rewritten;
            int row = 0;
            while (std::getline(lines, line)) {
                if (row == oldPed.y && oldPed.x > 1 && line[static_cast<size_t>(oldPed.x - 1)] == '.') {
                    std::swap(line[static_cast<size_t>(oldPed.x)], line[static_cast<size_t>(oldPed.x - 1)]);
                    moved = true;
                }
                rewritten += line + "\n";
                row++;
            }
            texts[i] = rewritten;
        }
        std::vector<game::RoomTemplateUnit> units;
        for (size_t i = 0; i < names.size(); ++i) {
            units.push_back({names[i], texts[i]});
        }
        if (!moved || !world.LoadRoomUnits(units, err)) {
            reason = "받침대를 옮긴 방 템플릿 핫 리로드 실패: " + err;
            return false;
        }
        const game::RelicPedestal* movedPed = world.PedestalAt(treasRoomIdx, oldPed.x - 1, oldPed.y);
        if (!movedPed || !movedPed->taken || world.PedestalAt(treasRoomIdx, oldPed.x, oldPed.y)) {
            reason = "방 템플릿 핫 리로드 후 받침대 위치나 집은 상태가 갱신되지 않았다";
            return false;
        }
    }

    // 유물 5종 개별 효과 검증
    world.NewRun(2);
    const int baseMaxHp = world.PlayerState().maxHp;
    const int baseAttackDamage = world.PlayerState().damage;
    const float baseSpeed = world.PlayerState().speed;
    if (!world.GrantRelic("HeartVessel") || world.PlayerState().maxHp <= baseMaxHp) {
        reason = "HeartVessel 최대 체력 증가 실패";
        return false;
    }
    if (!world.GrantRelic("KeenEdge") || world.PlayerState().damage <= baseAttackDamage) {
        reason = "KeenEdge 공격력 증가 실패";
        return false;
    }
    if (!world.GrantRelic("SwiftBoots") || world.PlayerState().speed <= baseSpeed) {
        reason = "SwiftBoots 이동 속도 증가 실패";
        return false;
    }
    if (!world.GrantRelic("AegisCrest") ||
        world.PlayerState().guard.parryWindowBonusTicks != game::kAegisParryBonusTicks) {
        reason = "AegisCrest 패링 창 보너스 실패";
        return false;
    }
    if (!world.GrantRelic("VampiricFang")) {
        reason = "VampiricFang 획득 실패";
        return false;
    }

    // VampiricFang: 투사체 패링 성공 시 체력 1 회복
    world.SetPlayerPosition(10.0f, 5.5f);
    world.Step({1.0f, 0.0f});  // East
    world.SetPlayerPosition(10.0f, 5.5f);
    world.SetPlayerHp(world.PlayerState().maxHp - 2);
    const int hpBeforeParry = world.PlayerState().hp;
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 10.6f, 5.5f, -1.0f, 0.0f,
                           6.0f, 0.16f, 1, 20.0f, 120, -1, 0});
    world.Step({0.0f, 0.0f, false, true, true});
    if (world.PlayerState().hp != hpBeforeParry + 1) {
        reason = "VampiricFang 패링 회복이 동작하지 않았다";
        return false;
    }
    return true;
}

static bool TestGameBossCryptGuardian(std::string& reason) {
    game::World world;
    std::string err;
    const fs::path roomsDir = fs::path(LOOM_TOPVIEW_DIR) / "Rooms";
    const fs::path scriptsDir = fs::path(LOOM_TOPVIEW_DIR) / "Scripts";
    if (!world.LoadRooms(roomsDir, err) || !world.LoadScripts(scriptsDir, err)) {
        reason = "에셋 로드 실패: " + err;
        return false;
    }
    world.NewRun(1);

    if (!NavigateToRoomType(world, game::RoomType::Boss, reason)) {
        return false;
    }

    // BossRoom.loom: 문 잠금 후 0.3s 뒤 CryptGuardian 스폰
    world.Step({});
    if (!world.CurrentRoom().doorsLocked) {
        reason = "보스 방 진입 후 문이 잠기지 않았다";
        return false;
    }
    const int spawnWait = static_cast<int>(std::lround(0.3 * game::kTickRate)) + 2;
    for (int i = 0; i < spawnWait; ++i) {
        world.Step({});
    }
    if (world.Enemies().Size() != 1 || !world.EnemyState(0).isBoss || world.EnemyState(0).defId != "CryptGuardian" ||
        world.EnemyState(0).phase != 1 || world.EnemyStateName(0) != "Phase1") {
        reason = "CryptGuardian Phase1 스폰이 정상 동작하지 않았다";
        return false;
    }

    // 반사 투사체 명중 시 Groggy 진입 확인
    float bx = world.EnemyState(0).x;
    float by = world.EnemyState(0).y;
    world.SetPlayerPosition(bx, by + 2.5f);
    world.Step({0.0f, -1.0f});  // North (보스 방향)
    world.SetPlayerPosition(bx, by + 2.5f);
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, bx, by + 1.9f, 0.0f, 1.0f,
                           6.0f, 0.16f, 1, 20.0f, 120, -1, 0});
    world.Step({0.0f, 0.0f, false, true, true});
    for (int i = 0; i < world.Combat().parryHitstopTicks + 30 && world.EnemyStateName(0) != "Groggy"; ++i) {
        world.Step({});
    }
    if (world.EnemyStateName(0) != "Groggy") {
        reason = "반사 투사체 명중 시 보스가 Groggy 로 전환되지 않았다";
        return false;
    }

    // Groggy 종료 후 HP 절반 이하로 깎아 watch -> Phase2Intro -> Phase2 전환 확인
    for (int i = 0; i < 120 && world.EnemyStateName(0) == "Groggy"; ++i) {
        world.Step({});
    }
    world.SetPlayerHp(world.PlayerState().maxHp);  // 풀피
    const int64_t phase2Threshold = world.EnemyState(0).maxHp / 2;
    const std::optional<int64_t> phase2Hp = phase2Threshold;
    if (!phase2Hp) {
        reason = "CryptGuardian 스크립트에서 _phase2Hp 필드를 찾지 못했다";
        return false;
    }
    for (int hit = 0; hit < 20 && world.EnemyState(0).hp > *phase2Hp; ++hit) {
        const game::Enemy& boss = world.EnemyState(0);
        world.SetPlayerHp(world.PlayerState().maxHp);
        const bool attackFromRight = boss.x < 2.2f;
        const float px = attackFromRight ? boss.x + 1.0f : boss.x - 1.0f;
        const float faceX = attackFromRight ? -1.0f : 1.0f;
        world.SetPlayerPosition(px, boss.y);
        world.Step({faceX, 0.0f});
        world.SetPlayerPosition(px, boss.y);
        world.Step({0.0f, 0.0f, true});
        for (int w = 0; w < world.Combat().attackCooldownTicks + 2; ++w) {
            world.Step({});
        }
    }
    bool sawPhase2 = (world.EnemyState(0).phase == 2);
    bool sawSpreadBarrage = false;
    world.SetPlayerPosition(4.0f, 5.5f);
    for (int i = 0; i < 240; ++i) {
        world.Step({});
        if (world.EnemyStateName(0) == "Phase2" && world.EnemyState(0).phase == 2) {
            sawPhase2 = true;
        }
        if (sawPhase2 && world.Projectiles().size() >= 3) {
            sawSpreadBarrage = true;
            break;
        }
    }
    if (!sawPhase2) {
        reason = "보스 Phase2 전환이 관측되지 않았다 (state=" + std::string(world.EnemyStateName(0)) +
                 ", hp=" + std::to_string(world.EnemyState(0).hp) + ")";
        return false;
    }
    if (!sawSpreadBarrage) {
        reason = "보스 Phase2 병렬 track 부채꼴 탄막이 관측되지 않았다";
        return false;
    }

    // 보스 처치 -> 문 해제 + RunState::Victory
    for (int hit = 0; hit < 24 && !world.EnemyState(0).dead; ++hit) {
        const game::Enemy& boss = world.EnemyState(0);
        world.SetPlayerHp(world.PlayerState().maxHp);
        const bool attackFromRight = boss.x < 2.2f;
        const float px = attackFromRight ? boss.x + 1.0f : boss.x - 1.0f;
        const float faceX = attackFromRight ? -1.0f : 1.0f;
        world.SetPlayerPosition(px, boss.y);
        world.Step({faceX, 0.0f});
        world.SetPlayerPosition(px, boss.y);
        world.Step({0.0f, 0.0f, true});
        for (int w = 0; w < world.Combat().attackCooldownTicks + 2; ++w) {
            world.Step({});
        }
    }
    for (int i = 0; i < 60 && world.State() != game::RunState::Victory; ++i) {
        world.Step({});
    }
    if (!world.EnemyState(0).dead || world.CurrentRoom().doorsLocked || !world.Stairs().active) {
        reason = "보스 처치 후 문 해제 또는 Victory 상태 전환이 실패했다";
        return false;
    }
    // 보스 보상 하트 두 개는 서로 다른 자리에 놓인다(디버그 강제 클리어와 같은 보상 경로)
    std::vector<const game::HeartPickup*> bossHearts;
    for (const game::HeartPickup& h : world.HeartPickups()) {
        if (h.roomIndex == world.CurrentRoomIndex()) {
            bossHearts.push_back(&h);
        }
    }
    if (bossHearts.size() != 2 ||
        (bossHearts[0]->x == bossHearts[1]->x && bossHearts[0]->y == bossHearts[1]->y)) {
        reason = "보스 보상 하트가 두 개가 아니거나 같은 자리에 겹쳤다";
        return false;
    }
    return true;
}

static bool TestGameAudioEvents(std::string& reason) {
    const char* sfxSource = R"(
script Enemy {
    initial state Idle {
        enter {
            LockDoors();
            wait 2;
            FireProjectile(vec2(1.0, 0.0), 6.0, 1);
            wait 2;
            SetBossPhase(2);
            wait 2;
            UnlockDoors();
        }
        on Died {
            SetDead();
        }
    }
}
)";
    game::World world;
    std::string err;
    if (!world.LoadSource(sfxSource, err)) {
        reason = "LoadSource 실패: " + err;
        return false;
    }

    auto hasSfx = [](const std::vector<game::SfxId>& list, game::SfxId target) {
        return std::find(list.begin(), list.end(), target) != list.end();
    };

    // 1. 근접 공격(SwordSwing) + 풀피 검기(SwordBeam) + 적 명중(EnemyHit) + 적 사망(EnemyDie)
    world.SetPlayerPosition(8.0f, 5.5f);
    world.Step({1.0f, 0.0f});  // East 바라보기
    world.SetPlayerPosition(8.0f, 5.5f);
    world.SpawnEnemy({"Enemy", 9.0f, 5.5f, 2, {}});
    world.ConsumeSfxEvents();

    world.Step({0.0f, 0.0f, true});
    std::vector<game::SfxId> events = world.ConsumeSfxEvents();
    if (!hasSfx(events, game::SfxId::SwordSwing) || !hasSfx(events, game::SfxId::SwordBeam) ||
        !hasSfx(events, game::SfxId::EnemyHit)) {
        reason = "근접 공격·검기·적 명중 SFX 이벤트가 누락되었다";
        return false;
    }
    if (!world.PendingSfxEvents().empty()) {
        reason = "ConsumeSfxEvents 호출 후 큐가 비워지지 않았다";
        return false;
    }

    // 쿨다운 후 두 번째 공격으로 적 처치(EnemyDie) + 스크립트의 DoorLock/EnemyShoot/BossPhase2/DoorUnlock 확인
    for (int i = 0; i < world.Combat().attackCooldownTicks + 10; ++i) {
        world.Step({});
    }
    std::vector<game::SfxId> scriptEvents = world.ConsumeSfxEvents();
    scriptEvents.insert(scriptEvents.end(), events.begin(), events.end());
    if (!hasSfx(scriptEvents, game::SfxId::DoorLock) || !hasSfx(scriptEvents, game::SfxId::EnemyShoot) ||
        !hasSfx(scriptEvents, game::SfxId::BossPhase2) || !hasSfx(scriptEvents, game::SfxId::DoorUnlock)) {
        reason = "문 잠금/해제·적 발사·보스 2페이즈 SFX 이벤트가 누락되었다";
        return false;
    }

    world.SetPlayerPosition(world.EnemyState(0).x - 0.9f, world.EnemyState(0).y);
    world.Step({0.0f, 0.0f, true});
    std::vector<game::SfxId> killEvents = world.ConsumeSfxEvents();
    if (!hasSfx(killEvents, game::SfxId::EnemyDie)) {
        reason = "적 사망(EnemyDie) SFX 이벤트가 누락되었다";
        return false;
    }

    // 2. 패링(ParrySuccess), 가드(ShieldGuard), 피격(PlayerHurt), 사망(GameOver)
    world.Reset();
    if (!world.PendingSfxEvents().empty()) {
        reason = "Reset 후 SFX 이벤트 큐가 비워지지 않았다";
        return false;
    }
    world.SetPlayerPosition(10.0f, 5.5f);
    world.Step({1.0f, 0.0f});  // East
    world.SetPlayerPosition(10.0f, 5.5f);
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 10.6f, 5.5f, -1.0f, 0.0f,
                           6.0f, 0.16f, 1, 20.0f, 120, -1, 0});
    world.ConsumeSfxEvents();
    world.Step({0.0f, 0.0f, false, true, true});  // 패링 창
    for (int i = 0; i < 3; ++i) {
        world.Step({0.0f, 0.0f, false, true, false});
    }
    if (!hasSfx(world.ConsumeSfxEvents(), game::SfxId::ParrySuccess)) {
        reason = "패링 성공(ParrySuccess) SFX 이벤트가 누락되었다";
        return false;
    }

    // 가드 유지 중 정면 투사체 -> ShieldGuard
    for (int i = 0; i < world.Combat().baseParryWindowTicks + 2; ++i) {
        world.Step({0.0f, 0.0f, false, true, false});
    }
    world.SetPlayerPosition(10.0f, 5.5f);
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 10.6f, 5.5f, -1.0f, 0.0f,
                           6.0f, 0.16f, 1, 20.0f, 120, -1, 0});
    world.ConsumeSfxEvents();
    for (int i = 0; i < 4; ++i) {
        world.Step({0.0f, 0.0f, false, true, false});
    }
    if (!hasSfx(world.ConsumeSfxEvents(), game::SfxId::ShieldGuard)) {
        reason = "방패 가드(ShieldGuard) SFX 이벤트가 누락되었다";
        return false;
    }

    // 무가드 피격 -> PlayerHurt, 체력 1에서 피격 -> GameOver
    world.SetPlayerHp(1);
    world.SetPlayerPosition(10.0f, 5.5f);
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 10.5f, 5.5f, -1.0f, 0.0f,
                           6.0f, 0.16f, 1, 20.0f, 120, -1, 0});
    world.ConsumeSfxEvents();
    for (int i = 0; i < 4; ++i) {
        world.Step({});
    }
    std::vector<game::SfxId> hurtEvents = world.ConsumeSfxEvents();
    if (!hasSfx(hurtEvents, game::SfxId::PlayerHurt) || !hasSfx(hurtEvents, game::SfxId::GameOver)) {
        reason = "피격(PlayerHurt) 또는 사망(GameOver) SFX 이벤트가 누락되었다";
        return false;
    }

    return true;
}

static bool TestGameCombatRewardsAndRelics(std::string& reason) {
    game::World world;
    std::string err;
    const fs::path roomsDir = fs::path(LOOM_TOPVIEW_DIR) / "Rooms";
    const fs::path scriptsDir = fs::path(LOOM_TOPVIEW_DIR) / "Scripts";
    if (!world.LoadRooms(roomsDir, err) || !world.LoadScripts(scriptsDir, err)) {
        reason = "에셋 로드 실패: " + err;
        return false;
    }
    world.NewRun(1);

    // 1. 보상 전투 방이 지정되어 있어야 한다
    if (world.Floor().rewardCombatRoom < 0 ||
        !world.Floor().rooms[static_cast<size_t>(world.Floor().rewardCombatRoom)].rewardCombat) {
        reason = "보상 전투 방이 지정되지 않았다";
        return false;
    }

    // 2. AegisCrest: 최대 가드 스태미나 +1
    const int baseStamina = world.PlayerState().guard.maxStamina;
    if (!world.GrantRelic("AegisCrest") ||
        world.PlayerState().guard.maxStamina != baseStamina + 1 ||
        world.PlayerState().guard.stamina != baseStamina + 1) {
        reason = "AegisCrest 최대 가드 스태미나 +1 효과가 적용되지 않았다";
        return false;
    }

    // 3. PrismShield: 투사체 패링 반사 시 3갈래 분열
    world.Reset();
    world.GrantRelic("PrismShield");
    world.SetPlayerPosition(10.0f, 5.5f);
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(10.0f, 5.5f);
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 10.6f, 5.5f, -1.0f, 0.0f,
                           12.0f, 0.16f, 1, 20.0f, 120, -1, 0});
    world.Step({0.0f, 0.0f, false, true, true});
    if (world.Projectiles().size() != 3) {
        world.Step({0.0f, 0.0f, false, true});
    }
    if (world.Projectiles().size() != 3) {
        reason = "PrismShield 투사체 3갈래 분열이 발동하지 않았다";
        return false;
    }

    // 4. ShockBuckler: 패링 성공 시 반경 2.2 타일 충격파(피해 1 + 넉백)
    world.Reset();
    world.GrantRelic("ShockBuckler");
    world.SetPlayerPosition(10.0f, 5.5f);
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(10.0f, 5.5f);
    int nearbySlime = world.SpawnEnemy({"Slime", 10.0f, 7.0f, 3, {}});
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 10.6f, 5.5f, -1.0f, 0.0f,
                           12.0f, 0.16f, 1, 20.0f, 120, -1, 0});
    world.Step({0.0f, 0.0f, false, true, true});
    if (world.EnemyState(static_cast<size_t>(nearbySlime)).hp != 2) {
        reason = "ShockBuckler 패링 충격파 피해가 적용되지 않았다";
        return false;
    }

    // 5. ShadowCloak: 구르기 무적 회피 시 패링 카운터 버프 획득
    world.Reset();
    world.GrantRelic("ShadowCloak");
    world.SetPlayerPosition(10.0f, 5.5f);
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(10.0f, 5.5f);
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 10.6f, 5.5f, -1.0f, 0.0f,
                           12.0f, 0.16f, 1, 20.0f, 120, -1, 0});
    world.Step({0.0f, 0.0f, false, false, false, true});
    if (world.PlayerState().parryCounterTicks != world.Combat().parryCounterTicks) {
        reason = "ShadowCloak 구르기 저스트 회피 시 카운터 버프가 부여되지 않았다";
        return false;
    }

    // 6. CrushingGauntlet: 벽꿍 추가 피해 2
    world.Reset();
    world.GrantRelic("CrushingGauntlet");
    world.Step({});
    world.SetPlayerPosition(17.5f, 5.5f);
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(17.5f, 5.5f);
    int slamIdx = world.SpawnEnemy({"Slime", 18.4f, 5.5f, 5, {}});
    world.Step({0.0f, 0.0f, true});
    const int hpAfterSword = world.EnemyState(static_cast<size_t>(slamIdx)).hp;
    for (int i = 0; i < 20 && !world.EnemyState(static_cast<size_t>(slamIdx)).knockback.wallSlamTriggered; ++i) {
        world.Step({});
    }
    if (!world.EnemyState(static_cast<size_t>(slamIdx)).knockback.wallSlamTriggered ||
        world.EnemyState(static_cast<size_t>(slamIdx)).hp != hpAfterSword - 2) {
        reason = "CrushingGauntlet 벽꿍 추가 피해 2가 적용되지 않았다";
        return false;
    }
    return true;
}

static bool TestGameDataDriven(std::string& reason) {
    game::World world;
    std::string err;
    if (!world.LoadRooms(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Rooms", err)) {
        reason = "LoadRooms 실패: " + err;
        return false;
    }
    if (!world.LoadData(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Data", err)) {
        reason = "LoadData 실패: " + err;
        return false;
    }
    const game::EnemyDef* slime = world.FindEnemyDef("Slime");
    if (!slime || slime->hp != 3 || std::abs(slime->radius - 0.34f) > 1e-3f) {
        reason = "Slime 기본 데이터 불일치";
        return false;
    }

    // 잘못된 JSON 사본은 거부되고 기존 데이터가 유지되어야 한다
    std::array<game::GameDataUnit, 1> badUnits = {{
        {"enemies.json", R"([{"id":"Bad","script":"Enemy","hp":-5,"radius":0.3,"spriteStyle":"generic"}])"},
    }};
    if (world.LoadDataUnits(badUnits, err)) {
        reason = "음수 hp JSON 이 통과됨";
        return false;
    }
    if (!world.FindEnemyDef("Slime")) {
        reason = "실패한 LoadDataUnits 뒤 기존 데이터가 유실됨";
        return false;
    }

    // 커스텀 적 정의 + 스크립트에서 SpawnEnemy 호출 검증
    std::array<game::GameDataUnit, 1> customUnits = {{
        {"enemies.json", R"([{"id":"TestGolem","script":"Enemy","hp":9,"radius":0.52,"isBoss":false,"spriteRow":2,"spriteStyle":"generic"}])"},
    }};
    if (!world.LoadDataUnits(customUnits, err)) {
        reason = "커스텀 LoadDataUnits 실패: " + err;
        return false;
    }
    const char* src = R"(
        script Enemy {
            initial state Idle {
                enter { wait 10; }
            }
        }
        script TestSpawner {
            initial state Run {
                enter {
                    SpawnEnemy("TestGolem", vec2(8.0, 5.0));
                }
            }
        }
    )";
    if (!world.LoadSource(src, err)) {
        reason = "LoadSource 실패: " + err;
        return false;
    }
    world.SetGameMode("TestSpawner");
    world.NewRun(1);
    world.Step({});
    if (world.Enemies().Size() != 1) {
        reason = "TestGolem 스폰 실패";
        return false;
    }
    const game::Enemy& e = world.EnemyState(0);
    if (e.defId != "TestGolem" || e.hp != 9 || std::abs(e.radius - 0.52f) > 1e-3f) {
        reason = "TestGolem 스탯이 JSON 정의와 다름";
        return false;
    }
    return true;
}

static bool TestGameModeScript(std::string& reason) {
    game::World world;
    std::string err;
    if (!world.LoadRooms(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Rooms", err)) {
        reason = "LoadRooms 실패: " + err;
        return false;
    }
    const char* src = R"(
        script Enemy {
            initial state Idle {
                on Died {
                    SetDead();
                }
            }
        }
        script CustomMode {
            int _roomsEntered = 0;
            int _enemiesDied = 0;
            initial state Active {
                enter {
                    SetPlayerStats(7, 7, 2, 6.0);
                    GrantRelicById("KeenEdge");
                }
                on RoomEntered {
                    _roomsEntered = _roomsEntered + 1;
                    if (RoomKindCurrent() == RoomKind.Start) {
                        SpawnEnemy("Slime", vec2(10.0, 4.0));
                    }
                }
                on EnemyDied {
                    _enemiesDied = _enemiesDied + 1;
                    Log("mode_died={0}", _enemiesDied);
                }
            }
        }
    )";
    if (!world.LoadSource(src, err)) {
        reason = "LoadSource 실패: " + err;
        return false;
    }
    world.SetGameMode("CustomMode");
    world.NewRun(1);
    world.Step({});
    if (world.PlayerState().maxHp != 7 || world.PlayerState().damage != 3 || !world.HasRelic("KeenEdge")) {
        reason = "CustomMode 초기 플레이어 스탯/유물 적용 실패";
        return false;
    }
    if (world.Enemies().Size() != 1) {
        reason = "CustomMode RoomEntered 스폰 실패";
        return false;
    }
    // 적 처치 시 EnemyDied 이벤트가 CustomMode 에 전달되는지 확인
    world.SetPlayerPosition(10.0f, 3.2f);
    game::Input atk{};
    atk.attack = true;
    for (int i = 0; i < 12; ++i) {
        world.Step(i == 0 ? atk : game::Input{});
    }
    bool foundModeLog = false;
    for (const std::string& l : world.Logs()) {
        if (l == "mode_died=1") {
            foundModeLog = true;
            break;
        }
    }
    if (!foundModeLog) {
        reason = "CustomMode EnemyDied 이벤트 미전달";
        return false;
    }
    return true;
}

static bool TestGameCombatConfigAndSkill(std::string& reason) {
    game::World world;
    std::string err;
    if (!world.LoadRooms(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Rooms", err)) {
        reason = "LoadRooms 실패: " + err;
        return false;
    }
    if (!world.LoadData(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Data", err)) {
        reason = "LoadData 실패: " + err;
        return false;
    }
    if (!world.LoadScripts(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Scripts", err)) {
        reason = "LoadScripts 실패: " + err;
        return false;
    }

    // 잘못된 combat.json 은 거부되고 기존 값이 유지되어야 한다
    std::array<game::GameDataUnit, 1> badCombat = {{
        {"combat.json", R"({"player":{"maxHp":-3}})"},
    }};
    if (world.LoadDataUnits(badCombat, err)) {
        reason = "음수 maxHp combat.json 이 통과됨";
        return false;
    }
    if (world.Combat().playerMaxHp != 5) {
        reason = "실패한 combat.json 뒤 기본 값이 유실됨";
        return false;
    }

    // 커스텀 combat.json 적용 확인
    std::array<game::GameDataUnit, 1> customCombat = {{
        {"combat.json", R"({"player":{"maxHp":8,"defaultSkill":"WhirlwindSlash"}})"},
    }};
    if (!world.LoadDataUnits(customCombat, err)) {
        reason = "커스텀 combat.json 로드 실패: " + err;
        return false;
    }
    world.NewRun(1);
    if (world.PlayerState().maxHp != 8 || world.PlayerState().hp != 8) {
        reason = "커스텀 combat.json maxHp 미적용";
        return false;
    }

    // WhirlwindSlash 스킬 발동 + 쿨타임 확인
    world.SetPlayerPosition(10.0f, 5.5f);
    int slimeIdx = world.SpawnEnemy({"Slime", 11.2f, 5.5f, 3, {}});
    game::Input skillInput{};
    skillInput.skill = true;
    world.Step(skillInput);
    world.Step({});
    if (world.EnemyState(static_cast<size_t>(slimeIdx)).hp != 1) {
        reason = "WhirlwindSlash 스킬 피해가 적용되지 않았다";
        return false;
    }
    if (world.PlayerState().skillCooldownTicks <= 0) {
        reason = "스킬 쿨타임이 설정되지 않았다";
        return false;
    }
    // 쿨타임 중 재발동 불가 확인
    world.Step(skillInput);
    world.Step({});
    if (world.EnemyState(static_cast<size_t>(slimeIdx)).hp != 1) {
        reason = "쿨타임 중 스킬이 재발동되었다";
        return false;
    }
    // DashStrike 교체 확인
    if (!world.EquipSkill("DashStrike") || world.PlayerState().equippedSkillId != "DashStrike") {
        reason = "DashStrike 스킬 교체 실패";
        return false;
    }
    return true;
}

bool RunGameNewRelicsAndSkillTest(std::string& reason) {
    game::World world;
    std::string err;
    if (!world.LoadData(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Data", err) ||
        !world.LoadScripts(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Scripts", err)) {
        reason = "로드 실패: " + err;
        return false;
    }
    world.NewRun(1);
    world.GrantRelic("ChronoCharm");
    world.GrantRelic("TempestRing");
    world.EquipSkill("FlameWave");
    world.Step({});

    game::Input skillIn{};
    skillIn.skill = true;
    world.Step(skillIn);
    if (world.Projectiles().size() < 3) {
        reason = "FlameWave 3갈래 투사체 미발사";
        return false;
    }
    if (world.PlayerState().skillCooldownTicks >= 90) {
        reason = "ChronoCharm 스킬 쿨감 미적용";
        return false;
    }

    for (int hit = 0; hit < 3; ++hit) {
        for (int t = 0; t < 25; ++t) {
            world.Step({});
        }
        game::Input atk{};
        atk.attack = true;
        world.Step(atk);
    }
    if (world.Projectiles().empty()) {
        reason = "TempestRing 3타 검기 미발사";
        return false;
    }
    return true;
}

bool RunGameInputBufferAndAimTest(std::string& reason) {
    game::World world;
    std::string err;
    if (!world.LoadScripts(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Scripts", err)) {
        reason = "로드 실패: " + err;
        return false;
    }
    world.NewRun(1);

    // 1. 사각형 히트박스 판정(전방 모서리 명중 + 후방 미명중) 및 전진 스텝 확인
    world.Step({1.0f, 0.0f});  // East 바라보기
    world.SetPlayerPosition(10.0f, 5.0f);
    int frontIdx = world.SpawnEnemy({"Enemy", 11.2f, 5.7f, 3});  // 전방 측면 모서리
    int backIdx = world.SpawnEnemy({"Enemy", 8.5f, 5.0f, 3});    // 후방
    float startX = world.PlayerState().x;
    world.Step({0.0f, 0.0f, true});
    if (world.EnemyState(static_cast<size_t>(frontIdx)).hp >= 3) {
        reason = "사각형 히트박스 전방 모서리 적 미명중";
        return false;
    }
    if (world.EnemyState(static_cast<size_t>(backIdx)).hp != 3) {
        reason = "사각형 히트박스 후방 적 오명중";
        return false;
    }
    for (int i = 0; i < game::kAttackLungeTicks; ++i) {
        world.Step({});
    }
    if (world.PlayerState().x <= startX + 0.1f) {
        reason = "공격 전진 스텝 미적용";
        return false;
    }

    while (world.PlayerState().attack.cooldownTicks > 0 || world.HitstopTicks() > 0) {
        world.Step({});
    }
    world.NewRun(1);
    world.Step({0.0f, 0.0f, true});
    world.Step({1.0f, 0.0f, false, false, false, true, false});
    if (!world.PlayerState().IsRolling() || world.PlayerState().attack.visualTicks != 0) {
        reason = "공격 중 구르기 캔슬 실패";
        return false;
    }

    world.NewRun(1);
    world.Step({0.0f, 0.0f, true});
    while (world.PlayerState().attack.cooldownTicks > 3) {
        world.Step({});
    }
    world.Step({0.0f, 0.0f, true});
    bool triggered = false;
    for (int i = 0; i < 10; ++i) {
        world.Step({});
        if (world.PlayerState().attack.visualTicks > 0) {
            triggered = true;
            break;
        }
    }
    if (!triggered) {
        reason = "선입력 버퍼링 자동 발동 실패";
        return false;
    }
    return true;
}

bool RunGameWeaponScriptsTest(std::string& reason) {
    game::World world;
    std::string err;
    if (!world.LoadData(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Data", err) ||
        !world.LoadScripts(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Scripts", err)) {
        reason = "로드 실패: " + err;
        return false;
    }
    world.NewRun(1);
    world.SetPlayerHp(3);  // 풀피 검기 비활성

    // 1. WeaponSword 3타 콤보(1·2타 1피해, 3타 2피해) 확인
    world.Step({1.0f, 0.0f});  // East
    int dummyIdx = world.SpawnEnemy({"Enemy", 11.2f, 5.0f, 10});
    for (int hit = 1; hit <= 3; ++hit) {
        world.SetPlayerPosition(10.0f, 5.0f);
        world.SpawnEnemy({"Enemy", 11.2f, 5.0f, 10});
        int hpBefore = world.EnemyState(static_cast<size_t>(dummyIdx)).hp;
        world.Step({0.0f, 0.0f, true});
        int expectedDmg = (hit == 3) ? 2 : 1;
        if (world.EnemyState(static_cast<size_t>(dummyIdx)).hp != hpBefore - expectedDmg) {
            reason = "WeaponSword 콤보 " + std::to_string(hit) + "타 피해 불일치";
            return false;
        }
        for (int t = 0; t < 26; ++t) {
            world.Step({});
        }
    }

    // 2. EquipWeapon("Spear") 긴 사거리(2.1타일) 명중 확인
    if (!world.EquipWeapon("Spear")) {
        reason = "EquipWeapon(Spear) 실패";
        return false;
    }
    world.SetPlayerPosition(10.0f, 5.0f);
    int farIdx = world.SpawnEnemy({"Enemy", 12.1f, 5.0f, 5});
    world.Step({0.0f, 0.0f, true});
    if (world.EnemyState(static_cast<size_t>(farIdx)).hp >= 5) {
        reason = "WeaponSpear 사거리 명중 실패";
        return false;
    }

    // 3. EquipWeapon("Bow") 원거리 투사체 발사 확인
    if (!world.EquipWeapon("Bow")) {
        reason = "EquipWeapon(Bow) 실패";
        return false;
    }
    while (world.PlayerState().attack.cooldownTicks > 0 || world.HitstopTicks() > 0) {
        world.Step({});
    }
    world.SetPlayerPosition(10.0f, 5.0f);
    world.Step({0.0f, 0.0f, true});
    if (world.Projectiles().empty()) {
        world.Step({});
    }
    if (world.Projectiles().empty()) {
        reason = "WeaponBow 원거리 투사체 미발사";
        return false;
    }

    // 4. 시작 방 무기 거치대 맞교환 확인
    world.NewRun(1);
    if (world.WeaponPedestals().empty()) {
        reason = "시작 방 무기 거치대 미생성";
        return false;
    }
    const auto& wp = world.WeaponPedestals().front();
    std::string expectedWeapon = wp.weaponId;
    world.SetPlayerPosition(static_cast<float>(wp.tx) + 0.5f, static_cast<float>(wp.ty) + 0.5f);
    world.Step({0.0f, 0.0f, true});
    if (world.PlayerState().equippedWeaponId != expectedWeapon || world.WeaponPedestals().front().weaponId != "Sword") {
        reason = "시작 방 무기 거치대 맞교환 실패";
        return false;
    }
    return true;
}

bool RunGameDebugApiTest(std::string& reason) {
    game::World world;
    std::string err;
    const fs::path gameDir(LOOM_TOPVIEW_DIR);
    if (!world.LoadRooms(gameDir / "Rooms", err) || !world.LoadData(gameDir / "Data", err) ||
        !world.LoadScripts(gameDir / "Scripts", err)) {
        reason = "게임 리소스 로드 실패: " + err;
        return false;
    }
    world.NewRun(42);

    // 1. MaxHP / HP / GodMode / NoCooldown
    world.SetPlayerMaxHp(12);
    world.SetPlayerHp(12);
    if (world.PlayerState().maxHp != 12 || world.PlayerState().hp != 12) {
        reason = "SetPlayerMaxHp/SetPlayerHp 실패";
        return false;
    }
    world.SetGodMode(true);
    world.SetNoCooldown(true);
    world.GrantParryCounter();
    if (!world.GodMode() || !world.NoCooldown() || world.PlayerState().parryCounterTicks <= 0) {
        reason = "GodMode/NoCooldown/GrantParryCounter 상태 실패";
        return false;
    }

    // 구르기 후에도 쿨다운 0 유지
    game::Input rollInput{};
    rollInput.moveX = 1.0f;
    rollInput.roll = true;
    world.Step(rollInput);
    for (int t = 0; t < 25; ++t) {
        world.Step({});
    }
    if (world.PlayerState().roll.cooldownTicks != 0) {
        reason = "NoCooldown 중 rollCooldownTicks가 0이 아님";
        return false;
    }

    // 2. 유물 추가/제거/전체 해제
    const int baseMaxHp = world.PlayerState().maxHp;
    if (world.GrantRelic("VitalityRing")) {
        if (!world.RemoveRelic("VitalityRing") || world.HasRelic("VitalityRing") ||
            world.PlayerState().maxHp != baseMaxHp) {
            reason = "RemoveRelic 실패";
            return false;
        }
    }
    world.GrantRelic("VitalityRing");
    world.ClearRelics();
    if (world.RelicCount() != 0) {
        reason = "ClearRelics 실패";
        return false;
    }

    // 3. 적 소환, 전체 처치, 문 잠금, 방 강제 클리어
    int spawnedIdx = world.SpawnEnemyNearPlayer("Slime");
    if (spawnedIdx < 0 || world.AliveEnemyCount() < 1) {
        reason = "SpawnEnemyNearPlayer 실패";
        return false;
    }
    world.SetDoorsLocked(true);
    if (!world.CurrentRoom().doorsLocked) {
        reason = "SetDoorsLocked(true) 실패";
        return false;
    }
    world.ForceClearRoom();
    if (world.AliveEnemyCount() != 0 || !world.CurrentRoom().cleared || world.CurrentRoom().doorsLocked) {
        reason = "ForceClearRoom 실패";
        return false;
    }

    // 4. 방 텔레포트 및 층 점프
    if (world.Floor().rooms.size() > 1) {
        int targetRoom = (world.CurrentRoomIndex() == 0) ? 1 : 0;
        if (!world.TeleportToRoom(targetRoom) || world.CurrentRoomIndex() != targetRoom) {
            reason = "TeleportToRoom 실패";
            return false;
        }
    }
    if (!world.JumpToFloor(2) || world.FloorNumber() != 2) {
        reason = "JumpToFloor(2) 실패";
        return false;
    }
    return true;
}

bool RunGamePlayerScriptTest(std::string& reason) {
    game::World world;
    std::string err;
    if (!world.LoadData(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Data", err) ||
        !world.LoadScripts(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Scripts", err)) {
        reason = "로드 실패: " + err;
        return false;
    }
    world.NewRun(1);
    world.SetPlayerHp(3);

    if (world.PlayerScriptName() != "PlayerSword" || world.PlayerStateName() != "Idle") {
        reason = "초기 플레이어 스크립트/상태 불일치: " + std::string(world.PlayerScriptName()) + "/" +
                 std::string(world.PlayerStateName());
        return false;
    }
    if (!world.ScriptScheduler() || !world.ScriptScheduler()->IsAlive(world.PlayerHandle())) {
        reason = "플레이어가 단일 ScriptScheduler에 소속되지 않았다";
        return false;
    }

    // 1. PlayerSword 3타 콤보 상태 전이: Idle -> Slash1 -> Slash1End -> Slash2 -> Slash2End -> Slash3 -> Idle
    world.Step({0.0f, 0.0f, true});
    if (world.PlayerStateName() != "Slash1") {
        reason = "1타 상태 전이 실패: " + std::string(world.PlayerStateName());
        return false;
    }
    for (int i = 0; i < 10; ++i) {
        world.Step({});
    }
    if (world.PlayerStateName() != "Slash1End") {
        reason = "Slash1End 전이 실패: " + std::string(world.PlayerStateName());
        return false;
    }
    while (world.PlayerState().attack.cooldownTicks > 0) {
        world.Step({});
    }
    world.Step({0.0f, 0.0f, true});
    if (world.PlayerStateName() != "Slash2") {
        reason = "2타 상태 전이 실패: " + std::string(world.PlayerStateName());
        return false;
    }
    for (int i = 0; i < 10; ++i) {
        world.Step({});
    }
    if (world.PlayerStateName() != "Slash2End") {
        reason = "Slash2End 전이 실패: " + std::string(world.PlayerStateName());
        return false;
    }
    while (world.PlayerState().attack.cooldownTicks > 0) {
        world.Step({});
    }
    world.Step({0.0f, 0.0f, true});
    if (world.PlayerStateName() != "Slash3") {
        reason = "3타 상태 전이 실패: " + std::string(world.PlayerStateName());
        return false;
    }
    for (int i = 0; i < 10; ++i) {
        world.Step({});
    }
    if (world.PlayerStateName() != "Idle") {
        reason = "3타 후 Idle 복귀 실패: " + std::string(world.PlayerStateName());
        return false;
    }

    // 2. 가드 유지 및 해제
    world.Step({0.0f, 0.0f, false, true, true});
    if (world.PlayerStateName() != "Guard" || !world.PlayerState().guard.active) {
        reason = "Guard 상태 전이 실패: " + std::string(world.PlayerStateName());
        return false;
    }
    world.Step({0.0f, 0.0f, false, false, false});
    if (world.PlayerStateName() != "Idle" || world.PlayerState().guard.active) {
        reason = "GuardUp 후 Idle 복귀 실패: " + std::string(world.PlayerStateName());
        return false;
    }

    // 3. 구르기 상태 전이 및 종료 후 Idle 복귀
    world.Step({1.0f, 0.0f, false, false, false, true});
    if (world.PlayerStateName() != "Roll" || !world.PlayerState().IsRolling()) {
        reason = "Roll 상태 전이 실패: " + std::string(world.PlayerStateName());
        return false;
    }
    for (int i = 1; i <= world.Combat().rollDurationTicks; ++i) {
        world.Step({});
    }
    if (world.PlayerStateName() != "Idle" || world.PlayerState().IsRolling()) {
        reason = "Roll 종료 후 Idle 복귀 실패: " + std::string(world.PlayerStateName());
        return false;
    }

    // 4. 무기 교체 시 스크립트 전환 확인
    if (!world.EquipWeapon("Spear") || world.PlayerScriptName() != "PlayerSpear") {
        reason = "Spear 무기 스크립트 전환 실패";
        return false;
    }
    if (!world.EquipWeapon("Bow") || world.PlayerScriptName() != "PlayerBow") {
        reason = "Bow 무기 스크립트 전환 실패";
        return false;
    }
    while (world.PlayerState().attack.cooldownTicks > 0) {
        world.Step({});
    }
    world.Step({0.0f, 0.0f, true});
    if (world.Projectiles().empty()) {
        reason = "PlayerBow 공용 FireProjectile 발사 실패";
        return false;
    }
    world.SetPlayerHp(0);
    world.Step({});
    world.Step({});
    if (world.PlayerStateName() != "Dead" || !world.PlayerState().dead) {
        reason = "플레이어 사망 시 Dead 상태/dead 플래그 전환 실패";
        return false;
    }
    return true;
}

// 데이터 JSON 의 지수 표기·int 범위 검사, combat.json 의 defaultWeapon, weapons.json 오류 문구를 본다
// 게임이 내보낸 호스트 매니페스트만으로(게임 빌드 없이, loom check 처럼) Game/TopView/Scripts 가 컴파일된다
static bool TestGameHostManifestScripts(std::string& reason) {
    game::World world;
    loom::Host gameHost;
    std::string err;
    if (!gameHost.ImportManifestJson(world.Host().ExportManifestJson(), &err)) {
        reason = "game::World 매니페스트 임포트 실패: " + err;
        return false;
    }
    std::vector<fs::path> scriptPaths;
    for (const auto& entry : fs::directory_iterator(fs::path(LOOM_TOPVIEW_DIR) / "Scripts")) {
        if (entry.is_regular_file() && entry.path().extension() == ".loom") {
            scriptPaths.push_back(entry.path());
        }
    }
    std::sort(scriptPaths.begin(), scriptPaths.end());
    std::vector<std::string> contents(scriptPaths.size());
    std::vector<loom::SourceUnit> units;
    for (size_t i = 0; i < scriptPaths.size(); ++i) {
        contents[i] = ReadAll(scriptPaths[i]);
        units.push_back({scriptPaths[i].filename().string(), contents[i]});
    }
    loom::StringPool gameStrings;
    loom::CompileResult gameCr = loom::CompileUnits(units, gameStrings, gameHost);
    if (!gameCr.module) {
        reason = "game::World 매니페스트로 Game/TopView/Scripts 컴파일 실패";
        return false;
    }
    return true;
}

bool RunGameDataParsingTest(std::string& reason) {
    game::World world;
    std::string err;
    const std::string otherWeapon = [&] {
        for (const game::WeaponDef& w : world.Data().weapons) {
            if (w.id != world.Combat().defaultWeapon) {
                return w.id;
            }
        }
        return std::string();
    }();
    if (otherWeapon.empty()) {
        reason = "기본 무기 말고 다른 무기 정의가 없다";
        return false;
    }
    const std::string combat =
        "{\"player\":{\"speed\":2.5e0,\"radius\":3.5E-1,\"defaultWeapon\":\"" + otherWeapon + "\"}}";
    std::array<game::GameDataUnit, 1> good = {{{"combat.json", combat}}};
    if (!world.LoadDataUnits(good, err)) {
        reason = "지수 표기 combat.json 로드 실패: " + err;
        return false;
    }
    if (std::abs(world.Combat().playerSpeed - 2.5f) > 1e-6f || std::abs(world.Combat().playerRadius - 0.35f) > 1e-6f) {
        reason = "지수 표기 실수 값이 어긋났다";
        return false;
    }
    if (!world.LoadSource("script Enemy { initial state Idle {} } script Player { initial state Idle {} }", err)) {
        reason = "LoadSource 실패: " + err;
        return false;
    }
    world.NewRun(1);
    if (world.PlayerState().equippedWeaponId != otherWeapon) {
        reason = "combat.json defaultWeapon 이 새 런의 장착 무기에 반영되지 않았다";
        return false;
    }

    struct BadCase {
        const char* name;
        const char* content;
        const char* expectPrefix;
    };
    const BadCase bad[] = {
        {"combat.json", "{\"player\":{\"maxHp\":99999999999}}", "JSON 정수가 int 범위"},
        {"combat.json", "{\"player\":{\"speed\":1e}}", "JSON 지수 뒤"},
        {"weapons.json", "[{\"id\":\"\",\"name\":\"x\",\"script\":\"y\"}]", "weapons.json:"},
        {"upgrades.json", "[{\"id\":\"X\",\"name\":\"x\",\"rollCooldownScale\":0}]", "upgrades.json:"},
        {"upgrades.json", "[{\"id\":\"X\",\"name\":\"x\"},{\"id\":\"X\",\"name\":\"y\"}]", "upgrades.json:"},
    };
    for (const BadCase& c : bad) {
        std::array<game::GameDataUnit, 1> units = {{{c.name, c.content}}};
        std::string badErr;
        if (world.LoadDataUnits(units, badErr) || badErr.rfind(c.expectPrefix, 0) != 0) {
            reason = std::string("잘못된 데이터가 거부되지 않았거나 오류 문구가 다르다: ") + c.content + " -> " + badErr;
            return false;
        }
    }
    return true;
}


// 보스를 잡으면 스킬·무기·체급 받침대가 한 묶음으로 나오고, 하나를 집으면 나머지가 사라진다.
// 체급 효과와 구르기 쿨타임 배율은 Data/upgrades.json 을 읽어 기대를 계산한다
bool RunGameBossRewardChoiceTest(std::string& reason) {
    const fs::path gameDir(LOOM_TOPVIEW_DIR);
    auto load = [&](game::World& world) {
        std::string err;
        if (!world.LoadRooms(gameDir / "Rooms", err) || !world.LoadData(gameDir / "Data", err) ||
            !world.LoadScripts(gameDir / "Scripts", err)) {
            reason = "게임 리소스 로드 실패: " + err;
            return false;
        }
        return true;
    };
    // 시작 방 무기 거치대는 묶음이 아니므로 보스 방의 무기 받침대만 찾는다
    auto bossWeapon = [](const game::World& world) -> const game::WeaponPedestal* {
        const game::WeaponPedestal* found = nullptr;
        for (const game::WeaponPedestal& p : world.WeaponPedestals()) {
            if (p.roomIndex == world.Floor().bossRoom) {
                if (found) {
                    return nullptr;
                }
                found = &p;
            }
        }
        return found;
    };
    // 1층 보스 방에 들어가 강제 클리어한다(BossRoom 스크립트의 MarkFloorCleared 와 같은 보상 경로)
    auto clearBoss = [&](game::World& world, uint64_t seed) {
        world.NewRun(seed);
        if (world.Floor().bossRoom < 0 || !world.TeleportToRoom(world.Floor().bossRoom)) {
            reason = "보스 방 이동 실패";
            return false;
        }
        world.ForceClearRoom();
        if (world.SkillPedestals().size() != 1 || !bossWeapon(world) || world.UpgradePedestals().size() != 1) {
            reason = std::format("보스 보상 받침대 수가 다르다: 스킬 {} 무기 {} 체급 {}", world.SkillPedestals().size(),
                                 world.WeaponPedestals().size(), world.UpgradePedestals().size());
            return false;
        }
        const int group = world.SkillPedestals()[0].choiceGroup;
        if (group < 0 || bossWeapon(world)->choiceGroup != group || world.UpgradePedestals()[0].choiceGroup != group) {
            reason = "보스 보상 받침대가 한 묶음이 아니다";
            return false;
        }
        return true;
    };
    auto pressAAt = [](game::World& world, int tx, int ty) {
        while (world.PlayerState().attack.cooldownTicks > 0 || world.HitstopTicks() > 0) {
            world.Step({});
        }
        world.SetPlayerPosition(static_cast<float>(tx) + 0.5f, static_cast<float>(ty) + 0.5f);
        world.Step({0.0f, 0.0f, true});
    };

    // 1. 체급 받침대를 집으면 효과가 붙고 스킬·무기 받침대가 사라진다
    game::World world;
    if (!load(world) || !clearBoss(world, 7)) {
        return false;
    }
    const game::UpgradePedestal up = world.UpgradePedestals()[0];
    const game::UpgradeDef* def = world.Data().FindUpgrade(up.upgradeId);
    if (!def) {
        reason = "체급 받침대의 강화가 upgrades.json 에 없다: " + up.upgradeId;
        return false;
    }
    world.SetPlayerHp(1);
    const game::Player before = world.PlayerState();
    const std::string skillBefore = before.equippedSkillId;
    const std::string weaponBefore = before.equippedWeaponId;
    pressAAt(world, up.tx, up.ty);
    const game::Player& after = world.PlayerState();
    const int expectMaxHp = before.maxHp + def->maxHp;
    if (after.damage != before.damage + def->attackDamage || after.maxHp != expectMaxHp ||
        after.hp != std::min(expectMaxHp, before.hp + def->heal) ||
        after.guard.maxStamina != before.guard.maxStamina + def->guardStamina ||
        std::abs(after.rollCooldownScale - before.rollCooldownScale * def->rollCooldownScale) > 1e-5f) {
        reason = "체급 받침대 효과가 upgrades.json 과 다르다: " + def->id;
        return false;
    }
    if (!world.UpgradePedestals()[0].taken || !world.SkillPedestals()[0].taken || !bossWeapon(world)->taken) {
        reason = "체급을 집은 뒤 묶음의 다른 받침대가 남았다";
        return false;
    }
    if (after.equippedSkillId != skillBefore || after.equippedWeaponId != weaponBefore) {
        reason = "체급을 집었는데 스킬·무기가 바뀌었다";
        return false;
    }

    // 2. 무기 받침대를 집으면 스킬·체급 받침대가 사라지고, 무기 받침대는 내려놓은 무기로 남아 다시 바꿀 수 있다
    game::World weaponWorld;
    if (!load(weaponWorld) || !clearBoss(weaponWorld, 7)) {
        return false;
    }
    const game::WeaponPedestal wp = *bossWeapon(weaponWorld);
    const std::string startWeapon = weaponWorld.PlayerState().equippedWeaponId;
    const int damageBefore = weaponWorld.PlayerState().damage;
    pressAAt(weaponWorld, wp.tx, wp.ty);
    if (weaponWorld.PlayerState().equippedWeaponId != wp.weaponId || bossWeapon(weaponWorld)->taken ||
        bossWeapon(weaponWorld)->weaponId != startWeapon) {
        reason = "보스 무기 받침대 맞교환 실패";
        return false;
    }
    if (!weaponWorld.SkillPedestals()[0].taken || !weaponWorld.UpgradePedestals()[0].taken ||
        weaponWorld.PlayerState().damage != damageBefore) {
        reason = "무기를 집은 뒤 스킬·체급 받침대가 남았다";
        return false;
    }
    pressAAt(weaponWorld, wp.tx, wp.ty);
    if (weaponWorld.PlayerState().equippedWeaponId != startWeapon) {
        reason = "보스 무기 받침대에서 원래 무기로 되돌리지 못했다";
        return false;
    }

    // 3. 체급의 구르기 쿨타임 배율은 유물을 바꿔도 남고, 구르기 쿨타임에 곱해진다
    const game::UpgradeDef* rollDef = nullptr;
    for (const game::UpgradeDef& u : world.Data().upgrades) {
        if (u.rollCooldownScale != 1.0f) {
            rollDef = &u;
            break;
        }
    }
    if (rollDef) {
        auto maxRollCooldown = [](game::World& w) {
            game::Input rollInput{};
            rollInput.moveX = 1.0f;
            rollInput.roll = true;
            w.SetPlayerPosition(10.0f, 5.5f);
            w.Step(rollInput);
            int maxCd = 0;
            for (int t = 0; t < 120; ++t) {
                w.Step({});
                maxCd = std::max(maxCd, w.PlayerState().roll.cooldownTicks);
            }
            return maxCd;
        };
        game::World rollWorld;
        if (!load(rollWorld)) {
            return false;
        }
        rollWorld.NewRun(3);
        rollWorld.ApplyUpgrade(rollDef->id);
        if (!rollWorld.Data().relics.empty()) {
            const std::string relicId = rollWorld.Data().relics.front().id;
            rollWorld.GrantRelic(relicId);
            rollWorld.RemoveRelic(relicId);
        }
        const int expected = static_cast<int>(
            std::lround(static_cast<float>(rollWorld.Combat().rollCooldownTicks) * rollDef->rollCooldownScale));
        const int observed = maxRollCooldown(rollWorld);
        if (observed < expected - 1 || observed > expected) {
            reason = std::format("체급 구르기 쿨타임이 다르다: 기대 {} 실제 {}", expected, observed);
            return false;
        }
    }
    return true;
}


// 파란 하트(방어막)와 강화 구슬: 끌려와 바로 적용되고, 방어막은 체력보다 먼저 깎이고, 구슬은 다른 방 하나를 클리어하면 끝난다.
// 최대치·보너스·배율은 Data/combat.json 의 drops 를 읽어 기대를 계산한다
bool RunGameDropPickupsTest(std::string& reason) {
    const fs::path gameDir(LOOM_TOPVIEW_DIR);
    game::World world;
    std::string err;
    if (!world.LoadRooms(gameDir / "Rooms", err) || !world.LoadData(gameDir / "Data", err) ||
        !world.LoadScripts(gameDir / "Scripts", err)) {
        reason = "게임 리소스 로드 실패: " + err;
        return false;
    }
    const game::CombatConfig& cfg = world.Combat();
    if (cfg.maxShield < 1) {
        reason = "combat.json drops.maxShield 가 1 보다 작아 방어막을 확인할 수 없다";
        return false;
    }
    world.NewRun(11);
    world.Step({});
    auto stepUntil = [&](auto done, int ticks) {
        for (int i = 0; i < ticks && !done(); ++i) {
            world.Step({});
        }
        return done();
    };

    // 1. 파란 하트는 끌려와 방어막이 되고, 가득 차면 남은 파란 하트는 끌려오지 않는다
    const float px = world.PlayerState().x;
    const float py = world.PlayerState().y;
    for (int i = 0; i <= cfg.maxShield; ++i) {
        world.SpawnDrop(game::DropKind::ShieldHeart, px + game::kGoldMagnetRange * 0.5f, py);
    }
    if (!stepUntil([&] { return world.PlayerState().shield == cfg.maxShield; }, game::kTickRate * 2)) {
        reason = std::format("파란 하트를 주워 방어막이 차지 않았다 ({})", world.PlayerState().shield);
        return false;
    }
    // 다 같이 끌려오던 마지막 하나는 방어막이 찬 뒤로 그 자리에 멈춘다
    const game::DropPickup leftover = world.DropPickups().back();
    for (int i = 0; i < 10; ++i) {
        world.Step({});
    }
    const game::DropPickup& after = world.DropPickups().back();
    if (leftover.taken || after.taken || after.x != leftover.x || after.y != leftover.y) {
        reason = "방어막이 가득 찼는데 남은 파란 하트가 끌려오거나 주워졌다";
        return false;
    }

    // 2. 방어막은 체력보다 먼저 깎이고, 빈 칸이 생기면 옆에 멈춰 있던 파란 하트가 다시 주워진다
    const int hpBefore = world.PlayerState().hp;
    game::ProjectileSpawnDesc arrow;
    arrow.x = world.PlayerState().x - 1.0f;
    arrow.y = world.PlayerState().y;
    arrow.dirX = 1.0f;
    arrow.dirY = 0.0f;
    arrow.damage = 1;
    world.SpawnProjectile(arrow);
    if (!stepUntil([&] { return world.DropPickups().back().taken; }, game::kTickRate)) {
        reason = std::format("적 화살을 맞은 뒤 남은 파란 하트가 주워지지 않았다 (방어막 {} 체력 {} -> {})",
                             world.PlayerState().shield, hpBefore, world.PlayerState().hp);
        return false;
    }
    if (world.PlayerState().shield != cfg.maxShield || world.PlayerState().hp != hpBefore) {
        reason = std::format("방어막이 먼저 깎이지 않았다 (방어막 {} 체력 {} -> {})", world.PlayerState().shield, hpBefore,
                             world.PlayerState().hp);
        return false;
    }

    // 3. 강화 구슬은 효과를 켜고, 주운 방 클리어로는 끝나지 않고 다른 방을 클리어하면 끝난다
    std::vector<int> combatRooms;
    for (const game::DungeonRoom& r : world.Floor().rooms) {
        if (r.type == game::RoomType::Combat) {
            combatRooms.push_back(r.index);
        }
    }
    if (combatRooms.size() < 2) {
        reason = "전투 방이 둘 미만이라 강화 구슬 수명을 확인할 수 없다";
        return false;
    }
    world.SetGodMode(true);
    world.TeleportToRoom(combatRooms[0]);
    world.SpawnDrop(game::DropKind::AttackOrb, world.PlayerState().x, world.PlayerState().y);
    if (!stepUntil([&] { return world.PlayerState().orb.active; }, game::kTickRate)) {
        reason = "강화 구슬을 줍지 못했다";
        return false;
    }
    if (world.PlayerAttackPower() != world.PlayerState().damage + cfg.orbAttackBonus) {
        reason = "공격력 구슬이 공격력에 더해지지 않았다";
        return false;
    }
    world.ForceClearRoom();
    if (!world.PlayerState().orb.active) {
        reason = "주운 방을 클리어했는데 강화 구슬이 꺼졌다";
        return false;
    }
    world.TeleportToRoom(combatRooms[1]);
    world.ForceClearRoom();
    if (world.PlayerState().orb.active || world.PlayerAttackPower() != world.PlayerState().damage) {
        reason = "다른 방을 클리어했는데 강화 구슬이 남았다";
        return false;
    }

    // 이동 속도 구슬은 걷는 거리를 배율만큼 늘린다(남은 넉백이 끝난 뒤 열린 바닥에서 출발 틱을 뺀 정속 구간만 잰다)
    auto walk = [&]() {
        world.TeleportToRoom(world.Floor().startRoom);
        for (int i = 0; i < cfg.knockbackTicks + 2; ++i) {
            world.Step({});
        }
        world.SetPlayerPosition(9.0f, 5.5f);
        for (int i = 0; i < 4; ++i) {
            world.Step({1.0f, 0.0f});
        }
        const float x0 = world.PlayerState().x;
        for (int i = 0; i < 6; ++i) {
            world.Step({1.0f, 0.0f});
        }
        return world.PlayerState().x - x0;
    };
    const float baseWalk = walk();
    world.SpawnDrop(game::DropKind::SpeedOrb, world.PlayerState().x, world.PlayerState().y);
    world.Step({});
    if (!world.PlayerState().orb.active || world.PlayerState().orb.kind != game::DropKind::SpeedOrb) {
        reason = "이동 속도 구슬을 줍지 못했다";
        return false;
    }
    const float orbWalk = walk();
    if (baseWalk <= 0.0f || std::abs(orbWalk / baseWalk - cfg.orbSpeedScale) > 0.05f) {
        reason = std::format("이동 속도 구슬 배율이 다르다 (기본 {:.3f} 구슬 {:.3f})", baseWalk, orbWalk);
        return false;
    }

    // 층을 옮기면 새 층의 첫 클리어에서 끝난다
    world.JumpToFloor(2);
    for (const game::DungeonRoom& r : world.Floor().rooms) {
        if (r.type == game::RoomType::Combat) {
            world.TeleportToRoom(r.index);
            break;
        }
    }
    world.ForceClearRoom();
    if (world.PlayerState().orb.active) {
        reason = "층을 옮긴 뒤 첫 클리어에서 강화 구슬이 끝나지 않았다";
        return false;
    }

    // 4. 맞지 않고 클리어한 방은 체력이 가득 차 있으면 하트 대신 파란 하트를 놓는다
    world.NewRun(11);
    int plainRoom = -1;
    for (const game::DungeonRoom& r : world.Floor().rooms) {
        if (r.type == game::RoomType::Combat && !r.rewardCombat) {
            plainRoom = r.index;
            break;
        }
    }
    world.SetGodMode(true);
    world.TeleportToRoom(plainRoom);
    if (!stepUntil([&] { return world.AliveEnemyCount() > 0; }, game::kTickRate)) {
        reason = "전투 방에 적이 나오지 않았다";
        return false;
    }
    world.KillAllEnemies();
    auto shieldHeartIn = [&](int room) {
        for (const game::DropPickup& d : world.DropPickups()) {
            if (d.roomIndex == room && d.kind == game::DropKind::ShieldHeart) {
                return true;
            }
        }
        return false;
    };
    if (!stepUntil([&] { return world.CurrentRoom().cleared; }, game::kTickRate * 2) || !shieldHeartIn(plainRoom)) {
        reason = "체력이 가득 찬 채 노히트로 클리어했는데 파란 하트가 나오지 않았다";
        return false;
    }
    for (const game::HeartPickup& h : world.HeartPickups()) {
        if (h.roomIndex == plainRoom) {
            reason = "체력이 가득 찼는데 빨간 하트가 나왔다";
            return false;
        }
    }

    // 5. 잡몹은 Mob 의 Dead 에서 _orbDropChance 확률로 강화 구슬을 떨어뜨린다(확률 1 로 덮어 확인한다)
    world.NewRun(7);
    world.SetGodMode(true);
    world.SetPlayerPosition(4.0f, 5.0f);
    world.Step({1.0f, 0.0f});
    game::EnemySpawnDesc slime;
    slime.defId = "Slime";
    slime.x = 5.0f;
    slime.y = 5.0f;
    slime.fields.push_back({"_orbDropChance", loom::Value::Float(1.0)});
    const int idx = world.SpawnEnemy(slime);
    for (int hit = 0; hit < 20 && idx >= 0 && !world.EnemyState(static_cast<size_t>(idx)).dead; ++hit) {
        world.SetPlayerPosition(4.1f, world.EnemyState(static_cast<size_t>(idx)).y);
        world.Step({1.0f, 0.0f});
        world.Step({0.0f, 0.0f, true});
        for (int w = 0; w < world.Combat().attackCooldownTicks + 2; ++w) {
            world.Step({});
        }
    }
    bool orbDropped = false;
    for (const game::DropPickup& d : world.DropPickups()) {
        orbDropped = orbDropped || d.kind == game::DropKind::AttackOrb || d.kind == game::DropKind::SpeedOrb;
    }
    if (idx < 0 || !world.EnemyState(static_cast<size_t>(idx)).dead || !orbDropped) {
        reason = "구슬 확률 1 인 슬라임이 죽으면서 강화 구슬을 떨어뜨리지 않았다";
        return false;
    }
    return true;
}

}  // namespace

void RunGameProgressTests(int& passed, int& failed) {
    RunTest("Game/treasure_relics", TestGameTreasureRelics, passed, failed);
    RunTest("Game/boss_crypt_guardian", TestGameBossCryptGuardian, passed, failed);
    RunTest("Game/boss_reward_choice", RunGameBossRewardChoiceTest, passed, failed);
    RunTest("Game/drop_pickups", RunGameDropPickupsTest, passed, failed);
    RunTest("Game/audio_events", TestGameAudioEvents, passed, failed);
    RunTest("Game/combat_rewards_and_relics", TestGameCombatRewardsAndRelics, passed, failed);
    RunTest("Game/data_driven", TestGameDataDriven, passed, failed);
    RunTest("Game/game_mode_script", TestGameModeScript, passed, failed);
    RunTest("Game/combat_config_and_skill", TestGameCombatConfigAndSkill, passed, failed);
    RunTest("Game/new_relics_and_skill", RunGameNewRelicsAndSkillTest, passed, failed);
    RunTest("Game/input_buffer_and_aim", RunGameInputBufferAndAimTest, passed, failed);
    RunTest("Game/weapon_scripts", RunGameWeaponScriptsTest, passed, failed);
    RunTest("Game/debug_api", RunGameDebugApiTest, passed, failed);
    RunTest("Game/player_script", RunGamePlayerScriptTest, passed, failed);
    RunTest("Game/data_parsing", RunGameDataParsingTest, passed, failed);
    RunTest("Game/host_manifest_scripts", TestGameHostManifestScripts, passed, failed);
}
