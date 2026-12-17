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
#include <regex>
#include <sstream>
#include <string>
#include <vector>

#include "Loom/Embed/FixedLoop.h"
#include "Framework/Input.h"
#include "Game/TopView/Controls.h"
#include "InputTestSupport.h"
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
                    const bool attackFromRight = e.x < 35.2f;
                    const float px = attackFromRight ? e.x + 14.4f : e.x - 14.4f;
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
        world.SetPlayerPosition(game::TileOrigin(world.CurrentRoom().width) * 0.5f,
                               game::TileOrigin(world.CurrentRoom().height) * 0.5f);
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
    world.SetPlayerPosition(game::TileCenter(p0->tx), game::TileOrigin(p0->ty + 1));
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
    world.SetPlayerPosition(game::TileOrigin(world.CurrentRoom().width) * 0.5f,
                           game::TileOrigin(world.CurrentRoom().height) * 0.5f);
    for (int i = 0; i < 180 && !world.Transition().active; ++i) {
        world.Step({static_cast<float>(edx), static_cast<float>(edy)});
    }
    while (world.Transition().active) world.Step({});

    auto [bdx, bdy] = game::DirectionDelta(game::Opposite(static_cast<game::Direction>(exitDir)));
    world.SetPlayerPosition(game::TileOrigin(world.CurrentRoom().width) * 0.5f,
                           game::TileOrigin(world.CurrentRoom().height) * 0.5f);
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
    world.SetPlayerPosition(160.0f, 88.0f);
    world.Step({1.0f, 0.0f});  // East
    world.SetPlayerPosition(160.0f, 88.0f);
    world.SetPlayerHp(world.PlayerState().maxHp - 2);
    const int hpBeforeParry = world.PlayerState().hp;
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 169.6f, 88.0f, -1.0f, 0.0f,
                           96.0f, 2.56f, 1, 320.0f, 120, -1, 0});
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
    const int spawnWait = static_cast<int>(std::lround(0.3 * framework::kTickRate)) + 2;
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
    world.SetPlayerPosition(bx, by + 40.0f);
    world.Step({0.0f, -1.0f});  // North (보스 방향)
    world.SetPlayerPosition(bx, by + 40.0f);
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, bx, by + 30.4f, 0.0f, 1.0f,
                           96.0f, 2.56f, 1, 320.0f, 120, -1, 0});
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
        const bool attackFromRight = boss.x < 35.2f;
        const float px = attackFromRight ? boss.x + 16.0f : boss.x - 16.0f;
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
    world.SetPlayerPosition(64.0f, 88.0f);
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
        const bool attackFromRight = boss.x < 35.2f;
        const float px = attackFromRight ? boss.x + 16.0f : boss.x - 16.0f;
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
            FireProjectile(vec2(1.0, 0.0), 96.0, 1);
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
    world.SetPlayerPosition(128.0f, 88.0f);
    world.Step({1.0f, 0.0f});  // East 바라보기
    world.SetPlayerPosition(128.0f, 88.0f);
    world.SpawnEnemy({"Enemy", 144.0f, 88.0f, 2, {}});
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

    world.SetPlayerPosition(world.EnemyState(0).x - 14.4f, world.EnemyState(0).y);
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
    world.SetPlayerPosition(160.0f, 88.0f);
    world.Step({1.0f, 0.0f});  // East
    world.SetPlayerPosition(160.0f, 88.0f);
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 169.6f, 88.0f, -1.0f, 0.0f,
                           96.0f, 2.56f, 1, 320.0f, 120, -1, 0});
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
    world.SetPlayerPosition(160.0f, 88.0f);
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 169.6f, 88.0f, -1.0f, 0.0f,
                           96.0f, 2.56f, 1, 320.0f, 120, -1, 0});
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
    world.SetPlayerPosition(160.0f, 88.0f);
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 168.0f, 88.0f, -1.0f, 0.0f,
                           96.0f, 2.56f, 1, 320.0f, 120, -1, 0});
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
    world.SetPlayerPosition(160.0f, 88.0f);
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(160.0f, 88.0f);
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 169.6f, 88.0f, -1.0f, 0.0f,
                           192.0f, 2.56f, 1, 320.0f, 120, -1, 0});
    world.Step({0.0f, 0.0f, false, true, true});
    if (world.Projectiles().size() != 3) {
        world.Step({0.0f, 0.0f, false, true});
    }
    if (world.Projectiles().size() != 3) {
        reason = "PrismShield 투사체 3갈래 분열이 발동하지 않았다";
        return false;
    }

    // 4. ShockBuckler: 패링 성공 시 주변 충격파(피해 1 + 넉백)
    world.Reset();
    world.GrantRelic("ShockBuckler");
    world.SetPlayerPosition(160.0f, 88.0f);
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(160.0f, 88.0f);
    int nearbySlime = world.SpawnEnemy({"Slime", 160.0f, 112.0f, 3, {}});
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 169.6f, 88.0f, -1.0f, 0.0f,
                           192.0f, 2.56f, 1, 320.0f, 120, -1, 0});
    world.Step({0.0f, 0.0f, false, true, true});
    if (world.EnemyState(static_cast<size_t>(nearbySlime)).hp != 2) {
        reason = "ShockBuckler 패링 충격파 피해가 적용되지 않았다";
        return false;
    }

    // 5. ShadowCloak: 구르기 무적 회피 시 패링 카운터 버프 획득
    world.Reset();
    world.GrantRelic("ShadowCloak");
    world.SetPlayerPosition(160.0f, 88.0f);
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(160.0f, 88.0f);
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 169.6f, 88.0f, -1.0f, 0.0f,
                           192.0f, 2.56f, 1, 320.0f, 120, -1, 0});
    world.Step({0.0f, 0.0f, false, false, false, true});
    if (world.PlayerState().parryCounterTicks != world.Combat().parryCounterTicks) {
        reason = "ShadowCloak 구르기 저스트 회피 시 카운터 버프가 부여되지 않았다";
        return false;
    }

    // 6. CrushingGauntlet: 벽꿍 추가 피해 2
    world.Reset();
    world.GrantRelic("CrushingGauntlet");
    world.Step({});
    world.SetPlayerPosition(280.0f, 88.0f);
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(280.0f, 88.0f);
    int slamIdx = world.SpawnEnemy({"Slime", 294.4f, 88.0f, 5, {}});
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

