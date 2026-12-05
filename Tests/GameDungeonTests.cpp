// 샘플 게임의 던전 생성·방 템플릿·방 전환·조우·함정·층 진행·방 크기·피격 이벤트·런 흐름 테스트 묶음이다.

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

static bool TestGameDungeonGenerator(std::string& reason) {
    const game::RoomTemplateSet templates = game::RoomTemplateSet::CreateDefault();
    bool sawDifferentLayout = false;
    const game::DungeonFloor firstFloor = game::GenerateDungeonFloor(0, templates);

    for (uint64_t seed = 0; seed < 200; ++seed) {
        game::DungeonFloor floor = game::GenerateDungeonFloor(seed, templates);
        if (floor.rooms.size() < 7 || floor.rooms.size() > 10) {
            reason = std::format("시드 {}: 방 개수 범위 초과 ({})", seed, floor.rooms.size());
            return false;
        }
        if (floor.startRoom != 0 || floor.rooms[0].type != game::RoomType::Start) {
            reason = std::format("시드 {}: 시작 방 불일치", seed);
            return false;
        }
        if (floor.treasureRoom <= 0 || floor.bossRoom <= 0 || floor.treasureRoom == floor.bossRoom) {
            reason = std::format("시드 {}: 보물/보스 방 인덱스 오류", seed);
            return false;
        }

        // 양방향 대칭, 연결성, 트리(간선 수 = N - 1) 검증
        int edgeHalfCount = 0;
        std::vector<int> dist(floor.rooms.size(), -1);
        std::vector<int> q = {floor.startRoom};
        dist[0] = 0;
        for (size_t head = 0; head < q.size(); ++head) {
            int cur = q[head];
            const game::DungeonRoom& r = floor.rooms[static_cast<size_t>(cur)];
            for (int d = 0; d < 4; ++d) {
                int nb = r.neighbors[static_cast<size_t>(d)];
                if (nb < 0) {
                    continue;
                }
                edgeHalfCount++;
                game::Direction opp = game::Opposite(static_cast<game::Direction>(d));
                if (floor.rooms[static_cast<size_t>(nb)].neighbors[static_cast<size_t>(opp)] != cur) {
                    reason = std::format("시드 {}: 이웃 대칭 불일치 ({} <-> {})", seed, cur, nb);
                    return false;
                }
                if (dist[static_cast<size_t>(nb)] < 0) {
                    dist[static_cast<size_t>(nb)] = dist[static_cast<size_t>(cur)] + 1;
                    q.push_back(nb);
                }
            }
        }
        if (q.size() != floor.rooms.size() || edgeHalfCount != static_cast<int>((floor.rooms.size() - 1) * 2)) {
            reason = std::format("시드 {}: 연결 트리가 아니다 (방 {}, 간선 {})", seed, floor.rooms.size(),
                                 edgeHalfCount / 2);
            return false;
        }

        auto degreeOf = [](const game::DungeonRoom& r) {
            int deg = 0;
            for (int n : r.neighbors) {
                if (n >= 0) deg++;
            }
            return deg;
        };

        const game::DungeonRoom& treasure = floor.rooms[static_cast<size_t>(floor.treasureRoom)];
        const game::DungeonRoom& boss = floor.rooms[static_cast<size_t>(floor.bossRoom)];
        if (treasure.type != game::RoomType::Treasure || degreeOf(treasure) != 1) {
            reason = std::format("시드 {}: 보물 방이 막다른 방이 아니다", seed);
            return false;
        }
        if (boss.type != game::RoomType::Boss || degreeOf(boss) != 1) {
            reason = std::format("시드 {}: 보스 방이 막다른 방이 아니다", seed);
            return false;
        }

        int maxDepth = 0;
        for (const game::DungeonRoom& r : floor.rooms) {
            maxDepth = std::max(maxDepth, r.depth);
            auto checkDoorPair = [&](game::Direction dir, int tx0, int ty0, int tx1, int ty1) {
                game::TileKind expected = r.HasDoor(dir) ? game::TileKind::Door : game::TileKind::Wall;
                return r.TileAt(tx0, ty0) == expected && r.TileAt(tx1, ty1) == expected;
            };
            if (!checkDoorPair(game::Direction::North, 9, 0, 10, 0) ||
                !checkDoorPair(game::Direction::South, 9, 9, 10, 9) ||
                !checkDoorPair(game::Direction::West, 0, 4, 0, 5) ||
                !checkDoorPair(game::Direction::East, 19, 4, 19, 5)) {
                reason = std::format("시드 {}: 문 타일 배치 불일치", seed);
                return false;
            }
        }
        if (boss.depth != maxDepth) {
            reason = std::format("시드 {}: 보스 방이 가장 먼 방이 아니다 ({} != {})", seed, boss.depth, maxDepth);
            return false;
        }

        if (seed > 0 && floor.rooms.size() != firstFloor.rooms.size()) {
            sawDifferentLayout = true;
        }
    }

    const game::DungeonFloor again = game::GenerateDungeonFloor(0, templates);
    if (again.rooms.size() != firstFloor.rooms.size() || again.bossRoom != firstFloor.bossRoom ||
        again.treasureRoom != firstFloor.treasureRoom) {
        reason = "같은 시드 재생성 결과가 다르다";
        return false;
    }
    if (!sawDifferentLayout) {
        reason = "시드에 따른 던전 다양성이 없다";
        return false;
    }
    return true;
}

