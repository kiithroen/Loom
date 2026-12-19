// 횡스크롤 샘플 헤드리스 테스트. 기대값은 Game/SideView/Tuning.h 의 튜닝 값으로 계산하고, 시간은 틱 수로 잰다.
// 튜닝 속도는 초당 값이라 한 틱 이동은 PerTick 으로 바꿔 계산한다. 몸통 위치는 가운데이고 모서리는 Left·Right·Top·Bottom 으로 구한다

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <iterator>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "Framework/HitShapes.h"
#include "Framework/SpriteAnim.h"
#include "Framework/WorldSpace.h"
#include "Game/SideView/AtlasLayout.h"
#include "Game/SideView/CharacterAnim.h"
#include "Game/SideView/Controls.h"
#include "Game/SideView/Tuning.h"
#include "Game/SideView/World.h"
#include "InputTestSupport.h"
#include "Loom/RuntimeTools.h"
#include "TestSupport.h"

namespace {

using framework::PerTick;
using sideview::Bottom;
using sideview::ChargeLevel;
using sideview::kTileSize;
using sideview::kTuning;
using sideview::Left;
using sideview::Right;
using sideview::Top;

// 20x10 평지. 플레이어는 왼쪽 바닥에서 시작한다
constexpr std::string_view kFlatRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.P................#\n"
    "####################\n";

// 가운데 발판 위 잡몹 하나와 바닥 잡몹 하나
constexpr std::string_view kPatrolRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.......w..........#\n"
    "#.....######.......#\n"
    "#.P..........w.....#\n"
    "####################\n";

// 60칸 너비. 잡몹 스폰 지점이 첫 화면 밖 오른쪽에 있다
constexpr std::string_view kWideRoom =
    "############################################################\n"
    "#..........................................................#\n"
    "#..........................................................#\n"
    "#..........................................................#\n"
    "#..........................................................#\n"
    "#..........................................................#\n"
    "#..........................................................#\n"
    "#..........................................................#\n"
    "#.P......................................w.................#\n"
    "############################################################\n";

// 바닥 잡몹 하나가 플레이어 오른쪽에 있다
constexpr std::string_view kShotRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.P.........w......#\n"
    "####################\n";

// 7번째 줄 6~11칸의 원웨이 발판(왼쪽 끝 5칸은 고체)과 그 위 잡몹, 플레이어 발 높이(8번째 줄 16칸)의 원웨이 한 칸
constexpr std::string_view kOneWayRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.......w..........#\n"
    "#....#======.......#\n"
    "#............P..=..#\n"
    "####################\n";

// 오른쪽 14칸부터 바닥에서 5칸 높이로 솟은 단. 한 번 뛰어서는 못 오르고 벽점프로 오른다. 단 위와 천장 사이는 벽점프로 넘을 만큼 띄운다
constexpr std::string_view kLedgeRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.............######\n"
    "#.............######\n"
    "#.............######\n"
    "#.............######\n"
    "#.P...........######\n"
    "####################\n";

// 왼쪽 위 선반에서 시작한다. 오른쪽으로 걸어 나가면 바닥까지 다섯 칸을 떨어진다
constexpr std::string_view kShelfRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#.P................#\n"
    "######.............#\n"
    "######.............#\n"
    "######.............#\n"
    "######.............#\n"
    "######.............#\n"
    "####################\n";

// 문으로 이어진 세 방 A(시작, 20칸) - B(40칸) - C(20칸). 문은 모두 5~8번째 줄이다. A·B 에 잡몹이 하나씩 있다
constexpr std::string_view kDoorRoomA =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................|\n"
    "#..................|\n"
    "#..................|\n"
    "#.P......w.........|\n"
    "####################\n"
    "\n"
    "right = B\n";
constexpr std::string_view kDoorRoomB =
    "########################################\n"
    "#......................................#\n"
    "#......................................#\n"
    "#......................................#\n"
    "#......................................#\n"
    "|......................................|\n"
    "|......................................|\n"
    "|......................................|\n"
    "|....w.................................|\n"
    "########################################\n"
    "\n"
    "left = A\n"
    "right = C\n";
constexpr std::string_view kDoorRoomC =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "|..................#\n"
    "|..................#\n"
    "|..................#\n"
    "|..................#\n"
    "####################\n"
    "\n"
    "left = B\n";
constexpr float kDoorTop = 5.0f * kTileSize;

std::vector<sideview::RoomSource> DoorRooms() {
    return {{"A", std::string(kDoorRoomA)}, {"B", std::string(kDoorRoomB)}, {"C", std::string(kDoorRoomC)}};
}

constexpr float kFloorTop = 9.0f * kTileSize;
constexpr float kRightWallLeft = 19.0f * kTileSize;
constexpr float kEps = 0.001f;
// 한계 틱. 기대 동작이 이 안에 끝나지 않으면 실패로 본다(자리 잡기 값)
constexpr int kTickLimit = 2000;
// 아무 일도 없어야 하는 동안 지켜보는 틱(자리 잡기 값)
constexpr int kStayTicks = 120;

fs::path SideviewAssets() { return fs::path(LOOM_SIDEVIEW_DIR) / "Assets"; }

// 샘플 스크립트와 캐릭터 시트에 방 하나. 시트를 읽어 두어야 스크립트의 WaitAnim 이 게임과 같은 틱을 기다린다
bool MakeWorld(sideview::World& world, std::string_view room, std::string& reason) {
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_SIDEVIEW_DIR) / "Scripts", err) || !world.LoadRoomText("test", room, err)) {
        reason = err;
        return false;
    }
    if (!world.LoadSprites(SideviewAssets(), err)) {
        reason = "캐릭터 시트를 읽지 못했다: " + err;
        return false;
    }
    return true;
}

// 몸통 왼쪽 위 모서리가 (left, top)에 오게 플레이어를 옮긴다. 검사 배치는 타일 면에 맞춘 모서리로 적는다
void PlacePlayer(sideview::World& world, float left, float top) {
    const sideview::Body& b = world.PlayerState().body;
    world.TeleportPlayer(framework::CenterFromMinEdge(left, b.w), framework::CenterFromMinEdge(top, b.h));
}

size_t LiveMobs(const sideview::World& world) {
    size_t n = 0;
    for (const sideview::Mob& mob : world.Mobs()) {
        (void)mob;
        n++;
    }
    return n;
}

sideview::Input Hold(int moveX, bool jump = false) { return {moveX, false, jump}; }
sideview::Input PressJump(int moveX = 0) { return {moveX, true, true}; }
sideview::Input PressDash(int moveX = 0) { return {moveX, false, false, false, true}; }
sideview::Input PressDownJump() { return {0, true, true, true}; }
sideview::Input PressShot(int moveX = 0) {
    sideview::Input in = Hold(moveX);
    in.shotPressed = true;
    in.shotHeld = true;
    return in;
}
sideview::Input HoldShot(int moveX = 0) {
    sideview::Input in = Hold(moveX);
    in.shotHeld = true;
    return in;
}

size_t ChargedShots(const sideview::World& world) {
    return static_cast<size_t>(std::count_if(world.Shots().begin(), world.Shots().end(),
                                             [](const sideview::Shot& s) { return s.charged; }));
}

// 끝까지 누른 점프가 오르는 높이 v^2/(2g). 틱 단위 적분 오차는 한 틱 이동(PerTick(jumpSpeed)) 안이다
constexpr float FullJumpRise() { return kTuning.jumpSpeed * kTuning.jumpSpeed / (2.0f * kTuning.gravity); }

// 착지할 때까지 돌리고 착지했는지 돌려준다
bool StepUntilGrounded(sideview::World& world, const sideview::Input& input) {
    for (int t = 0; t < kTickLimit; ++t) {
        world.Step(input);
        if (world.PlayerState().body.grounded) {
            return true;
        }
    }
    return false;
}

// 점프를 누르고 holdTicks 틱 동안 누른 채 있다가 떼어 착지까지 돌린다. 오른 높이를 돌려준다(-1 이면 착지 실패)
float JumpHeight(sideview::World& world, int holdTicks) {
    const float startY = world.PlayerState().body.y;
    float minY = startY;
    world.Step(PressJump());
    for (int t = 1; t < kTickLimit; ++t) {
        world.Step(Hold(0, t < holdTicks));
        minY = std::min(minY, world.PlayerState().body.y);
        if (world.PlayerState().body.grounded) {
            return startY - minY;
        }
    }
    return -1.0f;
}