// 모드 데이터: 모드 폴더의 같은 이름 JSON 은 기본 데이터 파일을 바꾸고, 처음 읽기에서 모드의 데이터나 스크립트 한쪽이라도 실패하면
// 데이터·스크립트 모두 모드를 빼고 읽는다. 돌던 상태가 있으면 깨진 모드 데이터로 다시 읽기는 실패하고 상태를 둔다.
// 기본 데이터와 대소문자만 다른 이름도 데이터 오류처럼 모드 폴더를 붙인 사유로 실패한다
static bool TestGameDataMods(std::string& reason) {
    namespace fs = std::filesystem;
    const fs::path topview(LOOM_TOPVIEW_DIR);
    const fs::path root = fs::temp_directory_path() / "loom_topview_data_mods_test";
    std::error_code ec;
    fs::remove_all(root, ec);
    const fs::path goodData = root / "Good" / "Data";
    const fs::path goodScripts = root / "Good" / "Scripts";
    const fs::path badScripts = root / "BadScript" / "Scripts";
    const fs::path badData = root / "BadData" / "Data";
    const fs::path casedData = root / "Cased" / "Data";
    for (const fs::path& d : {goodData, goodScripts, badScripts, badData, casedData}) {
        fs::create_directories(d, ec);
    }
    auto writeFile = [](const fs::path& path, std::string_view text) {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
    };
    auto fail = [&](std::string why) {
        reason = std::move(why);
        fs::remove_all(root, ec);
        return false;
    };
    // 기본 enemies.json 의 배열 맨 앞에 적 정의 하나를 더한 사본. 나머지 정의는 원본 그대로다
    std::string enemies;
    {
        std::ifstream in(topview / "Data" / "enemies.json", std::ios::binary);
        std::ostringstream ss;
        ss << in.rdbuf();
        enemies = ss.str();
    }
    const size_t open = enemies.find('[');
    if (open == std::string::npos) {
        return fail("enemies.json 이 배열이 아니다");
    }
    enemies.insert(open + 1, R"({"id":"ModGolem","script":"Enemy","hp":9,"radius":8.32,"isBoss":false,"spriteRow":2,"spriteStyle":"generic"},)");
    writeFile(goodData / "enemies.json", enemies);
    writeFile(goodScripts / "ModProbe.loom", "script ModProbe {\n    initial state Idle {\n    }\n}\n");
    writeFile(badScripts / "Bad.loom", "script Bad {\n");
    writeFile(badData / "relics.json", "{");
    writeFile(casedData / "Enemies.json", enemies);  // 기본 enemies.json 과 대소문자만 다르다

    auto load = [&](game::World& world, std::vector<fs::path> dataMods, std::vector<fs::path> scriptMods, std::string& err) {
        world.SetDataMods(std::move(dataMods));
        world.SetScriptMods(std::move(scriptMods));
        return world.LoadRooms(topview / "Rooms", err) && world.LoadDataAndScripts(topview / "Data", topview / "Scripts", err);
    };
    auto hasProbe = [](const game::World& world) { return world.ScriptModule() && world.ScriptModule()->FindScript("ModProbe") >= 0; };
    std::string err;
    game::World modded;
    if (!load(modded, {goodData}, {goodScripts}, err) || !err.empty() || !modded.FindEnemyDef("ModGolem") ||
        !modded.FindEnemyDef("Slime") || !hasProbe(modded)) {
        return fail("모드 데이터는 기본 enemies.json 을 바꾸고 모드 스크립트는 더해져야 한다: " + err);
    }
    modded.SetDataMods({goodData, badData});
    if (modded.ReloadDataAndScripts(topview / "Data", topview / "Scripts", err) ||
        err.find("BadData/Data") == std::string::npos || !modded.FindEnemyDef("ModGolem")) {
        return fail("깨진 모드 데이터로 다시 읽기는 실패하고 오류에 모드 폴더가 보이며 돌던 데이터를 둬야 한다: " + err);
    }
    const std::string caseMessage = "Cased/Data: 앞선 층의 파일과 대소문자만 다르다: Enemies.json (앞선 층: enemies.json)";
    modded.SetDataMods({goodData, casedData});
    if (modded.ReloadDataAndScripts(topview / "Data", topview / "Scripts", err) || err.find(caseMessage) == std::string::npos ||
        !modded.FindEnemyDef("ModGolem")) {
        return fail("대소문자만 다른 모드 데이터로 다시 읽기는 모드 폴더와 함께 실패하고 돌던 데이터를 둬야 한다: " + err);
    }

    err.clear();
    game::World cased;
    if (!load(cased, {casedData}, {}, err) || err.find("모드를 빼고") == std::string::npos ||
        err.find(caseMessage) == std::string::npos || cased.FindEnemyDef("ModGolem")) {
        return fail("대소문자만 다른 모드 데이터는 오류로 모드를 빼고 읽어야 한다: " + err);
    }

    err.clear();
    game::World scriptBroken;
    if (!load(scriptBroken, {goodData}, {goodScripts, badScripts}, err) || err.find("모드를 빼고") == std::string::npos ||
        err.find("BadScript/Scripts/Bad.loom") == std::string::npos || scriptBroken.FindEnemyDef("ModGolem") ||
        hasProbe(scriptBroken) || !scriptBroken.FindEnemyDef("Slime")) {
        return fail("모드 스크립트가 깨지면 모드 데이터까지 빼고 읽어야 한다: " + err);
    }

    err.clear();
    game::World dataBroken;
    if (!load(dataBroken, {goodData, badData}, {goodScripts}, err) || err.find("모드를 빼고") == std::string::npos ||
        err.find("BadData/Data") == std::string::npos || hasProbe(dataBroken) || dataBroken.FindEnemyDef("ModGolem")) {
        return fail("모드 데이터가 깨지면 모드 스크립트까지 빼고 읽어야 한다: " + err);
    }
    fs::remove_all(root, ec);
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
    // 기대값은 데이터 원본(enemies.json 의 Slime 줄)에서 읽는다
    std::optional<int> fileHp;
    std::optional<float> fileRadius;
    {
        std::ifstream in(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Data" / "enemies.json");
        const std::regex slimeLine(R"re("id"\s*:\s*"Slime")re");
        const std::regex hpField(R"re("hp"\s*:\s*(-?\d+))re");
        const std::regex radiusField(R"re("radius"\s*:\s*(-?[0-9.]+))re");
        std::string line;
        std::smatch m;
        while (std::getline(in, line)) {
            if (!std::regex_search(line, slimeLine)) {
                continue;
            }
            if (std::regex_search(line, m, hpField)) {
                fileHp = std::stoi(m[1].str());
            }
            if (std::regex_search(line, m, radiusField)) {
                fileRadius = std::stof(m[1].str());
            }
            break;
        }
    }
    const game::EnemyDef* slime = world.FindEnemyDef("Slime");
    if (!fileHp || !fileRadius || !slime || slime->hp != *fileHp || slime->radius != *fileRadius) {
        reason = "Slime 데이터가 enemies.json 과 다르다";
        return false;
    }

    // 잘못된 JSON 사본은 거부되고 기존 데이터가 유지되어야 한다
    std::array<game::GameDataUnit, 1> badUnits = {{
        {"enemies.json", R"([{"id":"Bad","script":"Enemy","hp":-5,"radius":4.8,"spriteStyle":"generic"}])"},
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
        {"enemies.json", R"([{"id":"TestGolem","script":"Enemy","hp":9,"radius":8.32,"isBoss":false,"spriteRow":2,"spriteStyle":"generic"}])"},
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
                    SpawnEnemy("TestGolem", vec2(128.0, 80.0));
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
    if (e.defId != "TestGolem" || e.hp != 9 || std::abs(e.radius - 8.32f) > 0.016f) {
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
                    SetPlayerStats(7, 7, 2, 96.0);
                    GrantRelicById("KeenEdge");
                }
                on RoomEntered {
                    _roomsEntered = _roomsEntered + 1;
                    if (RoomKindCurrent() == RoomKind.Start) {
                        SpawnEnemy("Slime", vec2(160.0, 64.0));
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
    world.SetPlayerPosition(160.0f, 51.2f);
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
    world.SetPlayerPosition(160.0f, 88.0f);
    int slimeIdx = world.SpawnEnemy({"Slime", 179.2f, 88.0f, 3, {}});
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
    world.SetPlayerPosition(160.0f, 80.0f);
    int frontIdx = world.SpawnEnemy({"Enemy", 179.2f, 91.2f, 3});  // 전방 측면 모서리
    int backIdx = world.SpawnEnemy({"Enemy", 136.0f, 80.0f, 3});    // 후방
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
    if (world.PlayerState().x <= startX + 1.6f) {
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
    // 타마다 칼끝 자리(기본 사거리)에 새 허수아비를 둔다. 앞 타의 허수아비는 넉백으로 밀려난다
    const float tipX = 160.0f + world.PlayerState().attackRange;
    for (int hit = 1; hit <= 3; ++hit) {
        world.SetPlayerPosition(160.0f, 80.0f);
        const int dummyIdx = world.SpawnEnemy({"Enemy", tipX, 80.0f, 10});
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

    // 2. EquipWeapon("Spear") 긴 사거리 명중 확인
    if (!world.EquipWeapon("Spear")) {
        reason = "EquipWeapon(Spear) 실패";
        return false;
    }
    world.SetPlayerPosition(160.0f, 80.0f);
    int farIdx = world.SpawnEnemy({"Enemy", 193.6f, 80.0f, 5});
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
    world.SetPlayerPosition(160.0f, 80.0f);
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
    world.SetPlayerPosition(game::TileCenter(wp.tx), game::TileCenter(wp.ty));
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
    // 구르기·런지로 밀려난 자리가 시작 방 제단 앞이면 A 가 제단으로 가므로 방 가운데로 옮겨 쏜다
    world.SetPlayerPosition(game::TileOrigin(world.CurrentRoom().width) * 0.5f,
                            game::TileOrigin(world.CurrentRoom().height) * 0.5f - 16.0f);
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
        "{\"player\":{\"speed\":40e0,\"radius\":56E-1,\"defaultWeapon\":\"" + otherWeapon + "\"}}";
    std::array<game::GameDataUnit, 1> good = {{{"combat.json", combat}}};
    if (!world.LoadDataUnits(good, err)) {
        reason = "지수 표기 combat.json 로드 실패: " + err;
        return false;
    }
    if (std::abs(world.Combat().playerSpeed - 40.0f) > 1.6e-5f || std::abs(world.Combat().playerRadius - 5.6f) > 1.6e-5f) {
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
        {"combat.json", "{\"player\":{\"maxHp\":99999999999}}", "combat.json: player: maxHp 가 int 범위를 넘는다"},
        {"combat.json", "{\"player\":{\"maxHp\":3.5}}", "combat.json: player: maxHp 가 정수가 아니다"},
        {"combat.json", "{\"player\":{\"speed\":1e}}", "combat.json: 1:22: 지수 뒤에 숫자가 필요하다"},
        {"combat.json", "{\"player\":[]}", "combat.json: player 가 객체가 아니다"},
        {"encounters.json", "[{\"tier\":\"a\",\"slots\":1,\"variants\":[[\"x\",3]]}]", "encounters.json: [0].variants[0][1]: 문자열이 아니다"},
        {"enemies.json", "[{\"id\":\"a\",\"script\":\"b\",\"fields\":{\"_x\":\"s\"}}]", "enemies.json: [0].fields._x: 불리언이나 숫자가 아니다"},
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
        world.SetPlayerPosition(game::TileCenter(tx), game::TileCenter(ty));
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
            w.SetPlayerPosition(160.0f, 88.0f);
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
    if (!stepUntil([&] { return world.PlayerState().shield == cfg.maxShield; }, framework::kTickRate * 2)) {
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
    arrow.x = world.PlayerState().x - 16.0f;
    arrow.y = world.PlayerState().y;
    arrow.dirX = 1.0f;
    arrow.dirY = 0.0f;
    arrow.damage = 1;
    world.SpawnProjectile(arrow);
    if (!stepUntil([&] { return world.DropPickups().back().taken; }, framework::kTickRate)) {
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
    if (!stepUntil([&] { return world.PlayerState().orb.active; }, framework::kTickRate)) {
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
        world.SetPlayerPosition(144.0f, 88.0f);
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
    if (!stepUntil([&] { return world.AliveEnemyCount() > 0; }, framework::kTickRate)) {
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
    if (!stepUntil([&] { return world.CurrentRoom().cleared; }, framework::kTickRate * 2) || !shieldHeartIn(plainRoom)) {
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
    world.SetPlayerPosition(64.0f, 80.0f);
    world.Step({1.0f, 0.0f});
    game::EnemySpawnDesc slime;
    slime.defId = "Slime";
    slime.x = 80.0f;
    slime.y = 80.0f;
    slime.fields.push_back({"_orbDropChance", loom::Value::Float(1.0)});
    const int idx = world.SpawnEnemy(slime);
    for (int hit = 0; hit < 20 && idx >= 0 && !world.EnemyState(static_cast<size_t>(idx)).dead; ++hit) {
        world.SetPlayerPosition(65.6f, world.EnemyState(static_cast<size_t>(idx)).y);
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

// 메타 성장. unlocks.json 에 오른 유물·무기·스킬은 해금 전에는 어느 보상 풀에도 나오지 않고, 1층 시작 방 제단에서 대화로 확인받아
// 영혼 조각으로 해금하면 그 해금 목록으로 새로 시작한 런과 같은 풀이 된다. 제단은 시작 방을 떠나면 사라지고, 런이 사망·클리어로
// 끝나면 클리어한 전투 방과 보스 수만큼 조각을 받는다. 값과 순서는 Data/unlocks.json 을 읽어 계산한다
bool RunGameMetaUnlocksTest(std::string& reason) {
    const fs::path gameDir(LOOM_TOPVIEW_DIR);
    auto load = [&](game::World& w) {
        std::string err;
        if (!w.LoadRooms(gameDir / "Rooms", err) || !w.LoadData(gameDir / "Data", err) ||
            !w.LoadScripts(gameDir / "Scripts", err)) {
            reason = "게임 리소스 로드 실패: " + err;
            return false;
        }
        return true;
    };
    game::World world;
    if (!load(world)) {
        return false;
    }
    const game::MetaConfig& meta = world.Data().meta;
    if (meta.unlocks.size() < 3) {
        reason = "unlocks.json 의 해금이 셋 미만이라 제단 순서를 확인할 수 없다";
        return false;
    }
    const game::Input pressA{0.0f, 0.0f, true};
    auto stepUntil = [](game::World& w, auto done, int ticks) {
        for (int i = 0; i < ticks && !done(); ++i) {
            w.Step({});
        }
        return done();
    };

    // 1. 해금하지 않은 것은 보물·보상 방 유물, 상점 유물, 시작 방 무기 거치대, 보스 보상 어디에도 나오지 않는다
    auto findLocked = [&](const game::World& w) -> std::string {
        for (const game::RelicPedestal& p : w.Pedestals()) {
            if (!p.relicId.empty() && !w.IsUnlocked(p.relicId)) return "유물 받침대 " + p.relicId;
        }
        for (const game::ShopShelf& s : w.ShopShelves()) {
            if (!s.relicId.empty() && !w.IsUnlocked(s.relicId)) return "상점 유물 " + s.relicId;
        }
        for (const game::WeaponPedestal& p : w.WeaponPedestals()) {
            if (!p.weaponId.empty() && !w.IsUnlocked(p.weaponId)) return "무기 받침대 " + p.weaponId;
        }
        for (const game::SkillPedestal& p : w.SkillPedestals()) {
            if (!p.skillId.empty() && !w.IsUnlocked(p.skillId)) return "스킬 받침대 " + p.skillId;
        }
        return {};
    };
    world.SetGodMode(true);
    for (uint64_t seed = 1; seed <= 12; ++seed) {
        world.SetMetaProgress({});
        world.NewRun(seed);
        world.SetGodMode(true);
        for (int floorNo = 1; floorNo <= game::kMaxFloors; ++floorNo) {
            if (floorNo > 1 && !world.JumpToFloor(floorNo)) {
                reason = std::format("{}층으로 넘어가지 못했다", floorNo);
                return false;
            }
            // 보상 전투 방은 스크립트가 전멸을 보고 유물 고르기를 내놓을 때까지 돌린다
            if (const int rewardRoom = world.Floor().rewardCombatRoom; rewardRoom >= 0) {
                world.TeleportToRoom(rewardRoom);
                stepUntil(world, [&] { return world.AliveEnemyCount() > 0; }, framework::kTickRate * 2);
                world.KillAllEnemies();
                stepUntil(world, [&] { return world.CurrentRoom().cleared; }, framework::kTickRate * 4);
            }
            world.TeleportToRoom(world.Floor().bossRoom);
            world.ForceClearRoom();
            if (const std::string found = findLocked(world); !found.empty()) {
                reason = std::format("시드 {} {}층: 해금하지 않은 {} 가 보상 풀에 나왔다", seed, floorNo, found);
                return false;
            }
        }
    }

    // 2. 제단은 1층 시작 방에 unlocks 순서대로 아직 해금하지 않은 것부터 놓이고, 조각이 모자라면 확인해도 아무것도 바뀌지 않는다
    auto waitDialogue = [&](game::World& w) {
        return stepUntil(w, [&] { return w.Dialogue().active; }, 6);
    };
    auto advanceLine = [&](game::World& w) {
        if (!w.Dialogue().active || w.Dialogue().choosing) {
            return;
        }
        if (w.Dialogue().revealed < w.Dialogue().textLength) {
            w.Step(pressA);
        }
        w.Step(pressA);
    };
    // 제단 앞에서 A 로 대화를 열고, 묻는 대사를 넘겨 첫 선택지(Unlock)를 고른 뒤 남은 대사를 넘겨 대화창을 닫는다
    auto unlockViaAltar = [&](game::World& w, size_t altarIndex) {
        const game::UnlockAltar altar = w.UnlockAltars()[altarIndex];
        const game::UnlockDef* def = w.Data().FindUnlock(altar.unlockId);
        w.SetPlayerPosition(game::TileCenter(altar.tx), game::TileOrigin(altar.ty) - 9.6f);
        w.Step({});
        w.Step(pressA);
        if (!waitDialogue(w) || w.Dialogue().speaker != "Altar" || !def ||
            w.Dialogue().text.find(std::string(w.Data().UnlockName(*def))) == std::string::npos) {
            reason = "제단 앞 A 로 해금 이름이 든 제단 대사가 뜨지 않았다: " + w.Dialogue().text;
            return false;
        }
        advanceLine(w);
        if (!w.Dialogue().choosing || w.Dialogue().prompt.cursor != 0) {
            reason = "제단 대사 뒤에 Unlock 선택지가 뜨지 않았다";
            return false;
        }
        w.Step(pressA);
        for (int i = 0; i < 6 && w.Dialogue().active; ++i) {
            advanceLine(w);
        }
        w.Step({});
        if (w.Dialogue().active) {
            reason = "제단 대화가 끝나지 않았다";
            return false;
        }
        return true;
    };
    world.SetMetaProgress({});
    world.NewRun(5);
    if (world.UnlockAltars().size() < 2 || world.UnlockAltars()[0].unlockId != meta.unlocks[0].id ||
        world.UnlockAltars()[1].unlockId != meta.unlocks[1].id || world.UnlockAltars()[0].roomIndex != world.Floor().startRoom) {
        reason = "시작 방 제단이 unlocks.json 순서의 앞 두 해금이 아니다";
        return false;
    }
    world.ConsumeMetaChanged();
    if (!unlockViaAltar(world, 0)) {
        return false;
    }
    if (world.Meta().shards != 0 || !world.Meta().unlocked.empty() || world.ConsumeMetaChanged()) {
        reason = "조각이 없는데 제단에서 해금되었거나 메타 진행이 바뀌었다";
        return false;
    }

    // 3. 조각이 있으면 확인한 해금이 조각을 빼고 목록에 들고, 1층 풀·거치대·제단은 그 해금 목록으로 새로 시작한 런과 같다
    int totalCost = 0;
    for (const game::UnlockDef& def : meta.unlocks) {
        totalCost += def.cost;
    }
    game::MetaProgress rich;
    rich.shards = totalCost + 3;
    world.SetMetaProgress(rich);
    world.NewRun(5);
    world.ConsumeMetaChanged();
    if (!unlockViaAltar(world, 0) || !unlockViaAltar(world, 0)) {
        return false;
    }
    const std::vector<std::string> expectedUnlocked = {meta.unlocks[0].id, meta.unlocks[1].id};
    if (world.Meta().unlocked != expectedUnlocked || world.Meta().shards != rich.shards - meta.unlocks[0].cost - meta.unlocks[1].cost ||
        !world.ConsumeMetaChanged()) {
        reason = std::format("제단 해금 두 번의 결과가 다르다 (조각 {}, 해금 {}개)", world.Meta().shards, world.Meta().unlocked.size());
        return false;
    }
    if (world.UnlockAltars().empty() || world.UnlockAltars()[0].unlockId != meta.unlocks[2].id) {
        reason = "해금 뒤 제단이 다음 해금으로 넘어가지 않았다";
        return false;
    }
    for (const std::string& id : expectedUnlocked) {
        const game::UnlockDef* def = world.Data().FindUnlock(id);
        const bool onRack = std::any_of(world.WeaponPedestals().begin(), world.WeaponPedestals().end(),
                                        [&](const game::WeaponPedestal& p) { return p.weaponId == id; });
        if (def && def->kind == game::UnlockKind::Weapon && !onRack) {
            reason = "해금한 무기 " + id + " 가 시작 방 거치대에 오르지 않았다";
            return false;
        }
    }
    game::World fresh;
    if (!load(fresh)) {
        return false;
    }
    fresh.SetMetaProgress(world.Meta());
    fresh.NewRun(5);
    auto samePools = [](const game::World& a, const game::World& b) {
        if (a.Pedestals().size() != b.Pedestals().size() || a.ShopShelves().size() != b.ShopShelves().size() ||
            a.WeaponPedestals().size() != b.WeaponPedestals().size() || a.UnlockAltars().size() != b.UnlockAltars().size()) {
            return false;
        }
        for (size_t i = 0; i < a.Pedestals().size(); ++i) {
            const game::RelicPedestal& p = a.Pedestals()[i];
            const game::RelicPedestal& q = b.Pedestals()[i];
            if (p.roomIndex != q.roomIndex || p.tx != q.tx || p.ty != q.ty || p.relicId != q.relicId) return false;
        }
        for (size_t i = 0; i < a.ShopShelves().size(); ++i) {
            const game::ShopShelf& p = a.ShopShelves()[i];
            const game::ShopShelf& q = b.ShopShelves()[i];
            if (p.slot != q.slot || p.itemId != q.itemId || p.relicId != q.relicId || p.price != q.price) return false;
        }
        for (size_t i = 0; i < a.WeaponPedestals().size(); ++i) {
            const game::WeaponPedestal& p = a.WeaponPedestals()[i];
            const game::WeaponPedestal& q = b.WeaponPedestals()[i];
            if (p.tx != q.tx || p.ty != q.ty || p.weaponId != q.weaponId) return false;
        }
        for (size_t i = 0; i < a.UnlockAltars().size(); ++i) {
            if (a.UnlockAltars()[i].unlockId != b.UnlockAltars()[i].unlockId) return false;
        }
        return true;
    };
    if (!samePools(world, fresh)) {
        reason = "제단에서 해금한 런의 1층 풀이 같은 해금 목록으로 새로 시작한 런과 다르다";
        return false;
    }

    // 4. 해금하면 기본으로 잠긴 유물이 보상 풀에 들어온다
    game::MetaProgress all;
    for (const game::UnlockDef& def : meta.unlocks) {
        all.unlocked.push_back(def.id);
    }
    bool unlockedRelicSeen = false;
    for (uint64_t seed = 1; seed <= 20 && !unlockedRelicSeen; ++seed) {
        fresh.SetMetaProgress(all);
        fresh.NewRun(seed);
        for (const game::RelicPedestal& p : fresh.Pedestals()) {
            const game::UnlockDef* def = fresh.Data().FindUnlock(p.relicId);
            unlockedRelicSeen = unlockedRelicSeen || (def && def->kind == game::UnlockKind::Relic);
        }
    }
    if (!unlockedRelicSeen) {
        reason = "모두 해금해도 기본으로 잠긴 유물이 시드 20 개의 보물 받침대에 한 번도 나오지 않았다";
        return false;
    }

    // 5. 시작 방을 떠나면 제단은 사라지고 돌아와도 다시 생기지 않는다
    world.NewRun(6);
    int otherRoom = -1;
    for (const game::DungeonRoom& r : world.Floor().rooms) {
        if (r.index != world.Floor().startRoom && otherRoom < 0) {
            otherRoom = r.index;
        }
    }
    world.TeleportToRoom(otherRoom);
    const bool goneAway = world.UnlockAltars().empty();
    world.TeleportToRoom(world.Floor().startRoom);
    if (!goneAway || !world.UnlockAltars().empty()) {
        reason = "시작 방을 떠난 뒤에도 제단이 남았거나 돌아오니 다시 생겼다";
        return false;
    }

    // 6. 런이 사망으로 끝나면 클리어한 전투 방 x shardsPerRoom + 보스 x shardsPerBoss 를 받고, 클리어로 끝나도 받는다
    game::MetaProgress start;
    start.shards = 2;
    world.SetMetaProgress(start);
    world.NewRun(8);
    world.SetGodMode(true);
    int combatRooms = 0;
    const std::vector<game::DungeonRoom> rooms = world.Floor().rooms;
    for (const game::DungeonRoom& r : rooms) {
        if (r.type == game::RoomType::Combat) {
            world.TeleportToRoom(r.index);
            world.ForceClearRoom();
            combatRooms++;
        }
    }
    world.TeleportToRoom(world.Floor().bossRoom);
    world.ForceClearRoom();
    const int earned = combatRooms * meta.shardsPerRoom + meta.shardsPerBoss;
    world.ConsumeMetaChanged();
    if (world.RunShards() != earned || world.Meta().shards != start.shards) {
        reason = std::format("런 도중 조각 계산이 다르다 (기대 {} 실제 {}) 또는 끝나기 전에 더해졌다", earned, world.RunShards());
        return false;
    }
    world.SetGodMode(false);
    world.SetPlayerHp(0);
    world.Step({});
    if (world.State() != game::RunState::Dead || world.Meta().shards != start.shards + earned || !world.ConsumeMetaChanged()) {
        reason = std::format("사망한 런의 조각이 더해지지 않았다 (조각 {} 기대 {})", world.Meta().shards, start.shards + earned);
        return false;
    }
    const int afterDeath = world.Meta().shards;
    world.NewRun(9);
    if (world.Meta().shards != afterDeath || world.RunShards() != 0) {
        reason = "새 런에서 조각이 남지 않았거나 런 조각이 0 으로 돌아가지 않았다";
        return false;
    }
    world.SetGodMode(true);
    world.JumpToFloor(game::kMaxFloors);
    world.TeleportToRoom(world.Floor().bossRoom);
    world.ForceClearRoom();
    if (world.State() != game::RunState::Victory || world.Meta().shards != afterDeath + meta.shardsPerBoss) {
        reason = "마지막 보스를 잡아 끝난 런의 조각이 더해지지 않았다";
        return false;
    }

    // 7. 저장 파일은 그대로 되읽히고, 잘못된 줄은 건너뛴다
    game::MetaProgress saved;
    saved.shards = 17;
    saved.unlocked = {meta.unlocks[1].id, meta.unlocks[0].id};
    const game::MetaProgress reread = game::ParseMetaProgress(game::SerializeMetaProgress(saved));
    if (reread.shards != saved.shards || reread.unlocked != saved.unlocked) {
        reason = "메타 진행 저장 내용이 그대로 되읽히지 않았다";
        return false;
    }
    const game::MetaProgress messy =
        game::ParseMetaProgress("version=1\r\nshards=abc\nshards=-5\nunlock=\nunlock=X\nunlock=X\nfoo=bar\nnoequals\n");
    if (messy.shards != 0 || messy.unlocked != std::vector<std::string>{"X"}) {
        reason = "메타 진행 저장 파일의 잘못된 줄을 건너뛰지 않았다";
        return false;
    }

    // 8. 첫 해금은 1층을 다 돈 런 한 번으로 사고, 전부는 세 층을 다 돈 런 한 번으로 살 수 없다(시드 평균의 전투 방 수로 계산)
    constexpr int kSeeds = 12;
    int floor1Rooms = 0;
    int runRooms = 0;
    for (uint64_t seed = 1; seed <= kSeeds; ++seed) {
        world.NewRun(seed);
        for (int floorNo = 1; floorNo <= game::kMaxFloors; ++floorNo) {
            if (floorNo > 1) {
                world.JumpToFloor(floorNo);
            }
            for (const game::DungeonRoom& r : world.Floor().rooms) {
                const int combat = r.type == game::RoomType::Combat ? 1 : 0;
                runRooms += combat;
                floor1Rooms += floorNo == 1 ? combat : 0;
            }
        }
    }
    const double floor1Shards = static_cast<double>(floor1Rooms) / kSeeds * meta.shardsPerRoom + meta.shardsPerBoss;
    const double runShards = static_cast<double>(runRooms) / kSeeds * meta.shardsPerRoom + game::kMaxFloors * meta.shardsPerBoss;
    if (floor1Shards < meta.unlocks[0].cost || runShards >= totalCost) {
        reason = std::format("해금 값이 맞지 않다: 1층 클리어 {:.1f} / 첫 해금 {}, 전체 클리어 {:.1f} / 전체 해금 {}", floor1Shards,
                             meta.unlocks[0].cost, runShards, totalCost);
        return false;
    }

    // 9. 잘못된 unlocks.json 은 거부한다(나머지 데이터는 그대로 두고 unlocks.json 만 바꿔 읽는다)
    std::vector<game::GameDataUnit> baseUnits;
    for (const auto& entry : fs::directory_iterator(gameDir / "Data")) {
        if (entry.path().extension() == ".json" && entry.path().filename() != "unlocks.json") {
            baseUnits.push_back({entry.path().filename().string(), ReadAll(entry.path())});
        }
    }
    std::sort(baseUnits.begin(), baseUnits.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
    const std::string defaultWeapon = world.Combat().defaultWeapon;
    const std::vector<std::pair<std::string, const char*>> bad = {
        {R"({"unlocks":[{"id":"NoSuchRelic","kind":"relic","cost":3}]})", "없는 유물"},
        {R"({"unlocks":[{"id":")" + meta.unlocks[0].id + R"(","kind":"hat","cost":3}]})", "모르는 kind"},
        {R"({"unlocks":[{"id":")" + meta.unlocks[0].id + R"(","kind":"relic","cost":0}]})", "0 인 cost"},
        {R"({"unlocks":[{"id":")" + defaultWeapon + R"(","kind":"weapon","cost":3}]})", "기본 무기"},
    };
    for (const auto& [content, label] : bad) {
        std::vector<game::GameDataUnit> units = baseUnits;
        units.push_back({"unlocks.json", content});
        game::World badWorld;
        std::string err;
        if (badWorld.LoadDataUnits(units, err) || err.rfind("unlocks.json:", 0) != 0) {
            reason = std::format("{} 이 든 unlocks.json 이 거부되지 않았다 ({})", label, err);
            return false;
        }
    }
    return true;
}

// 저주 제단: 2층부터 층 시작 방에 하나 있고, 대화창에서 고른 유물이나 골드를 최대 체력과 맞바꾼다
bool RunGameCurseAltarTest(std::string& reason) {
    const fs::path gameDir(LOOM_TOPVIEW_DIR);
    game::World world;
    {
        std::string err;
        if (!world.LoadRooms(gameDir / "Rooms", err) || !world.LoadData(gameDir / "Data", err) ||
            !world.LoadScripts(gameDir / "Scripts", err)) {
            reason = "게임 리소스 로드 실패: " + err;
            return false;
        }
    }
    const game::CurseConfig& curse = world.Data().curse;
    if (curse.relics.empty() || curse.gold <= 0 || game::kMaxFloors < 3) {
        reason = "curse.json 에 유물·골드가 없거나 층이 셋 미만이라 저주 제단을 확인할 수 없다";
        return false;
    }
    const game::Input pressA{0.0f, 0.0f, true};
    const game::Input pressDown{0.0f, 1.0f, false};
    auto stepUntil = [](game::World& w, auto done, int ticks) {
        for (int i = 0; i < ticks && !done(); ++i) {
            w.Step({});
        }
        return done();
    };
    auto advanceLine = [&](game::World& w) {
        if (!w.Dialogue().active || w.Dialogue().choosing) {
            return;
        }
        if (w.Dialogue().revealed < w.Dialogue().textLength) {
            w.Step(pressA);
        }
        w.Step(pressA);
    };
    // 앞 단계에서 휘두른 공격 쿨타임이 남아 있으면 A 가 버퍼에만 들어가므로 쿨타임이 빠질 때까지 기다린다
    auto standAtAltar = [&](game::World& w) {
        const game::CurseAltar& altar = w.CurseAltarState();
        w.SetPlayerPosition(game::TileCenter(altar.tx + 1), game::TileCenter(altar.ty));
        stepUntil(w, [&] { return w.PlayerState().attack.cooldownTicks == 0; }, framework::kTickRate * 2);
        w.SetPlayerPosition(game::TileCenter(altar.tx + 1), game::TileCenter(altar.ty));
        w.Step({});
    };
    // 제단 앞에서 A 로 대화를 열고, 묻는 대사를 넘겨 선택지에서 아래로 moves 번 내린 뒤 고르고 남은 대사를 넘긴다
    auto offerVia = [&](game::World& w, int moves) {
        standAtAltar(w);
        w.Step(pressA);
        if (!stepUntil(w, [&] { return w.Dialogue().active; }, 6) || w.Dialogue().speaker != "Blood Altar") {
            reason = "저주 제단 앞 A 로 제단 대사가 뜨지 않았다";
            return false;
        }
        advanceLine(w);
        if (!w.Dialogue().choosing) {
            reason = "저주 제단 대사 뒤에 선택지가 뜨지 않았다";
            return false;
        }
        for (int i = 0; i < moves; ++i) {
            w.Step({});
            w.Step(pressDown);
        }
        w.Step(pressA);
        for (int i = 0; i < 6 && w.Dialogue().active; ++i) {
            advanceLine(w);
        }
        w.Step({});
        if (w.Dialogue().active) {
            reason = "저주 제단 대화가 끝나지 않았다";
            return false;
        }
        return true;
    };

    // 1. 1층에는 없고 2층부터 층 시작 방에 있다. 내놓는 유물은 curse.json relics 중 가지지 않았고 해금한 것이고, 같은 시드면 같다
    std::vector<std::string> offers;
    for (int pass = 0; pass < 2; ++pass) {
        size_t at = 0;
        for (uint64_t seed = 1; seed <= 8; ++seed) {
            world.SetMetaProgress({});
            world.NewRun(seed);
            if (world.CurseAltarState().roomIndex >= 0) {
                reason = "1층에 저주 제단이 놓였다";
                return false;
            }
            for (int floorNo = 2; floorNo <= game::kMaxFloors; ++floorNo) {
                world.JumpToFloor(floorNo);
                const game::CurseAltar& altar = world.CurseAltarState();
                std::vector<std::string> order = altar.relicOrder;
                std::vector<std::string> expected = curse.relics;
                std::sort(order.begin(), order.end());
                std::sort(expected.begin(), expected.end());
                const std::string offer = world.CurseRelicOffer();
                if (altar.roomIndex != world.Floor().startRoom || altar.used || order != expected || offer.empty() ||
                    !world.IsUnlocked(offer) || world.HasRelic(offer)) {
                    reason = std::format("시드 {} {}층: 저주 제단 자리·유물 순서·내놓은 유물({})이 맞지 않다", seed, floorNo, offer);
                    return false;
                }
                if (pass == 0) {
                    offers.push_back(offer);
                } else if (offers[at++] != offer) {
                    reason = std::format("시드 {} {}층: 같은 시드인데 저주 제단 유물이 다르다", seed, floorNo);
                    return false;
                }
            }
        }
    }

    // 2. 유물을 고르면 최대 체력이 hpCost 만큼 줄고 그 유물을 얻으며 제단이 꺼진다. 꺼진 제단 앞 A 는 대화를 열지 않는다
    world.NewRun(3);
    world.SetGodMode(true);
    world.JumpToFloor(2);
    const int baseMaxHp = world.PlayerState().maxHp;
    const std::string relic = world.CurseRelicOffer();
    if (!offerVia(world, 0)) {
        return false;
    }
    if (world.PlayerState().maxHp != baseMaxHp - curse.hpCost || !world.HasRelic(relic) || !world.CurseAltarState().used ||
        !world.CurseRelicOffer().empty() || world.CurseGoldOffer() != 0) {
        reason = std::format("유물을 고른 뒤 최대 체력 {} (기대 {}) 또는 유물·제단 상태가 맞지 않다", world.PlayerState().maxHp,
                             baseMaxHp - curse.hpCost);
        return false;
    }
    standAtAltar(world);
    world.Step(pressA);
    if (stepUntil(world, [&] { return world.Dialogue().active; }, 6) || world.NearCurseAltar()) {
        reason = "꺼진 저주 제단이 다시 대화를 열었다";
        return false;
    }

    // 3. 골드를 고르면 골드가 그 층 값(ShopPriceOnFloor)만큼 늘고 최대 체력이 또 준다
    world.JumpToFloor(3);
    const int gold0 = world.Gold();
    const int floorGold = game::ShopPriceOnFloor(world.Data().shop, curse.gold, 3);
    if (world.CurseGoldOffer() != floorGold || !offerVia(world, 1)) {
        if (reason.empty()) reason = "3층 저주 제단 골드가 층 값과 다르다";
        return false;
    }
    if (world.Gold() != gold0 + floorGold || world.PlayerState().maxHp != baseMaxHp - 2 * curse.hpCost) {
        reason = std::format("골드를 고른 뒤 골드 {} (기대 {}), 최대 체력 {} 이 맞지 않다", world.Gold(), gold0 + floorGold,
                             world.PlayerState().maxHp);
        return false;
    }

    // 4. Leave 는 아무것도 바꾸지 않는다
    world.NewRun(4);
    world.SetGodMode(true);
    world.JumpToFloor(2);
    if (!offerVia(world, 2)) {
        return false;
    }
    if (world.PlayerState().maxHp != baseMaxHp || world.CurseAltarState().used || world.RelicCount() != 0 || world.Gold() != 0) {
        reason = "Leave 를 골랐는데 저주 제단이 무언가를 바꿨다";
        return false;
    }

    // 5. 최대 체력이 hpCost 이하면 바칠 수 없다. 대화는 거절만 하고 선택지를 띄우지 않는다
    world.SetPlayerMaxHp(curse.hpCost);
    if (world.AcceptCurse(game::CurseChoice::Relic) != game::CurseResult::TooWeak ||
        world.AcceptCurse(game::CurseChoice::Gold) != game::CurseResult::TooWeak || world.CurseAltarState().used) {
        reason = "최대 체력이 모자란데 저주 제단이 받아들였다";
        return false;
    }
    standAtAltar(world);
    world.Step(pressA);
    bool choseWhileWeak = false;
    stepUntil(world, [&] { return world.Dialogue().active; }, 6);
    for (int i = 0; i < 6 && world.Dialogue().active; ++i) {
        choseWhileWeak = choseWhileWeak || world.Dialogue().choosing;
        advanceLine(world);
    }
    if (choseWhileWeak || world.PlayerState().maxHp != curse.hpCost) {
        reason = "최대 체력이 모자란데 저주 제단이 선택지를 띄웠다";
        return false;
    }
    world.SetPlayerMaxHp(baseMaxHp);

    // 6. 유물 슬롯이 가득 차면 유물 선택지는 숨고(커서가 골드에서 시작) 유물은 CannotCarry, 골드는 받는다
    const std::string offer4 = world.CurseRelicOffer();
    for (const game::RelicDef& def : world.Data().relics) {
        if (world.RelicCount() >= static_cast<int>(game::kMaxRelicSlots)) break;
        if (def.id != offer4) world.GrantRelic(def.id);
    }
    const int fullMaxHp = world.PlayerState().maxHp;  // HeartVessel 같은 유물이 최대 체력을 올렸을 수 있다
    if (world.CurseRelicOffer() != offer4 || world.AcceptCurse(game::CurseChoice::Relic) != game::CurseResult::CannotCarry ||
        world.PlayerState().maxHp != fullMaxHp) {
        reason = "유물 슬롯이 가득 찼는데 저주 제단이 유물을 주려 했다";
        return false;
    }
    standAtAltar(world);
    world.Step(pressA);
    stepUntil(world, [&] { return world.Dialogue().active; }, 6);
    advanceLine(world);
    if (!world.Dialogue().choosing || world.Dialogue().prompt.cursor != 1) {
        reason = "유물 슬롯이 가득 찼는데 저주 제단 선택지 커서가 골드에서 시작하지 않았다";
        return false;
    }
    world.Step(pressA);
    for (int i = 0; i < 6 && world.Dialogue().active; ++i) {
        advanceLine(world);
    }
    if (world.Gold() != game::ShopPriceOnFloor(world.Data().shop, curse.gold, 2) || !world.CurseAltarState().used) {
        reason = "유물 슬롯이 가득 찬 채 고른 골드를 받지 못했다";
        return false;
    }

    // 7. 골드는 같은 층 상점 유물 값보다 싸다. 유물이 체력을 바칠 만한 쪽으로 남는다
    for (int floorNo = 2; floorNo <= game::kMaxFloors; ++floorNo) {
        const int gold = game::ShopPriceOnFloor(world.Data().shop, curse.gold, floorNo);
        const int relicPrice = game::ShopPriceOnFloor(world.Data().shop, world.Data().shop.relicPrice, floorNo);
        if (gold >= relicPrice) {
            reason = std::format("{}층 저주 제단 골드 {} 가 상점 유물 값 {} 이상이다", floorNo, gold, relicPrice);
            return false;
        }
    }

    // 8. 잘못된 curse.json 은 거부한다
    std::vector<game::GameDataUnit> baseUnits;
    for (const auto& entry : fs::directory_iterator(gameDir / "Data")) {
        if (entry.path().extension() == ".json" && entry.path().filename() != "curse.json") {
            baseUnits.push_back({entry.path().filename().string(), ReadAll(entry.path())});
        }
    }
    std::sort(baseUnits.begin(), baseUnits.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
    const std::vector<std::pair<std::string, const char*>> bad = {
        {R"({"hpCost":1,"gold":10,"relics":["NoSuchRelic"]})", "없는 유물"},
        {R"({"hpCost":0,"gold":10,"relics":[")" + curse.relics[0] + R"("]})", "0 인 hpCost"},
        {R"({"hpCost":1,"gold":10,"relics":[")" + curse.relics[0] + R"(",")" + curse.relics[0] + R"("]})", "중복 유물"},
    };
    for (const auto& [content, label] : bad) {
        std::vector<game::GameDataUnit> units = baseUnits;
        units.push_back({"curse.json", content});
        game::World badWorld;
        std::string err;
        if (badWorld.LoadDataUnits(units, err) || err.rfind("curse.json:", 0) != 0) {
            reason = std::format("{} 이 든 curse.json 이 거부되지 않았다 ({})", label, err);
            return false;
        }
    }
    return true;
}

// 런 결과 화면: 처치·패링·플레이 시간 통계, 결과 화면 고르기(같은 시드 재도전 / 새 시드), 재도전이 끝난 런의 해금 목록으로 같은 풀을 만드는지
bool RunGameRunResultsTest(std::string& reason) {
    const fs::path gameDir(LOOM_TOPVIEW_DIR);
    game::World world;
    {
        std::string err;
        if (!world.LoadRooms(gameDir / "Rooms", err) || !world.LoadData(gameDir / "Data", err) ||
            !world.LoadScripts(gameDir / "Scripts", err)) {
            reason = "게임 리소스 로드 실패: " + err;
            return false;
        }
    }
    auto dieAndWait = [&](game::World& w) {
        w.SetGodMode(false);
        w.SetPlayerHp(0);
        w.Step({});
        for (int i = 0; i < game::kRunEndRestartDelayTicks; ++i) {
            w.Step({});
        }
        return w.State() == game::RunState::Dead && w.CanRestartByAction();
    };

    // 1. 플레이 시간은 Playing 틱 수이고, 패링 성공과 처치를 하나씩 센다
    world.SetMetaProgress({});
    world.NewRun(2);
    if (world.Stats().kills != 0 || world.Stats().parries != 0 || world.Stats().ticks != 0) {
        reason = "새 런의 통계가 0 이 아니다";
        return false;
    }
    for (int i = 0; i < 10; ++i) {
        world.Step({});
    }
    if (world.Stats().ticks != 10) {
        reason = std::format("10 틱 뒤 플레이 시간이 {} 틱이다", world.Stats().ticks);
        return false;
    }
    world.SetPlayerPosition(160.0f, 88.0f);
    world.Step({1.0f, 0.0f});  // 동쪽을 본다
    world.SetPlayerPosition(160.0f, 88.0f);
    game::Input guardPress{};
    guardPress.guard = true;
    guardPress.guardPressed = true;
    game::Input guardHold{};
    guardHold.guard = true;
    world.Step(guardPress);
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 174.4f, 88.0f, -1.0f, 0.0f, 96.0f, 2.56f, 1,
                           320.0f, 120, -1, 0});
    const int hpBeforeParry = world.PlayerState().hp;
    for (int i = 0; i < 20 && world.Stats().parries == 0; ++i) {
        world.Step(guardHold);
    }
    if (world.Stats().parries != 1 || world.PlayerState().hp != hpBeforeParry) {
        reason = std::format("화살을 패링했는데 패링 수가 {} 이다", world.Stats().parries);
        return false;
    }
    world.SetGodMode(true);
    for (int i = 0; i < framework::kTickRate; ++i) {
        world.Step({});
    }
    world.SetPlayerPosition(160.0f, 88.0f);
    world.Step({1.0f, 0.0f});
    world.SetPlayerPosition(160.0f, 88.0f);
    world.SpawnEnemyById("Slime", 176.0f, 88.0f);
    for (int i = 0; i < framework::kTickRate * 20 && world.AliveEnemyCount() > 0; ++i) {
        game::Input in{};
        in.attack = (i % 15) == 0;
        world.Step(in);
        // 넉백으로 밀려난 슬라임을 다시 플레이어 앞으로 붙인다
        if (world.AliveEnemyCount() > 0 && (i % 15) == 14) {
            world.SetPlayerPosition(world.EnemyState().x - 16.0f, world.EnemyState().y);
            world.Step({1.0f, 0.0f});
        }
    }
    if (world.AliveEnemyCount() != 0 || world.Stats().kills != 1) {
        reason = std::format("슬라임을 잡았는데 처치 수가 {} 이다", world.Stats().kills);
        return false;
    }

    // 2. 죽은 뒤에는 플레이 시간이 멈춘다
    if (!dieAndWait(world)) {
        reason = "죽은 뒤 재시작 대기가 끝나지 않았다";
        return false;
    }
    const int deadTicks = world.Stats().ticks;
    for (int i = 0; i < 10; ++i) {
        world.Step({});
    }
    if (world.Stats().ticks != deadTicks) {
        reason = "죽은 뒤에도 플레이 시간이 늘었다";
        return false;
    }

    // 3. 결과 화면은 새 시드에서 시작하고, 새로 누른 방향 입력마다 고르기가 바뀌며, A 로 고른 쪽을 시작한다
    if (world.EndChoice() != game::RunEndChoice::NewSeed) {
        reason = "결과 화면 고르기가 새 시드에서 시작하지 않았다";
        return false;
    }
    const game::Input down{0.0f, 1.0f};
    game::Input pressA{};
    pressA.attack = true;
    world.StepEndMenu({});
    world.StepEndMenu(down);
    world.StepEndMenu(down);  // 누르고 있는 동안은 한 번만 바뀐다
    if (world.EndChoice() != game::RunEndChoice::RetrySeed) {
        reason = "방향 입력으로 결과 화면 고르기가 재도전으로 바뀌지 않았다";
        return false;
    }
    if (!world.StepEndMenu(pressA) || world.Seed() != 2 || world.State() != game::RunState::Playing || !world.IsReplay() ||
        world.Stats().kills != 0 || world.Stats().ticks != 0) {
        reason = "결과 화면에서 재도전을 골랐는데 같은 시드로 새로 시작하지 않았다";
        return false;
    }
    if (!dieAndWait(world) || !world.StepEndMenu(pressA) || world.Seed() != 3 || world.IsReplay()) {
        reason = "결과 화면에서 새 시드를 골랐는데 다음 시드로 시작하지 않았다";
        return false;
    }
    world.NewRun(4);
    world.SetPlayerHp(0);
    world.Step({});
    if (world.StepEndMenu(pressA) || world.State() != game::RunState::Dead) {
        reason = "재시작 대기 중에 결과 화면이 A 를 받았다";
        return false;
    }

    // 4. 재도전은 끝난 런의 해금 목록으로 같은 풀을 만들고 해금 제단을 두지 않는다. 그 뒤 메타 진행에서 더 해금해도 같다
    const game::MetaConfig& meta = world.Data().meta;
    if (meta.unlocks.size() < 3) {
        reason = "unlocks.json 의 해금이 셋 미만이다";
        return false;
    }
    auto pools = [](const game::World& w) {
        std::string out;
        for (const game::RelicPedestal& p : w.Pedestals()) out += "P" + p.relicId;
        for (const game::ShopShelf& s : w.ShopShelves()) out += "S" + s.relicId + s.itemId;
        for (const game::WeaponPedestal& p : w.WeaponPedestals()) out += "W" + p.weaponId;
        return out;
    };
    game::MetaProgress rich;
    rich.shards = meta.unlocks[0].cost;
    world.SetMetaProgress(rich);
    world.NewRun(9);
    if (world.UnlockAltars().empty() || world.UnlockAtAltar(world.UnlockAltars()[0]) != game::UnlockResult::Unlocked) {
        reason = "재도전 확인용 해금을 하지 못했다";
        return false;
    }
    const std::string runPools = pools(world);
    // 하나만 더 해금해 두어 아직 잠긴 것이 남게 한다. 그래야 재도전에 해금 제단이 놓이는지 볼 수 있다
    game::MetaProgress more = world.Meta();
    more.unlocked.push_back(meta.unlocks[1].id);
    if (!dieAndWait(world)) {
        reason = "재도전 확인용 런에서 죽지 못했다";
        return false;
    }
    world.SetMetaProgress(more);
    world.RetryRun();
    if (pools(world) != runPools || !world.UnlockAltars().empty() || world.IsUnlocked(meta.unlocks[1].id) ||
        !world.IsUnlocked(meta.unlocks[0].id)) {
        reason = "재도전의 보상 풀이 끝난 런의 해금 목록으로 만든 것과 다르거나 해금 제단이 놓였다";
        return false;
    }
    world.NewRun(9);
    if (!world.IsUnlocked(meta.unlocks[1].id)) {
        reason = "새 런이 메타 진행의 해금 목록을 쓰지 않았다";
        return false;
    }
    return true;
}

// 미니맵 남은 픽업: 방에 남겨 둔 하트·파란 하트·골드를 방마다 알려 주고, 주우면 지운다
bool RunGameMinimapLeftoversTest(std::string& reason) {
    const fs::path gameDir(LOOM_TOPVIEW_DIR);
    game::World world;
    {
        std::string err;
        if (!world.LoadRooms(gameDir / "Rooms", err) || !world.LoadData(gameDir / "Data", err) ||
            !world.LoadScripts(gameDir / "Scripts", err)) {
            reason = "게임 리소스 로드 실패: " + err;
            return false;
        }
    }
    world.NewRun(6);
    world.SetGodMode(true);
    const int start = world.Floor().startRoom;
    const int boss = world.Floor().bossRoom;
    // 시작 방 구석에 골드를 두고(끌려오지 않게 플레이어는 반대편), 보스 방을 클리어해 하트 둘을 남긴다
    world.SetPlayerPosition(272.0f, 120.0f);
    world.SpawnGold(40.0f, 24.0f, 3);
    world.Step({});
    world.TeleportToRoom(boss);
    world.ForceClearRoom();
    world.Step({});
    world.TeleportToRoom(start);
    world.Step({});
    const game::RoomLeftovers atStart = world.LeftoversInRoom(start);
    const game::RoomLeftovers atBoss = world.LeftoversInRoom(boss);
    if (!atStart.gold || atStart.heart || !atBoss.heart || atBoss.gold) {
        reason = std::format("남은 픽업이 맞지 않다: 시작 방 하트 {} 골드 {}, 보스 방 하트 {} 골드 {}", atStart.heart, atStart.gold,
                             atBoss.heart, atBoss.gold);
        return false;
    }
    // 골드를 주우면 시작 방 표시가 지워진다
    world.SetPlayerPosition(40.0f, 25.6f);
    for (int i = 0; i < framework::kTickRate && world.LeftoversInRoom(start).gold; ++i) {
        world.Step({});
    }
    if (world.LeftoversInRoom(start).gold || world.Gold() != 3) {
        reason = "골드를 주웠는데 시작 방 남은 골드 표시가 지워지지 않았다";
        return false;
    }
    // 파란 하트도 하트로 친다
    world.SetPlayerPosition(272.0f, 120.0f);
    world.SpawnDrop(game::DropKind::ShieldHeart, 40.0f, 24.0f);
    world.Step({});
    if (!world.LeftoversInRoom(start).heart) {
        reason = "남겨 둔 파란 하트가 남은 하트로 잡히지 않았다";
        return false;
    }
    return true;
}

// 변형 무기: 대검은 검 1타보다 세게 베고, 버클러는 든 동안 패링 창이 weapons.json 만큼 길며, 둘 다 해금 전에는 보상 풀에 없다
bool RunGameWeaponVariantsTest(std::string& reason) {
    const fs::path gameDir(LOOM_TOPVIEW_DIR);
    game::World world;
    {
        std::string err;
        if (!world.LoadRooms(gameDir / "Rooms", err) || !world.LoadData(gameDir / "Data", err) ||
            !world.LoadScripts(gameDir / "Scripts", err)) {
            reason = "게임 리소스 로드 실패: " + err;
            return false;
        }
    }
    const game::GameData& data = world.Data();
    const game::WeaponDef* greatsword = data.FindWeapon("Greatsword");
    const game::WeaponDef* buckler = data.FindWeapon("Buckler");
    if (!greatsword || !buckler || buckler->parryWindowBonusTicks <= 0) {
        reason = "weapons.json 에 Greatsword·Buckler(패링 보너스 있음)가 없다";
        return false;
    }
    for (size_t i = 0; i < data.weapons.size(); ++i) {
        for (size_t j = i + 1; j < data.weapons.size(); ++j) {
            if (data.weapons[i].atlasCol == data.weapons[j].atlasCol) {
                reason = "무기 아이콘 칸이 겹친다: " + data.weapons[i].id + ", " + data.weapons[j].id;
                return false;
            }
        }
    }

    // 1. 첫 한 방의 피해: 대검 > 검 1타
    auto firstHitDamage = [&](std::string_view weaponId) {
        world.NewRun(1);
        world.SetPlayerHp(3);  // 풀피 검기 비활성
        world.EquipWeapon(weaponId);
        world.Step({1.0f, 0.0f});
        world.SetPlayerPosition(160.0f, 80.0f);
        const int idx = world.SpawnEnemy({"Enemy", 177.6f, 80.0f, 10});
        world.Step({0.0f, 0.0f, true});
        for (int t = 0; t < 4; ++t) {
            world.Step({});
        }
        return 10 - world.EnemyState(static_cast<size_t>(idx)).hp;
    };
    const int swordDamage = firstHitDamage("Sword");
    const int greatswordDamage = firstHitDamage("Greatsword");
    const int bucklerDamage = firstHitDamage("Buckler");
    if (swordDamage <= 0 || bucklerDamage <= 0 || greatswordDamage <= swordDamage) {
        reason = std::format("첫 한 방 피해가 맞지 않다: 검 {}, 대검 {}, 버클러 {}", swordDamage, greatswordDamage, bucklerDamage);
        return false;
    }

    // 2. 패링 창: 버클러를 든 동안 weapons.json parryWindowBonusTicks 만큼 길다. 플레이어 스크립트(BeginGuard)와
    //    스크립트 없는 C++ 처리 둘 다 본다
    game::World bare;
    {
        std::string err;
        if (!bare.LoadRooms(gameDir / "Rooms", err) || !bare.LoadData(gameDir / "Data", err)) {
            reason = "스크립트 없는 월드 로드 실패: " + err;
            return false;
        }
    }
    auto parryWindow = [&](game::World& w, std::string_view weaponId) {
        w.NewRun(1);
        w.EquipWeapon(weaponId);
        w.Step({});
        game::Input press{};
        press.guard = true;
        press.guardPressed = true;
        w.Step(press);
        return w.PlayerState().guard.parryTicks;
    };
    for (game::World* w : {&world, &bare}) {
        const int swordWindow = parryWindow(*w, "Sword");
        const int bucklerWindow = parryWindow(*w, "Buckler");
        if (swordWindow <= 0 || bucklerWindow - swordWindow != buckler->parryWindowBonusTicks) {
            reason = std::format("{} 버클러 패링 창이 {} 틱 길어야 하는데 검 {}, 버클러 {} 이다", w == &world ? "스크립트" : "C++",
                                 buckler->parryWindowBonusTicks, swordWindow, bucklerWindow);
            return false;
        }
    }

    // 3. 해금 전에는 시작 방 거치대에 나오지 않고, 해금하면 나올 수 있다
    for (const char* id : {"Greatsword", "Buckler"}) {
        const game::UnlockDef* def = data.FindUnlock(id);
        if (!def || def->kind != game::UnlockKind::Weapon) {
            reason = std::string("unlocks.json 에 무기 해금이 없다: ") + id;
            return false;
        }
    }
    auto rackOffers = [&](std::string_view id) {
        for (uint64_t seed = 1; seed <= 40; ++seed) {
            world.NewRun(seed);
            for (const game::WeaponPedestal& p : world.WeaponPedestals()) {
                if (p.weaponId == id) return true;
            }
        }
        return false;
    };
    world.SetMetaProgress({});
    if (rackOffers("Greatsword") || rackOffers("Buckler")) {
        reason = "해금하지 않은 변형 무기가 시작 방 거치대에 나왔다";
        return false;
    }
    game::MetaProgress all;
    for (const game::UnlockDef& def : data.meta.unlocks) {
        all.unlocked.push_back(def.id);
    }
    world.SetMetaProgress(all);
    if (!rackOffers("Greatsword") || !rackOffers("Buckler")) {
        reason = "해금한 변형 무기가 어느 시드의 시작 방 거치대에도 나오지 않았다";
        return false;
    }
    return true;
}

// 부하 시험 스폰: 플레이어 둘레 밖 바닥 칸을 돌며 보스가 아닌 적을 데이터 순서대로 번갈아 띄우고, 몸이 칸 안에 들며 스크립트가 오류 없이 돈다
bool RunGameStressSpawnTest(std::string& reason) {
    const fs::path gameDir(LOOM_TOPVIEW_DIR);
    game::World world;
    {
        std::string err;
        if (!world.LoadRooms(gameDir / "Rooms", err) || !world.LoadData(gameDir / "Data", err) ||
            !world.LoadScripts(gameDir / "Scripts", err)) {
            reason = "게임 리소스 로드 실패: " + err;
            return false;
        }
    }
    world.NewRun(3);
    world.SetGodMode(true);
    world.Step({});
    const game::DungeonRoom& room = world.CurrentRoom();
    const game::Player& player = world.PlayerState();
    auto spawnable = [&](int tx, int ty) {
        return room.TileAt(tx, ty) == game::TileKind::Floor &&
               std::hypot(game::TileCenter(tx) - player.x, game::TileCenter(ty) - player.y) >=
                   game::kStressClearRadius;
    };
    size_t cells = 0;
    for (int ty = 0; ty < room.height; ++ty) {
        for (int tx = 0; tx < room.width; ++tx) {
            cells += spawnable(tx, ty) ? 1 : 0;
        }
    }
    std::vector<std::string> defs;
    for (const game::EnemyDef& def : world.Data().enemies) {
        if (!def.isBoss) {
            defs.push_back(def.id);
        }
    }
    auto liveEnemies = [&]() {
        size_t n = 0;
        for (const game::Enemy& enemy : world.Enemies()) {
            n += enemy.dead ? 0 : 1;
        }
        return n;
    };
    const size_t before = liveEnemies();
    if (cells == 0 || defs.empty() || before != 0) {
        reason = std::format("시작 방이 부하 시험에 맞지 않다: 설 칸 {} 적 정의 {} 이미 있는 적 {}", cells, defs.size(), before);
        return false;
    }
    // 설 칸을 두 바퀴 넘게 돌 만큼 띄운다
    const int count = static_cast<int>(cells * 2 + 1);
    const int spawned = world.SpawnStressEnemies(count);
    if (spawned != count || liveEnemies() != static_cast<size_t>(count)) {
        reason = std::format("부하 시험 적이 {} 마리 나오지 않았다: {} (살아 있는 적 {})", count, spawned, liveEnemies());
        return false;
    }
    constexpr float kEps = 1.6e-3f;
    size_t order = 0;
    for (const game::Enemy& enemy : world.Enemies()) {
        const int tx = game::WorldToTile(enemy.x);
        const int ty = game::WorldToTile(enemy.y);
        const float slack = game::kTileSize * 0.5f - enemy.radius + kEps;
        if (enemy.defId != defs[order % defs.size()] || !spawnable(tx, ty) ||
            std::fabs(enemy.x - game::TileCenter(tx)) > slack ||
            std::fabs(enemy.y - game::TileCenter(ty)) > slack) {
            reason = std::format("{} 번째 부하 시험 적({}, {:.2f}, {:.2f})이 순서나 설 칸에 맞지 않다", order, enemy.defId,
                                 enemy.x, enemy.y);
            return false;
        }
        ++order;
    }
    // 띄운 적의 스크립트가 오류 없이 돈다(자리 잡기 값)
    for (int t = 0; t < 30; ++t) {
        world.Step({});
    }
    if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
        return false;
    }
    return true;
}


// 조작 배치 표가 샘플 게임 셋의 배치(input_test::SampleLayout)와 같은지
bool RunGameControlBindingsTest(std::string& reason) {
    const std::string diff = input_test::FirstDifference(game::ControlBindings(), input_test::SampleLayout());
    if (!diff.empty()) {
        reason = "샘플 배치와 다른 칸: " + diff;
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
    RunTest("Game/meta_unlocks", RunGameMetaUnlocksTest, passed, failed);
    RunTest("Game/curse_altar", RunGameCurseAltarTest, passed, failed);
    RunTest("Game/run_results", RunGameRunResultsTest, passed, failed);
    RunTest("Game/minimap_leftovers", RunGameMinimapLeftoversTest, passed, failed);
    RunTest("Game/weapon_variants", RunGameWeaponVariantsTest, passed, failed);
    RunTest("Game/stress_spawn", RunGameStressSpawnTest, passed, failed);
    RunTest("Game/audio_events", TestGameAudioEvents, passed, failed);
    RunTest("Game/combat_rewards_and_relics", TestGameCombatRewardsAndRelics, passed, failed);
    RunTest("Game/data_driven", TestGameDataDriven, passed, failed);
    RunTest("Game/data_mods", TestGameDataMods, passed, failed);
    RunTest("Game/game_mode_script", TestGameModeScript, passed, failed);
    RunTest("Game/combat_config_and_skill", TestGameCombatConfigAndSkill, passed, failed);
    RunTest("Game/new_relics_and_skill", RunGameNewRelicsAndSkillTest, passed, failed);
    RunTest("Game/input_buffer_and_aim", RunGameInputBufferAndAimTest, passed, failed);
    RunTest("Game/weapon_scripts", RunGameWeaponScriptsTest, passed, failed);
    RunTest("Game/debug_api", RunGameDebugApiTest, passed, failed);
    RunTest("Game/player_script", RunGamePlayerScriptTest, passed, failed);
    RunTest("Game/data_parsing", RunGameDataParsingTest, passed, failed);
    RunTest("Game/host_manifest_scripts", TestGameHostManifestScripts, passed, failed);
    RunTest("Game/control_bindings", RunGameControlBindingsTest, passed, failed);
}