static bool TestGameRoomTemplates(std::string& reason) {
    const fs::path roomsDir = fs::path(LOOM_TOPVIEW_DIR) / "Rooms";
    game::RoomTemplateSet diskSet;
    std::string err;
    if (!diskSet.LoadDirectory(roomsDir, err)) {
        reason = "Game/TopView/Rooms 로드 실패: " + err;
        return false;
    }

    const char* validStart =
        "####################\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#.........@........#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "####################\n";
    const char* validCombat =
        "####################\n"
        "#..................#\n"
        "#....O........O....#\n"
        "#..................#\n"
        "#......E....E......#\n"
        "#..................#\n"
        "#..................#\n"
        "#....O........O....#\n"
        "#..................#\n"
        "####################\n";
    const char* validTreasure =
        "####################\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#.......P..P.......#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "####################\n";
    const char* validBoss =
        "####################\n"
        "#..................#\n"
        "#..................#\n"
        "#.........B........#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "####################\n";

    auto expectRejected = [&](const char* what, std::span<const game::RoomTemplateUnit> units) {
        game::RoomTemplateSet bad;
        std::string loadErr;
        if (bad.LoadUnits(units, loadErr) || loadErr.empty()) {
            reason = std::string(what) + " 가 거부되지 않았다";
            return false;
        }
        return true;
    };

    // 일부러 어긋난 사본들로 검증 규칙이 실제로 잡히는지 확인한다
    {
        const char* badHeight =
            "####################\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "####################\n";
        const game::RoomTemplateUnit u[] = {
            {"start_01.txt", badHeight}, {"combat_01.txt", validCombat},
            {"treasure_01.txt", validTreasure}, {"boss_01.txt", validBoss},
        };
        if (!expectRejected("높이 9줄 템플릿", u)) return false;
    }
    {
        const char* badWidth =
            "###################\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "####################\n";
        const game::RoomTemplateUnit u[] = {
            {"start_01.txt", badWidth}, {"combat_01.txt", validCombat},
            {"treasure_01.txt", validTreasure}, {"boss_01.txt", validBoss},
        };
        if (!expectRejected("가로 19칸 템플릿", u)) return false;
    }
    {
        const char* openBorder =
            "####################\n"
            "....................\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "####################\n";
        const game::RoomTemplateUnit u[] = {
            {"start_01.txt", openBorder}, {"combat_01.txt", validCombat},
            {"treasure_01.txt", validTreasure}, {"boss_01.txt", validBoss},
        };
        if (!expectRejected("외곽 테두리 뚫림", u)) return false;
    }
    {
        const char* badChar =
            "####################\n"
            "#..................#\n"
            "#...X..............#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "####################\n";
        const game::RoomTemplateUnit u[] = {
            {"start_01.txt", badChar}, {"combat_01.txt", validCombat},
            {"treasure_01.txt", validTreasure}, {"boss_01.txt", validBoss},
        };
        if (!expectRejected("알 수 없는 타일 문자", u)) return false;
    }
    {
        const char* blockedDoor =
            "####################\n"
            "#........O.........#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "####################\n";
        const game::RoomTemplateUnit u[] = {
            {"start_01.txt", blockedDoor}, {"combat_01.txt", validCombat},
            {"treasure_01.txt", validTreasure}, {"boss_01.txt", validBoss},
        };
        if (!expectRejected("문 앞 통로 막힘", u)) return false;
        // 부서지는 항아리·해골 더미도 막는 타일이라 문 앞 통로에 둘 수 없다
        for (const char breakable : {'u', '%'}) {
            std::string blocked = blockedDoor;
            blocked[blocked.find('O')] = breakable;
            const game::RoomTemplateUnit b[] = {
                {"start_01.txt", blocked}, {"combat_01.txt", validCombat},
                {"treasure_01.txt", validTreasure}, {"boss_01.txt", validBoss},
            };
            if (!expectRejected(std::format("문 앞 통로 막힘 ('{}')", breakable).c_str(), b)) return false;
        }
    }
    {
        const game::RoomTemplateUnit u[] = {
            {"start_01.txt", validStart}, {"combat_01.txt", validCombat},
            {"treasure_01.txt", validStart}, {"boss_01.txt", validBoss},
        };
        if (!expectRejected("받침대 없는 보물 방", u)) return false;
    }
    {
        const game::RoomTemplateUnit u[] = {
            {"start_01.txt", validStart}, {"combat_01.txt", validCombat},
            {"treasure_01.txt", validTreasure}, {"boss_01.txt", validStart},
        };
        if (!expectRejected("보스 스폰 없는 보스 방", u)) return false;
    }
    {
        const game::RoomTemplateUnit u[] = {
            {"start_01.txt", validStart}, {"combat_01.txt", validCombat}, {"treasure_01.txt", validTreasure},
        };
        if (!expectRejected("보스 유형 누락", u)) return false;
    }

    // F5 핫 리로드: 실패 시 기존 방 유지, 성공 시 현재 방 즉시 반영 및 플레이어 안전 보정
    game::World world;
    if (!world.LoadRooms(roomsDir, err)) {
        reason = "World::LoadRooms 실패: " + err;
        return false;
    }
    const std::string beforeTemplate = world.CurrentRoom().templateName;
    const game::RoomTemplateUnit broken[] = {{"start_01.txt", "broken"}};
    if (world.LoadRoomUnits(broken, err) || world.CurrentRoom().templateName != beforeTemplate) {
        reason = "잘못된 핫 리로드 후 기존 방이 유지되지 않았다";
        return false;
    }

    const char* pillarAtCenter =
        "####################\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..u...%...........#\n"
        "#....O.............#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "####################\n";
    world.SetPlayerPosition(5.5f, 5.5f);
    const game::RoomTemplateUnit hotUnits[] = {
        {"start_01.txt", pillarAtCenter}, {"combat_01.txt", validCombat},
        {"treasure_01.txt", validTreasure}, {"boss_01.txt", validBoss},
    };
    if (!world.LoadRoomUnits(hotUnits, err)) {
        reason = "정상 핫 리로드 실패: " + err;
        return false;
    }
    if (world.CurrentRoom().TileAt(5, 5) != game::TileKind::Pillar) {
        reason = "핫 리로드된 기둥 타일이 현재 방에 반영되지 않았다";
        return false;
    }
    if (world.CurrentRoom().TileAt(3, 4) != game::TileKind::Pot || world.CurrentRoom().TileAt(7, 4) != game::TileKind::Bones ||
        !world.IsWall(3, 4) || !world.IsWall(7, 4)) {
        reason = "'u' 항아리·'%' 해골 더미가 막는 타일로 읽히지 않았다";
        return false;
    }
    if (static_cast<int>(world.PlayerState().x) == 5 && static_cast<int>(world.PlayerState().y) == 5) {
        reason = "핫 리로드 후 기둥 위에 있던 플레이어가 밀려나지 않았다";
        return false;
    }
    return true;
}