bool RunPlayerLandsTest(std::string& reason) {
    sideview::World world;
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return false;
    }
    PlacePlayer(world, 5.0f * kTileSize, 2.0f * kTileSize);
    if (!StepUntilGrounded(world, Hold(0))) {
        reason = "바닥에 닿지 않았다";
        return false;
    }
    const sideview::Body& body = world.PlayerState().body;
    if (std::fabs(Bottom(body) - kFloorTop) > kEps || body.vy != 0.0f) {
        reason = "발이 바닥 윗면에 붙지 않았다";
        return false;
    }
    // 서 있는 동안에도 계속 바닥에 붙어 있다
    for (int t = 0; t < 30; ++t) {
        world.Step(Hold(0));
        if (!world.PlayerState().body.grounded || std::fabs(Bottom(body) - kFloorTop) > kEps) {
            reason = "서 있는 동안 바닥에서 떨어졌다";
            return false;
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunJumpHeightTest(std::string& reason) {
    sideview::World world;
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0))) {
        reason = "시작 바닥에 서지 않았다";
        return false;
    }
    const float floorY = world.PlayerState().body.y;
    // 끝까지 누르면 v^2/(2g) 만큼 오른다. 틱 단위 적분 오차는 한 틱 이동(PerTick(jumpSpeed)) 안이다
    const float full = JumpHeight(world, kTickLimit);
    const float expected = kTuning.jumpSpeed * kTuning.jumpSpeed / (2.0f * kTuning.gravity);
    if (full < 0.0f || std::fabs(full - expected) > PerTick(kTuning.jumpSpeed)) {
        reason = "끝까지 누른 점프 높이가 " + std::to_string(full) + " 로 기대 " + std::to_string(expected) + " 와 다르다";
        return false;
    }
    if (std::fabs(world.PlayerState().body.y - floorY) > kEps) {
        reason = "점프 뒤 같은 바닥에 내려오지 않았다";
        return false;
    }
    // 두 틱 만에 떼면 그때까지 오른 만큼(틱당 PerTick(jumpSpeed) 이하)에 끊은 속도로 오르는 높이를 더한 것보다 낮다
    world.Step(Hold(0));
    const int holdTicks = 2;
    const float hop = JumpHeight(world, holdTicks);
    const float hopLimit = holdTicks * PerTick(kTuning.jumpSpeed) +
                           kTuning.jumpCutSpeed * kTuning.jumpCutSpeed / (2.0f * kTuning.gravity) + PerTick(kTuning.jumpCutSpeed);
    if (hop < 0.0f || hop > hopLimit) {
        reason = "일찍 뗀 점프 높이 " + std::to_string(hop) + " 가 한도 " + std::to_string(hopLimit) + " 를 넘는다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunJumpBufferTest(std::string& reason) {
    sideview::World world;
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return false;
    }
    // 떨어지는 중 착지 직전에 누른 점프는 땅에 닿자마자 뛴다
    PlacePlayer(world, 5.0f * kTileSize, 3.0f * kTileSize);
    for (int t = 0; t < kTickLimit; ++t) {
        const sideview::Body& b = world.PlayerState().body;
        if (kFloorTop - Bottom(b) < PerTick(b.vy) * 2.0f) {
            break;
        }
        world.Step(Hold(0));
    }
    world.Step(PressJump());
    bool rose = false;
    for (int t = 0; t < 10; ++t) {
        world.Step(Hold(0, true));
        if (world.PlayerState().body.vy < 0.0f) {
            rose = true;
            break;
        }
    }
    if (!rose) {
        reason = "착지 직전에 누른 점프가 착지 뒤에 나가지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 코요테 시간: 걸어서 선반을 나간 뒤 잠깐은 공중에서도 뛰고, 그 시간이 지나면 못 뛴다. 시간 길이는 스크립트 상수라 옮겨 적지 않고
// 나간 뒤 기다린 틱을 늘려 가며 뛸 수 있는 구간이 앞쪽에 한 덩어리로 끝나는지 본다. 코요테 점프 뒤나 땅에서 뛴 뒤에는 다시 못 뛴다
bool RunCoyoteJumpTest(std::string& reason) {
    // 선반을 나간 틱 뒤 delay 틱을 더 걷고 점프를 누른다. 누른 틱에 뛰어오르면 1, 아니면 0, 누르기 전에 착지했으면 -1.
    // secondJump 에는 뛴 뒤 떼었다 다시 누른 점프가 또 뛰었는지를 넣는다
    auto tryJump = [&](int delay, bool& secondJump) -> int {
        secondJump = false;
        sideview::World world;
        if (!MakeWorld(world, kShelfRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return -1;
        }
        const sideview::Body& body = world.PlayerState().body;
        for (int t = 0; t < kTickLimit && body.grounded; ++t) {
            world.Step(Hold(1));
        }
        for (int i = 0; i < delay && !body.grounded; ++i) {
            world.Step(Hold(1));
        }
        if (body.grounded) {
            return -1;
        }
        world.Step(PressJump(1));
        if (body.vy >= 0.0f) {
            return 0;
        }
        world.Step(Hold(1));
        const float vyBefore = body.vy;
        world.Step(PressJump(1));
        secondJump = body.vy < vyBefore;
        return 1;
    };
    // 나간 바로 다음 틱은 땅 상태가 아직 점프를 받는다. 그 뒤로도 뛸 수 있어야 코요테 시간이다
    bool second = false;
    if (tryJump(1, second) != 1) {
        reason = reason.empty() ? "선반을 나간 뒤 한 틱 지나 누른 점프가 나가지 않았다" : reason;
        return false;
    }
    if (second) {
        reason = "코요테 점프 뒤에 다시 누른 점프가 또 뛰었다";
        return false;
    }
    int expired = -1;
    for (int delay = 2; delay < kTickLimit; ++delay) {
        const int result = tryJump(delay, second);
        if (result < 0) {
            break;
        }
        if (result == 1 && expired >= 0) {
            reason = "코요테 시간이 지난 뒤(" + std::to_string(expired) + "틱) " + std::to_string(delay) + "틱에 다시 뛰었다";
            return false;
        }
        if (result == 1 && second) {
            reason = "코요테 점프 뒤에 다시 누른 점프가 또 뛰었다";
            return false;
        }
        if (result == 0 && expired < 0) {
            expired = delay;
        }
    }
    if (expired < 0) {
        reason = "착지할 때까지 코요테 시간이 끝나지 않았다";
        return false;
    }
    // 땅에서 뛰어 떠났으면 코요테 시간이 없다
    sideview::World world;
    if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
        reason = reason.empty() ? "시작 바닥에 서지 않았다" : reason;
        return false;
    }
    const sideview::Body& body = world.PlayerState().body;
    world.Step(PressJump());
    world.Step(Hold(0));
    const float vyBefore = body.vy;
    world.Step(PressJump());
    if (body.vy < vyBefore) {
        reason = "땅에서 뛴 뒤 공중에서 다시 누른 점프가 또 뛰었다";
        return false;
    }
    // 공중 스폰 첫 틱에는 코요테 시간이 없다
    {
        sideview::World airWorld;
        constexpr std::string_view kAirSpawnRoom =
            "####################\n"
            "#..P...............#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "####################\n";
        if (!MakeWorld(airWorld, kAirSpawnRoom, reason)) {
            return false;
        }
        airWorld.Step(Hold(0));
        const float vyAir = airWorld.PlayerState().body.vy;
        airWorld.Step(PressJump());
        if (airWorld.PlayerState().body.vy < vyAir) {
            reason = "공중 스폰 직후 코요테 점프가 뛰었다";
            return false;
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunWallStopsRunTest(std::string& reason) {
    sideview::World world;
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return false;
    }
    const float wallLeft = 19.0f * kTileSize;
    const sideview::Body& body = world.PlayerState().body;
    const int ticks = static_cast<int>(std::ceil((wallLeft - Left(body)) / PerTick(kTuning.runSpeed))) + 10;
    for (int t = 0; t < ticks; ++t) {
        world.Step(Hold(1));
        if (Right(body) > wallLeft + kEps) {
            reason = "몸통이 벽을 파고들었다";
            return false;
        }
    }
    if (std::fabs(Right(body) - wallLeft) > kEps || body.vx != 0.0f || body.facing != 1) {
        reason = "벽에 붙어 멈추지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunWalkerPatrolTest(std::string& reason) {
    sideview::World world;
    if (!MakeWorld(world, kPatrolRoom, reason)) {
        return false;
    }
    if (LiveMobs(world) != 2) {
        reason = "화면 안 스폰 지점 두 곳에서 잡몹이 나오지 않았다";
        return false;
    }
    // 처음 Step 들로 내려앉힌 뒤의 높이를 기준으로, 발판 잡몹은 떨어지지 않고 바닥 잡몹은 벽을 파고들지 않으며 둘 다 여러 번 돈다
    const float platformLeft = 6.0f * kTileSize;
    const float platformRight = 12.0f * kTileSize;
    int turns[2] = {0, 0};
    int lastFacing[2] = {0, 0};
    float restY[2] = {-1.0f, -1.0f};
    for (int t = 0; t < kTickLimit; ++t) {
        world.Step(Hold(0));
        size_t i = 0;
        for (const sideview::Mob& mob : world.Mobs()) {
            const sideview::Body& b = mob.body;
            if (b.grounded && restY[i] < 0.0f) {
                restY[i] = b.y;
                lastFacing[i] = b.facing;
            }
            if (restY[i] >= 0.0f) {
                if (std::fabs(b.y - restY[i]) > kEps) {
                    reason = "잡몹이 순찰 중에 떨어졌다";
                    return false;
                }
                if (b.facing != lastFacing[i]) {
                    turns[i]++;
                    lastFacing[i] = b.facing;
                }
            }
            if (i == 0) {
                if (b.x < platformLeft || b.x > platformRight) {
                    reason = "발판 잡몹이 발판 밖으로 나갔다";
                    return false;
                }
            } else if (Left(b) < kTileSize - kEps || Right(b) > 19.0f * kTileSize + kEps) {
                reason = "바닥 잡몹이 벽을 파고들었다";
                return false;
            }
            i++;
        }
    }
    if (turns[0] < 2 || turns[1] < 2) {
        reason = "잡몹이 낭떠러지·벽에서 돌지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 부하 시험 스폰용 방. 바닥, 고체 덩어리 위, 원웨이 위에 설 칸이 있다
constexpr std::string_view kStressRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.....====.........#\n"
    "#..................#\n"
    "#..................#\n"
    "#..........###.....#\n"
    "#.P........###.....#\n"
    "####################\n";

// 몸통이 고체·원웨이 칸과 겹치지 않고, 발밑이 칸 윗면에 붙어 있으며 그 아래 칸이 고체·원웨이인지
bool StandsClear(const sideview::Room& room, const sideview::Body& b) {
    const int tx0 = static_cast<int>(std::floor(Left(b) / kTileSize));
    const int tx1 = static_cast<int>(std::floor((Right(b) - kEps) / kTileSize));
    const int ty0 = static_cast<int>(std::floor(Top(b) / kTileSize));
    const int ty1 = static_cast<int>(std::floor((Bottom(b) - kEps) / kTileSize));
    for (int ty = ty0; ty <= ty1; ++ty) {
        for (int tx = tx0; tx <= tx1; ++tx) {
            if (room.IsSolid(tx, ty) || room.IsOneWay(tx, ty)) {
                return false;
            }
        }
    }
    const float bottom = Bottom(b);
    const int below = static_cast<int>(std::lround(bottom / kTileSize));
    if (std::fabs(bottom - static_cast<float>(below * kTileSize)) > kEps) {
        return false;
    }
    for (int tx = tx0; tx <= tx1; ++tx) {
        if (room.IsSolid(tx, below) || room.IsOneWay(tx, below)) {
            return true;
        }
    }
    return false;
}

bool RunStressSpawnTest(std::string& reason) {
    sideview::World world;
    if (!MakeWorld(world, kStressRoom, reason)) {
        return false;
    }
    world.Step(Hold(0));
    // 설 칸을 몇 바퀴 돌 만큼 띄운다(자리 잡기 값)
    constexpr int kCount = 70;
    const int spawned = world.SpawnStressMobs(kCount);
    if (spawned != kCount || LiveMobs(world) != static_cast<size_t>(kCount)) {
        reason = "부하 시험 잡몹이 " + std::to_string(kCount) + " 마리 나오지 않았다: " + std::to_string(spawned);
        return false;
    }
    const sideview::Room& room = world.CurrentRoom();
    for (const sideview::Mob& mob : world.Mobs()) {
        if (!mob.stress || mob.spawnPoint >= 0 || !StandsClear(room, mob.body)) {
            reason = "부하 시험 잡몹이 설 칸이 아닌 곳에 나왔거나 스폰 지점에 묶였다";
            return false;
        }
    }
    // Walker 스크립트로 걸으며 화면 안에 남는다(자리 잡기 값)
    for (int t = 0; t < 20; ++t) {
        world.Step(Hold(0));
    }
    if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
        return false;
    }
    if (LiveMobs(world) != static_cast<size_t>(kCount)) {
        reason = "부하 시험 잡몹이 걷는 동안 사라졌다";
        return false;
    }
    for (const sideview::Mob& mob : world.Mobs()) {
        if (mob.walkSpeed <= 0.0f || !StandsClear(room, mob.body)) {
            reason = "부하 시험 잡몹이 Walker 처럼 걷지 않거나 발판에서 벗어났다";
            return false;
        }
    }
    return true;
}

bool RunOffscreenCullTest(std::string& reason) {
    sideview::World world;
    if (!MakeWorld(world, kWideRoom, reason)) {
        return false;
    }
    if (LiveMobs(world) != 0) {
        reason = "화면 밖 스폰 지점에서 잡몹이 미리 나왔다";
        return false;
    }
    const float standY = kFloorTop - kTuning.playerHeight;
    const float spawnX = 41.5f * kTileSize;
    // 스폰 지점이 화면 범위에 들어오면 하나 나오고, 범위 안에 머무는 동안 더 나오지 않는다
    PlacePlayer(world, spawnX - 4.0f * kTileSize, standY);
    world.Step(Hold(0));
    for (int t = 0; t < 30; ++t) {
        world.Step(Hold(0));
    }
    if (LiveMobs(world) != 1 || world.Mobs().Size() != 1) {
        reason = "스폰 지점이 화면에 들어왔는데 잡몹이 하나 나오지 않았다";
        return false;
    }
    // 카메라가 왼쪽 끝으로 돌아가면 범위 밖 잡몹을 지우고 빈 칸을 걷어 낸다
    PlacePlayer(world, 2.0f * kTileSize, standY);
    world.Step(Hold(0));
    const float viewRight = static_cast<float>(world.CameraX() + sideview::kVirtualWidth) + kTuning.cullMargin;
    if (spawnX - kTuning.mobWidth <= viewRight) {
        reason = "검사 배치가 틀렸다: 돌아온 화면 범위에 잡몹이 남는다";
        return false;
    }
    if (LiveMobs(world) != 0 || world.Mobs().Size() != 0) {
        reason = "화면 밖으로 나간 잡몹이 지워지지 않았거나 칸이 남았다";
        return false;
    }
    // 다시 다가가면 같은 스폰 지점에서 되살아난다
    PlacePlayer(world, spawnX - 4.0f * kTileSize, standY);
    world.Step(Hold(0));
    if (LiveMobs(world) != 1) {
        reason = "스폰 지점에 다시 다가갔는데 잡몹이 되살아나지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunReloadKeepsPlayerTest(std::string& reason) {
    sideview::World world;
    if (!MakeWorld(world, kPatrolRoom, reason)) {
        return false;
    }
    for (int t = 0; t < 40; ++t) {
        world.Step(Hold(1));
    }
    const float x = world.PlayerState().body.x;
    std::string err;
    if (!world.ReloadScripts(fs::path(LOOM_SIDEVIEW_DIR) / "Scripts", err)) {
        reason = "다시 불러오기 실패: " + err;
        return false;
    }
    // 새 스케줄러 번호로 플레이어·잡몹을 다시 찾을 수 있고, 플레이어 위치는 그대로다
    if (world.PlayerState().body.x != x || world.PlayerState().instance < 0 || LiveMobs(world) != 2) {
        reason = "다시 불러온 뒤 플레이어 위치나 인스턴스가 어긋났다";
        return false;
    }
    for (const sideview::Mob& mob : world.Mobs()) {
        if (world.Mobs().Find(mob.instance) != &mob) {
            reason = "다시 불러온 잡몹을 번호로 찾지 못했다";
            return false;
        }
    }
    const float jumpFrom = world.PlayerState().body.y;
    world.Step(PressJump());
    world.Step(Hold(0, true));
    if (world.PlayerState().body.y >= jumpFrom) {
        reason = "다시 불러온 플레이어 스크립트가 점프를 받지 않는다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunOneWayPlatformTest(std::string& reason) {
    sideview::World world;
    if (!MakeWorld(world, kOneWayRoom, reason)) {
        return false;
    }
    const sideview::Body& body = world.PlayerState().body;
    const float standY = kFloorTop - kTuning.playerHeight;
    if (!StepUntilGrounded(world, Hold(0))) {
        reason = "시작 바닥에 서지 않았다";
        return false;
    }
    // 발 높이의 원웨이 칸은 옆으로 지나가고, 지나는 동안 바닥에 그대로 붙어 있다
    const float pastX = 17.0f * kTileSize;
    for (int t = 0; t < kTickLimit && Left(body) < pastX; ++t) {
        world.Step(Hold(1));
        if (std::fabs(Top(body) - standY) > kEps) {
            reason = "발 높이 원웨이를 지나며 바닥에서 떠났다";
            return false;
        }
    }
    if (Left(body) < pastX) {
        reason = "발 높이 원웨이에 옆으로 막혔다";
        return false;
    }

    // 발판 아래에서 뛰면 발판을 지나 올라가 그 위에 내려선다
    const float platformTop = 7.0f * kTileSize;
    if (kFloorTop - platformTop + PerTick(kTuning.jumpSpeed) >= FullJumpRise()) {
        reason = "검사 배치가 틀렸다: 끝까지 뛰어도 발판 위로 못 오른다";
        return false;
    }
    PlacePlayer(world, 8.0f * kTileSize, standY);
    for (int t = 0; t < 3; ++t) {
        world.Step(Hold(0));
    }
    world.Step(PressJump());
    if (!StepUntilGrounded(world, Hold(0, true)) || std::fabs(Bottom(body) - platformTop) > kEps) {
        reason = "아래에서 뛰어 원웨이 발판 위에 서지 않았다";
        return false;
    }
    for (int t = 0; t < 30; ++t) {
        world.Step(Hold(0));
        if (!body.grounded || std::fabs(Bottom(body) - platformTop) > kEps) {
            reason = "원웨이 발판 위에 서 있는 동안 빠졌다";
            return false;
        }
    }

    // 아래를 누른 채 뛰면 뛰지 않고 발판 아래 바닥까지 떨어진다
    world.Step(PressDownJump());
    bool rose = body.vy < 0.0f;
    bool landed = false;
    for (int t = 0; t < kTickLimit && !landed; ++t) {
        world.Step(Hold(0));
        rose = rose || body.vy < 0.0f;
        landed = body.grounded;
    }
    if (rose || !landed || std::fabs(Bottom(body) - kFloorTop) > kEps) {
        reason = "아래+점프로 원웨이 발판 아래 바닥에 내려가지 않았다";
        return false;
    }
    // 고체 바닥에서는 아래+점프가 그냥 점프다
    for (int t = 0; t < 3; ++t) {
        world.Step(Hold(0));
    }
    world.Step(PressDownJump());
    if (body.vy >= 0.0f) {
        reason = "고체 바닥에서 아래+점프가 점프가 되지 않았다";
        return false;
    }
    // 발이 원웨이와 고체에 걸쳐 있어도 아래+점프는 그냥 점프다
    PlacePlayer(world, 6.0f * kTileSize - kTuning.playerWidth * 0.5f, platformTop - kTuning.playerHeight);
    for (int t = 0; t < 3; ++t) {
        world.Step(Hold(0));
    }
    world.Step(PressDownJump());
    if (body.vy >= 0.0f) {
        reason = "원웨이와 고체에 걸쳐 선 채 아래+점프가 점프가 되지 않았다";
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0))) {
        reason = "걸쳐 선 자리에서 뛴 뒤 내려오지 않았다";
        return false;
    }

    // 발판 위 잡몹은 빠지지 않고 발판(끝의 고체 칸까지) 양 끝까지 가서 돈다
    const float platformLeft = 5.0f * kTileSize;
    const float platformRight = 12.0f * kTileSize;
    float restY = -1.0f;
    float minCenter = platformRight;
    float maxCenter = platformLeft;
    int turns = 0;
    int lastFacing = 0;
    for (int t = 0; t < kTickLimit; ++t) {
        world.Step(Hold(0));
        if (LiveMobs(world) != 1) {
            reason = "발판 잡몹이 하나가 아니다";
            return false;
        }
        const sideview::Body& mb = world.Mobs()[0].body;
        if (restY < 0.0f) {
            restY = mb.y;
            lastFacing = mb.facing;
        }
        if (std::fabs(mb.y - restY) > kEps || std::fabs(Bottom(mb) - platformTop) > kEps) {
            reason = "잡몹이 원웨이 발판에서 빠졌다";
            return false;
        }
        minCenter = std::min(minCenter, mb.x);
        maxCenter = std::max(maxCenter, mb.x);
        if (mb.facing != lastFacing) {
            turns++;
            lastFacing = mb.facing;
        }
    }
    const float reach = kTuning.mobWidth * 0.5f + kTileSize * 0.5f;
    if (turns < 2 || minCenter > platformLeft + reach || maxCenter < platformRight - reach) {
        reason = "발판 잡몹이 양 끝까지 순찰하지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 바닥 가운데의 두 칸 높이 언덕. 8~9칸이 오르막, 10~11칸이 꼭대기(7번째 줄 윗면), 12~13칸이 내리막이다
constexpr std::string_view kSlopeRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#......../##\\......#\n"
    "#.P...../####\\.....#\n"
    "####################\n";
constexpr float kHillLeft = 8.0f * kTileSize;
constexpr float kHillRight = 14.0f * kTileSize;
constexpr float kHillTop = 7.0f * kTileSize;

// 완만한 경사(2:1)로 오르내리는 두 칸 높이 언덕. 왼쪽은 6~8칸 아래 단(가운데 7칸이 반칸 블록 쉼터)과 9~10칸 위 단, 11~12칸이 꼭대기
// (7번째 줄 윗면), 오른쪽은 13~14칸 위 단과 15~16칸 아래 단이다
constexpr std::string_view kGentleSlopeRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#........rR##Ll....#\n"
    "#.P...r_R######Ll..#\n"
    "####################\n";
constexpr float kGentleHillLeft = 6.0f * kTileSize;
constexpr float kGentleHillRight = 17.0f * kTileSize;

// 언덕 위에 잡몹 하나. 플레이어는 위쪽 왼쪽 단 위에 있어 잡몹과 닿지 않는다
constexpr std::string_view kSlopeWalkerRoom =
    "####################\n"
    "#..................#\n"
    "#.P................#\n"
    "####...............#\n"
    "#..................#\n"
    "#..................#\n"
    "#..........w.......#\n"
    "#......../##\\......#\n"
    "#......./####\\.....#\n"
    "####################\n";

// 플레이어가 언덕을 달려 넘는다. 언덕 위에서는 오르막·내리막 모두 바닥에서 떨어지지 않고, 한 틱의 높이 변화는 가로 이동 × 기울기를
// 넘지 않으며, 꼭대기 윗면까지 오른 뒤 반대편 바닥으로 내려간다
bool RunHillCrossing(sideview::World& world, float hillLeft, float hillRight, float grade, std::string& reason) {
    if (!StepUntilGrounded(world, Hold(0))) {
        reason = "플레이어가 착지하지 않았다";
        return false;
    }
    for (const int side : {1, -1}) {
        const char* way = side > 0 ? "오른쪽으로" : "왼쪽으로";
        float peak = kFloorTop;
        bool crossed = false;
        for (int t = 0; t < kTickLimit && !crossed; ++t) {
            const sideview::Body before = world.PlayerState().body;
            world.Step(Hold(side));
            const sideview::Body& b = world.PlayerState().body;
            const bool onHill = Right(before) > hillLeft && Left(before) < hillRight;
            if (onHill && !b.grounded) {
                reason = std::string(way) + " 언덕을 넘다 바닥에서 떨어졌다: x " + std::to_string(b.x);
                return false;
            }
            if (std::fabs(Bottom(b) - Bottom(before)) > std::fabs(b.x - before.x) * grade + kEps) {
                reason = std::string(way) + " 언덕을 넘다 발이 가로 이동 × 기울기보다 크게 오르내렸다: x " + std::to_string(b.x);
                return false;
            }
            peak = std::min(peak, Bottom(b));
            crossed = side > 0 ? Left(b) > hillRight : Right(b) < hillLeft;
        }
        if (!crossed || std::fabs(peak - kHillTop) > kEps || std::fabs(Bottom(world.PlayerState().body) - kFloorTop) > kEps) {
            reason = std::string(way) + " 언덕을 넘지 못했거나 꼭대기·바닥 높이가 틀렸다: 꼭대기 발 " + std::to_string(peak);
            return false;
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunSlopeRunTest(std::string& reason) {
    sideview::World world;
    if (!MakeWorld(world, kSlopeRoom, reason)) {
        return false;
    }
    const sideview::Room& room = world.CurrentRoom();
    if (room.ShapeAt(8, 8) != framework::TileShape::SlopeUpRight || room.ShapeAt(13, 8) != framework::TileShape::SlopeUpLeft ||
        room.IsSolid(9, 7) || room.IsSolid(12, 7)) {
        reason = "방 텍스트의 경사 글자를 경사 칸으로 읽지 않았다";
        return false;
    }
    return RunHillCrossing(world, kHillLeft, kHillRight, 1.0f, reason);
}

bool RunGentleSlopeRunTest(std::string& reason) {
    // 완만한 경사와 반칸 블록 쉼터로 이은 언덕도 같은 방식으로 넘고, 한 틱의 높이 변화는 가로 이동의 절반을 넘지 않는다
    sideview::World world;
    if (!MakeWorld(world, kGentleSlopeRoom, reason)) {
        return false;
    }
    const sideview::Room& room = world.CurrentRoom();
    using framework::TileShape;
    if (room.ShapeAt(6, 8) != TileShape::GentleUpRightLow || room.ShapeAt(7, 8) != TileShape::HalfBlock ||
        room.ShapeAt(8, 8) != TileShape::GentleUpRightHigh || room.ShapeAt(13, 7) != TileShape::GentleUpLeftHigh ||
        room.ShapeAt(14, 7) != TileShape::GentleUpLeftLow) {
        reason = "방 텍스트의 완만한 경사·반칸 블록 글자를 그 모양으로 읽지 않았다";
        return false;
    }
    return RunHillCrossing(world, kGentleHillLeft, kGentleHillRight, 0.5f, reason);
}

// 땅에 선 몸통의 그린 발(World::DrawnFootY)이 그린 x 아래 바닥에서 반 픽셀 안이고, 같은 그린 x 에서는 늘 같은 높이인지 본다
// (drawn 에 그린 x 별 발 높이를 모은다). 발 가운데가 경사에 섰으면 onSlope 를 센다
bool DrawnFeetOnGround(const sideview::World& world, const sideview::Body& b, const char* who, std::map<int, int>& drawn, int& onSlope,
                       std::string& reason) {
    if (!b.grounded) {
        return true;
    }
    const framework::TileGrid grid = world.CurrentRoom().Grid();
    const float drawnX = static_cast<float>(framework::SnapToPixel(b.x));
    float ground = 0.0f;
    if (!framework::FindFloorUnder(grid, drawnX - 0.001f, drawnX + 0.001f, Bottom(b) - 2.0f, Bottom(b) + 2.0f, ground)) {
        reason = std::string(who) + ": 그린 x " + std::to_string(drawnX) + " 아래에 바닥이 없다";
        return false;
    }
    if (framework::StandingOnSlope(grid, b.x, b.y, b.w, b.h)) {
        onSlope++;
    }
    const int foot = world.DrawnFootY(b);
    if (std::fabs(static_cast<float>(foot) - ground) > 0.5f + 0.01f) {
        reason = std::string(who) + ": x " + std::to_string(b.x) + " 에서 그린 발 " + std::to_string(foot) + " 이 그린 x 아래 바닥 " +
                 std::to_string(ground) + " 에서 반 픽셀보다 멀다";
        return false;
    }
    const auto [it, added] = drawn.emplace(framework::SnapToPixel(b.x), foot);
    if (!added && it->second != foot) {
        reason = std::string(who) + ": 그린 x " + std::to_string(it->first) + " 에서 그린 발이 " + std::to_string(it->second) + " 와 " +
                 std::to_string(foot) + " 로 다르다";
        return false;
    }
    return true;
}

bool RunSlopeDrawnFeetTest(std::string& reason) {
    // 경사를 오르내리는 플레이어와 잡몹의 그린 발은 늘 그린 x 아래 바닥에 붙고 그린 x 로만 정해진다. x·y 를 따로 반올림하면 두 축이
    // 다른 틱에 움직여 발이 한 틱 걸러 1픽셀씩 뜬다(떨림)
    for (const std::string_view room : {kSlopeRoom, kGentleSlopeRoom}) {
        sideview::World world;
        if (!MakeWorld(world, room, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        int onSlope = 0;
        std::map<int, int> drawn;
        for (int t = 0; t < kTickLimit; ++t) {
            world.Step(Hold(t < kTickLimit / 2 ? 1 : -1));
            if (!DrawnFeetOnGround(world, world.PlayerState().body, "플레이어", drawn, onSlope, reason)) {
                return false;
            }
        }
        if (onSlope == 0) {
            reason = "플레이어가 경사에 서지 않았다";
            return false;
        }
    }
    sideview::World world;
    if (!MakeWorld(world, kSlopeWalkerRoom, reason)) {
        return false;
    }
    int onSlope = 0;
    std::map<int, int> drawn;
    for (int t = 0; t < kTickLimit; ++t) {
        world.Step(Hold(0));
        for (const sideview::Mob& m : world.Mobs()) {
            if (!DrawnFeetOnGround(world, m.body, "잡몹", drawn, onSlope, reason)) {
                return false;
            }
        }
    }
    if (onSlope == 0) {
        reason = "잡몹이 경사에 서지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunWalkerSlopeTest(std::string& reason) {
    // 언덕 위 잡몹은 내리막을 낭떠러지로 보지 않고 내려가며, 처음 도는 곳은 벽이고, 돈 뒤 언덕을 다시 넘어 반대편 바닥까지 간다. 그동안 바닥에서 떨어지지 않는다
    sideview::World world;
    if (!MakeWorld(world, kSlopeWalkerRoom, reason)) {
        return false;
    }
    bool landed = false;
    int turns = 0;
    int facing = 0;
    bool turnedAtRight = false;
    for (int t = 0; t < kTickLimit; ++t) {
        world.Step(Hold(0));
        const sideview::Mob* mob = nullptr;
        for (const sideview::Mob& m : world.Mobs()) {
            mob = &m;
        }
        if (!mob) {
            reason = "잡몹이 없다";
            return false;
        }
        const sideview::Body& b = mob->body;
        if (!landed) {
            landed = b.grounded;
            facing = b.facing;
            continue;
        }
        if (!b.grounded) {
            reason = "잡몹이 언덕을 걷다 바닥에서 떨어졌다: x " + std::to_string(b.x);
            return false;
        }
        if (b.facing != facing) {
            facing = b.facing;
            turns++;
            // 벽 1픽셀 앞에서 막힌 것으로 보고 돈다(BlockedAhead)
            const bool atWall = facing < 0 ? Right(b) > kRightWallLeft - 2.0f : Left(b) < kTileSize + 2.0f;
            if (turns == 1 && !atWall) {
                reason = "잡몹이 벽이 아닌 곳에서 돌았다: x " + std::to_string(b.x);
                return false;
            }
            turnedAtRight = facing < 0;
        }
        if (turns == 1 && (turnedAtRight ? Right(b) < kHillLeft : Left(b) > kHillRight)) {
            return NoRuntimeErrors(world.RuntimeErrors(), reason);
        }
        if (turns > 1) {
            reason = "잡몹이 언덕을 다시 넘기 전에 또 돌았다: x " + std::to_string(b.x);
            return false;
        }
    }
    reason = "잡몹이 언덕을 오가지 못했다";
    return false;
}

bool RunWallSlideJumpTest(std::string& reason) {
    sideview::World world;
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return false;
    }
    if (kTuning.wallSlideSpeed >= kTuning.maxFallSpeed) {
        reason = "검사가 의미 없다: 벽 미끄럼 한도가 최대 낙하 속도보다 작지 않다";
        return false;
    }
    const sideview::Body& body = world.PlayerState().body;
    // 공중에서 오른쪽 벽에 붙어 벽 쪽으로 누르면 몇 틱 안에 미끄럼이 켜지고, 그 뒤 낙하 속도가 한도를 넘지 않는다
    PlacePlayer(world, kRightWallLeft - kTuning.playerWidth, 2.0f * kTileSize);
    for (int t = 0; t < 3; ++t) {
        world.Step(Hold(1));
    }
    if (!world.PlayerState().wallSliding) {
        reason = "공중에서 벽 쪽으로 눌렀는데 벽 미끄럼이 켜지지 않았다";
        return false;
    }
    for (int t = 0; t < 30; ++t) {
        world.Step(Hold(1));
        if (body.grounded) {
            reason = "검사 배치가 틀렸다: 미끄럼 중에 바닥에 닿았다";
            return false;
        }
        if (body.vy > kTuning.wallSlideSpeed + kEps || std::fabs(Right(body) - kRightWallLeft) > kEps) {
            reason = "벽 미끄럼 중 낙하 속도가 한도를 넘었거나 벽에서 떨어졌다";
            return false;
        }
    }

    // 뛰면 벽 반대쪽으로 차고 오르고, wallKickTicks 틱 동안은 벽 쪽 입력을 무시하고 runSpeed 로 밀려난다
    const float x0 = body.x;
    world.Step(PressJump(1));
    if (std::fabs(body.vy - (PerTick(kTuning.gravity) - kTuning.wallJumpSpeed)) > kEps || body.facing != -1 ||
        world.PlayerState().wallSliding) {
        reason = "벽점프가 벽 반대쪽으로 차고 오르지 않았다";
        return false;
    }
    for (int t = 1; t < kTuning.wallKickTicks; ++t) {
        world.Step(Hold(1, true));
    }
    if (std::fabs(body.x - (x0 - kTuning.wallKickTicks * PerTick(kTuning.runSpeed))) > kEps) {
        reason = "벽점프 밀림 거리가 wallKickTicks 틱 동안 runSpeed 로 간 거리와 다르다";
        return false;
    }
    world.Step(Hold(1, true));
    if (std::fabs(body.x - (x0 - (kTuning.wallKickTicks - 1) * PerTick(kTuning.runSpeed))) > kEps) {
        reason = "밀림이 끝난 뒤 입력대로 달리지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunWallClimbTest(std::string& reason) {
    sideview::World world;
    if (!MakeWorld(world, kLedgeRoom, reason)) {
        return false;
    }
    const float ledgeTop = 4.0f * kTileSize;
    const float wallLeft = 14.0f * kTileSize;
    if (kFloorTop - ledgeTop <= FullJumpRise() + PerTick(kTuning.jumpSpeed)) {
        reason = "검사 배치가 틀렸다: 한 번 뛰어서 단에 오를 수 있다";
        return false;
    }
    // 벽 쪽으로 계속 누르고 벽에 붙어 있을 때마다 점프를 누르면 벽점프를 되풀이해 단 위에 오른다
    const sideview::Body& body = world.PlayerState().body;
    for (int t = 0; t < kTickLimit; ++t) {
        const bool touching = Right(body) >= wallLeft - kEps;
        world.Step({1, touching, true});
        if (body.grounded && std::fabs(Bottom(body) - ledgeTop) < kEps) {
            return NoRuntimeErrors(world.RuntimeErrors(), reason);
        }
    }
    reason = "벽점프를 되풀이해 단 위에 오르지 못했다";
    return false;
}

bool RunDashTest(std::string& reason) {
    sideview::World world;
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return false;
    }
    const sideview::Body& body = world.PlayerState().body;
    const float standY = kFloorTop - kTuning.playerHeight;
    auto settle = [&](float left) {
        PlacePlayer(world, left, standY);
        for (int t = 0; t < 3; ++t) {
            world.Step(Hold(0));
        }
    };
    settle(2.0f * kTileSize);
    const float x0 = body.x;
    const float dashDistance = PerTick(kTuning.dashSpeed) * static_cast<float>(kTuning.dashTicks);
    if (Right(body) + dashDistance >= kRightWallLeft) {
        reason = "검사 배치가 틀렸다: 대시가 벽에 닿는다";
        return false;
    }
    // 누른 틱부터 dashTicks 틱 동안 바라보는 쪽(처음은 오른쪽)으로 dashSpeed 로 달리고, 그동안 반대 입력을 무시한다
    world.Step(PressDash());
    for (int t = 1; t < kTuning.dashTicks; ++t) {
        world.Step(Hold(-1));
    }
    if (std::fabs(body.x - (x0 + dashDistance)) > kEps || std::fabs(Top(body) - standY) > kEps) {
        reason = "대시 거리가 dashTicks 틱 동안 dashSpeed 로 간 거리와 다르다";
        return false;
    }
    world.Step(Hold(-1));
    if (std::fabs(body.x - (x0 + dashDistance - PerTick(kTuning.runSpeed))) > kEps) {
        reason = "대시가 끝난 뒤 달리기로 돌아오지 않았다";
        return false;
    }

    // 벽에 막힌 대시는 남은 틱을 버린다
    settle(kRightWallLeft - kTuning.playerWidth - PerTick(kTuning.dashSpeed) * 2.5f);
    world.Step(PressDash(1));
    for (int t = 0; t < 3; ++t) {
        world.Step(Hold(0));
    }
    if (world.PlayerState().dashTicks != 0 || std::fabs(Right(body) - kRightWallLeft) > kEps) {
        reason = "벽에 막힌 대시가 끝나지 않았다";
        return false;
    }

    // 대시 중에 뛰면 착지할 때까지 공중 좌우 속도가 dashSpeed 이고, 착지한 다음 틱부터 runSpeed 다
    settle(2.0f * kTileSize);
    world.Step(PressDash(1));
    world.Step(Hold(1));
    float lastX = body.x;
    world.Step(PressJump(1));
    bool landed = false;
    for (int t = 0; t < kTickLimit && !landed; ++t) {
        if (std::fabs(body.x - lastX - PerTick(kTuning.dashSpeed)) > kEps) {
            reason = "대시 점프의 공중 좌우 속도가 dashSpeed 가 아니다";
            return false;
        }
        lastX = body.x;
        world.Step(Hold(1, true));
        landed = body.grounded;
    }
    if (!landed || Right(body) >= kRightWallLeft - kEps) {
        reason = "검사 배치가 틀렸다: 대시 점프가 벽 앞에서 내려오지 않았다";
        return false;
    }
    lastX = body.x;
    world.Step(Hold(1));
    if (std::fabs(body.x - lastX - PerTick(kTuning.runSpeed)) > kEps) {
        reason = "대시 점프 착지 뒤 달리기 속도로 돌아오지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

sideview::TransitionPhase Phase(const sideview::World& world) { return world.CurrentTransition().phase; }

// 문 쪽으로 누른 채 전환이 시작될 때까지 돌린다
bool StepUntilTransition(sideview::World& world, int moveX) {
    for (int t = 0; t < kTickLimit; ++t) {
        world.Step(Hold(moveX));
        if (Phase(world) != sideview::TransitionPhase::None) {
            return true;
        }
    }
    return false;
}

// 전환 하나를 끝까지 확인한다. 열림 doorTicks → 스크롤 scrollTicks → 닫힘 doorTicks 틱이고, 그동안 플레이어 y 와 입력 이벤트는 그대로 버린다.
// 스크롤이 끝나면 플레이어는 새 방 들어온 문 바로 안쪽, 카메라는 새 방 그쪽 끝이다
bool CheckTransition(sideview::World& world, const std::string& toName, std::string& reason) {
    const sideview::Player& player = world.PlayerState();
    const int instance = player.instance;
    const float y = player.body.y;
    const int side = world.CurrentTransition().side;
    const std::string where = toName + " 로 가는 전환: ";
    // 열리는 동안 방·잡몹·플레이어가 멈춰 있다. 첫 틱에 누른 점프는 버린다
    std::vector<float> mobXs;
    for (const sideview::Mob& mob : world.Mobs()) {
        mobXs.push_back(mob.body.x);
    }
    const float playerX = player.body.x;
    world.Step(PressJump(side));
    for (int t = 1; t < kTuning.doorTicks - 1; ++t) {
        world.Step(Hold(side));
    }
    size_t i = 0;
    for (const sideview::Mob& mob : world.Mobs()) {
        if (i >= mobXs.size() || mob.body.x != mobXs[i]) {
            reason = where + "문이 열리는 동안 잡몹이 움직였다";
            return false;
        }
        i++;
    }
    if (Phase(world) != sideview::TransitionPhase::Opening || player.body.x != playerX) {
        reason = where + "doorTicks 가 지나기 전에 열림이 끝났거나 플레이어가 움직였다";
        return false;
    }
    world.Step(Hold(side));
    const sideview::Room& to = world.CurrentRoom();
    if (Phase(world) != sideview::TransitionPhase::Scrolling || to.name != toName || LiveMobs(world) != 0) {
        reason = where + "doorTicks 뒤에 스크롤이 시작되지 않았거나 옛 방 잡몹이 남았다";
        return false;
    }
    const sideview::Transition& tr = world.CurrentTransition();
    if (std::fabs(std::fabs(tr.endCamera - tr.startCamera) - static_cast<float>(sideview::kVirtualWidth)) > kEps) {
        reason = where + "카메라가 한 화면만큼 흐르지 않는다";
        return false;
    }
    int lastCamera = world.CameraX();
    for (int t = 0; t < kTuning.scrollTicks; ++t) {
        world.Step(Hold(side));
        if ((world.CameraX() - lastCamera) * side < 0 || player.body.y != y) {
            reason = where + "스크롤 중 카메라가 거꾸로 갔거나 플레이어 높이가 바뀌었다";
            return false;
        }
        lastCamera = world.CameraX();
    }
    const float entryLeft = side > 0 ? static_cast<float>(kTileSize) : to.PixelWidth() - kTileSize - kTuning.playerWidth;
    const float entryCamera = side > 0 ? 0.0f : to.PixelWidth() - static_cast<float>(sideview::kVirtualWidth);
    if (Phase(world) != sideview::TransitionPhase::Closing || std::fabs(Left(player.body) - entryLeft) > kEps ||
        std::fabs(static_cast<float>(world.CameraX()) - entryCamera) > kEps) {
        reason = where + "스크롤이 끝났을 때 플레이어가 들어온 문 안쪽에 없거나 카메라가 새 방 끝에 있지 않다";
        return false;
    }
    for (int t = 0; t < kTuning.doorTicks; ++t) {
        world.Step(Hold(0));
    }
    if (Phase(world) != sideview::TransitionPhase::None || player.instance != instance) {
        reason = where + "doorTicks 뒤에 닫힘이 끝나지 않았거나 플레이어 인스턴스가 바뀌었다";
        return false;
    }
    // 전환 중에 누른 점프는 나가지 않는다
    world.Step(Hold(0));
    if (player.body.vy < 0.0f) {
        reason = where + "전환 중에 누른 점프가 전환 뒤에 나갔다";
        return false;
    }
    return true;
}

bool RunDoorTransitionTest(std::string& reason) {
    sideview::World world;
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_SIDEVIEW_DIR) / "Scripts", err) || !world.LoadRooms(DoorRooms(), err)) {
        reason = err;
        return false;
    }
    const sideview::Body& body = world.PlayerState().body;
    const float standY = kFloorTop - kTuning.playerHeight;
    if (world.CurrentRoom().name != "A" || LiveMobs(world) != 1) {
        reason = "시작 방 A 에서 시작하지 않았거나 잡몹이 없다";
        return false;
    }
    // 몸통이 문 높이 위로 삐져나와 있으면 문에 붙어 밀어도 열리지 않고, 내려와 문 높이 안에 들면 열린다
    const float rightDoorLeft = 19.0f * kTileSize;
    PlacePlayer(world, rightDoorLeft - kTuning.playerWidth, kDoorTop - 4.0f);
    world.Step(Hold(1));
    if (Phase(world) != sideview::TransitionPhase::None) {
        reason = "몸통이 문 높이를 벗어났는데 문이 열렸다";
        return false;
    }
    if (!StepUntilTransition(world, 1) || Top(body) < kDoorTop - kEps || std::fabs(Right(body) - rightDoorLeft) > kEps) {
        reason = "문 높이 안에서 문에 붙어 밀었는데 열리지 않았다";
        return false;
    }
    // 바닥에서 처음부터 다시 연다. 문 높이 안이라도 문에 붙기 전에는 열리지 않는다
    world.Reset();
    for (int t = 0; t < 10; ++t) {
        world.Step(Hold(1));
        if (Phase(world) != sideview::TransitionPhase::None) {
            reason = "문에 붙기 전에 문이 열렸다";
            return false;
        }
    }
    PlacePlayer(world, rightDoorLeft - kTuning.playerWidth - 2.0f, standY);
    if (!StepUntilTransition(world, 1) || !CheckTransition(world, "B", reason)) {
        if (reason.empty()) {
            reason = "A 오른쪽 문이 열리지 않았다";
        }
        return false;
    }
    // B 에 들어오면 화면 안 스폰 지점에서 잡몹이 나오고, 플레이어 스크립트가 그대로 입력을 받는다
    if (LiveMobs(world) != 1) {
        reason = "B 에 들어온 뒤 잡몹이 나오지 않았다";
        return false;
    }
    for (int t = 0; t < 3; ++t) {
        world.Step(Hold(0));
    }
    world.Step(PressJump());
    if (body.vy >= 0.0f) {
        reason = "B 에 들어온 뒤 점프가 나가지 않았다";
        return false;
    }
    StepUntilGrounded(world, Hold(0));

    // 같은 방 묶음을 다시 읽으면(핫 리로드) 진행을 둔다
    const float xInB = body.x;
    if (!world.LoadRooms(DoorRooms(), err) || world.CurrentRoom().name != "B" || body.x != xInB) {
        reason = "같은 방 묶음을 다시 읽었는데 진행이 바뀌었다";
        return false;
    }

    // 다시 왼쪽 문으로 A 에 돌아가면 A 의 오른쪽 문 안쪽에 서고, A 의 잡몹이 되살아난다
    if (!StepUntilTransition(world, -1) || !CheckTransition(world, "A", reason)) {
        if (reason.empty()) {
            reason = "B 왼쪽 문이 열리지 않았다";
        }
        return false;
    }
    if (LiveMobs(world) != 1) {
        reason = "A 로 돌아온 뒤 잡몹이 되살아나지 않았다";
        return false;
    }

    // B 를 지나 C 로 가고, C 에서 B 로 돌아오면 B 의 오른쪽 끝에서 카메라가 잘린다
    if (!StepUntilTransition(world, 1) || !CheckTransition(world, "B", reason)) {
        return false;
    }
    PlacePlayer(world, 39.0f * kTileSize - kTuning.playerWidth - 2.0f, standY);
    if (!StepUntilTransition(world, 1) || !CheckTransition(world, "C", reason)) {
        if (reason.empty()) {
            reason = "B 오른쪽 문이 열리지 않았다";
        }
        return false;
    }
    if (!StepUntilTransition(world, -1) || !CheckTransition(world, "B", reason)) {
        return false;
    }
    if (std::fabs(Top(body) - standY) > kEps) {
        reason = "전환 뒤 플레이어가 바닥 높이에 있지 않다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 날아가는 샷이 없을 때만 새로 누르고(누른 다음 틱은 뗀다) 잡몹이 다 쓰러질 때까지 돌린다. 쏜 발 수를 돌려준다(-1 이면 한계 틱 안에 못 쓰러뜨림)
int ShootUntilMobsGone(sideview::World& world) {
    bool pressed = false;
    int fired = 0;
    for (int t = 0; t < kTickLimit; ++t) {
        if (LiveMobs(world) == 0) {
            return fired;
        }
        const bool fire = world.Shots().empty() && !pressed;
        world.Step(fire ? PressShot() : Hold(0));
        pressed = fire;
        fired += fire ? 1 : 0;
    }
    return -1;
}

bool RunShotFireTest(std::string& reason) {
    sideview::World world;
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0))) {
        reason = "시작 바닥에 서지 않았다";
        return false;
    }
    const sideview::Body& body = world.PlayerState().body;
    const std::vector<sideview::Shot>& shots = world.Shots();
    if (body.facing != 1) {
        reason = "검사 배치가 틀렸다: 플레이어가 오른쪽을 보고 시작하지 않는다";
        return false;
    }
    // 누른 틱에 바라보는 쪽 몸통 바로 옆, 몸통 가운데 높이에서 나와 그 틱에 한 틱 이동(PerTick(shotSpeed))만큼 간다
    world.Step(PressShot());
    if (shots.size() != 1) {
        reason = "샷 키를 눌렀는데 샷이 한 발 나가지 않았다";
        return false;
    }
    const sideview::Shot& first = shots.front();
    if (std::fabs(first.x - first.radius - (Right(body) + PerTick(kTuning.shotSpeed))) > kEps || std::fabs(first.y - body.y) > kEps ||
        first.vx != kTuning.shotSpeed ||
        first.radius != kTuning.shotRadius || first.damage != kTuning.shotDamage || first.charged) {
        reason = "샷이 몸통 오른쪽 가운데 높이에서 일반 샷 크기·피해로 shotSpeed 로 나가지 않았다";
        return false;
    }
    // 일반 샷은 화면에 maxShots 발까지다. 떼고 다시 누르기를 되풀이해도 더 늘지 않는다
    const int presses = kTuning.maxShots + 2;
    if (Right(body) + 2.0f * static_cast<float>(presses) * PerTick(kTuning.shotSpeed) >= kRightWallLeft) {
        reason = "검사 배치가 틀렸다: 첫 샷이 벽에 닿기 전에 다 누르지 못한다";
        return false;
    }
    for (int i = 1; i < presses; ++i) {
        world.Step(Hold(0));
        world.Step(PressShot());
    }
    if (static_cast<int>(shots.size()) != kTuning.maxShots) {
        reason = "일반 샷이 " + std::to_string(shots.size()) + " 발로 maxShots 제한을 지키지 않았다";
        return false;
    }
    // 플레이어 샷은 지형을 지나간다. 오른쪽 벽 안에서도 남아 있다가 화면 오른쪽 밖으로 나가면 사라진다
    const float viewRight = static_cast<float>(world.CameraX() + sideview::kVirtualWidth);
    bool insideWall = false;
    for (int t = 0; t < kTickLimit && !shots.empty(); ++t) {
        world.Step(Hold(0));
        for (const sideview::Shot& shot : shots) {
            insideWall = insideWall || shot.x - shot.radius > kRightWallLeft + kEps;
            if (shot.x - shot.radius > viewRight + kEps) {
                reason = "화면 밖으로 나간 샷이 남았다";
                return false;
            }
        }
    }
    if (!insideWall || !shots.empty()) {
        reason = "샷이 벽을 지나가지 않았거나 화면 밖에서 사라지지 않았다";
        return false;
    }
    // 왼쪽을 보면 몸통 왼쪽에서 왼쪽으로 나간다
    world.Step(Hold(-1));
    world.Step(PressShot());
    if (shots.size() != 1 || std::fabs(shots.front().x + shots.front().radius - (Left(body) - PerTick(kTuning.shotSpeed))) > kEps ||
        shots.front().vx != -kTuning.shotSpeed) {
        reason = "왼쪽을 볼 때 샷이 몸통 왼쪽에서 왼쪽으로 나가지 않았다";
        return false;
    }
    world.Reset();
    if (!world.Shots().empty()) {
        reason = "Reset 뒤에 샷이 남았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunChargeShotTest(std::string& reason) {
    sideview::World world;
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0))) {
        reason = "시작 바닥에 서지 않았다";
        return false;
    }
    const sideview::Player& player = world.PlayerState();
    // 눌렀다 바로 떼면 일반 샷만 나간다
    world.Step(PressShot());
    world.Step(Hold(0));
    if (ChargedShots(world) != 0 || player.charge != ChargeLevel::None) {
        reason = "바로 뗀 샷 키가 차지샷을 쏘았거나 충전이 남았다";
        return false;
    }
    // 누르고 있으면 모으는 중(1)을 먼저 거친다. 다 모으기 전에 떼면 차지샷이 나가지 않는다
    world.Step(PressShot());
    for (int t = 0; t < kTickLimit && player.charge == ChargeLevel::None; ++t) {
        world.Step(HoldShot());
    }
    if (player.charge != ChargeLevel::Charging) {
        reason = "샷 키를 누르고 있는데 충전이 모으는 중(1)을 거치지 않았다";
        return false;
    }
    world.Step(Hold(0));
    if (ChargedShots(world) != 0 || player.charge != ChargeLevel::None) {
        reason = "다 모으기 전에 뗐는데 차지샷이 나갔거나 충전이 남았다";
        return false;
    }
    // 다 모은 뒤 떼면 차지샷이 한 발 나가고 충전이 풀린다. 모으는 동안 충전 단계는 내려가지 않는다
    world.Step(PressShot());
    ChargeLevel last = ChargeLevel::None;
    for (int t = 0; t < kTickLimit && player.charge != ChargeLevel::Full; ++t) {
        world.Step(HoldShot());
        if (player.charge < last) {
            reason = "모으는 동안 충전 단계가 내려갔다";
            return false;
        }
        last = player.charge;
    }
    if (player.charge != ChargeLevel::Full) {
        reason = "샷 키를 누르고 있어도 충전이 다 차지 않았다";
        return false;
    }
    world.Step(Hold(0));
    if (ChargedShots(world) != 1 || player.charge != ChargeLevel::None) {
        reason = "다 모은 뒤 뗐는데 차지샷이 한 발 나가지 않았거나 충전이 남았다";
        return false;
    }
    for (const sideview::Shot& shot : world.Shots()) {
        if (shot.charged && (shot.radius != kTuning.chargedShotRadius || shot.damage != kTuning.chargedShotDamage)) {
            reason = "차지샷의 크기나 피해가 튜닝 값과 다르다";
            return false;
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// Player 스크립트의 int 상수(틱 수). 튜닝 값을 옮겨 적지 않고 모듈에서 읽는다
bool PlayerConstant(const sideview::World& world, std::string_view name, int& out, std::string& reason) {
    const loom::Module* module = world.ScriptModule();
    const int script = module != nullptr ? module->FindScript("Player") : -1;
    const loom::ConstantInfo* c = script >= 0 ? module->scripts[static_cast<size_t>(script)].FindConstant(name) : nullptr;
    if (c == nullptr || c->type != loom::ValueType::Int) {
        reason = "Player 스크립트에 int 상수 " + std::string(name) + " 가 없다";
        return false;
    }
    out = static_cast<int>(c->value.integer);
    return true;
}

// 플레이어가 스크립트 시계 Now 로 재는 판정 틱을 정확히 본다. 점프 버퍼는 누른 틱부터 JUMP_BUFFER 틱, 코요테 시간은 땅을 벗어난 틱 뒤
// COYOTE 틱째까지, 충전은 누른 틱부터 센 틱 수가 CHARGE_START·CHARGE_FULL 에 닿는 틱에 단계가 오르고 다 모은 다음 틱부터 뗀 샷이 차지샷이다.
// Now 는 스크립트가 돈 틱만 세므로 문 전환 동안 충전이 멈추고, 상태가 바뀌어도(대시) 늦어지지 않는다
bool RunPlayerTimingTest(std::string& reason) {
    int jumpBuffer = 0;
    int coyote = 0;
    int chargeStart = 0;
    int chargeFull = 0;
    {
        sideview::World world;
        if (!MakeWorld(world, kFlatRoom, reason) || !PlayerConstant(world, "JUMP_BUFFER", jumpBuffer, reason) ||
            !PlayerConstant(world, "COYOTE", coyote, reason) || !PlayerConstant(world, "CHARGE_START", chargeStart, reason) ||
            !PlayerConstant(world, "CHARGE_FULL", chargeFull, reason)) {
            return false;
        }
    }

    // 점프 버퍼: 떨어지다 press 번째 Step 에 점프를 누르고(이후 누른 채) 처음 오르기 시작한 Step 을 돌려준다. 안 뛰었으면 -1
    auto dropWorld = [&](sideview::World& world) {
        if (!MakeWorld(world, kFlatRoom, reason)) {
            return false;
        }
        PlacePlayer(world, 5.0f * kTileSize, 2.0f * kTileSize);
        return true;
    };
    auto bufferedJump = [&](int press) -> int {
        sideview::World world;
        if (!dropWorld(world)) {
            return -2;
        }
        for (int step = 0; step < kTickLimit; ++step) {
            world.Step(step == press ? PressJump() : Hold(0, step > press));
            if (world.PlayerState().body.vy < 0.0f) {
                return step;
            }
            if (step > press + jumpBuffer + kStayTicks) {
                return -1;
            }
        }
        return -1;
    };
    int landed = -1;
    {
        sideview::World world;
        if (!dropWorld(world)) {
            return false;
        }
        for (int step = 0; step < kTickLimit && landed < 0; ++step) {
            world.Step(Hold(0));
            landed = world.PlayerState().body.grounded ? step : -1;
        }
    }
    if (landed < jumpBuffer + 3) {
        reason = "검사 배치가 틀렸다: 착지(" + std::to_string(landed) + "번째 Step)가 점프 버퍼보다 이르다";
        return false;
    }
    // 착지한 Step 에 누르면 착지한 뒤 처음으로 뛸 수 있는 Step 에 뛴다. 그보다 앞서 누른 점프는 그 Step 까지 JUMP_BUFFER 틱 안이어야 뛰고,
    // 그 뒤(땅 위)에 누른 점프는 누른 Step 에 뛴다
    const int first = bufferedJump(landed);
    if (first < landed) {
        reason = "착지한 Step 에 누른 점프가 뛰지 않았다";
        return false;
    }
    for (int press = first - jumpBuffer - 1; press <= first + 2; ++press) {
        const int expected = press > first ? press : (first - press < jumpBuffer ? first : -1);
        const int got = bufferedJump(press);
        if (got != expected) {
            reason = "착지 뒤 첫 점프 틱 " + std::to_string(first) + " 보다 " + std::to_string(first - press) + "틱 앞서 누른 점프가 " +
                     std::to_string(got) + "번째 Step 에 뛰었다(기대 " + std::to_string(expected) + ")";
            return false;
        }
    }

    // 코요테 시간: 선반을 걸어 나가 땅을 벗어난 Step 뒤 delay 번째 Step 에 누른 점프가 그 Step 에 뛰는지
    auto coyoteJump = [&](int delay) -> int {
        sideview::World world;
        if (!MakeWorld(world, kShelfRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return -1;
        }
        const sideview::Body& body = world.PlayerState().body;
        for (int t = 0; t < kTickLimit && body.grounded; ++t) {
            world.Step(Hold(1));
        }
        for (int i = 1; i < delay; ++i) {
            world.Step(Hold(1));
        }
        if (body.grounded) {
            return -1;
        }
        world.Step(PressJump(1));
        return body.vy < 0.0f ? 1 : 0;
    };
    for (int delay = 1; delay <= coyote + 2; ++delay) {
        const int expected = delay <= coyote ? 1 : 0;
        const int got = coyoteJump(delay);
        if (got != expected) {
            reason = "땅을 벗어난 뒤 " + std::to_string(delay) + "번째 Step 에 누른 점프가 " + (got < 0 ? "누르기 전에 착지했다" : got ? "뛰었다" : "뛰지 않았다") +
                     "(코요테 " + std::to_string(coyote) + "틱)";
            return false;
        }
    }

    // 충전: press 번째 Step 에 샷을 누르고 release 번째 Step 에 뗀다. dash 번째 Step 에는 대시를 누른다(-1 이면 안 누른다).
    // 모으는 중·다 모음이 처음 보인 Step 과 차지샷 수를 돌려준다
    struct ChargeRun {
        int charging = -1;
        int full = -1;
        size_t charged = 0;
    };
    auto chargeRun = [&](int release, int dash) {
        ChargeRun run;
        sideview::World world;
        if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return run;
        }
        for (int step = 0; step <= release; ++step) {
            sideview::Input in = step == 0 ? PressShot() : (step < release ? HoldShot() : Hold(0));
            in.dashPressed = step == dash;
            world.Step(in);
            const ChargeLevel level = world.PlayerState().charge;
            if (level != ChargeLevel::None && run.charging < 0) {
                run.charging = step;
            }
            if (level == ChargeLevel::Full && run.full < 0) {
                run.full = step;
            }
        }
        run.charged = ChargedShots(world);
        return run;
    };
    // 누른 Step 이 0 이므로 누른 틱부터 센 틱 수가 n 이 되는 Step 은 n - 1 이다
    for (int dash : {-1, 3}) {
        const ChargeRun held = chargeRun(chargeFull + 2, dash);
        if (held.charging != chargeStart - 1 || held.full != chargeFull - 1 || held.charged != 1) {
            reason = std::string(dash < 0 ? "" : "대시하며 ") + "모은 충전 단계가 " + std::to_string(held.charging) + "·" + std::to_string(held.full) +
                     "번째 Step 에 올랐다(기대 " + std::to_string(chargeStart - 1) + "·" + std::to_string(chargeFull - 1) + ")";
            return false;
        }
    }
    if (chargeRun(chargeFull - 1, -1).charged != 0 || chargeRun(chargeFull, -1).charged != 1) {
        reason = "누른 틱부터 CHARGE_FULL 틱을 채우고 뗀 샷만 차지샷이어야 한다";
        return false;
    }

    // 문 전환 동안은 스크립트 시계가 멈추므로 다 모으는 틱이 전환 틱 수만큼 늦어진다. 샷이 잡몹을 맞혀 걸음이 달라지지 않게 잡몹을 뺀 방이다
    std::vector<sideview::RoomSource> rooms = DoorRooms();
    for (sideview::RoomSource& room : rooms) {
        std::replace(room.text.begin(), room.text.end(), 'w', '.');
    }
    sideview::World world;
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_SIDEVIEW_DIR) / "Scripts", err) || !world.LoadRooms(rooms, err)) {
        reason = err;
        return false;
    }
    int doorStep = -1;
    {
        sideview::World probe;
        if (!probe.LoadScripts(fs::path(LOOM_SIDEVIEW_DIR) / "Scripts", err) || !probe.LoadRooms(rooms, err)) {
            reason = err;
            return false;
        }
        for (int step = 0; step < kTickLimit && doorStep < 0; ++step) {
            probe.Step(Hold(1));
            doorStep = Phase(probe) != sideview::TransitionPhase::None ? step : -1;
        }
    }
    const int press = doorStep - chargeStart;
    if (press < 0) {
        reason = "검사 배치가 틀렸다: 문까지 걷는 동안 충전을 시작할 틈이 없다";
        return false;
    }
    int paused = 0;
    int full = -1;
    for (int step = 0; step < kTickLimit && full < 0; ++step) {
        paused += Phase(world) != sideview::TransitionPhase::None ? 1 : 0;
        world.Step(step < press ? Hold(1) : (step == press ? PressShot(1) : HoldShot(1)));
        full = world.PlayerState().charge == ChargeLevel::Full ? step : -1;
    }
    if (paused == 0 || full != press + chargeFull - 1 + paused) {
        reason = "문 전환(" + std::to_string(paused) + "틱)을 낀 충전이 " + std::to_string(full - press) + "틱 만에 다 찼다(기대 " +
                 std::to_string(chargeFull - 1 + paused) + ")";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// kShotRoom 의 플레이어와 잡몹 사이(8번째 칸)에 바닥부터 네 칸 높이 벽을 세운다
constexpr std::string_view kShotWallRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.......#..........#\n"
    "#.......#..........#\n"
    "#.......#..........#\n"
    "#.P.....#...w......#\n"
    "####################\n";

// 플레이어 샷은 벽을 지나가 벽 너머의 잡몹을 맞힌다
bool RunShotThroughWallTest(std::string& reason) {
    sideview::World world;
    if (!MakeWorld(world, kShotWallRoom, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 잡몹이 하나 나오지 않았다";
        return false;
    }
    const sideview::Mob& mob = *world.Mobs().begin();
    const int hp0 = mob.hp;
    if (hp0 <= kTuning.shotDamage) {
        reason = "검사가 의미 없다: 잡몹 체력이 일반 샷 한 발 피해 이하다";
        return false;
    }
    const float wallLeft = 8.0f * kTileSize;
    const float wallRight = 9.0f * kTileSize;
    world.Step(PressShot());
    bool insideWall = false;
    for (int t = 0; t < kTickLimit && !world.Shots().empty(); ++t) {
        const sideview::Shot& shot = world.Shots().front();
        insideWall = insideWall || (shot.x - shot.radius > wallLeft && shot.x + shot.radius < wallRight);
        world.Step(Hold(0));
    }
    if (!insideWall) {
        reason = "샷이 벽을 지나가기 전에 사라졌다";
        return false;
    }
    if (mob.hp != hp0 - kTuning.shotDamage) {
        reason = "벽을 지나간 샷이 벽 너머의 잡몹을 맞히지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunShotKillsMobTest(std::string& reason) {
    sideview::World world;
    if (!MakeWorld(world, kShotRoom, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 잡몹이 하나 나오지 않았다";
        return false;
    }
    const int hp0 = (*world.Mobs().begin()).hp;
    if (hp0 <= kTuning.shotDamage) {
        reason = "검사가 의미 없다: 잡몹 체력이 일반 샷 한 발 피해 이하다";
        return false;
    }
    // 한 발씩 쏜다. 맞힌 샷은 그 틱에 사라지고, 잡몹 체력은 shotDamage 씩 줄며 hitFlashTicks 동안 번쩍인다
    const int needed = (hp0 + kTuning.shotDamage - 1) / kTuning.shotDamage;
    int hp = hp0;
    int fired = 0;
    bool pressed = false;
    float centerX = 0.0f;
    float centerY = 0.0f;
    for (int t = 0; t < kTickLimit && LiveMobs(world) > 0; ++t) {
        const bool fire = world.Shots().empty() && !pressed;
        world.Step(fire ? PressShot() : Hold(0));
        pressed = fire;
        fired += fire ? 1 : 0;
        if (LiveMobs(world) == 0) {
            break;
        }
        const sideview::Mob& mob = *world.Mobs().begin();
        if (mob.hp != hp) {
            if (mob.hp != hp - kTuning.shotDamage || mob.flashTicks != kTuning.hitFlashTicks || !world.Shots().empty()) {
                reason = "맞은 잡몹 체력이 shotDamage 만큼 줄지 않았거나, hitFlashTicks 로 번쩍이지 않았거나, 맞힌 샷이 남았다";
                return false;
            }
            hp = mob.hp;
        }
        centerX = mob.body.x;
        centerY = mob.body.y;
    }
    if (LiveMobs(world) != 0 || fired != needed) {
        reason = "잡몹이 체력/shotDamage 발(" + std::to_string(needed) + ")에 쓰러지지 않았다: " + std::to_string(fired) + " 발";
        return false;
    }
    // 쓰러지면 칸을 걷어 내고 그 자리에 폭발을 explosionTicks 틱 동안 남긴다. 위치 허용 오차는 한 틱 걸음 안이다
    const std::vector<sideview::Explosion>& explosions = world.Explosions();
    if (world.Mobs().Size() != 0 || explosions.size() != 1 || explosions.front().ticks != kTuning.explosionTicks ||
        std::fabs(explosions.front().x - centerX) > 1.0f || std::fabs(explosions.front().y - centerY) > kEps) {
        reason = "쓰러진 잡몹 칸이 남았거나 그 자리에 폭발이 explosionTicks 로 생기지 않았다";
        return false;
    }
    for (int t = 1; t < kTuning.explosionTicks; ++t) {
        world.Step(Hold(0));
    }
    if (explosions.size() != 1) {
        reason = "폭발이 explosionTicks 보다 일찍 사라졌다";
        return false;
    }
    world.Step(Hold(0));
    if (!explosions.empty()) {
        reason = "폭발이 explosionTicks 가 지나도 남았다";
        return false;
    }

    // 차지샷은 chargedShotDamage 만큼 깎는다. 모으기 시작할 때 나가는 일반 샷은 반대쪽 벽으로 보내 잡몹 체력을 처음 그대로 둔다
    if (kTuning.chargedShotDamage == kTuning.shotDamage) {
        reason = "검사가 의미 없다: 차지샷 피해가 일반 샷과 같다";
        return false;
    }
    world.Reset();
    world.Step(Hold(-1));
    world.Step(PressShot());
    for (int t = 0; t < kTickLimit && (world.PlayerState().charge != ChargeLevel::Full || !world.Shots().empty()); ++t) {
        world.Step(HoldShot());
    }
    world.Step(HoldShot(1));
    if (LiveMobs(world) != 1 || world.PlayerState().charge != ChargeLevel::Full || !world.Shots().empty() ||
        world.PlayerState().body.facing != 1 || (*world.Mobs().begin()).hp != hp0) {
        reason = "검사 배치가 틀렸다: 다 모으기 전에 잡몹이 맞았거나 샷이 끝나지 않았거나 잡몹 쪽을 보지 않는다";
        return false;
    }
    const int hpBefore = hp0;
    world.Step(Hold(0));
    for (int t = 0; t < kTickLimit && !world.Shots().empty(); ++t) {
        world.Step(Hold(0));
    }
    const int hpAfter = hpBefore - kTuning.chargedShotDamage;
    const bool ok = hpAfter <= 0 ? LiveMobs(world) == 0 : LiveMobs(world) == 1 && (*world.Mobs().begin()).hp == hpAfter;
    if (!ok) {
        reason = "차지샷이 잡몹 체력을 chargedShotDamage 만큼 깎지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunKilledSpawnRespawnTest(std::string& reason) {
    sideview::World world;
    if (!MakeWorld(world, kWideRoom, reason)) {
        return false;
    }
    const float standY = kFloorTop - kTuning.playerHeight;
    const float spawnX = 41.5f * kTileSize;
    auto spawnInRange = [&]() {
        const float left = static_cast<float>(world.CameraX()) - kTuning.cullMargin;
        const float right = static_cast<float>(world.CameraX() + sideview::kVirtualWidth) + kTuning.cullMargin;
        return spawnX >= left && spawnX <= right;
    };
    PlacePlayer(world, spawnX - 4.0f * kTileSize, standY);
    world.Step(Hold(0));
    world.Step(Hold(0));
    if (LiveMobs(world) != 1) {
        reason = "스폰 지점에 다가갔는데 잡몹이 나오지 않았다";
        return false;
    }
    const int hp0 = (*world.Mobs().begin()).hp;
    if (ShootUntilMobsGone(world) < 0 || world.Mobs().Size() != 0) {
        reason = "쏘아도 잡몹이 쓰러지지 않았거나 쓰러진 칸이 남았다";
        return false;
    }
    // 스폰 지점이 화면 범위에 머무는 동안에는 다시 나오지 않는다. 범위 안에서 자리를 옮겨도 마찬가지다
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
    }
    PlacePlayer(world, spawnX - 6.0f * kTileSize, standY);
    world.Step(Hold(0));
    if (!spawnInRange()) {
        reason = "검사 배치가 틀렸다: 옮긴 자리에서 스폰 지점이 화면 범위를 벗어났다";
        return false;
    }
    if (LiveMobs(world) != 0) {
        reason = "스폰 지점이 화면 범위를 벗어나지 않았는데 쓰러진 잡몹이 되살아났다";
        return false;
    }
    // 범위를 벗어났다가 다시 들어오면 처음 체력으로 되살아난다
    PlacePlayer(world, 2.0f * kTileSize, standY);
    world.Step(Hold(0));
    if (spawnInRange()) {
        reason = "검사 배치가 틀렸다: 왼쪽 끝에서도 스폰 지점이 화면 범위에 있다";
        return false;
    }
    PlacePlayer(world, spawnX - 4.0f * kTileSize, standY);
    world.Step(Hold(0));
    world.Step(Hold(0));
    if (LiveMobs(world) != 1 || (*world.Mobs().begin()).hp != hp0) {
        reason = "범위를 벗어났다 들어왔는데 쓰러진 잡몹이 처음 체력으로 되살아나지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunWallSlideShotTest(std::string& reason) {
    sideview::World world;
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return false;
    }
    const sideview::Body& body = world.PlayerState().body;
    // 오른쪽 벽을 타고 미끄러지는 동안은 벽 반대쪽(왼쪽)을 보고, 벽 쪽을 누른 채 쏴도 샷이 왼쪽으로 나간다
    PlacePlayer(world, kRightWallLeft - kTuning.playerWidth, 2.0f * kTileSize);
    for (int t = 0; t < 3; ++t) {
        world.Step(Hold(1));
    }
    if (!world.PlayerState().wallSliding) {
        reason = "검사 배치가 틀렸다: 벽 미끄럼이 켜지지 않았다";
        return false;
    }
    if (body.facing != -1) {
        reason = "벽 미끄럼 중에 벽 반대쪽을 보지 않는다";
        return false;
    }
    world.Step(PressShot(1));
    const std::vector<sideview::Shot>& shots = world.Shots();
    if (shots.size() != 1 || shots.front().vx != -kTuning.shotSpeed || shots.front().x + shots.front().radius > Left(body) + kEps) {
        reason = "벽 미끄럼 중 쏜 샷이 벽 반대쪽으로 나가지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunShotAcrossDoorTest(std::string& reason) {
    sideview::World world;
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_SIDEVIEW_DIR) / "Scripts", err) || !world.LoadRooms(DoorRooms(), err)) {
        reason = err;
        return false;
    }
    const sideview::Player& player = world.PlayerState();
    // A 오른쪽 문 두 칸 앞에서 다 모은 뒤 샷 키를 누른 채 문으로 들어간다
    PlacePlayer(world, kRightWallLeft - kTuning.playerWidth - 2.0f * kTileSize, kFloorTop - kTuning.playerHeight);
    world.Step(PressShot());
    for (int t = 0; t < kTickLimit && player.charge != ChargeLevel::Full; ++t) {
        world.Step(HoldShot());
    }
    for (int t = 0; t < kTickLimit && Phase(world) == sideview::TransitionPhase::None; ++t) {
        world.Step(HoldShot(1));
    }
    if (player.charge != ChargeLevel::Full || Phase(world) == sideview::TransitionPhase::None) {
        reason = "검사 배치가 틀렸다: 다 모으지 못했거나 문 전환이 시작되지 않았다";
        return false;
    }
    // 전환 중에 뗀 샷 키는 전환이 끝난 다음 틱에 뗀 것으로 가서 차지샷이 나가고 충전이 풀린다
    for (int t = 0; t < kTickLimit && Phase(world) != sideview::TransitionPhase::None; ++t) {
        world.Step(Hold(0));
    }
    world.Step(Hold(0));
    if (world.CurrentRoom().name != "B" || player.charge != ChargeLevel::None || ChargedShots(world) != 1) {
        reason = "전환 중에 뗀 샷 키가 전환 뒤에 차지샷으로 나가지 않았거나 충전이 남았다";
        return false;
    }
    // 샷이 날아가는 중에 다른 방으로 옮기면 스크롤이 시작될 때 샷을 지운다
    if (!StepUntilTransition(world, -1) || world.Shots().empty()) {
        reason = "검사 배치가 틀렸다: B 왼쪽 문 전환이 시작되지 않았거나 그 전에 샷이 사라졌다";
        return false;
    }
    for (int t = 0; t < kTickLimit && Phase(world) == sideview::TransitionPhase::Opening; ++t) {
        world.Step(Hold(-1));
    }
    if (Phase(world) != sideview::TransitionPhase::Scrolling || !world.Shots().empty()) {
        reason = "방을 옮기는데 옛 방의 샷이 남았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 플레이어 몸통 가운데를 첫 잡몹 몸통 가운데에 맞추고 발을 잡몹 발 높이에 둔다
void OverlapPlayerWithMob(sideview::World& world) {
    const sideview::Body& mb = (*world.Mobs().begin()).body;
    world.TeleportPlayer(mb.x, Bottom(mb) - world.PlayerState().body.h * 0.5f);
}

// 잡몹에 겹쳐 둔 채 쓰러질 때까지 돌린다. 맞은 틱마다 체력이 피해만큼 줄고, 맞은 뒤 invulnTicks 틱 동안은 다시 맞지 않는다.
// 맞은 횟수를 돌려준다(-1 이면 실패, reason 에 까닭)
int OverlapUntilDead(sideview::World& world, std::string& reason) {
    const sideview::Player& player = world.PlayerState();
    int hits = 0;
    int lastHit = 0;
    for (int t = 0; t < kTickLimit && player.deadTicks == 0; ++t) {
        if (LiveMobs(world) == 0) {
            reason = "검사 배치가 틀렸다: 겹칠 잡몹이 없다";
            return -1;
        }
        OverlapPlayerWithMob(world);
        const int hpBefore = player.hp;
        world.Step(Hold(0));
        if (player.hp == hpBefore) {
            continue;
        }
        // 피해는 잡몹 스크립트가 처음 돈 뒤에 정해지므로 맞은 뒤에 읽는다. 쓰러뜨린 잡몹은 남아 있다
        const int damage = (*world.Mobs().begin()).contactDamage;
        if (player.hp != std::max(0, hpBefore - damage)) {
            reason = "맞았을 때 체력이 잡몹 contactDamage 만큼 줄지 않았다";
            return -1;
        }
        if (hits > 0 && t - lastHit != kTuning.invulnTicks + 1) {
            reason = "겹친 채로 다시 맞기까지 invulnTicks + 1 틱이 아니다: " + std::to_string(t - lastHit);
            return -1;
        }
        lastHit = t;
        hits++;
    }
    return hits;
}

bool RunPlayerHurtTest(std::string& reason) {
    sideview::World world;
    if (!MakeWorld(world, kShotRoom, reason)) {
        return false;
    }
    const sideview::Player& player = world.PlayerState();
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1 || player.hp != kTuning.playerMaxHp) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 잡몹이 하나 나오지 않았거나 체력이 가득 차 있지 않다";
        return false;
    }
    const int damage = (*world.Mobs().begin()).contactDamage;
    if (damage <= 0 || damage >= kTuning.playerMaxHp) {
        reason = "검사가 의미 없다: 잡몹이 피해를 주지 않거나 한 번에 쓰러뜨린다";
        return false;
    }
    // 오른쪽 잡몹에게 달려가 부딪힌다. 맞은 틱에 체력이 줄고 무적·밀림 틱이 걸리며, 잡몹 쪽을 보고 위로 튄다
    bool hit = false;
    for (int t = 0; t < kTickLimit && !hit; ++t) {
        world.Step(Hold(1));
        hit = player.hp != kTuning.playerMaxHp;
    }
    if (!hit || player.hp != kTuning.playerMaxHp - damage || player.invulnTicks != kTuning.invulnTicks ||
        player.hurtTicks != kTuning.hurtTicks || player.body.facing != 1 ||
        std::fabs(player.body.vy + kTuning.hurtLiftSpeed) > kEps) {
        reason = "부딪혔을 때 체력·무적·밀림·바라보는 쪽·튀는 속도가 틀렸다";
        return false;
    }
    const framework::FxPulse& aberration = world.Aberration();
    if (aberration.ticks != kTuning.hurtAberrationTicks || std::fabs(aberration.Amplitude() - kTuning.hurtAberrationPx) > kEps) {
        reason = "맞은 틱에 피격 색수차가 걸리지 않았다";
        return false;
    }
    // 밀리는 hurtTicks 틱 동안은 앞으로 달리는 입력과 점프를 받지 않고 hurtKnockSpeed 로 물러난다
    const float x0 = player.body.x;
    world.Step(PressJump(1));
    float minVy = player.body.vy;
    for (int t = 1; t < kTuning.hurtTicks; ++t) {
        world.Step(Hold(1, true));
        minVy = std::min(minVy, player.body.vy);
    }
    const float knocked = x0 - static_cast<float>(kTuning.hurtTicks) * PerTick(kTuning.hurtKnockSpeed);
    if (std::fabs(player.body.x - knocked) > kEps || player.hurtTicks != 0 || player.body.facing != 1) {
        reason = "밀리는 동안 hurtKnockSpeed 로 물러나지 않았거나 입력을 받았다";
        return false;
    }
    if (aberration.ticks != std::max(0, kTuning.hurtAberrationTicks - kTuning.hurtTicks)) {
        reason = "피격 색수차가 틱마다 하나씩 줄지 않았다";
        return false;
    }
    if (minVy <= -kTuning.jumpSpeed + kEps) {
        reason = "밀리는 동안 누른 점프가 나갔다";
        return false;
    }
    // 밀림이 끝나면 다시 입력대로 달린다
    const float x1 = player.body.x;
    world.Step(Hold(-1));
    if (std::fabs(player.body.x - (x1 - PerTick(kTuning.runSpeed))) > kEps) {
        reason = "밀림이 끝난 뒤 입력대로 달리지 않는다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunPlayerDeathRespawnTest(std::string& reason) {
    sideview::World world;
    if (!MakeWorld(world, kShotRoom, reason)) {
        return false;
    }
    const sideview::Player& player = world.PlayerState();
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 잡몹이 하나 나오지 않았다";
        return false;
    }
    const float startX = player.body.x;
    const float startY = player.body.y;
    const int damage = (*world.Mobs().begin()).contactDamage;
    const int hitsToDie = (kTuning.playerMaxHp + damage - 1) / std::max(1, damage);
    if (damage <= 0 || hitsToDie < 2) {
        reason = "검사가 의미 없다: 잡몹이 피해를 주지 않거나 한 번에 쓰러뜨린다";
        return false;
    }
    const int hits = OverlapUntilDead(world, reason);
    if (hits < 0) {
        return false;
    }
    // 체력이 다하면 쓰러진다. 스크립트 인스턴스가 없어지고 그 자리에 폭발이 남는다
    if (hits != hitsToDie || player.deadTicks != kTuning.respawnTicks || player.instance != -1 || player.hp != 0 ||
        world.Explosions().size() != 1) {
        reason = "체력/피해 번(" + std::to_string(hitsToDie) + ")에 쓰러지지 않았거나 쓰러진 상태가 틀렸다: " +
                 std::to_string(hits) + " 번";
        return false;
    }
    // 쓰러져 있는 동안은 입력을 받지 않는다. respawnTicks 번째 틱에 시작점에서 체력을 채워 다시 시작하고 잡몹도 새로 나온다
    const float deadX = player.body.x;
    const float deadY = player.body.y;
    for (int t = 1; t < kTuning.respawnTicks; ++t) {
        world.Step(PressJump(1));
    }
    if (player.deadTicks != 1 || player.body.x != deadX || player.body.y != deadY) {
        reason = "respawnTicks 가 지나기 전에 다시 시작했거나 쓰러진 몸통이 움직였다";
        return false;
    }
    world.Step(Hold(0));
    if (player.deadTicks != 0 || player.hp != kTuning.playerMaxHp || player.instance < 0 || player.invulnTicks != 0 ||
        std::fabs(player.body.x - startX) > kEps || std::fabs(player.body.y - startY) > kEps || LiveMobs(world) != 1) {
        reason = "respawnTicks 뒤에 시작점에서 체력을 채워 다시 시작하지 않았거나 잡몹이 새로 나오지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 문으로 들어온 방에서 쓰러지면 그 방 입구에서 다시 시작한다. Reset 은 시작 방으로 돌아간다
bool RunRespawnAtRoomEntryTest(std::string& reason) {
    sideview::World world;
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_SIDEVIEW_DIR) / "Scripts", err) || !world.LoadRooms(DoorRooms(), err)) {
        reason = err;
        return false;
    }
    if (!StepUntilTransition(world, 1)) {
        reason = "검사 배치가 틀렸다: 오른쪽 문으로 전환이 시작되지 않았다";
        return false;
    }
    for (int t = 0; t < kTickLimit && Phase(world) != sideview::TransitionPhase::None; ++t) {
        world.Step(Hold(0));
    }
    const sideview::Player& player = world.PlayerState();
    const float entryX = player.body.x;
    const float entryY = player.body.y;
    if (world.CurrentRoom().name != "B" || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: 전환 뒤 B 방이 아니거나 잡몹이 하나 나오지 않았다";
        return false;
    }
    if (OverlapUntilDead(world, reason) < 0) {
        return false;
    }
    for (int t = 0; t < kTuning.respawnTicks; ++t) {
        world.Step(Hold(0));
    }
    if (player.deadTicks != 0 || world.CurrentRoom().name != "B" || std::fabs(player.body.x - entryX) > kEps ||
        std::fabs(player.body.y - entryY) > kEps || player.hp != kTuning.playerMaxHp) {
        reason = "들어온 방 입구에서 다시 시작하지 않았다";
        return false;
    }
    world.Reset();
    if (world.CurrentRoom().name != "A") {
        reason = "Reset 이 시작 방으로 돌아가지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 플레이어 오른쪽 바닥에 포탑 하나. 시작점에서는 포탑이 여는 거리 밖이다
constexpr std::string_view kTurretRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.P..........t.....#\n"
    "####################\n";

// kTurretRoom 에 더해, 바닥 포탑에서 뒤쪽 위로 튕긴 샷이 지나는 자리의 원웨이 발판 위에 포탑 하나를 더 둔다. 둘 다 여는 거리 밖이다
constexpr std::string_view kDeflectRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.........t........#\n"
    "#.........=........#\n"
    "#..................#\n"
    "#.P..........t.....#\n"
    "####################\n";

// 적 탄(원)이 고체 타일과 겹친 채 남아 있지 않은지(지워졌어야 한다). 칸마다 원 가운데에서 가장 가까운 점까지 거리를 본다
bool EnemyShotsClearOfWalls(const sideview::World& world) {
    const sideview::Room& room = world.CurrentRoom();
    for (const sideview::EnemyShot& shot : world.EnemyShots()) {
        const int tx0 = static_cast<int>(std::floor((shot.x - shot.radius) / kTileSize));
        const int tx1 = static_cast<int>(std::floor((shot.x + shot.radius - kEps) / kTileSize));
        const int ty0 = static_cast<int>(std::floor((shot.y - shot.radius) / kTileSize));
        const int ty1 = static_cast<int>(std::floor((shot.y + shot.radius - kEps) / kTileSize));
        for (int ty = ty0; ty <= ty1; ++ty) {
            for (int tx = tx0; tx <= tx1; ++tx) {
                const float nearX = std::clamp(shot.x, framework::TileOrigin(tx, kTileSize), framework::TileOrigin(tx + 1, kTileSize));
                const float nearY = std::clamp(shot.y, framework::TileOrigin(ty, kTileSize), framework::TileOrigin(ty + 1, kTileSize));
                const float dx = shot.x - nearX;
                const float dy = shot.y - nearY;
                if (room.IsSolid(tx, ty) && dx * dx + dy * dy < shot.radius * shot.radius) {
                    return false;
                }
            }
        }
    }
    return true;
}

// 막는 동안의 포탑은 샷을 피해 없이 튕겨 낸다
bool RunGuardDeflectsShotTest(std::string& reason) {
    sideview::World world;
    if (!MakeWorld(world, kDeflectRoom, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 2) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 포탑이 둘 나오지 않았다";
        return false;
    }
    // 스폰 순서는 방 텍스트 위 줄부터다. 둘째가 바닥 포탑이다
    auto it = world.Mobs().begin();
    const sideview::Mob& upper = *it;
    const sideview::Mob& turret = *++it;
    const int hp0 = turret.hp;
    const int upperHp0 = upper.hp;
    if (!turret.guarded || !upper.guarded) {
        reason = "멀리 있는 플레이어를 두고 포탑이 막고 있지 않다";
        return false;
    }
    world.Step(PressShot());
    const sideview::Shot* shot = world.Shots().empty() ? nullptr : &world.Shots().front();
    for (int t = 0; t < kTickLimit && shot && !shot->deflected; ++t) {
        world.Step(Hold(0));
        shot = world.Shots().empty() ? nullptr : &world.Shots().front();
    }
    if (!shot || shot->vx >= 0.0f || shot->vy >= 0.0f || turret.hp != hp0 || turret.flashTicks != 0) {
        reason = "막는 포탑에 맞은 샷이 피해 없이 뒤쪽 위로 튕겨 나가지 않았다";
        return false;
    }
    // 튕긴 샷은 길에 있는 다른 포탑을 지나가며 다시 튕기거나 맞히지 않고, 벽이나 화면 밖에서 사라진다
    bool crossedUpper = false;
    for (int t = 0; t < kTickLimit && !world.Shots().empty(); ++t) {
        world.Step(Hold(0));
        if (world.Shots().empty()) {
            break;
        }
        const sideview::Shot& s = world.Shots().front();
        crossedUpper = crossedUpper || framework::CircleBoxOverlap(s, upper.body);
        if (s.vx >= 0.0f) {
            reason = "튕긴 샷이 다른 포탑에 다시 튕겼다";
            return false;
        }
    }
    if (!crossedUpper) {
        reason = "검사가 의미 없다: 튕긴 샷이 위쪽 포탑을 지나지 않았다";
        return false;
    }
    if (!world.Shots().empty() || turret.hp != hp0 || upper.hp != upperHp0) {
        reason = "튕긴 샷이 사라지지 않았거나 포탑을 맞혔다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 플레이어가 가까이 가면 포탑이 열고 플레이어 쪽으로 탄을 쏜다. 맞힌 탄은 사라지고 체력이 탄 피해만큼 준다. 탄은 벽에서 사라진다
bool RunEnemyShotHitsPlayerTest(std::string& reason) {
    sideview::World world;
    if (!MakeWorld(world, kTurretRoom, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 포탑이 하나 나오지 않았다";
        return false;
    }
    const sideview::Player& player = world.PlayerState();
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
    }
    if (!world.EnemyShots().empty()) {
        reason = "멀리 있는 플레이어에게 포탑이 쏘았다";
        return false;
    }
    PlacePlayer(world, 8.0f * kTileSize, kFloorTop - kTuning.playerHeight);
    for (int t = 0; t < kTickLimit && world.EnemyShots().empty(); ++t) {
        world.Step(Hold(0));
    }
    if (world.EnemyShots().empty() || (*world.Mobs().begin()).guarded) {
        reason = "가까이 간 플레이어에게 포탑이 열고 쏘지 않았다";
        return false;
    }
    for (const sideview::EnemyShot& shot : world.EnemyShots()) {
        if (shot.vx >= 0.0f) {
            reason = "포탑 탄이 왼쪽의 플레이어 쪽으로 가지 않는다";
            return false;
        }
    }
    const int damage = world.EnemyShots().front().damage;
    bool hit = false;
    for (int t = 0; t < kTickLimit && !hit; ++t) {
        const size_t before = world.EnemyShots().size();
        world.Step(Hold(0));
        if (!EnemyShotsClearOfWalls(world)) {
            reason = "벽에 닿은 적 탄이 사라지지 않았다";
            return false;
        }
        if (player.hp != kTuning.playerMaxHp) {
            hit = true;
            if (player.hp != kTuning.playerMaxHp - damage || world.EnemyShots().size() >= before) {
                reason = "적 탄에 맞았을 때 체력이 탄 피해만큼 줄지 않았거나 맞힌 탄이 남았다";
                return false;
            }
        }
    }
    if (!hit) {
        reason = "포탑 탄이 플레이어를 맞히지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// kTurretRoom 의 포탑 왼쪽에 벽을 세운다. 벽 왼쪽 8칸 자리는 여는 거리 안이지만 벽에 가리고, 포탑 오른쪽은 트여 있다
constexpr std::string_view kTurretWallRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..........#.......#\n"
    "#..........#.......#\n"
    "#..........#.......#\n"
    "#.P........#.t.....#\n"
    "####################\n";

// 여는 거리 안이라도 벽에 가린 플레이어에게는 포탑이 열지 않고, 트인 쪽으로 가면 열고 쏜다
bool RunTurretNeedsSightTest(std::string& reason) {
    sideview::World world;
    if (!MakeWorld(world, kTurretWallRoom, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 포탑이 하나 나오지 않았다";
        return false;
    }
    const sideview::Mob& turret = *world.Mobs().begin();
    PlacePlayer(world, 8.0f * kTileSize, kFloorTop - kTuning.playerHeight);
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
        if (!turret.guarded || !world.EnemyShots().empty()) {
            reason = "벽에 가린 플레이어에게 포탑이 열었다";
            return false;
        }
    }
    PlacePlayer(world, 16.0f * kTileSize, kFloorTop - kTuning.playerHeight);
    for (int t = 0; t < kTickLimit && world.EnemyShots().empty(); ++t) {
        world.Step(Hold(0));
    }
    if (world.EnemyShots().empty()) {
        reason = "트인 쪽의 플레이어에게 포탑이 열고 쏘지 않았다";
        return false;
    }
    for (const sideview::EnemyShot& shot : world.EnemyShots()) {
        if (shot.vx <= 0.0f) {
            reason = "포탑 탄이 오른쪽의 플레이어 쪽으로 가지 않는다";
            return false;
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 시작 방(오른쪽 문)과 보스 방(왼쪽 문, 보스 하나)
constexpr std::string_view kBossStartRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................|\n"
    "#..................|\n"
    "#..................|\n"
    "#.P................|\n"
    "####################\n"
    "\n"
    "right = Arena\n";
constexpr std::string_view kBossArena =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "|..................#\n"
    "|..................#\n"
    "|..................#\n"
    "|...........B......#\n"
    "####################\n"
    "\n"
    "left = Start\n"
    "ability = Slide\n";
constexpr int kArenaIndex = 1;

std::vector<sideview::RoomSource> BossRooms() {
    return {{"Start", std::string(kBossStartRoom)}, {"Arena", std::string(kBossArena)}};
}

// 플레이어는 왼쪽 위 벽으로 막힌 칸에 있어 보스의 뛰어들기와 탄이 닿지 않는다
constexpr std::string_view kBossPhaseRoom =
    "####################\n"
    "#...#..............#\n"
    "#.P.#..............#\n"
    "#####..............#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#...........B......#\n"
    "####################\n";

// 살아 있는 보스의 칸 인덱스. 없으면 -1
int BossIndex(const sideview::World& world) {
    for (size_t i = 0; i < world.Mobs().Size(); ++i) {
        if (world.Mobs().IsLive(i) && world.Mobs()[i].boss) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

// 보스 방에 들어오면 보스가 나오고 문이 잠긴다. 쓰러뜨리면 문이 열리고, 다시 들어오거나 다시 시작해도 보스가 나오지 않는다. Reset 은 처음으로 돌린다
bool RunBossRoomLockTest(std::string& reason) {
    sideview::World world;
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_SIDEVIEW_DIR) / "Scripts", err) || !world.LoadRooms(BossRooms(), err)) {
        reason = err;
        return false;
    }
    // 왼쪽 문 바로 안쪽 바닥에 선 몸통의 가운데
    const float doorX = framework::CenterFromMinEdge(static_cast<float>(kTileSize), kTuning.playerWidth);
    const float standY = kFloorTop - kTuning.playerHeight * 0.5f;
    world.WarpTo(kArenaIndex, doorX, standY);
    if (BossIndex(world) < 0 || !world.DoorsLocked()) {
        reason = "보스 방에 들어왔는데 보스가 나오지 않았거나 문이 잠기지 않았다";
        return false;
    }
    for (int t = 0; t < kStayTicks; ++t) {
        world.TeleportPlayer(doorX, standY);
        world.Step(Hold(-1));
        if (Phase(world) != sideview::TransitionPhase::None) {
            reason = "보스가 살아 있는데 문으로 나갔다";
            return false;
        }
    }
    // 적 탄이 날아가는 중에 쓰러뜨려야 탄이 함께 지워지는지 볼 수 있다
    for (int t = 0; t < kTickLimit && world.EnemyShots().empty(); ++t) {
        world.TeleportPlayer(doorX, standY);
        world.Step(Hold(-1));
    }
    if (world.EnemyShots().empty() || world.PlayerState().deadTicks != 0) {
        reason = "검사 배치가 틀렸다: 보스가 적 탄을 쏘지 않았거나 그 전에 플레이어가 쓰러졌다";
        return false;
    }
    const int boss = BossIndex(world);
    world.DamageMob(static_cast<size_t>(boss), world.Mobs()[static_cast<size_t>(boss)].hp);
    if (BossIndex(world) >= 0 || !world.BossDefeated(kArenaIndex) || world.DoorsLocked() || !world.EnemyShots().empty() ||
        world.Explosions().empty()) {
        reason = "보스를 쓰러뜨렸는데 처치가 적히지 않았거나 문이 그대로 잠겼거나 적 탄이 남았다";
        return false;
    }
    world.TeleportPlayer(doorX, standY);
    if (!StepUntilTransition(world, -1)) {
        reason = "보스를 쓰러뜨린 뒤 문으로 나가지 못했다";
        return false;
    }
    for (int t = 0; t < kTickLimit && Phase(world) != sideview::TransitionPhase::None; ++t) {
        world.Step(Hold(0));
    }
    if (world.CurrentRoom().name != "Start" || !StepUntilTransition(world, 1)) {
        reason = "시작 방으로 나갔다가 보스 방으로 돌아가지 못했다";
        return false;
    }
    for (int t = 0; t < kTickLimit && Phase(world) != sideview::TransitionPhase::None; ++t) {
        world.Step(Hold(0));
    }
    if (world.CurrentRoom().name != "Arena" || BossIndex(world) >= 0 || world.DoorsLocked()) {
        reason = "쓰러뜨린 보스가 다시 들어온 방에 다시 나왔거나 문이 잠겼다";
        return false;
    }
    world.WarpTo(kArenaIndex, doorX, standY);
    if (BossIndex(world) >= 0) {
        reason = "다시 시작했더니 쓰러뜨린 보스가 다시 나왔다";
        return false;
    }
    world.Reset();
    world.WarpTo(kArenaIndex, doorX, standY);
    if (BossIndex(world) < 0 || world.BossDefeated(kArenaIndex)) {
        reason = "Reset 뒤에도 보스 처치가 남았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 보스는 체력이 절반 이하가 되는 다음 틱에 하던 일을 끊고 몸부림(막기)에 들어갔다가 2페이즈로 간다. 2페이즈에서는 다시 막지 않는다
bool RunBossPhaseWatchTest(std::string& reason) {
    sideview::World world;
    if (!MakeWorld(world, kBossPhaseRoom, reason)) {
        return false;
    }
    if (BossIndex(world) < 0) {
        reason = "검사 배치가 틀렸다: 보스가 나오지 않았다";
        return false;
    }
    // 등장 연출이 끝나고 1페이즈 행동(걷기)을 시작할 때까지 돌린다
    const sideview::Mob* boss = nullptr;
    for (int t = 0; t < kTickLimit; ++t) {
        world.Step(Hold(0));
        boss = &world.Mobs()[static_cast<size_t>(BossIndex(world))];
        if (boss->walkSpeed != 0.0f) {
            break;
        }
    }
    const size_t index = static_cast<size_t>(BossIndex(world));
    const int maxHp = boss->maxHp;
    if (boss->walkSpeed == 0.0f || maxHp < 4 || boss->hp != maxHp || boss->guarded) {
        reason = "검사 배치가 틀렸다: 보스가 1페이즈에서 걷지 않거나 체력이 너무 적거나 이미 막고 있다";
        return false;
    }
    // 절반보다 1 많게 깎아 두면 페이즈가 바뀌지 않는다
    world.DamageMob(index, maxHp - (maxHp / 2 + 1));
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
        if (world.Mobs()[index].guarded) {
            reason = "체력이 절반보다 많은데 보스가 몸부림에 들어갔다";
            return false;
        }
    }
    world.DamageMob(index, 1);
    world.Step(Hold(0));
    if (!world.Mobs()[index].guarded || world.Mobs()[index].walkSpeed != 0.0f) {
        reason = "체력이 절반 이하가 된 다음 틱에 보스가 하던 일을 끊고 몸부림에 들어가지 않았다";
        return false;
    }
    bool phase2 = false;
    for (int t = 0; t < kTickLimit && !phase2; ++t) {
        world.Step(Hold(0));
        phase2 = !world.Mobs()[index].guarded;
    }
    if (!phase2) {
        reason = "몸부림이 끝나지 않았다";
        return false;
    }
    for (int t = 0; t < kStayTicks * 3; ++t) {
        world.Step(Hold(0));
        if (world.Mobs()[index].guarded) {
            reason = "2페이즈에서 보스가 다시 몸부림에 들어갔다";
            return false;
        }
    }
    if (world.PlayerState().hp != kTuning.playerMaxHp) {
        reason = "검사 배치가 틀렸다: 막힌 칸의 플레이어가 맞았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 공격 상자 테스트용 보스: 움직이지 않고 플레이어 쪽을 보며 뿔 찌르기(ram)를 되풀이한다
constexpr std::string_view kRamScript = R"(
script Player
{
    initial state Idle
    {
    }
}

script Boss
{
    initial state Ram
    {
        enter
        {
            SetContactDamage(3);
            while (true)
            {
                FacePlayer();
                WaitAnim("ram");
                wait 0.3s;
            }
        }
    }
}
)";

constexpr std::string_view kRamRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..P........B......#\n"
    "####################\n";

// 플레이어 무적이 끝날 때까지 돌린다
bool StepUntilVulnerable(sideview::World& world) {
    for (int t = 0; t < kTickLimit && world.PlayerState().invulnTicks > 0; ++t) {
        world.Step(Hold(0));
    }
    return world.PlayerState().invulnTicks == 0;
}

// 플레이어가 맞거나 limit 틱이 지날 때까지 돌리며, 매 틱 Step 전에 보스 공격 상자가 켜져 있었는지(지난 틱 끝 프레임)와 맞았는지가 같은지 본다.
// 상자가 켜진 틱 수를 armedTicks 에 더한다
bool StepRamUntilHurt(sideview::World& world, size_t boss, int limit, int& armedTicks, bool& hurt, std::string& reason) {
    const int hp = world.PlayerState().hp;
    hurt = false;
    for (int t = 0; t < limit && !hurt; ++t) {
        sideview::HitBox box;
        const bool armed = world.MobAttackBox(world.Mobs()[boss], box);
        const bool touching = armed && sideview::BoxesOverlap(world.PlayerState().body, box);
        armedTicks += armed ? 1 : 0;
        world.Step(Hold(0));
        hurt = world.PlayerState().hp < hp;
        if (hurt != touching) {
            reason = touching ? "켜진 공격 상자에 닿았는데 맞지 않았다" : "공격 상자에 닿지 않았는데 맞았다";
            return false;
        }
        if (hurt && world.PlayerState().hp != hp - world.Mobs()[boss].contactDamage) {
            reason = "공격 상자의 피해가 접촉 피해와 다르다";
            return false;
        }
    }
    return true;
}

// 보스 시트의 attack 상자는 ram 의 찌르는 프레임(같은 이름 이벤트)에서만 켜지고 바라보는 쪽 몸통 밖까지 나가며, 세로로는 피벗을 몸통 아래에 맞춘 자리다.
// 켜진 상자에 닿으면 몸통에 닿지 않아도 접촉 피해를 받고, 상자 끝보다 멀면 맞지 않는다. 반대쪽을 보면 상자도 뒤집힌다
bool RunMobAttackBoxTest(std::string& reason) {
    sideview::World world;
    std::string module(kRamScript);
    for (const sideview::SpawnGlyph& glyph : sideview::SpawnGlyphs()) {
        if (std::string_view(glyph.script) != "Boss") {
            module += "script " + std::string(glyph.script) + " { initial state Idle { } }\n";
        }
    }
    std::string err;
    if (!world.LoadSource(module, err) || !world.LoadRoomText("test", kRamRoom, err) ||
        !world.LoadSprites(SideviewAssets(), err)) {
        reason = err;
        return false;
    }
    if (BossIndex(world) < 0 || !StepUntilGrounded(world, Hold(0))) {
        reason = "검사 배치가 틀렸다: 보스가 나오지 않았거나 플레이어가 서지 않았다";
        return false;
    }
    const size_t index = static_cast<size_t>(BossIndex(world));
    const sideview::Mob& boss = world.Mobs()[index];
    const sideview::Player& player = world.PlayerState();
    const framework::SpriteAnimSet& set = *boss.anim.animator.Set();
    const int attackEvent = set.FindEvent(sideview::kAttackBox);
    const int boxIndex = set.FindBox(sideview::kAttackBox);
    if (boxIndex < 0 || attackEvent < 0 || set.FindClip("ram") < 0 || boss.contactDamage <= 0) {
        reason = "보스 시트에 ram 태그나 attack 상자·이벤트가 없거나 접촉 피해가 없다";
        return false;
    }

    // 멀리 있는 동안: 상자는 지금 프레임에 attack 이벤트가 있을 때만 켜지고, 켜지면 플레이어 쪽(왼쪽) 몸통 밖으로 나간다
    sideview::HitBox reach;
    bool sawOn = false;
    bool sawOff = false;
    for (int t = 0; t < kTickLimit && !(sawOn && sawOff); ++t) {
        world.Step(Hold(0));
        sideview::HitBox box;
        const bool on = world.MobAttackBox(boss, box);
        if (on != boss.anim.animator.HasEvent(attackEvent)) {
            reason = "공격 상자 켜짐이 지금 프레임의 attack 이벤트와 다르다";
            return false;
        }
        if (on && !(sideview::Left(box) < sideview::Left(boss.body))) {
            reason = "왼쪽을 보는 보스의 공격 상자가 몸통 왼쪽 밖으로 나가지 않는다";
            return false;
        }
        // 세로 자리는 슬라이스 사각형을 피벗(캔버스 안)이 몸통 아래에 오도록 옮긴 자리다
        const framework::AnimRect& slice = set.boxes[static_cast<size_t>(boxIndex)].frames[static_cast<size_t>(boss.anim.animator.Frame())];
        const float sliceTop = sideview::Bottom(boss.body) + static_cast<float>(slice.y - set.pivotY);
        if (on && (std::abs(sideview::Top(box) - sliceTop) > kEps || std::abs(box.h - static_cast<float>(slice.h)) > kEps)) {
            reason = "공격 상자의 세로 자리가 피벗을 몸통 아래에 맞춘 슬라이스 자리와 다르다";
            return false;
        }
        sawOn = sawOn || on;
        sawOff = sawOff || !on;
        reach = on ? box : reach;
    }
    if (!sawOn || !sawOff || player.hp != kTuning.playerMaxHp) {
        reason = "공격 상자가 켜졌다 꺼지지 않았거나 멀리 있는 플레이어가 맞았다";
        return false;
    }

    // 몸통 왼쪽 1px 밖에 세우면 상자가 켜진 틱 다음에 맞는다(몸통에는 닿지 않는다)
    const float pw = player.body.w;
    const float ph = player.body.h;
    PlacePlayer(world, sideview::Left(boss.body) - 1.0f - pw, kFloorTop - ph);
    if (sideview::BoxesOverlap(player.body, boss.body) || !sideview::BoxesOverlap(player.body, reach)) {
        reason = "검사 배치가 틀렸다: 몸통에 닿았거나 상자에 닿지 않는 자리다";
        return false;
    }
    int armed = 0;
    bool hurt = false;
    if (!StepRamUntilHurt(world, index, kTickLimit, armed, hurt, reason)) {
        return false;
    }
    if (!hurt) {
        reason = "상자에 닿는 자리에서 맞지 않았다";
        return false;
    }

    // 상자 끝보다 1px 멀면 찌르기를 두 번 넘게 보는 동안 맞지 않는다
    if (!StepUntilVulnerable(world)) {
        reason = "무적이 끝나지 않았다";
        return false;
    }
    PlacePlayer(world, sideview::Left(reach) - 1.0f - pw, kFloorTop - ph);
    armed = 0;
    int cycles = 0;
    for (int t = 0; t < kTickLimit && cycles < 2; ++t) {
        const int before = armed;
        if (!StepRamUntilHurt(world, index, 1, armed, hurt, reason)) {
            return false;
        }
        if (hurt) {
            reason = "상자 끝보다 먼 자리에서 맞았다";
            return false;
        }
        // 켜진 구간이 끝날 때마다 한 번으로 센다
        sideview::HitBox box;
        cycles += (armed > before && !world.MobAttackBox(boss, box)) ? 1 : 0;
    }
    if (cycles < 2) {
        reason = "검사 배치가 틀렸다: 찌르기를 두 번 보지 못했다";
        return false;
    }

    // 오른쪽에 세우면 다음 찌르기부터 오른쪽을 보고, 상자가 몸통 오른쪽 밖으로 나가 맞힌다
    PlacePlayer(world, sideview::Right(boss.body) + 1.0f, kFloorTop - ph);
    if (!StepRamUntilHurt(world, index, kTickLimit, armed, hurt, reason)) {
        return false;
    }
    sideview::HitBox mirrored;
    if (!hurt || boss.body.facing != 1) {
        reason = "오른쪽을 본 보스의 공격 상자에 맞지 않았다";
        return false;
    }
    for (int t = 0; t < kTickLimit && !world.MobAttackBox(boss, mirrored); ++t) {
        world.Step(Hold(0));
    }
    if (!(sideview::Right(mirrored) > sideview::Right(boss.body)) ||
        std::abs((sideview::Right(mirrored) - boss.body.x) - (boss.body.x - sideview::Left(reach))) > kEps) {
        reason = "오른쪽을 본 보스의 공격 상자가 몸통 가운데를 지나는 축에 비친 자리가 아니다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 보상이 있는 보스 방의 보스를 쓰러뜨리면 어빌리티를 얻고 알림이 뜬다. 다시 시작해도 남고 Reset 이 지운다
bool RunBossUnlocksAbilityTest(std::string& reason) {
    sideview::World world;
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_SIDEVIEW_DIR) / "Scripts", err) || !world.LoadRooms(BossRooms(), err)) {
        reason = err;
        return false;
    }
    constexpr sideview::Ability kSlide = sideview::Ability::Slide;
    if (world.HasAbility(kSlide) || world.AbilityBannerTicks() != 0) {
        reason = "처음부터 어빌리티가 있거나 알림이 떠 있다";
        return false;
    }
    const float doorX = framework::CenterFromMinEdge(static_cast<float>(kTileSize), kTuning.playerWidth);
    const float standY = kFloorTop - kTuning.playerHeight * 0.5f;
    world.WarpTo(kArenaIndex, doorX, standY);
    // 보스 체력은 스크립트가 처음 돌 때 정한다
    world.Step(Hold(0));
    const int boss = BossIndex(world);
    if (boss < 0 || world.Mobs()[static_cast<size_t>(boss)].hp < 2) {
        reason = "검사 배치가 틀렸다: 보스가 나오지 않았거나 체력이 너무 적다";
        return false;
    }
    world.DamageMob(static_cast<size_t>(boss), 1);
    if (world.HasAbility(kSlide)) {
        reason = "보스가 쓰러지기 전에 어빌리티를 얻었다";
        return false;
    }
    world.DamageMob(static_cast<size_t>(boss), world.Mobs()[static_cast<size_t>(boss)].hp);
    if (!world.HasAbility(kSlide) || world.AbilityBannerTicks() != kTuning.abilityBannerTicks || world.BannerAbility() != kSlide) {
        reason = "보스를 쓰러뜨렸는데 어빌리티를 얻지 않았거나 알림이 뜨지 않았다";
        return false;
    }
    world.Step(Hold(0));
    if (world.AbilityBannerTicks() != kTuning.abilityBannerTicks - 1) {
        reason = "어빌리티 알림이 틱마다 줄지 않는다";
        return false;
    }
    world.WarpTo(kArenaIndex, doorX, standY);
    if (!world.HasAbility(kSlide)) {
        reason = "다시 시작했더니 어빌리티가 사라졌다";
        return false;
    }
    world.Reset();
    if (world.HasAbility(kSlide) || world.AbilityBannerTicks() != 0) {
        reason = "Reset 뒤에도 어빌리티나 알림이 남았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 왼쪽에 한 칸 높이 통로(천장 2~7열)가 있고 플레이어 오른쪽은 트인 바닥이다
constexpr std::string_view kSlideRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.######...........#\n"
    "#...........P......#\n"
    "####################\n";
constexpr float kSlideTunnelLeft = 2.0f * kTileSize;
constexpr float kSlideTunnelRight = 8.0f * kTileSize;

sideview::Input PressSlide(int moveX) { return {moveX, false, false, true, true}; }

bool FeetOnFloor(const sideview::Body& body) { return std::fabs(Bottom(body) - kFloorTop) < kEps; }

bool IsSlideHeight(const sideview::Body& body) { return std::fabs(body.h - kTuning.slideHeight) < kEps; }

// 슬라이드를 얻기 전에는 아래+대시가 대시이고 선 키로는 통로에 들어가지 못한다. 얻은 뒤에는 발을 둔 채 키가 slideHeight 로 낮아져
// slideTicks 틱 동안 slideSpeed 로 미끄러지고, 천장 밑에서는 시간이 지나도 기어가 통로를 나온 뒤 일어선다
bool RunSlideLowPassageTest(std::string& reason) {
    sideview::World world;
    if (!MakeWorld(world, kSlideRoom, reason)) {
        return false;
    }
    const sideview::Player& player = world.PlayerState();
    const sideview::Body& body = player.body;
    if (!StepUntilGrounded(world, Hold(0))) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았다";
        return false;
    }
    world.Step(PressSlide(-1));
    if (player.sliding || player.dashTicks <= 0 || std::fabs(body.h - kTuning.playerHeight) > kEps) {
        reason = "슬라이드를 얻기 전에 아래+대시가 대시가 아니었다";
        return false;
    }
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(-1));
    }
    if (Left(body) < kSlideTunnelRight - kEps || !FeetOnFloor(body)) {
        reason = "선 키로 한 칸 높이 통로에 들어갔다";
        return false;
    }

    world.UnlockAbility(sideview::Ability::Slide);
    const float x0 = body.x;
    world.Step(PressSlide(1));
    for (int t = 1; t <= kTuning.slideTicks; ++t) {
        if (!player.sliding || !IsSlideHeight(body) || !FeetOnFloor(body)) {
            reason = "슬라이드 중에 키가 slideHeight 가 아니거나 발이 바닥에서 떨어졌다";
            return false;
        }
        if (t < kTuning.slideTicks) {
            world.Step(Hold(0));
        }
    }
    const float slid = x0 + static_cast<float>(kTuning.slideTicks) * PerTick(kTuning.slideSpeed);
    if (std::fabs(body.x - slid) > kEps || body.facing != 1) {
        reason = "slideTicks 틱 동안 누른 쪽으로 slideSpeed 로 미끄러지지 않았다";
        return false;
    }
    world.Step(Hold(0));
    if (player.sliding || std::fabs(body.h - kTuning.playerHeight) > kEps || !FeetOnFloor(body) || std::fabs(body.x - slid) > kEps) {
        reason = "트인 곳에서 slideTicks 뒤에 제자리에서 일어서지 않았다";
        return false;
    }

    PlacePlayer(world, kSlideTunnelRight + 2.0f, kFloorTop - kTuning.playerHeight);
    if (!StepUntilGrounded(world, Hold(0))) {
        reason = "검사 배치가 틀렸다: 통로 입구에서 바닥에 서지 않았다";
        return false;
    }
    world.Step(PressSlide(-1));
    bool crawled = false;
    for (int t = 0; t < kTickLimit && player.sliding; ++t) {
        const bool underCeiling = Left(body) < kSlideTunnelRight && Right(body) > kSlideTunnelLeft;
        if (underCeiling && (!IsSlideHeight(body) || !FeetOnFloor(body))) {
            reason = "천장 밑에서 키가 slideHeight 가 아니거나 발이 바닥에서 떨어졌다";
            return false;
        }
        crawled = crawled || (underCeiling && player.slideTicks == 0);
        world.Step(Hold(0));
    }
    if (!crawled || player.sliding || std::fabs(body.h - kTuning.playerHeight) > kEps ||
        Right(body) > kSlideTunnelLeft + kEps || !FeetOnFloor(body)) {
        reason = "slideTicks 가 지나도 천장 밑에서 기어가 통로 반대쪽으로 나와 일어서지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// A 왼쪽 문과 B 오른쪽 문이 한 칸 높이 통로 끝에 있다. A 시작점은 미끄러지면 통로에 닿는 자리이고, B 트인 곳에 잡몹 하나
constexpr std::string_view kSlideDoorRoomA =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "|#####.............#\n"
    "|......P...........#\n"
    "####################\n"
    "\n"
    "left = B\n";
constexpr std::string_view kSlideDoorRoomB =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..............####|\n"
    "#..w...............|\n"
    "####################\n"
    "\n"
    "right = A\n";
constexpr float kSlideDoorTunnelEndA = 6.0f * kTileSize;    // A 통로 오른쪽 끝
constexpr float kSlideDoorTunnelStartB = 15.0f * kTileSize;  // B 통로 왼쪽 끝

// 기어가며 문을 지나면 건너편 통로에 기어가는 자세로 들어온다. 통로 안 입구에서 다시 시작하면 기어가는 자세로 시작하고,
// 기어가는 동안은 누른 쪽으로 돌아 문으로 되돌아갈 수 있다
bool RunSlideDoorTunnelTest(std::string& reason) {
    sideview::World world;
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_SIDEVIEW_DIR) / "Scripts", err) ||
        !world.LoadRooms({{"A", std::string(kSlideDoorRoomA)}, {"B", std::string(kSlideDoorRoomB)}}, err)) {
        reason = err;
        return false;
    }
    world.UnlockAbility(sideview::Ability::Slide);
    const sideview::Player& player = world.PlayerState();
    const sideview::Body& body = player.body;
    if (!StepUntilGrounded(world, Hold(0))) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았다";
        return false;
    }
    world.Step(PressSlide(-1));
    if (!StepUntilTransition(world, -1)) {
        reason = "통로 끝의 문으로 전환이 시작되지 않았다";
        return false;
    }
    for (int t = 0; t < kTickLimit && Phase(world) != sideview::TransitionPhase::None; ++t) {
        world.Step(Hold(0));
    }
    const float entryX = body.x;
    if (world.CurrentRoom().name != "B" || !player.sliding || !IsSlideHeight(body) || !FeetOnFloor(body) || body.facing != -1) {
        reason = "문을 지나 B 의 통로에 기어가는 자세로 들어오지 않았다";
        return false;
    }
    for (int t = 0; t < kTickLimit && player.sliding; ++t) {
        world.Step(Hold(0));
    }
    if (player.sliding || Right(body) > kSlideDoorTunnelStartB + kEps || !FeetOnFloor(body)) {
        reason = "B 통로를 기어 나와 일어서지 않았다";
        return false;
    }
    if (OverlapUntilDead(world, reason) < 0) {
        return false;
    }
    for (int t = 0; t < kTuning.respawnTicks; ++t) {
        world.Step(Hold(0));
    }
    if (player.deadTicks != 0 || world.CurrentRoom().name != "B" || !player.sliding || !IsSlideHeight(body) ||
        !FeetOnFloor(body) || std::fabs(body.x - entryX) > kEps) {
        reason = "서지 못하는 통로 안 입구에서 기어가는 자세로 다시 시작하지 않았다";
        return false;
    }
    // 다시 시작한 스크립트도 기어가는 상태로 들어가 점프를 받지 않는다
    world.Step(Hold(0));
    world.Step(PressJump(0));
    if (!player.sliding || !FeetOnFloor(body)) {
        reason = "다시 시작한 뒤 기어가는 중에 누른 점프가 나갔다";
        return false;
    }
    if (!StepUntilTransition(world, 1)) {
        reason = "기어가는 중에 누른 쪽으로 돌아 문으로 가지 못했다";
        return false;
    }
    for (int t = 0; t < kTickLimit && Phase(world) != sideview::TransitionPhase::None; ++t) {
        world.Step(Hold(0));
    }
    if (world.CurrentRoom().name != "A" || !player.sliding || !IsSlideHeight(body) || !FeetOnFloor(body) || body.facing != 1) {
        reason = "문을 지나 A 의 통로에 기어가는 자세로 돌아오지 않았다";
        return false;
    }
    for (int t = 0; t < kTickLimit && player.sliding; ++t) {
        world.Step(Hold(0));
    }
    if (player.sliding || Left(body) < kSlideDoorTunnelEndA - kEps || std::fabs(body.h - kTuning.playerHeight) > kEps ||
        !FeetOnFloor(body)) {
        reason = "A 통로를 기어 나와 일어서지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunRoomLinkErrorsTest(std::string& reason) {
    // 오류가 난 방 묶음은 받지 않고 돌던 묶음을 둔다
    sideview::World world;
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_SIDEVIEW_DIR) / "Scripts", err) || !world.LoadRooms(DoorRooms(), err)) {
        reason = err;
        return false;
    }
    auto replaced = [](std::string_view text, std::string_view from, std::string_view to) {
        std::string s(text);
        const size_t at = s.find(from);
        s.replace(at, from.size(), to);
        return s;
    };
    struct Case {
        const char* what;
        std::vector<sideview::RoomSource> rooms;
        const char* expect;
    };
    const std::string a(kDoorRoomA);
    const std::string b(kDoorRoomB);
    const std::string c(kDoorRoomC);
    // 오른쪽 문도 B 로 잇는 C. B 의 왼쪽 문을 C 로 돌리면 B·C 끼리는 서로 맞물리고 A 의 오른쪽 문만 어긋난다
    std::string cWithRightDoor = c;
    for (int i = 0; i < 4; ++i) {
        cWithRightDoor = replaced(cWithRightDoor, "|..................#", "|..................|");
    }
    cWithRightDoor += "right = B\n";
    const std::vector<Case> cases = {
        {"가운데 열의 문", {{"A", replaced(a, "#.P......w", "#.P..|...w")}, {"B", b}, {"C", c}}, "끝 열"},
        {"한 줄짜리 문", {{"A", replaced(replaced(replaced(a, "#..................|", "#..................#"), "#..................|", "#..................#"), "#..................|", "#..................#")}, {"B", b}, {"C", c}}, "줄 이상"},
        {"연결 줄 없는 문", {{"A", replaced(a, "right = B", "")}, {"B", b}, {"C", c}}, "이어지는 방"},
        {"문 없는 연결", {{"A", a + "left = B\n"}, {"B", b}, {"C", c}}, "문이 없는데"},
        {"모르는 연결 줄", {{"A", a + "up = B\n"}, {"B", b}, {"C", c}}, "빈 줄과"},
        {"없는 방", {{"A", replaced(a, "right = B", "right = Z")}, {"B", b}, {"C", c}}, "찾을 수 없다"},
        {"한쪽만 이은 문", {{"A", a}, {"B", replaced(b, "left = A", "left = C")}, {"C", cWithRightDoor}}, "이어지지 않는다"},
        {"줄이 다른 문", {{"A", replaced(a, "#..................|", "#..................#")}, {"B", b}, {"C", c}}, "줄이 다르다"},
        {"시작점 없음", {{"A", replaced(a, "#.P", "#..")}, {"B", b}, {"C", c}}, "있는 방이 없다"},
        {"시작점 둘", {{"A", a}, {"B", replaced(b, "|....w", "|.P..w")}, {"C", c}}, "두 방"},
    };
    for (const Case& test : cases) {
        err.clear();
        if (world.LoadRooms(test.rooms, err) || err.find(test.expect) == std::string::npos) {
            reason = std::string(test.what) + ": 받아들였거나 오류가 다르다(" + err + ")";
            return false;
        }
        if (world.Rooms().size() != 3 || world.CurrentRoom().name != "A") {
            reason = std::string(test.what) + ": 실패한 묶음이 돌던 묶음을 바꿨다";
            return false;
        }
    }
    return true;
}

bool RunRoomTorchTest(std::string& reason) {
    // 횃불 글자는 읽은 순서대로 남고 그 칸은 빈칸이다
    std::string text(kFlatRoom);
    text[text.find("#...") + 3] = '*';
    text[text.rfind("..#") + 1] = '*';
    sideview::Room room;
    std::string err;
    if (!sideview::ParseRoom("x", text, room, err)) {
        reason = err;
        return false;
    }
    const std::vector<sideview::Torch> expected = {{3, 1}, {18, 8}};
    if (room.torches != expected) {
        reason = "횃불 위치·순서가 다르다";
        return false;
    }
    for (const sideview::Torch& torch : room.torches) {
        if (room.IsSolid(torch.tx, torch.ty) || room.IsOneWay(torch.tx, torch.ty)) {
            reason = "횃불 칸이 빈칸이 아니다";
            return false;
        }
    }
    return true;
}

bool RunRoomParseErrorsTest(std::string& reason) {
    sideview::Room room;
    std::string err;
    std::string twoPlayers(kFlatRoom);
    twoPlayers[twoPlayers.find('.')] = 'P';
    if (sideview::ParseRoom("x", twoPlayers, room, err) || err.find("'P'") == std::string::npos) {
        reason = "플레이어 시작점이 둘인 방을 받아들였다";
        return false;
    }
    std::string badGlyph(kFlatRoom);
    badGlyph[badGlyph.find('.')] = '?';
    if (sideview::ParseRoom("x", badGlyph, room, err) || err.find("'?'") == std::string::npos) {
        reason = "모르는 글자가 있는 방을 받아들였다";
        return false;
    }
    // 완만한 경사의 반칸 변은 같은 높이 변과 맞닿아야 하고, 반칸 블록은 혼자 놓아도 된다
    std::string brokenGentle(kFlatRoom);
    brokenGentle[brokenGentle.find("P.") + 3] = 'r';
    if (sideview::ParseRoom("x", brokenGentle, room, err) || err.find("칸 (5, 8): 완만한 경사") == std::string::npos) {
        reason = "반칸 변이 끊긴 완만한 경사를 받아들였다(" + err + ")";
        return false;
    }
    std::string loneHalf(kFlatRoom);
    loneHalf[loneHalf.find("P.") + 3] = '_';
    if (!sideview::ParseRoom("x", loneHalf, room, err) || room.ShapeAt(5, 8) != framework::TileShape::HalfBlock) {
        reason = "혼자 놓은 반칸 블록을 읽지 못했다: " + err;
        return false;
    }
    std::string twoBosses(kFlatRoom);
    twoBosses[twoBosses.find('.')] = 'B';
    twoBosses[twoBosses.find('.')] = 'B';
    if (sideview::ParseRoom("x", twoBosses, room, err) || err.find("보스") == std::string::npos) {
        reason = "보스 스폰이 둘인 방을 받아들였다";
        return false;
    }
    std::string oneBoss(kFlatRoom);
    oneBoss[oneBoss.find('.')] = 'B';
    if (!sideview::ParseRoom("x", oneBoss + "\nability = Slide\n", room, err) || room.reward != sideview::Ability::Slide) {
        reason = "보스 방의 ability 줄을 읽지 못했다: " + err;
        return false;
    }
    if (sideview::ParseRoom("x", std::string(kFlatRoom) + "ability = Slide\n", room, err) || err.find("ability") == std::string::npos) {
        reason = "보스가 없는 방의 ability 줄을 받아들였다";
        return false;
    }
    if (sideview::ParseRoom("x", oneBoss + "ability = Fly\n", room, err) || err.find("'Fly'") == std::string::npos) {
        reason = "모르는 어빌리티를 받아들였다";
        return false;
    }
    if (sideview::ParseRoom("x", oneBoss + "ability = Slide\nability = Slide\n", room, err) ||
        err.find("두 번") == std::string::npos) {
        reason = "ability 줄이 둘인 방을 받아들였다";
        return false;
    }
    const std::string_view nineLines = kFlatRoom.substr(0, kFlatRoom.rfind('\n', kFlatRoom.size() - 2) + 1);
    if (sideview::ParseRoom("x", nineLines, room, err) || err.find("줄") == std::string::npos) {
        reason = "줄 수가 모자란 방을 받아들였다";
        return false;
    }
    return true;
}

// LDtk 프로젝트 고정 데이터. 로더가 읽는 필드만 적은 최소 JSON 을 만든다
struct LdtkEntity {
    std::string name;
    int px = 0;
    int py = 0;
    float pivotX = 0.5f;
    float pivotY = 1.0f;
    int w = kTileSize;
    int h = kTileSize;
};

struct LdtkLevel {
    std::string name;
    std::vector<std::string> rows;  // '#' Solid(1), '=' OneWay(2), '|' Door(3), '~' Lava(4, 정의에만 있는 값), '/' SlopeUpRight(5),
                                    // '\\' SlopeUpLeft(6), 'r' GentleUpRightLow(7), 'R' GentleUpRightHigh(8), 'l' GentleUpLeftLow(9),
                                    // 'L' GentleUpLeftHigh(10), '_' HalfBlock(11), 그 밖은 빈칸
    std::vector<LdtkEntity> entities;
    std::vector<std::string> fields;  // fieldInstances 원소 JSON
    std::string collisionName = "Collision";
    std::vector<std::string> topLayers;     // 파일에서 Entities·Collision 앞(위)에 둘 레이어 인스턴스 JSON
    std::string collisionTiles;             // Collision 레이어 인스턴스 끝에 붙일 키(자동 레이어 규칙의 타일셋·타일)
    std::vector<std::string> bottomLayers;  // 파일에서 Collision 뒤(아래)에 둘 레이어 인스턴스 JSON
};

std::string LdtkStringField(std::string_view id, std::string_view type, std::string_view value) {
    return "{\"__identifier\":\"" + std::string(id) + "\",\"__type\":\"" + std::string(type) + "\",\"__value\":\"" +
           std::string(value) + "\"}";
}

// 아래 가운데가 칸 (tx, ty)의 바닥 가운데에 오도록 기준점·크기에 맞춰 px 를 정한 엔티티
LdtkEntity LdtkEntityAt(std::string name, int tx, int ty, float pivotX, float pivotY, int w = kTileSize, int h = kTileSize) {
    const float left = static_cast<float>(tx * kTileSize + kTileSize / 2) - static_cast<float>(w) * 0.5f;
    const float top = static_cast<float>((ty + 1) * kTileSize - h);
    return {std::move(name), static_cast<int>(left + pivotX * static_cast<float>(w)),
            static_cast<int>(top + pivotY * static_cast<float>(h)), pivotX, pivotY, w, h};
}

// tilesets 는 defs.tilesets 원소 JSON(쉼표로 이음)이다. 비면 키를 넣지 않는다
std::string LdtkProjectJson(const std::vector<LdtkLevel>& levels, int grid = kTileSize, const std::string& tilesets = "") {
    const std::string g = std::to_string(grid);
    std::string json = "{\"jsonVersion\":\"1.5.3\",\"defs\":{\"layers\":["
                       "{\"uid\":1,\"identifier\":\"Collision\",\"__type\":\"IntGrid\",\"gridSize\":" + g +
                       ",\"intGridValues\":[{\"value\":1,\"identifier\":\"Solid\"},{\"value\":2,\"identifier\":\"OneWay\"},"
                       "{\"value\":3,\"identifier\":\"Door\"},{\"value\":4,\"identifier\":\"Lava\"},"
                       "{\"value\":5,\"identifier\":\"SlopeUpRight\"},{\"value\":6,\"identifier\":\"SlopeUpLeft\"},"
                       "{\"value\":7,\"identifier\":\"GentleUpRightLow\"},{\"value\":8,\"identifier\":\"GentleUpRightHigh\"},"
                       "{\"value\":9,\"identifier\":\"GentleUpLeftLow\"},{\"value\":10,\"identifier\":\"GentleUpLeftHigh\"},"
                       "{\"value\":11,\"identifier\":\"HalfBlock\"}]},"
                       "{\"uid\":2,\"identifier\":\"Entities\",\"__type\":\"Entities\",\"gridSize\":" + g +
                       ",\"intGridValues\":[]}]" + (tilesets.empty() ? std::string() : ",\"tilesets\":[" + tilesets + "]") +
                       "},\"levels\":[";
    for (size_t li = 0; li < levels.size(); ++li) {
        const LdtkLevel& level = levels[li];
        const int height = static_cast<int>(level.rows.size());
        const int width = height > 0 ? static_cast<int>(level.rows.front().size()) : 0;
        std::string csv;
        for (const std::string& row : level.rows) {
            for (const char c : row) {
                const char* value = c == '#'    ? "1"
                                    : c == '='  ? "2"
                                    : c == '|'  ? "3"
                                    : c == '~'  ? "4"
                                    : c == '/'  ? "5"
                                    : c == '\\' ? "6"
                                    : c == 'r'  ? "7"
                                    : c == 'R'  ? "8"
                                    : c == 'l'  ? "9"
                                    : c == 'L'  ? "10"
                                    : c == '_'  ? "11"
                                                : "0";
                csv += (csv.empty() ? "" : ",") + std::string(value);
            }
        }
        std::string entities;
        for (const LdtkEntity& e : level.entities) {
            entities += (entities.empty() ? "" : ",") + std::string("{\"__identifier\":\"") + e.name + "\",\"iid\":\"e\",\"px\":[" +
                        std::to_string(e.px) + "," + std::to_string(e.py) + "],\"__pivot\":[" + std::to_string(e.pivotX) + "," +
                        std::to_string(e.pivotY) + "],\"width\":" + std::to_string(e.w) + ",\"height\":" + std::to_string(e.h) +
                        ",\"__grid\":[" + std::to_string((e.px - (e.pivotX == 1.0f ? 1 : 0)) / grid) + "," +
                        std::to_string((e.py - (e.pivotY == 1.0f ? 1 : 0)) / grid) + "],\"fieldInstances\":[]}";
        }
        std::string fields;
        for (const std::string& f : level.fields) {
            fields += (fields.empty() ? "" : ",") + f;
        }
        const std::string size = ",\"__gridSize\":" + g + ",\"__cWid\":" + std::to_string(width) + ",\"__cHei\":" +
                                 std::to_string(height) + ",\"__pxTotalOffsetX\":0,\"__pxTotalOffsetY\":0";
        std::string top;
        for (const std::string& layer : level.topLayers) {
            top += layer + ",";
        }
        std::string bottom;
        for (const std::string& layer : level.bottomLayers) {
            bottom += "," + layer;
        }
        json += (li == 0 ? "" : ",") + std::string("{\"identifier\":\"") + level.name + "\",\"iid\":\"l" + std::to_string(li) +
                "\",\"worldX\":0,\"worldY\":0,\"pxWid\":" + std::to_string(width * grid) + ",\"pxHei\":" +
                std::to_string(height * grid) + ",\"fieldInstances\":[" + fields + "],\"layerInstances\":[" + top +
                "{\"__identifier\":\"Entities\",\"__type\":\"Entities\",\"layerDefUid\":2" + size +
                ",\"intGridCsv\":[],\"entityInstances\":[" + entities + "]},"
                "{\"__identifier\":\"" + level.collisionName + "\",\"__type\":\"IntGrid\",\"layerDefUid\":1" + size +
                ",\"intGridCsv\":[" + csv + "],\"entityInstances\":[]" + level.collisionTiles + "}" + bottom + "]}";
    }
    return json + "]}";
}

// 방 텍스트를 같은 내용의 LDtk 레벨로 옮긴다. 엔티티는 거꾸로 넣어 읽기 순서 정렬을 거치게 하고, 종류마다 기준점·크기를 달리해
// 칸 계산이 기준점·크기와 상관없는지 본다
LdtkLevel LdtkLevelFromText(std::string_view name, std::string_view text) {
    LdtkLevel level;
    level.name = std::string(name);
    size_t pos = 0;
    int lineNo = 0;
    while (pos < text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        const std::string line(text.substr(pos, end - pos));
        pos = end + 1;
        if (lineNo++ < sideview::kRoomHeight) {
            level.rows.push_back(line);
            continue;
        }
        const size_t eq = line.find(" = ");
        if (eq == std::string::npos) {
            continue;
        }
        const std::string key = line.substr(0, eq);
        const std::string value = line.substr(eq + 3);
        if (key == "ability") {
            level.fields.push_back(LdtkStringField("Ability", "LocalEnum.Ability", value));
        } else {
            level.fields.push_back(LdtkStringField(key == "left" ? "Left" : "Right", "String", value));
        }
    }
    for (int ty = 0; ty < static_cast<int>(level.rows.size()); ++ty) {
        for (int tx = 0; tx < static_cast<int>(level.rows[static_cast<size_t>(ty)].size()); ++tx) {
            switch (level.rows[static_cast<size_t>(ty)][static_cast<size_t>(tx)]) {
                case 'P': level.entities.push_back(LdtkEntityAt("Player", tx, ty, 0.5f, 0.5f)); break;
                case '*': level.entities.push_back(LdtkEntityAt("Torch", tx, ty, 0.0f, 0.0f)); break;
                case 'w': level.entities.push_back(LdtkEntityAt("Walker", tx, ty, 0.5f, 1.0f)); break;
                case 't': level.entities.push_back(LdtkEntityAt("Turret", tx, ty, 1.0f, 1.0f, 8, 12)); break;
                case 'B': level.entities.push_back(LdtkEntityAt("Boss", tx, ty, 0.5f, 1.0f, 2 * kTileSize, 2 * kTileSize)); break;
                default: break;
            }
        }
    }
    std::reverse(level.entities.begin(), level.entities.end());
    return level;
}

bool ParseTextRooms(const std::vector<sideview::RoomSource>& sources, std::vector<sideview::Room>& out, std::string& error) {
    for (const sideview::RoomSource& source : sources) {
        sideview::Room room;
        if (!sideview::ParseRoom(source.name, source.text, room, error)) {
            return false;
        }
        out.push_back(std::move(room));
    }
    return true;
}

bool RunLdtkMatchesTextTest(std::string& reason) {
    // 같은 내용을 방 텍스트와 LDtk 레벨로 적으면 같은 방이 된다(경사를 포함한 타일, 시작점, 스폰 순서와 보스, 횃불, 문 연결, 어빌리티)
    std::string torches(kDeflectRoom);
    torches[torches.find("#...") + 3] = '*';
    torches[torches.rfind("..#") + 1] = '*';
    const std::vector<std::vector<sideview::RoomSource>> sets = {
        DoorRooms(), BossRooms(), {{"T", torches}}, {{"P", std::string(kPatrolRoom)}}, {{"O", std::string(kOneWayRoom)}},
        {{"S", std::string(kSlopeRoom)}}, {{"G", std::string(kGentleSlopeRoom)}}};
    for (const std::vector<sideview::RoomSource>& sources : sets) {
        std::vector<sideview::Room> fromText;
        std::vector<sideview::Room> fromLdtk;
        std::vector<LdtkLevel> levels;
        for (const sideview::RoomSource& source : sources) {
            levels.push_back(LdtkLevelFromText(source.name, source.text));
        }
        std::string err;
        if (!ParseTextRooms(sources, fromText, err) || !sideview::AppendLdtkRooms("test.ldtk", LdtkProjectJson(levels), fromLdtk, err)) {
            reason = sources.front().name + ": " + err;
            return false;
        }
        if (fromText != fromLdtk) {
            reason = sources.front().name + " 묶음: 방 텍스트와 LDtk 레벨에서 읽은 방이 다르다";
            return false;
        }
    }
    return true;
}

bool RunLdtkRoomErrorsTest(std::string& reason) {
    const LdtkLevel flat = LdtkLevelFromText("F", kFlatRoom);
    LdtkLevel boss = flat;
    boss.entities.push_back(LdtkEntityAt("Boss", 10, 8, 0.5f, 1.0f));
    const LdtkLevel doorA = LdtkLevelFromText("A", kDoorRoomA);
    auto with = [](LdtkLevel level, auto&& edit) {
        edit(level);
        return level;
    };
    struct Case {
        const char* what;
        std::string json;
        const char* expect;
    };
    const std::vector<Case> cases = {
        {"모르는 엔티티", LdtkProjectJson({with(flat, [](LdtkLevel& l) { l.entities.push_back(LdtkEntityAt("Ghost", 5, 8, 0.5f, 1.0f)); })}), "모르는 엔티티 Ghost"},
        {"고체 칸의 엔티티", LdtkProjectJson({with(flat, [](LdtkLevel& l) { l.entities.push_back(LdtkEntityAt("Walker", 5, 9, 0.5f, 1.0f)); })}), "빈칸이 아닌"},
        {"방 밖 엔티티", LdtkProjectJson({with(flat, [](LdtkLevel& l) { l.entities.push_back(LdtkEntityAt("Torch", 25, 3, 0.0f, 0.0f)); })}), "방 밖"},
        {"시작점 둘", LdtkProjectJson({with(flat, [](LdtkLevel& l) { l.entities.push_back(LdtkEntityAt("Player", 5, 8, 0.5f, 1.0f)); })}), "Player 엔티티는 한 개까지"},
        {"보스 둘", LdtkProjectJson({with(boss, [](LdtkLevel& l) { l.entities.push_back(LdtkEntityAt("Boss", 14, 8, 0.5f, 1.0f)); })}), "보스 스폰은 한 개까지"},
        {"모르는 Collision 값", LdtkProjectJson({with(flat, [](LdtkLevel& l) { l.rows[8][5] = '~'; })}), "Lava"},
        {"끊긴 완만한 경사", LdtkProjectJson({with(flat, [](LdtkLevel& l) { l.rows[8][5] = 'r'; })}), "칸 (5, 8): 완만한 경사"},
        {"Collision 레이어 없음", LdtkProjectJson({with(flat, [](LdtkLevel& l) { l.collisionName = "Walls"; })}), "Collision 이 없다"},
        {"칸 크기", LdtkProjectJson({flat}, kTileSize / 2), "칸 크기"},
        {"방 높이", LdtkProjectJson({with(flat, [](LdtkLevel& l) { l.rows.pop_back(); })}), "높이"},
        {"방 너비", LdtkProjectJson({with(flat, [](LdtkLevel& l) { for (std::string& r : l.rows) r.pop_back(); })}), "너비"},
        {"가운데 열의 문", LdtkProjectJson({with(flat, [](LdtkLevel& l) { l.rows[7][5] = '|'; l.rows[6][5] = '|'; })}), "끝 열"},
        {"문자열이 아닌 연결", LdtkProjectJson({with(doorA, [](LdtkLevel& l) { l.fields = {"{\"__identifier\":\"Right\",\"__type\":\"Int\",\"__value\":3}"}; })}), "문자열"},
        {"연결 없는 문", LdtkProjectJson({with(doorA, [](LdtkLevel& l) { l.fields.clear(); })}), "이어지는 방(Right)"},
        {"문 없는 연결", LdtkProjectJson({with(flat, [](LdtkLevel& l) { l.fields.push_back(LdtkStringField("Left", "String", "B")); })}), "Left 연결"},
        {"보스 없는 어빌리티", LdtkProjectJson({with(flat, [](LdtkLevel& l) { l.fields.push_back(LdtkStringField("Ability", "LocalEnum.Ability", "Slide")); })}), "Ability 는 보스"},
        {"모르는 어빌리티", LdtkProjectJson({with(boss, [](LdtkLevel& l) { l.fields.push_back(LdtkStringField("Ability", "LocalEnum.Ability", "Fly")); })}), "'Fly'"},
        {"JSON 오류", "{\"jsonVersion\":", "test.ldtk: 1:"},
    };
    for (const Case& test : cases) {
        std::vector<sideview::Room> rooms;
        std::string err;
        if (sideview::AppendLdtkRooms("test.ldtk", test.json, rooms, err) || err.find(test.expect) == std::string::npos ||
            err.rfind("test.ldtk: ", 0) != 0 || !rooms.empty()) {
            reason = std::string(test.what) + ": 받아들였거나 오류가 다르다(" + err + ")";
            return false;
        }
    }
    // 읽기에 실패하면 돌던 방 묶음을 그대로 둔다
    sideview::World world;
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_SIDEVIEW_DIR) / "Scripts", err) || !world.LoadRooms(DoorRooms(), err)) {
        reason = err;
        return false;
    }
    if (world.LoadLdtkRooms("test.ldtk", cases.front().json, err) || world.Rooms().size() != 3 || world.CurrentRoom().name != "A") {
        reason = "실패한 LDtk 프로젝트가 돌던 묶음을 바꿨다";
        return false;
    }
    return true;
}

// 게임 타일셋(Assets/tileset.png)과 같은 격자의 LDtk 타일셋 정의(uid 7). padding 만 바꿔 어긋난 타일셋을 만든다
std::string LdtkGameTileset(int padding = sideview::tileset::kPadding) {
    namespace ts = sideview::tileset;
    return "{\"uid\":7,\"identifier\":\"Tiles\",\"relPath\":\"../Assets/tileset.png\",\"pxWid\":" + std::to_string(ts::kWidth) +
           ",\"pxHei\":" + std::to_string(ts::kHeight) + ",\"tileGridSize\":" + std::to_string(ts::kTileSize) +
           ",\"spacing\":" + std::to_string(ts::kSpacing) + ",\"padding\":" + std::to_string(padding) + "}";
}

// 타일 번호 id 를 (px, py) 에 둔 LDtk 타일 JSON. src 는 게임 타일셋 격자에서 번호로 구하고 srcShift 만큼 어긋나게 할 수 있다
std::string LdtkTile(int px, int py, int id, int flip = 0, int srcShift = 0) {
    namespace ts = sideview::tileset;
    const int sx = ts::kPadding + (id % ts::kColumns) * (ts::kTileSize + ts::kSpacing) + srcShift;
    const int sy = ts::kPadding + (id / ts::kColumns) * (ts::kTileSize + ts::kSpacing);
    return "{\"px\":[" + std::to_string(px) + "," + std::to_string(py) + "],\"src\":[" + std::to_string(sx) + "," + std::to_string(sy) +
           "],\"f\":" + std::to_string(flip) + ",\"t\":" + std::to_string(id) + ",\"d\":[0]}";
}

std::string JoinJson(const std::vector<std::string>& items) {
    std::string out;
    for (const std::string& item : items) {
        out += (out.empty() ? "" : ",") + item;
    }
    return out;
}

// 타일셋 7 을 쓰는 레이어 인스턴스 JSON. type 이 Tiles 면 gridTiles, 아니면 autoLayerTiles 에 타일을 넣는다
std::string LdtkTileLayer(const std::string& name, const std::string& type, const std::vector<std::string>& tiles) {
    const std::string list = JoinJson(tiles);
    return "{\"__identifier\":\"" + name + "\",\"__type\":\"" + type + "\",\"layerDefUid\":9,\"__gridSize\":" +
           std::to_string(kTileSize) + ",\"__cWid\":" + std::to_string(sideview::kViewTilesX) + ",\"__cHei\":" +
           std::to_string(sideview::kRoomHeight) + ",\"__pxTotalOffsetX\":0,\"__pxTotalOffsetY\":0,\"__tilesetDefUid\":7,"
           "\"gridTiles\":[" + (type == "Tiles" ? list : "") + "],\"autoLayerTiles\":[" + (type == "Tiles" ? "" : list) + "]}";
}

// 코드 오토타일: 벽은 트인 쪽 마스크의 돌, 경사는 모양마다 정한 타일, 원웨이는 끝 조각이고, 벽이 아닌 칸마다 뒷벽과 바로 위가 벽이면
// 그림자다. 반칸 블록은 옆 칸이 맞댄 변의 높이가 0 인 쪽이 트인 변형이다. 경사는 칸 높이 전체인 변과 아랫변을 맞댄 벽만 가리고,
// 문 칸에는 칸 패스 타일이 없다
bool RunAutoTilesTest(std::string& reason) {
    namespace ts = sideview::tileset;
    constexpr std::string_view kText =
        "####################\n"
        "#..................#\n"
        "#.....====.........#\n"
        "#..........=.......#\n"
        "#....##............|\n"
        "#....##............|\n"
        "#..................#\n"
        "#_......../##\\.....#\n"
        "#.Pr_R#Ll./##\\._.._#\n"
        "####################\n"
        "right = B\n";
    // 반칸 블록 칸이 옆 칸 쪽으로 트였는지: 옆 칸이 고체가 아니고 맞댄 변의 높이가 0 이다
    auto openToward = [](const sideview::Room& r, int tx, int ty, int side) {
        const framework::TileShape n = r.ShapeAt(tx + side, ty);
        const framework::SlopeEdges e = framework::SlopeEdgesOf(n);
        return n != framework::TileShape::Solid && (side > 0 ? e.left : e.right) == 0;
    };
    sideview::Room room;
    std::string err;
    if (!sideview::ParseRoom("A", kText, room, err)) {
        reason = err;
        return false;
    }
    auto isBack = [](int id) { return id == ts::kBack[0].id || id == ts::kBack[1].id || id == ts::kBack[2].id; };
    size_t b = 0;
    for (int ty = 0; ty < room.height; ++ty) {
        for (int tx = 0; tx < room.width; ++tx) {
            if (room.IsWall(tx, ty)) {
                continue;
            }
            const sideview::RoomTile* base = b < room.backTiles.size() ? &room.backTiles[b++] : nullptr;
            if (!base || base->x != tx * kTileSize || base->y != ty * kTileSize || !isBack(base->id)) {
                reason = "벽이 아닌 칸 (" + std::to_string(tx) + ", " + std::to_string(ty) + ") 에 뒷벽이 없다";
                return false;
            }
            if (room.IsWall(tx, ty - 1)) {
                const sideview::RoomTile* shadow = b < room.backTiles.size() ? &room.backTiles[b++] : nullptr;
                if (!shadow || shadow->x != base->x || shadow->y != base->y || shadow->id != ts::kBackShadow.id) {
                    reason = "벽 바로 밑 칸 (" + std::to_string(tx) + ", " + std::to_string(ty) + ") 에 그림자가 없다";
                    return false;
                }
            }
        }
    }
    if (b != room.backTiles.size()) {
        reason = "뒷벽 패스에 남는 타일이 있다";
        return false;
    }
    auto stoneMask = [](int id) {
        for (int i = 0; i < 32; ++i) {
            if (ts::kStone[i].id == id) {
                return i % 16;
            }
        }
        return -1;
    };
    size_t f = 0;
    for (int ty = 0; ty < room.height; ++ty) {
        for (int tx = 0; tx < room.width; ++tx) {
            int expect = -1;
            const framework::TileShape shape = room.ShapeAt(tx, ty);
            if (room.IsWall(tx, ty)) {
                expect = -2;
            } else if (shape == framework::TileShape::SlopeUpRight) {
                expect = ts::kSlopeUpRight.id;
            } else if (shape == framework::TileShape::SlopeUpLeft) {
                expect = ts::kSlopeUpLeft.id;
            } else if (shape == framework::TileShape::GentleUpRightLow) {
                expect = ts::kGentleUpRightLow.id;
            } else if (shape == framework::TileShape::GentleUpRightHigh) {
                expect = ts::kGentleUpRightHigh.id;
            } else if (shape == framework::TileShape::GentleUpLeftLow) {
                expect = ts::kGentleUpLeftLow.id;
            } else if (shape == framework::TileShape::GentleUpLeftHigh) {
                expect = ts::kGentleUpLeftHigh.id;
            } else if (shape == framework::TileShape::HalfBlock) {
                expect = ts::kHalfBlock[(openToward(room, tx, ty, -1) ? 1 : 0) | (openToward(room, tx, ty, 1) ? 2 : 0)].id;
            } else if (room.IsOneWay(tx, ty)) {
                expect = !room.IsOneWay(tx - 1, ty) ? ts::kPlatformLeft.id : (!room.IsOneWay(tx + 1, ty) ? ts::kPlatformRight.id : ts::kPlatformMid.id);
            }
            if (expect == -1) {
                continue;
            }
            const sideview::RoomTile* tile = f < room.frontTiles.size() ? &room.frontTiles[f++] : nullptr;
            const std::string at = "칸 (" + std::to_string(tx) + ", " + std::to_string(ty) + ")";
            if (!tile || tile->x != tx * kTileSize || tile->y != ty * kTileSize) {
                reason = at + " 에 칸 패스 타일이 없다";
                return false;
            }
            if (expect == -2) {
                const int mask = (room.WallExposed(tx, ty, 0, -1) ? 1 : 0) | (room.WallExposed(tx, ty, 1, 0) ? 2 : 0) |
                                 (room.WallExposed(tx, ty, 0, 1) ? 4 : 0) | (room.WallExposed(tx, ty, -1, 0) ? 8 : 0);
                if (stoneMask(tile->id) != mask) {
                    reason = at + " 의 돌이 트인 쪽 마스크와 다르다";
                    return false;
                }
            } else if (tile->id != expect) {
                reason = at + " 의 경사·발판 타일이 다르다";
                return false;
            }
        }
    }
    if (f != room.frontTiles.size()) {
        reason = "칸 패스에 남는 타일이 있다";
        return false;
    }
    // 경사의 높은 쪽 변에 붙은 벽(11, 7)은 위만 트였고, 경사 밑 바닥(10, 9)은 위가 트이지 않았다. 완만한 경사 위 단 사이의 벽(6, 8)은
    // 양옆이 칸 높이 전체인 변이라 가렸고, 반칸 블록(1, 7)과 맞댄 벽(0, 7)은 반칸만 가려 트였다
    if (room.WallExposed(11, 7, -1, 0) || !room.WallExposed(11, 7, 0, -1) || room.WallExposed(10, 9, 0, -1) ||
        room.WallExposed(14, 9, 0, -1) == false || room.WallExposed(6, 8, -1, 0) || room.WallExposed(6, 8, 1, 0) ||
        !room.WallExposed(6, 8, 0, -1) || !room.WallExposed(0, 7, 1, 0) || room.WallExposed(4, 9, 0, -1)) {
        reason = "경사 이웃의 트임 판정이 다르다";
        return false;
    }
    // 반칸 블록 변형 넷이 모두 나온다: 양옆이 경사의 반칸 변(4, 8), 왼쪽 벽(1, 7), 양옆 빈칸(15, 8), 오른쪽 벽(18, 8)
    // (변형 번호는 왼쪽이 트였으면 1, 오른쪽이 트였으면 2 를 더한다)
    const int halfAt[4][3] = {{4, 8, 0}, {1, 7, 2}, {15, 8, 3}, {18, 8, 1}};
    for (const auto& [tx, ty, variant] : halfAt) {
        bool found = false;
        for (const sideview::RoomTile& tile : room.frontTiles) {
            found = found || (tile.x == tx * kTileSize && tile.y == ty * kTileSize && tile.id == ts::kHalfBlock[variant].id);
        }
        if (!found) {
            reason = "반칸 블록 (" + std::to_string(tx) + ", " + std::to_string(ty) + ") 의 변형이 다르다";
            return false;
        }
    }
    return true;
}

// LDtk 타일 레이어: "Back" 레이어는 뒷벽 패스, 나머지 타일셋 레이어(규칙을 단 Collision 포함)는 칸 패스이고, 아래 레이어부터 레이어 안 순서대로
// 쌓으며 뒤집기를 지킨다. 타일 레이어가 없는 패스는 코드 오토타일이고, 비어 있는 타일 레이어는 비어 있는 패스다
bool RunLdtkTileLayersTest(std::string& reason) {
    using sideview::RoomTile;
    const LdtkLevel flat = LdtkLevelFromText("F", kFlatRoom);
    LdtkLevel both = flat;
    both.name = "Both";
    both.topLayers = {LdtkTileLayer("Deco", "Tiles", {LdtkTile(16, 16, 5, 1)})};
    both.collisionTiles = ",\"__tilesetDefUid\":7,\"autoLayerTiles\":[" + LdtkTile(0, 0, 3) + "," + LdtkTile(16, 0, 4, 2) + "]";
    both.bottomLayers = {LdtkTileLayer(sideview::kBackTileLayer, "AutoLayer", {LdtkTile(0, 16, 32), LdtkTile(0, 16, 35, 3)})};
    LdtkLevel backOnly = flat;
    backOnly.name = "BackOnly";
    backOnly.bottomLayers = {LdtkTileLayer(sideview::kBackTileLayer, "AutoLayer", {LdtkTile(32, 32, 33)})};
    LdtkLevel frontOnly = flat;
    frontOnly.name = "FrontOnly";
    frontOnly.collisionTiles = ",\"__tilesetDefUid\":7,\"autoLayerTiles\":[" + LdtkTile(48, 0, 7) + "]";
    LdtkLevel emptyBack = flat;
    emptyBack.name = "EmptyBack";
    emptyBack.bottomLayers = {LdtkTileLayer(sideview::kBackTileLayer, "AutoLayer", {})};
    std::vector<sideview::Room> rooms;
    std::string err;
    if (!sideview::AppendLdtkRooms("test.ldtk", LdtkProjectJson({both, backOnly, frontOnly, emptyBack}, kTileSize, LdtkGameTileset()), rooms,
                                   err)) {
        reason = err;
        return false;
    }
    std::vector<RoomTile> autoBack;
    std::vector<RoomTile> autoFront;
    sideview::AutoBackTiles(rooms[0], autoBack);
    sideview::AutoFrontTiles(rooms[0], autoFront);
    const std::vector<RoomTile> bothBack = {{0, 16, 32, false, false}, {0, 16, 35, true, true}};
    const std::vector<RoomTile> bothFront = {{0, 0, 3, false, false}, {16, 0, 4, false, true}, {16, 16, 5, true, false}};
    if (rooms[0].backTiles != bothBack || rooms[0].frontTiles != bothFront) {
        reason = "Back 레이어와 칸 패스 레이어의 타일·순서·뒤집기가 다르다";
        return false;
    }
    if (rooms[1].backTiles != std::vector<RoomTile>{{32, 32, 33, false, false}} || rooms[1].frontTiles != autoFront) {
        reason = "Back 레이어만 있으면 칸 패스는 코드 오토타일이어야 한다";
        return false;
    }
    if (rooms[2].backTiles != autoBack || rooms[2].frontTiles != std::vector<RoomTile>{{48, 0, 7, false, false}}) {
        reason = "칸 패스 레이어만 있으면 뒷벽 패스는 코드 오토타일이어야 한다";
        return false;
    }
    if (!rooms[3].backTiles.empty() || rooms[3].frontTiles != autoFront) {
        reason = "비어 있는 Back 레이어는 비어 있는 뒷벽 패스여야 한다";
        return false;
    }
    return true;
}

bool RunLdtkTileErrorsTest(std::string& reason) {
    namespace ts = sideview::tileset;
    const int count = ts::kColumns * ((ts::kHeight - 2 * ts::kPadding + ts::kSpacing) / (ts::kTileSize + ts::kSpacing));
    auto withDeco = [](const std::string& tile) {
        LdtkLevel level = LdtkLevelFromText("F", kFlatRoom);
        level.topLayers = {LdtkTileLayer("Deco", "Tiles", {tile})};
        return level;
    };
    struct Case {
        const char* what;
        std::string json;
        const char* expect;
    };
    const std::vector<Case> cases = {
        {"어긋난 타일셋", LdtkProjectJson({withDeco(LdtkTile(0, 0, 1))}, kTileSize, LdtkGameTileset(0)), "레이어 Deco: 타일셋이 게임 타일셋"},
        {"타일셋 밖 번호", LdtkProjectJson({withDeco(LdtkTile(0, 0, count))}, kTileSize, LdtkGameTileset()), "타일셋 밖"},
        {"번호와 다른 그림 위치", LdtkProjectJson({withDeco(LdtkTile(0, 0, 1, 0, 1))}, kTileSize, LdtkGameTileset()), "그림 위치(src)"},
        {"방 밖 타일", LdtkProjectJson({withDeco(LdtkTile(sideview::kViewTilesX * kTileSize, 0, 1))}, kTileSize, LdtkGameTileset()),
         "방과 겹치지 않는다"},
    };
    for (const Case& test : cases) {
        std::vector<sideview::Room> rooms;
        std::string err;
        if (sideview::AppendLdtkRooms("test.ldtk", test.json, rooms, err) || err.find(test.expect) == std::string::npos ||
            err.rfind("test.ldtk: F: ", 0) != 0 || !rooms.empty()) {
            reason = std::string(test.what) + ": 받아들였거나 오류가 다르다(" + err + ")";
            return false;
        }
    }
    // 방에 걸친 타일과 마지막 번호는 받아들인다
    std::vector<sideview::Room> rooms;
    std::string err;
    if (!sideview::AppendLdtkRooms("test.ldtk", LdtkProjectJson({withDeco(LdtkTile(-kTileSize + 1, 0, count - 1))}, kTileSize, LdtkGameTileset()),
                                   rooms, err)) {
        reason = "방에 걸친 타일을 받아들이지 않았다: " + err;
        return false;
    }
    return true;
}

bool RunLdtkSampleProjectTest(std::string& reason) {
    // 샘플 방 묶음(Rooms/*.ldtk)이 읽히고 문 연결 검사를 통과하며, 시작 방에서 시작한다
    sideview::World world;
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_SIDEVIEW_DIR) / "Scripts", err) ||
        !world.LoadRoomDirectory(fs::path(LOOM_SIDEVIEW_DIR) / "Rooms", err)) {
        reason = err;
        return false;
    }
    if (world.Rooms().empty() || !world.CurrentRoom().hasStart) {
        reason = "시작 방이 없다";
        return false;
    }
    return true;
}

// --- 캐릭터 애니메이션 -----------------------------------------------------------------------------------------

const framework::SpriteAnimSet* SheetNamed(const sideview::World& world, std::string_view name) {
    for (const sideview::CharacterSheet& sheet : world.Sprites()) {
        if (sheet.name == name) {
            return sheet.set.get();
        }
    }
    return nullptr;
}

// 플레이어와 모든 잡몹의 재생기가 제 이름의 시트로 묶여 태그를 틀고 있는지
bool AnimatorsBound(const sideview::World& world, std::string& reason) {
    const framework::SpriteAnimator& player = world.PlayerState().anim.animator;
    if (player.Set() == nullptr || player.Set() != SheetNamed(world, sideview::kPlayerSheet) || player.Current().empty()) {
        reason = "플레이어 재생기가 플레이어 시트로 묶이지 않았거나 태그가 없다";
        return false;
    }
    for (const sideview::Mob& mob : world.Mobs()) {
        if (mob.anim.animator.Set() == nullptr || mob.anim.animator.Set() != SheetNamed(world, world.MobScript(mob)) ||
            mob.anim.animator.Current().empty()) {
            reason = "잡몹 재생기가 " + std::string(world.MobScript(mob)) + " 시트로 묶이지 않았거나 태그가 없다";
            return false;
        }
    }
    return true;
}

// FolderReader 는 함수 포인터라 가짜 폴더 내용을 전역에 둔다
std::vector<loom::FolderFile> g_fakeSheets;

bool ReadFakeSheets(const fs::path& /*dir*/, std::string_view /*ext*/, std::string_view /*noun*/,
                    std::vector<loom::FolderFile>& out, std::string& /*error*/) {
    out = g_fakeSheets;
    return true;
}

bool RunSpritesLoadTest(std::string& reason) {
    // 샘플 시트가 플레이어, SpawnGlyphs 순서로 모두 읽힌다. 읽기 전에 띄운 잡몹은 다시 묶이고, 읽은 뒤 띄운 잡몹은 띄울 때 묶인다
    sideview::World world;
    if (!MakeWorld(world, kPatrolRoom, reason)) {
        return false;
    }
    std::vector<std::string_view> expected{sideview::kPlayerSheet};
    for (const sideview::SpawnGlyph& glyph : sideview::SpawnGlyphs()) {
        expected.push_back(glyph.script);
    }
    if (world.Sprites().size() != expected.size()) {
        reason = "시트 수가 플레이어와 스폰 스크립트 수와 다르다";
        return false;
    }
    for (size_t i = 0; i < expected.size(); ++i) {
        if (world.Sprites()[i].name != expected[i] || !world.Sprites()[i].set) {
            reason = "시트 " + std::to_string(i) + " 가 " + std::string(expected[i]) + " 가 아니다";
            return false;
        }
    }
    world.Step({});
    if (LiveMobs(world) == 0 || !AnimatorsBound(world, reason)) {
        reason = LiveMobs(world) == 0 ? "잡몹이 없다" : reason;
        return false;
    }
    world.Reset();
    world.Step({});
    if (LiveMobs(world) == 0 || !AnimatorsBound(world, reason)) {
        reason = LiveMobs(world) == 0 ? "다시 시작한 뒤 잡몹이 없다" : "다시 시작한 뒤 " + reason;
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunSpriteSheetErrorsTest(std::string& reason) {
    // 필요한 태그가 빠지거나 시트가 없거나 JSON 이 깨지면 파일 이름을 붙여 실패하고 돌던 시트를 그대로 둔다
    std::vector<loom::FolderFile> real;
    std::string err;
    if (!loom::ReadFolderFiles(SideviewAssets(), ".json", "스프라이트 시트", real, err)) {
        reason = err;
        return false;
    }
    sideview::World world;
    g_fakeSheets = real;
    if (!world.LoadSprites({}, err, ReadFakeSheets)) {
        reason = "원본 그대로인데 실패했다: " + err;
        return false;
    }
    const framework::SpriteAnimSet* before = SheetNamed(world, sideview::kPlayerSheet);
    struct Case {
        std::string file;
        std::string from;  // 비면 파일을 뺀다
        std::string to;
        std::string expect;  // 오류의 앞부분
    };
    const std::vector<Case> cases = {
        {"Player.json", "\"name\": \"hurt\"", "\"name\": \"ouch\"", "Player.json: 태그 hurt 가 없다"},
        {"Walker.json", "\"name\": \"idle\"", "\"name\": \"rest\"", "Walker.json: 태그 idle 가 없다"},
        {"Boss.json", "", "", "Boss.json: 캐릭터 시트가 없다"},
        {"Turret.json", "{", "[", "Turret.json: "},
    };
    for (const Case& c : cases) {
        g_fakeSheets.clear();
        for (const loom::FolderFile& file : real) {
            if (file.name != c.file) {
                g_fakeSheets.push_back(file);
            } else if (!c.from.empty()) {
                loom::FolderFile changed = file;
                const size_t at = changed.text.find(c.from);
                if (at == std::string::npos) {
                    reason = c.file + " 에서 바꿀 글자를 찾지 못했다(고정 데이터가 바뀌었다)";
                    return false;
                }
                changed.text.replace(at, c.from.size(), c.to);
                g_fakeSheets.push_back(std::move(changed));
            }
        }
        err.clear();
        if (world.LoadSprites({}, err, ReadFakeSheets)) {
            reason = c.expect + " 경우가 성공했다";
            return false;
        }
        if (err.rfind(c.expect, 0) != 0) {
            reason = "오류가 다르다: " + err + " (기대: " + c.expect + ")";
            return false;
        }
        if (SheetNamed(world, sideview::kPlayerSheet) != before) {
            reason = "실패했는데 시트가 바뀌었다: " + c.expect;
            return false;
        }
    }
    return true;
}

bool RunPlayerAnimTagsTest(std::string& reason) {
    // 서 있으면 idle, 달리면 run 이고, run 의 첫 프레임은 시트의 길이를 틱으로 올린 만큼 보인 뒤 넘어간다.
    // 뛰어오르는 동안 jump, 꼭대기를 지나 내려오면 fall 이다
    sideview::World world;
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return false;
    }
    const sideview::Player& player = world.PlayerState();
    const framework::SpriteAnimator& anim = player.anim.animator;
    for (int t = 0; t < kTickLimit && !player.body.grounded; ++t) {
        world.Step({});
    }
    world.Step({});
    if (anim.Current() != "idle") {
        reason = "서 있는데 " + std::string(anim.Current()) + " 다";
        return false;
    }
    for (int t = 0; t < kTickLimit && anim.Current() != "run"; ++t) {
        world.Step(Hold(1));
    }
    if (anim.Current() != "run" || anim.ClipFrame() != 0) {
        reason = "달리는데 run 첫 프레임이 아니다";
        return false;
    }
    const framework::SpriteAnimSet& set = *anim.Set();
    const framework::AnimClip& run = set.clips[static_cast<size_t>(set.FindClip("run"))];
    const int firstMs = set.frames[static_cast<size_t>(run.from)].durationMs;
    const int firstTicks = (firstMs * framework::kTickRate + 999) / 1000;
    for (int t = 1; t < firstTicks; ++t) {
        world.Step(Hold(1));
        if (anim.ClipFrame() != 0) {
            reason = "run 첫 프레임이 " + std::to_string(t) + " 틱 만에 넘어갔다(기대 " + std::to_string(firstTicks) + ")";
            return false;
        }
    }
    world.Step(Hold(1));
    if (run.to > run.from && anim.ClipFrame() != 1) {
        reason = "run 첫 프레임이 " + std::to_string(firstTicks) + " 틱 뒤에 넘어가지 않았다";
        return false;
    }
    for (int t = 0; t < kTickLimit && anim.Current() != "idle"; ++t) {
        world.Step({});
    }
    world.Step(PressJump());
    for (int t = 0; t < kStayTicks && player.body.grounded; ++t) {
        world.Step(Hold(0, true));
    }
    if (player.body.grounded || player.body.vy >= 0.0f || anim.Current() != "jump") {
        reason = "뛰어오르는데 jump 가 아니다";
        return false;
    }
    for (int t = 0; t < kTickLimit && player.body.vy < 0.0f; ++t) {
        world.Step(Hold(0, true));
    }
    world.Step({});
    if (player.body.grounded || anim.Current() != "fall") {
        reason = "내려오는데 fall 이 아니다: " + std::string(anim.Current());
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunMobAnimTagsTest(std::string& reason) {
    // 막기 → 공중 → 걷기 → 서기 순으로 조건이 맞고 시트에 있는 첫 태그를 고른다
    auto makeSet = [](std::initializer_list<const char*> tags) {
        framework::SpriteAnimSet set;
        set.frames.push_back({{0, 0, 1, 1}, 0, 0, 100});
        for (const char* tag : tags) {
            set.clips.push_back({tag, 0, 0});
        }
        return set;
    };
    const framework::SpriteAnimSet full = makeSet({"idle", "walk", "air", "guard"});
    const framework::SpriteAnimSet walker = makeSet({"idle", "walk"});
    const framework::SpriteAnimSet idleOnly = makeSet({"idle"});
    struct Case {
        bool guarded;
        bool grounded;
        float walkSpeed;
        const framework::SpriteAnimSet* set;
        std::string_view expect;
    };
    const Case cases[] = {
        {false, true, 0.0f, &full, "idle"},     {false, true, 30.0f, &full, "walk"},
        {false, false, 30.0f, &full, "air"},    {true, false, 30.0f, &full, "guard"},
        {false, false, 30.0f, &walker, "walk"}, {false, false, 0.0f, &walker, "idle"},
        {true, false, 30.0f, &idleOnly, "idle"},
    };
    for (size_t i = 0; i < std::size(cases); ++i) {
        const Case& c = cases[i];
        sideview::Mob mob;
        mob.guarded = c.guarded;
        mob.body.grounded = c.grounded;
        mob.walkSpeed = c.walkSpeed;
        const std::string_view tag = sideview::MobAnimTag(mob, *c.set);
        if (tag != c.expect) {
            reason = "경우 " + std::to_string(i) + ": " + std::string(tag) + " (기대 " + std::string(c.expect) + ")";
            return false;
        }
    }
    return true;
}

bool RunSpritesReloadTest(std::string& reason) {
    // 시트를 다시 읽으면 플레이어·잡몹 재생기가 새 시트로 옮겨 가고 같은 태그를 튼다
    sideview::World world;
    if (!MakeWorld(world, kPatrolRoom, reason)) {
        return false;
    }
    const framework::SpriteAnimator& anim = world.PlayerState().anim.animator;
    for (int t = 0; t < kTickLimit && anim.Current() != "run"; ++t) {
        world.Step(Hold(1));
    }
    const framework::SpriteAnimSet* oldPlayer = anim.Set();
    std::string err;
    if (anim.Current() != "run" || !world.LoadSprites(SideviewAssets(), err)) {
        reason = "달리기 태그가 돌지 않거나 다시 읽기에 실패했다: " + err;
        return false;
    }
    if (anim.Set() == oldPlayer || anim.Current() != "run") {
        reason = "다시 읽은 뒤 플레이어 재생기가 새 시트의 run 이 아니다";
        return false;
    }
    world.Step(Hold(1));
    if (!AnimatorsBound(world, reason)) {
        reason = "다시 읽은 뒤 " + reason;
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// --- 스크립트 애니메이션 동사 --------------------------------------------------------------------------------

// PlayAnim·WaitAnim 으로 튼 태그가 끝날 때까지의 틱(앞으로 도는 태그만, 아니면 -1). 태그 repeat 만큼(없으면 한 바퀴) 돈다.
// 재생기는 튼 틱의 Step 에는 시간을 더하지 않고 그 뒤 틱마다 1000 ms × 틱 레이트 단위로 센다
int ScriptedPlayTicks(const framework::SpriteAnimSet& set, std::string_view tag) {
    const int clip = set.FindClip(tag);
    if (clip < 0) {
        return -1;
    }
    const framework::AnimClip& c = set.clips[static_cast<size_t>(clip)];
    if (c.direction != framework::AnimDirection::Forward) {
        return -1;
    }
    int64_t ms = 0;
    for (int f = c.from; f <= c.to; ++f) {
        ms += set.frames[static_cast<size_t>(f)].durationMs;
    }
    ms *= std::max(c.repeat, 1);
    return static_cast<int>((ms * framework::kTickRate + 999) / 1000);
}

// 입력 이벤트로 애니메이션 동사를 부르는 플레이어. Waiting 은 WaitAnim 이 끝나면 충전 단계를 2 로 올린다(대기가 끝난 틱을 보는 표시)
constexpr std::string_view kAnimVerbScript = R"(
script Player
{
    on DashPressed
    {
        LoopAnim("run");
    }

    on JumpReleased
    {
        StopAnim();
    }

    initial state Idle
    {
        enter
        {
            SetCharge(ChargeLevel.None);
        }

        on JumpPressed
        {
            PlayAnim("hurt");
        }

        on ShotPressed
        {
            go Waiting;
        }
    }

    state Waiting
    {
        enter
        {
            WaitAnim("hurt");
            SetCharge(ChargeLevel.Full);
        }

        on JumpPressed
        {
            go Idle;
        }
    }
}
)";

// 시트에 없는 태그로 동사를 부르는 플레이어
constexpr std::string_view kAnimUnknownTagScript = R"(
script Player
{
    on JumpPressed
    {
        PlayAnim("missing_tag");
    }

    on DashPressed
    {
        LoopAnim("missing_tag");
    }

    on ShotPressed
    {
        WaitAnim("missing_tag");
        SetCharge(ChargeLevel.Full);
    }

    initial state Idle
    {
    }
}
)";

// source 의 플레이어에 방 스폰 글자가 띄우는 잡몹 스크립트(빈 것)를 붙여 잡몹 없는 방에 띄운다
bool MakeScriptedWorld(sideview::World& world, std::string_view source, bool sprites, std::string& reason) {
    std::string module(source);
    for (const sideview::SpawnGlyph& glyph : sideview::SpawnGlyphs()) {
        module += "script " + std::string(glyph.script) + " { initial state Idle { } }\n";
    }
    std::string err;
    if (!world.LoadSource(module, err) || !world.LoadRoomText("test", kFlatRoom, err) ||
        (sprites && !world.LoadSprites(SideviewAssets(), err))) {
        reason = err;
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0))) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았다";
        return false;
    }
    return true;
}

bool RunScriptedAnimTest(std::string& reason) {
    // PlayAnim 은 상태로 고른 태그를 한 번 덮고 끝난 다음 틱에 풀린다. LoopAnim 은 StopAnim 까지 돌고 같은 태그로 다시 불러도 처음으로 가지 않는다.
    // WaitAnim 은 태그가 끝난 다음 틱에 이어 돌고, 대기가 끊기면(go) 덮어쓰기를 푼다
    sideview::World world;
    if (!MakeScriptedWorld(world, kAnimVerbScript, true, reason)) {
        return false;
    }
    const sideview::Player& player = world.PlayerState();
    const framework::SpriteAnimator& anim = player.anim.animator;
    const int hurtTicks = ScriptedPlayTicks(*anim.Set(), "hurt");
    const int run = anim.Set()->FindClip("run");
    if (anim.Current() != "idle" || hurtTicks < 1 || run < 0 ||
        anim.Set()->clips[static_cast<size_t>(run)].to == anim.Set()->clips[static_cast<size_t>(run)].from) {
        reason = "검사 배치가 틀렸다: 서 있지 않거나 hurt 가 앞으로 도는 태그가 아니거나 run 이 한 프레임이다";
        return false;
    }

    // 점프 키를 누른 채 두어 JumpReleased(StopAnim)를 보내지 않는다
    world.Step(PressJump());
    for (int t = 1; t <= hurtTicks; ++t) {
        if (anim.Current() != "hurt" || anim.IsFinished() || player.anim.scripted != sideview::AnimOverride::Once) {
            reason = "PlayAnim 한 hurt 가 " + std::to_string(t) + " 번째 틱 전에 끝났거나 풀렸다";
            return false;
        }
        world.Step(Hold(0, true));
    }
    if (anim.Current() != "hurt" || !anim.IsFinished()) {
        reason = "PlayAnim 한 hurt 가 " + std::to_string(hurtTicks) + " 틱 뒤에 끝나지 않았다";
        return false;
    }
    world.Step(Hold(0, true));
    if (anim.Current() != "idle" || player.anim.scripted != sideview::AnimOverride::None) {
        reason = "끝난 hurt 가 풀리지 않았다: " + std::string(anim.Current());
        return false;
    }
    world.Step(Hold(0));

    world.Step(PressDash());
    if (anim.Current() != "run" || player.anim.scripted != sideview::AnimOverride::Loop) {
        reason = "LoopAnim 한 run 이 돌지 않는다: " + std::string(anim.Current());
        return false;
    }
    for (int t = 0; t < kTickLimit && anim.ClipFrame() != 1; ++t) {
        world.Step(Hold(0));
    }
    world.Step(PressDash());
    if (anim.Current() != "run" || anim.ClipFrame() == 0) {
        reason = "같은 태그로 다시 부른 LoopAnim 이 처음으로 돌아갔다";
        return false;
    }
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
        if (anim.Current() != "run" || !anim.IsPlaying()) {
            reason = "LoopAnim 한 run 이 StopAnim 전에 멈췄다";
            return false;
        }
    }
    world.Step(Hold(0, true));
    world.Step(Hold(0));
    if (anim.Current() != "idle" || player.anim.scripted != sideview::AnimOverride::None) {
        reason = "StopAnim 뒤에 서기로 돌아가지 않았다: " + std::string(anim.Current());
        return false;
    }

    // WaitAnim: go Waiting 이 enter 를 언제 돌리든, hurt 를 튼 틱부터 센다
    world.Step(PressShot());
    for (int t = 0; t < kStayTicks && anim.Current() != "hurt"; ++t) {
        world.Step(Hold(0));
    }
    if (anim.Current() != "hurt" || player.charge != ChargeLevel::None) {
        reason = "WaitAnim 이 hurt 를 틀지 않았거나 기다리지 않았다";
        return false;
    }
    int waited = 0;
    for (; waited < kTickLimit && player.charge != ChargeLevel::Full; ++waited) {
        world.Step(Hold(0));
    }
    if (waited != hurtTicks + 1) {
        reason = "WaitAnim 이 hurt 를 튼 뒤 " + std::to_string(waited) + " 틱 만에 이어 돌았다(기대 " +
                 std::to_string(hurtTicks + 1) + ")";
        return false;
    }

    // 대기 중에 상태를 떠나면 덮어쓰기가 풀리고 대기 뒤 줄은 돌지 않는다
    world.Step(PressJump());
    world.Step(Hold(0));
    world.Step(PressShot());
    for (int t = 0; t < kStayTicks && anim.Current() != "hurt"; ++t) {
        world.Step(Hold(0));
    }
    world.Step(Hold(0));
    world.Step(PressJump());
    if (anim.Current() != "idle" || player.anim.scripted != sideview::AnimOverride::None || player.charge != ChargeLevel::None) {
        reason = "끊긴 WaitAnim 의 hurt 가 풀리지 않았다: " + std::string(anim.Current());
        return false;
    }
    for (int t = 0; t < hurtTicks + kStayTicks; ++t) {
        world.Step(Hold(0));
        if (player.charge != ChargeLevel::None) {
            reason = "끊긴 WaitAnim 뒤 줄이 돌았다";
            return false;
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunAnimVerbErrorsTest(std::string& reason) {
    // 시트에 없는 태그는 동사마다 런타임 오류이고 재생기를 바꾸지 않는다. 시트를 읽지 않았으면 아무것도 하지 않고 WaitAnim 은 바로 끝난다
    sideview::World world;
    if (!MakeScriptedWorld(world, kAnimUnknownTagScript, true, reason)) {
        return false;
    }
    const sideview::Player& player = world.PlayerState();
    const sideview::Input presses[] = {PressJump(), PressDash(), PressShot()};
    for (size_t i = 0; i < std::size(presses); ++i) {
        const size_t before = world.RuntimeErrors().size();
        world.Step(presses[i]);
        world.Step(Hold(0));
        if (world.RuntimeErrors().size() != before + 1 ||
            world.RuntimeErrors().back().message.find("missing_tag") == std::string::npos) {
            reason = "모르는 태그를 넘긴 " + std::to_string(i) + " 번째 동사가 태그 이름을 담은 런타임 오류를 하나 내지 않았다";
            return false;
        }
        if (player.anim.animator.Current() != "idle" || player.anim.scripted != sideview::AnimOverride::None ||
            player.charge != ChargeLevel::None) {
            reason = "모르는 태그를 넘긴 " + std::to_string(i) + " 번째 동사가 재생기나 대기 뒤 줄을 건드렸다";
            return false;
        }
    }

    sideview::World bare;
    if (!MakeScriptedWorld(bare, kAnimUnknownTagScript, false, reason)) {
        return false;
    }
    bare.Step(PressJump());
    bare.Step(PressDash());
    bare.Step(PressShot());
    if (bare.PlayerState().charge != ChargeLevel::Full) {
        reason = "시트가 없는데 WaitAnim 이 바로 끝나지 않았다";
        return false;
    }
    return NoRuntimeErrors(bare.RuntimeErrors(), reason);
}

bool RunTurretOpenAnimTest(std::string& reason) {
    // 포탑은 막기를 풀며 open 을 틀고, 태그가 끝난 다음 틱에 탄을 쏜다. 그 틱 끝에 상태로 고른 태그(열림 idle)로 돌아간다
    sideview::World world;
    if (!MakeWorld(world, kTurretRoom, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 포탑이 하나 나오지 않았다";
        return false;
    }
    const sideview::Mob& turret = *world.Mobs().begin();
    const framework::SpriteAnimator& anim = turret.anim.animator;
    const int openTicks = anim.Set() != nullptr ? ScriptedPlayTicks(*anim.Set(), "open") : -1;
    if (openTicks < 1 || anim.Current() != "guard") {
        reason = "검사 배치가 틀렸다: 포탑이 닫혀 있지 않거나 open 이 앞으로 도는 태그가 아니다";
        return false;
    }
    PlacePlayer(world, 8.0f * kTileSize, kFloorTop - kTuning.playerHeight);
    for (int t = 0; t < kTickLimit && anim.Current() != "open"; ++t) {
        world.Step(Hold(0));
    }
    if (anim.Current() != "open" || turret.guarded || !world.EnemyShots().empty()) {
        reason = "가까이 간 플레이어에게 포탑이 막기를 풀며 open 을 틀지 않았다";
        return false;
    }
    int waited = 0;
    for (; waited < kTickLimit && world.EnemyShots().empty(); ++waited) {
        world.Step(Hold(0));
    }
    if (waited != openTicks + 1) {
        reason = "포탑이 open 을 튼 뒤 " + std::to_string(waited) + " 틱 만에 쏘았다(기대 " + std::to_string(openTicks + 1) + ")";
        return false;
    }
    if (anim.Current() != "idle" || turret.anim.scripted != sideview::AnimOverride::None) {
        reason = "쏜 뒤 포탑이 상태로 고른 idle 로 돌아가지 않았다: " + std::string(anim.Current());
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 띄워질 때 스크립트 난수 넷을 RecordRandom 으로 남기는 플레이어
constexpr std::string_view kSeedScript = R"(
script Player
{
    initial state Idle
    {
        enter
        {
            for (int i = 0; i < 4; i++)
            {
                RecordRandom(RandomInt(0, 1000000000));
            }
        }
    }
}
)";

bool RunScriptSeedTest(std::string& reason) {
    // Reset 은 스크립트 난수를 SetSeed 로 정한 시드로 되돌린다: 같은 시드로 다시 시작하면 같은 수열이고, 다른 시드면 다른 수열이다
    sideview::World world;
    std::vector<int64_t> values;
    world.Host().Bind("RecordRandom", [&values](int64_t value) { values.push_back(value); });
    if (!MakeScriptedWorld(world, kSeedScript, false, reason)) {
        return false;
    }
    auto restart = [&](uint64_t seed) {
        values.clear();
        world.SetSeed(seed);
        world.Reset();
        world.Step(Hold(0));
        return values;
    };
    const std::vector<int64_t> first = restart(7);
    const std::vector<int64_t> again = restart(7);
    const std::vector<int64_t> other = restart(8);
    if (first.size() != 4) {
        reason = "검사 배치가 틀렸다: 다시 시작한 플레이어가 난수를 넷 남기지 않았다(" + std::to_string(first.size()) + "개)";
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


// 조작 배치 표가 샘플 게임 셋의 배치(input_test::SampleLayout)와 같은지
bool RunControlBindingsTest(std::string& reason) {
    const std::string diff = input_test::FirstDifference(sideview::ControlBindings(), input_test::SampleLayout());
    if (!diff.empty()) {
        reason = "샘플 배치와 다른 칸: " + diff;
        return false;
    }
    return true;
}

}  // namespace

void RunSideviewTests(int& passed, int& failed) {
    RunTest("Sideview/player_lands", RunPlayerLandsTest, passed, failed);
    RunTest("Sideview/jump_height", RunJumpHeightTest, passed, failed);
    RunTest("Sideview/jump_buffer", RunJumpBufferTest, passed, failed);
    RunTest("Sideview/coyote_jump", RunCoyoteJumpTest, passed, failed);
    RunTest("Sideview/wall_stops_run", RunWallStopsRunTest, passed, failed);
    RunTest("Sideview/walker_patrol", RunWalkerPatrolTest, passed, failed);
    RunTest("Sideview/offscreen_cull", RunOffscreenCullTest, passed, failed);
    RunTest("Sideview/stress_spawn", RunStressSpawnTest, passed, failed);
    RunTest("Sideview/reload_keeps_player", RunReloadKeepsPlayerTest, passed, failed);
    RunTest("Sideview/one_way_platform", RunOneWayPlatformTest, passed, failed);
    RunTest("Sideview/slope_run", RunSlopeRunTest, passed, failed);
    RunTest("Sideview/gentle_slope_run", RunGentleSlopeRunTest, passed, failed);
    RunTest("Sideview/walker_slope", RunWalkerSlopeTest, passed, failed);
    RunTest("Sideview/slope_drawn_feet", RunSlopeDrawnFeetTest, passed, failed);
    RunTest("Sideview/wall_slide_jump", RunWallSlideJumpTest, passed, failed);
    RunTest("Sideview/wall_climb", RunWallClimbTest, passed, failed);
    RunTest("Sideview/dash", RunDashTest, passed, failed);
    RunTest("Sideview/door_transition", RunDoorTransitionTest, passed, failed);
    RunTest("Sideview/shot_fire", RunShotFireTest, passed, failed);
    RunTest("Sideview/charge_shot", RunChargeShotTest, passed, failed);
    RunTest("Sideview/player_timing", RunPlayerTimingTest, passed, failed);
    RunTest("Sideview/shot_through_wall", RunShotThroughWallTest, passed, failed);
    RunTest("Sideview/shot_kills_mob", RunShotKillsMobTest, passed, failed);
    RunTest("Sideview/killed_spawn_respawn", RunKilledSpawnRespawnTest, passed, failed);
    RunTest("Sideview/wall_slide_shot", RunWallSlideShotTest, passed, failed);
    RunTest("Sideview/shot_across_door", RunShotAcrossDoorTest, passed, failed);
    RunTest("Sideview/player_hurt", RunPlayerHurtTest, passed, failed);
    RunTest("Sideview/player_death_respawn", RunPlayerDeathRespawnTest, passed, failed);
    RunTest("Sideview/respawn_at_room_entry", RunRespawnAtRoomEntryTest, passed, failed);
    RunTest("Sideview/guard_deflects_shot", RunGuardDeflectsShotTest, passed, failed);
    RunTest("Sideview/enemy_shot_hits_player", RunEnemyShotHitsPlayerTest, passed, failed);
    RunTest("Sideview/turret_needs_sight", RunTurretNeedsSightTest, passed, failed);
    RunTest("Sideview/boss_room_lock", RunBossRoomLockTest, passed, failed);
    RunTest("Sideview/boss_phase_watch", RunBossPhaseWatchTest, passed, failed);
    RunTest("Sideview/mob_attack_box", RunMobAttackBoxTest, passed, failed);
    RunTest("Sideview/boss_unlocks_ability", RunBossUnlocksAbilityTest, passed, failed);
    RunTest("Sideview/slide_low_passage", RunSlideLowPassageTest, passed, failed);
    RunTest("Sideview/slide_door_tunnel", RunSlideDoorTunnelTest, passed, failed);
    RunTest("Sideview/room_link_errors", RunRoomLinkErrorsTest, passed, failed);
    RunTest("Sideview/room_parse_errors", RunRoomParseErrorsTest, passed, failed);
    RunTest("Sideview/room_torches", RunRoomTorchTest, passed, failed);
    RunTest("Sideview/ldtk_matches_text", RunLdtkMatchesTextTest, passed, failed);
    RunTest("Sideview/ldtk_room_errors", RunLdtkRoomErrorsTest, passed, failed);
    RunTest("Sideview/auto_tiles", RunAutoTilesTest, passed, failed);
    RunTest("Sideview/ldtk_tile_layers", RunLdtkTileLayersTest, passed, failed);
    RunTest("Sideview/ldtk_tile_errors", RunLdtkTileErrorsTest, passed, failed);
    RunTest("Sideview/ldtk_sample_project", RunLdtkSampleProjectTest, passed, failed);
    RunTest("Sideview/sprites_load", RunSpritesLoadTest, passed, failed);
    RunTest("Sideview/sprite_sheet_errors", RunSpriteSheetErrorsTest, passed, failed);
    RunTest("Sideview/player_anim_tags", RunPlayerAnimTagsTest, passed, failed);
    RunTest("Sideview/mob_anim_tags", RunMobAnimTagsTest, passed, failed);
    RunTest("Sideview/sprites_reload", RunSpritesReloadTest, passed, failed);
    RunTest("Sideview/scripted_anim", RunScriptedAnimTest, passed, failed);
    RunTest("Sideview/anim_verb_errors", RunAnimVerbErrorsTest, passed, failed);
    RunTest("Sideview/turret_open_anim", RunTurretOpenAnimTest, passed, failed);
    RunTest("Sideview/script_seed", RunScriptSeedTest, passed, failed);
    RunTest("Sideview/control_bindings", RunControlBindingsTest, passed, failed);
}