static bool TestGameRoomTransition(std::string& reason) {
    game::World world;
    std::string err;
    const fs::path roomsDir = fs::path(LOOM_TOPVIEW_DIR) / "Rooms";
    if (!world.LoadRooms(roomsDir, err)) {
        reason = "LoadRooms 실패: " + err;
        return false;
    }
    world.NewRun(1);

    const game::DungeonRoom& start = world.CurrentRoom();
    int openDir = -1;
    int closedDir = -1;
    for (int d = 0; d < 4; ++d) {
        if (start.neighbors[static_cast<size_t>(d)] >= 0 && openDir < 0) {
            openDir = d;
        } else if (start.neighbors[static_cast<size_t>(d)] < 0 && closedDir < 0) {
            closedDir = d;
        }
    }
    if (openDir < 0 || closedDir < 0) {
        reason = "테스트용 열린/닫힌 문 방향을 찾지 못했다";
        return false;
    }

    // 1. 닫힌 벽 방향으로는 이동해도 방 전환이 일어나지 않는다
    auto [cdx, cdy] = game::DirectionDelta(static_cast<game::Direction>(closedDir));
    for (int i = 0; i < 120; ++i) {
        world.Step({static_cast<float>(cdx), static_cast<float>(cdy), false});
    }
    if (world.CurrentRoomIndex() != 0 || world.Transition().active) {
        reason = "닫힌 벽 방향으로 방 전환이 발생했다";
        return false;
    }

    // 2. 열린 문 방향으로 이동하면 슬라이드 전환 후 이웃 방에 진입한다
    game::Direction dir = static_cast<game::Direction>(openDir);
    const int expectedTarget = start.neighbors[static_cast<size_t>(openDir)];
    auto [odx, ody] = game::DirectionDelta(dir);
    if (dir == game::Direction::North || dir == game::Direction::South) {
        world.SetPlayerPosition(static_cast<float>(world.CurrentRoom().width) * 0.5f,
                               static_cast<float>(world.CurrentRoom().height) * 0.5f);
    } else {
        world.SetPlayerPosition(static_cast<float>(world.CurrentRoom().width) * 0.5f,
                               static_cast<float>(world.CurrentRoom().height) * 0.5f);
    }
    for (int i = 0; i < 180 && !world.Transition().active; ++i) {
        world.Step({static_cast<float>(odx), static_cast<float>(ody), false});
    }
    if (!world.Transition().active) {
        reason = "열린 문으로 이동해도 슬라이드 전환이 시작되지 않았다";
        return false;
    }
    if (world.CurrentRoomIndex() != expectedTarget || !world.CurrentRoom().visited) {
        reason = "전환 시작 시 현재 방 또는 방문 기록이 갱신되지 않았다";
        return false;
    }

    for (int i = 0; i < game::kRoomSlideTicks - 1; ++i) {
        world.Step({1.0f, 1.0f, true});
        if (!world.Transition().active) {
            reason = "슬라이드 전환이 kRoomSlideTicks 전에 조기 종료되었다";
            return false;
        }
    }
    world.Step({});
    if (world.Transition().active) {
        reason = "슬라이드 전환이 kRoomSlideTicks 후에 종료되지 않았다";
        return false;
    }
    return true;
}

static bool TestGameRoomEncounter(std::string& reason) {
    game::World world;
    std::string err;
    const fs::path roomsDir = fs::path(LOOM_TOPVIEW_DIR) / "Rooms";
    const fs::path scriptsDir = fs::path(LOOM_TOPVIEW_DIR) / "Scripts";
    if (!world.LoadRooms(roomsDir, err) || !world.LoadScripts(scriptsDir, err)) {
        reason = "에셋 로드 실패: " + err;
        return false;
    }
    world.NewRun(1);

    const game::DungeonRoom& start = world.CurrentRoom();
    int combatDir = -1;
    for (int d = 0; d < 4; ++d) {
        int nb = start.neighbors[static_cast<size_t>(d)];
        if (nb >= 0 && world.Floor().rooms[static_cast<size_t>(nb)].type == game::RoomType::Combat) {
            combatDir = d;
            break;
        }
    }
    if (combatDir < 0) {
        reason = "시작 방과 인접한 전투 방을 찾지 못했다";
        return false;
    }

    auto [odx, ody] = game::DirectionDelta(static_cast<game::Direction>(combatDir));
    world.SetPlayerPosition(static_cast<float>(world.CurrentRoom().width) * 0.5f,
                           static_cast<float>(world.CurrentRoom().height) * 0.5f);
    for (int i = 0; i < 180 && !world.Transition().active; ++i) {
        world.Step({static_cast<float>(odx), static_cast<float>(ody)});
    }
    if (!world.Transition().active) {
        reason = "전투 방으로 슬라이드 전환이 시작되지 않았다";
        return false;
    }
    while (world.Transition().active) {
        world.Step({});
    }

    // 1. 슬라이드 완료 후 문 잠금
    world.Step({});
    if (!world.CurrentRoom().doorsLocked) {
        reason = "전투 방 진입 후 문이 잠기지 않았다";
        return false;
    }

    // 2. 0.25s 연출 대기 후 적 스폰
    const int spawnWait = static_cast<int>(std::lround(0.25 * game::kTickRate)) + 2;
    for (int i = 0; i < spawnWait; ++i) {
        world.Step({});
    }
    if (world.Enemies().Size() != world.CurrentRoom().enemySpawns.size() || world.AliveEnemyCount() == 0) {
        reason = "전투 방 적 스폰 개수가 템플릿과 다르다";
        return false;
    }

    // 3. 모든 적 처치 후 문 해제
    for (size_t i = 0; i < world.Enemies().Size(); ++i) {
        const game::Enemy& e = world.EnemyState(i);
        if (e.dead) continue;
        world.SetPlayerPosition(e.x - 0.9f, e.y);
        world.Step({1.0f, 0.0f});
        world.SetPlayerPosition(e.x - 0.9f, e.y);
        world.Step({1.0f, 0.0f});
        world.SetPlayerPosition(e.x - 0.9f, e.y);
        world.Step({1.0f, 0.0f});
        world.SetPlayerPosition(e.x - 0.9f, e.y);
        for (int hit = 0; hit < 6 && !world.EnemyState(i).dead; ++hit) {
            world.SetPlayerPosition(world.EnemyState(i).x - 0.9f, world.EnemyState(i).y);
            world.Step({0.0f, 0.0f, true});
            for (int w = 0; w < world.Combat().attackCooldownTicks + 2; ++w) {
                world.Step({});
            }
        }
    }
    for (int i = 0; i < 30 && world.CurrentRoom().doorsLocked; ++i) {
        world.Step({});
    }
    if (world.CurrentRoom().doorsLocked || !world.CurrentRoom().cleared) {
        reason = "모든 적 처치 후 문이 열리지 않았거나 cleared 가 갱신되지 않았다";
        return false;
    }

    // 4. 시작 방 복귀 후 재진입 시 문이 다시 잠기지 않고 재스폰되지 않는다
    const int combatRoomIdx = world.CurrentRoomIndex();
    game::Direction backDir = game::Opposite(static_cast<game::Direction>(combatDir));
    auto [bdx, bdy] = game::DirectionDelta(backDir);
    world.SetPlayerPosition(static_cast<float>(world.CurrentRoom().width) * 0.5f,
                           static_cast<float>(world.CurrentRoom().height) * 0.5f);
    for (int i = 0; i < 180 && !world.Transition().active; ++i) {
        world.Step({static_cast<float>(bdx), static_cast<float>(bdy)});
    }
    while (world.Transition().active) {
        world.Step({});
    }
    world.SetPlayerPosition(static_cast<float>(world.CurrentRoom().width) * 0.5f,
                           static_cast<float>(world.CurrentRoom().height) * 0.5f);
    for (int i = 0; i < 180 && !world.Transition().active; ++i) {
        world.Step({static_cast<float>(odx), static_cast<float>(ody)});
    }
    while (world.Transition().active) {
        world.Step({});
    }
    for (int i = 0; i < 30; ++i) {
        world.Step({});
    }
    if (world.CurrentRoomIndex() != combatRoomIdx || world.CurrentRoom().doorsLocked || !world.Enemies().Empty()) {
        reason = "클리어한 전투 방 재진입 시 문이 다시 잠기거나 적이 재스폰되었다";
        return false;
    }
    return true;
}

static bool TestGameSpikeTrap(std::string& reason) {
    game::World world;
    std::string err;
    const fs::path scriptsDir = fs::path(LOOM_TOPVIEW_DIR) / "Scripts";
    if (!world.LoadScripts(scriptsDir, err)) {
        reason = "LoadScripts 실패: " + err;
        return false;
    }
    const char* spikeRoom =
        "####################\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#........^.........#\n"
        "#........@.........#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "####################\n";
    const char* validCombat =
        "####################\n"
        "#..................#\n"
        "#......E...........#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "####################\n";
    const char* validTreasure =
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
    const char* validBoss =
        "####################\n"
        "#..................#\n"
        "#.......B..........#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "####################\n";
    const game::RoomTemplateUnit units[] = {
        {"start_01.txt", spikeRoom}, {"combat_01.txt", validCombat},
        {"treasure_01.txt", validTreasure}, {"boss_01.txt", validBoss},
    };
    if (!world.LoadRoomUnits(units, err)) {
        reason = "LoadRoomUnits 실패: " + err;
        return false;
    }
    world.NewRun(1);
    world.SetPlayerPosition(9.5f, 4.5f);  // (9,4) 가시 위

    // 1. Retracted -> Warning 동안 피해 없음
    bool sawWarning = false;
    bool sawActive = false;
    for (int i = 0; i < 180; ++i) {
        world.Step({0.0f, 0.0f, false, true});  // 가드/패링 상태여도 바닥 함정은 방패로 못 막는다
        game::SpikePhase phase = world.SpikePhaseAt(9, 4);
        if (phase == game::SpikePhase::Warning) {
            sawWarning = true;
            if (world.PlayerState().hp != world.PlayerState().maxHp) {
                reason = "가시 예고 단계에서 피해를 입었다";
                return false;
            }
        }
        if (phase == game::SpikePhase::Active) {
            sawActive = true;
            break;
        }
    }
    if (!sawWarning || !sawActive) {
        reason = "가시 함정 Warning/Active 주기 전환이 관측되지 않았다";
        return false;
    }
    if (world.PlayerState().hp != world.PlayerState().maxHp - 1) {
        reason = "가시 Active 단계에서 피해를 입지 않았다";
        return false;
    }

    // 2. 다시 Retracted 로 돌아오는지 확인
    bool returnedRetracted = false;
    for (int i = 0; i < 120; ++i) {
        world.Step({});
        if (world.SpikePhaseAt(9, 4) == game::SpikePhase::Retracted) {
            returnedRetracted = true;
            break;
        }
    }
    if (!returnedRetracted) {
        reason = "가시 함정이 Retracted 로 복귀하지 않았다";
        return false;
    }
    return true;
}

static bool TestGameEncounterAndCoop(std::string& reason) {
    game::World world;
    std::string err;
    const fs::path scriptsDir = fs::path(LOOM_TOPVIEW_DIR) / "Scripts";
    if (!world.LoadScripts(scriptsDir, err)) {
        reason = "LoadScripts 실패: " + err;
        return false;
    }

    // 기사 HeavySlam 시 _ally 궁수가 SyncShot을 받아 Aim으로 전환된다
    world.SetPlayerPosition(6.0f, 5.5f);
    int archerIdx = world.SpawnEnemy({"SkeletonArcher", 15.0f, 5.5f, 3, {}});
    int knightIdx = world.SpawnEnemy(
        {"SkeletonKnight", 7.0f, 5.5f, 5,
         {{"_attackIndex", loom::Value::Int(1)},
          {"_ally", loom::Value::Handle(world.EnemyHandle(static_cast<size_t>(archerIdx)))}}});
    for (int i = 0; i < 30 && world.EnemyStateName(static_cast<size_t>(knightIdx)) != "HeavySlam"; ++i) {
        world.Step({});
    }
    world.Step({});
    if (world.EnemyStateName(static_cast<size_t>(knightIdx)) != "HeavySlam" ||
        world.EnemyStateName(static_cast<size_t>(archerIdx)) != "Aim") {
        reason = "SkeletonKnight HeavySlam 시 _ally SkeletonArcher SyncShot -> Aim 전환 실패";
        return false;
    }

    // 보스 1페이즈 원거리(dist >= 5.2) 시 Dash 진입
    world.Reset();
    world.SetPlayerPosition(2.0f, 5.5f);
    int bossIdx = world.SpawnEnemy({"CryptGuardian", 16.0f, 5.5f, 16, {}});
    for (int i = 0; i < 60 && !world.EnemyState(static_cast<size_t>(bossIdx)).dash.active; ++i) {
        world.Step({});
    }
    if (!world.EnemyState(static_cast<size_t>(bossIdx)).dash.active) {
        reason = "CryptGuardian 1페이즈 원거리 Dash 분기가 작동하지 않았다";
        return false;
    }
    return true;
}

static bool TestGameEnemyPathfinding(std::string& reason) {
    game::World world;
    std::string err;
    const fs::path scriptsDir = fs::path(LOOM_TOPVIEW_DIR) / "Scripts";
    if (!world.LoadScripts(scriptsDir, err)) {
        reason = "LoadScripts 실패: " + err;
        return false;
    }
    const char* wallRoom =
        "####################\n"
        "#..................#\n"
        "#.........#........#\n"
        "#.........#........#\n"
        "#....@....#........#\n"
        "#.........#........#\n"
        "#.........#........#\n"
        "#..................#\n"
        "#..................#\n"
        "####################\n";
    const char* validTreasure =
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
    const char* validBoss =
        "####################\n"
        "#..................#\n"
        "#.......B..........#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "####################\n";
    const game::RoomTemplateUnit units[] = {
        {"start_01.txt", wallRoom},
        {"combat_01.txt", wallRoom},
        {"treasure_01.txt", validTreasure},
        {"boss_01.txt", validBoss},
    };
    if (!world.LoadRoomUnits(units, err)) {
        reason = "LoadRoomUnits 실패: " + err;
        return false;
    }
    world.NewRun(1);
    world.SetPlayerPosition(5.5f, 4.5f);
    int slimeIdx = world.SpawnEnemy({"Slime", 14.5f, 4.5f, 3, {}});
    for (int i = 0; i < 800 && world.EnemyStateName(static_cast<size_t>(slimeIdx)) != "Attack"; ++i) {
        world.Step({});
    }
    if (world.EnemyStateName(static_cast<size_t>(slimeIdx)) != "Attack") {
        reason = "벽 모서리 뒤에 숨은 플레이어에게 적이 우회 도달하지 못했다";
        return false;
    }
    return true;
}

static bool TestGameRunLifecycle(std::string& reason) {
    game::World world;
    std::string err;
    const fs::path roomsDir = fs::path(LOOM_TOPVIEW_DIR) / "Rooms";
    const fs::path scriptsDir = fs::path(LOOM_TOPVIEW_DIR) / "Scripts";
    if (!world.LoadRooms(roomsDir, err) || !world.LoadScripts(scriptsDir, err)) {
        reason = "에셋 로드 실패: " + err;
        return false;
    }
    world.NewRun(1);
    world.GrantRelic("KeenEdge");
    world.SetPlayerPosition(10.0f, 5.5f);
    world.SetPlayerHp(1);
    world.SpawnProjectile({game::ProjectileFaction::Enemy, game::ProjectileKind::Arrow, 10.2f, 5.5f, -1.0f, 0.0f,
                           6.0f, 0.16f, 1, 20.0f, 120, -1, 0});
    world.Step({});
    if (world.State() != game::RunState::Dead || world.CanRestartByAction()) {
        reason = "사망 직후 RunState::Dead 또는 재시작 대기 상태가 올바르지 않다";
        return false;
    }

    for (int i = 0; i < world.Combat().playerHurtHitstopTicks + world.Combat().knockbackTicks; ++i) {
        world.Step({});
    }
    const float deadX = world.PlayerState().x;
    for (int i = 0; i < game::kRunEndRestartDelayTicks; ++i) {
        world.Step({1.0f, 0.0f, true});
    }
    if (world.PlayerState().x != deadX || world.PlayerState().attack.visualTicks != 0) {
        reason = "사망 상태에서 이동 또는 공격 입력이 무시되지 않았다";
        return false;
    }
    if (!world.CanRestartByAction()) {
        reason = "사망 후 재시작 대기 시간이 지나도 CanRestartByAction 이 true 가 되지 않았다";
        return false;
    }

    world.NewRun(world.Seed() + 1);
    if (world.State() != game::RunState::Playing || world.CurrentRoomIndex() != world.Floor().startRoom ||
        world.PlayerState().hp != world.PlayerState().maxHp || world.RelicCount() != 0 || world.TickCount() != 0) {
        reason = "새 시드 재시작 후 런 상태가 초기화되지 않았다";
        return false;
    }
    return true;
}

// 호스트를 잘못 걸었을 때처럼 예외가 나면 메시지를 찍고 실패로 끝낸다(잡지 않으면 Debug 빌드는 abort 대화상자에서 멈춘다)
bool RunGameFloorProgressionTest(std::string& reason) {
    game::World world;
    std::string err;
    if (!world.LoadRooms(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Rooms", err) ||
        !world.LoadData(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Data", err) ||
        !world.LoadScripts(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Scripts", err)) {
        reason = "에셋 로드 실패: " + err;
        return false;
    }
    world.NewRun(1);
    if (world.FloorNumber() != 1 || world.Floor().theme != game::FloorTheme::Crypt) {
        reason = "1층 초기 상태 불일치";
        return false;
    }
    game::DungeonFloor f2 = game::GenerateDungeonFloor(100, world.RoomTemplates(), 2);
    if (f2.floorNumber != 2 || f2.theme != game::FloorTheme::Cavern ||
        f2.rooms.size() < 8 || f2.rooms.size() > 11) {
        reason = "2층 던전 생성 규격 불일치";
        return false;
    }
    game::DungeonFloor f3 = game::GenerateDungeonFloor(200, world.RoomTemplates(), 3);
    if (f3.floorNumber != 3 || f3.theme != game::FloorTheme::Sanctum ||
        f3.rooms.size() < 9 || f3.rooms.size() > 12) {
        reason = "3층 던전 생성 규격 불일치";
        return false;
    }
    return true;
}

bool RunGameFloorHazardsTest(std::string& reason) {
    game::World world;
    std::string err;
    std::array<game::RoomTemplateUnit, 4> rooms = {{
        {"start_01",
         "####################\n"
         "#..................#\n"
         "#..................#\n"
         "#..................#\n"
         "#........@.........#\n"
         "#.....~~~..***.....#\n"
         "#..................#\n"
         "#..................#\n"
         "#..................#\n"
         "####################\n"},
        {"combat_01",
         "####################\n"
         "#..................#\n"
         "#........E.........#\n"
         "#..................#\n"
         "#..................#\n"
         "#..................#\n"
         "#..................#\n"
         "#..................#\n"
         "#..................#\n"
         "####################\n"},
        {"treasure_01",
         "####################\n"
         "#..................#\n"
         "#..................#\n"
         "#..................#\n"
         "#........P.........#\n"
         "#..................#\n"
         "#..................#\n"
         "#..................#\n"
         "#..................#\n"
         "####################\n"},
        {"boss_01",
         "####################\n"
         "#..................#\n"
         "#........B.........#\n"
         "#..................#\n"
         "#..................#\n"
         "#..................#\n"
         "#..................#\n"
         "#..................#\n"
         "#..................#\n"
         "####################\n"},
    }};
    if (!world.LoadRoomUnits(rooms, err) ||
        !world.LoadScripts(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Scripts", err)) {
        reason = "로드 실패: " + err;
        return false;
    }
    world.NewRun(1);

    world.SetPlayerPosition(6.5f, 5.5f);
    float startX = world.PlayerState().x;
    game::Input moveRight{1.0f, 0.0f, false, false, false, false, false};
    world.Step(moveRight);
    float waterDx = world.PlayerState().x - startX;

    world.GrantRelic("TideStrider");
    world.Step({});
    world.SetPlayerPosition(6.5f, 5.5f);
    startX = world.PlayerState().x;
    world.Step(moveRight);
    float immuneDx = world.PlayerState().x - startX;
    if (waterDx >= immuneDx * 0.8f) {
        reason = "물 타일 감속 또는 TideStrider 면역 미적용";
        return false;
    }

    int hpBefore = world.PlayerState().hp;
    world.SetPlayerPosition(12.5f, 5.5f);
    world.Step({});
    if (world.PlayerState().hp != hpBefore - 1) {
        reason = "용암 타일 피해 미적용";
        return false;
    }
    world.GrantRelic("EmberWard");
    for (int i = 0; i < 30; ++i) {
        world.Step({});
    }
    int hpAfterImmune = world.PlayerState().hp;
    world.SetPlayerPosition(12.5f, 5.5f);
    world.Step({});
    if (world.PlayerState().hp != hpAfterImmune) {
        reason = "EmberWard 용암 면역 미적용";
        return false;
    }
    return true;
}

bool RunGameFloor23EnemiesAndBossesTest(std::string& reason) {
    game::World world;
    std::string err;
    if (!world.LoadData(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Data", err) ||
        !world.LoadScripts(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Scripts", err)) {
        reason = "로드 실패: " + err;
        return false;
    }
    world.NewRun(1);
    const char* ids[] = {"BogToad", "SporeMage", "CinderImp", "AbyssalWarden", "MireHydra", "AbyssalLord"};
    for (const char* id : ids) {
        game::EnemySpawnDesc desc;
        desc.defId = id;
        desc.x = 12.0f;
        desc.y = 5.0f;
        if (world.SpawnEnemy(desc) < 0) {
            reason = std::string("스폰 실패: ") + id;
            return false;
        }
    }
    for (int i = 0; i < 60; ++i) {
        world.Step({});
    }
    if (!world.RuntimeErrors().empty()) {
        reason = "런타임 오류 발생: " + world.RuntimeErrors().front().message;
        return false;
    }
    return true;
}

bool RunGameVariableRoomSizesTest(std::string& reason) {
    game::World world;
    std::string err;
    if (!world.LoadRooms(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Rooms", err) ||
        !world.LoadData(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Data", err) ||
        !world.LoadScripts(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Scripts", err)) {
        reason = "에셋 로드 실패: " + err;
        return false;
    }

    const game::RoomTemplate* bossTpl = world.RoomTemplates().FindByName("boss_01");
    if (!bossTpl) {
        bossTpl = world.RoomTemplates().FindByName("boss_01.txt");
    }
    if (!bossTpl || bossTpl->width != 30 || bossTpl->height != 16) {
        reason = "boss_01.txt 크기(30x16) 불일치";
        return false;
    }

    // 홀수 폭(21칸) 템플릿 거부 확인
    game::RoomTemplateSet badSet;
    std::string oddRow(21, '.');
    std::string badBoss = std::string(21, '#') + "\n";
    for (int i = 0; i < 8; ++i) {
        badBoss += "#" + std::string(19, '.') + "#\n";
    }
    badBoss += std::string(21, '#') + "\n";
    std::array<game::RoomTemplateUnit, 1> badUnits = {{{"boss_bad", badBoss}}};
    std::string badErr;
    if (badSet.LoadUnits(badUnits, badErr)) {
        reason = "홀수 가로(21칸) 템플릿이 거부되지 않았다";
        return false;
    }

    // 30x16 대형 방에서 적 스폰 및 틱 실행 확인
    world.NewRun(1);
    game::EnemySpawnDesc desc;
    desc.defId = "CryptGuardian";
    desc.x = 15.0f;
    desc.y = 8.0f;
    world.SpawnEnemy(desc);
    for (int i = 0; i < 30; ++i) {
        world.Step({});
    }
    if (!world.RuntimeErrors().empty()) {
        reason = "런타임 오류: " + world.RuntimeErrors().front().message;
        return false;
    }
    return true;
}

// 시작 방에 가시 함정(9,4)과 용암(12~13,6)을 둔 방 세트
const std::array<game::RoomTemplateUnit, 4> kHazardRooms = {{
    {"start_01",
     "####################\n"
     "#..................#\n"
     "#..................#\n"
     "#..................#\n"
     "#........^.........#\n"
     "#..................#\n"
     "#...........**.....#\n"
     "#..................#\n"
     "#..................#\n"
     "####################\n"},
    {"combat_01",
     "####################\n"
     "#..................#\n"
     "#........E.........#\n"
     "#..................#\n"
     "#..................#\n"
     "#..................#\n"
     "#..................#\n"
     "#..................#\n"
     "#..................#\n"
     "####################\n"},
    {"treasure_01",
     "####################\n"
     "#..................#\n"
     "#..................#\n"
     "#..................#\n"
     "#........P.........#\n"
     "#..................#\n"
     "#..................#\n"
     "#..................#\n"
     "#..................#\n"
     "####################\n"},
    {"boss_01",
     "####################\n"
     "#..................#\n"
     "#........B.........#\n"
     "#..................#\n"
     "#..................#\n"
     "#..................#\n"
     "#..................#\n"
     "#..................#\n"
     "#..................#\n"
     "####################\n"},
}};

// 가시 함정 (9,4) 위에 서서 Active 가 될 때까지 기다린다. 틱 상한 안에 Active 가 오면 true
bool WaitSpikeActiveOnTrap(game::World& world) {
    for (int i = 0; i < 400; ++i) {
        world.SetPlayerPosition(9.5f, 4.5f);
        world.Step({});
        if (world.SpikePhaseAt(9, 4) == game::SpikePhase::Active) {
            return true;
        }
    }
    return false;
}

// 모든 피격 경로가 유물에 PlayerDamaged 를 보내는지, 갓 모드가 바닥 피해도 막는지,
// 핫 리로드·유물 제거 뒤에도 유물 스크립트와 효과(mods)가 한 번씩만 걸려 있는지 본다
bool RunGameDamageEventsAndRelicsTest(std::string& reason) {
    game::World world;
    std::string err;
    const auto scriptsDir = std::filesystem::path(LOOM_TOPVIEW_DIR) / "Scripts";
    if (!world.LoadRoomUnits(kHazardRooms, err) || !world.LoadScripts(scriptsDir, err)) {
        reason = "로드 실패: " + err;
        return false;
    }
    world.NewRun(1);
    world.GrantRelic("EmberWard");
    world.GrantRelic("ChronoCharm");
    world.Step({});
    const game::PlayerMods granted = world.PlayerState().mods;
    if (!granted.lavaImmune || granted.skillCooldownScale == 0.0f) {
        reason = "EmberWard/ChronoCharm 효과가 걸리지 않았다";
        return false;
    }

    // 핫 리로드를 거듭해도 효과가 겹치지 않고 유물 스크립트가 살아 있어야 한다
    for (int i = 0; i < 2; ++i) {
        if (!world.ReloadScripts(scriptsDir, err)) {
            reason = "ReloadScripts 실패: " + err;
            return false;
        }
        world.Step({});
    }
    if (world.PlayerState().mods.skillCooldownScale != granted.skillCooldownScale ||
        !world.PlayerState().mods.lavaImmune) {
        reason = "핫 리로드 뒤 유물 효과가 겹치거나 사라졌다";
        return false;
    }

    // 가시 피격도 유물에 PlayerDamaged 를 보내 EmberWard 충격파가 터져야 한다(충격파는 스킬 연출 타이머를 켠다)
    const int hpBeforeSpike = world.PlayerState().hp;
    if (!WaitSpikeActiveOnTrap(world) || world.PlayerState().hp >= hpBeforeSpike) {
        reason = "가시 함정 피격이 일어나지 않았다";
        return false;
    }
    // 피격 히트스톱이 끝나야 스크립트 틱이 돌아 유물이 이벤트를 받는다
    bool sawShockwave = false;
    for (int i = 0; i < 30 && !sawShockwave; ++i) {
        world.Step({});
        sawShockwave = world.PlayerState().skillVisualTicks > 0;
    }
    if (!sawShockwave) {
        reason = "가시 피격 뒤 EmberWard 충격파가 터지지 않았다(리로드 뒤 유물 인스턴스 유실 또는 PlayerDamaged 누락)";
        return false;
    }

    // 유물을 빼면 그 유물 효과만 사라지고 남은 유물 효과는 한 번만 다시 걸린다
    if (!world.RemoveRelic("EmberWard")) {
        reason = "RemoveRelic 실패";
        return false;
    }
    world.Step({});
    if (world.PlayerState().mods.lavaImmune ||
        world.PlayerState().mods.skillCooldownScale != granted.skillCooldownScale) {
        reason = "RemoveRelic 뒤 유물 효과가 남거나 남은 유물 효과가 어긋났다";
        return false;
    }

    // 갓 모드에서는 용암도 가시도 체력을 깎지 않는다
    world.SetGodMode(true);
    const int hpGod = world.PlayerState().hp;
    for (int i = 0; i < 60; ++i) {
        world.SetPlayerPosition(12.5f, 6.5f);
        world.Step({});
    }
    if (world.PlayerState().hp != hpGod) {
        reason = "갓 모드에서 용암 피해를 입었다";
        return false;
    }
    if (!WaitSpikeActiveOnTrap(world) || world.PlayerState().hp != hpGod) {
        reason = "갓 모드에서 가시 피해를 입었다";
        return false;
    }
    world.SetGodMode(false);

    // ClearRelics 는 남은 유물 효과까지 모두 지운다
    world.ClearRelics();
    world.Step({});
    if (world.PlayerState().mods.skillCooldownScale != 0.0f || world.RelicCount() != 0) {
        reason = "ClearRelics 뒤 유물 효과가 남았다";
        return false;
    }
    return true;
}

// 새 런의 시작 무기 받침대, 보스 방 강제 클리어, 층 이동 시 런 상태 복구를 본다
bool RunGameRunFlowTest(std::string& reason) {
    game::World world;
    std::string err;
    if (!world.LoadRooms(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Rooms", err) ||
        !world.LoadData(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Data", err) ||
        !world.LoadScripts(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Scripts", err)) {
        reason = "로드 실패: " + err;
        return false;
    }
    const std::string defaultWeapon = world.Combat().defaultWeapon;
    auto startPedestalsExclude = [&](const std::string& id) {
        for (const game::WeaponPedestal& p : world.WeaponPedestals()) {
            if (p.weaponId == id) {
                return false;
            }
        }
        return !world.WeaponPedestals().empty();
    };
    world.NewRun(1);
    if (world.PlayerState().equippedWeaponId != defaultWeapon || !startPedestalsExclude(defaultWeapon)) {
        reason = "시작 무기 받침대에 장착한 기본 무기가 놓였다";
        return false;
    }
    // 다른 무기를 든 채 새 런을 시작해도 받침대는 새 런의 기본 무기를 기준으로 고른다
    std::string otherWeapon;
    for (const game::WeaponDef& w : world.Data().weapons) {
        if (w.id != defaultWeapon) {
            otherWeapon = w.id;
            break;
        }
    }
    if (otherWeapon.empty() || !world.EquipWeapon(otherWeapon)) {
        reason = "다른 무기 장착 실패";
        return false;
    }
    world.NewRun(2);
    if (world.PlayerState().equippedWeaponId != defaultWeapon || !startPedestalsExclude(defaultWeapon)) {
        reason = "직전 런의 무기를 기준으로 시작 무기 받침대를 골랐다";
        return false;
    }

    auto findBossRoom = [&]() {
        for (size_t i = 0; i < world.Floor().rooms.size(); ++i) {
            if (world.Floor().rooms[i].type == game::RoomType::Boss) {
                return static_cast<int>(i);
            }
        }
        return -1;
    };
    // 보스 방에 들어가자마자 강제 클리어하면 방 컨트롤러가 보스를 스폰하거나 보상을 한 번 더 만들지 않는다
    const int bossRoom = findBossRoom();
    if (bossRoom < 0 || !world.TeleportToRoom(bossRoom)) {
        reason = "보스 방 이동 실패";
        return false;
    }
    world.ForceClearRoom();
    const size_t heartsAfterClear = world.HeartPickups().size();
    for (int i = 0; i < 120; ++i) {
        world.Step({});
    }
    if (world.AliveEnemyCount() != 0 || world.HeartPickups().size() != heartsAfterClear) {
        reason = "강제 클리어 뒤 보스 방 컨트롤러가 적이나 보상을 더 만들었다";
        return false;
    }

    // 마지막 층 보스를 클리어해 승리한 뒤 층을 옮기면 런이 다시 진행 중이 된다
    if (!world.JumpToFloor(game::kMaxFloors) || !world.TeleportToRoom(findBossRoom())) {
        reason = "마지막 층 보스 방 이동 실패";
        return false;
    }
    world.ForceClearRoom();
    if (world.State() != game::RunState::Victory) {
        reason = "마지막 층 보스 강제 클리어가 승리로 이어지지 않았다";
        return false;
    }
    if (!world.JumpToFloor(1) || world.State() != game::RunState::Playing || world.FloorNumber() != 1) {
        reason = "승리 뒤 JumpToFloor 가 런 상태를 Playing 으로 되돌리지 않았다";
        return false;
    }
    return true;
}

// 한 틱 이동량이 반지름보다 커도 벽 앞 틈에서 멈추지 않고 벽에 닿을 때까지 간다
bool RunGameFastMoveTest(std::string& reason) {
    game::World world;
    std::string err;
    // 한 틱에 0.8칸 움직이는 속도. 서브스텝이 없으면 벽에서 0.8칸 안쪽 어딘가에서 멈춘다
    const float stepPerTick = 0.8f;
    const std::string combat = "{\"player\":{\"speed\":" +
                               std::to_string(stepPerTick * static_cast<float>(game::kTickRate)) + "}}";
    std::array<game::GameDataUnit, 1> units = {{{"combat.json", combat}}};
    if (!world.LoadRoomUnits(kHazardRooms, err) || !world.LoadDataUnits(units, err) ||
        !world.LoadScripts(std::filesystem::path(LOOM_TOPVIEW_DIR) / "Scripts", err)) {
        reason = "로드 실패: " + err;
        return false;
    }
    world.NewRun(1);
    const float radius = world.PlayerState().radius;
    // 왼쪽 벽 면은 x = 1. 서브스텝이 없으면 벽에서 (stepPerTick - 작은 여유) 떨어진 곳에서 멈추도록 출발점을 잡는다
    const float wallFace = 1.0f;
    const float startX = wallFace + radius + 0.75f + stepPerTick * 5.0f;
    world.SetPlayerPosition(startX, 7.5f);
    for (int i = 0; i < 20; ++i) {
        world.Step({-1.0f, 0.0f});
    }
    const float gap = world.PlayerState().x - radius - wallFace;
    if (gap < -0.001f || gap > radius * 0.5f + 0.001f) {
        reason = "고속 이동이 벽 앞에서 멈췄다(남은 틈 " + std::to_string(gap) + ")";
        return false;
    }
    return true;
}

}  // namespace

void RunGameDungeonTests(int& passed, int& failed) {
    RunTest("Game/dungeon_generator", TestGameDungeonGenerator, passed, failed);
    RunTest("Game/room_templates", TestGameRoomTemplates, passed, failed);
    RunTest("Game/room_transition", TestGameRoomTransition, passed, failed);
    RunTest("Game/room_encounter", TestGameRoomEncounter, passed, failed);
    RunTest("Game/spike_trap", TestGameSpikeTrap, passed, failed);
    RunTest("Game/run_lifecycle", TestGameRunLifecycle, passed, failed);
    RunTest("Game/encounter_and_coop", TestGameEncounterAndCoop, passed, failed);
    RunTest("Game/enemy_pathfinding", TestGameEnemyPathfinding, passed, failed);
    RunTest("Game/floor_progression", RunGameFloorProgressionTest, passed, failed);
    RunTest("Game/floor_hazards", RunGameFloorHazardsTest, passed, failed);
    RunTest("Game/floor2_3_enemies_and_bosses", RunGameFloor23EnemiesAndBossesTest, passed, failed);
    RunTest("Game/variable_room_sizes", RunGameVariableRoomSizesTest, passed, failed);
    RunTest("Game/damage_events_and_relics", RunGameDamageEventsAndRelicsTest, passed, failed);
    RunTest("Game/run_flow", RunGameRunFlowTest, passed, failed);
    RunTest("Game/fast_move", RunGameFastMoveTest, passed, failed);
}
