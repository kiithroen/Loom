// LoomZero 헤드리스 테스트. 기대값은 Game/LoomZero/Tuning.h 의 튜닝 값으로 계산하고, 시간은 틱 수로 잰다.
// 튜닝 속도는 초당 값이라 한 틱 이동은 PerTick 으로 바꿔 계산한다. 몸통 위치는 가운데이고 모서리는 Left·Right·Top·Bottom 으로 구한다

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <map>
#include <numbers>
#include <string>
#include <string_view>
#include <vector>

#include "Framework/HitShapes.h"
#include "Framework/Ldtk.h"
#include "Framework/SpriteAnim.h"
#include "Framework/WorldSpace.h"
#include "Game/LoomZero/AtlasLayout.h"
#include "Game/LoomZero/Backdrop.h"
#include "Game/LoomZero/CharacterAnim.h"
#include "Game/LoomZero/Tuning.h"
#include "Game/LoomZero/World.h"
#include "Loom/RuntimeTools.h"
#include "TestSupport.h"

namespace {

using framework::PerTick;
using loomzero::Bottom;
using loomzero::kTileSize;
using loomzero::kTuning;
using loomzero::Left;
using loomzero::Right;
using loomzero::Top;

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

std::vector<loomzero::RoomSource> DoorRooms() {
    return {{"A", std::string(kDoorRoomA)}, {"B", std::string(kDoorRoomB)}, {"C", std::string(kDoorRoomC)}};
}

// 시작 방(오른쪽 문)과 보스 방(왼쪽 문, 보스 하나, 바닥에 구덩이 없음). 문은 모두 5~8번째 줄이다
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
    "left = Start\n";
constexpr int kArenaIndex = 1;

std::vector<loomzero::RoomSource> BossRooms() {
    return {{"Start", std::string(kBossStartRoom)}, {"Arena", std::string(kBossArena)}};
}

// 바닥 줄 9~12칸이 구덩이다. 왼쪽 잡몹은 구덩이 앞에서 돌고, 구덩이 칸에 놓인 잡몹은 바로 떨어진다. 플레이어는 구덩이 오른쪽에서 시작한다
constexpr std::string_view kPitRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#....w..........P..#\n"
    "#########.w..#######\n";
constexpr int kPitFirstTx = 9;
constexpr int kPitLastTx = 12;

// 높이가 다른 문으로 이어진 세 방 A(10줄) - T(24줄) - C(10줄). A 오른쪽 문(5~8줄)은 T 왼쪽 아래 문(19~22줄)에, T 오른쪽 위 문(3~6줄,
// 아래끝이 7번째 줄 턱 윗면)은 C 왼쪽 문(5~8줄)에 이어진다
constexpr std::string_view kTallDoorA =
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
    "right = T\n";
constexpr std::string_view kTallDoorT =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................|\n"
    "#..................|\n"
    "#..................|\n"
    "#..................|\n"
    "#..........#########\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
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
    "left = A\n"
    "right = C\n";
constexpr std::string_view kTallDoorC =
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
    "left = T\n";

std::vector<loomzero::RoomSource> TallDoorRooms() {
    return {{"A", std::string(kTallDoorA)}, {"T", std::string(kTallDoorT)}, {"C", std::string(kTallDoorC)}};
}

// 24줄 높이 방. 플레이어는 왼쪽 위 턱에서 시작하고, 잡몹 스폰 지점은 바닥 줄 위에 있다(가로로는 늘 화면 안이다)
constexpr std::string_view kTallRoom =
    "####################\n"
    "#..................#\n"
    "#.P................#\n"
    "#####..............#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.........w........#\n"
    "####################\n";

// 방 텍스트의 지도 줄 수(첫 빈 줄까지)
int MapRows(std::string_view text) {
    int rows = 0;
    size_t pos = 0;
    while (pos < text.size()) {
        const size_t end = std::min(text.find('\n', pos), text.size());
        if (end == pos) {
            break;
        }
        ++rows;
        pos = end + 1;
    }
    return rows;
}

constexpr float kFloorTop = 9.0f * kTileSize;
constexpr float kRightWallLeft = 19.0f * kTileSize;
constexpr float kEps = 0.001f;
// 한계 틱. 기대 동작이 이 안에 끝나지 않으면 실패로 본다(자리 잡기 값)
constexpr int kTickLimit = 2000;
// 아무 일도 없어야 하는 동안 지켜보는 틱(자리 잡기 값)
constexpr int kStayTicks = 120;

fs::path LoomZeroAssets() { return fs::path(LOOM_LOOMZERO_DIR) / "Assets"; }

// 샘플 스크립트와 캐릭터 시트에 방 하나. 시트를 읽어 두어야 스크립트의 WaitAnim 이 게임과 같은 틱을 기다린다
bool MakeWorld(loomzero::World& world, std::string_view room, std::string& reason) {
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) || !world.LoadRoomText("test", room, err)) {
        reason = err;
        return false;
    }
    if (!world.LoadSprites(LoomZeroAssets(), err)) {
        reason = "캐릭터 시트를 읽지 못했다: " + err;
        return false;
    }
    return true;
}

// 몸통 왼쪽 위 모서리가 (left, top)에 오게 플레이어를 옮긴다. 검사 배치는 타일 면에 맞춘 모서리로 적는다
void PlacePlayer(loomzero::World& world, float left, float top) {
    const loomzero::Body& b = world.PlayerState().body;
    world.TeleportPlayer(framework::CenterFromMinEdge(left, b.w), framework::CenterFromMinEdge(top, b.h));
}

size_t LiveMobs(const loomzero::World& world) {
    size_t n = 0;
    for (const loomzero::Mob& mob : world.Mobs()) {
        (void)mob;
        n++;
    }
    return n;
}

loomzero::Input Hold(int moveX, bool jump = false) { return {moveX, false, jump}; }
loomzero::Input PressJump(int moveX = 0) { return {moveX, true, true}; }
loomzero::Input PressDash(int moveX = 0) { return {moveX, false, false, false, true}; }
loomzero::Input PressDownJump() { return {0, true, true, true}; }
loomzero::Input PressShot(int moveX = 0) {
    loomzero::Input in = Hold(moveX);
    in.shotPressed = true;
    in.shotHeld = true;
    return in;
}
loomzero::Input HoldShot(int moveX = 0) {
    loomzero::Input in = Hold(moveX);
    in.shotHeld = true;
    return in;
}

size_t ChargedShots(const loomzero::World& world) {
    return static_cast<size_t>(std::count_if(world.Shots().begin(), world.Shots().end(),
                                             [](const loomzero::Shot& s) { return s.charged; }));
}

// 끝까지 누른 점프가 오르는 높이 v^2/(2g). 틱 단위 적분 오차는 한 틱 이동(PerTick(jumpSpeed)) 안이다
float FullJumpRise() { return kTuning.jumpSpeed * kTuning.jumpSpeed / (2.0f * kTuning.gravity); }

// 착지할 때까지 돌리고 착지했는지 돌려준다
bool StepUntilGrounded(loomzero::World& world, const loomzero::Input& input) {
    for (int t = 0; t < kTickLimit; ++t) {
        world.Step(input);
        if (world.PlayerState().body.grounded) {
            return true;
        }
    }
    return false;
}

// 점프를 누르고 holdTicks 틱 동안 누른 채 있다가 떼어 착지까지 돌린다. 오른 높이를 돌려준다(-1 이면 착지 실패)
float JumpHeight(loomzero::World& world, int holdTicks) {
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
    loomzero::World world;
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return false;
    }
    PlacePlayer(world, 5.0f * kTileSize, 2.0f * kTileSize);
    if (!StepUntilGrounded(world, Hold(0))) {
        reason = "바닥에 닿지 않았다";
        return false;
    }
    const loomzero::Body& body = world.PlayerState().body;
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
    loomzero::World world;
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
    loomzero::World world;
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return false;
    }
    // 떨어지는 중 착지 직전에 누른 점프는 땅에 닿자마자 뛴다
    PlacePlayer(world, 5.0f * kTileSize, 3.0f * kTileSize);
    for (int t = 0; t < kTickLimit; ++t) {
        const loomzero::Body& b = world.PlayerState().body;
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
        loomzero::World world;
        if (!MakeWorld(world, kShelfRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return -1;
        }
        const loomzero::Body& body = world.PlayerState().body;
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
    loomzero::World world;
    if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
        reason = reason.empty() ? "시작 바닥에 서지 않았다" : reason;
        return false;
    }
    const loomzero::Body& body = world.PlayerState().body;
    world.Step(PressJump());
    world.Step(Hold(0));
    const float vyBefore = body.vy;
    world.Step(PressJump());
    if (body.vy < vyBefore) {
        reason = "땅에서 뛴 뒤 공중에서 다시 누른 점프가 또 뛰었다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunWallStopsRunTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return false;
    }
    const float wallLeft = 19.0f * kTileSize;
    const loomzero::Body& body = world.PlayerState().body;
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
    loomzero::World world;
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
        for (const loomzero::Mob& mob : world.Mobs()) {
            const loomzero::Body& b = mob.body;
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
bool StandsClear(const loomzero::Room& room, const loomzero::Body& b) {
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
    loomzero::World world;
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
    const loomzero::Room& room = world.CurrentRoom();
    for (const loomzero::Mob& mob : world.Mobs()) {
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
    for (const loomzero::Mob& mob : world.Mobs()) {
        if (mob.walkSpeed <= 0.0f || !StandsClear(room, mob.body)) {
            reason = "부하 시험 잡몹이 Walker 처럼 걷지 않거나 발판에서 벗어났다";
            return false;
        }
    }
    return true;
}

bool RunOffscreenCullTest(std::string& reason) {
    loomzero::World world;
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
    const float viewRight = static_cast<float>(world.CameraX() + loomzero::kVirtualWidth) + kTuning.cullMargin;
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
    loomzero::World world;
    if (!MakeWorld(world, kPatrolRoom, reason)) {
        return false;
    }
    for (int t = 0; t < 40; ++t) {
        world.Step(Hold(1));
    }
    const float x = world.PlayerState().body.x;
    std::string err;
    if (!world.ReloadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err)) {
        reason = "다시 불러오기 실패: " + err;
        return false;
    }
    // 새 스케줄러 번호로 플레이어·잡몹을 다시 찾을 수 있고, 플레이어 위치는 그대로다
    if (world.PlayerState().body.x != x || world.PlayerState().instance < 0 || LiveMobs(world) != 2) {
        reason = "다시 불러온 뒤 플레이어 위치나 인스턴스가 어긋났다";
        return false;
    }
    for (const loomzero::Mob& mob : world.Mobs()) {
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
    loomzero::World world;
    if (!MakeWorld(world, kOneWayRoom, reason)) {
        return false;
    }
    const loomzero::Body& body = world.PlayerState().body;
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
        const loomzero::Body& mb = world.Mobs()[0].body;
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
bool RunHillCrossing(loomzero::World& world, float hillLeft, float hillRight, float grade, std::string& reason) {
    if (!StepUntilGrounded(world, Hold(0))) {
        reason = "플레이어가 착지하지 않았다";
        return false;
    }
    for (const int side : {1, -1}) {
        const char* way = side > 0 ? "오른쪽으로" : "왼쪽으로";
        float peak = kFloorTop;
        bool crossed = false;
        for (int t = 0; t < kTickLimit && !crossed; ++t) {
            const loomzero::Body before = world.PlayerState().body;
            world.Step(Hold(side));
            const loomzero::Body& b = world.PlayerState().body;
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
    loomzero::World world;
    if (!MakeWorld(world, kSlopeRoom, reason)) {
        return false;
    }
    const loomzero::Room& room = world.CurrentRoom();
    if (room.ShapeAt(8, 8) != framework::TileShape::SlopeUpRight || room.ShapeAt(13, 8) != framework::TileShape::SlopeUpLeft ||
        room.IsSolid(9, 7) || room.IsSolid(12, 7)) {
        reason = "방 텍스트의 경사 글자를 경사 칸으로 읽지 않았다";
        return false;
    }
    return RunHillCrossing(world, kHillLeft, kHillRight, 1.0f, reason);
}

bool RunGentleSlopeRunTest(std::string& reason) {
    // 완만한 경사와 반칸 블록 쉼터로 이은 언덕도 같은 방식으로 넘고, 한 틱의 높이 변화는 가로 이동의 절반을 넘지 않는다
    loomzero::World world;
    if (!MakeWorld(world, kGentleSlopeRoom, reason)) {
        return false;
    }
    const loomzero::Room& room = world.CurrentRoom();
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
bool DrawnFeetOnGround(const loomzero::World& world, const loomzero::Body& b, const char* who, std::map<int, int>& drawn, int& onSlope,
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
        loomzero::World world;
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
    loomzero::World world;
    if (!MakeWorld(world, kSlopeWalkerRoom, reason)) {
        return false;
    }
    int onSlope = 0;
    std::map<int, int> drawn;
    for (int t = 0; t < kTickLimit; ++t) {
        world.Step(Hold(0));
        for (const loomzero::Mob& m : world.Mobs()) {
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
    loomzero::World world;
    if (!MakeWorld(world, kSlopeWalkerRoom, reason)) {
        return false;
    }
    bool landed = false;
    int turns = 0;
    int facing = 0;
    bool turnedAtRight = false;
    for (int t = 0; t < kTickLimit; ++t) {
        world.Step(Hold(0));
        const loomzero::Mob* mob = nullptr;
        for (const loomzero::Mob& m : world.Mobs()) {
            mob = &m;
        }
        if (!mob) {
            reason = "잡몹이 없다";
            return false;
        }
        const loomzero::Body& b = mob->body;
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
    loomzero::World world;
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return false;
    }
    if (kTuning.wallSlideSpeed >= kTuning.maxFallSpeed) {
        reason = "검사가 의미 없다: 벽 미끄럼 한도가 최대 낙하 속도보다 작지 않다";
        return false;
    }
    const loomzero::Body& body = world.PlayerState().body;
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
    loomzero::World world;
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
    const loomzero::Body& body = world.PlayerState().body;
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
    loomzero::World world;
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return false;
    }
    const loomzero::Body& body = world.PlayerState().body;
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

loomzero::TransitionPhase Phase(const loomzero::World& world) { return world.CurrentTransition().phase; }

// 문 쪽으로 누른 채 전환이 시작될 때까지 돌린다
bool StepUntilTransition(loomzero::World& world, int moveX) {
    for (int t = 0; t < kTickLimit; ++t) {
        world.Step(Hold(moveX));
        if (Phase(world) != loomzero::TransitionPhase::None) {
            return true;
        }
    }
    return false;
}

const loomzero::Room* FindRoom(const loomzero::World& world, std::string_view name) {
    for (const loomzero::Room& room : world.Rooms()) {
        if (room.name == name) {
            return &room;
        }
    }
    return nullptr;
}

// 카메라 한 축의 규칙: 몸통 가운데를 화면 가운데에 두고 방 밖을 비추지 않게 자른 뒤 정수 픽셀로 반올림한다
int ExpectedCamera(float center, float roomSize, float viewSize) {
    return framework::SnapToPixel(std::clamp(center - viewSize * 0.5f, 0.0f, std::max(0.0f, roomSize - viewSize)));
}

// 전환 하나를 끝까지 확인한다. 열림 doorTicks → 스크롤 scrollTicks → 닫힘 doorTicks 틱이고, 그동안 입력 이벤트는 버린다.
// 스크롤이 시작되면 플레이어 y 는 두 문 아래끝의 차이만큼 옮겨지고 그 뒤로는 그대로다. 카메라는 가로로 한 화면, 세로로는 옛 방 화면에서
// 새 방 화면까지 한쪽으로만 흐른다. 스크롤이 끝나면 플레이어는 새 방 들어온 문 바로 안쪽, 카메라는 새 방 그쪽 끝·세로 규칙 자리다
bool CheckTransition(loomzero::World& world, const std::string& toName, std::string& reason) {
    const loomzero::Player& player = world.PlayerState();
    const int instance = player.instance;
    const int side = world.CurrentTransition().side;
    const std::string where = toName + " 로 가는 전환: ";
    const loomzero::Room* target = FindRoom(world, toName);
    const loomzero::Door* exitDoor = world.CurrentRoom().DoorOn(side);
    const loomzero::Door* entryDoor = target ? target->DoorOn(-side) : nullptr;
    if (!exitDoor || !entryDoor) {
        reason = where + "검사 배치가 틀렸다: 나가는 문이나 들어갈 문이 없다";
        return false;
    }
    const float doorShift = static_cast<float>((entryDoor->ty1 - exitDoor->ty1) * kTileSize);
    const float y = player.body.y + doorShift;
    const float startCameraY = static_cast<float>(world.CameraY()) + doorShift;
    const int endCameraY = ExpectedCamera(y, target->PixelHeight(), static_cast<float>(loomzero::kViewHeight));
    const int cameraDirY = endCameraY > startCameraY ? 1 : (endCameraY < startCameraY ? -1 : 0);
    // 열리는 동안 방·잡몹·플레이어가 멈춰 있다. 첫 틱에 누른 점프는 버린다
    std::vector<float> mobXs;
    for (const loomzero::Mob& mob : world.Mobs()) {
        mobXs.push_back(mob.body.x);
    }
    const float playerX = player.body.x;
    world.Step(PressJump(side));
    for (int t = 1; t < kTuning.doorTicks - 1; ++t) {
        world.Step(Hold(side));
    }
    size_t i = 0;
    for (const loomzero::Mob& mob : world.Mobs()) {
        if (i >= mobXs.size() || mob.body.x != mobXs[i]) {
            reason = where + "문이 열리는 동안 잡몹이 움직였다";
            return false;
        }
        i++;
    }
    if (Phase(world) != loomzero::TransitionPhase::Opening || player.body.x != playerX) {
        reason = where + "doorTicks 가 지나기 전에 열림이 끝났거나 플레이어가 움직였다";
        return false;
    }
    world.Step(Hold(side));
    const loomzero::Room& to = world.CurrentRoom();
    if (Phase(world) != loomzero::TransitionPhase::Scrolling || to.name != toName || LiveMobs(world) != 0) {
        reason = where + "doorTicks 뒤에 스크롤이 시작되지 않았거나 옛 방 잡몹이 남았다";
        return false;
    }
    const loomzero::Transition& tr = world.CurrentTransition();
    if (std::fabs(std::fabs(tr.endCameraX - tr.startCameraX) - static_cast<float>(loomzero::kVirtualWidth)) > kEps) {
        reason = where + "카메라가 한 화면만큼 흐르지 않는다";
        return false;
    }
    if (std::fabs(player.body.y - y) > kEps || std::fabs(tr.startCameraY - startCameraY) > kEps ||
        std::fabs(tr.endCameraY - static_cast<float>(endCameraY)) > kEps) {
        reason = where + "플레이어 y 가 두 문 아래끝 차이만큼 옮겨지지 않았거나 세로 카메라가 옛 방 화면에서 새 방 화면으로 가지 않는다";
        return false;
    }
    int lastCamera = world.CameraX();
    int lastCameraY = world.CameraY();
    for (int t = 0; t < kTuning.scrollTicks; ++t) {
        world.Step(Hold(side));
        if ((world.CameraX() - lastCamera) * side < 0 || (world.CameraY() - lastCameraY) * cameraDirY < 0 ||
            (cameraDirY == 0 && world.CameraY() != lastCameraY) || std::fabs(player.body.y - y) > kEps) {
            reason = where + "스크롤 중 카메라가 거꾸로 갔거나 플레이어 높이가 바뀌었다";
            return false;
        }
        lastCamera = world.CameraX();
        lastCameraY = world.CameraY();
    }
    const float entryLeft = side > 0 ? static_cast<float>(kTileSize) : to.PixelWidth() - kTileSize - kTuning.playerWidth;
    const float entryCamera = side > 0 ? 0.0f : to.PixelWidth() - static_cast<float>(loomzero::kVirtualWidth);
    if (Phase(world) != loomzero::TransitionPhase::Closing || std::fabs(Left(player.body) - entryLeft) > kEps ||
        std::fabs(static_cast<float>(world.CameraX()) - entryCamera) > kEps || world.CameraY() != endCameraY) {
        reason = where + "스크롤이 끝났을 때 플레이어가 들어온 문 안쪽에 없거나 카메라가 새 방 끝에 있지 않다";
        return false;
    }
    for (int t = 0; t < kTuning.doorTicks; ++t) {
        world.Step(Hold(0));
    }
    if (Phase(world) != loomzero::TransitionPhase::None || player.instance != instance) {
        reason = where + "doorTicks 뒤에 닫힘이 끝나지 않았거나 플레이어 인스턴스가 바뀌었다";
        return false;
    }
    if (world.CameraY() != endCameraY || std::fabs(player.body.y - y) > kEps) {
        reason = where + "닫힘이 끝날 때 세로 카메라가 튀었거나 플레이어 높이가 바뀌었다";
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
    loomzero::World world;
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) || !world.LoadRooms(DoorRooms(), err)) {
        reason = err;
        return false;
    }
    const loomzero::Body& body = world.PlayerState().body;
    const float standY = kFloorTop - kTuning.playerHeight;
    if (world.CurrentRoom().name != "A" || LiveMobs(world) != 1) {
        reason = "시작 방 A 에서 시작하지 않았거나 잡몹이 없다";
        return false;
    }
    // 몸통이 문 높이 위로 삐져나와 있으면 문에 붙어 밀어도 열리지 않고, 내려와 문 높이 안에 들면 열린다
    const float rightDoorLeft = 19.0f * kTileSize;
    PlacePlayer(world, rightDoorLeft - kTuning.playerWidth, kDoorTop - 4.0f);
    world.Step(Hold(1));
    if (Phase(world) != loomzero::TransitionPhase::None) {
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
        if (Phase(world) != loomzero::TransitionPhase::None) {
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
int ShootUntilMobsGone(loomzero::World& world) {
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
    loomzero::World world;
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0))) {
        reason = "시작 바닥에 서지 않았다";
        return false;
    }
    const loomzero::Body& body = world.PlayerState().body;
    const std::vector<loomzero::Shot>& shots = world.Shots();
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
    const loomzero::Shot& first = shots.front();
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
    const float viewRight = static_cast<float>(world.CameraX() + loomzero::kVirtualWidth);
    bool insideWall = false;
    for (int t = 0; t < kTickLimit && !shots.empty(); ++t) {
        world.Step(Hold(0));
        for (const loomzero::Shot& shot : shots) {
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
    loomzero::World world;
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0))) {
        reason = "시작 바닥에 서지 않았다";
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    // 눌렀다 바로 떼면 일반 샷만 나간다
    world.Step(PressShot());
    world.Step(Hold(0));
    if (ChargedShots(world) != 0 || player.charge != 0) {
        reason = "바로 뗀 샷 키가 차지샷을 쏘았거나 충전이 남았다";
        return false;
    }
    // 누르고 있으면 모으는 중(1)을 먼저 거친다. 다 모으기 전에 떼면 차지샷이 나가지 않는다
    world.Step(PressShot());
    for (int t = 0; t < kTickLimit && player.charge == 0; ++t) {
        world.Step(HoldShot());
    }
    if (player.charge != 1) {
        reason = "샷 키를 누르고 있는데 충전이 모으는 중(1)을 거치지 않았다";
        return false;
    }
    world.Step(Hold(0));
    if (ChargedShots(world) != 0 || player.charge != 0) {
        reason = "다 모으기 전에 뗐는데 차지샷이 나갔거나 충전이 남았다";
        return false;
    }
    // 다 모은 뒤 떼면 차지샷이 한 발 나가고 충전이 풀린다. 모으는 동안 충전 단계는 내려가지 않는다
    world.Step(PressShot());
    int last = 0;
    for (int t = 0; t < kTickLimit && player.charge < 2; ++t) {
        world.Step(HoldShot());
        if (player.charge < last) {
            reason = "모으는 동안 충전 단계가 내려갔다";
            return false;
        }
        last = player.charge;
    }
    if (player.charge != 2) {
        reason = "샷 키를 누르고 있어도 충전이 다 차지 않았다";
        return false;
    }
    world.Step(Hold(0));
    if (ChargedShots(world) != 1 || player.charge != 0) {
        reason = "다 모은 뒤 뗐는데 차지샷이 한 발 나가지 않았거나 충전이 남았다";
        return false;
    }
    for (const loomzero::Shot& shot : world.Shots()) {
        if (shot.charged && (shot.radius != kTuning.chargedShotRadius || shot.damage != kTuning.chargedShotDamage)) {
            reason = "차지샷의 크기나 피해가 튜닝 값과 다르다";
            return false;
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 샷이 나간 틱을 머즐 플래시 틱(muzzleTick)으로 적고(차지샷이면 muzzleCharged), 나가지 않은 샷(maxShots)은 적지 않는다.
// 샷은 낸 자리 x(startX)를 지닌다. 다시 시작하면 머즐 플래시 틱이 지워진다
bool RunShotMuzzleTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0))) {
        reason = "시작 바닥에 서지 않았다";
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const loomzero::Body& body = player.body;
    const std::vector<loomzero::Shot>& shots = world.Shots();
    if (player.muzzleTick != -1) {
        reason = "아직 쏘지 않았는데 머즐 플래시 틱이 있다";
        return false;
    }
    world.Step(PressShot());
    if (shots.size() != 1 || player.muzzleTick != world.TickCount() || player.muzzleCharged) {
        reason = "일반 샷을 낸 틱이 머즐 플래시 틱으로 적히지 않았거나 차지샷으로 적혔다";
        return false;
    }
    const float spawnX = Right(body) + kTuning.shotRadius;
    if (std::fabs(shots.front().startX - spawnX) > kEps || std::fabs(shots.front().x - (spawnX + PerTick(kTuning.shotSpeed))) > kEps) {
        reason = "샷의 낸 자리 x 가 몸통 오른쪽 끝 + 반지름이 아니다";
        return false;
    }
    // maxShots 발이 날아가는 동안 누른 샷은 나가지 않고 머즐 플래시 틱도 그대로다
    int64_t lastFired = player.muzzleTick;
    for (int i = 1; i < kTuning.maxShots + 2; ++i) {
        world.Step(Hold(0));
        const size_t before = shots.size();
        world.Step(PressShot());
        const bool fired = shots.size() > before;
        if (fired) {
            lastFired = world.TickCount();
        }
        if (player.muzzleTick != lastFired) {
            reason = fired ? "나간 샷의 틱이 머즐 플래시 틱으로 적히지 않았다" : "나가지 않은 샷이 머즐 플래시 틱을 바꿨다";
            return false;
        }
    }
    if (static_cast<int>(shots.size()) != kTuning.maxShots) {
        reason = "검사 배치가 틀렸다: maxShots 에 이르지 않았다";
        return false;
    }
    // 다 모은 차지샷을 떼면 그 틱이 차지샷 머즐 플래시로 적힌다. 낸 자리는 차지샷 반지름만큼 몸통 밖이다
    for (int t = 0; t < kTickLimit && !shots.empty(); ++t) {
        world.Step(Hold(0));
    }
    world.Step(PressShot());
    for (int t = 0; t < kTickLimit && player.charge < 2; ++t) {
        world.Step(HoldShot());
    }
    world.Step(Hold(0));
    if (ChargedShots(world) != 1 || player.muzzleTick != world.TickCount() || !player.muzzleCharged) {
        reason = "차지샷을 낸 틱이 차지샷 머즐 플래시로 적히지 않았다";
        return false;
    }
    for (const loomzero::Shot& shot : shots) {
        if (shot.charged && std::fabs(shot.startX - (Right(body) + kTuning.chargedShotRadius)) > kEps) {
            reason = "차지샷의 낸 자리 x 가 몸통 오른쪽 끝 + 차지샷 반지름이 아니다";
            return false;
        }
    }
    // 왼쪽을 보면 낸 자리는 몸통 왼쪽 끝 - 반지름이다
    for (int t = 0; t < kTickLimit && !shots.empty(); ++t) {
        world.Step(Hold(0));
    }
    world.Step(Hold(-1));
    world.Step(PressShot());
    if (shots.size() != 1 || std::fabs(shots.front().startX - (Left(body) - kTuning.shotRadius)) > kEps || player.muzzleCharged) {
        reason = "왼쪽을 볼 때 샷의 낸 자리 x 가 몸통 왼쪽 끝 - 반지름이 아니거나 차지샷으로 적혔다";
        return false;
    }
    world.Reset();
    if (player.muzzleTick != -1) {
        reason = "Reset 뒤에 머즐 플래시 틱이 남았다";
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
    loomzero::World world;
    if (!MakeWorld(world, kShotWallRoom, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 잡몹이 하나 나오지 않았다";
        return false;
    }
    const loomzero::Mob& mob = *world.Mobs().begin();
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
        const loomzero::Shot& shot = world.Shots().front();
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
    loomzero::World world;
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
        const loomzero::Mob& mob = *world.Mobs().begin();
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
    const std::vector<loomzero::Explosion>& explosions = world.Explosions();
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
    for (int t = 0; t < kTickLimit && (world.PlayerState().charge < 2 || !world.Shots().empty()); ++t) {
        world.Step(HoldShot());
    }
    world.Step(HoldShot(1));
    if (LiveMobs(world) != 1 || world.PlayerState().charge != 2 || !world.Shots().empty() ||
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
    loomzero::World world;
    if (!MakeWorld(world, kWideRoom, reason)) {
        return false;
    }
    const float standY = kFloorTop - kTuning.playerHeight;
    const float spawnX = 41.5f * kTileSize;
    auto spawnInRange = [&]() {
        const float left = static_cast<float>(world.CameraX()) - kTuning.cullMargin;
        const float right = static_cast<float>(world.CameraX() + loomzero::kVirtualWidth) + kTuning.cullMargin;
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
    loomzero::World world;
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return false;
    }
    const loomzero::Body& body = world.PlayerState().body;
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
    const std::vector<loomzero::Shot>& shots = world.Shots();
    if (shots.size() != 1 || shots.front().vx != -kTuning.shotSpeed || shots.front().x + shots.front().radius > Left(body) + kEps) {
        reason = "벽 미끄럼 중 쏜 샷이 벽 반대쪽으로 나가지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunShotAcrossDoorTest(std::string& reason) {
    loomzero::World world;
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) || !world.LoadRooms(DoorRooms(), err)) {
        reason = err;
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    // A 오른쪽 문 두 칸 앞에서 다 모은 뒤 샷 키를 누른 채 문으로 들어간다
    PlacePlayer(world, kRightWallLeft - kTuning.playerWidth - 2.0f * kTileSize, kFloorTop - kTuning.playerHeight);
    world.Step(PressShot());
    for (int t = 0; t < kTickLimit && player.charge < 2; ++t) {
        world.Step(HoldShot());
    }
    for (int t = 0; t < kTickLimit && Phase(world) == loomzero::TransitionPhase::None; ++t) {
        world.Step(HoldShot(1));
    }
    if (player.charge != 2 || Phase(world) == loomzero::TransitionPhase::None) {
        reason = "검사 배치가 틀렸다: 다 모으지 못했거나 문 전환이 시작되지 않았다";
        return false;
    }
    // 전환 중에 뗀 샷 키는 전환이 끝난 다음 틱에 뗀 것으로 가서 차지샷이 나가고 충전이 풀린다
    for (int t = 0; t < kTickLimit && Phase(world) != loomzero::TransitionPhase::None; ++t) {
        world.Step(Hold(0));
    }
    world.Step(Hold(0));
    if (world.CurrentRoom().name != "B" || player.charge != 0 || ChargedShots(world) != 1) {
        reason = "전환 중에 뗀 샷 키가 전환 뒤에 차지샷으로 나가지 않았거나 충전이 남았다";
        return false;
    }
    // 샷이 날아가는 중에 다른 방으로 옮기면 스크롤이 시작될 때 샷을 지운다
    if (!StepUntilTransition(world, -1) || world.Shots().empty()) {
        reason = "검사 배치가 틀렸다: B 왼쪽 문 전환이 시작되지 않았거나 그 전에 샷이 사라졌다";
        return false;
    }
    for (int t = 0; t < kTickLimit && Phase(world) == loomzero::TransitionPhase::Opening; ++t) {
        world.Step(Hold(-1));
    }
    if (Phase(world) != loomzero::TransitionPhase::Scrolling || !world.Shots().empty()) {
        reason = "방을 옮기는데 옛 방의 샷이 남았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 플레이어 몸통 가운데를 첫 잡몹 몸통 가운데에 맞추고 발을 잡몹 발 높이에 둔다
void OverlapPlayerWithMob(loomzero::World& world) {
    const loomzero::Body& mb = (*world.Mobs().begin()).body;
    world.TeleportPlayer(mb.x, Bottom(mb) - world.PlayerState().body.h * 0.5f);
}

// 잡몹에 겹쳐 둔 채 쓰러질 때까지 돌린다. 맞은 틱마다 체력이 피해만큼 줄고, 맞은 뒤 invulnTicks 틱 동안은 다시 맞지 않는다.
// 맞은 횟수를 돌려준다(-1 이면 실패, reason 에 까닭)
int OverlapUntilDead(loomzero::World& world, std::string& reason) {
    const loomzero::Player& player = world.PlayerState();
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

// 피격 히트스톱을 끄고 끝나면 기본값으로 되돌린다. 무적·밀림·다시 시작을 틱 수로 재는 시험에 쓴다(피격 히트스톱과 이 규칙들이
// 맞물리는 것은 hurt_hitstop 시험이 본다)
struct NoHurtHitstop {
    NoHurtHitstop() { loomzero::MutableTuning().hurtHitstopTicks = 0; }
    NoHurtHitstop(const NoHurtHitstop&) = delete;
    NoHurtHitstop& operator=(const NoHurtHitstop&) = delete;
    ~NoHurtHitstop() { loomzero::MutableTuning().hurtHitstopTicks = loomzero::kDefaultTuning.hurtHitstopTicks; }
};

bool RunPlayerHurtTest(std::string& reason) {
    const NoHurtHitstop noHitstop;
    loomzero::World world;
    if (!MakeWorld(world, kShotRoom, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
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
    const NoHurtHitstop noHitstop;
    loomzero::World world;
    if (!MakeWorld(world, kShotRoom, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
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
    const NoHurtHitstop noHitstop;
    loomzero::World world;
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) || !world.LoadRooms(DoorRooms(), err)) {
        reason = err;
        return false;
    }
    if (!StepUntilTransition(world, 1)) {
        reason = "검사 배치가 틀렸다: 오른쪽 문으로 전환이 시작되지 않았다";
        return false;
    }
    for (int t = 0; t < kTickLimit && Phase(world) != loomzero::TransitionPhase::None; ++t) {
        world.Step(Hold(0));
    }
    const loomzero::Player& player = world.PlayerState();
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

bool RunRoomLinkErrorsTest(std::string& reason) {
    // 오류가 난 방 묶음은 받지 않고 돌던 묶음을 둔다
    loomzero::World world;
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) || !world.LoadRooms(DoorRooms(), err)) {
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
        std::vector<loomzero::RoomSource> rooms;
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
        {"칸 수가 다른 문", {{"A", replaced(a, "#..................|", "#..................#")}, {"B", b}, {"C", c}}, "칸 수가 다르다"},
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
    loomzero::Room room;
    std::string err;
    if (!loomzero::ParseRoom("x", text, room, err)) {
        reason = err;
        return false;
    }
    const std::vector<loomzero::Torch> expected = {{3, 1}, {18, 8}};
    if (room.torches != expected) {
        reason = "횃불 위치·순서가 다르다";
        return false;
    }
    for (const loomzero::Torch& torch : room.torches) {
        if (room.IsSolid(torch.tx, torch.ty) || room.IsOneWay(torch.tx, torch.ty)) {
            reason = "횃불 칸이 빈칸이 아니다";
            return false;
        }
    }
    return true;
}

bool RunRoomParseErrorsTest(std::string& reason) {
    loomzero::Room room;
    std::string err;
    std::string twoPlayers(kFlatRoom);
    twoPlayers[twoPlayers.find('.')] = 'P';
    if (loomzero::ParseRoom("x", twoPlayers, room, err) || err.find("'P'") == std::string::npos) {
        reason = "플레이어 시작점이 둘인 방을 받아들였다";
        return false;
    }
    std::string badGlyph(kFlatRoom);
    badGlyph[badGlyph.find('.')] = '?';
    if (loomzero::ParseRoom("x", badGlyph, room, err) || err.find("'?'") == std::string::npos) {
        reason = "모르는 글자가 있는 방을 받아들였다";
        return false;
    }
    // 완만한 경사의 반칸 변은 같은 높이 변과 맞닿아야 하고, 반칸 블록은 혼자 놓아도 된다
    std::string brokenGentle(kFlatRoom);
    brokenGentle[brokenGentle.find("P.") + 3] = 'r';
    if (loomzero::ParseRoom("x", brokenGentle, room, err) || err.find("칸 (5, 8): 완만한 경사") == std::string::npos) {
        reason = "반칸 변이 끊긴 완만한 경사를 받아들였다(" + err + ")";
        return false;
    }
    std::string loneHalf(kFlatRoom);
    loneHalf[loneHalf.find("P.") + 3] = '_';
    if (!loomzero::ParseRoom("x", loneHalf, room, err) || room.ShapeAt(5, 8) != framework::TileShape::HalfBlock) {
        reason = "혼자 놓은 반칸 블록을 읽지 못했다: " + err;
        return false;
    }
    // 스폰 글자표에 없는 글자와 지운 기능의 연결 줄은 모르는 것으로 거절한다
    for (const char unknown : {'Z'}) {
        std::string unknownGlyph(kFlatRoom);
        unknownGlyph[unknownGlyph.find('.')] = unknown;
        if (loomzero::ParseRoom("x", unknownGlyph, room, err) || err.find(std::string("'") + unknown + "'") == std::string::npos) {
            reason = std::string("스폰 글자표에 없는 글자 '") + unknown + "' 가 있는 방을 받아들였다";
            return false;
        }
    }
    if (loomzero::ParseRoom("x", std::string(kFlatRoom) + "\nability = Slide\n", room, err) || err.find("빈 줄과") == std::string::npos) {
        reason = "ability 연결 줄이 있는 방을 받아들였다";
        return false;
    }
    const std::string_view nineLines = kFlatRoom.substr(0, kFlatRoom.rfind('\n', kFlatRoom.size() - 2) + 1);
    if (loomzero::ParseRoom("x", nineLines, room, err) || err.find("줄") == std::string::npos) {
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
                                    // 'L' GentleUpLeftHigh(10), '_' HalfBlock(11), '^' Spike(12), 그 밖은 빈칸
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
                       "{\"value\":11,\"identifier\":\"HalfBlock\"},{\"value\":12,\"identifier\":\"Spike\"}]},"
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
                                    : c == '^'  ? "12"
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
    // 방 텍스트와 같이 지도는 첫 빈 줄까지다
    size_t pos = 0;
    bool inMap = true;
    while (pos < text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        const std::string line(text.substr(pos, end - pos));
        pos = end + 1;
        inMap = inMap && !line.empty();
        if (inMap) {
            level.rows.push_back(line);
            continue;
        }
        const size_t eq = line.find(" = ");
        if (eq == std::string::npos) {
            continue;
        }
        const std::string key = line.substr(0, eq);
        const std::string value = line.substr(eq + 3);
        level.fields.push_back(LdtkStringField(key == "left" ? "Left" : (key == "right" ? "Right" : "Backdrop"), "String", value));
    }
    for (int ty = 0; ty < static_cast<int>(level.rows.size()); ++ty) {
        for (int tx = 0; tx < static_cast<int>(level.rows[static_cast<size_t>(ty)].size()); ++tx) {
            switch (level.rows[static_cast<size_t>(ty)][static_cast<size_t>(tx)]) {
                case 'P': level.entities.push_back(LdtkEntityAt("Player", tx, ty, 0.5f, 0.5f)); break;
                case '*': level.entities.push_back(LdtkEntityAt("Torch", tx, ty, 0.0f, 0.0f)); break;
                case 'w': level.entities.push_back(LdtkEntityAt("Walker", tx, ty, 0.5f, 1.0f)); break;
                case 't': level.entities.push_back(LdtkEntityAt("Turret", tx, ty, 0.5f, 1.0f)); break;
                case 'd': level.entities.push_back(LdtkEntityAt("Dummy", tx, ty, 0.5f, 1.0f)); break;
                case 'E': level.entities.push_back(LdtkEntityAt("Entry", tx, ty, 0.5f, 1.0f)); break;
                case 'B': level.entities.push_back(LdtkEntityAt("Boss", tx, ty, 0.5f, 1.0f, 2 * kTileSize, 2 * kTileSize)); break;
                default: break;
            }
        }
    }
    std::reverse(level.entities.begin(), level.entities.end());
    return level;
}

bool ParseTextRooms(const std::vector<loomzero::RoomSource>& sources, std::vector<loomzero::Room>& out, std::string& error) {
    for (const loomzero::RoomSource& source : sources) {
        loomzero::Room room;
        if (!loomzero::ParseRoom(source.name, source.text, room, error)) {
            return false;
        }
        out.push_back(std::move(room));
    }
    return true;
}

bool RunLdtkMatchesTextTest(std::string& reason) {
    // 같은 내용을 방 텍스트와 LDtk 레벨로 적으면 같은 방이 된다(경사를 포함한 타일, 시작점, 스폰 순서, 횃불, 문 연결)
    std::string torches(kPatrolRoom);
    torches[torches.find("#...") + 3] = '*';
    torches[torches.rfind("..#") + 1] = '*';
    std::string turrets(kPatrolRoom);
    turrets[turrets.rfind('w')] = 't';
    const std::string outdoor = std::string(kPatrolRoom) + "\nbackdrop = " + loomzero::Backdrops().front().name + "\n";
    const std::vector<std::vector<loomzero::RoomSource>> sets = {
        DoorRooms(), {{"T", torches}}, {{"U", turrets}}, {{"P", std::string(kPatrolRoom)}}, {{"O", std::string(kOneWayRoom)}},
        {{"S", std::string(kSlopeRoom)}}, {{"G", std::string(kGentleSlopeRoom)}}, TallDoorRooms(),
        {{"Tall", std::string(kTallRoom)}}, {{"Pit", std::string(kPitRoom)}}, BossRooms(), {{"Out", outdoor}}};
    for (const std::vector<loomzero::RoomSource>& sources : sets) {
        std::vector<loomzero::Room> fromText;
        std::vector<loomzero::Room> fromLdtk;
        std::vector<LdtkLevel> levels;
        for (const loomzero::RoomSource& source : sources) {
            levels.push_back(LdtkLevelFromText(source.name, source.text));
        }
        std::string err;
        if (!ParseTextRooms(sources, fromText, err) || !loomzero::AppendLdtkRooms("test.ldtk", LdtkProjectJson(levels), fromLdtk, err)) {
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
        {"보스 둘", LdtkProjectJson({with(flat, [](LdtkLevel& l) {
             l.entities.push_back(LdtkEntityAt("Boss", 10, 8, 0.5f, 1.0f));
             l.entities.push_back(LdtkEntityAt("Boss", 14, 8, 0.5f, 1.0f));
         })}), "보스 스폰은 한 개까지"},
        {"구덩이가 있는 보스 방", LdtkProjectJson({with(flat, [](LdtkLevel& l) {
             l.entities.push_back(LdtkEntityAt("Boss", 10, 8, 0.5f, 1.0f));
             l.rows[9][5] = '.';
         })}), "구덩이"},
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
        {"모르는 원경", LdtkProjectJson({with(flat, [](LdtkLevel& l) { l.fields.push_back(LdtkStringField("Backdrop", "String", "Nowhere")); })}), "모르는 원경 'Nowhere'"},
        {"JSON 오류", "{\"jsonVersion\":", "test.ldtk: 1:"},
    };
    for (const Case& test : cases) {
        std::vector<loomzero::Room> rooms;
        std::string err;
        if (loomzero::AppendLdtkRooms("test.ldtk", test.json, rooms, err) || err.find(test.expect) == std::string::npos ||
            err.rfind("test.ldtk: ", 0) != 0 || !rooms.empty()) {
            reason = std::string(test.what) + ": 받아들였거나 오류가 다르다(" + err + ")";
            return false;
        }
    }
    // 읽기에 실패하면 돌던 방 묶음을 그대로 둔다
    loomzero::World world;
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) || !world.LoadRooms(DoorRooms(), err)) {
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
std::string LdtkGameTileset(int padding = loomzero::tileset::kPadding) {
    namespace ts = loomzero::tileset;
    return "{\"uid\":7,\"identifier\":\"Tiles\",\"relPath\":\"../Assets/tileset.png\",\"pxWid\":" + std::to_string(ts::kWidth) +
           ",\"pxHei\":" + std::to_string(ts::kHeight) + ",\"tileGridSize\":" + std::to_string(ts::kTileSize) +
           ",\"spacing\":" + std::to_string(ts::kSpacing) + ",\"padding\":" + std::to_string(padding) + "}";
}

// 타일 번호 id 를 (px, py) 에 둔 LDtk 타일 JSON. src 는 게임 타일셋 격자에서 번호로 구하고 srcShift 만큼 어긋나게 할 수 있다
std::string LdtkTile(int px, int py, int id, int flip = 0, int srcShift = 0) {
    namespace ts = loomzero::tileset;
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
           std::to_string(kTileSize) + ",\"__cWid\":" + std::to_string(loomzero::kViewTilesX) + ",\"__cHei\":" +
           std::to_string(loomzero::kViewTilesY) + ",\"__pxTotalOffsetX\":0,\"__pxTotalOffsetY\":0,\"__tilesetDefUid\":7,"
           "\"gridTiles\":[" + (type == "Tiles" ? list : "") + "],\"autoLayerTiles\":[" + (type == "Tiles" ? "" : list) + "]}";
}

// 코드 오토타일: 벽은 트인 쪽 마스크의 돌, 경사는 모양마다 정한 타일, 원웨이는 끝 조각이고, 벽이 아닌 칸마다 뒷벽과 바로 위가 벽이면
// 그림자다. 반칸 블록은 옆 칸이 맞댄 변의 높이가 0 인 쪽이 트인 변형이다. 경사는 칸 높이 전체인 변과 아랫변을 맞댄 벽만 가리고,
// 문 칸에는 칸 패스 타일이 없다
bool RunAutoTilesTest(std::string& reason) {
    namespace ts = loomzero::tileset;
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
        "\n"
        "right = B\n";
    // 반칸 블록 칸이 옆 칸 쪽으로 트였는지: 옆 칸이 고체가 아니고 맞댄 변의 높이가 0 이다
    auto openToward = [](const loomzero::Room& r, int tx, int ty, int side) {
        const framework::TileShape n = r.ShapeAt(tx + side, ty);
        const framework::SlopeEdges e = framework::SlopeEdgesOf(n);
        return n != framework::TileShape::Solid && (side > 0 ? e.left : e.right) == 0;
    };
    loomzero::Room room;
    std::string err;
    if (!loomzero::ParseRoom("A", kText, room, err)) {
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
            const loomzero::RoomTile* base = b < room.backTiles.size() ? &room.backTiles[b++] : nullptr;
            if (!base || base->x != tx * kTileSize || base->y != ty * kTileSize || !isBack(base->id)) {
                reason = "벽이 아닌 칸 (" + std::to_string(tx) + ", " + std::to_string(ty) + ") 에 뒷벽이 없다";
                return false;
            }
            if (room.IsWall(tx, ty - 1)) {
                const loomzero::RoomTile* shadow = b < room.backTiles.size() ? &room.backTiles[b++] : nullptr;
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
            const loomzero::RoomTile* tile = f < room.frontTiles.size() ? &room.frontTiles[f++] : nullptr;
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
        for (const loomzero::RoomTile& tile : room.frontTiles) {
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
    using loomzero::RoomTile;
    const LdtkLevel flat = LdtkLevelFromText("F", kFlatRoom);
    LdtkLevel both = flat;
    both.name = "Both";
    both.topLayers = {LdtkTileLayer("Deco", "Tiles", {LdtkTile(16, 16, 5, 1)})};
    both.collisionTiles = ",\"__tilesetDefUid\":7,\"autoLayerTiles\":[" + LdtkTile(0, 0, 3) + "," + LdtkTile(16, 0, 4, 2) + "]";
    both.bottomLayers = {LdtkTileLayer(loomzero::kBackTileLayer, "AutoLayer", {LdtkTile(0, 16, 32), LdtkTile(0, 16, 35, 3)})};
    LdtkLevel backOnly = flat;
    backOnly.name = "BackOnly";
    backOnly.bottomLayers = {LdtkTileLayer(loomzero::kBackTileLayer, "AutoLayer", {LdtkTile(32, 32, 33)})};
    LdtkLevel frontOnly = flat;
    frontOnly.name = "FrontOnly";
    frontOnly.collisionTiles = ",\"__tilesetDefUid\":7,\"autoLayerTiles\":[" + LdtkTile(48, 0, 7) + "]";
    LdtkLevel emptyBack = flat;
    emptyBack.name = "EmptyBack";
    emptyBack.bottomLayers = {LdtkTileLayer(loomzero::kBackTileLayer, "AutoLayer", {})};
    std::vector<loomzero::Room> rooms;
    std::string err;
    if (!loomzero::AppendLdtkRooms("test.ldtk", LdtkProjectJson({both, backOnly, frontOnly, emptyBack}, kTileSize, LdtkGameTileset()), rooms,
                                   err)) {
        reason = err;
        return false;
    }
    std::vector<RoomTile> autoBack;
    std::vector<RoomTile> autoFront;
    loomzero::AutoBackTiles(rooms[0], autoBack);
    loomzero::AutoFrontTiles(rooms[0], autoFront);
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
    namespace ts = loomzero::tileset;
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
        {"방 밖 타일", LdtkProjectJson({withDeco(LdtkTile(loomzero::kViewTilesX * kTileSize, 0, 1))}, kTileSize, LdtkGameTileset()),
         "방과 겹치지 않는다"},
    };
    for (const Case& test : cases) {
        std::vector<loomzero::Room> rooms;
        std::string err;
        if (loomzero::AppendLdtkRooms("test.ldtk", test.json, rooms, err) || err.find(test.expect) == std::string::npos ||
            err.rfind("test.ldtk: F: ", 0) != 0 || !rooms.empty()) {
            reason = std::string(test.what) + ": 받아들였거나 오류가 다르다(" + err + ")";
            return false;
        }
    }
    // 방에 걸친 타일과 마지막 번호는 받아들인다
    std::vector<loomzero::Room> rooms;
    std::string err;
    if (!loomzero::AppendLdtkRooms("test.ldtk", LdtkProjectJson({withDeco(LdtkTile(-kTileSize + 1, 0, count - 1))}, kTileSize, LdtkGameTileset()),
                                   rooms, err)) {
        reason = "방에 걸친 타일을 받아들이지 않았다: " + err;
        return false;
    }
    return true;
}

bool RunLdtkSampleProjectTest(std::string& reason) {
    // 샘플 방 묶음(Rooms/*.ldtk)이 읽히고 문 연결 검사를 통과하며, 시작 방에서 시작한다
    loomzero::World world;
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) ||
        !world.LoadRoomDirectory(fs::path(LOOM_LOOMZERO_DIR) / "Rooms", err)) {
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

const framework::SpriteAnimSet* SheetNamed(const loomzero::World& world, std::string_view name) {
    for (const loomzero::CharacterSheet& sheet : world.Sprites()) {
        if (sheet.name == name) {
            return sheet.set.get();
        }
    }
    return nullptr;
}

// 플레이어와 모든 잡몹의 재생기가 제 이름의 시트로 묶여 태그를 틀고 있는지
bool AnimatorsBound(const loomzero::World& world, std::string& reason) {
    const framework::SpriteAnimator& player = world.PlayerState().anim.animator;
    if (player.Set() == nullptr || player.Set() != SheetNamed(world, loomzero::kPlayerSheet) || player.Current().empty()) {
        reason = "플레이어 재생기가 플레이어 시트로 묶이지 않았거나 태그가 없다";
        return false;
    }
    for (const loomzero::Mob& mob : world.Mobs()) {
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

// 시험용 피격 상자(hurtbox) 슬라이스. 키 하나라 모든 프레임에 같은 캔버스 사각형이고, 같은 이름 이벤트를 단 프레임에서만 켜진다.
// 사각형은 피벗 가로 가운데에서 비켜 두어 좌우 뒤집기가 보인다
struct HurtSlice {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
};
std::string HurtSliceJson(const HurtSlice& r) {
    return "\n   { \"name\": \"hurtbox\", \"keys\": [{ \"frame\": 0, \"bounds\": {\"x\": " + std::to_string(r.x) +
           ", \"y\": " + std::to_string(r.y) + ", \"w\": " + std::to_string(r.w) + ", \"h\": " + std::to_string(r.h) + " } }] },";
}

// 시트 JSON 셀 사용자 데이터로 frames 마다 hurtbox 이벤트를 다는 셀 목록(쉼표로 이은 셀들, 앞뒤 쉼표는 없다)
std::string HurtEventCels(const std::vector<int>& frames) {
    std::string out;
    for (const int f : frames) {
        out += std::string(out.empty() ? "" : ", ") + "{ \"frame\": " + std::to_string(f) + ", \"data\": \"hurtbox\" }";
    }
    return out;
}

// 시트 파일 하나의 글자 바꾸기. from 은 그 파일에 한 번만 나와야 한다
struct SheetEdit {
    std::string file;
    std::string from;
    std::string to;
};

// 실제 시트 묶음에 edits 를 적용해 world 에 읽힌다
bool LoadEditedSheets(loomzero::World& world, const std::vector<SheetEdit>& edits, std::string& reason) {
    std::string err;
    g_fakeSheets.clear();
    if (!loom::ReadFolderFiles(LoomZeroAssets(), ".json", "스프라이트 시트", g_fakeSheets, err)) {
        reason = err;
        return false;
    }
    for (const SheetEdit& e : edits) {
        const auto file = std::find_if(g_fakeSheets.begin(), g_fakeSheets.end(), [&e](const loom::FolderFile& f) { return f.name == e.file; });
        const size_t at = file == g_fakeSheets.end() ? std::string::npos : file->text.find(e.from);
        if (at == std::string::npos || file->text.find(e.from, at + 1) != std::string::npos) {
            reason = e.file + " 에서 바꿀 글자가 한 번만 나오지 않는다(고정 데이터가 바뀌었다): " + e.from;
            return false;
        }
        file->text.replace(at, e.from.size(), e.to);
    }
    if (!world.LoadSprites({}, err, ReadFakeSheets)) {
        reason = "고친 시트를 읽지 못했다: " + err;
        return false;
    }
    return true;
}

// 시트 사각형 r 이 피벗을 body 아래 가운데에 두고 flip 이면 좌우로 뒤집혀 놓인 월드 사각형
loomzero::HitBox SliceInWorld(const framework::SpriteAnimSet& set, const HurtSlice& r, const loomzero::Body& body, bool flip) {
    const int left = flip ? set.pivotX - (r.x + r.w) : r.x - set.pivotX;
    return {body.x + static_cast<float>(left) + static_cast<float>(r.w) * 0.5f,
            Bottom(body) + static_cast<float>(r.y - set.pivotY) + static_cast<float>(r.h) * 0.5f, static_cast<float>(r.w),
            static_cast<float>(r.h)};
}

bool SameBox(const loomzero::HitBox& a, const loomzero::HitBox& b) {
    return std::fabs(a.x - b.x) <= kEps && std::fabs(a.y - b.y) <= kEps && std::fabs(a.w - b.w) <= kEps && std::fabs(a.h - b.h) <= kEps;
}

bool RunSpritesLoadTest(std::string& reason) {
    // 샘플 시트가 플레이어, SpawnGlyphs 순서로 모두 읽힌다. 읽기 전에 띄운 잡몹은 다시 묶이고, 읽은 뒤 띄운 잡몹은 띄울 때 묶인다
    loomzero::World world;
    if (!MakeWorld(world, kPatrolRoom, reason)) {
        return false;
    }
    std::vector<std::string_view> expected{loomzero::kPlayerSheet};
    for (const loomzero::SpawnGlyph& glyph : loomzero::SpawnGlyphs()) {
        if (glyph.sheet) {
            expected.push_back(glyph.script);
        }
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
    if (!loom::ReadFolderFiles(LoomZeroAssets(), ".json", "스프라이트 시트", real, err)) {
        reason = err;
        return false;
    }
    loomzero::World world;
    g_fakeSheets = real;
    if (!world.LoadSprites({}, err, ReadFakeSheets)) {
        reason = "원본 그대로인데 실패했다: " + err;
        return false;
    }
    const framework::SpriteAnimSet* before = SheetNamed(world, loomzero::kPlayerSheet);
    struct Case {
        std::string file;
        std::string from;  // 비면 파일을 뺀다
        std::string to;
        std::string expect;  // 오류의 앞부분
        bool all = false;    // from 을 모두 바꾼다
    };
    const std::vector<Case> cases = {
        {"Player.json", "\"name\": \"hurt\"", "\"name\": \"ouch\"", "Player.json: 태그 hurt 가 없다"},
        {"Player.json", "\"name\": \"slash2\"", "\"name\": \"slashX\"", "Player.json: 태그 slash2 가 없다"},
        {"Player.json", "\"name\": \"attack\"", "\"name\": \"strike\"", "Player.json: 상자 attack 가 없다"},
        {"Player.json", "\"data\": \"attack\"", "\"data\": \"swing\"", "Player.json: 이벤트 attack 가 없다", true},
        {"Player.json", "\"data\": \"attack\"", "\"data\": \"attack hurtbox\"", "Player.json: 상자 hurtbox 가 없다"},
        {"Walker.json", "\"slices\": [", "\"slices\": [" + HurtSliceJson({0, 0, 4, 4}), "Walker.json: 이벤트 hurtbox 가 없다"},
        {"Walker.json", "\"name\": \"idle\"", "\"name\": \"rest\"", "Walker.json: 태그 idle 가 없다"},
        {"Walker.json", "", "", "Walker.json: 캐릭터 시트가 없다"},
        {"Walker.json", "{", "[", "Walker.json: "},
        {"Turret.json", "", "", "Turret.json: 캐릭터 시트가 없다"},
    };
    for (const Case& c : cases) {
        g_fakeSheets.clear();
        for (const loom::FolderFile& file : real) {
            if (file.name != c.file) {
                g_fakeSheets.push_back(file);
            } else if (!c.from.empty()) {
                loom::FolderFile changed = file;
                size_t at = changed.text.find(c.from);
                if (at == std::string::npos) {
                    reason = c.file + " 에서 바꿀 글자를 찾지 못했다(고정 데이터가 바뀌었다)";
                    return false;
                }
                do {
                    changed.text.replace(at, c.from.size(), c.to);
                    at = c.all ? changed.text.find(c.from, at + c.to.size()) : std::string::npos;
                } while (at != std::string::npos);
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
        if (SheetNamed(world, loomzero::kPlayerSheet) != before) {
            reason = "실패했는데 시트가 바뀌었다: " + c.expect;
            return false;
        }
    }
    return true;
}

bool RunPlayerAnimTagsTest(std::string& reason) {
    // 서 있으면 idle, 달리면 run 이고, run 의 첫 프레임은 시트의 길이를 틱으로 올린 만큼 보인 뒤 넘어간다.
    // 뛰어오르는 동안 jump, 꼭대기를 지나 내려오면 fall 이다
    loomzero::World world;
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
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
        loomzero::Mob mob;
        mob.guarded = c.guarded;
        mob.body.grounded = c.grounded;
        mob.walkSpeed = c.walkSpeed;
        const std::string_view tag = loomzero::MobAnimTag(mob, *c.set);
        if (tag != c.expect) {
            reason = "경우 " + std::to_string(i) + ": " + std::string(tag) + " (기대 " + std::string(c.expect) + ")";
            return false;
        }
    }
    return true;
}

bool RunSpritesReloadTest(std::string& reason) {
    // 시트를 다시 읽으면 플레이어·잡몹 재생기가 새 시트로 옮겨 가고 같은 태그를 튼다
    loomzero::World world;
    if (!MakeWorld(world, kPatrolRoom, reason)) {
        return false;
    }
    const framework::SpriteAnimator& anim = world.PlayerState().anim.animator;
    for (int t = 0; t < kTickLimit && anim.Current() != "run"; ++t) {
        world.Step(Hold(1));
    }
    const framework::SpriteAnimSet* oldPlayer = anim.Set();
    std::string err;
    if (anim.Current() != "run" || !world.LoadSprites(LoomZeroAssets(), err)) {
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
            SetCharge(0);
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
            SetCharge(2);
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
        SetCharge(2);
    }

    initial state Idle
    {
    }
}
)";

// source 의 플레이어에 방 스폰 글자가 띄우는 잡몹 스크립트(빈 것)를 붙여 잡몹 없는 방에 띄운다
bool MakeScriptedWorld(loomzero::World& world, std::string_view source, bool sprites, std::string& reason) {
    std::string module(source);
    for (const loomzero::SpawnGlyph& glyph : loomzero::SpawnGlyphs()) {
        module += "script " + std::string(glyph.script) + " { initial state Idle { } }\n";
    }
    std::string err;
    if (!world.LoadSource(module, err) || !world.LoadRoomText("test", kFlatRoom, err) ||
        (sprites && !world.LoadSprites(LoomZeroAssets(), err))) {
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
    loomzero::World world;
    if (!MakeScriptedWorld(world, kAnimVerbScript, true, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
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
        if (anim.Current() != "hurt" || anim.IsFinished() || player.anim.scripted != loomzero::AnimOverride::Once) {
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
    if (anim.Current() != "idle" || player.anim.scripted != loomzero::AnimOverride::None) {
        reason = "끝난 hurt 가 풀리지 않았다: " + std::string(anim.Current());
        return false;
    }
    world.Step(Hold(0));

    world.Step(PressDash());
    if (anim.Current() != "run" || player.anim.scripted != loomzero::AnimOverride::Loop) {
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
    if (anim.Current() != "idle" || player.anim.scripted != loomzero::AnimOverride::None) {
        reason = "StopAnim 뒤에 서기로 돌아가지 않았다: " + std::string(anim.Current());
        return false;
    }

    // WaitAnim: go Waiting 이 enter 를 언제 돌리든, hurt 를 튼 틱부터 센다
    world.Step(PressShot());
    for (int t = 0; t < kStayTicks && anim.Current() != "hurt"; ++t) {
        world.Step(Hold(0));
    }
    if (anim.Current() != "hurt" || player.charge != 0) {
        reason = "WaitAnim 이 hurt 를 틀지 않았거나 기다리지 않았다";
        return false;
    }
    int waited = 0;
    for (; waited < kTickLimit && player.charge != 2; ++waited) {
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
    if (anim.Current() != "idle" || player.anim.scripted != loomzero::AnimOverride::None || player.charge != 0) {
        reason = "끊긴 WaitAnim 의 hurt 가 풀리지 않았다: " + std::string(anim.Current());
        return false;
    }
    for (int t = 0; t < hurtTicks + kStayTicks; ++t) {
        world.Step(Hold(0));
        if (player.charge != 0) {
            reason = "끊긴 WaitAnim 뒤 줄이 돌았다";
            return false;
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunAnimVerbErrorsTest(std::string& reason) {
    // 시트에 없는 태그는 동사마다 런타임 오류이고 재생기를 바꾸지 않는다. 시트를 읽지 않았으면 아무것도 하지 않고 WaitAnim 은 바로 끝난다
    loomzero::World world;
    if (!MakeScriptedWorld(world, kAnimUnknownTagScript, true, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const loomzero::Input presses[] = {PressJump(), PressDash(), PressShot()};
    for (size_t i = 0; i < std::size(presses); ++i) {
        const size_t before = world.RuntimeErrors().size();
        world.Step(presses[i]);
        world.Step(Hold(0));
        if (world.RuntimeErrors().size() != before + 1 ||
            world.RuntimeErrors().back().message.find("missing_tag") == std::string::npos) {
            reason = "모르는 태그를 넘긴 " + std::to_string(i) + " 번째 동사가 태그 이름을 담은 런타임 오류를 하나 내지 않았다";
            return false;
        }
        if (player.anim.animator.Current() != "idle" || player.anim.scripted != loomzero::AnimOverride::None ||
            player.charge != 0) {
            reason = "모르는 태그를 넘긴 " + std::to_string(i) + " 번째 동사가 재생기나 대기 뒤 줄을 건드렸다";
            return false;
        }
    }

    loomzero::World bare;
    if (!MakeScriptedWorld(bare, kAnimUnknownTagScript, false, reason)) {
        return false;
    }
    bare.Step(PressJump());
    bare.Step(PressDash());
    bare.Step(PressShot());
    if (bare.PlayerState().charge != 2) {
        reason = "시트가 없는데 WaitAnim 이 바로 끝나지 않았다";
        return false;
    }
    return NoRuntimeErrors(bare.RuntimeErrors(), reason);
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
    loomzero::World world;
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

// --- 근접 베기 ------------------------------------------------------------------------------------------------

// 베기 시험 방. 플레이어 바로 오른쪽 칸에 잡몹 하나가 붙어 서 있다(상자가 닿는 거리)
constexpr std::string_view kSlashRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.Pw...............#\n"
    "####################\n";

// 방 스폰 글자가 띄우는 Turret 의 빈 스크립트. 실제 스크립트를 쓰지 않는 모듈이 SpawnGlyphs 의 모든 스크립트를 갖추게 붙인다
constexpr std::string_view kDummyTurretScript = "\nscript Turret { initial state Idle { } }\n";
// 같은 까닭의 Boss 빈 스크립트
constexpr std::string_view kDummyBossScript = "\nscript Boss { initial state Idle { } }\n";
// 같은 까닭의 Dummy 빈 스크립트
constexpr std::string_view kDummyPracticeScript = "\nscript Dummy { initial state Idle { } }\n";

// 가만히 서 있는 잡몹. 체력은 시험 중 쓰러지지 않을 만큼 크게 잡은 자리 잡기 값이다
constexpr std::string_view kDummyWalkerScript = R"(
script Walker
{
    initial state Idle
    {
        enter
        {
            SetHp(100000);
        }
    }
}
)";

loomzero::Input PressAttack(int moveX = 0) {
    loomzero::Input in = Hold(moveX);
    in.attackPressed = true;
    return in;
}

// 실제 Player 스크립트에 가만히 서 있는 Walker 를 붙인 모듈로 방과 시트를 띄운다. 베기 피해는 스크립트 값이라 시험이 옮겨 적지 않고
// 플레이어의 swing.damage 로 읽는다
bool MakeSlashWorld(loomzero::World& world, std::string_view room, std::string& reason,
                    std::string_view walker = kDummyWalkerScript) {
    std::ifstream file(fs::path(LOOM_LOOMZERO_DIR) / "Scripts" / "Player.loom", std::ios::binary);
    if (!file) {
        reason = "Player.loom 을 열지 못했다";
        return false;
    }
    std::string module((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    module += walker;
    module += kDummyTurretScript;
    module += kDummyBossScript;
    module += kDummyPracticeScript;
    std::string err;
    if (!world.LoadSource(module, err) || !world.LoadRoomText("test", room, err) || !world.LoadSprites(LoomZeroAssets(), err)) {
        reason = err;
        return false;
    }
    return true;
}

// 첫 잡몹 체력. 잡몹이 없으면 -1
int FirstMobHp(const loomzero::World& world) {
    return LiveMobs(world) == 0 ? -1 : (*world.Mobs().begin()).hp;
}

// 잡몹 체력이 한 번 줄어든 기록. tag 는 그 틱을 돌리기 전에 재생 중이던 태그(상자는 지난 틱 끝 프레임으로 잰다)다
struct SlashHit {
    std::string tag;
    int hpBefore = 0;
    int drop = 0;
    int damage = 0;  // 그 틱에 플레이어의 베기가 가진 피해
};

// 한 틱 돌리고 잡몹 체력이 줄었으면 hits 에 더한다. 쓰러졌으면(체력 -1) 줄어든 만큼은 줄기 전 체력이다.
// 지금 베기 태그가 바뀔 때마다(slash 로 시작하는 태그만) tags 에 더한다
void StepLogging(loomzero::World& world, const loomzero::Input& input, std::vector<SlashHit>& hits, std::vector<std::string>& tags) {
    const loomzero::Player& player = world.PlayerState();
    const framework::SpriteAnimator& anim = player.anim.animator;
    const int hpBefore = FirstMobHp(world);
    const std::string tagBefore(anim.Current());
    world.Step(input);
    const int hpAfter = FirstMobHp(world);
    if (hpBefore > 0 && hpAfter != hpBefore) {
        hits.push_back({tagBefore, hpBefore, hpBefore - std::max(hpAfter, 0), player.swing.damage});
    }
    const std::string now(anim.Current());
    if (now.rfind("slash", 0) == 0 && (tags.empty() || tags.back() != now)) {
        tags.push_back(now);
    }
}

// 땅에서 한 번 베고(1타) 끝까지 돌린 뒤 한동안 더 둔다. 1타 태그만 돌고, 잡몹 체력은 1타 동안 정확히 한 번, 그 베기의 피해만큼 줄어야 한다
bool CheckSingleSlash(loomzero::World& world, std::string& reason) {
    const loomzero::Player& player = world.PlayerState();
    std::vector<SlashHit> hits;
    std::vector<std::string> tags;
    StepLogging(world, PressAttack(), hits, tags);
    if (!world.IsSwinging() || player.swing.move != loomzero::SwingMove::Stand || player.swing.tag != "slash1" || player.swing.damage <= 0) {
        reason = "공격을 누른 틱에 땅 베기 slash1 이 시작되지 않았다";
        return false;
    }
    for (int t = 0; t < kTickLimit && world.IsSwinging(); ++t) {
        StepLogging(world, Hold(0), hits, tags);
    }
    for (int t = 0; t < kStayTicks; ++t) {
        StepLogging(world, Hold(0), hits, tags);
    }
    if (world.IsSwinging() || tags != std::vector<std::string>{"slash1"}) {
        reason = "공격을 한 번 눌렀는데 slash1 하나만 돌고 끝나지 않았다";
        return false;
    }
    if (hits.size() != 1 || hits[0].tag != "slash1" || hits[0].drop != hits[0].damage || hits[0].drop != std::min(hits[0].damage, hits[0].hpBefore)) {
        reason = "잡몹 체력이 1타 동안 정확히 한 번, 그 베기의 피해만큼 줄지 않았다: " + std::to_string(hits.size()) + " 번";
        return false;
    }
    return true;
}

// 평지에서 잡몹을 앞에 두고 베면 slash1 이 돌고, 1타 중에 다시 누르면 1타가 끝난 뒤 slash2 가 돈다. 한 베기에 잡몹마다 한 번 맞는다
bool RunSlashComboTest(std::string& reason) {
    loomzero::World world;
    if (!MakeSlashWorld(world, kSlashRoom, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1 || world.PlayerState().body.facing != 1) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 잡몹이 하나 나오지 않았거나 잡몹 쪽을 보지 않는다";
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const framework::SpriteAnimSet& set = *player.anim.animator.Set();
    const int slash1Ticks = ScriptedPlayTicks(set, "slash1");
    if (slash1Ticks < 3 || ScriptedPlayTicks(set, "slash2") < 1) {
        reason = "검사 배치가 틀렸다: 시트에 slash1·slash2 가 없거나 1타가 너무 짧다";
        return false;
    }

    // 한 번 누르면 1타만 돈다
    if (!CheckSingleSlash(world, reason)) {
        return false;
    }

    // 1타 중에 다시 누르면 1타가 끝난 뒤 2타가 돈다. 1타·2타 동안 각각 정확히 한 번씩 맞는다
    std::vector<SlashHit> hits;
    std::vector<std::string> tags;
    StepLogging(world, PressAttack(), hits, tags);
    StepLogging(world, Hold(0), hits, tags);
    if (!world.IsSwinging() || player.swing.tag != "slash1") {
        reason = "검사 배치가 틀렸다: 두 번째 공격을 누를 때 1타가 돌고 있지 않다";
        return false;
    }
    StepLogging(world, PressAttack(), hits, tags);
    int slash2Start = -1;
    int ticks = 3;
    for (int t = 0; t < kTickLimit && (world.IsSwinging() || slash2Start < 0); ++t) {
        StepLogging(world, Hold(0), hits, tags);
        ticks++;
        if (slash2Start < 0 && player.swing.tag == "slash2") {
            slash2Start = ticks;
        }
        if (slash2Start < 0 && ticks > 2 * slash1Ticks + kStayTicks) {
            break;
        }
    }
    for (int t = 0; t < kStayTicks; ++t) {
        StepLogging(world, Hold(0), hits, tags);
    }
    if (tags != std::vector<std::string>{"slash1", "slash2"} || world.IsSwinging()) {
        reason = "1타 중에 누른 공격이 1타 뒤 slash2 로 이어지지 않았거나 베기가 끝나지 않았다";
        return false;
    }
    if (slash2Start < slash1Ticks) {
        reason = "2타가 1타 길이가 지나기 전에 시작했다";
        return false;
    }
    if (hits.size() != 2 || hits[0].tag != "slash1" || hits[1].tag != "slash2") {
        reason = "잡몹 체력이 1타에 한 번, 2타에 한 번 줄지 않았다: " + std::to_string(hits.size()) + " 번";
        return false;
    }
    for (const SlashHit& hit : hits) {
        if (hit.drop != std::min(hit.damage, hit.hpBefore) || hit.drop <= 0) {
            reason = hit.tag + " 에서 줄어든 체력이 그 베기의 피해와 다르다";
            return false;
        }
    }

    // 1타가 남기고 간 체력(1)을 2타가 깎아 쓰러뜨리는 경우. 잡몹이 쓰러지면 칸을 걷어 내고 폭발을 남긴다
    const int damage1 = hits[0].damage;
    const int damage2 = hits[1].damage;
    world.DamageMob(0, FirstMobHp(world) - (damage1 + 1));
    if (damage1 + 1 > damage1 + damage2 || FirstMobHp(world) != damage1 + 1) {
        reason = "검사 배치가 틀렸다: 쓰러뜨릴 만큼 체력을 맞추지 못했다";
        return false;
    }
    hits.clear();
    tags.clear();
    StepLogging(world, PressAttack(), hits, tags);
    StepLogging(world, Hold(0), hits, tags);
    StepLogging(world, PressAttack(), hits, tags);
    for (int t = 0; t < kTickLimit && (world.IsSwinging() || tags.size() < 2); ++t) {
        StepLogging(world, Hold(0), hits, tags);
    }
    if (hits.size() != 2 || hits[0].drop != damage1 || FirstMobHp(world) != -1 || world.Mobs().Size() != 0 ||
        world.Explosions().empty()) {
        reason = "2타가 남은 체력을 깎아 잡몹을 쓰러뜨리지 않았거나 쓰러진 칸이 남았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 땅 베기 중에는 좌우 입력이 몸통도 바라보는 쪽도 바꾸지 못하고, 끝나면 다시 달린다
bool RunSlashLocksMovementTest(std::string& reason) {
    loomzero::World world;
    if (!MakeSlashWorld(world, kFlatRoom, reason)) {
        return false;
    }
    const loomzero::Body& body = world.PlayerState().body;
    PlacePlayer(world, 8.0f * kTileSize, kFloorTop - kTuning.playerHeight);
    for (int t = 0; t < 3; ++t) {
        world.Step(Hold(0));
    }
    if (!body.grounded || body.facing != 1) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 오른쪽을 보지 않는다";
        return false;
    }
    const float x0 = body.x;
    world.Step(PressAttack());
    if (!world.IsSwinging() || world.PlayerState().swing.move != loomzero::SwingMove::Stand) {
        reason = "공격을 누른 틱에 땅 베기가 시작되지 않았다";
        return false;
    }
    // 바라보는 쪽 반대부터 번갈아 누른다
    int swungTicks = 0;
    for (int t = 0; t < kTickLimit && world.IsSwinging(); ++t) {
        world.Step(Hold(t % 2 == 0 ? -1 : 1));
        swungTicks++;
        if (std::fabs(body.x - x0) > kEps || body.vx != 0.0f || body.facing != 1) {
            reason = "땅 베기 중에 좌우 입력으로 몸통이 움직였거나 바라보는 쪽이 바뀌었다";
            return false;
        }
    }
    if (swungTicks < 2 || world.IsSwinging()) {
        reason = "땅 베기가 끝나지 않았거나 한 틱 만에 끝났다";
        return false;
    }
    world.Step(Hold(-1));
    if (std::fabs(body.x - (x0 - PerTick(kTuning.runSpeed))) > kEps || body.facing != -1) {
        reason = "베기가 끝난 뒤 입력대로 다시 달리지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 공중 베기는 좌우로 움직이지만 바라보는 쪽은 그대로이고, 착지하면 그 자리에서 끊긴다
bool RunAirSlashTest(std::string& reason) {
    loomzero::World world;
    if (!MakeSlashWorld(world, kFlatRoom, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const loomzero::Body& body = player.body;
    const framework::SpriteAnimator& anim = player.anim.animator;
    // 오른쪽을 본 채 떨어지다가 착지 몇 틱 앞에서 왼쪽을 누르고 벤다. 베기 태그가 착지까지 남도록 땅 가까이서 시작한다
    PlacePlayer(world, 10.0f * kTileSize, 2.0f * kTileSize);
    for (int t = 0; t < kTickLimit; ++t) {
        world.Step(Hold(0));
        if (kFloorTop - Bottom(body) < PerTick(body.vy) * 4.0f) {
            break;
        }
    }
    if (body.grounded || body.facing != 1) {
        reason = "검사 배치가 틀렸다: 착지했거나 오른쪽을 보지 않는다";
        return false;
    }
    world.Step(PressAttack(-1));
    if (!world.IsSwinging() || player.swing.move != loomzero::SwingMove::Free || anim.Current() != "airslash" || player.swing.damage <= 0) {
        reason = "공중에서 공격을 눌렀는데 airslash 가 시작되지 않았다";
        return false;
    }
    int airTicks = 0;
    for (int t = 0; t < kTickLimit && !body.grounded; ++t) {
        const float xBefore = body.x;
        const bool swingingBefore = world.IsSwinging();
        world.Step(Hold(-1));
        if (!swingingBefore) {
            reason = "착지하기 전에 공중 베기가 끊겼다";
            return false;
        }
        airTicks++;
        if (std::fabs(body.x - (xBefore - PerTick(kTuning.runSpeed))) > kEps || body.facing != 1 || anim.Current() != "airslash") {
            reason = "공중 베기 중에 좌우 입력으로 몸통이 움직이지 않았거나 바라보는 쪽이 바뀌었다";
            return false;
        }
    }
    if (airTicks < 1 || !body.grounded || !world.IsSwinging()) {
        reason = "검사 배치가 틀렸다: 착지 틱까지 공중 베기가 남아 있지 않다";
        return false;
    }
    // 착지한 다음 틱에 스크립트가 땅으로 돌아가며 베기를 끊는다
    world.Step(Hold(-1));
    if (world.IsSwinging() || !player.swing.tag.empty() || anim.Current() == "airslash" ||
        player.anim.scripted != loomzero::AnimOverride::None) {
        reason = "착지했는데 공중 베기가 끊기지 않았다";
        return false;
    }
    loomzero::HitBox box;
    if (world.PlayerAttackBox(box)) {
        reason = "베기가 끊긴 뒤에도 공격 상자가 켜져 있다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 베는 중에 맞으면 베기가 바로 비고, 남은 베기 프레임이 잡몹을 맞히지 않는다
bool RunHurtCancelsSlashTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kShotRoom, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 잡몹이 하나 나오지 않았다";
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const framework::SpriteAnimator& anim = player.anim.animator;
    const loomzero::Mob& mob = *world.Mobs().begin();
    const int slashTicks = ScriptedPlayTicks(*anim.Set(), "slash1");
    world.Step(PressAttack());
    if (!world.IsSwinging() || player.swing.tag.empty()) {
        reason = "검사 배치가 틀렸다: 베기가 시작되지 않았다";
        return false;
    }
    const int hpBefore = player.hp;
    const int mobHp = mob.hp;
    OverlapPlayerWithMob(world);
    world.Step(Hold(0));
    if (player.hp >= hpBefore || player.hurtTicks <= 0) {
        reason = "검사 배치가 틀렸다: 베는 중에 잡몹에 맞지 않았다";
        return false;
    }
    if (world.IsSwinging() || !player.swing.tag.empty() || !player.swing.hitMobs.empty()) {
        reason = "맞은 틱에 swing 이 비지 않았거나 IsSwinging 이 참이다";
        return false;
    }
    // 맞고 밀려나는 동안 베기 태그가 돌지 않고, 남은 베기 프레임이 잡몹을 깎지 않는다
    for (int t = 0; t < 2 * slashTicks; ++t) {
        world.Step(Hold(0));
        if (world.IsSwinging() || anim.Current() == "slash1" || mob.hp != mobHp) {
            reason = "맞은 뒤에도 베기가 이어졌거나 남은 베기 프레임이 잡몹을 맞혔다";
            return false;
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 공격 상자는 베는 중이고 지금 프레임에 attack 이벤트가 있을 때만 켜지고, 그 자리는 시트 슬라이스를 피벗이 몸통 아래 가운데에 오게 옮긴 곳이다.
// 왼쪽을 보면 몸통 가운데를 지나는 축에 좌우 대칭이다
bool RunAttackBoxEventsTest(std::string& reason) {
    loomzero::World world;
    if (!MakeSlashWorld(world, kFlatRoom, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const loomzero::Body& body = player.body;
    const framework::SpriteAnimator& anim = player.anim.animator;
    const framework::SpriteAnimSet& set = *anim.Set();
    const int attackEvent = set.FindEvent(loomzero::kAttackBox);
    const int boxIndex = set.FindBox(loomzero::kAttackBox);
    if (attackEvent < 0 || boxIndex < 0) {
        reason = "플레이어 시트에 attack 이벤트나 상자가 없다";
        return false;
    }
    PlacePlayer(world, 8.0f * kTileSize, kFloorTop - kTuning.playerHeight);
    for (int t = 0; t < 3; ++t) {
        world.Step(Hold(0));
    }
    loomzero::HitBox box;
    if (world.PlayerAttackBox(box)) {
        reason = "베지 않는데 공격 상자가 켜져 있다";
        return false;
    }

    // 한 틱 돌리고 상자가 (베는 중 && 지금 프레임에 attack 이벤트)와 같은지, 켜졌으면 슬라이스 자리인지 본다. 켜진 상자는 on 에 넣는다
    auto stepChecked = [&](const loomzero::Input& input, std::vector<std::pair<std::string, loomzero::HitBox>>& on, bool& sawOff) {
        world.Step(input);
        loomzero::HitBox b;
        const bool swinging = world.IsSwinging();
        const bool armed = world.PlayerAttackBox(b);
        if (armed != (swinging && anim.HasEvent(attackEvent))) {
            reason = "공격 상자 켜짐이 베는 중과 지금 프레임의 attack 이벤트와 다르다";
            return false;
        }
        if (!armed) {
            sawOff = sawOff || swinging;
            return true;
        }
        const framework::AnimRect& slice = set.boxes[static_cast<size_t>(boxIndex)].frames[static_cast<size_t>(anim.Frame())];
        const float dx = static_cast<float>(slice.x - set.pivotX) + static_cast<float>(slice.w) * 0.5f;
        const float expectX = body.x + (body.facing < 0 ? -dx : dx);
        const float expectY = Bottom(body) + static_cast<float>(slice.y - set.pivotY) + static_cast<float>(slice.h) * 0.5f;
        if (std::fabs(b.x - expectX) > kEps || std::fabs(b.y - expectY) > kEps || std::fabs(b.w - static_cast<float>(slice.w)) > kEps ||
            std::fabs(b.h - static_cast<float>(slice.h)) > kEps) {
            reason = "공격 상자 자리가 피벗을 몸통 아래 가운데에 맞춘 슬라이스 자리와 다르다";
            return false;
        }
        on.emplace_back(std::string(anim.Current()), loomzero::HitBox{b.x - body.x, b.y, b.w, b.h});
        return true;
    };

    // 오른쪽을 보고 1타·2타. 두 태그 모두 켜졌다 꺼진다
    std::vector<std::pair<std::string, loomzero::HitBox>> right;
    bool sawOff = false;
    if (body.facing != 1 || !stepChecked(PressAttack(), right, sawOff) || !stepChecked(Hold(0), right, sawOff) ||
        !stepChecked(PressAttack(), right, sawOff)) {
        reason = reason.empty() ? "검사 배치가 틀렸다: 오른쪽을 보지 않는다" : reason;
        return false;
    }
    // 1타와 2타 사이에는 베기가 한 틱 비므로 2타 상자를 본 뒤 베기가 끝날 때까지 돌린다
    for (int t = 0; t < 2 * kStayTicks; ++t) {
        if (!stepChecked(Hold(0), right, sawOff)) {
            return false;
        }
        if (!right.empty() && right.back().first == "slash2" && !world.IsSwinging()) {
            break;
        }
    }
    bool slash1On = false;
    bool slash2On = false;
    for (const auto& [tag, b] : right) {
        slash1On = slash1On || tag == "slash1";
        slash2On = slash2On || tag == "slash2";
    }
    if (!slash1On || !slash2On || !sawOff) {
        reason = "slash1·slash2 모두에서 공격 상자가 켜졌다 꺼지지 않았다";
        return false;
    }

    // 왼쪽을 보고 1타. 같은 프레임의 상자가 몸통 가운데 기준으로 좌우 대칭이다
    for (int t = 0; t < kStayTicks && world.IsSwinging(); ++t) {
        world.Step(Hold(0));
    }
    world.Step(Hold(-1));
    world.Step(Hold(0));
    std::vector<std::pair<std::string, loomzero::HitBox>> left;
    if (body.facing != -1 || !stepChecked(PressAttack(), left, sawOff)) {
        reason = reason.empty() ? "검사 배치가 틀렸다: 왼쪽을 보지 않는다" : reason;
        return false;
    }
    for (int t = 0; t < kTickLimit && (world.IsSwinging() || left.empty()); ++t) {
        if (!stepChecked(Hold(0), left, sawOff)) {
            return false;
        }
    }
    const loomzero::HitBox& r = right.front().second;
    // 저장한 x 는 몸통 가운데로부터의 가로 간격이다. 같은 프레임(1타 첫 상자)끼리 비교한다
    if (left.empty() || left.front().first != "slash1") {
        reason = "왼쪽을 보고 벤 1타에서 공격 상자가 켜지지 않았다";
        return false;
    }
    const loomzero::HitBox& l = left.front().second;
    if (std::fabs(r.x) < kEps || std::fabs(l.x + r.x) > kEps || std::fabs(l.y - r.y) > kEps || l.w != r.w || l.h != r.h) {
        reason = "왼쪽을 볼 때 공격 상자가 몸통 가운데 기준 좌우 대칭이 아니다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunSlashInteractionsTest(std::string& reason) {
    // 1. 대시 중 공격을 누르면 대시를 끊지 않고 대시 베기로 들어간다(자세한 것은 RunDashSlashTest)
    {
        loomzero::World world;
        if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            reason = reason.empty() ? "대시 베기 준비 실패" : reason;
            return false;
        }
        world.Step(PressDash());
        if (world.PlayerState().dashTicks <= 0) {
            reason = "대시가 시작되지 않았다";
            return false;
        }
        world.Step(PressAttack());
        if (world.PlayerState().dashTicks <= 0 || !world.IsSwinging() || world.PlayerState().swing.tag != "dashslash") {
            reason = "대시 중 베기가 대시를 끊었거나 대시 베기가 시작되지 않았다";
            return false;
        }
    }

    // 2. 다수 몹 동시 타격 시 중복 타격 없이 안전하다
    {
        loomzero::World world;
        constexpr std::string_view kTwoMobRoom =
            "####################\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..P.w.w...........#\n"
            "####################\n";
        if (!MakeWorld(world, kTwoMobRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            reason = reason.empty() ? "다수 몹 베기 준비 실패" : reason;
            return false;
        }
        for (int t = 0; t < 16; ++t) {
            world.Step(Hold(1));
            int mobCount = 0;
            float firstX = 0.0f;
            for (const loomzero::Mob& m : world.Mobs()) {
                if (mobCount == 0) {
                    firstX = m.body.x;
                }
                ++mobCount;
            }
            if (mobCount == 2 && world.PlayerState().body.x > firstX - 18.0f) {
                break;
            }
        }
        world.Step(PressAttack());
        for (int t = 0; t < 20; ++t) {
            world.Step(Hold(0));
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }

    // 3. 베기 중 문 진입 차단 및 베기 중 샷 무시
    {
        loomzero::World world;
        std::string err;
        if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) || !world.LoadRooms(DoorRooms(), err) ||
            !world.LoadSprites(fs::path(LOOM_LOOMZERO_DIR) / "Assets", err)) {
            reason = err;
            return false;
        }
        PlacePlayer(world, 19.0f * kTileSize - kTuning.playerWidth, kFloorTop - kTuning.playerHeight);
        if (!StepUntilGrounded(world, Hold(0))) {
            reason = "문 앞 착지 실패";
            return false;
        }
        world.Step(PressAttack());
        loomzero::Input in = Hold(1);
        in.shotPressed = true;
        in.shotHeld = true;
        world.Step(in);
        if (world.CurrentTransition().phase != loomzero::TransitionPhase::None || !world.Shots().empty()) {
            reason = "베기 중 문에 들어가거나 일반 샷이 나갔다";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }

    return true;
}

// --- 세이버 확장: 3타, 대시 베기, 벽 베기, 차지 베기 ---------------------------------------------------------------

loomzero::Input HoldAttack(int moveX = 0) {
    loomzero::Input in = Hold(moveX);
    in.attackHeld = true;
    return in;
}

loomzero::Input PressHoldAttack(int moveX = 0) {
    loomzero::Input in = PressAttack(moveX);
    in.attackHeld = true;
    return in;
}

// 지금 피해 기록에서 베기(DamageSource::Saber) 기록만 센다
int SaberHits(const loomzero::World& world, int* lastDamage = nullptr) {
    int n = 0;
    for (const loomzero::DamageRecord& r : world.DamageLog()) {
        if (r.source == loomzero::DamageSource::Saber) {
            ++n;
            if (lastDamage != nullptr) {
                *lastDamage = r.damage;
            }
        }
    }
    return n;
}

// 2타 중에 다시 누르면 2타가 끝난 뒤 3타(slash3)가 돈다. 잡몹은 타마다 한 번씩 그 타의 피해만큼 맞는다
bool RunSlashThirdHitTest(std::string& reason) {
    loomzero::World world;
    if (!MakeSlashWorld(world, kSlashRoom, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 잡몹이 하나 나오지 않았다";
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    std::vector<SlashHit> hits;
    std::vector<std::string> tags;
    StepLogging(world, PressAttack(), hits, tags);
    StepLogging(world, PressAttack(), hits, tags);
    bool queued3 = false;
    for (int t = 0; t < kTickLimit; ++t) {
        loomzero::Input in = Hold(0);
        if (!queued3 && player.swing.tag == "slash2") {
            in.attackPressed = true;
            queued3 = true;
        }
        StepLogging(world, in, hits, tags);
        if (!world.IsSwinging() && tags.size() >= 3) {
            break;
        }
    }
    for (int t = 0; t < kStayTicks; ++t) {
        StepLogging(world, Hold(0), hits, tags);
    }
    if (tags != std::vector<std::string>{"slash1", "slash2", "slash3"} || world.IsSwinging()) {
        reason = "2타 중에 누른 공격이 2타 뒤 slash3 로 이어지지 않았거나 베기가 끝나지 않았다";
        return false;
    }
    if (hits.size() != 3 || hits[0].tag != "slash1" || hits[1].tag != "slash2" || hits[2].tag != "slash3") {
        reason = "잡몹 체력이 타마다 한 번씩 줄지 않았다: " + std::to_string(hits.size()) + " 번";
        return false;
    }
    for (const SlashHit& hit : hits) {
        if (hit.drop <= 0 || hit.drop != std::min(hit.damage, hit.hpBefore)) {
            reason = hit.tag + " 에서 줄어든 체력이 그 베기의 피해와 다르다";
            return false;
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 땅에서 대시하다 베면 대시 베기(dashslash)가 대시를 끊지 않는다. 대시가 남은 틱에는 dashSpeed 로 달리고, 대시가 먼저 끝나면 그 자리에 서서
// 마저 벤다. 바라보는 쪽은 그대로이고, 끝났을 때 대시가 남았으면 대시로 돌아가 마저 달린다. 앞의 잡몹은 한 번, 그 베기의 피해만큼 맞는다
bool RunDashSlashTest(std::string& reason) {
    // 한 틱 돌리고, 베는 중이었으면 대시가 남았던 틱은 dashSpeed 만큼, 아니면 제자리였는지와 바라보는 쪽이 오른쪽 그대로인지 본다
    const auto stepChecked = [](loomzero::World& world, const loomzero::Input& in, bool& stood, std::string& why) {
        const loomzero::Player& p = world.PlayerState();
        const bool swinging = world.IsSwinging();
        const bool dashing = p.dashTicks > 0;
        const float x0 = p.body.x;
        world.Step(in);
        if (!swinging) {
            return true;
        }
        const float expected = dashing ? PerTick(kTuning.dashSpeed) : 0.0f;
        if (std::fabs(p.body.x - x0 - expected) > kEps || p.body.facing != 1) {
            why = dashing ? "대시가 남았는데 대시 베기가 대시 속도로 달리지 않았거나 바라보는 쪽이 바뀌었다"
                          : "대시가 끝난 뒤 대시 베기가 서서 베지 않았거나 바라보는 쪽이 바뀌었다";
            return false;
        }
        stood = stood || !dashing;
        return true;
    };

    // (가) 대시를 시작하자마자 벤다. 왼쪽을 눌러도 바라보는 쪽은 그대로다
    {
        loomzero::World world;
        if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        const int slashTicks = ScriptedPlayTicks(*player.anim.animator.Set(), "dashslash");
        world.Step(PressDash(1));
        world.Step(PressAttack(-1));
        if (!world.IsSwinging() || player.swing.tag != "dashslash" || player.swing.move != loomzero::SwingMove::Dash ||
            player.dashTicks <= 0 || player.swing.damage <= 0) {
            reason = "대시 중에 공격을 눌렀는데 대시를 이어 가는 대시 베기가 시작되지 않았다";
            return false;
        }
        bool stood = false;
        for (int t = 0; t < kTickLimit && world.IsSwinging(); ++t) {
            if (!stepChecked(world, Hold(-1), stood, reason)) {
                return false;
            }
        }
        if (world.IsSwinging()) {
            reason = "대시 베기가 끝나지 않았다";
            return false;
        }
        // 대시가 베기보다 길면 남은 대시를 마저 달린다(스크립트가 대시로 돌아간다)
        if (player.dashTicks > 0) {
            const float x0 = player.body.x;
            world.Step(Hold(0));
            if (std::fabs(player.body.x - x0 - PerTick(kTuning.dashSpeed)) > kEps) {
                reason = "대시 베기가 끝난 뒤 남은 대시를 마저 달리지 않았다";
                return false;
            }
        } else if (slashTicks < kTuning.dashTicks - 2) {
            reason = "대시 베기가 대시보다 짧은데 대시가 남지 않았다";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }

    // (나) 대시가 거의 끝났을 때 벤다. 대시가 끝난 뒤에는 그 자리에 서서 마저 벤다
    {
        loomzero::World world;
        if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        if (ScriptedPlayTicks(*player.anim.animator.Set(), "dashslash") < 4) {
            reason = "검사 배치가 틀렸다: 대시 베기가 너무 짧다";
            return false;
        }
        world.Step(PressDash(1));
        for (int t = 0; t < kTickLimit && player.dashTicks > 2; ++t) {
            world.Step(Hold(1));
        }
        world.Step(PressAttack(1));
        if (!world.IsSwinging() || player.swing.move != loomzero::SwingMove::Dash) {
            reason = "검사 배치가 틀렸다: 대시 끝 무렵에 대시 베기가 시작되지 않았다";
            return false;
        }
        bool stood = false;
        for (int t = 0; t < kTickLimit && world.IsSwinging(); ++t) {
            if (!stepChecked(world, Hold(1), stood, reason)) {
                return false;
            }
        }
        if (!stood || player.dashTicks != 0) {
            reason = "대시가 먼저 끝났는데 서서 베는 틱이 없었다";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }

    // (다) 앞에 선 잡몹 쪽으로 대시하다 가까워지면 벤다. 잡몹은 한 번, 그 베기의 피해만큼 맞는다
    {
        constexpr std::string_view kDashSlashRoom =
            "####################\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#.P...w............#\n"
            "####################\n";
        loomzero::World world;
        if (!MakeSlashWorld(world, kDashSlashRoom, reason) || !StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
            reason = reason.empty() ? "검사 배치가 틀렸다: 잡몹이 하나 나오지 않았다" : reason;
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        const loomzero::Mob& mob = *world.Mobs().begin();
        world.ClearDamageLog();
        world.Step(PressDash(1));
        for (int t = 0; t < kTickLimit && Left(mob.body) - Right(player.body) > 12.0f && player.dashTicks > 0; ++t) {
            world.Step(Hold(1));
        }
        world.Step(PressAttack(1));
        const int damage = player.swing.damage;
        if (player.swing.tag != "dashslash" || damage <= 0) {
            reason = "검사 배치가 틀렸다: 잡몹 앞에서 대시 베기가 시작되지 않았다";
            return false;
        }
        for (int t = 0; t < kTickLimit && world.IsSwinging(); ++t) {
            world.Step(Hold(1));
        }
        int last = 0;
        if (SaberHits(world, &last) != 1 || last != damage) {
            reason = "대시 베기가 잡몹을 정확히 한 번, 그 베기의 피해로 맞히지 않았다: " + std::to_string(SaberHits(world)) + " 번";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    return true;
}

// 벽 미끄럼 중에 베면 벽 베기(wallslash)가 벽에 붙은 채 벽 반대쪽을 벤다. 베는 동안 좌우로 움직이지 않고 벽 미끄럼 속도로 미끄러지며,
// 켜진 상자는 벽 반대쪽에 있다. 끝났을 때 벽 쪽으로 누르고 있으면 벽 미끄럼으로 돌아간다
bool RunWallSlashTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kLedgeRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const loomzero::Body& body = player.body;
    PlacePlayer(world, 14.0f * kTileSize - kTuning.playerWidth, 4.0f * kTileSize);
    for (int t = 0; t < 10 && !player.wallSliding; ++t) {
        world.Step(Hold(1));
    }
    if (!player.wallSliding || body.grounded || body.facing != -1) {
        reason = "검사 배치가 틀렸다: 오른쪽 벽에서 벽 미끄럼에 들어가지 않았다";
        return false;
    }
    world.Step(PressAttack(1));
    if (!world.IsSwinging() || player.swing.tag != "wallslash" || player.swing.move != loomzero::SwingMove::Stand ||
        player.swing.damage <= 0) {
        reason = "벽 미끄럼 중에 공격을 눌렀는데 벽 베기가 시작되지 않았다";
        return false;
    }
    const float x0 = body.x;
    bool armed = false;
    for (int t = 0; t < kTickLimit && world.IsSwinging(); ++t) {
        world.Step(Hold(1));
        if (body.grounded) {
            reason = "검사 배치가 틀렸다: 벽 베기 중에 땅에 닿았다";
            return false;
        }
        if (std::fabs(body.x - x0) > kEps || body.facing != -1 || !player.wallSliding || body.vy > kTuning.wallSlideSpeed + kEps) {
            reason = "벽 베기 중에 벽에서 떨어졌거나 바라보는 쪽이 바뀌었거나 벽 미끄럼 속도보다 빨리 떨어졌다";
            return false;
        }
        loomzero::HitBox box;
        if (world.PlayerAttackBox(box)) {
            armed = true;
            if (box.x >= body.x) {
                reason = "벽 베기의 공격 상자가 벽 반대쪽(왼쪽)에 있지 않다";
                return false;
            }
        }
    }
    if (!armed || world.IsSwinging()) {
        reason = "벽 베기 중에 공격 상자가 켜지지 않았거나 베기가 끝나지 않았다";
        return false;
    }
    world.Step(Hold(1));
    if (!player.wallSliding || world.IsSwinging()) {
        reason = "벽 베기가 끝난 뒤 벽 쪽으로 누르고 있는데 벽 미끄럼으로 돌아가지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 베기 키를 눌러 1타가 나간 뒤 누르고 있으면 세이버 충전 단계가 1, 2 로 오른다. 다 모은 채 떼면 차지 베기(chargeslash)가 나가 앞의 잡몹을
// 한 번, 1타보다 큰 피해로 맞히고, 다 모으기 전에 떼면 나가지 않는다. 차지 세이버 어빌리티를 끄면 모으지 않는다
bool RunChargeSaberTest(std::string& reason) {
    // (가) 누르고 있으면 0 → 1 → 2 로 오르고, 다 모은 채 떼면 차지 베기
    {
        loomzero::World world;
        if (!MakeSlashWorld(world, kSlashRoom, reason) || !StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
            reason = reason.empty() ? "검사 배치가 틀렸다: 잡몹이 하나 나오지 않았다" : reason;
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        world.Step(PressHoldAttack());
        const int slash1Damage = player.swing.damage;
        if (player.swing.tag != "slash1" || slash1Damage <= 0) {
            reason = "누르는 순간 평소 베기(slash1)가 나가지 않았다";
            return false;
        }
        int level = player.saberCharge;
        int reached1 = -1;
        int reached2 = -1;
        for (int t = 1; t < kTickLimit && reached2 < 0; ++t) {
            world.Step(HoldAttack());
            if (player.saberCharge < level) {
                reason = "누르고 있는 동안 세이버 충전 단계가 내려갔다";
                return false;
            }
            level = player.saberCharge;
            reached1 = reached1 < 0 && level >= 1 ? t : reached1;
            reached2 = level >= 2 ? t : -1;
        }
        if (reached1 < 0 || reached2 <= reached1 || player.charge != 0) {
            reason = "세이버 충전 단계가 1 을 거쳐 2 로 오르지 않았거나 버스터 충전이 함께 올랐다";
            return false;
        }
        for (int t = 0; t < 5; ++t) {
            world.Step(HoldAttack());
        }
        if (player.saberCharge != 2 || world.IsSwinging()) {
            reason = "다 모은 뒤 누르고 있는데 충전 단계가 2 에 머물지 않았거나 베기가 나갔다";
            return false;
        }
        world.ClearDamageLog();
        world.Step(Hold(0));
        const int chargeDamage = player.swing.damage;
        if (!world.IsSwinging() || player.swing.tag != "chargeslash" || player.swing.move != loomzero::SwingMove::Stand ||
            player.saberCharge != 0) {
            reason = "다 모은 채 뗐는데 땅에서 서서 베는 차지 베기가 나가지 않았거나 충전 단계가 남았다";
            return false;
        }
        for (int t = 0; t < kTickLimit && world.IsSwinging(); ++t) {
            world.Step(Hold(0));
        }
        int last = 0;
        if (SaberHits(world, &last) != 1 || last != chargeDamage || chargeDamage <= slash1Damage) {
            reason = "차지 베기가 잡몹을 정확히 한 번, 1타보다 큰 그 베기의 피해로 맞히지 않았다";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }

    // (나) 다 모으기 전에 떼면 차지 베기가 나가지 않는다
    {
        loomzero::World world;
        if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        world.Step(PressHoldAttack());
        for (int t = 0; t < kTickLimit && player.saberCharge < 1; ++t) {
            world.Step(HoldAttack());
        }
        if (player.saberCharge != 1) {
            reason = "검사 배치가 틀렸다: 세이버 충전 단계가 1 이 되지 않았다";
            return false;
        }
        for (int t = 0; t < kStayTicks; ++t) {
            world.Step(Hold(0));
            if (player.swing.tag == "chargeslash" || player.saberCharge != 0) {
                reason = "다 모으기 전에 뗐는데 차지 베기가 나갔거나 충전 단계가 남았다";
                return false;
            }
        }
    }

    // (다) 차지 세이버 어빌리티를 끄면 모으지 않고 떼도 차지 베기가 없다
    {
        loomzero::World world;
        if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        world.SetAbility(loomzero::Ability::ChargeSaber, false);
        world.Step(PressHoldAttack());
        for (int t = 0; t < kStayTicks; ++t) {
            world.Step(HoldAttack());
            if (player.saberCharge != 0) {
                reason = "차지 세이버가 꺼져 있는데 세이버를 모았다";
                return false;
            }
        }
        world.Step(Hold(0));
        if (player.swing.tag == "chargeslash") {
            reason = "차지 세이버가 꺼져 있는데 차지 베기가 나갔다";
            return false;
        }
    }

    // (라) 연타로 2타를 이은 뒤에도 누르고 있으면 차서 차지 베기가 나간다
    {
        loomzero::World world;
        if (!MakeSlashWorld(world, kSlashRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        std::vector<SlashHit> hits;
        std::vector<std::string> tags;
        StepLogging(world, PressHoldAttack(), hits, tags);
        StepLogging(world, Hold(0), hits, tags);
        StepLogging(world, PressHoldAttack(), hits, tags);
        bool sawCombo = false;
        for (int t = 0; t < kTickLimit && player.saberCharge < 2; ++t) {
            StepLogging(world, HoldAttack(), hits, tags);
            sawCombo = sawCombo || player.swing.tag == "slash2";
        }
        world.Step(Hold(0));
        if (!sawCombo || tags.size() < 2 || tags[1] != "slash2" || player.swing.tag != "chargeslash") {
            reason = "2타로 이은 뒤 누르고 있던 세이버가 차지 베기로 나가지 않았다";
            return false;
        }
    }

    // (마) 공중에서 떼면 좌우로 움직이는 차지 베기다. 버스터와 함께 모아 둘 다 떼면 차지샷과 차지 베기가 함께 나간다
    {
        loomzero::World world;
        if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        loomzero::Input both = PressHoldAttack();
        both.shotPressed = true;
        both.shotHeld = true;
        world.Step(both);
        both.attackPressed = false;
        both.shotPressed = false;
        for (int t = 0; t < kTickLimit && (player.saberCharge < 2 || player.charge < 2); ++t) {
            world.Step(both);
        }
        if (player.saberCharge != 2 || player.charge != 2) {
            reason = "버스터와 세이버를 함께 누르고 있는데 둘 다 다 모이지 않았다";
            return false;
        }
        loomzero::Input jump = both;
        jump.jumpPressed = true;
        jump.jumpHeld = true;
        world.Step(jump);
        jump.jumpPressed = false;
        for (int t = 0; t < 4; ++t) {
            world.Step(jump);
        }
        if (player.body.grounded) {
            reason = "검사 배치가 틀렸다: 뛰어오르지 않았다";
            return false;
        }
        const size_t chargedBefore = ChargedShots(world);
        loomzero::Input release = Hold(0, true);
        world.Step(release);
        if (player.swing.tag != "chargeslash" || player.swing.move != loomzero::SwingMove::Free ||
            ChargedShots(world) != chargedBefore + 1) {
            reason = "공중에서 둘 다 뗐는데 공중 차지 베기와 차지샷이 함께 나가지 않았다";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    return true;
}

// --- 구덩이 ---------------------------------------------------------------------------------------------------

// 몸통 윗변이 top 에서 멈춘 채 떨어지기 시작해 방 아래 끝(bottom) 이하로 내려가기까지의 틱. 물리처럼 틱마다 중력을 더해 maxFallSpeed 로
// 자르고 PerTick 만큼 옮긴다. 한계 틱 안에 못 지나면 -1
int TicksToFallBelow(float top, float bottom) {
    float vy = 0.0f;
    for (int t = 1; t < kTickLimit; ++t) {
        vy = std::min(vy + PerTick(kTuning.gravity), kTuning.maxFallSpeed);
        top += PerTick(vy);
        if (top >= bottom) {
            return t;
        }
    }
    return -1;
}

// 구덩이 가운데 위, 바닥 줄 두 칸 위에 몸통 윗변을 둔다
void PlaceOverPit(loomzero::World& world) {
    const float pitCenter = framework::TileOrigin(kPitFirstTx, kTileSize) +
                            static_cast<float>((kPitLastTx - kPitFirstTx + 1) * kTileSize) * 0.5f;
    PlacePlayer(world, pitCenter - kTuning.playerWidth * 0.5f, kFloorTop - 2.0f * kTileSize);
}

bool RunPitFallTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kPitRoom, reason)) {
        return false;
    }
    const loomzero::Room& room = world.CurrentRoom();
    // 물리는 방 아래 바깥을 빈칸으로(왼쪽·오른쪽 바깥은 끝까지 벽), 그림은 고체로 본다. 구덩이 옆 칸은 구덩이 쪽으로만 트였다
    const int floorRow = room.height - 1;
    if (room.ShapeAt(kPitFirstTx, room.height) != framework::TileShape::Empty ||
        room.ShapeAt(-1, room.height) != framework::TileShape::Solid || !room.IsSolid(kPitFirstTx, room.height) ||
        !room.WallExposed(kPitFirstTx - 1, floorRow, 1, 0) || room.WallExposed(kPitFirstTx - 1, floorRow, 0, 1)) {
        reason = "방 아래 바깥의 물리·그림 판정이나 구덩이 옆 칸의 트임이 다르다";
        return false;
    }
    // 구덩이 칸에 놓인 잡몹은 떨어져 방 아래로 다 빠진 틱에 폭발 없이 지워지고, 스폰 지점이 화면에 있는 동안 다시 나오지 않는다
    if (LiveMobs(world) != 2) {
        reason = "검사 배치가 틀렸다: 잡몹 둘이 나오지 않았다";
        return false;
    }
    const int mobFall = TicksToFallBelow(room.PixelHeight() - kTuning.mobHeight, room.PixelHeight());
    for (int t = 1; t < mobFall; ++t) {
        world.Step(Hold(0));
        if (LiveMobs(world) != 2) {
            reason = "구덩이에 놓인 잡몹이 방 아래로 다 빠지기 전에 지워졌다";
            return false;
        }
    }
    world.Step(Hold(0));
    if (mobFall < 0 || LiveMobs(world) != 1 || world.Mobs().Size() != 1 || !world.Explosions().empty()) {
        reason = "방 아래로 다 빠진 잡몹이 그 틱에 폭발 없이 지워지지 않았다";
        return false;
    }
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
        if (LiveMobs(world) != 1) {
            reason = "스폰 지점이 화면 범위에 있는데 구덩이에 빠진 잡몹이 다시 나왔다";
            return false;
        }
    }
    // 구덩이 위에 놓은 플레이어는 몸통 윗변이 방 아래 끝에 닿는 틱에 쓰러진다. 폭발은 바닥 줄(화면 아래 가장자리)에 남는다
    const loomzero::Player& player = world.PlayerState();
    PlaceOverPit(world);
    const float dropX = player.body.x;
    const int fall = TicksToFallBelow(Top(player.body), room.PixelHeight());
    for (int t = 1; t < fall; ++t) {
        world.Step(Hold(0));
        if (player.deadTicks != 0) {
            reason = "몸통이 방 아래로 다 빠지기 전에 쓰러졌다";
            return false;
        }
    }
    world.Step(Hold(0));
    const std::vector<loomzero::Explosion>& explosions = world.Explosions();
    if (fall < 0 || player.deadTicks != kTuning.respawnTicks || player.instance != -1) {
        reason = "몸통이 방 아래로 다 빠진 틱에 쓰러지지 않았다";
        return false;
    }
    if (explosions.size() != 1 || explosions.front().ticks != kTuning.explosionTicks ||
        std::fabs(explosions.front().x - dropX) > kEps || explosions.front().y > room.PixelHeight() ||
        explosions.front().y < room.PixelHeight() - kTileSize) {
        reason = "구덩이에 떨어진 자리의 폭발이 온전한 틱 수로 바닥 줄에 하나 남지 않았다";
        return false;
    }
    // 쓰러진 틱 뒤 respawnTicks 번째 틱에 시작점에서 체력을 채워 다시 시작한다
    for (int t = 1; t < kTuning.respawnTicks; ++t) {
        world.Step(PressJump(1));
    }
    if (player.deadTicks != 1) {
        reason = "respawnTicks 가 지나기 전에 다시 시작했다";
        return false;
    }
    world.Step(Hold(0));
    const float startX = framework::TileCenter(room.playerTx, kTileSize);
    const float startY = framework::TileOrigin(room.playerTy + 1, kTileSize) - kTuning.playerHeight * 0.5f;
    if (player.deadTicks != 0 || player.hp != kTuning.playerMaxHp || player.instance < 0 || std::fabs(player.body.x - startX) > kEps ||
        std::fabs(player.body.y - startY) > kEps) {
        reason = "respawnTicks 뒤에 시작점에서 체력을 채워 다시 시작하지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 맞고 무적인 동안에도 구덩이에 떨어지면 쓰러진다
bool RunPitWhileInvulnerableTest(std::string& reason) {
    const NoHurtHitstop noHitstop;
    loomzero::World world;
    if (!MakeWorld(world, kPitRoom, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const float roomBottom = world.CurrentRoom().PixelHeight();
    const int fall = TicksToFallBelow(kFloorTop - 2.0f * kTileSize, roomBottom);
    if (fall < 0 || fall >= kTuning.invulnTicks) {
        reason = "검사가 의미 없다: 떨어지는 동안 무적이 끝난다";
        return false;
    }
    world.Step(Hold(0));
    OverlapPlayerWithMob(world);
    world.Step(Hold(0));
    if (player.invulnTicks <= 0 || player.hp >= kTuning.playerMaxHp || player.deadTicks != 0) {
        reason = "검사 배치가 틀렸다: 잡몹에 맞아 무적이 걸리지 않았다";
        return false;
    }
    PlaceOverPit(world);
    int ticks = 0;
    int invulnBefore = 0;
    int hpBefore = 0;
    for (; ticks < kTickLimit && player.deadTicks == 0; ++ticks) {
        invulnBefore = player.invulnTicks;
        hpBefore = player.hp;
        world.Step(Hold(0));
    }
    if (player.deadTicks != kTuning.respawnTicks || ticks != fall || invulnBefore <= 0 || hpBefore <= 0) {
        reason = "무적인 동안 구덩이에 떨어졌는데 몸통이 방 아래로 다 빠진 틱에 쓰러지지 않았다: " + std::to_string(ticks) + "틱";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// Walker 는 구덩이 가장자리에서 돌아서 떨어지지 않는다
bool RunWalkerPitEdgeTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kPitRoom, reason)) {
        return false;
    }
    const float pitLeft = framework::TileOrigin(kPitFirstTx, kTileSize);
    int turns = 0;
    int lastFacing = 0;
    float restY = -1.0f;
    for (int t = 0; t < kTickLimit; ++t) {
        world.Step(Hold(0));
        const loomzero::Mob* walker = nullptr;
        for (const loomzero::Mob& mob : world.Mobs()) {
            walker = mob.spawnPoint == 0 ? &mob : walker;
        }
        if (!walker) {
            reason = "구덩이 왼쪽 잡몹이 사라졌다";
            return false;
        }
        const loomzero::Body& b = walker->body;
        if (b.grounded && restY < 0.0f) {
            restY = b.y;
            lastFacing = b.facing;
        }
        if (restY < 0.0f) {
            continue;
        }
        if (std::fabs(b.y - restY) > kEps || b.x >= pitLeft) {
            reason = "잡몹이 구덩이 가장자리를 넘어 떨어졌다";
            return false;
        }
        if (b.facing != lastFacing) {
            turns++;
            lastFacing = b.facing;
        }
    }
    if (turns < 2) {
        reason = "잡몹이 구덩이 가장자리와 벽에서 돌지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// --- 높은 방과 세로 카메라 ------------------------------------------------------------------------------------

// 세로 카메라는 몸통 가운데를 화면(HUD 아래 영역) 가운데에 두고 방 위·아래 끝에서 자른다
bool RunTallRoomCameraTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kTallRoom, reason)) {
        return false;
    }
    const loomzero::Room& room = world.CurrentRoom();
    if (room.height != MapRows(kTallRoom) || room.height <= loomzero::kViewTilesY) {
        reason = "높은 방의 높이를 지도 줄 수로 읽지 않았다";
        return false;
    }
    const loomzero::Body& body = world.PlayerState().body;
    const auto viewH = static_cast<float>(loomzero::kViewHeight);
    const int bottomCamera = static_cast<int>(room.PixelHeight()) - loomzero::kViewHeight;
    // 위 끝: 시작점(왼쪽 위 턱)에서는 방 위 끝에서 잘린다
    world.Step(Hold(0));
    if (body.y - viewH * 0.5f >= 0.0f) {
        reason = "검사 배치가 틀렸다: 시작점에서 세로 카메라가 위 끝에서 잘리지 않는다";
        return false;
    }
    if (world.CameraY() != 0 || world.CameraX() != 0) {
        reason = "방 위쪽에서 세로 카메라가 방 위 끝에서 잘리지 않았다: " + std::to_string(world.CameraY());
        return false;
    }
    // 아래 끝: 바닥에 서면 방 아래 끝에서 잘린다
    PlacePlayer(world, 8.0f * kTileSize, room.PixelHeight() - kTileSize - kTuning.playerHeight);
    world.Step(Hold(0));
    if (body.y + viewH * 0.5f <= room.PixelHeight() || world.CameraY() != bottomCamera) {
        reason = "바닥에서 세로 카메라가 방 아래 끝에서 잘리지 않았다: " + std::to_string(world.CameraY());
        return false;
    }
    // 가운데: 방 가운데에서 떨어지는 동안은 자르지 않고 몸통 가운데를 따라간다
    PlacePlayer(world, 8.0f * kTileSize, room.PixelHeight() * 0.5f);
    for (int t = 0; t < 10; ++t) {
        world.Step(Hold(0));
        const int expected = framework::SnapToPixel(body.y - viewH * 0.5f);
        if (expected <= 0 || expected >= bottomCamera) {
            reason = "검사 배치가 틀렸다: 가운데에서 세로 카메라가 잘린다";
            return false;
        }
        if (world.CameraY() != expected) {
            reason = "방 가운데에서 세로 카메라가 몸통 가운데를 화면 가운데에 두지 않았다";
            return false;
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 높이가 다른 문끼리 이어 오가면 두 문 아래끝이 맞게 플레이어 y 가 옮겨지고, 발이 들어온 문 아래끝에 놓인다
bool RunTallDoorTransitionTest(std::string& reason) {
    loomzero::World world;
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) || !world.LoadRooms(TallDoorRooms(), err)) {
        reason = err;
        return false;
    }
    const loomzero::Body& body = world.PlayerState().body;
    // 들어온 문(side 쪽 반대) 아래끝에 발이 있는지
    auto feetOnEntryDoor = [&](int side, const char* what) {
        const loomzero::Door* door = world.CurrentRoom().DoorOn(-side);
        if (!door || std::fabs(Bottom(body) - framework::TileOrigin(door->ty1 + 1, kTileSize)) > kEps) {
            reason = std::string(what) + ": 전환 뒤 발이 들어온 문 아래끝에 있지 않다";
            return false;
        }
        return true;
    };
    // A 오른쪽 문 → T 왼쪽 아래 문
    PlacePlayer(world, kRightWallLeft - kTuning.playerWidth - 2.0f, kFloorTop - kTuning.playerHeight);
    if (!StepUntilTransition(world, 1) || !CheckTransition(world, "T", reason) || !feetOnEntryDoor(1, "A → T")) {
        reason = reason.empty() ? "A 오른쪽 문이 열리지 않았다" : reason;
        return false;
    }
    world.Step(Hold(0));
    if (!body.grounded) {
        reason = "T 에 들어온 뒤 바닥에 서지 않았다";
        return false;
    }
    // T 오른쪽 위 문 → C 왼쪽 문
    const loomzero::Room& tall = world.CurrentRoom();
    const loomzero::Door* upper = tall.DoorOn(1);
    const loomzero::Door* lower = tall.DoorOn(-1);
    PlacePlayer(world, framework::TileOrigin(tall.width - 1, kTileSize) - kTuning.playerWidth - 2.0f,
                framework::TileOrigin(upper->ty1 + 1, kTileSize) - kTuning.playerHeight);
    if (!StepUntilTransition(world, 1) || !CheckTransition(world, "C", reason) || !feetOnEntryDoor(1, "T → C")) {
        reason = reason.empty() ? "T 오른쪽 위 문이 열리지 않았다" : reason;
        return false;
    }
    // C → T 오른쪽 위 문, T 왼쪽 아래 문 → A
    if (!StepUntilTransition(world, -1) || !CheckTransition(world, "T", reason) || !feetOnEntryDoor(-1, "C → T")) {
        reason = reason.empty() ? "C 왼쪽 문이 열리지 않았다" : reason;
        return false;
    }
    PlacePlayer(world, kTileSize + 2.0f, framework::TileOrigin(lower->ty1 + 1, kTileSize) - kTuning.playerHeight);
    if (!StepUntilTransition(world, -1) || !CheckTransition(world, "A", reason) || !feetOnEntryDoor(-1, "T → A")) {
        reason = reason.empty() ? "T 왼쪽 아래 문이 열리지 않았다" : reason;
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 잡몹이 사는 범위는 세로로도 카메라를 cullMarginY 만큼 넓힌 범위다. 범위 밖 스폰 지점은 띄우지 않고, 범위를 나간 잡몹은 지운다
bool RunVerticalCullTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kTallRoom, reason)) {
        return false;
    }
    const loomzero::Room& room = world.CurrentRoom();
    const loomzero::SpawnPoint spawn = room.spawns.front();
    const float spawnY = framework::TileCenter(spawn.ty, kTileSize);
    const float mobTop = framework::TileOrigin(spawn.ty + 1, kTileSize) - kTuning.mobHeight;
    auto rangeTop = [&]() { return static_cast<float>(world.CameraY()) - kTuning.cullMarginY; };
    auto rangeBottom = [&]() { return static_cast<float>(world.CameraY() + loomzero::kViewHeight) + kTuning.cullMarginY; };
    const float startLeft = framework::TileCenter(room.playerTx, kTileSize) - kTuning.playerWidth * 0.5f;
    const float startTop = framework::TileOrigin(room.playerTy + 1, kTileSize) - kTuning.playerHeight;
    world.Step(Hold(0));
    if (spawnY <= rangeBottom()) {
        reason = "검사 배치가 틀렸다: 시작 화면에서 스폰 지점이 세로 범위 안이다";
        return false;
    }
    if (LiveMobs(world) != 0) {
        reason = "세로 범위 밖 스폰 지점에서 잡몹이 미리 나왔다";
        return false;
    }
    // 바닥으로 내려가 스폰 지점이 범위에 들어오면 하나 나온다
    PlacePlayer(world, 4.0f * kTileSize, room.PixelHeight() - kTileSize - kTuning.playerHeight);
    world.Step(Hold(0));
    if (spawnY < rangeTop() || spawnY > rangeBottom()) {
        reason = "검사 배치가 틀렸다: 바닥에서 스폰 지점이 세로 범위 밖이다";
        return false;
    }
    if (LiveMobs(world) != 1) {
        reason = "세로 범위에 들어온 스폰 지점에서 잡몹이 나오지 않았다";
        return false;
    }
    // 다시 위로 올라가 카메라가 따라 올라가면 범위 밖 잡몹을 지우고 칸을 걷어 낸다
    PlacePlayer(world, startLeft, startTop);
    world.Step(Hold(0));
    if (mobTop <= rangeBottom()) {
        reason = "검사 배치가 틀렸다: 위로 돌아온 화면 범위에 잡몹이 남는다";
        return false;
    }
    if (LiveMobs(world) != 0 || world.Mobs().Size() != 0) {
        reason = "세로 범위 밖으로 나간 잡몹이 지워지지 않았거나 칸이 남았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 높은 방에서 쏜 샷은 카메라가 세로로 이동해 화면 밖으로 나가면 사라진다
bool RunShotVerticalCullTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kTallRoom, reason)) {
        return false;
    }
    world.Step(Hold(0));
    world.Step(PressShot());
    if (world.Shots().size() != 1) {
        reason = "샷이 나가지 않았다";
        return false;
    }
    const loomzero::Room& room = world.CurrentRoom();
    PlacePlayer(world, 4.0f * kTileSize, room.PixelHeight() - kTileSize - kTuning.playerHeight);
    world.Step(Hold(0));
    if (!world.Shots().empty()) {
        reason = "카메라 세로 화면 밖으로 나간 샷이 사라지지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 적 탄 시험용 잡몹. 쏘라는 명령(OrderFire)이 있는 틱에 명령의 속도로 쏘고, 접촉 피해와 걷는 속도도 명령에서 읽는다. 시험이 명령을 정한다
constexpr std::string_view kShooterWalkerScript = R"(
script Walker
{
    initial state Idle
    {
        enter
        {
            SetContactDamage(OrderContact());
        }

        update
        {
            if (OrderFire())
            {
                Shoot(OrderVelocity(), OrderDamage(), OrderKind());
                if (OrderDamage2() > 0)
                {
                    Shoot(OrderVelocity(), OrderDamage2(), OrderKind2());
                }
                if (OrderDamage3() > 0)
                {
                    Shoot(OrderVelocity(), OrderDamage3(), OrderKind3());
                }
            }
            Walk(OrderWalk());
        }
    }
}
)";

// 시험이 잡몹 스크립트에 주는 명령. 월드보다 오래 살아야 한다
struct ShooterOrder {
    bool fire = false;
    loom::Vec2 velocity{};
    int damage = 1;
    int damage2 = 0;  // 0 보다 크면 같은 틱에 둘째 탄도 쏜다
    int damage3 = 0;  // 0 보다 크면 같은 틱에 둘째 탄 뒤에 셋째 탄도 쏜다
    // 탄마다 Shoot 에 그대로 넘기는 kind. ShotKind 멤버 값이 아닌 정수도 넘길 수 있다
    int64_t kind = static_cast<int64_t>(loomzero::ShotKind::Normal);
    int64_t kind2 = static_cast<int64_t>(loomzero::ShotKind::Normal);
    int64_t kind3 = static_cast<int64_t>(loomzero::ShotKind::Normal);
    int contact = 0;
    float walk = 0.0f;  // 틱마다 Walk 에 넘기는 속도(px/s, 바라보는 쪽 기준)
};

// 실제 Player 스크립트에 ShooterOrder 로 쏘는 Walker 를 붙인 모듈을 읽는다. 방은 부른 쪽이 읽는다
bool LoadShooterModule(loomzero::World& world, ShooterOrder& order, std::string& reason) {
    std::ifstream file(fs::path(LOOM_LOOMZERO_DIR) / "Scripts" / "Player.loom", std::ios::binary);
    if (!file) {
        reason = "Player.loom 을 열지 못했다";
        return false;
    }
    std::string module((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    module += kShooterWalkerScript;
    module += kDummyTurretScript;
    module += kDummyBossScript;
    module += kDummyPracticeScript;
    loom::Host& host = world.Host();
    host.Bind("OrderFire", [&order]() { return order.fire; });
    host.Bind("OrderVelocity", [&order]() { return order.velocity; });
    host.Bind("OrderDamage", [&order]() { return static_cast<int64_t>(order.damage); });
    host.Bind("OrderDamage2", [&order]() { return static_cast<int64_t>(order.damage2); });
    host.Bind("OrderDamage3", [&order]() { return static_cast<int64_t>(order.damage3); });
    host.Bind("OrderKind", [&order]() { return order.kind; });
    host.Bind("OrderKind2", [&order]() { return order.kind2; });
    host.Bind("OrderKind3", [&order]() { return order.kind3; });
    host.Bind("OrderContact", [&order]() { return static_cast<int64_t>(order.contact); });
    host.Bind("OrderWalk", [&order]() { return static_cast<double>(order.walk); });
    return world.LoadSource(module, reason);
}

// 방 하나에 띄우고 플레이어가 바닥에 서게 한다
bool MakeShooterWorld(loomzero::World& world, ShooterOrder& order, std::string_view room, std::string& reason) {
    if (!LoadShooterModule(world, order, reason) || !world.LoadRoomText("test", room, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0))) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았다";
        return false;
    }
    return true;
}

// 이번 틱에만 쏘라고 명령하고 한 틱 돌린다
void FireStep(loomzero::World& world, ShooterOrder& order, const loomzero::Input& input = Hold(0)) {
    order.fire = true;
    world.Step(input);
    order.fire = false;
}

// 적 탄이 모두 사라질 때까지 돌리며 마지막으로 보인 탄을 lastSeen 에 남긴다. 한계 틱 안에 사라지면 true
bool StepUntilNoEnemyShots(loomzero::World& world, loomzero::EnemyShot& lastSeen) {
    for (int t = 0; t < kTickLimit; ++t) {
        if (world.EnemyShots().empty()) {
            return true;
        }
        lastSeen = world.EnemyShots().front();
        world.Step(Hold(0));
    }
    return false;
}

bool RunEnemyShotHitsPlayerTest(std::string& reason) {
    // 잡몹이 쏜 탄은 몸통 가운데에서 곧게 나가 플레이어를 맞힌다. 체력이 탄 피해만큼 줄고 맞힌 탄은 사라진다
    ShooterOrder order;
    loomzero::World world;
    if (!MakeShooterWorld(world, order, kShotRoom, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const loomzero::Body& mob = (*world.Mobs().begin()).body;
    order.velocity = {-kTuning.shotSpeed, 0.0f};
    order.damage = 1;
    if (LiveMobs(world) != 1 || order.damage >= kTuning.playerMaxHp || mob.y + kEps < Top(player.body) ||
        mob.y - kEps > Bottom(player.body)) {
        reason = "검사 배치가 틀렸다: 잡몹이 하나 없거나 탄이 플레이어 몸통 높이로 가지 않는다";
        return false;
    }
    FireStep(world, order);
    if (world.EnemyShots().size() != 1) {
        reason = "Shoot 이 적 탄을 하나 내지 않았다";
        return false;
    }
    float prevX = world.EnemyShots().front().x;
    {
        const loomzero::EnemyShot& shot = world.EnemyShots().front();
        if (std::fabs(shot.radius - kTuning.enemyShotRadius) > kEps || shot.damage != order.damage ||
            std::fabs(shot.vx - order.velocity.x) > kEps || std::fabs(shot.vy) > kEps || std::fabs(shot.y - mob.y) > kEps ||
            std::fabs(shot.x - (mob.x + PerTick(order.velocity.x))) > kEps) {
            reason = "적 탄의 반지름·피해·속도가 틀리거나 몸통 가운데에서 나가지 않았다";
            return false;
        }
    }
    bool hit = false;
    for (int t = 0; t < kTickLimit && !hit; ++t) {
        world.Step(Hold(0));
        if (player.hp != kTuning.playerMaxHp) {
            hit = true;
            break;
        }
        const float x = world.EnemyShots().empty() ? prevX : world.EnemyShots().front().x;
        if (world.EnemyShots().size() != 1 || std::fabs((prevX - x) - PerTick(-order.velocity.x)) > kEps) {
            reason = "적 탄이 맞히기 전에 한 틱에 속도만큼 곧게 가지 않았거나 사라졌다";
            return false;
        }
        prevX = x;
    }
    if (!hit || player.hp != kTuning.playerMaxHp - order.damage || !world.EnemyShots().empty() ||
        player.invulnTicks != kTuning.invulnTicks || player.hurtTicks != kTuning.hurtTicks) {
        reason = "적 탄에 맞았을 때 체력이 탄 피해만큼 줄지 않았거나 맞힌 탄이 남았거나 무적·밀림이 걸리지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 플레이어와 잡몹 사이에 기둥(고체)을 세운다. 바닥 줄 잡몹의 탄은 기둥에서 사라진다
constexpr std::string_view kShotPillarRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.....#............#\n"
    "#.P...#....w.......#\n"
    "####################\n";
constexpr float kPillarRight = 7.0f * kTileSize;

bool RunEnemyShotBlockedBySolidTest(std::string& reason) {
    ShooterOrder order;
    loomzero::World world;
    if (!MakeShooterWorld(world, order, kShotPillarRoom, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    order.velocity = {-kTuning.shotSpeed, 0.0f};
    FireStep(world, order);
    loomzero::EnemyShot last;
    if (world.EnemyShots().size() != 1 || !StepUntilNoEnemyShots(world, last)) {
        reason = "탄이 나가지 않았거나 고체 타일에 닿아도 사라지지 않았다";
        return false;
    }
    // 기둥 오른쪽 면에서 사라졌지 지나가지 않았다. 플레이어는 맞지 않는다
    if (last.x - last.radius < kPillarRight - kEps || last.x - last.radius > kPillarRight + std::fabs(PerTick(order.velocity.x)) ||
        player.hp != kTuning.playerMaxHp) {
        reason = "탄이 기둥 면 앞에서 사라지지 않았거나 플레이어를 맞혔다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 오른쪽 경사 칸(8번째 칸)이 있는 언덕. 왼쪽 바닥의 잡몹이 쏜 탄은 경사면 아래의 고체에 닿으면 사라진다
constexpr std::string_view kShotSlopeRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#......../##\\......#\n"
    "#.P.w.../####\\.....#\n"
    "####################\n";
constexpr float kShotSlopeLeft = 8.0f * kTileSize;

bool RunEnemyShotBlockedBySlopeTest(std::string& reason) {
    // 경사 칸은 칸 전체가 아니라 경사면 아래만 고체다. 탄은 칸 가장자리를 지나 경사면에 닿을 때까지 날아간다
    ShooterOrder order;
    loomzero::World world;
    if (!MakeShooterWorld(world, order, kShotSlopeRoom, reason)) {
        return false;
    }
    if (world.CurrentRoom().ShapeAt(8, 8) != framework::TileShape::SlopeUpRight) {
        reason = "검사 배치가 틀렸다: 8번째 칸이 경사가 아니다";
        return false;
    }
    order.velocity = {kTuning.shotSpeed, 0.0f};
    FireStep(world, order);
    loomzero::EnemyShot last;
    if (world.EnemyShots().size() != 1 || !StepUntilNoEnemyShots(world, last)) {
        reason = "탄이 나가지 않았거나 경사면에 닿아도 사라지지 않았다";
        return false;
    }
    if (last.x + last.radius <= kShotSlopeLeft + kEps || last.x + last.radius >= kShotSlopeLeft + kTileSize) {
        reason = "탄이 경사 칸 모서리가 아니라 경사면에서 사라지지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 플레이어와 잡몹 사이 바닥 줄(탄이 나가는 높이)에 원웨이 한 칸이 있다
constexpr std::string_view kShotOneWayRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.P.....=...w......#\n"
    "####################\n";

bool RunEnemyShotPassesOneWayTest(std::string& reason) {
    ShooterOrder order;
    loomzero::World world;
    if (!MakeShooterWorld(world, order, kShotOneWayRoom, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    if (!world.CurrentRoom().IsOneWay(8, 8)) {
        reason = "검사 배치가 틀렸다: 8번째 칸이 원웨이가 아니다";
        return false;
    }
    order.velocity = {-kTuning.shotSpeed, 0.0f};
    FireStep(world, order);
    for (int t = 0; t < kTickLimit && player.hp == kTuning.playerMaxHp; ++t) {
        if (world.EnemyShots().size() != 1) {
            reason = "탄이 원웨이 칸에서 사라졌다";
            return false;
        }
        world.Step(Hold(0));
    }
    if (player.hp != kTuning.playerMaxHp - order.damage) {
        reason = "원웨이를 지나간 탄이 플레이어를 맞히지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunEnemyShotInvulnerableTest(std::string& reason) {
    const NoHurtHitstop noHitstop;
    // 맞은 뒤 무적인 동안은 겹친 탄이 지나가고 체력도 줄지 않으며 탄도 사라지지 않는다
    ShooterOrder order;
    loomzero::World world;
    if (!MakeShooterWorld(world, order, kShotRoom, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    order.velocity = {-kTuning.shotSpeed, 0.0f};
    FireStep(world, order);
    for (int t = 0; t < kTickLimit && player.hp == kTuning.playerMaxHp; ++t) {
        world.Step(Hold(0));
    }
    const int hpAfterHit = player.hp;
    if (hpAfterHit == kTuning.playerMaxHp || player.invulnTicks < 2) {
        reason = "검사 배치가 틀렸다: 첫 탄에 맞지 않았거나 무적이 짧다";
        return false;
    }
    OverlapPlayerWithMob(world);
    FireStep(world, order);
    if (player.hp != hpAfterHit || world.EnemyShots().size() != 1 ||
        !framework::CircleBoxOverlap(world.EnemyShots().front(), world.PlayerHurtBox())) {
        reason = "무적 중에 겹친 탄이 지나가지 않았다(체력이 줄었거나 탄이 사라졌거나 겹치지 않는다)";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunEnemyShotPriorityTest(std::string& reason) {
    // 한 틱에 잡몹 몸통과 탄 둘이 겹치면 잡몹 접촉 피해 하나만 받고 탄은 남는다.
    // 접촉 피해가 없으면 쏜 순서로 첫 탄에만 맞고 둘째 탄은 남는다
    ShooterOrder order;
    order.contact = 1;
    order.damage = 2;
    order.damage2 = 1;
    order.velocity = {0.0f, 0.0f};
    loomzero::World world;
    if (!MakeShooterWorld(world, order, kShotRoom, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    if (order.contact >= kTuning.playerMaxHp || order.damage + order.contact >= kTuning.playerMaxHp ||
        (*world.Mobs().begin()).contactDamage != order.contact) {
        reason = "검사 배치가 틀렸다: 접촉 피해가 스크립트에서 정해지지 않았거나 체력에 비해 크다";
        return false;
    }
    OverlapPlayerWithMob(world);
    FireStep(world, order);
    if (player.hp != kTuning.playerMaxHp - order.contact || world.EnemyShots().size() != 2) {
        reason = "몸통과 탄이 한 틱에 겹쳤는데 접촉 피해 하나만 받고 탄 둘이 남지 않았다";
        return false;
    }

    // 접촉 피해가 없는 잡몹 자리에서 탄 둘을 쏜다
    ShooterOrder order2;
    order2.damage = 2;
    order2.damage2 = 1;
    order2.velocity = {0.0f, 0.0f};
    loomzero::World world2;
    if (!MakeShooterWorld(world2, order2, kShotRoom, reason)) {
        return false;
    }
    const loomzero::Player& player2 = world2.PlayerState();
    OverlapPlayerWithMob(world2);
    FireStep(world2, order2);
    if (player2.hp != kTuning.playerMaxHp - order2.damage || world2.EnemyShots().size() != 1 ||
        world2.EnemyShots().front().damage != order2.damage2) {
        reason = "겹친 탄 둘 중 쏜 순서로 첫 탄에만 맞고 둘째 탄이 남아야 한다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason) && NoRuntimeErrors(world2.RuntimeErrors(), reason);
}

// 60칸 너비. 첫 화면 안 바닥에 잡몹이 있고 오른쪽 벽은 화면 밖 멀리 있다
constexpr std::string_view kShotWideRoom =
    "############################################################\n"
    "#..........................................................#\n"
    "#..........................................................#\n"
    "#..........................................................#\n"
    "#..........................................................#\n"
    "#..........................................................#\n"
    "#..........................................................#\n"
    "#..........................................................#\n"
    "#.P.........w..............................................#\n"
    "############################################################\n";

bool RunEnemyShotViewCullTest(std::string& reason) {
    // 가로: 카메라 오른쪽 화면 밖으로 나간 탄은 방 벽에 닿기 전에 사라진다
    ShooterOrder order;
    loomzero::World world;
    if (!MakeShooterWorld(world, order, kShotWideRoom, reason)) {
        return false;
    }
    order.velocity = {kTuning.shotSpeed, 0.0f};
    FireStep(world, order);
    loomzero::EnemyShot last;
    if (world.EnemyShots().size() != 1 || !StepUntilNoEnemyShots(world, last)) {
        reason = "탄이 나가지 않았거나 화면 밖으로 나가도 사라지지 않았다";
        return false;
    }
    const float right = static_cast<float>(world.CameraX() + loomzero::kVirtualWidth);
    const float next = last.x + PerTick(order.velocity.x);
    if (last.x - last.radius > right || next - last.radius <= right ||
        next + last.radius >= static_cast<float>(world.CurrentRoom().PixelWidth() - kTileSize)) {
        reason = "탄이 카메라 가로 화면을 벗어난 틱에 사라지지 않았다";
        return false;
    }

    // 세로: 높은 방 바닥으로 내려가 카메라가 따라 내려간 뒤 위로 쏜 탄은 카메라 위쪽 밖으로 나가면 사라진다
    ShooterOrder orderUp;
    loomzero::World tall;
    if (!MakeShooterWorld(tall, orderUp, kTallRoom, reason)) {
        return false;
    }
    PlacePlayer(tall, 4.0f * kTileSize, tall.CurrentRoom().PixelHeight() - kTileSize - kTuning.playerHeight);
    for (int t = 0; t < kStayTicks && LiveMobs(tall) == 0; ++t) {
        tall.Step(Hold(0));
    }
    // 새로 나온 잡몹 스크립트가 첫 틱을 돈 뒤에 쏘게 한다
    tall.Step(Hold(0));
    tall.Step(Hold(0));
    if (LiveMobs(tall) != 1 || tall.CameraY() < 2 * kTileSize) {
        reason = "검사 배치가 틀렸다: 바닥 잡몹이 나오지 않았거나 카메라가 내려가지 않았다";
        return false;
    }
    orderUp.velocity = {0.0f, -kTuning.shotSpeed};
    FireStep(tall, orderUp);
    if (tall.EnemyShots().size() != 1 || !StepUntilNoEnemyShots(tall, last)) {
        reason = "위로 쏜 탄이 나가지 않았거나 화면 밖으로 나가도 사라지지 않았다";
        return false;
    }
    const float top = static_cast<float>(tall.CameraY());
    const float nextY = last.y + PerTick(orderUp.velocity.y);
    if (last.y + last.radius < top || nextY + last.radius >= top) {
        reason = "탄이 카메라 세로 화면을 벗어난 틱에 사라지지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason) && NoRuntimeErrors(tall.RuntimeErrors(), reason);
}

bool RunEnemyShotClearedTest(std::string& reason) {
    const NoHurtHitstop noHitstop;
    // Reset 이 적 탄을 지운다. 멈춰 있는 탄(속도 0)으로 시험한다
    ShooterOrder order;
    loomzero::World world;
    if (!MakeShooterWorld(world, order, kShotRoom, reason)) {
        return false;
    }
    order.velocity = {0.0f, 0.0f};
    FireStep(world, order);
    if (world.EnemyShots().size() != 1) {
        reason = "검사 배치가 틀렸다: 탄이 나가지 않았다";
        return false;
    }
    world.Reset();
    if (!world.EnemyShots().empty()) {
        reason = "Reset 뒤에 적 탄이 남았다";
        return false;
    }

    // 쓰러진 뒤 다시 시작하면 적 탄을 지운다
    ShooterOrder lethal;
    lethal.contact = kTuning.playerMaxHp;
    lethal.velocity = {0.0f, 0.0f};
    loomzero::World dying;
    if (!MakeShooterWorld(dying, lethal, kShotRoom, reason)) {
        return false;
    }
    const loomzero::Player& player = dying.PlayerState();
    FireStep(dying, lethal);
    OverlapPlayerWithMob(dying);
    dying.Step(Hold(0));
    if (player.deadTicks != kTuning.respawnTicks || dying.EnemyShots().size() != 1) {
        reason = "검사 배치가 틀렸다: 쓰러지지 않았거나 쓰러질 때 탄이 사라졌다";
        return false;
    }
    for (int t = 1; t < kTuning.respawnTicks; ++t) {
        dying.Step(Hold(0));
    }
    if (dying.EnemyShots().size() != 1) {
        reason = "다시 시작하기 전에 적 탄이 사라졌다";
        return false;
    }
    dying.Step(Hold(0));
    if (player.deadTicks != 0 || !dying.EnemyShots().empty()) {
        reason = "다시 시작한 뒤에 적 탄이 남았다";
        return false;
    }

    // 문 전환 스크롤이 시작되면 옛 방의 적 탄을 지운다
    ShooterOrder door;
    door.velocity = {0.0f, 0.0f};
    loomzero::World doors;
    if (!LoadShooterModule(doors, door, reason) || !doors.LoadRooms(DoorRooms(), reason)) {
        return false;
    }
    if (!StepUntilGrounded(doors, Hold(0))) {
        reason = "검사 배치가 틀렸다: 문 시험 방에서 바닥에 서지 않았다";
        return false;
    }
    PlacePlayer(doors, kRightWallLeft - kTuning.playerWidth - 2.0f * kTileSize, kFloorTop - kTuning.playerHeight);
    FireStep(doors, door);
    if (doors.EnemyShots().size() != 1 || !StepUntilTransition(doors, 1) || doors.EnemyShots().size() != 1) {
        reason = "검사 배치가 틀렸다: 탄이 나가지 않았거나 문이 열리기 전에 사라졌다";
        return false;
    }
    for (int t = 0; t < kTickLimit && Phase(doors) == loomzero::TransitionPhase::Opening; ++t) {
        doors.Step(Hold(1));
    }
    if (Phase(doors) != loomzero::TransitionPhase::Scrolling || !doors.EnemyShots().empty()) {
        reason = "방을 옮기는데 옛 방의 적 탄이 남았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason) && NoRuntimeErrors(dying.RuntimeErrors(), reason) &&
           NoRuntimeErrors(doors.RuntimeErrors(), reason);
}

// 피격 판정(PlayerHurtBox)은 몸통 가운데 x 에 튜닝 크기로 놓이고 아래끝이 발에서 playerHurtFootGap 위다. 적 탄과 잡몹 몸통은 지형 몸통에
// 겹쳐도 피격 판정에 겹치지 않으면 맞히지 않고(앞·뒤·발밑), 피격 판정에 겹치면 맞힌다
bool RunPlayerHurtBoxTest(std::string& reason) {
    const float pw = kTuning.playerWidth;
    const float ph = kTuning.playerHeight;
    const float hw = kTuning.playerHurtWidth;
    const float hh = kTuning.playerHurtHeight;
    const float gap = kTuning.playerHurtFootGap;
    const float r = kTuning.enemyShotRadius;
    if (!(hw < pw && hh + gap <= ph && gap > 1.0f)) {
        reason = "검사 배치가 틀렸다: 피격 판정이 몸통보다 좁지 않거나 몸통을 넘거나 발 틈이 1px 이하다";
        return false;
    }

    // 멈춘 적 탄(속도 0) 하나를 잡몹 몸통 가운데에 둔다. 잡몹은 접촉 피해가 없다
    ShooterOrder order;
    order.velocity = {0.0f, 0.0f};
    loomzero::World world;
    if (!MakeShooterWorld(world, order, kShotRoom, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const loomzero::Body& body = player.body;
    {
        const loomzero::HitBox hurt = world.PlayerHurtBox();
        if (std::fabs(hurt.x - body.x) > kEps || std::fabs(hurt.w - hw) > kEps || std::fabs(hurt.h - hh) > kEps ||
            std::fabs(Bottom(hurt) - (Bottom(body) - gap)) > kEps) {
            reason = "피격 판정이 몸통 가운데 x 에 튜닝 크기로, 발에서 발 틈만큼 위에 있지 않다";
            return false;
        }
    }
    FireStep(world, order);
    if (world.EnemyShots().size() != 1) {
        reason = "검사 배치가 틀렸다: 탄이 나가지 않았다";
        return false;
    }
    const loomzero::EnemyShot shot = world.EnemyShots().front();
    // 탄 가운데에서 dx 왼쪽, 발이 feetY 인 자리에 세우고 한 틱 돌린다. 그 틱 판정 자리에서 탄이 몸통·피격 판정에 겹쳤는지와 맞았는지를 남긴다
    struct Probe {
        bool body = false;
        bool hurt = false;
        bool hit = false;
    };
    const auto probe = [&](float dx, float feetY) {
        world.TeleportPlayer(shot.x - dx, feetY - ph * 0.5f);
        const int hp = player.hp;
        world.Step(Hold(0));
        return Probe{framework::CircleBoxOverlap(shot, body), framework::CircleBoxOverlap(shot, world.PlayerHurtBox()), player.hp < hp};
    };
    // 앞뒤: 탄 가운데가 피격 판정 끝 + r 과 몸통 끝 + r 의 가운데에 온다
    const float graze = (hw + pw) * 0.25f + r;
    for (const float dx : {graze, -graze}) {
        const Probe p = probe(dx, kFloorTop);
        if (!p.body || p.hurt) {
            reason = "검사 배치가 틀렸다: 옆 탄이 몸통에만 겹치는 자리가 아니다";
            return false;
        }
        if (p.hit || world.EnemyShots().size() != 1) {
            reason = "몸통에만 겹치고 피격 판정에 겹치지 않은 옆 탄에 맞았다";
            return false;
        }
    }
    // 발밑: 탄 윗끝이 몸통 아래끝 위, 피격 판정 아래끝 아래(발 틈의 가운데)에 온다. 공중이라 한 틱 동안 조금 떨어진다
    {
        const Probe p = probe(0.0f, shot.y - r + gap * 0.5f);
        if (!p.body || p.hurt) {
            reason = "검사 배치가 틀렸다: 발밑 탄이 몸통에만 겹치는 자리가 아니다";
            return false;
        }
        if (p.hit || world.EnemyShots().size() != 1) {
            reason = "몸통에만 겹치고 피격 판정에 겹치지 않은 발밑 탄에 맞았다";
            return false;
        }
    }
    // 피격 판정 끝에 반 픽셀 겹치면 맞고 탄이 사라진다
    {
        const Probe p = probe(hw * 0.5f + r - 0.5f, kFloorTop);
        if (!p.hurt || !p.hit || !world.EnemyShots().empty()) {
            reason = "피격 판정에 겹친 탄에 맞지 않았거나 맞힌 탄이 남았다";
            return false;
        }
    }

    // 잡몹 몸통: 피격 판정 오른쪽 끝이 잡몹 몸통 왼쪽 끝에서 dx 만큼 안쪽(음수면 바깥)에 오게 바닥에 세운다
    ShooterOrder touchOrder;
    touchOrder.contact = 1;
    loomzero::World touch;
    if (!MakeShooterWorld(touch, touchOrder, kShotRoom, reason)) {
        return false;
    }
    const loomzero::Player& toucher = touch.PlayerState();
    const loomzero::Body& mob = (*touch.Mobs().begin()).body;
    const auto touchAt = [&](float dx) {
        touch.TeleportPlayer(Left(mob) + dx - hw * 0.5f, kFloorTop - ph * 0.5f);
        const int hp = toucher.hp;
        touch.Step(Hold(0));
        return Probe{loomzero::BoxesOverlap(toucher.body, mob), loomzero::BoxesOverlap(touch.PlayerHurtBox(), mob), toucher.hp < hp};
    };
    {
        const Probe p = touchAt(-(pw - hw) * 0.25f);
        if (!p.body || p.hurt) {
            reason = "검사 배치가 틀렸다: 잡몹 몸통이 플레이어 몸통에만 겹치는 자리가 아니다";
            return false;
        }
        if (p.hit) {
            reason = "몸통에만 겹치고 피격 판정에 겹치지 않은 잡몹에 맞았다";
            return false;
        }
    }
    {
        const Probe p = touchAt(0.5f);
        if (!p.hurt || !p.hit) {
            reason = "피격 판정에 겹친 잡몹에 맞지 않았다";
            return false;
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason) && NoRuntimeErrors(touch.RuntimeErrors(), reason);
}

// 플레이어 시트의 피격 상자(hurtbox)가 켜진 프레임에서는 그 상자가 피격 판정이고 그림과 같이 뒤집힌다. 이 시험은 몸통 위쪽에 걸친
// 상자를 idle 두 프레임에만 켜서, 서 있으면 발 가까운 높이의 적 탄을 맞지 않고, 상자가 꺼진 달리기 프레임에서는 기본 상자로 돌아가 맞는다
bool RunPlayerHurtSliceTest(std::string& reason) {
    const HurtSlice slice{18, 4, 8, 10};
    ShooterOrder order;
    order.velocity = {0.0f, 0.0f};
    loomzero::World world;
    if (!LoadShooterModule(world, order, reason) || !world.LoadRoomText("test", kShotRoom, reason) ||
        !LoadEditedSheets(world, {{"Player.json", "\"slices\": [", "\"slices\": [" + HurtSliceJson(slice)},
                                  {"Player.json", "\"cels\": [", "\"cels\": [" + HurtEventCels({0, 1}) + ", "}},
                          reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const loomzero::Body& body = player.body;
    const framework::SpriteAnimSet* set = SheetNamed(world, loomzero::kPlayerSheet);
    if (set == nullptr || !StepUntilGrounded(world, Hold(0))) {
        reason = "검사 배치가 틀렸다: 플레이어 시트가 없거나 바닥에 서지 않았다";
        return false;
    }
    world.Step(Hold(0));
    if (player.anim.animator.Current() != "idle" || !SameBox(world.PlayerHurtBox(), SliceInWorld(*set, slice, body, false))) {
        reason = "서 있는(idle) 플레이어의 피격 판정이 시트 피격 상자가 아니다";
        return false;
    }
    world.Step(Hold(-1));
    for (int t = 0; t < kTickLimit && player.anim.animator.Current() != "idle"; ++t) {
        world.Step(Hold(0));
    }
    if (body.facing != -1 || !SameBox(world.PlayerHurtBox(), SliceInWorld(*set, slice, body, true))) {
        reason = "왼쪽을 보고 선 플레이어의 피격 상자가 그림과 같이 뒤집히지 않았다";
        return false;
    }

    // 멈춘 적 탄 하나를 잡몹 몸통 가운데에 두고, 탄 가운데에 서 본다. 기본 상자에는 겹치지만 시트 상자에는 겹치지 않아 맞지 않는다
    FireStep(world, order);
    if (world.EnemyShots().size() != 1) {
        reason = "검사 배치가 틀렸다: 탄이 나가지 않았다";
        return false;
    }
    const loomzero::EnemyShot shot = world.EnemyShots().front();
    const int hp = player.hp;
    world.TeleportPlayer(shot.x, kFloorTop - body.h * 0.5f);
    world.Step(Hold(0));
    // 시트 상자가 꺼진 프레임의 기본 피격 상자(PlayerHurtBox 의 튜닝 규칙)
    const auto defaultBox = [&body]() {
        const float gap = std::clamp(kTuning.playerHurtFootGap, 0.0f, body.h);
        const float h = std::clamp(kTuning.playerHurtHeight, 0.0f, body.h - gap);
        return loomzero::HitBox{body.x, Bottom(body) - gap - h * 0.5f, std::clamp(kTuning.playerHurtWidth, 0.0f, body.w), h};
    };
    if (!framework::CircleBoxOverlap(shot, defaultBox()) || framework::CircleBoxOverlap(shot, world.PlayerHurtBox())) {
        reason = "검사 배치가 틀렸다: 탄이 기본 피격 상자에만 겹치는 자리가 아니다";
        return false;
    }
    if (player.hp != hp || world.EnemyShots().size() != 1) {
        reason = "서 있을 때 시트 피격 상자 밖(기본 상자 안)의 적 탄에 맞았다";
        return false;
    }
    // 탄 왼쪽에서 달려오면 피격 상자가 꺼진 달리기 프레임의 기본 상자로 맞는다
    world.TeleportPlayer(shot.x - 2.0f * kTileSize, kFloorTop - body.h * 0.5f);
    bool hit = false;
    for (int t = 0; t < kTickLimit && !hit && Left(body) < shot.x; ++t) {
        world.Step(Hold(1));
        hit = player.hp < hp;
        if (!hit && player.anim.animator.Current() == "run" && !SameBox(world.PlayerHurtBox(), defaultBox())) {
            reason = "피격 상자가 꺼진 달리기 프레임의 피격 판정이 기본 상자가 아니다";
            return false;
        }
    }
    if (!hit) {
        reason = "피격 상자가 꺼진 달리기 프레임에서 기본 상자에 겹친 적 탄에 맞지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

template <typename Box>
bool CheckNewSpark(const loomzero::World& world, const Box& target, loomzero::HitSparkKind kind, int facing, const char* what,
                   std::string& reason);

// 늘 플레이어 쪽을 보는 잡몹(그림 뒤집기 시험용). 접촉 피해가 없고 쓰러지지 않는다
constexpr std::string_view kFacingWalkerScript = R"(
script Walker
{
    initial state Idle
    {
        enter
        {
            SetHp(100000);
        }

        update
        {
            FacePlayer();
        }
    }
}
)";

// 잡몹 시트의 피격 상자(hurtbox)가 켜진 프레임에서는 플레이어 샷과 베기가 몸통이 아니라 그 상자로 맞힌다. 이 시험은 몸통 아래쪽만 덮는
// 상자를 모든 프레임에 켜서, 몸통 위쪽을 지나는 샷은 맞히지 않고 베기는 상자와 겹친 자리에 불꽃을 남기며 맞힌다.
// 플레이어 반대쪽 끝에만 있는 상자는 몸통에 닿는 베기에도 맞지 않는다
bool RunMobHurtSliceTest(std::string& reason) {
    const HurtSlice slice{0, 10, 12, 6};
    const std::vector<SheetEdit> edits = {
        {"Walker.json", "\"slices\": [", "\"slices\": [" + HurtSliceJson(slice)},
        {"Walker.json", "\"blendMode\": \"normal\" }", "\"blendMode\": \"normal\", \"cels\": [" + HurtEventCels({0, 1}) + "] }"},
    };
    {
        loomzero::World world;
        if (!MakeSlashWorld(world, kShotRoom, reason, kFacingWalkerScript) || !LoadEditedSheets(world, edits, reason)) {
            return false;
        }
        const framework::SpriteAnimSet* set = SheetNamed(world, "Walker");
        if (set == nullptr || !StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
            reason = "검사 배치가 틀렸다: 잡몹 시트가 없거나 바닥에 서지 않았거나 잡몹이 하나 나오지 않았다";
            return false;
        }
        const loomzero::Mob& mob = *world.Mobs().begin();
        // 플레이어가 왼쪽에 있으면 잡몹이 왼쪽을 보아 그림이 뒤집힌다
        for (const bool flip : {false, true}) {
            world.TeleportPlayer(mob.body.x + (flip ? -3.0f : 3.0f) * kTileSize, world.PlayerState().body.y);
            world.Step(Hold(0));
            world.Step(Hold(0));
            if (world.MobDrawnFlipped(mob) != flip || !SameBox(world.MobHurtBox(mob), SliceInWorld(*set, slice, mob.body, flip))) {
                reason = std::string("잡몹 피격 판정이 그림과 같이 놓인 시트 피격 상자가 아니다: ") + (flip ? "뒤집힘" : "그대로");
                return false;
            }
        }
        world.TeleportPlayer(Left(mob.body) - 3.0f * kTileSize, world.PlayerState().body.y);
        world.Step(Hold(1));
        const int hp = FirstMobHp(world);
        world.Step(PressShot());
        int overBody = 0;
        for (int t = 0; t < kTickLimit && !world.Shots().empty(); ++t) {
            world.Step(Hold(0));
            for (const loomzero::Shot& shot : world.Shots()) {
                if (framework::CircleBoxOverlap(shot, mob.body)) {
                    overBody += framework::CircleBoxOverlap(shot, world.MobHurtBox(mob)) ? -1000 : 1;
                }
            }
        }
        if (overBody <= 0) {
            reason = "검사 배치가 틀렸다: 샷이 피격 상자에 겹치지 않고 몸통을 지나는 틱이 없었다";
            return false;
        }
        if (FirstMobHp(world) != hp || !world.HitSparks().empty()) {
            reason = "몸통에만 겹치고 시트 피격 상자에 겹치지 않은 샷이 잡몹을 맞혔다";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    // 베기가 몸통에만 닿는다: 상자를 시트 왼쪽 끝에 두면 플레이어(왼쪽) 쪽을 보는 잡몹은 그림이 뒤집혀 상자가 먼 쪽 끝에 온다
    {
        const HurtSlice farSlice{0, 0, 3, 16};
        loomzero::World world;
        if (!MakeSlashWorld(world, kSlashRoom, reason, kFacingWalkerScript) ||
            !LoadEditedSheets(world,
                              {{"Walker.json", "\"slices\": [", "\"slices\": [" + HurtSliceJson(farSlice)},
                               {"Walker.json", "\"blendMode\": \"normal\" }",
                                "\"blendMode\": \"normal\", \"cels\": [" + HurtEventCels({0, 1}) + "] }"}},
                              reason)) {
            return false;
        }
        if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
            reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 잡몹이 하나 나오지 않았다";
            return false;
        }
        world.Step(Hold(0));
        const loomzero::Mob& mob = *world.Mobs().begin();
        const int hp = FirstMobHp(world);
        world.Step(PressAttack());
        int bodyOnly = 0;
        for (int t = 0; t < kTickLimit && world.IsSwinging(); ++t) {
            loomzero::HitBox attack;
            if (world.PlayerAttackBox(attack) && BoxesOverlap(attack, mob.body)) {
                bodyOnly += BoxesOverlap(attack, world.MobHurtBox(mob)) ? -1000 : 1;
            }
            world.Step(Hold(0));
        }
        if (bodyOnly <= 0) {
            reason = "검사 배치가 틀렸다: 베기 상자가 피격 상자에 겹치지 않고 몸통에 닿는 틱이 없었다";
            return false;
        }
        if (FirstMobHp(world) != hp || !world.HitSparks().empty()) {
            reason = "몸통에만 닿고 시트 피격 상자에 닿지 않은 베기가 잡몹을 맞혔다";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    // 베기: 1타가 맞힌 틱에 불꽃이 베기 상자와 피격 상자가 겹친 자리(피격 상자 안)에 생긴다
    loomzero::World world;
    if (!MakeSlashWorld(world, kSlashRoom, reason) || !LoadEditedSheets(world, edits, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 잡몹이 하나 나오지 않았다";
        return false;
    }
    const loomzero::Mob& mob = *world.Mobs().begin();
    const int hp = FirstMobHp(world);
    world.Step(PressAttack());
    for (int t = 0; t < kTickLimit && FirstMobHp(world) == hp && world.IsSwinging(); ++t) {
        world.Step(Hold(0));
    }
    loomzero::HitBox attack;
    const loomzero::HitBox hurt = world.MobHurtBox(mob);
    if (FirstMobHp(world) == hp || !world.PlayerAttackBox(attack)) {
        reason = "시트 피격 상자에 겹친 베기가 잡몹을 맞히지 않았다";
        return false;
    }
    if (!CheckNewSpark(world, hurt, loomzero::HitSparkKind::Saber, world.PlayerState().body.facing, "피격 상자를 벤 세이버", reason)) {
        return false;
    }
    const float midY = (std::max(Top(attack), Top(hurt)) + std::min(Bottom(attack), Bottom(hurt))) * 0.5f;
    if (std::fabs(world.HitSparks().back().y - midY) > kEps) {
        reason = "세이버 불꽃이 베기 상자와 피격 상자가 겹친 사각형 가운데 높이에 생기지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 플레이어 오른쪽 바닥에 포대 하나. 시작점에서는 포대가 여는 거리 밖이다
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

// kTurretRoom 에 더해, 바닥 포대에서 뒤쪽 위로 튕긴 샷이 지나는 자리의 원웨이 발판 위에 포대 하나를 더 둔다. 둘 다 여는 거리 밖이다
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

// kTurretRoom 의 포대 왼쪽에 벽을 세운다. 벽 왼쪽 8칸 자리는 여는 거리 안이지만 벽에 가리고, 포대 오른쪽은 트여 있다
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

// 적 탄(원)이 고체 타일과 겹친 채 남아 있지 않은지(지워졌어야 한다). 칸마다 원 가운데에서 가장 가까운 점까지 거리를 본다
bool EnemyShotsClearOfWalls(const loomzero::World& world) {
    const loomzero::Room& room = world.CurrentRoom();
    for (const loomzero::EnemyShot& shot : world.EnemyShots()) {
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

// 막는 동안의 포대는 샷을 피해 없이 튕겨 낸다
bool RunGuardDeflectsShotTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kDeflectRoom, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 2) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 포대가 둘 나오지 않았다";
        return false;
    }
    // 스폰 순서는 방 텍스트 위 줄부터다. 둘째가 바닥 포대다
    auto it = world.Mobs().begin();
    const loomzero::Mob& upper = *it;
    const loomzero::Mob& turret = *++it;
    const int hp0 = turret.hp;
    const int upperHp0 = upper.hp;
    if (!turret.guarded || !upper.guarded) {
        reason = "멀리 있는 플레이어를 두고 포대가 막고 있지 않다";
        return false;
    }
    world.Step(PressShot());
    const loomzero::Shot* shot = world.Shots().empty() ? nullptr : &world.Shots().front();
    for (int t = 0; t < kTickLimit && shot && !shot->deflected; ++t) {
        world.Step(Hold(0));
        shot = world.Shots().empty() ? nullptr : &world.Shots().front();
    }
    if (!shot || shot->vx >= 0.0f || shot->vy >= 0.0f || std::fabs(shot->vx) != std::fabs(shot->vy) || turret.hp != hp0 ||
        turret.flashTicks != 0) {
        reason = "막는 포대에 맞은 샷이 피해 없이 같은 크기로 뒤쪽 위로 튕겨 나가지 않았다";
        return false;
    }
    // 튕긴 샷은 길에 있는 다른 포대를 지나가며 다시 튕기거나 맞히지 않고, 벽이나 화면 밖에서 사라진다
    bool crossedUpper = false;
    for (int t = 0; t < kTickLimit && !world.Shots().empty(); ++t) {
        world.Step(Hold(0));
        if (world.Shots().empty()) {
            break;
        }
        const loomzero::Shot& s = world.Shots().front();
        crossedUpper = crossedUpper || framework::CircleBoxOverlap(s, upper.body);
        if (s.vx >= 0.0f) {
            reason = "튕긴 샷이 다른 포대에 다시 튕겼다";
            return false;
        }
    }
    if (!crossedUpper) {
        reason = "검사가 의미 없다: 튕긴 샷이 위쪽 포대를 지나지 않았다";
        return false;
    }
    if (!world.Shots().empty() || turret.hp != hp0 || upper.hp != upperHp0) {
        reason = "튕긴 샷이 사라지지 않았거나 포대를 맞혔다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 막는 잡몹은 베기를 막지 못한다. 막는 잡몹을 베면 베기 피해만큼 체력이 준다
constexpr std::string_view kGuardedWalkerScript = R"(
script Walker
{
    initial state Idle
    {
        enter
        {
            SetHp(100000);
            SetGuard(true);
        }
    }
}
)";

bool RunSaberIgnoresGuardTest(std::string& reason) {
    loomzero::World world;
    if (!MakeSlashWorld(world, kSlashRoom, reason, kGuardedWalkerScript)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1 || world.PlayerState().body.facing != 1 ||
        !(*world.Mobs().begin()).guarded) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 막는 잡몹이 하나 나오지 않았거나 잡몹 쪽을 보지 않는다";
        return false;
    }
    return CheckSingleSlash(world, reason) && NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 플레이어가 가까이 가면 포대가 열고 플레이어 쪽으로 탄을 쏜다. 맞힌 탄은 사라지고 체력이 탄 피해만큼 준다. 탄은 벽에서 사라진다
bool RunTurretFiresAtPlayerTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kTurretRoom, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 포대가 하나 나오지 않았다";
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
    }
    if (!world.EnemyShots().empty()) {
        reason = "멀리 있는 플레이어에게 포대가 쏘았다";
        return false;
    }
    PlacePlayer(world, 8.0f * kTileSize, kFloorTop - kTuning.playerHeight);
    for (int t = 0; t < kTickLimit && world.EnemyShots().empty(); ++t) {
        world.Step(Hold(0));
    }
    if (world.EnemyShots().empty() || (*world.Mobs().begin()).guarded) {
        reason = "가까이 간 플레이어에게 포대가 열고 쏘지 않았다";
        return false;
    }
    for (const loomzero::EnemyShot& shot : world.EnemyShots()) {
        if (shot.vx >= 0.0f) {
            reason = "포대 탄이 왼쪽의 플레이어 쪽으로 가지 않는다";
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
        reason = "포대 탄이 플레이어를 맞히지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 여는 거리 안이라도 벽에 가린 플레이어에게는 포대가 열지 않고, 트인 쪽으로 가면 열고 쏜다
bool RunTurretNeedsSightTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kTurretWallRoom, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 포대가 하나 나오지 않았다";
        return false;
    }
    const loomzero::Mob& turret = *world.Mobs().begin();
    PlacePlayer(world, 8.0f * kTileSize, kFloorTop - kTuning.playerHeight);
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
        if (!turret.guarded || !world.EnemyShots().empty()) {
            reason = "벽에 가린 플레이어에게 포대가 열었다";
            return false;
        }
    }
    PlacePlayer(world, 16.0f * kTileSize, kFloorTop - kTuning.playerHeight);
    for (int t = 0; t < kTickLimit && world.EnemyShots().empty(); ++t) {
        world.Step(Hold(0));
    }
    if (world.EnemyShots().empty()) {
        reason = "트인 쪽의 플레이어에게 포대가 열고 쏘지 않았다";
        return false;
    }
    for (const loomzero::EnemyShot& shot : world.EnemyShots()) {
        if (shot.vx <= 0.0f) {
            reason = "포대 탄이 오른쪽의 플레이어 쪽으로 가지 않는다";
            return false;
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 포대는 막기를 풀며 open 을 틀고, 태그가 끝난 다음 틱에 탄을 쏜다. 그 틱 끝에 상태로 고른 태그(열림 idle)로 돌아간다.
// 늘 플레이어 쪽을 보고 그려지고, 다른 잡몹은 바라보는 쪽으로 그려진다
bool RunTurretOpenAnimTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kTurretRoom, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 포대가 하나 나오지 않았다";
        return false;
    }
    const loomzero::Mob& turret = *world.Mobs().begin();
    const framework::SpriteAnimator& anim = turret.anim.animator;
    const int openTicks = anim.Set() != nullptr ? ScriptedPlayTicks(*anim.Set(), "open") : -1;
    if (openTicks < 1 || anim.Current() != "guard") {
        reason = "검사 배치가 틀렸다: 포대가 닫혀 있지 않거나 open 이 앞으로 도는 태그가 아니다";
        return false;
    }
    if (world.MobDrawnFlipped(turret) != (world.PlayerState().body.x < turret.body.x)) {
        reason = "포대 그림이 플레이어 쪽을 보지 않는다";
        return false;
    }
    PlacePlayer(world, 16.0f * kTileSize, kFloorTop - kTuning.playerHeight);
    world.Step(Hold(0));
    if (world.MobDrawnFlipped(turret) != (world.PlayerState().body.x < turret.body.x)) {
        reason = "플레이어가 반대쪽에 서도 포대 그림이 플레이어 쪽을 보지 않는다";
        return false;
    }
    PlacePlayer(world, 8.0f * kTileSize, kFloorTop - kTuning.playerHeight);
    for (int t = 0; t < kTickLimit && anim.Current() != "open"; ++t) {
        world.Step(Hold(0));
    }
    if (anim.Current() != "open" || turret.guarded || !world.EnemyShots().empty()) {
        reason = "가까이 간 플레이어에게 포대가 막기를 풀며 open 을 틀지 않았다";
        return false;
    }
    int waited = 0;
    for (; waited < kTickLimit && world.EnemyShots().empty(); ++waited) {
        world.Step(Hold(0));
    }
    if (waited != openTicks + 1) {
        reason = "포대가 open 을 튼 뒤 " + std::to_string(waited) + " 틱 만에 쏘았다(기대 " + std::to_string(openTicks + 1) + ")";
        return false;
    }
    if (anim.Current() != "idle" || turret.anim.scripted != loomzero::AnimOverride::None) {
        reason = "쏜 뒤 포대가 상태로 고른 idle 로 돌아가지 않았다: " + std::string(anim.Current());
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// --- 보스 틀 -----------------------------------------------------------------------------------------------

// 살아 있는 보스의 칸 인덱스. 없으면 -1
int BossIndex(const loomzero::World& world) {
    for (size_t i = 0; i < world.Mobs().Size(); ++i) {
        if (world.Mobs().IsLive(i) && world.Mobs()[i].boss) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

// 실제 Player 스크립트에 bossScript 를 Boss 로 붙인 모듈로 rooms 와 시트를 띄운다. 나머지 스폰 스크립트는 빈 것이다
bool MakeBossModuleWorld(loomzero::World& world, const std::vector<loomzero::RoomSource>& rooms, std::string_view bossScript,
                         std::string& reason) {
    std::ifstream file(fs::path(LOOM_LOOMZERO_DIR) / "Scripts" / "Player.loom", std::ios::binary);
    if (!file) {
        reason = "Player.loom 을 열지 못했다";
        return false;
    }
    std::string module((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    module += bossScript;
    module += kDummyWalkerScript;
    module += kDummyTurretScript;
    module += kDummyPracticeScript;
    std::string err;
    if (!world.LoadSource(module, err) || !world.LoadRooms(rooms, err) || !world.LoadSprites(LoomZeroAssets(), err)) {
        reason = err;
        return false;
    }
    return true;
}

// 가만히 서서 닿으면 플레이어를 한 번에 쓰러뜨리는 보스. 체력은 시험 중 쓰러지지 않을 만큼 크게 잡은 자리 잡기 값이다
std::string LethalBossScript() {
    return "\nscript Boss\n{\n    initial state Idle\n    {\n        enter\n        {\n            SetHp(100000);\n"
           "            SetContactDamage(" + std::to_string(kTuning.playerMaxHp) + ");\n        }\n    }\n}\n";
}

// 전환이 끝날 때까지 돌린다
void FinishTransition(loomzero::World& world) {
    for (int t = 0; t < kTickLimit && Phase(world) != loomzero::TransitionPhase::None; ++t) {
        world.Step(Hold(0));
    }
}

// 보스 방에 들어오면 보스가 나오고 문이 잠긴다. 쓰러뜨리면 문이 열리고, 다시 들어오거나 다시 시작해도 보스가 나오지 않는다. Reset 은 처음으로 돌린다
bool RunBossRoomLockTest(std::string& reason) {
    loomzero::World world;
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) || !world.LoadRooms(BossRooms(), err)) {
        reason = err;
        return false;
    }
    // 왼쪽 문 바로 안쪽 바닥에 선 몸통의 가운데
    const float doorX = framework::CenterFromMinEdge(static_cast<float>(kTileSize), kTuning.playerWidth);
    const float standY = kFloorTop - kTuning.playerHeight * 0.5f;
    world.WarpTo(kArenaIndex, doorX, standY);
    if (BossIndex(world) < 0 || !world.DoorsLocked() || world.FindBoss() == nullptr) {
        reason = "보스 방에 들어왔는데 보스가 나오지 않았거나 문이 잠기지 않았다";
        return false;
    }
    for (int t = 0; t < kStayTicks; ++t) {
        world.TeleportPlayer(doorX, standY);
        world.Step(Hold(-1));
        if (Phase(world) != loomzero::TransitionPhase::None) {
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
    // 몸통 가운데와 네 귀퉁이에 폭발이 남는다
    if (BossIndex(world) >= 0 || world.FindBoss() != nullptr || !world.BossDefeated(kArenaIndex) || world.DoorsLocked() ||
        !world.EnemyShots().empty() || world.Explosions().size() < 5) {
        reason = "보스를 쓰러뜨렸는데 처치가 적히지 않았거나 문이 그대로 잠겼거나 적 탄이 남았거나 폭발이 모자라다";
        return false;
    }
    world.TeleportPlayer(doorX, standY);
    if (!StepUntilTransition(world, -1)) {
        reason = "보스를 쓰러뜨린 뒤 문으로 나가지 못했다";
        return false;
    }
    FinishTransition(world);
    if (world.CurrentRoom().name != "Start" || !StepUntilTransition(world, 1)) {
        reason = "시작 방으로 나갔다가 보스 방으로 돌아가지 못했다";
        return false;
    }
    FinishTransition(world);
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

// 보스 방에서 쓰러지면 그 방 입구(문으로 들어온 자리)에서 다시 시작하고, 보스는 처음 체력으로 다시 나온다. 문은 계속 잠겨 있다
bool RunBossRespawnTest(std::string& reason) {
    const NoHurtHitstop noHitstop;
    loomzero::World world;
    if (!MakeBossModuleWorld(world, BossRooms(), LethalBossScript(), reason)) {
        return false;
    }
    if (!StepUntilTransition(world, 1)) {
        reason = "검사 배치가 틀렸다: 오른쪽 문으로 전환이 시작되지 않았다";
        return false;
    }
    FinishTransition(world);
    const loomzero::Player& player = world.PlayerState();
    const float entryX = player.body.x;
    const float entryY = player.body.y;
    if (world.CurrentRoom().name != "Arena" || BossIndex(world) < 0 || !world.DoorsLocked()) {
        reason = "검사 배치가 틀렸다: 보스 방으로 들어오지 못했거나 보스가 나오지 않았다";
        return false;
    }
    world.Step(Hold(0));
    const size_t index = static_cast<size_t>(BossIndex(world));
    const int fullHp = world.Mobs()[index].hp;
    if (fullHp != world.Mobs()[index].maxHp || fullHp < 2) {
        reason = "검사 배치가 틀렸다: SetHp 가 체력과 최대 체력을 함께 정하지 않았거나 체력이 너무 적다";
        return false;
    }
    world.DamageMob(index, 1);
    if (world.Mobs()[index].hp != fullHp - 1 || world.Mobs()[index].maxHp != fullHp) {
        reason = "맞은 보스의 체력이 줄지 않았거나 최대 체력이 바뀌었다";
        return false;
    }
    // 보스 몸통 위에 서서 쓰러진다
    PlacePlayer(world, Left(world.Mobs()[index].body), kFloorTop - player.body.h);
    world.Step(Hold(0));
    if (player.deadTicks != kTuning.respawnTicks) {
        reason = "검사 배치가 틀렸다: 보스에 닿았는데 플레이어가 쓰러지지 않았다";
        return false;
    }
    for (int t = 0; t < kTuning.respawnTicks; ++t) {
        world.Step(Hold(0));
    }
    // 다시 나온 보스의 체력은 스크립트가 다음 틱에 정한다
    world.Step(Hold(0));
    const int again = BossIndex(world);
    if (player.deadTicks != 0 || world.CurrentRoom().name != "Arena" || std::fabs(player.body.x - entryX) > kEps ||
        std::fabs(player.body.y - entryY) > kEps) {
        reason = "보스 방 입구에서 다시 시작하지 않았다";
        return false;
    }
    if (again < 0 || world.Mobs()[static_cast<size_t>(again)].hp != fullHp || world.BossDefeated(kArenaIndex) || !world.DoorsLocked()) {
        reason = "다시 시작한 뒤 보스가 처음 체력으로 나오지 않았거나 문이 열렸다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 60칸 너비 방. 보스와 Walker 가 첫 화면 오른쪽 끝 쪽에 있다. 플레이어는 왼쪽 바닥에서 시작한다
constexpr std::string_view kWideBossRoom =
    "############################################################\n"
    "#..........................................................#\n"
    "#..........................................................#\n"
    "#..........................................................#\n"
    "#..........................................................#\n"
    "#..........................................................#\n"
    "#..........................................................#\n"
    "#..........................................................#\n"
    "#.P.......B..w.............................................#\n"
    "############################################################\n";

// 20x30 방. 플레이어·보스·Walker 가 바닥 가까이 있고 위로 올라가면 화면이 위로 옮겨 간다
std::string TallBossRoom() {
    std::string room(20, '#');
    room += '\n';
    for (int row = 1; row < 29; ++row) {
        std::string line = "#..................#\n";
        if (row == 28) {
            line = "#.P.......B..w.....#\n";
        }
        room += line;
    }
    room += std::string(20, '#') + "\n";
    return room;
}

// 보스는 카메라 범위(가로·세로)를 벗어나도 지워지지 않는다. 같은 자리의 Walker 는 지워진다
bool RunBossNotCulledTest(std::string& reason) {
    struct Layout {
        const char* what;
        std::string room;
        bool vertical;
    };
    const std::vector<Layout> layouts = {{"가로", std::string(kWideBossRoom), false}, {"세로", TallBossRoom(), true}};
    for (const Layout& layout : layouts) {
        loomzero::World world;
        if (!MakeBossModuleWorld(world, {{"test", layout.room}}, LethalBossScript(), reason)) {
            return false;
        }
        for (int t = 0; t < 3; ++t) {
            world.Step(Hold(0));
        }
        if (BossIndex(world) < 0 || LiveMobs(world) != 2) {
            reason = std::string("검사 배치가 틀렸다(") + layout.what + "): 보스와 Walker 가 둘 다 나오지 않았다";
            return false;
        }
        // 플레이어를 멀리 옮기면 카메라가 따라가 둘 다 범위 밖으로 나간다
        const loomzero::Room& room = world.CurrentRoom();
        const float farLeft = layout.vertical ? 2.0f * kTileSize : room.PixelWidth() - 4.0f * kTileSize;
        const float farTop = layout.vertical ? 2.0f * kTileSize : kFloorTop - kTuning.playerHeight;
        PlacePlayer(world, farLeft, farTop);
        for (int t = 0; t < 3; ++t) {
            world.TeleportPlayer(world.PlayerState().body.x, world.PlayerState().body.y);
            world.Step(Hold(0));
        }
        const loomzero::Mob* boss = world.FindBoss();
        if (boss == nullptr) {
            reason = std::string("범위 밖으로 나간 보스가 지워졌다(") + layout.what + ")";
            return false;
        }
        const bool outside = layout.vertical
                                 ? Top(boss->body) > static_cast<float>(world.CameraY() + loomzero::kViewHeight) + kTuning.cullMarginY
                                 : Right(boss->body) < static_cast<float>(world.CameraX()) - kTuning.cullMargin;
        if (!outside) {
            reason = std::string("검사 배치가 틀렸다(") + layout.what + "): 보스가 카메라 범위 안에 있다";
            return false;
        }
        if (LiveMobs(world) != 1) {
            reason = std::string("범위 밖으로 나간 Walker 가 지워지지 않았다(") + layout.what + ")";
            return false;
        }
    }
    return true;
}

// 보스 스폰은 방마다 하나까지다. 보스 방의 바닥 줄에는 구덩이(빈칸)를 둘 수 없다. 방 텍스트와 LDtk 레벨이 같은 검사를 거친다
bool RunBossRoomRulesTest(std::string& reason) {
    loomzero::Room room;
    std::string err;
    if (!loomzero::ParseRoom("x", kBossArena, room, err) || room.bossSpawn < 0 ||
        !room.spawns[static_cast<size_t>(room.bossSpawn)].boss || room.spawns[static_cast<size_t>(room.bossSpawn)].script != "Boss") {
        reason = "보스 스폰을 읽지 못했다: " + err;
        return false;
    }
    if (!loomzero::ParseRoom("x", kPatrolRoom, room, err) || room.bossSpawn != -1) {
        reason = "보스가 없는 방의 bossSpawn 이 -1 이 아니다";
        return false;
    }
    std::string twoBosses(kBossArena);
    twoBosses[twoBosses.find('.')] = 'B';
    if (loomzero::ParseRoom("x", twoBosses, room, err) || err.find("보스") == std::string::npos) {
        reason = "보스 둘을 받아들였거나 오류에 보스가 없다: " + err;
        return false;
    }
    // 바닥 줄 한 칸을 비우면 구덩이다. 보스 없는 방은 받아들인다
    std::string pitBoss(kBossArena);
    const size_t floorStart = pitBoss.rfind("####################");
    pitBoss[floorStart + 5] = '.';
    if (loomzero::ParseRoom("x", pitBoss, room, err) || err.find("구덩이") == std::string::npos) {
        reason = "구덩이가 있는 보스 방을 받아들였거나 오류에 구덩이가 없다: " + err;
        return false;
    }
    std::string pitNoBoss(kBossArena);
    pitNoBoss[pitNoBoss.find('B')] = '.';
    pitNoBoss[pitNoBoss.rfind("####################") + 5] = '.';
    if (!loomzero::ParseRoom("x", pitNoBoss, room, err)) {
        reason = "보스가 없는 방의 구덩이를 받아들이지 않았다: " + err;
        return false;
    }
    // 바닥 줄의 원웨이 칸은 구덩이가 아니다
    std::string floorKinds(kBossArena);
    floorKinds[floorKinds.rfind("####################") + 5] = '=';
    if (!loomzero::ParseRoom("x", floorKinds, room, err)) {
        reason = "바닥 줄의 원웨이 칸을 구덩이로 보았다: " + err;
        return false;
    }
    // LDtk 레벨도 같다
    std::vector<loomzero::Room> rooms;
    const LdtkLevel pit = LdtkLevelFromText("Pit", pitBoss);
    if (loomzero::AppendLdtkRooms("test.ldtk", LdtkProjectJson({pit}), rooms, err) || err.find("구덩이") == std::string::npos) {
        reason = "LDtk 의 구덩이가 있는 보스 방을 받아들였거나 오류에 구덩이가 없다: " + err;
        return false;
    }
    return true;
}

// 프로젝트 방 묶음: 임시 보스 방 Boss 는 Stage3 오른쪽 문에서 들어가고, 보스는 그 방에 하나뿐이다
bool RunBossRoomProjectTest(std::string& reason) {
    loomzero::World world;
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) ||
        !world.LoadRoomDirectory(fs::path(LOOM_LOOMZERO_DIR) / "Rooms", err)) {
        reason = err;
        return false;
    }
    const loomzero::Room* boss = FindRoom(world, "Boss");
    const loomzero::Room* stage3 = FindRoom(world, "Stage3");
    if (boss == nullptr || stage3 == nullptr) {
        reason = "Boss 나 Stage3 방이 없다";
        return false;
    }
    const loomzero::Door* back = boss->DoorOn(-1);
    const loomzero::Door* forward = stage3->DoorOn(1);
    if (back == nullptr || forward == nullptr || back->target != "Stage3" || forward->target != "Boss") {
        reason = "Boss 왼쪽 문과 Stage3 오른쪽 문이 서로 이어지지 않는다";
        return false;
    }
    if (boss->bossSpawn < 0 || stage3->bossSpawn != -1) {
        reason = "보스 스폰이 Boss 방에만 있어야 한다";
        return false;
    }
    int bossRooms = 0;
    for (const loomzero::Room& room : world.Rooms()) {
        bossRooms += room.bossSpawn >= 0 ? 1 : 0;
    }
    if (bossRooms != 1) {
        reason = "보스 방이 하나가 아니다";
        return false;
    }
    return true;
}

// 호스트 함수: SetSize 는 발 가운데를 두고 크기를 바꾼다. SetHp 는 최대 체력도 정하고 Hp·MaxHp 로 읽는다. FacePlayer 는 플레이어 쪽을 보게 한다.
// Hop 은 서 있을 때만 뛰고(참), 공중에서는 거짓을 돌려준다
constexpr float kHostBossWidth = 24.0f;
constexpr float kHostBossHeight = 28.0f;
constexpr int kHostBossHp = 7;
constexpr float kHostHopSpeed = 120.0f;

bool RunBossHostFunctionsTest(std::string& reason) {
    const std::string script =
        "\nscript Boss\n{\n    initial state Run\n    {\n        enter\n        {\n"
        "            SetSize(" + std::to_string(kHostBossWidth) + ", " + std::to_string(kHostBossHeight) + ");\n"
        "            SetHp(" + std::to_string(kHostBossHp) + ");\n"
        "            wait until IsGrounded();\n"
        "            if (Hop(" + std::to_string(kHostHopSpeed) + ")) { SetContactDamage(1); }\n"
        "            if (!Hop(" + std::to_string(kHostHopSpeed) + ")) { SetGuard(true); }\n"
        "            wait until IsGrounded();\n"
        "            while (true)\n            {\n"
        "                FacePlayer();\n"
        "                if (self.Hp < self.MaxHp) { SetContactDamage(2); }\n"
        "                wait 0.1s;\n            }\n        }\n    }\n}\n";
    loomzero::World world;
    if (!MakeBossModuleWorld(world, {{"test", std::string(kWideBossRoom)}}, script, reason)) {
        return false;
    }
    world.Step(Hold(0));
    if (BossIndex(world) < 0) {
        reason = "검사 배치가 틀렸다: 보스가 나오지 않았다";
        return false;
    }
    const size_t index = static_cast<size_t>(BossIndex(world));
    const loomzero::Mob& boss = world.Mobs()[index];
    const float spawnX = boss.body.x;
    // 서 있게 된 틱에 첫 Hop 이 나간다
    for (int t = 0; t < kTickLimit && boss.contactDamage != 1; ++t) {
        world.Step(Hold(0));
    }
    if (boss.body.w != kHostBossWidth || boss.body.h != kHostBossHeight || boss.hp != kHostBossHp || boss.maxHp != kHostBossHp) {
        reason = "SetSize·SetHp 가 크기와 체력·최대 체력을 정하지 않았다";
        return false;
    }
    // 첫 Hop 은 뛰고(contactDamage 1), 같은 틱의 둘째 Hop 은 공중이라 거짓이다(guarded)
    if (boss.contactDamage != 1 || !boss.guarded || boss.body.grounded) {
        reason = "서 있을 때 Hop 이 참이 아니었거나 공중에서 Hop 이 거짓이 아니었다";
        return false;
    }
    // 올랐다가 착지하면 발이 처음 바닥 그대로다(SetSize 가 발 가운데를 지켰다)
    bool rose = false;
    for (int t = 0; t < kTickLimit && !(rose && boss.body.grounded); ++t) {
        world.Step(Hold(0));
        rose = rose || Bottom(boss.body) < kFloorTop - 1.0f;
    }
    if (!rose || std::fabs(Bottom(boss.body) - kFloorTop) > kEps || std::fabs(boss.body.x - spawnX) > kEps) {
        reason = "Hop 으로 오르지 않았거나 SetSize 뒤 발·가운데가 바뀌었다";
        return false;
    }
    // FacePlayer: 플레이어가 왼쪽이면 왼쪽, 오른쪽으로 옮기면 오른쪽을 본다
    for (int t = 0; t < kStayTicks && boss.body.facing != -1; ++t) {
        world.Step(Hold(0));
    }
    PlacePlayer(world, Right(boss.body) + 2.0f * kTileSize, kFloorTop - world.PlayerState().body.h);
    for (int t = 0; t < kStayTicks && boss.body.facing != 1; ++t) {
        world.Step(Hold(0));
    }
    if (boss.body.facing != 1) {
        reason = "FacePlayer 가 오른쪽 플레이어 쪽을 보게 하지 않았다";
        return false;
    }
    // Hp < MaxHp 를 스크립트가 본다
    world.DamageMob(index, 1);
    for (int t = 0; t < kStayTicks && boss.contactDamage != 2; ++t) {
        world.Step(Hold(0));
    }
    if (boss.contactDamage != 2 || boss.maxHp != kHostBossHp) {
        reason = "스크립트가 Hp < MaxHp 를 보지 못했다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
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

// 보스는 체력이 절반 이하가 되는 다음 틱에 하던 일을 끊고 몸부림(막기)에 들어갔다가 2페이즈로 간다. 2페이즈에서는 다시 막지 않는다
bool RunBossPhaseWatchTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kBossPhaseRoom, reason)) {
        return false;
    }
    if (BossIndex(world) < 0) {
        reason = "검사 배치가 틀렸다: 보스가 나오지 않았다";
        return false;
    }
    // 등장 연출이 끝나고 1페이즈 행동(걷기)을 시작할 때까지 돌린다
    const loomzero::Mob* boss = nullptr;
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

// --- 타격감: 히트스톱·화면 흔들림 ---------------------------------------------------------------------------------

// 플레이어 몸통의 위치·속도가 같은지
bool SameBody(const loomzero::Body& a, const loomzero::Body& b) {
    return std::fabs(a.x - b.x) <= kEps && std::fabs(a.y - b.y) <= kEps && std::fabs(a.vx - b.vx) <= kEps &&
           std::fabs(a.vy - b.vy) <= kEps;
}

// 화면 흔들림이 세기 px, 남은 틱 ticks 로 막 시작했는지
bool ShakeStarted(const framework::ScreenShake& shake, float px, int ticks) {
    return shake.ticks == ticks && shake.totalTicks == ticks && std::fabs(shake.magnitude - px) <= kEps;
}

// 잡몹에 부딪힌 틱부터 hurtHitstopTicks 틱 동안 플레이어·잡몹이 멈추고 무적·밀림 틱도 줄지 않는다. 중간 흔들림은 맞은 틱에 걸려
// 그동안에도 틱마다 줄어든다. 히트스톱이 끝난 첫 틱에 밀림이 시작된다
bool RunHurtHitstopTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kShotRoom, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1 || kTuning.hurtHitstopTicks <= 0) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 잡몹이 하나 나오지 않았거나 피격 히트스톱이 꺼져 있다";
        return false;
    }
    bool hit = false;
    for (int t = 0; t < kTickLimit && !hit; ++t) {
        world.Step(Hold(1));
        hit = player.hp != kTuning.playerMaxHp;
    }
    const framework::ScreenShake& shake = world.Shake();
    if (!hit || world.HitstopTicks() != kTuning.hurtHitstopTicks ||
        !ShakeStarted(shake, kTuning.shakeMediumPx, kTuning.shakeMediumTicks)) {
        reason = "맞은 틱에 피격 히트스톱이나 중간 흔들림이 걸리지 않았다";
        return false;
    }
    const loomzero::Body body = player.body;
    const loomzero::Body mobBody = (*world.Mobs().begin()).body;
    for (int t = 1; t <= kTuning.hurtHitstopTicks; ++t) {
        world.Step(Hold(-1));
        if (!SameBody(player.body, body) || !SameBody((*world.Mobs().begin()).body, mobBody)) {
            reason = "히트스톱 중에 플레이어나 잡몹이 움직였다";
            return false;
        }
        if (player.invulnTicks != kTuning.invulnTicks || player.hurtTicks != kTuning.hurtTicks) {
            reason = "히트스톱 중에 무적·밀림 틱이 줄었다";
            return false;
        }
        if (world.HitstopTicks() != kTuning.hurtHitstopTicks - t || shake.ticks != std::max(0, kTuning.shakeMediumTicks - t)) {
            reason = "히트스톱이나 흔들림 남은 틱이 틱마다 하나씩 줄지 않았다";
            return false;
        }
    }
    // 끝난 첫 틱에 무적·밀림 틱이 하나 줄고 hurtKnockSpeed 로 한 틱 물러난다
    world.Step(Hold(1));
    if (player.invulnTicks != kTuning.invulnTicks - 1 || player.hurtTicks != kTuning.hurtTicks - 1 ||
        std::fabs(player.body.x - (body.x - PerTick(kTuning.hurtKnockSpeed))) > kEps) {
        reason = "히트스톱이 끝난 첫 틱에 밀림이 시작되지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 땅 베기가 잡몹을 맞힌 틱부터 saberHitstopTicks + 피해 × saberHitstopPerDamage 틱 동안 베기 애니메이션과 잡몹 번쩍임이 멈추고
// 화면은 흔들리지 않는다. 그동안 누른 공격은 끝난 뒤 이어 베기로 가고, 1타는 히트스톱만큼 늦게 끝난다.
// 차지 베기가 맞히면 같은 식의 히트스톱에 약한 흔들림이 더해진다
bool RunSaberHitstopTest(std::string& reason) {
    loomzero::World world;
    if (!MakeSlashWorld(world, kSlashRoom, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 잡몹이 하나 나오지 않았다";
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const framework::SpriteAnimator& anim = player.anim.animator;
    const int slash1Ticks = ScriptedPlayTicks(*anim.Set(), "slash1");
    std::vector<SlashHit> hits;
    std::vector<std::string> tags;
    StepLogging(world, PressAttack(), hits, tags);
    int ticks = 1;
    for (int t = 0; t < kTickLimit && hits.empty() && world.IsSwinging(); ++t) {
        StepLogging(world, Hold(0), hits, tags);
        ticks++;
    }
    const int stop = kTuning.saberHitstopTicks + player.swing.damage * kTuning.saberHitstopPerDamage;
    if (hits.size() != 1 || player.swing.tag != "slash1" || stop < 2 || slash1Ticks < 1) {
        reason = "검사 배치가 틀렸다: 1타가 잡몹을 맞히지 않았거나 세이버 히트스톱이 두 틱보다 짧다";
        return false;
    }
    if (world.HitstopTicks() != stop || world.Shake().Active()) {
        reason = "1타가 맞힌 틱에 히트스톱이 saberHitstopTicks + 피해 × saberHitstopPerDamage 가 아니거나 화면이 흔들렸다";
        return false;
    }
    // 멈춘 동안 프레임·번쩍임이 그대로다. 첫 틱에 공격을 눌러 둔다
    const int frame = anim.Frame();
    const int flash = (*world.Mobs().begin()).flashTicks;
    for (int t = 0; t < stop; ++t) {
        StepLogging(world, t == 0 ? PressAttack() : Hold(0), hits, tags);
        ticks++;
        if (anim.Frame() != frame || anim.Current() != "slash1" || (*world.Mobs().begin()).flashTicks != flash) {
            reason = "히트스톱 중에 베기 애니메이션이나 잡몹 번쩍임이 움직였다";
            return false;
        }
    }
    int slash2Start = -1;
    for (int t = 0; t < kTickLimit && slash2Start < 0 && ticks <= 2 * (slash1Ticks + stop); ++t) {
        StepLogging(world, Hold(0), hits, tags);
        ticks++;
        slash2Start = player.swing.tag == "slash2" ? ticks : -1;
    }
    if (tags != std::vector<std::string>{"slash1", "slash2"}) {
        reason = "히트스톱 중에 누른 공격이 1타 뒤 slash2 로 이어지지 않았다";
        return false;
    }
    if (slash2Start < slash1Ticks + stop) {
        reason = "1타가 히트스톱만큼 늦게 끝나지 않았다: 2타가 " + std::to_string(slash2Start) + " 틱째에 시작했다";
        return false;
    }
    for (int t = 0; t < kTickLimit && world.IsSwinging(); ++t) {
        world.Step(Hold(0));
    }
    // 차지 베기: 다 모은 채 떼고 맞힌 틱을 찾는다
    world.Step(PressHoldAttack());
    for (int t = 0; t < kTickLimit && (player.saberCharge < 2 || world.IsSwinging()); ++t) {
        world.Step(HoldAttack());
    }
    world.Step(Hold(0));
    if (player.swing.tag != loomzero::kChargeSlashTag) {
        reason = "검사 배치가 틀렸다: 차지 베기가 나가지 않았다";
        return false;
    }
    hits.clear();
    for (int t = 0; t < kTickLimit && hits.empty() && world.IsSwinging(); ++t) {
        StepLogging(world, Hold(0), hits, tags);
    }
    if (hits.size() != 1 || world.HitstopTicks() != kTuning.saberHitstopTicks + player.swing.damage * kTuning.saberHitstopPerDamage ||
        !ShakeStarted(world.Shake(), kTuning.shakeLightPx, kTuning.shakeLightTicks)) {
        reason = "차지 베기가 맞힌 틱에 세이버 히트스톱이나 약한 흔들림이 걸리지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 일반 샷이 맞히면 멈추지도 흔들리지도 않고, 차지샷이 맞히면 chargedShotHitstopTicks 히트스톱과 약한 흔들림이 걸린다.
// 그 히트스톱 중에 점프를 눌렀다 떼면 끝난 첫 틱에 뛰고 다음 틱에 뗀 것으로 쳐서 낮게 뛴다
bool RunShotHitstopTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kShotRoom, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1 || kTuning.chargedShotHitstopTicks < 2) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 잡몹이 하나 나오지 않았거나 차지샷 히트스톱이 두 틱보다 짧다";
        return false;
    }
    const int hp0 = FirstMobHp(world);
    world.Step(PressShot());
    for (int t = 0; t < kTickLimit && FirstMobHp(world) == hp0; ++t) {
        world.Step(Hold(0));
    }
    if (FirstMobHp(world) == hp0) {
        reason = "검사 배치가 틀렸다: 일반 샷이 잡몹을 맞히지 않았다";
        return false;
    }
    if (world.HitstopTicks() != 0 || world.Shake().Active()) {
        reason = "일반 샷이 맞힌 틱에 히트스톱이나 흔들림이 걸렸다";
        return false;
    }
    // 차지샷. 걸어오던 잡몹을 처음 자리로 되돌리고, 모으기 시작할 때 나가는 일반 샷은 반대쪽 벽으로 보낸다
    world.Reset();
    world.Step(Hold(-1));
    world.Step(PressShot());
    for (int t = 0; t < kTickLimit && (world.PlayerState().charge < 2 || !world.Shots().empty()); ++t) {
        world.Step(HoldShot());
    }
    world.Step(HoldShot(1));
    world.Step(Hold(0));
    if (ChargedShots(world) != 1 || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: 잡몹 쪽으로 차지샷이 한 발 나가지 않았다";
        return false;
    }
    const int hp1 = FirstMobHp(world);
    for (int t = 0; t < kTickLimit && LiveMobs(world) == 1 && FirstMobHp(world) == hp1; ++t) {
        world.Step(Hold(0));
    }
    if (world.HitstopTicks() != kTuning.chargedShotHitstopTicks ||
        !ShakeStarted(world.Shake(), kTuning.shakeLightPx, kTuning.shakeLightTicks)) {
        reason = "차지샷이 맞힌 틱에 chargedShotHitstopTicks 히트스톱이나 약한 흔들림이 걸리지 않았다";
        return false;
    }
    // 히트스톱 첫 틱에 점프를 누르고 다음 틱에 뗀다. 끝날 때까지 바닥에 그대로 있다
    const loomzero::Player& player = world.PlayerState();
    const float floorY = player.body.y;
    for (int t = 0; t < kTuning.chargedShotHitstopTicks; ++t) {
        world.Step(t == 0 ? PressJump() : Hold(0));
        if (std::fabs(player.body.y - floorY) > kEps || !player.body.grounded) {
            reason = "히트스톱 중에 누른 점프가 바로 나갔다";
            return false;
        }
    }
    // 끝난 첫 틱에 뛰고, 한 틱 누른 점프만큼만 오른다(jump_height 시험의 일찍 뗀 점프 한도)
    float minY = floorY;
    bool landed = false;
    for (int t = 0; t < kTickLimit && !landed; ++t) {
        world.Step(Hold(0));
        if (t == 0 && player.body.vy >= 0.0f) {
            reason = "히트스톱 중에 누른 점프가 끝난 첫 틱에 나가지 않았다";
            return false;
        }
        minY = std::min(minY, player.body.y);
        landed = t > 0 && player.body.grounded;
    }
    const float hop = floorY - minY;
    const float hopLimit =
        PerTick(kTuning.jumpSpeed) + kTuning.jumpCutSpeed * kTuning.jumpCutSpeed / (2.0f * kTuning.gravity) + PerTick(kTuning.jumpCutSpeed);
    if (!landed || hop > hopLimit) {
        reason = "히트스톱 중에 눌렀다 뗀 점프가 낮게 뛰지 않았다: " + std::to_string(hop) + " (한도 " + std::to_string(hopLimit) + ")";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 보스가 쓰러지면 bossDefeatHitstopTicks 히트스톱과 강한 흔들림이 걸린다
bool RunBossDefeatHitstopTest(std::string& reason) {
    loomzero::World world;
    if (!MakeBossModuleWorld(world, {{"test", std::string(kWideBossRoom)}}, LethalBossScript(), reason)) {
        return false;
    }
    for (int t = 0; t < 3; ++t) {
        world.Step(Hold(0));
    }
    const int boss = BossIndex(world);
    if (boss < 0 || world.HitstopTicks() != 0 || world.Shake().Active()) {
        reason = "검사 배치가 틀렸다: 보스가 나오지 않았거나 처음부터 히트스톱·흔들림이 걸려 있다";
        return false;
    }
    world.DamageMob(static_cast<size_t>(boss), world.Mobs()[static_cast<size_t>(boss)].hp);
    if (BossIndex(world) >= 0 || world.HitstopTicks() != kTuning.bossDefeatHitstopTicks ||
        !ShakeStarted(world.Shake(), kTuning.shakeHeavyPx, kTuning.shakeHeavyTicks)) {
        reason = "보스가 쓰러질 때 bossDefeatHitstopTicks 히트스톱이나 강한 흔들림이 걸리지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 마지막으로 생긴 불꽃이 kind 종류이고, 막 생겨 hitSparkTicks 가 남았으며, facing 쪽을 보고 target 몸통 안에 있는지
template <typename Box>
bool CheckNewSpark(const loomzero::World& world, const Box& target, loomzero::HitSparkKind kind, int facing, const char* what,
                   std::string& reason) {
    const std::vector<loomzero::HitSpark>& sparks = world.HitSparks();
    if (sparks.empty() || sparks.back().kind != kind || sparks.back().ticks != kTuning.hitSparkTicks || sparks.back().facing != facing) {
        reason = std::string(what) + " 이 맞힌 틱에 그 종류의 불꽃이 hitSparkTicks 로, 날아가던(보던) 쪽을 보고 생기지 않았다";
        return false;
    }
    const loomzero::HitSpark& s = sparks.back();
    if (s.x < Left(target) - kEps || s.x > Right(target) + kEps || s.y < Top(target) - kEps || s.y > Bottom(target) + kEps) {
        reason = std::string(what) + " 불꽃이 맞은 몸통 밖에 생겼다";
        return false;
    }
    return true;
}

// 일반 샷·차지샷·막는 잡몹에 튕긴 샷·세이버가 맞힌 틱에 그 종류의 불꽃이 맞은 몸통 안 닿은 자리에 생긴다. 불꽃은 효과 틱마다 줄어
// hitSparkTicks 틱 동안 남고, 히트스톱 중에는 줄지 않으며, Reset 하면 지워진다
bool RunHitSparkTest(std::string& reason) {
    // 일반 샷: 생긴 틱 뒤 hitSparkTicks - 1 틱까지 남고 그다음 틱에 사라진다
    {
        loomzero::World world;
        if (!MakeWorld(world, kShotRoom, reason)) {
            return false;
        }
        if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1 || kTuning.hitSparkTicks < 2 ||
            FirstMobHp(world) <= kTuning.shotDamage) {
            reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 잡몹이 하나 나오지 않았거나 불꽃이 두 틱보다 짧거나 샷 한 발에 쓰러진다";
            return false;
        }
        const int hp0 = FirstMobHp(world);
        world.Step(PressShot());
        for (int t = 0; t < kTickLimit && FirstMobHp(world) == hp0; ++t) {
            world.Step(Hold(0));
        }
        if (world.HitSparks().size() != 1 ||
            !CheckNewSpark(world, (*world.Mobs().begin()).body, loomzero::HitSparkKind::Shot, 1, "일반 샷", reason)) {
            reason = reason.empty() ? "일반 샷이 맞힌 틱에 불꽃이 하나 생기지 않았다" : reason;
            return false;
        }
        for (int t = 1; t < kTuning.hitSparkTicks; ++t) {
            world.Step(Hold(0));
            if (world.HitSparks().size() != 1 || world.HitSparks().front().ticks != kTuning.hitSparkTicks - t) {
                reason = "불꽃 남은 틱이 효과 틱마다 하나씩 줄지 않았거나 hitSparkTicks 보다 일찍 사라졌다";
                return false;
            }
        }
        world.Step(Hold(0));
        if (!world.HitSparks().empty()) {
            reason = "불꽃이 hitSparkTicks 틱이 지나도 남았다";
            return false;
        }
        // 잡몹 오른쪽에서 왼쪽으로 쏘면 불꽃도 왼쪽을 본다(다시 시작해 잡몹 체력을 채운다)
        {
            world.Reset();
            if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
                reason = "검사 배치가 틀렸다: 다시 시작한 뒤 바닥에 서지 않았거나 잡몹이 하나 나오지 않았다";
                return false;
            }
            const loomzero::Body& mb = (*world.Mobs().begin()).body;
            world.TeleportPlayer(Right(mb) + 3.0f * kTileSize, world.PlayerState().body.y);
            world.Step(Hold(-1));
            const int hpLeft = FirstMobHp(world);
            world.Step(PressShot(-1));
            for (int t = 0; t < kTickLimit && LiveMobs(world) == 1 && FirstMobHp(world) == hpLeft; ++t) {
                world.Step(Hold(0));
            }
            if (LiveMobs(world) != 1 ||
                !CheckNewSpark(world, (*world.Mobs().begin()).body, loomzero::HitSparkKind::Shot, -1, "왼쪽으로 쏜 샷", reason)) {
                reason = reason.empty() ? "검사 배치가 틀렸다: 왼쪽으로 쏜 샷에 잡몹이 쓰러졌거나 맞지 않았다" : reason;
                return false;
            }
        }
        // 차지샷. 모으기 시작할 때 나가는 일반 샷은 반대쪽 벽으로 보낸다. 다시 시작하면 불꽃을 지운다
        world.Reset();
        world.Step(Hold(-1));
        world.Step(PressShot());
        for (int t = 0; t < kTickLimit && (world.PlayerState().charge < 2 || !world.Shots().empty()); ++t) {
            world.Step(HoldShot());
        }
        world.Step(HoldShot(1));
        // 차지샷은 판정 원이 커서 처음 겹친 틱에 가운데가 몸통 밖에 있다. 닿은 자리를 몸통 안에서 보려고 잡몹이 쓰러지지 않게 한다
        world.SetMobHp(0, kTuning.chargedShotDamage + 1);
        world.Step(Hold(0));
        const int hp1 = FirstMobHp(world);
        for (int t = 0; t < kTickLimit && LiveMobs(world) == 1 && FirstMobHp(world) == hp1; ++t) {
            world.Step(Hold(0));
        }
        if (LiveMobs(world) != 1 || FirstMobHp(world) == hp1 ||
            !CheckNewSpark(world, (*world.Mobs().begin()).body, loomzero::HitSparkKind::ChargedShot, 1, "차지샷", reason)) {
            reason = reason.empty() ? "검사 배치가 틀렸다: 차지샷이 잡몹을 맞히지 않았거나 쓰러뜨렸다" : reason;
            return false;
        }
        world.Reset();
        if (!world.HitSparks().empty()) {
            reason = "Reset 이 불꽃을 지우지 않았다";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    // 막는 포대에 튕긴 샷: 튕긴 틱에 튕김 불꽃이 포대 몸통 안에 생긴다
    {
        loomzero::World world;
        if (!MakeWorld(world, kDeflectRoom, reason)) {
            return false;
        }
        if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 2) {
            reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 포대가 둘 나오지 않았다";
            return false;
        }
        auto it = world.Mobs().begin();
        const loomzero::Mob& turret = *++it;
        world.Step(PressShot());
        for (int t = 0; t < kTickLimit && !world.Shots().empty() && !world.Shots().front().deflected; ++t) {
            world.Step(Hold(0));
        }
        if (world.Shots().empty() || world.HitSparks().size() != 1 ||
            !CheckNewSpark(world, turret.body, loomzero::HitSparkKind::Deflect, 1, "튕긴 샷", reason)) {
            reason = reason.empty() ? "샷이 튕긴 틱에 불꽃이 하나 생기지 않았다" : reason;
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    // 세이버: 1타가 맞힌 틱에 세이버 불꽃이 플레이어가 보는 쪽을 보고 생기고, 히트스톱 동안은 줄지 않는다
    {
        loomzero::World world;
        if (!MakeSlashWorld(world, kSlashRoom, reason)) {
            return false;
        }
        if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
            reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 잡몹이 하나 나오지 않았다";
            return false;
        }
        const int hp0 = FirstMobHp(world);
        world.Step(PressAttack());
        for (int t = 0; t < kTickLimit && FirstMobHp(world) == hp0 && world.IsSwinging(); ++t) {
            world.Step(Hold(0));
        }
        const int facing = world.PlayerState().body.facing;
        if (world.HitSparks().size() != 1 ||
            !CheckNewSpark(world, (*world.Mobs().begin()).body, loomzero::HitSparkKind::Saber, facing, "세이버", reason)) {
            reason = reason.empty() ? "세이버가 맞힌 틱에 불꽃이 하나 생기지 않았다" : reason;
            return false;
        }
        const int stop = world.HitstopTicks();
        for (int t = 0; t < stop; ++t) {
            world.Step(Hold(0));
        }
        if (stop <= 0 || world.HitSparks().size() != 1 || world.HitSparks().front().ticks != kTuning.hitSparkTicks) {
            reason = "세이버 히트스톱 동안 불꽃 남은 틱이 줄었다";
            return false;
        }
        world.Step(Hold(0));
        if (world.HitSparks().size() != 1 || world.HitSparks().front().ticks != kTuning.hitSparkTicks - 1) {
            reason = "히트스톱이 끝난 첫 틱에 불꽃 남은 틱이 하나 줄지 않았다";
            return false;
        }
        // 잡몹 오른쪽에서 왼쪽을 보고 베면 불꽃도 왼쪽을 본다
        for (int t = 0; t < kTickLimit && world.IsSwinging(); ++t) {
            world.Step(Hold(0));
        }
        const loomzero::Body& mb = (*world.Mobs().begin()).body;
        world.TeleportPlayer(Right(mb) + world.PlayerState().body.w * 0.5f + 2.0f, world.PlayerState().body.y);
        world.Step(Hold(-1));
        const int hpLeft = FirstMobHp(world);
        world.Step(PressAttack());
        for (int t = 0; t < kTickLimit && FirstMobHp(world) == hpLeft && world.IsSwinging(); ++t) {
            world.Step(Hold(0));
        }
        if (world.PlayerState().body.facing != -1 ||
            !CheckNewSpark(world, mb, loomzero::HitSparkKind::Saber, -1, "왼쪽을 보고 벤 세이버", reason)) {
            reason = reason.empty() ? "검사 배치가 틀렸다: 왼쪽을 보고 베지 않았다" : reason;
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    return true;
}

// 이번 틱에 생긴(남은 틱이 dustTicks 그대로인) kind 먼지 수
int NewDusts(const loomzero::World& world, loomzero::DustKind kind) {
    return static_cast<int>(std::count_if(world.Dusts().begin(), world.Dusts().end(), [kind](const loomzero::Dust& d) {
        return d.kind == kind && d.ticks == kTuning.dustTicks;
    }));
}

// 마지막으로 생긴 kind 먼지. 없으면 nullptr
const loomzero::Dust* LastDust(const loomzero::World& world, loomzero::DustKind kind) {
    const auto it = std::find_if(world.Dusts().rbegin(), world.Dusts().rend(), [kind](const loomzero::Dust& d) { return d.kind == kind; });
    return it == world.Dusts().rend() ? nullptr : &*it;
}

// 먼지가 (x, y) 에 facing 쪽을 보고 있는지
bool DustAt(const loomzero::Dust* d, float x, float y, int facing) {
    return d != nullptr && std::fabs(d->x - x) <= kEps && std::fabs(d->y - y) <= kEps && d->facing == facing;
}

// 땅 대시는 시작 틱부터 dashDustInterval 틱마다 발 뒤 끝(경사에서는 그 아래 빗면)에 먼지를 남긴다. 낙하 속도 landDustSpeed 이상으로 내려앉으면 발밑 가운데에
// 먼지가 남고(짧게 뛴 점프는 남기지 않는다), 먼지는 생긴 틱부터 dustTicks 틱 동안 남는다. 벽에 붙어 미끄러지면 첫 틱부터
// wallSlideDustInterval 틱마다 벽에 닿은 발에 불꽃이, 벽점프하면 차기 전 벽에 닿은 발에 먼지가 남는다
bool RunMoveDustTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return false;
    }
    const loomzero::Body& body = world.PlayerState().body;
    if (!StepUntilGrounded(world, Hold(0)) || kTuning.dustTicks < 2 || kTuning.dashDustInterval < 1 ||
        kTuning.dashDustInterval >= kTuning.dashTicks || kTuning.wallSlideDustInterval < 1) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 먼지 길이·주기가 시험할 수 없는 값이다";
        return false;
    }
    for (int t = 0; t < kTuning.dustTicks; ++t) {
        world.Step(Hold(0));
    }
    if (!world.Dusts().empty()) {
        reason = "서 있는데 먼지가 남았다";
        return false;
    }

    // 대시: 시작 틱에 움직이기 전 발 뒤 끝(오른쪽으로 대시하면 왼쪽 끝)에 하나, 그 뒤 주기마다 하나
    world.Step(PressDash(1));
    if (NewDusts(world, loomzero::DustKind::Dash) != 1 ||
        !DustAt(LastDust(world, loomzero::DustKind::Dash), Left(body) - PerTick(kTuning.dashSpeed), Bottom(body), 1)) {
        reason = "대시를 시작한 틱에 움직이기 전 발 뒤 끝에 대시 먼지가 하나 생기지 않았다";
        return false;
    }
    int dashDusts = 1;
    for (int t = 1; t < kTuning.dashTicks + kTuning.dashDustInterval; ++t) {
        world.Step(Hold(0));
        dashDusts += NewDusts(world, loomzero::DustKind::Dash);
    }
    const int expected = (kTuning.dashTicks + kTuning.dashDustInterval - 1) / kTuning.dashDustInterval;
    if (dashDusts != expected) {
        reason = "대시 동안 대시 먼지가 dashDustInterval 틱마다 생기지 않았거나 대시가 끝난 뒤에도 생겼다: " + std::to_string(dashDusts) +
                 " 개(기대 " + std::to_string(expected) + ")";
        return false;
    }
    for (int t = 0; t < kTuning.dustTicks; ++t) {
        world.Step(Hold(0));
    }

    // 끝까지 누른 점프는 내려앉은 틱에 발밑 가운데에 착지 먼지를 남기고, 먼지는 dustTicks 틱 동안 남는다
    if (kTuning.jumpSpeed - 2.0f * PerTick(kTuning.gravity) < kTuning.landDustSpeed) {
        reason = "검사가 의미 없다: 끝까지 누른 점프가 착지 먼지 문턱보다 느리게 내려앉는다";
        return false;
    }
    world.Step(PressJump());
    for (int t = 0; t < kTickLimit && !body.grounded; ++t) {
        world.Step(Hold(0, true));
        if (!body.grounded && LastDust(world, loomzero::DustKind::Land) != nullptr) {
            reason = "내려앉기 전에 착지 먼지가 생겼다";
            return false;
        }
    }
    if (world.Dusts().size() != 1 || NewDusts(world, loomzero::DustKind::Land) != 1 ||
        !DustAt(LastDust(world, loomzero::DustKind::Land), body.x, Bottom(body), body.facing)) {
        reason = "끝까지 누른 점프가 내려앉은 틱에 발밑 가운데에 착지 먼지 하나를 남기지 않았다";
        return false;
    }
    for (int t = 1; t < kTuning.dustTicks; ++t) {
        world.Step(Hold(0));
        if (world.Dusts().size() != 1 || world.Dusts().front().ticks != kTuning.dustTicks - t) {
            reason = "먼지 남은 틱이 효과 틱마다 하나씩 줄지 않았거나 dustTicks 보다 일찍 사라졌다";
            return false;
        }
    }
    world.Step(Hold(0));
    if (!world.Dusts().empty()) {
        reason = "먼지가 dustTicks 틱이 지나도 남았다";
        return false;
    }
    // 한 틱 누른 점프는 문턱보다 느리게 내려앉아 먼지를 남기지 않는다(jump_height 시험의 일찍 뗀 점프 한도로 낙하 속도 상한을 잰다)
    const float hopLimit =
        PerTick(kTuning.jumpSpeed) + kTuning.jumpCutSpeed * kTuning.jumpCutSpeed / (2.0f * kTuning.gravity) + PerTick(kTuning.jumpCutSpeed);
    if (std::sqrt(2.0f * kTuning.gravity * hopLimit) + PerTick(kTuning.gravity) >= kTuning.landDustSpeed) {
        reason = "검사가 의미 없다: 한 틱 누른 점프도 착지 먼지 문턱 이상으로 내려앉을 수 있다";
        return false;
    }
    world.Step(PressJump());
    for (int t = 0; t < kTickLimit && (t == 0 || !body.grounded); ++t) {
        world.Step(Hold(0));
    }
    if (!body.grounded || !world.Dusts().empty()) {
        reason = "한 틱 누른 낮은 점프가 착지 먼지를 남겼다";
        return false;
    }

    // 벽 미끄럼: 미끄러지는 첫 틱부터 주기마다 벽에 닿은 발(오른쪽 벽이면 몸통 오른쪽 끝, 발 높이)에 불꽃을 남긴다
    PlacePlayer(world, kRightWallLeft - kTuning.playerWidth, 2.0f * kTileSize);
    int slideTick = -1;
    int sparks = 0;
    for (int t = 0; t < 40; ++t) {
        world.Step(Hold(1));
        if (body.grounded) {
            reason = "검사 배치가 틀렸다: 미끄럼 중에 바닥에 닿았다";
            return false;
        }
        const int fresh = NewDusts(world, loomzero::DustKind::WallSlide);
        if (slideTick < 0 && world.PlayerState().wallSliding && body.vy > 0.0f) {
            slideTick = t;
            if (fresh != 1 || !DustAt(LastDust(world, loomzero::DustKind::WallSlide), Right(body), Bottom(body), -1)) {
                reason = "벽 미끄럼 첫 틱에 벽에 닿은 발에 벽 불꽃이 하나 생기지 않았다";
                return false;
            }
        }
        if (fresh > 0 && (slideTick < 0 || (t - slideTick) % kTuning.wallSlideDustInterval != 0)) {
            reason = "벽 불꽃이 미끄러지기 전이나 wallSlideDustInterval 주기 밖에서 생겼다";
            return false;
        }
        sparks += fresh;
    }
    const int expectedSparks = slideTick < 0 ? -1 : (40 - slideTick + kTuning.wallSlideDustInterval - 1) / kTuning.wallSlideDustInterval;
    if (sparks != expectedSparks) {
        reason = "벽 미끄럼 동안 벽 불꽃이 주기마다 생기지 않았다";
        return false;
    }
    // 벽점프: 차기 전 벽에 닿은 발에 벽차기 먼지가 생기고, 벽을 떠난 뒤로는 벽 불꽃이 생기지 않는다
    const float wallX = Right(body);
    const float footY = Bottom(body);
    world.Step(PressJump(1));
    if (NewDusts(world, loomzero::DustKind::WallKick) != 1 || body.facing != -1 ||
        !DustAt(LastDust(world, loomzero::DustKind::WallKick), wallX, footY, -1)) {
        reason = "벽점프한 틱에 차기 전 벽에 닿은 발에 벽차기 먼지가 하나 생기지 않았다";
        return false;
    }
    for (int t = 0; t < kTuning.wallKickTicks; ++t) {
        world.Step(Hold(1, true));
        if (NewDusts(world, loomzero::DustKind::WallSlide) != 0 || NewDusts(world, loomzero::DustKind::WallKick) != 0) {
            reason = "벽점프로 벽을 떠난 뒤에도 벽 불꽃이나 벽차기 먼지가 생겼다";
            return false;
        }
    }
    if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
        return false;
    }

    // 경사: 언덕을 대시로 오르내리면 대시 먼지는 발 가운데 높이가 아니라 발 뒤 끝 아래 빗면(반 픽셀 안)에 붙는다
    loomzero::World hill;
    if (!MakeWorld(hill, kSlopeRoom, reason) || !StepUntilGrounded(hill, Hold(0))) {
        return false;
    }
    const framework::TileGrid& grid = hill.CurrentRoom().Grid();
    int offFootDusts = 0;
    for (int t = 0; t < kTickLimit && Left(hill.PlayerState().body) < kHillRight; ++t) {
        const loomzero::Body before = hill.PlayerState().body;
        hill.Step(hill.PlayerState().dashTicks == 0 ? PressDash(1) : Hold(1));
        if (NewDusts(hill, loomzero::DustKind::Dash) == 0) {
            continue;
        }
        const loomzero::Dust* d = LastDust(hill, loomzero::DustKind::Dash);
        float floorY = 0.0f;
        if (!framework::FindFloorUnder(grid, d->x - kEps, d->x + kEps, d->y - kTileSize, d->y + kTileSize, floorY) ||
            std::fabs(floorY - d->y) > 0.5f + kEps) {
            reason = "언덕에서 대시 먼지가 발 뒤 끝 아래 바닥에 붙지 않았다: x " + std::to_string(d->x) + " y " + std::to_string(d->y);
            return false;
        }
        if (std::fabs(d->y - Bottom(before)) > 1.0f) {
            offFootDusts++;
        }
    }
    if (Left(hill.PlayerState().body) < kHillRight || offFootDusts == 0) {
        reason = "검사 배치가 틀렸다: 언덕을 넘지 못했거나 빗면에서 발 가운데와 높이가 다른 대시 먼지가 없었다";
        return false;
    }
    return NoRuntimeErrors(hill.RuntimeErrors(), reason);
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
bool StepUntilVulnerable(loomzero::World& world) {
    for (int t = 0; t < kTickLimit && world.PlayerState().invulnTicks > 0; ++t) {
        world.Step(Hold(0));
    }
    return world.PlayerState().invulnTicks == 0;
}

// 플레이어가 맞거나 limit 틱이 지날 때까지 돌리며, 매 틱 Step 전에 보스 공격 상자가 켜져 있었는지(지난 틱 끝 프레임)와 맞았는지가 같은지 본다.
// 상자가 켜진 틱 수를 armedTicks 에 더한다
bool StepRamUntilHurt(loomzero::World& world, size_t boss, int limit, int& armedTicks, bool& hurt, std::string& reason) {
    const int hp = world.PlayerState().hp;
    hurt = false;
    for (int t = 0; t < limit && !hurt; ++t) {
        loomzero::HitBox box;
        const bool armed = world.MobAttackBox(world.Mobs()[boss], box);
        const bool touching = armed && loomzero::BoxesOverlap(world.PlayerHurtBox(), box);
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
    loomzero::World world;
    std::string module(kRamScript);
    for (const loomzero::SpawnGlyph& glyph : loomzero::SpawnGlyphs()) {
        if (std::string_view(glyph.script) != "Boss") {
            module += "script " + std::string(glyph.script) + " { initial state Idle { } }\n";
        }
    }
    std::string err;
    if (!world.LoadSource(module, err) || !world.LoadRoomText("test", kRamRoom, err) || !world.LoadSprites(LoomZeroAssets(), err)) {
        reason = err;
        return false;
    }
    if (BossIndex(world) < 0 || !StepUntilGrounded(world, Hold(0))) {
        reason = "검사 배치가 틀렸다: 보스가 나오지 않았거나 플레이어가 서지 않았다";
        return false;
    }
    const size_t index = static_cast<size_t>(BossIndex(world));
    const loomzero::Mob& boss = world.Mobs()[index];
    const loomzero::Player& player = world.PlayerState();
    const framework::SpriteAnimSet& set = *boss.anim.animator.Set();
    const int attackEvent = set.FindEvent(loomzero::kAttackBox);
    const int boxIndex = set.FindBox(loomzero::kAttackBox);
    if (boxIndex < 0 || attackEvent < 0 || set.FindClip("ram") < 0 || boss.contactDamage <= 0) {
        reason = "보스 시트에 ram 태그나 attack 상자·이벤트가 없거나 접촉 피해가 없다";
        return false;
    }

    // 멀리 있는 동안: 상자는 지금 프레임에 attack 이벤트가 있을 때만 켜지고, 켜지면 플레이어 쪽(왼쪽) 몸통 밖으로 나간다
    loomzero::HitBox reach;
    bool sawOn = false;
    bool sawOff = false;
    for (int t = 0; t < kTickLimit && !(sawOn && sawOff); ++t) {
        world.Step(Hold(0));
        loomzero::HitBox box;
        const bool on = world.MobAttackBox(boss, box);
        if (on != boss.anim.animator.HasEvent(attackEvent)) {
            reason = "공격 상자 켜짐이 지금 프레임의 attack 이벤트와 다르다";
            return false;
        }
        if (on && !(Left(box) < Left(boss.body))) {
            reason = "왼쪽을 보는 보스의 공격 상자가 몸통 왼쪽 밖으로 나가지 않는다";
            return false;
        }
        // 세로 자리는 슬라이스 사각형을 피벗(캔버스 안)이 몸통 아래에 오도록 옮긴 자리다
        const framework::AnimRect& slice = set.boxes[static_cast<size_t>(boxIndex)].frames[static_cast<size_t>(boss.anim.animator.Frame())];
        const float sliceTop = Bottom(boss.body) + static_cast<float>(slice.y - set.pivotY);
        if (on && (std::abs(Top(box) - sliceTop) > kEps || std::abs(box.h - static_cast<float>(slice.h)) > kEps)) {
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

    // 피격 판정의 오른쪽 끝(왼쪽 끝)이 x 에 오게 바닥에 세운다
    const float pw = player.body.w;
    const float ph = player.body.h;
    const float hw = world.PlayerHurtBox().w;
    const auto placeHurtRightAt = [&](float x) { PlacePlayer(world, x - (pw + hw) * 0.5f, kFloorTop - ph); };
    const auto placeHurtLeftAt = [&](float x) { PlacePlayer(world, x - (pw - hw) * 0.5f, kFloorTop - ph); };

    // 피격 판정을 몸통 왼쪽 1px 밖에 세우면 상자가 켜진 틱 다음에 맞는다(몸통에는 닿지 않는다)
    placeHurtRightAt(Left(boss.body) - 1.0f);
    if (loomzero::BoxesOverlap(world.PlayerHurtBox(), boss.body) || !loomzero::BoxesOverlap(world.PlayerHurtBox(), reach)) {
        reason = "검사 배치가 틀렸다: 피격 판정이 몸통에 닿았거나 상자에 닿지 않는 자리다";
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
    placeHurtRightAt(Left(reach) - 1.0f);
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
        loomzero::HitBox box;
        cycles += (armed > before && !world.MobAttackBox(boss, box)) ? 1 : 0;
    }
    if (cycles < 2) {
        reason = "검사 배치가 틀렸다: 찌르기를 두 번 보지 못했다";
        return false;
    }

    // 오른쪽에 세우면 다음 찌르기부터 오른쪽을 보고, 상자가 몸통 오른쪽 밖으로 나가 맞힌다
    placeHurtLeftAt(Right(boss.body) + 1.0f);
    if (!StepRamUntilHurt(world, index, kTickLimit, armed, hurt, reason)) {
        return false;
    }
    loomzero::HitBox mirrored;
    if (!hurt || boss.body.facing != 1) {
        reason = "오른쪽을 본 보스의 공격 상자에 맞지 않았다";
        return false;
    }
    for (int t = 0; t < kTickLimit && !world.MobAttackBox(boss, mirrored); ++t) {
        world.Step(Hold(0));
    }
    if (!(Right(mirrored) > Right(boss.body)) ||
        std::abs((Right(mirrored) - boss.body.x) - (boss.body.x - Left(reach))) > kEps) {
        reason = "오른쪽을 본 보스의 공격 상자가 몸통 가운데를 지나는 축에 비친 자리가 아니다";
        return false;
    }
    // 보스 시트는 체력이 절반 이하일 때 겹치는 금 태그를 갖는다
    if (set.FindClip(loomzero::kDamagedOverlayTag) < 0) {
        reason = "보스 시트에 금(cracks) 태그가 없다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// --- 가시 -------------------------------------------------------------------------------------------------------

// 왼쪽은 잡몹 우리(벽 x=8 로 갈린다)이고 플레이어도 거기서 시작한다. 오른쪽에 바닥 가시 띠(9~12칸), 천장에 떠 있는 가시 띠(14~17칸, 아랫변이
// 5번째 줄 아래), 오른쪽 벽에 붙은 가시 둘(18칸)이 있다
constexpr std::string_view kSpikeRoom =
    "####################\n"
    "#.......#..........#\n"
    "#.......#..........#\n"
    "#.......#..........#\n"
    "#.......#..........#\n"
    "#.......#.....^^^^.#\n"
    "#.......#..........#\n"
    "#.......#.........^#\n"
    "#.P.w...#.........^#\n"
    "#########^^^^#######\n";
constexpr int kSpikeFirstTx = 9;
constexpr int kSpikeLastTx = 12;
constexpr int kCeilingSpikeFirstTx = 14;
constexpr int kCeilingSpikeRow = 5;
constexpr int kWallSpikeTx = 18;

// 뿔 방향 확인용. 천장에 붙은 띠, 왼쪽·오른쪽 벽에 붙은 띠, 바닥에 붙은 띠, 허공에 뜬 한 칸, 가시가 아닌 돌 사이의 한 칸을 둔다
constexpr std::string_view kSpikeOrientRoom =
    "####################\n"
    "#..^^^^............#\n"
    "#..................#\n"
    "#^................^#\n"
    "#^................^#\n"
    "#..................#\n"
    "#........^.........#\n"
    "#..................#\n"
    "#...^^^^...........#\n"
    "####################\n";

// 가시 칸은 그림에서 돌이 아닌 고체이고 물리에서 꽉 찬 칸이다. 뿔은 붙은 고체 반대쪽(아래·위·왼쪽·오른쪽 차례, 없으면 위)을 가리키고,
// 돌은 가시 쪽을 막힌 것으로 본다. 뒷벽은 가시 칸에도 깔린다
bool RunSpikeRoomTest(std::string& reason) {
    namespace ts = loomzero::tileset;
    loomzero::Room room;
    std::string err;
    if (!loomzero::ParseRoom("S", kSpikeOrientRoom, room, err)) {
        reason = err;
        return false;
    }
    const auto spikeAt = [&](int tx, int ty) -> int {
        for (const loomzero::RoomTile& tile : room.frontTiles) {
            if (tile.x == tx * kTileSize && tile.y == ty * kTileSize) {
                for (int i = 0; i < 4; ++i) {
                    if (ts::kSpike[i].id == tile.id) {
                        return i;
                    }
                }
            }
        }
        return -1;
    };
    // 인덱스 0 위, 1 아래, 2 왼쪽, 3 오른쪽을 가리킨다
    const struct {
        int tx;
        int ty;
        int pointing;
        const char* what;
    } cases[] = {{3, 1, 1, "천장에 붙은 가시"}, {6, 1, 1, "천장에 붙은 가시 끝"}, {1, 3, 3, "왼쪽 벽에 붙은 가시"},
                 {18, 4, 2, "오른쪽 벽에 붙은 가시"}, {4, 8, 0, "바닥에 붙은 가시"}, {9, 6, 0, "허공에 뜬 가시"}};
    for (const auto& c : cases) {
        if (!room.IsSpike(c.tx, c.ty) || spikeAt(c.tx, c.ty) != c.pointing || loomzero::SpikeOrientation(room, c.tx, c.ty) != c.pointing) {
            reason = std::string(c.what) + " 의 뿔 방향이 다르다";
            return false;
        }
    }
    for (int ty = 0; ty < room.height; ++ty) {
        for (int tx = 0; tx < room.width; ++tx) {
            if (!room.IsSpike(tx, ty)) {
                continue;
            }
            if (room.ShapeAt(tx, ty) != framework::TileShape::Solid || !room.IsSolid(tx, ty) || room.IsWall(tx, ty) || room.IsDoor(tx, ty)) {
                reason = "가시 칸이 물리에서 꽉 찬 칸이거나 그림에서 돌이 아닌 고체가 아니다";
                return false;
            }
            bool back = false;
            for (const loomzero::RoomTile& tile : room.backTiles) {
                back = back || (tile.x == tx * kTileSize && tile.y == ty * kTileSize && tile.id == loomzero::AutoBackTileId(tx, ty));
            }
            if (!back) {
                reason = "가시 칸에 뒷벽이 없다";
                return false;
            }
        }
    }
    // 가시에 붙은 돌(천장 (3, 0), 바닥 (4, 9), 왼쪽 벽 (0, 3))은 가시 쪽이 트이지 않았다
    if (room.WallExposed(3, 0, 0, 1) || room.WallExposed(4, 9, 0, -1) || room.WallExposed(0, 3, 1, 0) || !room.WallExposed(8, 9, 0, -1)) {
        reason = "가시에 붙은 돌이 가시 쪽을 트인 것으로 본다(또는 가시 없는 위쪽이 막혔다)";
        return false;
    }
    // 방 텍스트의 '^' 와 LDtk 의 Spike 값은 같은 방이다
    std::vector<loomzero::RoomSource> sources = {{"Spike", std::string(kSpikeRoom)}, {"Orient", std::string(kSpikeOrientRoom)}};
    std::vector<loomzero::Room> fromText;
    std::vector<loomzero::Room> fromLdtk;
    std::vector<LdtkLevel> levels;
    for (const loomzero::RoomSource& source : sources) {
        levels.push_back(LdtkLevelFromText(source.name, source.text));
    }
    if (!ParseTextRooms(sources, fromText, err) || !loomzero::AppendLdtkRooms("test.ldtk", LdtkProjectJson(levels), fromLdtk, err)) {
        reason = err;
        return false;
    }
    if (fromText != fromLdtk) {
        reason = "방 텍스트와 LDtk 레벨에서 읽은 가시 방이 다르다";
        return false;
    }
    // 실제 프로젝트는 Collision 레이어에 Spike 값을 갖고 타일셋 크기가 게임 타일셋과 같다
    std::ifstream file(fs::path(LOOM_LOOMZERO_DIR) / "Rooms" / "LoomZero.ldtk", std::ios::binary);
    const std::string json((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    framework::ldtk::Project project;
    if (!framework::ldtk::ParseProject(json, project, err)) {
        reason = err;
        return false;
    }
    bool hasSpikeValue = false;
    for (const framework::ldtk::LayerDef& def : project.layerDefs) {
        for (const framework::ldtk::IntGridValue& value : def.intGridValues) {
            hasSpikeValue = hasSpikeValue || (def.identifier == "Collision" && value.identifier == "Spike");
        }
    }
    if (!hasSpikeValue || project.tilesetDefs.size() != 1 || project.tilesetDefs.front().pxWidth != ts::kWidth ||
        project.tilesetDefs.front().pxHeight != ts::kHeight) {
        reason = "프로젝트 Collision 레이어에 Spike 값이 없거나 타일셋 크기가 AtlasLayout.h 와 다르다";
        return false;
    }
    return true;
}

// 몸통 윗변이 top 인 채 가시 바닥(x 범위의 가운데) 위에 선다
void PlaceOverSpikeFloor(loomzero::World& world, float top) {
    const float center = framework::TileOrigin(kSpikeFirstTx, kTileSize) +
                         static_cast<float>((kSpikeLastTx - kSpikeFirstTx + 1) * kTileSize) * 0.5f;
    PlacePlayer(world, center - kTuning.playerWidth * 0.5f, top);
}

// 가시 위에 서면 즉사한다. 체력이 0 이 되고 몸통 가운데에 폭발과 피격 색수차가 걸리며, 체력이 다한 것과 같은 흐름으로 다시 시작한다
bool RunSpikeStandKillsTest(std::string& reason) {
    const NoHurtHitstop noHitstop;
    loomzero::World world;
    if (!MakeWorld(world, kSpikeRoom, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const loomzero::Room& room = world.CurrentRoom();
    world.Step(Hold(0));
    if (player.hp != kTuning.playerMaxHp || player.deadTicks != 0) {
        reason = "검사 배치가 틀렸다: 시작할 때 쓰러져 있다";
        return false;
    }
    const float spikeTop = framework::TileOrigin(room.height - 1, kTileSize);
    PlaceOverSpikeFloor(world, spikeTop - kTuning.playerHeight - 20.0f);
    int ticks = 0;
    for (; ticks < kTickLimit && player.deadTicks == 0; ++ticks) {
        world.Step(Hold(0));
    }
    if (player.deadTicks != kTuning.respawnTicks || player.hp != 0 || player.instance != -1) {
        reason = "가시 위에 선 플레이어가 쓰러지지 않았다";
        return false;
    }
    // 가시 면에 1픽셀 안으로 다가온 틱에 쓰러진다(공중이어도 면에 닿으면 즉사다)
    if (Bottom(player.body) < spikeTop - 1.0f - kEps || Bottom(player.body) > spikeTop + kEps) {
        reason = "가시 면에서 1픽셀 안이 아닌 자리에서 쓰러졌다";
        return false;
    }
    const std::vector<loomzero::Explosion>& explosions = world.Explosions();
    if (explosions.size() != 1 || explosions.front().ticks != kTuning.explosionTicks ||
        std::fabs(explosions.front().x - player.body.x) > kEps || std::fabs(explosions.front().y - player.body.y) > kEps) {
        reason = "몸통 가운데에 온전한 틱 수의 폭발이 하나 남지 않았다";
        return false;
    }
    if (std::fabs(world.Aberration().Amplitude() - kTuning.hurtAberrationPx) > kEps) {
        reason = "쓰러진 틱에 피격 색수차가 걸리지 않았다";
        return false;
    }
    for (int t = 1; t < kTuning.respawnTicks; ++t) {
        world.Step(PressJump(1));
    }
    if (player.deadTicks != 1) {
        reason = "respawnTicks 가 지나기 전에 다시 시작했다";
        return false;
    }
    world.Step(Hold(0));
    const float startX = framework::TileCenter(room.playerTx, kTileSize);
    const float startY = framework::TileOrigin(room.playerTy + 1, kTileSize) - kTuning.playerHeight * 0.5f;
    if (player.deadTicks != 0 || player.hp != kTuning.playerMaxHp || player.instance < 0 || std::fabs(player.body.x - startX) > kEps ||
        std::fabs(player.body.y - startY) > kEps || !world.Explosions().empty()) {
        reason = "다시 시작 자리에서 체력을 채워 다시 시작하지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 가시 벽에 몸통 옆면이 닿으면 쓰러진다. 1픽셀 넘게 떨어져 있으면 살아 있다
bool RunSpikeWallKillsTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kSpikeRoom, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const float wallFace = framework::TileOrigin(kWallSpikeTx, kTileSize);
    const float standTop = kFloorTop - kTuning.playerHeight;
    // 면에서 떨어져 선 플레이어는 가만히 두면 살아 있다
    world.Step(Hold(0));
    PlacePlayer(world, wallFace - 2.0f - kTuning.playerWidth, standTop);
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
    }
    if (player.deadTicks != 0 || player.hp != kTuning.playerMaxHp || !player.body.grounded) {
        reason = "가시 면에서 1픽셀 넘게 떨어져 선 플레이어가 쓰러졌다";
        return false;
    }
    // 오른쪽으로 밀면 면에 1픽셀 안으로 다가온 틱에 쓰러진다
    PlacePlayer(world, wallFace - 8.0f - kTuning.playerWidth, standTop);
    int ticks = 0;
    for (; ticks < kTickLimit && player.deadTicks == 0; ++ticks) {
        world.Step(Hold(1));
    }
    if (player.deadTicks != kTuning.respawnTicks || player.hp != 0 || Right(player.body) < wallFace - 1.0f - kEps ||
        Right(player.body) > wallFace + kEps) {
        reason = "가시 벽을 밀어도 면에서 1픽셀 안에서 쓰러지지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 천장 가시에 머리를 부딪치면 쓰러진다
bool RunSpikeCeilingKillsTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kSpikeRoom, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const float ceilingBottom = framework::TileOrigin(kCeilingSpikeRow + 1, kTileSize);
    const float standTop = kFloorTop - kTuning.playerHeight;
    if (FullJumpRise() < standTop - ceilingBottom + 1.0f + 2.0f) {
        reason = "검사가 의미 없다: 점프가 천장 가시에 닿지 않는다";
        return false;
    }
    world.Step(Hold(0));
    PlacePlayer(world, framework::TileOrigin(kCeilingSpikeFirstTx + 1, kTileSize), standTop);
    world.Step(Hold(0));
    if (!player.body.grounded || player.deadTicks != 0) {
        reason = "검사 배치가 틀렸다: 천장 가시 아래 바닥에 서지 않았다";
        return false;
    }
    world.Step(PressJump());
    bool rising = false;
    for (int t = 1; t < kTickLimit && player.deadTicks == 0; ++t) {
        rising = rising || player.body.vy < 0.0f;
        world.Step(Hold(0, true));
    }
    if (player.deadTicks != kTuning.respawnTicks || player.hp != 0 || !rising || Top(player.body) < ceilingBottom - kEps ||
        Top(player.body) > ceilingBottom + 1.0f + kEps) {
        reason = "점프로 천장 가시에 머리를 부딪쳤는데 면에서 1픽셀 안에서 쓰러지지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 모서리만 맞닿은 대각선 접촉은 닿은 것이 아니다. 몸통이 가시 면 쪽으로 움직이면 쓰러진다
bool RunSpikeCornerTouchTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kSpikeRoom, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    // 가시 바닥 오른쪽 끝(윗면 오른쪽 모서리)에 바닥 돌 위에 선 몸통의 아래 왼쪽 모서리가 맞닿는다
    const float cornerX = framework::TileOrigin(kSpikeLastTx + 1, kTileSize);
    world.Step(Hold(0));
    PlacePlayer(world, cornerX, kFloorTop - kTuning.playerHeight);
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
    }
    if (player.deadTicks != 0 || !player.body.grounded || std::fabs(Left(player.body) - cornerX) > kEps ||
        std::fabs(Bottom(player.body) - kFloorTop) > kEps) {
        reason = "모서리만 가시에 닿은 플레이어가 쓰러졌거나 검사 배치가 틀렸다";
        return false;
    }
    for (int t = 0; t < kTickLimit && player.deadTicks == 0; ++t) {
        world.Step(Hold(-1));
    }
    if (player.deadTicks != kTuning.respawnTicks) {
        reason = "가시 위로 들어서도 쓰러지지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 맞고 무적인 동안은 가시에 닿아도 쓰러지지 않고, 무적이 끝난 다음 틱에 닿은 채면 쓰러진다
bool RunSpikeInvulnerableTest(std::string& reason) {
    const NoHurtHitstop noHitstop;
    loomzero::World world;
    if (!MakeWorld(world, kSpikeRoom, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    world.Step(Hold(0));
    if (LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: 우리 안에 잡몹이 하나 나오지 않았다";
        return false;
    }
    OverlapPlayerWithMob(world);
    world.Step(Hold(0));
    const int hpAfterHit = player.hp;
    const int invuln = player.invulnTicks;
    if (hpAfterHit >= kTuning.playerMaxHp || invuln <= 0 || player.deadTicks != 0) {
        reason = "검사 배치가 틀렸다: 잡몹에 맞아 무적이 걸리지 않았다";
        return false;
    }
    PlaceOverSpikeFloor(world, kFloorTop - kTuning.playerHeight - 4.0f);
    // 무적 틱이 남은 동안은 가시 위에서도 살아 있다. 다음 틱(무적이 0)에 쓰러진다
    for (int t = 0; t < invuln; ++t) {
        world.Step(Hold(0));
        if (player.deadTicks != 0 || player.hp != hpAfterHit) {
            reason = "무적인 동안 가시에 닿아 쓰러졌다: " + std::to_string(t) + "번째 틱";
            return false;
        }
    }
    if (player.invulnTicks != 0 || !player.body.grounded) {
        reason = "검사 배치가 틀렸다: 무적이 끝났는데 가시 위에 서 있지 않다";
        return false;
    }
    world.Step(Hold(0));
    if (player.deadTicks != kTuning.respawnTicks || player.hp != 0) {
        reason = "무적이 끝난 뒤에도 가시에 닿은 채인데 쓰러지지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 가시만 깔린 바닥. 플레이어는 돌 위에 서 있고, 바닥의 잡몹은 가시를 땅으로 걷는다
constexpr std::string_view kSpikeWalkRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#.P................#\n"
    "#.###..............#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#....w.............#\n"
    "#^^^^^^^^^^^^^^^^^^#\n";

// 잡몹은 가시를 해치지 않고 땅으로 걷는다(낭떠러지로 보지 않는다). 벽에서만 돌아선다
bool RunSpikeWalkerTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kSpikeWalkRoom, reason)) {
        return false;
    }
    if (LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: 잡몹이 하나 나오지 않았다";
        return false;
    }
    const loomzero::Mob& mob = *world.Mobs().begin();
    const loomzero::Player& player = world.PlayerState();
    world.Step(Hold(0));  // 잡몹 스크립트가 체력을 정한 뒤에 읽는다
    const int hp0 = mob.hp;
    const float spikeTop = framework::TileOrigin(world.CurrentRoom().height - 1, kTileSize);
    float minX = 1.0e9f;
    float maxX = -1.0e9f;
    int turns = 0;
    int lastFacing = 0;
    for (int t = 0; t < 4 * kTickLimit / 3 && turns < 2; ++t) {
        world.Step(Hold(0));
        if (LiveMobs(world) != 1 || mob.hp != hp0 || player.deadTicks != 0) {
            reason = "가시 위의 잡몹이 해를 입거나 플레이어가 쓰러졌다";
            return false;
        }
        if (mob.body.grounded) {
            if (std::fabs(Bottom(mob.body) - spikeTop) > kEps) {
                reason = "잡몹이 가시 윗면에서 걷지 않았다";
                return false;
            }
            minX = std::min(minX, mob.body.x);
            maxX = std::max(maxX, mob.body.x);
            if (lastFacing != 0 && mob.body.facing != lastFacing) {
                turns++;
            }
            lastFacing = mob.body.facing;
        }
    }
    // 가시 띠 전체(왼쪽 벽 가까이부터 오른쪽 벽 가까이까지)를 걸어 양쪽 벽에서 돌아선다
    if (turns < 2 || minX > 3.0f * kTileSize || maxX < 17.0f * kTileSize) {
        reason = "잡몹이 가시 띠를 끝까지 걸어 양쪽 벽에서 돌지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 플레이어와 잡몹 사이에 가시 기둥(허공에 떠 있는 한 칸과 바닥에 붙은 한 칸)을 세운다
constexpr std::string_view kSpikePillarRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.....^............#\n"
    "#.P...^....w.......#\n"
    "####################\n";

// 적 탄은 가시 칸에서 사라지고, 플레이어 샷은 지형처럼 가시를 지나가며, 시선은 가시에 가린다
bool RunSpikeShotsTest(std::string& reason) {
    ShooterOrder order;
    loomzero::World enemy;
    if (!MakeShooterWorld(enemy, order, kSpikePillarRoom, reason)) {
        return false;
    }
    const loomzero::Player& player = enemy.PlayerState();
    const float pillarRight = 7.0f * kTileSize;
    order.velocity = {-kTuning.shotSpeed, 0.0f};
    FireStep(enemy, order);
    loomzero::EnemyShot last;
    if (enemy.EnemyShots().size() != 1 || !StepUntilNoEnemyShots(enemy, last)) {
        reason = "탄이 나가지 않았거나 가시 칸에 닿아도 사라지지 않았다";
        return false;
    }
    if (last.x - last.radius < pillarRight - kEps || last.x - last.radius > pillarRight + std::fabs(PerTick(order.velocity.x)) ||
        player.hp != kTuning.playerMaxHp) {
        reason = "탄이 가시 칸 면 앞에서 사라지지 않았거나 플레이어를 맞혔다";
        return false;
    }
    const loomzero::Room& room = enemy.CurrentRoom();
    const float eyeY = framework::TileOrigin(8, kTileSize) + kTileSize * 0.5f;
    if (framework::LineOfSight(room.Grid(), 2.0f * kTileSize, eyeY, 11.0f * kTileSize, eyeY) ||
        !framework::LineOfSight(room.Grid(), 2.0f * kTileSize, framework::TileOrigin(5, kTileSize), 11.0f * kTileSize,
                                framework::TileOrigin(5, kTileSize))) {
        reason = "시선이 가시 칸에 가리지 않거나 가시 없는 높이에서 가려졌다";
        return false;
    }
    if (!NoRuntimeErrors(enemy.RuntimeErrors(), reason)) {
        return false;
    }

    loomzero::World world;
    if (!MakeWorld(world, kSpikePillarRoom, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 잡몹이 하나 나오지 않았다";
        return false;
    }
    const loomzero::Mob& mob = *world.Mobs().begin();
    const int hp0 = mob.hp;
    if (hp0 <= kTuning.shotDamage) {
        reason = "검사가 의미 없다: 잡몹 체력이 일반 샷 한 발 피해 이하다";
        return false;
    }
    const float spikeLeft = 6.0f * kTileSize;
    world.Step(PressShot());
    bool insideSpike = false;
    for (int t = 0; t < kTickLimit && !world.Shots().empty(); ++t) {
        const loomzero::Shot& shot = world.Shots().front();
        insideSpike = insideSpike || (shot.x - shot.radius > spikeLeft && shot.x + shot.radius < pillarRight);
        world.Step(Hold(0));
    }
    if (!insideSpike || mob.hp != hp0 - kTuning.shotDamage) {
        reason = "플레이어 샷이 가시 칸을 지나 가시 너머의 잡몹을 맞히지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// --- 연습 방 ------------------------------------------------------------------------------------------------

using loomzero::Ability;
using loomzero::DamageSource;
using loomzero::DummyFire;

// MutableTuning 을 쓰는 시험이 끝나면 기본값으로 되돌리는 보호 객체. 튜닝 저장소는 프로세스 전체가 공유하므로 시험이 값을 남기지 않게 한다
struct TuningGuard {
    TuningGuard() = default;
    TuningGuard(const TuningGuard&) = delete;
    TuningGuard& operator=(const TuningGuard&) = delete;
    ~TuningGuard() { loomzero::MutableTuning() = loomzero::kDefaultTuning; }
};

// 연습 표적과 플레이어가 마주 서는 방. 플레이어는 왼쪽, 표적은 오른쪽 바닥이다
constexpr std::string_view kDummyRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.P........d.......#\n"
    "####################\n";

bool RunTuningStorageTest(std::string& reason) {
    // kTuning 은 MutableTuning 저장소를 그대로 읽는다. 값을 바꾸면 몸통 물리가 따라가고, 보호 객체가 끝나면 기본값으로 돌아온다
    {
        TuningGuard guard;
        loomzero::MutableTuning().runSpeed = loomzero::kDefaultTuning.runSpeed * 0.5f;
        if (kTuning.runSpeed != loomzero::MutableTuning().runSpeed || kTuning.runSpeed == loomzero::kDefaultTuning.runSpeed) {
            reason = "kTuning 이 바꾼 튜닝 저장소를 읽지 않는다";
            return false;
        }
        loomzero::World world;
        if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        const float x0 = world.PlayerState().body.x;
        world.Step(Hold(1));
        if (std::fabs((world.PlayerState().body.x - x0) - PerTick(kTuning.runSpeed)) > kEps) {
            reason = "바꾼 달리기 속도가 한 틱 이동에 반영되지 않았다";
            return false;
        }
    }
    if (kTuning.runSpeed != loomzero::kDefaultTuning.runSpeed) {
        reason = "보호 객체가 끝났는데 튜닝이 기본값으로 돌아오지 않았다";
        return false;
    }
    return true;
}

bool RunAbilityDefaultsTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return false;
    }
    std::vector<std::string> names;
    for (int i = 0; i < loomzero::kAbilityCount; ++i) {
        const std::string name = loomzero::AbilityName(static_cast<Ability>(i));
        if (!world.HasAbility(static_cast<Ability>(i)) || name.empty() || std::find(names.begin(), names.end(), name) != names.end()) {
            reason = "어빌리티가 기본으로 켜져 있지 않거나 이름이 비었거나 겹친다: " + std::to_string(i);
            return false;
        }
        names.push_back(name);
    }
    // 어빌리티는 설정이라 Reset·다시 시작·스크립트 다시 읽기에도 그대로다
    world.SetAbility(Ability::Dash, false);
    world.SetAbility(Ability::Saber, false);
    std::string err;
    world.Reset();
    world.WarpTo(0, 3.0f * kTileSize, kFloorTop - kTuning.playerHeight * 0.5f);
    if (!world.ReloadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err)) {
        reason = err;
        return false;
    }
    for (int i = 0; i < loomzero::kAbilityCount; ++i) {
        const auto ability = static_cast<Ability>(i);
        if (world.HasAbility(ability) != (ability != Ability::Dash && ability != Ability::Saber)) {
            reason = "Reset·다시 시작·스크립트 다시 읽기가 어빌리티를 바꿨다: " + std::to_string(i);
            return false;
        }
    }
    return true;
}

// 서서 대시를 누르고 5틱 달린 거리를 distance 에 넣고, 대시 틱이 걸렸는지 돌려준다
bool RunDashFor(loomzero::World& world, float& distance) {
    const float x0 = world.PlayerState().body.x;
    world.Step(PressDash(1));
    const bool dashed = world.PlayerState().dashTicks > 0;
    for (int t = 0; t < 4; ++t) {
        world.Step(Hold(1));
    }
    distance = world.PlayerState().body.x - x0;
    return dashed;
}

bool RunAbilityDashTest(std::string& reason) {
    float onDistance = 0.0f;
    float offDistance = 0.0f;
    for (const bool on : {true, false}) {
        loomzero::World world;
        if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        world.SetAbility(Ability::Dash, on);
        if (RunDashFor(world, on ? onDistance : offDistance) != on) {
            reason = on ? "대시가 켜져 있는데 대시가 걸리지 않았다" : "대시가 꺼져 있는데 대시가 걸렸다";
            return false;
        }
        // 꺼져 있으면 대시 점프도 없다
        world.Step(PressJump(1));
        if (world.PlayerState().dashJump && !on) {
            reason = "대시가 꺼져 있는데 대시 점프가 걸렸다";
            return false;
        }
    }
    if (std::fabs(offDistance - 5.0f * PerTick(kTuning.runSpeed)) > kEps || onDistance <= offDistance) {
        reason = "대시를 끄면 달리기 속도로만 가야 하고 켜면 더 멀리 가야 한다";
        return false;
    }
    return true;
}

bool RunAbilityWallJumpTest(std::string& reason) {
    // 벽에 붙어 떨어지는 플레이어: 켜져 있으면 벽 미끄럼에 들어가 점프로 벽을 차고, 꺼져 있으면 아무것도 없다
    for (const bool on : {true, false}) {
        loomzero::World world;
        if (!MakeWorld(world, kLedgeRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        world.SetAbility(Ability::WallJump, on);
        PlacePlayer(world, 14.0f * kTileSize - kTuning.playerWidth, 5.0f * kTileSize);
        bool slid = false;
        for (int t = 0; t < 10; ++t) {
            world.Step(Hold(1));
            slid = slid || world.PlayerState().wallSliding;
        }
        const bool grounded = world.PlayerState().body.grounded;
        world.Step(PressJump(1));
        const bool kicked = world.PlayerState().kickTicks > 0;
        if (grounded || slid != on || kicked != on) {
            reason = std::string("벽점프 어빌리티 ") + (on ? "켬" : "끔") + ": 벽 미끄럼·벽점프 결과가 다르다";
            return false;
        }
    }
    return true;
}

bool RunAbilityShotTest(std::string& reason) {
    // 버스터를 끄면 샷도 충전도 없다
    {
        loomzero::World world;
        if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        world.SetAbility(Ability::Buster, false);
        world.Step(PressShot());
        for (int t = 0; t < kStayTicks; ++t) {
            world.Step(HoldShot());
            if (!world.Shots().empty() || world.PlayerState().charge != 0) {
                reason = "버스터가 꺼져 있는데 샷이 나갔거나 충전했다";
                return false;
            }
        }
        world.Step(Hold(0));
        if (!world.Shots().empty() || world.PlayerState().charge != 0) {
            reason = "버스터가 꺼져 있는데 뗀 샷 키가 샷을 쏘았다";
            return false;
        }
    }
    // 차지샷을 끄면 일반 샷만 나가고 충전 단계는 0 이다
    {
        loomzero::World world;
        if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        world.SetAbility(Ability::ChargeShot, false);
        world.Step(PressShot());
        if (world.Shots().size() != 1 || ChargedShots(world) != 0) {
            reason = "차지샷이 꺼져 있어도 눌렀을 때 일반 샷이 한 발 나가야 한다";
            return false;
        }
        for (int t = 0; t < kStayTicks; ++t) {
            world.Step(HoldShot());
            if (world.PlayerState().charge != 0) {
                reason = "차지샷이 꺼져 있는데 충전했다";
                return false;
            }
        }
        world.Step(Hold(0));
        if (ChargedShots(world) != 0) {
            reason = "차지샷이 꺼져 있는데 차지샷이 나갔다";
            return false;
        }
    }
    // 모으는 도중에 차지샷을 끄면 충전이 풀리고 떼도 차지샷이 나가지 않는다
    {
        loomzero::World world;
        if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        world.Step(PressShot());
        for (int t = 0; t < kTickLimit && world.PlayerState().charge < 2; ++t) {
            world.Step(HoldShot());
        }
        if (world.PlayerState().charge != 2) {
            reason = "검사 배치가 틀렸다: 충전이 다 차지 않았다";
            return false;
        }
        world.SetAbility(Ability::ChargeShot, false);
        world.Step(HoldShot());
        world.Step(Hold(0));
        if (world.PlayerState().charge != 0 || ChargedShots(world) != 0) {
            reason = "모으던 도중에 차지샷을 껐는데 충전이 남았거나 차지샷이 나갔다";
            return false;
        }
    }
    return true;
}

bool RunAbilitySaberTest(std::string& reason) {
    // 베기를 끄면 땅에서 베지 않는다
    for (const bool on : {true, false}) {
        loomzero::World world;
        if (!MakeSlashWorld(world, kSlashRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        world.SetAbility(Ability::Saber, on);
        world.Step(PressAttack());
        if (world.IsSwinging() != on) {
            reason = on ? "베기가 켜져 있는데 베지 않았다" : "베기가 꺼져 있는데 땅에서 베었다";
            return false;
        }
        if (!on) {
            for (int t = 0; t < 5; ++t) {
                world.Step(Hold(0));
            }
            if (!world.DamageLog().empty()) {
                reason = "베기가 꺼져 있는데 잡몹이 맞았다";
                return false;
            }
        }
    }
    // 공중에서도 베지 않고, 공중 베기만 끄면 땅 베기는 되고 공중 베기는 안 된다
    for (const bool saber : {false, true}) {
        for (const bool air : {true, false}) {
            loomzero::World world;
            if (!MakeSlashWorld(world, kSlashRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
                return false;
            }
            world.SetAbility(Ability::Saber, saber);
            world.SetAbility(Ability::AirSlash, air);
            PlacePlayer(world, 2.0f * kTileSize, 2.0f * kTileSize);
            world.Step(Hold(0));
            world.Step(Hold(0));
            if (world.PlayerState().body.grounded) {
                reason = "검사 배치가 틀렸다: 공중에 있지 않다";
                return false;
            }
            world.Step(PressAttack());
            if (world.IsSwinging() != (saber && air)) {
                reason = std::string("공중 베기(베기 ") + (saber ? "켬" : "끔") + ", 공중 베기 " + (air ? "켬" : "끔") + "): 결과가 다르다";
                return false;
            }
        }
    }
    // 땅 베기는 공중 베기 어빌리티와 상관없다
    {
        loomzero::World world;
        if (!MakeSlashWorld(world, kSlashRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        world.SetAbility(Ability::AirSlash, false);
        world.Step(PressAttack());
        if (!world.IsSwinging()) {
            reason = "공중 베기를 꺼도 땅 베기는 되어야 한다";
            return false;
        }
    }
    // 베기 연타를 끄면 1타가 2타로 이어지지 않는다(켜 두면 이어진다)
    for (const bool on : {true, false}) {
        loomzero::World world;
        if (!MakeSlashWorld(world, kSlashRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        world.SetAbility(Ability::SaberCombo, on);
        std::vector<SlashHit> hits;
        std::vector<std::string> tags;
        StepLogging(world, PressAttack(), hits, tags);
        StepLogging(world, Hold(0), hits, tags);
        StepLogging(world, PressAttack(), hits, tags);
        for (int t = 0; t < kStayTicks * 2; ++t) {
            StepLogging(world, Hold(0), hits, tags);
        }
        const std::vector<std::string> expected = on ? std::vector<std::string>{"slash1", "slash2"} : std::vector<std::string>{"slash1"};
        if (tags != expected) {
            reason = std::string("베기 연타 어빌리티 ") + (on ? "켬" : "끔") + ": 베기 태그 순서가 다르다";
            return false;
        }
    }
    return true;
}

bool RunGodModeTest(std::string& reason) {
    // 잡몹 접촉과 적 탄: 체력도 무적·밀림도 없다. 조절군으로 godMode 가 꺼져 있으면 맞는지 먼저 본다
    {
        ShooterOrder order;
        order.contact = 1;
        loomzero::World world;
        if (!MakeShooterWorld(world, order, kShotRoom, reason)) {
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        OverlapPlayerWithMob(world);
        world.Step(Hold(0));
        if (player.hp >= kTuning.playerMaxHp) {
            reason = "검사 배치가 틀렸다: godMode 가 꺼져 있는데 접촉으로 맞지 않았다";
            return false;
        }
        world.MutablePractice().godMode = true;
        world.SetPlayerHp(kTuning.playerMaxHp);
        if (!StepUntilVulnerable(world)) {
            reason = "무적이 끝나지 않았다";
            return false;
        }
        for (int t = 0; t < kStayTicks; ++t) {
            OverlapPlayerWithMob(world);
            world.Step(Hold(0));
            if (player.hp != kTuning.playerMaxHp || player.invulnTicks != 0 || player.hurtTicks != 0) {
                reason = "godMode 인데 잡몹 접촉에 맞았다";
                return false;
            }
        }
        order.velocity = {-kTuning.shotSpeed, 0.0f};
        order.damage = 1;
        const loomzero::Body& mob = (*world.Mobs().begin()).body;
        PlacePlayer(world, mob.x - 5.0f * kTileSize, kFloorTop - kTuning.playerHeight);
        world.Step(Hold(0));
        FireStep(world, order);
        loomzero::EnemyShot last;
        if (world.EnemyShots().empty() || !StepUntilNoEnemyShots(world, last)) {
            reason = "검사 배치가 틀렸다: 적 탄이 나가지 않았거나 사라지지 않았다";
            return false;
        }
        if (player.hp != kTuning.playerMaxHp || player.invulnTicks != 0 || player.deadTicks != 0) {
            reason = "godMode 인데 적 탄에 맞았다";
            return false;
        }
    }
    // 보스 공격 상자
    {
        loomzero::World world;
        std::string module(kRamScript);
        for (const loomzero::SpawnGlyph& glyph : loomzero::SpawnGlyphs()) {
            if (std::string_view(glyph.script) != "Boss") {
                module += "script " + std::string(glyph.script) + " { initial state Idle { } }\n";
            }
        }
        std::string err;
        if (!world.LoadSource(module, err) || !world.LoadRoomText("test", kRamRoom, err) || !world.LoadSprites(LoomZeroAssets(), err) ||
            BossIndex(world) < 0 || !StepUntilGrounded(world, Hold(0))) {
            reason = "검사 배치가 틀렸다: " + err;
            return false;
        }
        world.MutablePractice().godMode = true;
        const loomzero::Mob& boss = world.Mobs()[static_cast<size_t>(BossIndex(world))];
        const loomzero::Player& player = world.PlayerState();
        // 피격 판정의 오른쪽 끝을 보스 몸통 왼쪽 1px 밖에 둔다
        PlacePlayer(world, Left(boss.body) - 1.0f - (player.body.w + world.PlayerHurtBox().w) * 0.5f, kFloorTop - player.body.h);
        bool armedOnPlayer = false;
        for (int t = 0; t < kTickLimit / 2; ++t) {
            loomzero::HitBox box;
            armedOnPlayer = armedOnPlayer || (world.MobAttackBox(boss, box) && loomzero::BoxesOverlap(world.PlayerHurtBox(), box));
            world.Step(Hold(0));
            if (player.hp != kTuning.playerMaxHp) {
                reason = "godMode 인데 보스 공격 상자에 맞았다";
                return false;
            }
        }
        if (!armedOnPlayer) {
            reason = "검사 배치가 틀렸다: 공격 상자가 플레이어에 닿지 않았다";
            return false;
        }
    }
    // 가시는 피해가 없다
    {
        loomzero::World world;
        if (!MakeWorld(world, kSpikeRoom, reason)) {
            return false;
        }
        world.MutablePractice().godMode = true;
        PlaceOverSpikeFloor(world, kFloorTop - kTuning.playerHeight - 4.0f);
        for (int t = 0; t < kStayTicks; ++t) {
            world.Step(Hold(0));
            if (world.PlayerState().deadTicks != 0 || world.PlayerState().hp != kTuning.playerMaxHp) {
                reason = "godMode 인데 가시에 닿아 쓰러졌다";
                return false;
            }
        }
    }
    // 구덩이는 그대로 쓰러뜨리고, 다시 시작한 뒤에도 godMode 가 남는다
    {
        loomzero::World world;
        if (!MakeWorld(world, kPitRoom, reason)) {
            return false;
        }
        world.MutablePractice().godMode = true;
        PlaceOverPit(world);
        const loomzero::Room& room = world.CurrentRoom();
        const int fall = TicksToFallBelow(Top(world.PlayerState().body), room.PixelHeight());
        for (int t = 0; t < fall + 1; ++t) {
            world.Step(Hold(0));
        }
        if (world.PlayerState().deadTicks == 0) {
            reason = "godMode 인데 구덩이에 떨어진 플레이어가 쓰러지지 않았다";
            return false;
        }
        for (int t = 0; t < kTuning.respawnTicks + 2; ++t) {
            world.Step(Hold(0));
        }
        if (world.PlayerState().deadTicks != 0 || world.PlayerState().hp != kTuning.playerMaxHp || !world.Practice().godMode) {
            reason = "구덩이에서 쓰러진 뒤 다시 시작하지 않았거나 godMode 가 풀렸다";
            return false;
        }
    }
    return true;
}

bool RunMobsInvincibleTest(std::string& reason) {
    loomzero::World world;
    if (!MakeSlashWorld(world, kSlashRoom, reason) || !StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: " + reason;
        return false;
    }
    const loomzero::Mob& mob = *world.Mobs().begin();
    world.SetMobHp(0, 1);
    world.MutablePractice().mobsInvincible = true;
    world.DamageMob(0, 99);
    if (LiveMobs(world) != 1 || mob.hp != 1 || mob.flashTicks != kTuning.hitFlashTicks || world.DamageLog().size() != 1 ||
        world.DamageLog().front().damage != 99 || !world.Explosions().empty()) {
        reason = "무적인 잡몹이 체력을 잃었거나 번쩍이지 않았거나 피해 기록이 남지 않았다";
        return false;
    }
    // 샷과 베기도 체력을 깎지 않고 기록만 남긴다
    world.Step(PressShot());
    world.Step(Hold(0));
    world.Step(PressAttack());
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
    }
    bool saber = false;
    bool shot = false;
    for (const loomzero::DamageRecord& r : world.DamageLog()) {
        saber = saber || r.source == DamageSource::Saber;
        shot = shot || r.source == DamageSource::Shot;
    }
    if (LiveMobs(world) != 1 || mob.hp != 1 || !saber || !shot) {
        reason = "무적인 잡몹이 샷·베기에 체력을 잃었거나 기록이 남지 않았다";
        return false;
    }
    // 끄면 같은 피해로 쓰러진다
    world.MutablePractice().mobsInvincible = false;
    world.DamageMob(0, 1);
    if (LiveMobs(world) != 0 || world.Explosions().empty()) {
        reason = "무적을 껐는데 잡몹이 쓰러지지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunKillMobAtTest(std::string& reason) {
    loomzero::World world;
    if (!MakeSlashWorld(world, kSlashRoom, reason) || !StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: " + reason;
        return false;
    }
    if (!world.SpawnDebugMob("Walker", 10.0f * kTileSize, kFloorTop)) {
        reason = "검사 배치가 틀렸다: 디버그 잡몹을 띄우지 못했다";
        return false;
    }
    world.Step(Hold(0));
    const size_t count = LiveMobs(world);
    // 무적이어도 하나만 쓰러지고 폭발이 남으며 피해 기록은 남지 않는다
    world.MutablePractice().mobsInvincible = true;
    world.KillMobAt(0);
    if (LiveMobs(world) != count - 1 || world.Explosions().empty() || !world.DamageLog().empty()) {
        reason = "KillMobAt 이 무적에서 잡몹 하나를 쓰러뜨리지 않았거나 피해 기록을 남겼다";
        return false;
    }
    world.KillMobAt(1000);
    if (LiveMobs(world) != count - 1) {
        reason = "KillMobAt 이 범위 밖 칸에서 잡몹을 지웠다";
        return false;
    }
    // RespawnPlayer 는 지금 튜닝 체력으로 다시 시작한다
    loomzero::Tuning& tuning = loomzero::MutableTuning();
    const loomzero::Tuning saved = tuning;
    tuning.playerMaxHp = saved.playerMaxHp + 3;
    world.RespawnPlayer();
    const bool ok = world.PlayerState().hp == tuning.playerMaxHp;
    tuning = saved;
    if (!ok) {
        reason = "RespawnPlayer 가 바뀐 최대 체력으로 시작하지 않았다";
        return false;
    }
    return true;
}

bool RunDamageLogTest(std::string& reason) {
    loomzero::World world;
    if (!MakeSlashWorld(world, kSlashRoom, reason) || !StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: " + reason;
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const int instance = (*world.Mobs().begin()).instance;
    // 기록이 정확히 하나이고 출처·피해·잡몹·틱이 맞는지
    auto only = [&](DamageSource source, int damage, const char* what) {
        const auto& log = world.DamageLog();
        if (log.size() != 1 || log[0].source != source || log[0].damage != damage || log[0].mobInstance != instance ||
            log[0].tick != world.TickCount()) {
            reason = std::string(what) + ": 피해 기록이 하나가 아니거나 출처·피해·잡몹·틱이 다르다";
            return false;
        }
        return true;
    };
    world.DamageMob(0, 3);
    if (!only(DamageSource::Debug, 3, "DamageMob")) {
        return false;
    }
    world.ClearDamageLog();
    world.Step(PressShot());
    if (!only(DamageSource::Shot, kTuning.shotDamage, "일반 샷")) {
        return false;
    }
    // 차지샷: 모아서 뗀다
    for (int t = 0; t < kTickLimit && player.charge < 2; ++t) {
        world.Step(HoldShot());
    }
    world.ClearDamageLog();
    world.Step(Hold(0));
    if (!only(DamageSource::ChargedShot, kTuning.chargedShotDamage, "차지샷")) {
        return false;
    }
    // 베기: 한 번 베면 한 번 기록되고 피해는 그 베기의 피해다. 차지샷이 건 표식이 다 지난 뒤에 벤다(격발의 Mark 기록은 mark_burst 가 본다)
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
    }
    for (int t = 0; t < kTickLimit && (*world.Mobs().begin()).markTicks > 0; ++t) {
        world.Step(Hold(0));
    }
    world.ClearDamageLog();
    world.Step(PressAttack());
    const int slashDamage = player.swing.damage;
    for (int t = 0; t < kTickLimit && world.IsSwinging(); ++t) {
        world.Step(Hold(0));
    }
    if (slashDamage <= 0 || world.DamageLog().size() != 1 || world.DamageLog()[0].source != DamageSource::Saber ||
        world.DamageLog()[0].damage != slashDamage) {
        reason = "베기가 Saber 출처로 한 번 기록되지 않았다";
        return false;
    }
    // 다시 시작은 기록을 지우지 않고 Reset 은 지운다
    world.WarpTo(0, 3.0f * kTileSize, kFloorTop - kTuning.playerHeight * 0.5f);
    if (world.DamageLog().size() != 1) {
        reason = "다시 시작이 피해 기록을 지웠다";
        return false;
    }
    world.Reset();
    if (!world.DamageLog().empty()) {
        reason = "Reset 이 피해 기록을 지우지 않았다";
        return false;
    }
    // 틱마다 한 번씩 맞히면 창 길이만큼의 기록만 남고, 남은 것은 창 안의 최근 기록이다
    world.Step(Hold(0));
    for (int64_t t = 0; t < loomzero::kDamageLogTicks + 20; ++t) {
        if (LiveMobs(world) == 0) {
            reason = "검사 배치가 틀렸다: 잡몹이 사라졌다";
            return false;
        }
        world.DamageMob(0, 1);
        world.Step(Hold(0));
    }
    const auto& log = world.DamageLog();
    const int64_t last = world.TickCount() - 1;
    if (static_cast<int64_t>(log.size()) != loomzero::kDamageLogTicks || log.back().tick != last ||
        log.front().tick != last - loomzero::kDamageLogTicks + 1) {
        reason = "피해 기록이 창 길이만큼의 최근 기록만 남기지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunSpawnDebugMobTest(std::string& reason) {
    // 화면 밖 먼 곳에 띄워도 지워지지 않고, 발이 주어진 높이에 서며, 플레이어 쪽을 보고, 스폰 지점에 묶이지 않는다
    {
        loomzero::World world;
        if (!MakeWorld(world, kWideRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        const float x = 50.0f * kTileSize + 8.0f;
        if (!world.SpawnDebugMob("Walker", x, kFloorTop)) {
            reason = "SpawnDebugMob 이 Walker 를 띄우지 못했다";
            return false;
        }
        for (int t = 0; t < kStayTicks; ++t) {
            world.Step(Hold(0));
        }
        const loomzero::Mob* found = nullptr;
        for (const loomzero::Mob& mob : world.Mobs()) {
            if (mob.debug) {
                found = &mob;
            }
        }
        if (found == nullptr || x < static_cast<float>(world.CameraX() + loomzero::kVirtualWidth) + kTuning.cullMargin) {
            reason = "화면 밖의 디버그 잡몹이 지워졌거나 검사 배치가 틀렸다";
            return false;
        }
        if (!found->body.grounded || std::fabs(Bottom(found->body) - kFloorTop) > kEps || found->body.facing != -1 || found->spawnPoint != -1 ||
            found->boss || world.MobScript(*found) != "Walker") {
            reason = "디버그 잡몹의 발 높이·바라보는 쪽·스폰 지점·스크립트 이름이 다르다";
            return false;
        }
    }
    // 방 아래로 빠지면 폭발 없이 지워진다
    {
        loomzero::World world;
        if (!MakeWorld(world, kPitRoom, reason)) {
            return false;
        }
        const float pitCenter = framework::TileOrigin(kPitFirstTx, kTileSize) +
                                static_cast<float>((kPitLastTx - kPitFirstTx + 1) * kTileSize) * 0.5f;
        if (!world.SpawnDebugMob("Walker", pitCenter, kFloorTop)) {
            reason = "SpawnDebugMob 이 구덩이 위에 띄우지 못했다";
            return false;
        }
        auto debugMobs = [&]() {
            int n = 0;
            for (const loomzero::Mob& mob : world.Mobs()) {
                n += mob.debug ? 1 : 0;
            }
            return n;
        };
        world.Step(Hold(0));
        if (debugMobs() != 1) {
            reason = "구덩이 위에 띄운 디버그 잡몹이 떨어지기 전에 지워졌다";
            return false;
        }
        for (int t = 0; t < kTickLimit && debugMobs() != 0; ++t) {
            world.Step(Hold(0));
        }
        if (debugMobs() != 0 || !world.Explosions().empty()) {
            reason = "방 아래로 빠진 디버그 잡몹이 폭발 없이 지워지지 않았다";
            return false;
        }
    }
    // 보스 스크립트는 boss 로 띄운다. 방에 보스 스폰이 없으니 문은 잠기지 않고, 쓰러져도 처치 기록이 남지 않는다. 모르는 스크립트는 실패한다
    {
        loomzero::World world;
        if (!MakeWorld(world, kFlatRoom, reason)) {
            return false;
        }
        const size_t before = world.Mobs().Size();
        if (world.SpawnDebugMob("Ghost", 100.0f, kFloorTop) || world.SpawnDebugMob("Player", 100.0f, kFloorTop) || world.Mobs().Size() != before) {
            reason = "SpawnGlyphs 표에 없는 스크립트를 띄웠다";
            return false;
        }
        if (!world.SpawnDebugMob("Boss", 200.0f, kFloorTop) || world.FindBoss() == nullptr || !world.FindBoss()->debug || world.DoorsLocked()) {
            reason = "Boss 를 boss 로 띄우지 못했거나 문이 잠겼다";
            return false;
        }
        world.KillAllMobs();
        if (LiveMobs(world) != 0 || world.BossDefeated(0) || world.Explosions().size() < 5) {
            reason = "디버그 보스를 쓰러뜨렸는데 폭발이 없거나 처치가 기록됐다";
            return false;
        }
    }
    return true;
}

bool RunMobControlTest(std::string& reason) {
    // 지우기는 폭발이 없고, 쓰러뜨리기는 잡몹마다 폭발이 남는다
    loomzero::World world;
    if (!MakeSlashWorld(world, kSlashRoom, reason) || !StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: " + reason;
        return false;
    }
    for (int i = 0; i < 2; ++i) {
        if (!world.SpawnDebugMob("Walker", 10.0f * kTileSize + static_cast<float>(i) * kTileSize, kFloorTop)) {
            reason = "검사 배치가 틀렸다: 디버그 잡몹을 띄우지 못했다";
            return false;
        }
    }
    world.Step(Hold(0));
    const size_t count = LiveMobs(world);
    if (count != 3) {
        reason = "검사 배치가 틀렸다: 잡몹이 셋이 아니다";
        return false;
    }
    world.SetMobHp(0, 7);
    if ((*world.Mobs().begin()).hp != 7 || (*world.Mobs().begin()).maxHp < 7) {
        reason = "SetMobHp 가 체력을 정하지 않았다";
        return false;
    }
    world.SetMobHp(0, -4);
    if ((*world.Mobs().begin()).hp != 1) {
        reason = "SetMobHp 가 체력을 1 이상으로 자르지 않았다";
        return false;
    }
    world.KillAllMobs();
    if (LiveMobs(world) != 0 || world.Explosions().size() < count) {
        reason = "KillAllMobs 가 잡몹을 쓰러뜨린 폭발을 남기지 않았다";
        return false;
    }
    world.WarpTo(0, 3.0f * kTileSize, kFloorTop - kTuning.playerHeight * 0.5f);
    if (!world.SpawnDebugMob("Walker", 10.0f * kTileSize, kFloorTop)) {
        reason = "검사 배치가 틀렸다: 디버그 잡몹을 띄우지 못했다";
        return false;
    }
    world.DespawnAllMobs();
    if (LiveMobs(world) != 0 || !world.Explosions().empty()) {
        reason = "DespawnAllMobs 가 잡몹을 남겼거나 폭발을 남겼다";
        return false;
    }
    // 보스 방: 지우면 처치가 기록되지 않고, 쓰러뜨리면 기록돼 문이 열린다
    for (const bool kill : {false, true}) {
        loomzero::World arena;
        std::string err;
        if (!arena.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) || !arena.LoadRooms(BossRooms(), err)) {
            reason = err;
            return false;
        }
        const float doorX = framework::CenterFromMinEdge(static_cast<float>(kTileSize), kTuning.playerWidth);
        arena.WarpTo(kArenaIndex, doorX, kFloorTop - kTuning.playerHeight * 0.5f);
        if (BossIndex(arena) < 0 || !arena.DoorsLocked()) {
            reason = "검사 배치가 틀렸다: 보스 방에 보스가 없다";
            return false;
        }
        if (kill) {
            arena.KillAllMobs();
        } else {
            arena.DespawnAllMobs();
        }
        const bool defeated = arena.BossDefeated(kArenaIndex);
        const bool exploded = !arena.Explosions().empty();
        if (defeated != kill || arena.DoorsLocked() == kill || BossIndex(arena) >= 0 || exploded != kill) {
            reason = kill ? "KillAllMobs 가 보스 처치를 기록하지 않았거나 폭발이 없다" : "DespawnAllMobs 가 보스 처치를 기록했거나 폭발을 남겼다";
            return false;
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunPlayerHpAndRespawnHereTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kPitRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    world.SetPlayerHp(0);
    if (player.hp != 1) {
        reason = "SetPlayerHp(0) 이 1 로 자르지 않았다";
        return false;
    }
    world.SetPlayerHp(kTuning.playerMaxHp + 5);
    if (player.hp != kTuning.playerMaxHp) {
        reason = "SetPlayerHp 가 최대 체력으로 자르지 않았다";
        return false;
    }
    world.SetPlayerHp(2);
    if (player.hp != 2) {
        reason = "SetPlayerHp 가 체력을 정하지 않았다";
        return false;
    }
    // 지금 자리와 바라보는 쪽이 다시 시작 자리가 된다
    for (int t = 0; t < 5; ++t) {
        world.Step(Hold(-1));
    }
    world.Step(Hold(0));
    const float x = player.body.x;
    const float feet = Bottom(player.body);
    world.SetRespawnHere();
    PlaceOverPit(world);
    for (int t = 0; t < kTickLimit && player.deadTicks == 0; ++t) {
        world.Step(Hold(0));
    }
    if (player.deadTicks == 0) {
        reason = "검사 배치가 틀렸다: 구덩이에 떨어져도 쓰러지지 않았다";
        return false;
    }
    for (int t = 0; t < kTuning.respawnTicks + 2 && player.deadTicks != 0; ++t) {
        world.Step(Hold(0));
    }
    if (player.deadTicks != 0 || std::fabs(player.body.x - x) > kEps || std::fabs(Bottom(player.body) - feet) > kEps ||
        player.body.facing != -1 || player.hp != kTuning.playerMaxHp) {
        reason = "SetRespawnHere 자리에서 다시 시작하지 않았다";
        return false;
    }
    // 쓰러져 있는 동안은 체력을 바꾸지 않는다
    PlaceOverPit(world);
    for (int t = 0; t < kTickLimit && player.deadTicks == 0; ++t) {
        world.Step(Hold(0));
    }
    world.SetPlayerHp(5);
    if (player.hp != 0) {
        reason = "쓰러져 있는 플레이어의 체력을 바꿨다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 워프 시험 방. 가로 20칸 x 세로 10칸이고 왼쪽·오른쪽 끝 열의 5~8번째 줄이 문(left·right 글자)이며 8번째 줄 안쪽을 row8 로 정한다
std::string WarpRoomText(char left, char right, std::string_view row8) {
    std::string text(kFlatRoom.substr(0, 5 * 21));
    const std::string open(18, '.');
    for (int row = 5; row < 8; ++row) {
        text += std::string(1, left) + open + std::string(1, right) + "\n";
    }
    text += std::string(1, left) + std::string(row8) + std::string(1, right) + "\n";
    text += "####################\n";
    return text;
}

// Q(오른쪽 문만) - Mid(양쪽 문) - S(시작점, 양쪽 문, 진입점이 있을 수 있다) - M(왼쪽 문만), 문이 없는 Plain, 진입점 E 만 있는 EntryRoom
std::vector<loomzero::RoomSource> WarpRooms(bool withEntry) {
    std::string sRow(18, '.');
    sRow[1] = 'P';
    if (withEntry) {
        sRow[9] = 'E';
    }
    std::string plain(kFlatRoom);
    plain[plain.find('P')] = '.';
    std::string entryRoom(kFlatRoom);
    entryRoom[entryRoom.find('P')] = 'E';
    const std::string open(18, '.');
    return {
        {"Q", WarpRoomText('#', '|', open) + "\nright = Mid\n"},
        {"Mid", WarpRoomText('|', '|', open) + "\nleft = Q\nright = S\n"},
        {"S", WarpRoomText('|', '|', sRow) + "\nleft = Mid\nright = M\n"},
        {"M", WarpRoomText('|', '#', open) + "\nleft = S\n"},
        {"Plain", plain},
        {"EntryRoom", entryRoom},
    };
}

bool RunWarpToRoomTest(std::string& reason) {
    for (const bool withEntry : {true, false}) {
        loomzero::World world;
        std::string err;
        if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) || !world.LoadRooms(WarpRooms(withEntry), err)) {
            reason = err;
            return false;
        }
        if (world.FindRoomIndex("Nope") != -1 || world.FindRoomIndex("S") != 2) {
            reason = "FindRoomIndex 가 방 이름의 인덱스를 돌려주지 않았다";
            return false;
        }
        const loomzero::Body& body = world.PlayerState().body;
        // edge: 'c' 몸통 가운데 x, 'l' 왼쪽 끝, 'r' 오른쪽 끝이 want 이고 발이 kFloorTop 이어야 한다
        auto warp = [&](const char* name, char edge, float want, const char* what) {
            const int index = world.FindRoomIndex(name);
            world.WarpToRoom(index);
            const float x = edge == 'c' ? body.x : (edge == 'l' ? Left(body) : Right(body));
            if (world.CurrentRoomIndex() != index || std::fabs(x - want) > kEps || std::fabs(Bottom(body) - kFloorTop) > kEps) {
                reason = std::string(withEntry ? "진입점 있는 묶음: " : "진입점 없는 묶음: ") + what + " 자리가 다르다";
                return false;
            }
            return true;
        };
        // 진입점이 시작점보다 먼저이고, 문이 양쪽이면 왼쪽 문이 먼저다
        if (!warp("S", 'c', framework::TileCenter(withEntry ? 10 : 2, kTileSize), "진입점 또는 시작점") ||
            !warp("Mid", 'l', framework::TileOrigin(1, kTileSize), "왼쪽 문 안쪽") ||
            !warp("M", 'l', framework::TileOrigin(1, kTileSize), "왼쪽 문 안쪽(M)") ||
            !warp("Q", 'r', framework::TileOrigin(19, kTileSize), "오른쪽 문 안쪽") ||
            !warp("Plain", 'c', framework::TileCenter(10, kTileSize), "방 가운데 바닥") ||
            !warp("EntryRoom", 'c', framework::TileCenter(2, kTileSize), "진입점만 있는 방")) {
            return false;
        }
        // 범위 밖 인덱스는 아무것도 하지 않는다
        const int here = world.CurrentRoomIndex();
        world.WarpToRoom(-1);
        world.WarpToRoom(100);
        if (world.CurrentRoomIndex() != here) {
            reason = "범위 밖 방으로 워프했다";
            return false;
        }
    }
    return true;
}

bool RunEntryParseTest(std::string& reason) {
    // 방 텍스트 'E': 빈칸이고 진입점이 된다. 없으면 -1, 한 방에 둘이면 오류다
    std::string text(kFlatRoom);
    loomzero::Room room;
    std::string err;
    if (!loomzero::ParseRoom("x", text, room, err) || room.entryTx != -1 || room.entryTy != -1) {
        reason = "진입점이 없는 방의 진입점이 -1 이 아니다";
        return false;
    }
    text[text.find("#.P") + 1] = 'E';
    if (!loomzero::ParseRoom("x", text, room, err) || room.entryTx != 1 || room.entryTy != 8 ||
        room.ShapeAt(1, 8) != framework::TileShape::Empty) {
        reason = "방 텍스트 E 가 진입점으로 읽히지 않았다: " + err;
        return false;
    }
    text[text.find("#.P") + 10] = 'E';
    if (loomzero::ParseRoom("x", text, room, err) || err.find("한 개까지") == std::string::npos) {
        reason = "진입점 둘을 받아들였거나 오류가 다르다: " + err;
        return false;
    }
    // LDtk Entry·Dummy 엔티티: 같은 내용이면 같은 방이고, Entry 가 둘이면 오류다
    std::string one(kFlatRoom);
    one[one.find("#.P") + 4] = 'E';
    one[one.find("#.P") + 1] = 'd';
    const LdtkLevel level = LdtkLevelFromText("E", one);
    std::vector<loomzero::Room> fromLdtk;
    loomzero::Room fromText;
    if (!loomzero::ParseRoom("E", one, fromText, err) || !loomzero::AppendLdtkRooms("test.ldtk", LdtkProjectJson({level}), fromLdtk, err) ||
        fromLdtk.size() != 1 || fromLdtk[0] != fromText || fromLdtk[0].entryTx < 0 || fromLdtk[0].spawns.size() != 1 ||
        fromLdtk[0].spawns[0].script != "Dummy") {
        reason = "LDtk Entry·Dummy 엔티티와 방 텍스트 E·d 가 같은 방이 아니다: " + err;
        return false;
    }
    LdtkLevel two = level;
    two.entities.push_back(LdtkEntityAt("Entry", 12, 8, 0.5f, 1.0f));
    fromLdtk.clear();
    if (loomzero::AppendLdtkRooms("test.ldtk", LdtkProjectJson({two}), fromLdtk, err) || err.find("Entry 엔티티는 한 개까지") == std::string::npos) {
        reason = "Entry 엔티티 둘을 받아들였거나 오류가 다르다: " + err;
        return false;
    }
    return true;
}

bool RunPracticeRoomProjectTest(std::string& reason) {
    loomzero::World world;
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) ||
        !world.LoadRoomDirectory(fs::path(LOOM_LOOMZERO_DIR) / "Rooms", err) || !world.LoadSprites(LoomZeroAssets(), err)) {
        reason = err;
        return false;
    }
    const int index = world.FindRoomIndex("Practice");
    if (index < 0) {
        reason = "Practice 방이 없다";
        return false;
    }
    const loomzero::Room& room = world.Rooms()[static_cast<size_t>(index)];
    if (!room.doors.empty() || room.hasStart || room.entryTx < 0 || room.bossSpawn >= 0 || index == world.CurrentRoomIndex()) {
        reason = "Practice 방은 문·시작점·보스 없이 Entry 만 가진 별도 방이어야 한다";
        return false;
    }
    for (const loomzero::Room& other : world.Rooms()) {
        for (const loomzero::Door& door : other.doors) {
            if (door.target == "Practice") {
                reason = "다른 방의 문이 Practice 로 이어진다";
                return false;
            }
        }
    }
    // 바닥 줄은 모두 고체이고 가시가 없다
    for (int tx = 0; tx < room.width; ++tx) {
        if (room.tiles[static_cast<size_t>((room.height - 1) * room.width + tx)] != loomzero::Tile::Solid) {
            reason = "Practice 바닥 줄에 고체가 아닌 칸이 있다: " + std::to_string(tx);
            return false;
        }
    }
    if (std::any_of(room.tiles.begin(), room.tiles.end(), [](loomzero::Tile t) { return t == loomzero::Tile::Spike; })) {
        reason = "Practice 방에 가시가 있다";
        return false;
    }
    int dummies = 0;
    for (const loomzero::SpawnPoint& spawn : room.spawns) {
        dummies += spawn.script == "Dummy" ? 1 : 0;
    }
    if (dummies != 1 || room.torches.empty()) {
        reason = "Practice 방에 Dummy 가 하나, 횃불이 하나 이상 있어야 한다";
        return false;
    }
    // 워프하면 진입점 위에 서고, 표적 쪽으로 가면 표적이 나온다
    world.WarpToRoom(index);
    if (world.CurrentRoomIndex() != index || !StepUntilGrounded(world, Hold(0)) ||
        std::fabs(world.PlayerState().body.x - framework::TileCenter(room.entryTx, kTileSize)) > kEps) {
        reason = "Practice 로 워프해 진입점에 서지 않았다";
        return false;
    }
    for (const loomzero::SpawnPoint& spawn : room.spawns) {
        if (spawn.script == "Dummy") {
            world.TeleportPlayer(framework::TileCenter(spawn.tx, kTileSize) - 3.0f * kTileSize, world.PlayerState().body.y);
        }
    }
    for (int t = 0; t < 5; ++t) {
        world.Step(Hold(0));
    }
    bool found = false;
    for (const loomzero::Mob& mob : world.Mobs()) {
        found = found || world.MobScript(mob) == "Dummy";
    }
    if (!found) {
        reason = "Practice 의 Dummy 가 나오지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 연습 표적 시험. 새 탄이 생긴 틱마다 그 탄들을 모은다
struct FireEvent {
    int tick = 0;
    std::vector<loomzero::EnemyShot> shots;
};

// ticks 틱을 돌린다. 이 호출의 첫 틱 번호는 firstTick 이다
void CollectFires(loomzero::World& world, int ticks, std::vector<FireEvent>& events, int firstTick = 1) {
    for (int t = 0; t < ticks; ++t) {
        const size_t before = world.EnemyShots().size();
        world.Step(Hold(0));
        if (world.EnemyShots().size() > before) {
            events.push_back({firstTick + t, {world.EnemyShots().begin() + static_cast<std::ptrdiff_t>(before), world.EnemyShots().end()}});
        }
    }
}

// 표적과 플레이어가 마주 선 방. 탄이 플레이어에 닿기 전에 시험이 끝나도록 느린 탄속(튜닝 샷 속도의 일부)을 쓴다
bool MakeDummyWorld(loomzero::World& world, DummyFire mode, int interval, std::string& reason) {
    if (!MakeWorld(world, kDummyRoom, reason)) {
        return false;
    }
    loomzero::PracticeSettings& s = world.MutablePractice();
    s.dummyFire = mode;
    s.dummyFireIntervalTicks = interval;
    s.dummyShotSpeed = kTuning.shotSpeed * 0.25f;
    s.dummyShotDamage = 1;
    s.dummySpreadCount = 4;
    s.dummySpreadDeg = 12.0f;
    return true;
}

// 원의 각도 차이를 (-pi, pi] 로 줄인다
float WrapAngle(float angle) { return std::remainder(angle, 2.0f * std::numbers::pi_v<float>); }

bool RunDummyFireModesTest(std::string& reason) {
    constexpr int kInterval = 12;
    constexpr int kObserve = kInterval * 3 + kInterval / 2 + 1;
    for (const DummyFire mode : {DummyFire::None, DummyFire::Straight, DummyFire::Aimed, DummyFire::Spread}) {
        loomzero::World world;
        if (!MakeDummyWorld(world, mode, kInterval, reason)) {
            return false;
        }
        std::vector<FireEvent> events;
        CollectFires(world, kObserve, events);
        if (LiveMobs(world) != 1) {
            reason = "검사 배치가 틀렸다: 표적이 하나 나오지 않았다";
            return false;
        }
        const loomzero::Mob& dummy = *world.Mobs().begin();
        if (dummy.hp != world.Practice().dummyHp || dummy.maxHp != world.Practice().dummyHp) {
            reason = "표적 체력이 연습 설정과 다르다";
            return false;
        }
        const size_t expectEvents = mode == DummyFire::None ? 0 : 3;
        if (events.size() != expectEvents) {
            reason = std::string(loomzero::DummyFireName(mode)) + ": 쏜 횟수가 " + std::to_string(events.size()) + " 로 기대 " +
                     std::to_string(expectEvents) + " 와 다르다";
            return false;
        }
        const float speed = world.Practice().dummyShotSpeed;
        const loomzero::Body& player = world.PlayerState().body;
        const float toX = player.x - dummy.body.x;
        const float toY = player.y - dummy.body.y;
        for (const FireEvent& event : events) {
            const size_t expectShots = mode == DummyFire::Spread ? static_cast<size_t>(world.Practice().dummySpreadCount) : 1;
            if (event.shots.size() != expectShots) {
                reason = "한 번에 나간 탄 수가 다르다";
                return false;
            }
            for (const loomzero::EnemyShot& shot : event.shots) {
                if (std::fabs(std::hypot(shot.vx, shot.vy) - speed) > 0.01f || shot.damage != world.Practice().dummyShotDamage) {
                    reason = "탄의 속력이나 피해가 설정과 다르다";
                    return false;
                }
            }
            if (mode == DummyFire::Straight) {
                const loomzero::EnemyShot& shot = event.shots[0];
                if (std::fabs(shot.vy) > kEps || shot.vx * static_cast<float>(dummy.body.facing) <= 0.0f || toX * shot.vx <= 0.0f) {
                    reason = "곧은 탄이 수평으로 바라보는 쪽(플레이어 쪽)으로 나가지 않았다";
                    return false;
                }
            } else if (mode == DummyFire::Aimed) {
                const loomzero::EnemyShot& shot = event.shots[0];
                const float cross = shot.vx * toY - shot.vy * toX;
                if (std::fabs(cross) > 0.001f * speed * std::hypot(toX, toY) || shot.vx * toX + shot.vy * toY <= 0.0f) {
                    reason = "조준 탄이 플레이어 쪽으로 나가지 않았다";
                    return false;
                }
            } else if (mode == DummyFire::Spread) {
                // 탄은 플레이어 쪽을 가운데로 spreadDeg 간격이다
                const float step = world.Practice().dummySpreadDeg * std::numbers::pi_v<float> / 180.0f;
                const float aimed = std::atan2(toY, toX);
                const float mid = static_cast<float>(event.shots.size() - 1) * 0.5f;
                for (size_t i = 0; i < event.shots.size(); ++i) {
                    const float angle = std::atan2(event.shots[i].vy, event.shots[i].vx);
                    if (std::fabs(WrapAngle(angle - aimed) - step * (static_cast<float>(i) - mid)) > 0.001f) {
                        reason = "부채꼴 탄의 각도가 플레이어 쪽을 가운데로 한 설정 간격과 다르다";
                        return false;
                    }
                }
            }
        }
    }
    return true;
}

bool RunDummySettingsLiveTest(std::string& reason) {
    constexpr int kInterval = 12;
    loomzero::World world;
    if (!MakeDummyWorld(world, DummyFire::Straight, kInterval, reason)) {
        return false;
    }
    loomzero::PracticeSettings& s = world.MutablePractice();
    s.dummyContactDamage = 2;
    world.Step(Hold(0));
    const loomzero::Mob& dummy = *world.Mobs().begin();
    if (dummy.contactDamage != 2) {
        reason = "표적 접촉 피해가 연습 설정과 다르다";
        return false;
    }
    // 간격은 다음 주기부터, 쏘는 방식은 다음 발사부터, 접촉 피해는 다음 주기부터 따라간다
    s.dummyFireIntervalTicks = kInterval * 3;
    std::vector<FireEvent> events;
    CollectFires(world, kInterval + 2, events, 2);
    if (events.size() != 1 || events[0].shots.size() != 1) {
        reason = "첫 발사가 처음 간격으로 나가지 않았다";
        return false;
    }
    s.dummyFire = DummyFire::Spread;
    s.dummyContactDamage = 3;
    CollectFires(world, kInterval * 3 + 2, events, kInterval + 4);
    if (events.size() != 2 || events[1].shots.size() != static_cast<size_t>(s.dummySpreadCount) ||
        std::abs((events[1].tick - events[0].tick) - kInterval * 3) > 1) {
        reason = "바꾼 간격·발사 방식이 다음 발사에 반영되지 않았다";
        return false;
    }
    if (dummy.contactDamage != 3) {
        reason = "바꾼 접촉 피해가 다음 주기에 반영되지 않았다";
        return false;
    }
    // 연습 설정은 Reset·다시 시작·스크립트 다시 읽기에도 남는다
    s.godMode = true;
    s.mobsInvincible = true;
    std::string err;
    world.Reset();
    world.WarpTo(0, 3.0f * kTileSize, kFloorTop - kTuning.playerHeight * 0.5f);
    if (!world.ReloadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err)) {
        reason = err;
        return false;
    }
    if (!world.Practice().godMode || !world.Practice().mobsInvincible || world.Practice().dummyFire != DummyFire::Spread ||
        world.Practice().dummyFireIntervalTicks != kInterval * 3) {
        reason = "연습 설정이 Reset·다시 시작·스크립트 다시 읽기에 바뀌었다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 연출 카메라를 스크립트로 거는 플레이어. 점프는 확대 보간, 대시는 지금 자리로 초점, 샷은 바로 되돌리기다
constexpr std::string_view kCameraScript = R"(
script Player
{
    const float ZOOM = 2.0;
    const int ZOOM_TICKS = 10;

    on JumpPressed
    {
        CameraZoom(ZOOM, ZOOM_TICKS);
    }

    on DashPressed
    {
        CameraFocus(PlayerPos(), 0);
    }

    on ShotPressed
    {
        CameraFollow(0);
        CameraZoom(1.0, 0);
    }

    initial state Idle
    {
    }
}
)";
// kCameraScript 의 값(스크립트가 원본이다)
constexpr float kCameraScriptZoom = 2.0f;
constexpr int kCameraScriptTicks = 10;

// 줌 아웃해도 방 안에 드는 넓은 방(화면의 3배 x 2배 칸). 플레이어는 바닥 가운데에서 시작한다
std::string WideCameraRoom() {
    const int w = loomzero::kViewTilesX * 3;
    const int h = loomzero::kViewTilesY * 2;
    std::string text;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const bool wall = x == 0 || x == w - 1 || y == 0 || y == h - 1;
            text += wall ? '#' : (y == h - 2 && x == w / 2 ? 'P' : '.');
        }
        text += '\n';
    }
    return text;
}

bool SameCamera(const loomzero::RenderCamera& cam, const loomzero::World& world) {
    return cam.zoom == 1.0f && cam.x == static_cast<float>(world.CameraX()) && cam.y == static_cast<float>(world.CameraY());
}

bool RunCameraZoomScriptTest(std::string& reason) {
    // 스크립트가 건 확대는 다음 틱부터 옮겨져 ZOOM_TICKS 틱 뒤 정확히 그 배율이 되고, 그동안 배율은 늘기만 한다. 화면 가운데는 로직 카메라 가운데에
    // 머물고 로직 카메라는 줌과 상관없이 플레이어 규칙 그대로다. 초점은 플레이어 자리로 옮기고, 되돌리면 로직 카메라와 같아진다. Reset 은 연출을 지운다
    loomzero::World world;
    std::string err;
    std::string module(kCameraScript);
    for (const loomzero::SpawnGlyph& glyph : loomzero::SpawnGlyphs()) {
        module += "script " + std::string(glyph.script) + " { initial state Idle { } }\n";
    }
    if (!world.LoadSource(module, err) || !world.LoadRoomText("wide", WideCameraRoom(), err)) {
        reason = err;
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0))) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았다";
        return false;
    }
    if (!SameCamera(world.ViewCamera(), world)) {
        reason = "연출이 없는데 그리기 카메라가 로직 카메라와 다르다";
        return false;
    }
    world.Step(PressJump());
    float last = world.ViewCamera().zoom;
    if (last != 1.0f) {
        reason = "스크립트가 건 확대가 건 틱에 벌써 옮겨졌다";
        return false;
    }
    const loomzero::Room& room = world.CurrentRoom();
    for (int t = 1; t <= kCameraScriptTicks; ++t) {
        world.Step(Hold(0));
        const loomzero::RenderCamera cam = world.ViewCamera();
        const loomzero::Body& b = world.PlayerState().body;
        const int logicX = ExpectedCamera(b.x, room.PixelWidth(), static_cast<float>(loomzero::kVirtualWidth));
        const int logicY = ExpectedCamera(b.y, room.PixelHeight(), static_cast<float>(loomzero::kViewHeight));
        if (world.CameraX() != logicX || world.CameraY() != logicY) {
            reason = "줌 중에 로직 카메라가 플레이어 규칙에서 벗어났다";
            return false;
        }
        const float centerX = cam.x + cam.Width() * 0.5f;
        const float centerY = cam.y + cam.Height() * 0.5f;
        if (std::fabs(centerX - (static_cast<float>(logicX) + loomzero::kVirtualWidth * 0.5f)) > kEps ||
            std::fabs(centerY - (static_cast<float>(logicY) + loomzero::kViewHeight * 0.5f)) > kEps) {
            reason = "줌 중에 그리기 카메라 가운데가 로직 카메라 가운데에서 벗어났다";
            return false;
        }
        if (cam.zoom <= last || (t < kCameraScriptTicks && cam.zoom >= kCameraScriptZoom)) {
            reason = "확대 보간이 늘기만 하다가 끝 틱에 닿지 않았다 (틱 " + std::to_string(t) + ")";
            return false;
        }
        last = cam.zoom;
    }
    if (last != kCameraScriptZoom || world.CameraMoving()) {
        reason = "확대 보간이 끝났는데 배율이 스크립트 값이 아니다";
        return false;
    }
    world.Step(PressDash());
    // 초점이 플레이어 자리이되 방 밖을 비추지 않게 잘린 자리다
    const loomzero::Body& b = world.PlayerState().body;
    const loomzero::RenderCamera focused = world.ViewCamera();
    auto fitted = [](float center, float view, float roomSize) { return std::clamp(center - view * 0.5f, 0.0f, roomSize - view); };
    if (std::fabs(focused.x - fitted(b.x, focused.Width(), room.PixelWidth())) > kEps ||
        std::fabs(focused.y - fitted(b.y, focused.Height(), room.PixelHeight())) > kEps) {
        reason = "초점을 플레이어 자리에 바로 두지 않았다";
        return false;
    }
    world.Step(PressShot());
    world.Step(Hold(0));
    if (!SameCamera(world.ViewCamera(), world)) {
        reason = "바로 되돌렸는데 그리기 카메라가 로직 카메라와 다르다";
        return false;
    }
    world.Step(PressJump());
    world.Step(Hold(0));
    world.Reset();
    if (!SameCamera(world.ViewCamera(), world) || world.CameraMoving() || world.CameraZoomTarget() != 1.0f) {
        reason = "Reset 이 연출 카메라를 지우지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunCameraViewFitTest(std::string& reason) {
    // 그리기 카메라는 축마다 방이 보이는 폭보다 넓으면 방 안으로 자르고 좁으면 방을 가운데 둔다. 배율은 범위로 자른다.
    // 따라가기로 되돌리는 보간이 끝나면 로직 카메라와 같다
    loomzero::World world;
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return false;
    }
    const loomzero::Room& room = world.CurrentRoom();
    const float roomW = room.PixelWidth();
    const float roomH = room.PixelHeight();
    world.ZoomCamera(0.5f, 0);
    world.Step(Hold(0));
    loomzero::RenderCamera cam = world.ViewCamera();
    if (cam.Width() <= roomW || std::fabs(cam.x - (roomW - cam.Width()) * 0.5f) > kEps ||
        std::fabs(cam.y - (roomH - cam.Height()) * 0.5f) > kEps) {
        reason = "방보다 넓은 화면이 방을 가운데 두지 않았다";
        return false;
    }
    world.ZoomCamera(2.0f, 0);
    world.FocusCamera(0.0f, 0.0f, 0);
    world.Step(Hold(0));
    cam = world.ViewCamera();
    if (std::fabs(cam.x) > kEps || std::fabs(cam.y) > kEps) {
        reason = "방 왼쪽 위 밖의 초점이 방 안으로 잘리지 않았다";
        return false;
    }
    world.FocusCamera(roomW, roomH, 0);
    world.Step(Hold(0));
    cam = world.ViewCamera();
    if (std::fabs(cam.x + cam.Width() - roomW) > kEps || std::fabs(cam.y + cam.Height() - roomH) > kEps) {
        reason = "방 오른쪽 아래 밖의 초점이 방 안으로 잘리지 않았다";
        return false;
    }
    world.ZoomCamera(loomzero::kMaxCameraZoom * 10.0f, 0);
    if (world.CameraZoomTarget() != loomzero::kMaxCameraZoom) {
        reason = "배율이 최대 배율로 잘리지 않았다";
        return false;
    }
    world.ZoomCamera(loomzero::kMinCameraZoom * 0.1f, 0);
    if (world.CameraZoomTarget() != loomzero::kMinCameraZoom) {
        reason = "배율이 최소 배율로 잘리지 않았다";
        return false;
    }
    constexpr int kReturnTicks = 7;  // 자리 잡기 값
    world.ZoomCamera(1.0f, kReturnTicks);
    world.FollowCamera(kReturnTicks);
    for (int t = 0; t < kReturnTicks; ++t) {
        if (!world.CameraMoving()) {
            reason = "되돌리는 보간이 일찍 끝났다";
            return false;
        }
        world.Step(Hold(0));
    }
    if (world.CameraMoving() || !SameCamera(world.ViewCamera(), world)) {
        reason = "되돌리는 보간이 끝났는데 그리기 카메라가 로직 카메라와 다르다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunCameraTweenTest(std::string& reason) {
    // 보간은 처음과 끝이 정확하고 그 사이는 늘기만 한다. 0 틱이면 바로 바뀌고, 도중에 새로 걸면 지금 값에서 이어 간다
    loomzero::CameraTween tween;
    constexpr int kTicks = 8;  // 자리 잡기 값
    tween.Start(1.0f, kTicks);
    float last = tween.Value();
    if (last != 0.0f) {
        reason = "보간이 처음 값에서 시작하지 않았다";
        return false;
    }
    for (int t = 1; t <= kTicks; ++t) {
        tween.Step();
        if (tween.Value() <= last) {
            reason = "보간 값이 늘지 않았다";
            return false;
        }
        last = tween.Value();
    }
    if (tween.Value() != 1.0f || !tween.Done()) {
        reason = "보간이 끝 값에서 끝나지 않았다";
        return false;
    }
    tween.Start(0.0f, kTicks);
    tween.Step();
    tween.Step();
    const float mid = tween.Value();
    tween.Start(2.0f, kTicks);
    if (tween.Value() != mid) {
        reason = "도중에 새로 건 보간이 지금 값에서 이어 가지 않았다";
        return false;
    }
    tween.Start(3.0f, 0);
    if (tween.Value() != 3.0f || !tween.Done()) {
        reason = "0 틱 보간이 바로 바뀌지 않았다";
        return false;
    }
    return true;
}

// 원경을 단 방(야외 방)은 뒷벽 패스를 비우고 칸 패스는 원경 없는 같은 방과 같다. 모르는 원경 이름과 두 번 적은 원경은 받지 않는다.
// 프로젝트의 원경 방은 표에 있는 원경을 달고 뒷벽 타일이 없으며, 그런 방이 하나 이상 있다
bool RunBackdropRoomTest(std::string& reason) {
    const std::string name = loomzero::Backdrops().front().name;
    loomzero::Room indoor;
    loomzero::Room outdoor;
    std::string err;
    if (!loomzero::ParseRoom("In", kFlatRoom, indoor, err) ||
        !loomzero::ParseRoom("Out", std::string(kFlatRoom) + "\nbackdrop = " + name + "\n", outdoor, err)) {
        reason = err;
        return false;
    }
    if (outdoor.backdrop != name || !indoor.backdrop.empty() || !outdoor.backTiles.empty() || indoor.backTiles.empty() ||
        outdoor.frontTiles != indoor.frontTiles) {
        reason = "원경을 단 방의 원경 이름이나 뒷벽·칸 패스 타일이 틀렸다";
        return false;
    }
    struct Case {
        const char* what;
        std::string text;
        const char* expect;
    };
    const std::vector<Case> cases = {
        {"모르는 원경", std::string(kFlatRoom) + "\nbackdrop = Nowhere\n", "모르는 원경 'Nowhere'"},
        {"두 번 적은 원경", std::string(kFlatRoom) + "\nbackdrop = " + name + "\nbackdrop = " + name + "\n", "backdrop 이 두 번"},
    };
    for (const Case& test : cases) {
        loomzero::Room room;
        std::string caseErr;
        if (loomzero::ParseRoom("X", test.text, room, caseErr) || caseErr.find(test.expect) == std::string::npos) {
            reason = std::string(test.what) + ": 받아들였거나 오류가 다르다(" + caseErr + ")";
            return false;
        }
    }
    std::ifstream file(fs::path(LOOM_LOOMZERO_DIR) / "Rooms" / "LoomZero.ldtk", std::ios::binary);
    const std::string json((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    std::vector<loomzero::Room> rooms;
    if (!loomzero::AppendLdtkRooms("LoomZero.ldtk", json, rooms, err)) {
        reason = err;
        return false;
    }
    int outdoorRooms = 0;
    for (const loomzero::Room& room : rooms) {
        if (room.backdrop.empty()) {
            continue;
        }
        ++outdoorRooms;
        if (loomzero::FindBackdrop(room.backdrop) == nullptr || !room.backTiles.empty()) {
            reason = room.name + ": 프로젝트 원경 방의 원경이 표에 없거나 뒷벽 타일이 있다";
            return false;
        }
    }
    if (outdoorRooms == 0) {
        reason = "프로젝트에 원경 방이 없다";
        return false;
    }
    return true;
}

// 원경 레이어 배치: 깊이 1 은 월드 좌표와 똑같이 옮겨지고(레이어 아래끝이 월드 y = 방 높이 - bottomGap), 깊이 0 은 카메라·배율과 상관없다.
// 배율은 1 + (줌 - 1)·깊이이고, 배율이 1 이면 원점이 정수 픽셀이다. 그리기 카메라가 배율 1 로 방 맨 아래에 있으면 레이어 아래끝은
// 방 영역 아래끝에서 bottomGap 위이고, 카메라가 가로로 d 움직이면 레이어는 반대로 d·깊이(정수로 내린 1 픽셀 안) 움직인다
bool RunBackdropPlacementTest(std::string& reason) {
    constexpr float kViewW = static_cast<float>(loomzero::kVirtualWidth);
    constexpr float kViewH = static_cast<float>(loomzero::kViewHeight);
    // 자리 잡기 값
    constexpr float kRoomH = 15.0f * kTileSize;
    constexpr float kImageH = 50.0f;
    constexpr float kGap = 12.0f;
    constexpr float kMidDepth = 0.5f;
    constexpr float kTol = 1e-3f;
    const loomzero::BackdropLayer nearLayer{"near", 1.0f, kGap};
    const loomzero::BackdropLayer farLayer{"far", 0.0f, kGap};
    const loomzero::BackdropLayer midLayer{"mid", kMidDepth, kGap};
    auto place = [&](const loomzero::BackdropLayer& layer, float x, float y, float zoom) {
        return loomzero::PlaceBackdropLayer(layer, kImageH, x, y, zoom, kViewW, kViewH, kRoomH);
    };
    struct Cam {
        float x;
        float y;
        float zoom;
    };
    const Cam cams[] = {{0.0f, 80.0f, 1.0f}, {137.0f, 41.0f, 1.0f}, {200.5f, 10.25f, 2.0f}, {-40.0f, -30.0f, 0.5f}, {333.0f, 60.0f, 1.37f}};
    const loomzero::BackdropPlacement still = place(farLayer, 0.0f, 0.0f, 1.0f);
    for (const Cam& c : cams) {
        const loomzero::BackdropPlacement n = place(nearLayer, c.x, c.y, c.zoom);
        if (std::fabs(n.scale - c.zoom) > kTol || std::fabs(n.originX + c.x * c.zoom) > kTol ||
            std::fabs(n.originY + kImageH * n.scale - (kRoomH - kGap - c.y) * c.zoom) > kTol) {
            reason = "깊이 1 레이어가 월드 좌표와 똑같이 옮겨지지 않았다";
            return false;
        }
        const loomzero::BackdropPlacement f = place(farLayer, c.x, c.y, c.zoom);
        if (f.scale != still.scale || f.originX != still.originX || f.originY != still.originY) {
            reason = "깊이 0 레이어가 카메라나 배율에 따라 움직였다";
            return false;
        }
        const loomzero::BackdropPlacement m = place(midLayer, c.x, c.y, c.zoom);
        if (std::fabs(m.scale - (1.0f + (c.zoom - 1.0f) * kMidDepth)) > kTol ||
            (m.scale == 1.0f && (m.originX != std::floor(m.originX) || m.originY != std::floor(m.originY)))) {
            reason = "중간 깊이 레이어의 배율이 틀렸거나 배율 1 의 원점이 정수 픽셀이 아니다";
            return false;
        }
    }
    for (const loomzero::BackdropLayer& layer : {nearLayer, midLayer, farLayer}) {
        const loomzero::BackdropPlacement p = place(layer, 57.0f, kRoomH - kViewH, 1.0f);
        if (std::fabs(p.originY + kImageH - (kViewH - kGap)) > kTol) {
            reason = "방 맨 아래 카메라에서 레이어 아래끝이 화면 아래끝에서 bottomGap 위가 아니다";
            return false;
        }
    }
    constexpr float kShift = 60.0f;  // 자리 잡기 값
    const float moved = place(midLayer, 100.0f + kShift, 0.0f, 1.0f).originX - place(midLayer, 100.0f, 0.0f, 1.0f).originX;
    if (std::fabs(moved + kShift * kMidDepth) > 1.0f) {
        reason = "카메라가 가로로 움직일 때 레이어가 깊이만큼 반대로 움직이지 않았다";
        return false;
    }
    return true;
}

// 한 틱 돌리고 그 틱에 난 효과음을 난 순서로 돌려준다. 돌리기 전에 쌓여 있던 것은 버린다
std::vector<loomzero::Sfx> StepSfx(loomzero::World& world, const loomzero::Input& input) {
    world.ConsumeSfxEvents();
    world.Step(input);
    return world.ConsumeSfxEvents();
}

int CountSfx(const std::vector<loomzero::Sfx>& events, loomzero::Sfx sfx) {
    return static_cast<int>(std::count(events.begin(), events.end(), sfx));
}

// 실패 메시지용 효과음 이름 목록
std::string SfxList(const std::vector<loomzero::Sfx>& events) {
    std::string out = "[";
    for (size_t i = 0; i < events.size(); ++i) {
        out += (i > 0 ? ", " : "") + std::string(loomzero::SfxName(events[i]));
    }
    return out + "]";
}

// 효과음·루프 효과음 파형은 모두 비어 있지 않고 -1~1 안이며 들릴 만큼 크고, 부를 때마다 같다. 효과음 이름(호스트 enum 멤버)은 겹치지 않는다
bool RunSfxRecipesTest(std::string& reason) {
    // 들린다고 보는 봉우리(자리 잡기 값)
    constexpr float kAudiblePeak = 0.05f;
    const auto check = [&reason](const std::vector<float>& samples, const std::string& name) {
        if (samples.empty()) {
            reason = name + " 파형이 비어 있다";
            return false;
        }
        float peak = 0.0f;
        for (float s : samples) {
            if (!std::isfinite(s) || std::fabs(s) > 1.0f) {
                reason = name + " 파형이 -1~1 을 벗어났다";
                return false;
            }
            peak = std::max(peak, std::fabs(s));
        }
        if (peak < kAudiblePeak) {
            reason = name + " 파형이 거의 들리지 않는다";
            return false;
        }
        return true;
    };
    std::vector<std::string> names;
    for (int i = 0; i < loomzero::kSfxCount; ++i) {
        const auto sfx = static_cast<loomzero::Sfx>(i);
        const std::string name = loomzero::SfxName(sfx);
        if (name.empty() || std::find(names.begin(), names.end(), name) != names.end()) {
            reason = "효과음 " + std::to_string(i) + " 번의 이름이 비었거나 앞의 이름과 겹친다";
            return false;
        }
        names.push_back(name);
        const std::vector<float> samples = loomzero::SfxSamples(sfx);
        if (!check(samples, name)) {
            return false;
        }
        if (loomzero::SfxSamples(sfx) != samples) {
            reason = name + " 파형이 부를 때마다 다르다";
            return false;
        }
    }
    if (!loomzero::LoopSamples(loomzero::SfxLoop::None).empty()) {
        reason = "루프 None 파형이 비어 있지 않다";
        return false;
    }
    for (loomzero::SfxLoop loop : {loomzero::SfxLoop::Charging, loomzero::SfxLoop::Charged}) {
        if (!check(loomzero::LoopSamples(loop), "루프 " + std::to_string(static_cast<int>(loop)))) {
            return false;
        }
    }
    return true;
}

// 점프·벽점프(호스트 동사 Jump·WallJump)는 부른 틱에 Jump, 대시는 Dash 소리를 한 번 낸다. 착지 소리는 착지 먼지가 생기는 틱에만 난다
bool RunMoveSfxTest(std::string& reason) {
    using loomzero::Sfx;
    loomzero::World world;
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0))) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았다";
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    std::vector<Sfx> ev = StepSfx(world, PressJump());
    if (CountSfx(ev, Sfx::Jump) != 1 || player.body.grounded) {
        reason = "점프를 누른 틱에 뛰면서 Jump 소리가 한 번 나지 않았다: " + SfxList(ev);
        return false;
    }
    int lands = 0;
    for (int t = 0; t < kTickLimit && !player.body.grounded; ++t) {
        ev = StepSfx(world, Hold(0, true));
        if (CountSfx(ev, Sfx::Jump) != 0) {
            reason = "공중에서 Jump 소리가 또 났다";
            return false;
        }
        if (CountSfx(ev, Sfx::Land) != NewDusts(world, loomzero::DustKind::Land)) {
            reason = "착지 소리가 착지 먼지가 생긴 틱에만 나지 않았다: " + SfxList(ev);
            return false;
        }
        lands += CountSfx(ev, Sfx::Land);
    }
    if (!player.body.grounded || lands != 1) {
        reason = "끝까지 누른 점프가 내려앉았는데 착지 소리가 한 번 나지 않았다: " + std::to_string(lands);
        return false;
    }
    // 대시: 누른 틱에 한 번, 대시가 끝날 때까지 더 나지 않는다. 착지한 틱에는 스크립트가 아직 공중 상태라 한 틱 서 있다가 누른다
    world.Step(Hold(0));
    ev = StepSfx(world, PressDash(1));
    if (CountSfx(ev, Sfx::Dash) != 1 || player.dashTicks <= 0) {
        reason = "대시를 누른 틱에 대시하면서 Dash 소리가 한 번 나지 않았다: " + SfxList(ev);
        return false;
    }
    for (int t = 0; t < kTickLimit && player.dashTicks > 0; ++t) {
        if (CountSfx(StepSfx(world, Hold(1)), Sfx::Dash) != 0) {
            reason = "대시 중에 Dash 소리가 또 났다";
            return false;
        }
    }
    // 벽점프: 오른쪽 벽 옆 공중에 두고 벽 쪽으로 눌러 미끄러지다 뛰면 Jump 소리가 한 번 난다
    PlacePlayer(world, kRightWallLeft - kTuning.playerWidth, kFloorTop - 5.0f * kTileSize);
    for (int t = 0; t < kTickLimit && !player.wallSliding; ++t) {
        world.Step(Hold(1));
    }
    if (!player.wallSliding) {
        reason = "검사 배치가 틀렸다: 벽에 붙어 미끄러지지 않았다";
        return false;
    }
    ev = StepSfx(world, PressJump(1));
    if (CountSfx(ev, Sfx::Jump) != 1 || player.kickTicks <= 0) {
        reason = "벽 미끄럼 중에 뛰었는데 벽점프하면서 Jump 소리가 한 번 나지 않았다: " + SfxList(ev);
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 충전 단계로 고를 루프 효과음
loomzero::SfxLoop ExpectedLoop(const loomzero::Player& player) {
    switch (std::max(player.charge, player.saberCharge)) {
        case 1: return loomzero::SfxLoop::Charging;
        case 2: return loomzero::SfxLoop::Charged;
        default: return loomzero::SfxLoop::None;
    }
}

// level 이 2 에 닿을 때까지 input 으로 돌리며 틱마다 루프 효과음이 충전 단계를 따르는지, 충전 완료 소리가 2 가 된 틱에만 한 번 나는지 본다.
// 다 찬 뒤에도 몇 틱 더 누르고 있어 소리가 다시 나지 않는지 본다
bool ChargeUntilFull(loomzero::World& world, const loomzero::Input& input, const int& level, std::string& reason) {
    bool sawCharging = false;
    for (int t = 0; t < kTickLimit && level < 2; ++t) {
        const std::vector<loomzero::Sfx> ev = StepSfx(world, input);
        if (CountSfx(ev, loomzero::Sfx::ChargeReady) != (level == 2 ? 1 : 0)) {
            reason = "충전 완료 소리가 다 찬 틱에만 한 번 나지 않았다: " + SfxList(ev);
            return false;
        }
        if (world.CurrentLoop() != ExpectedLoop(world.PlayerState())) {
            reason = "루프 효과음이 충전 단계를 따르지 않는다";
            return false;
        }
        sawCharging = sawCharging || world.CurrentLoop() == loomzero::SfxLoop::Charging;
    }
    if (level != 2 || !sawCharging) {
        reason = "누르고 있었는데 모으는 중(Charging)을 거쳐 다 차지 않았다";
        return false;
    }
    for (int t = 0; t < kStayTicks; ++t) {
        if (CountSfx(StepSfx(world, input), loomzero::Sfx::ChargeReady) != 0 || world.CurrentLoop() != loomzero::SfxLoop::Charged) {
            reason = "다 찬 채로 누르고 있는데 충전 완료 소리가 또 났거나 루프가 Charged 가 아니다";
            return false;
        }
    }
    return true;
}

// 일반 샷은 낸 틱에 Shot, 차지샷은 ChargedShot 소리를 낸다. 충전이 다 차는 틱에 ChargeReady 가 한 번 나고, 루프 효과음은 틱마다 충전 단계를 따른다
// (모으는 중 Charging, 다 모음 Charged, 없으면 None). 세이버 충전도 같고, 차지 베기는 스크립트가 고른 ChargeSlash 소리를 낸다
bool RunChargeSfxTest(std::string& reason) {
    using loomzero::Sfx;
    loomzero::World world;
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0))) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았다";
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    std::vector<Sfx> ev = StepSfx(world, PressShot());
    if (CountSfx(ev, Sfx::Shot) != 1 || CountSfx(ev, Sfx::ChargedShot) != 0 || world.Shots().size() != 1 ||
        world.CurrentLoop() != loomzero::SfxLoop::None) {
        reason = "샷을 누른 틱에 일반 샷이 나가면서 Shot 소리만 한 번 나지 않았다: " + SfxList(ev);
        return false;
    }
    if (!ChargeUntilFull(world, HoldShot(), player.charge, reason)) {
        reason = "버스터: " + reason;
        return false;
    }
    ev = StepSfx(world, Hold(0));
    if (CountSfx(ev, Sfx::ChargedShot) != 1 || CountSfx(ev, Sfx::Shot) != 0 || ChargedShots(world) != 1 ||
        world.CurrentLoop() != loomzero::SfxLoop::None) {
        reason = "다 모은 샷 키를 뗐는데 차지샷이 나가면서 ChargedShot 소리만 나고 루프가 멈추지 않았다: " + SfxList(ev);
        return false;
    }
    // 세이버: 누르는 순간의 1타는 Slash, 다 모은 채 떼면 차지 베기와 함께 ChargeSlash
    ev = StepSfx(world, PressHoldAttack());
    if (CountSfx(ev, Sfx::Slash) != 1 || player.swing.tag != "slash1") {
        reason = "베기를 누른 틱에 1타가 나가면서 Slash 소리가 한 번 나지 않았다: " + SfxList(ev);
        return false;
    }
    if (!ChargeUntilFull(world, HoldAttack(), player.saberCharge, reason)) {
        reason = "세이버: " + reason;
        return false;
    }
    ev = StepSfx(world, Hold(0));
    if (CountSfx(ev, Sfx::ChargeSlash) != 1 || CountSfx(ev, Sfx::Slash) != 0 || player.swing.tag != "chargeslash" ||
        world.CurrentLoop() != loomzero::SfxLoop::None) {
        reason = "다 모은 베기 키를 뗐는데 차지 베기가 나가면서 ChargeSlash 소리만 나고 루프가 멈추지 않았다: " + SfxList(ev);
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 잡몹을 띄우자마자 왼쪽으로 적 탄 한 발을 쏘는 Walker. 체력은 시험 중 쓰러지지 않을 만큼 크게 잡은 자리 잡기 값이다
constexpr std::string_view kSpawnShotWalkerScript = R"(
script Walker
{
    initial state Idle
    {
        enter
        {
            SetHp(100000);
            Shoot(vec2(-60.0, 0.0), 1, ShotKind.Normal);
        }
    }
}
)";

// 첫 살아 있는 잡몹 칸 번호. 없으면 잡몹 칸 수
size_t FirstLiveMob(const loomzero::World& world) {
    size_t i = 0;
    while (i < world.Mobs().Size() && !world.Mobs().IsLive(i)) {
        ++i;
    }
    return i;
}

// 베기 소리는 스크립트가 베기마다 고른다(1·2타 Slash, 3타 SlashFinish). 잡몹이 베기에 맞고 살아남은 틱에는 SaberHit, 샷이면 ShotHit,
// 막는 잡몹에 튕기면 Deflect, 쓰러지면 명중 소리 없이 Explode(보스는 BossExplode)만 나고, 잡몹이 적 탄을 쏜 틱에는 EnemyShot 이 난다
bool RunCombatSfxTest(std::string& reason) {
    using loomzero::Sfx;
    // 3연타: 베기 소리 차례와 맞은 틱마다의 SaberHit
    {
        loomzero::World world;
        if (!MakeSlashWorld(world, kSlashRoom, reason) || !StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
            reason = reason.empty() ? "검사 배치가 틀렸다: 바닥에 서지 않았거나 잡몹이 하나 나오지 않았다" : reason;
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        std::vector<Sfx> slashes;
        int hits = 0;
        bool queued3 = false;
        for (int t = 0; t < kTickLimit; ++t) {
            loomzero::Input in = Hold(0);
            if (t < 2 || (!queued3 && player.swing.tag == "slash2")) {
                in.attackPressed = true;
                queued3 = queued3 || t >= 2;
            }
            const int hpBefore = FirstMobHp(world);
            const std::vector<Sfx> ev = StepSfx(world, in);
            const bool dropped = FirstMobHp(world) != hpBefore;
            if (CountSfx(ev, Sfx::SaberHit) != (dropped ? 1 : 0)) {
                reason = "잡몹이 베기에 맞은 틱에만 SaberHit 이 한 번 나지 않았다: " + SfxList(ev);
                return false;
            }
            hits += dropped ? 1 : 0;
            for (Sfx s : ev) {
                if (s == Sfx::Slash || s == Sfx::SlashFinish || s == Sfx::ChargeSlash) {
                    slashes.push_back(s);
                }
            }
            // 타와 타 사이에는 베지 않는 틱이 있으므로 세 번째 베기 소리가 난 뒤에 베기가 끝나면 멈춘다
            if (slashes.size() >= 3 && !world.IsSwinging()) {
                break;
            }
        }
        if (slashes != std::vector<Sfx>{Sfx::Slash, Sfx::Slash, Sfx::SlashFinish} || hits != 3) {
            reason = "3연타의 베기 소리가 Slash, Slash, SlashFinish 가 아니거나 세 번 맞지 않았다: " + SfxList(slashes);
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    // 샷: 살아남으면 ShotHit, 쓰러지면 Explode 만
    {
        loomzero::World world;
        if (!MakeSlashWorld(world, kShotRoom, reason) || !StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
            reason = reason.empty() ? "검사 배치가 틀렸다: 바닥에 서지 않았거나 잡몹이 하나 나오지 않았다" : reason;
            return false;
        }
        for (int round = 0; round < 2; ++round) {
            const bool lethal = round == 1;
            if (lethal) {
                world.SetMobHp(FirstLiveMob(world), 1);
            }
            const int hpBefore = FirstMobHp(world);
            std::vector<Sfx> ev = StepSfx(world, PressShot());
            for (int t = 0; t < kTickLimit && FirstMobHp(world) == hpBefore; ++t) {
                ev = StepSfx(world, Hold(0));
            }
            const bool killed = LiveMobs(world) == 0;
            if (killed != lethal || CountSfx(ev, Sfx::ShotHit) != (lethal ? 0 : 1) || CountSfx(ev, Sfx::Explode) != (lethal ? 1 : 0) ||
                CountSfx(ev, Sfx::SaberHit) != 0) {
                reason = std::string(lethal ? "쓰러뜨린 샷에 Explode 만" : "살아남은 잡몹을 맞힌 샷에 ShotHit 만") +
                         " 나지 않았다: " + SfxList(ev);
                return false;
            }
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    // 막는 잡몹에 튕긴 샷은 Deflect 만
    {
        loomzero::World world;
        if (!MakeSlashWorld(world, kShotRoom, reason, kGuardedWalkerScript) || !StepUntilGrounded(world, Hold(0)) ||
            LiveMobs(world) != 1) {
            reason = reason.empty() ? "검사 배치가 틀렸다: 바닥에 서지 않았거나 잡몹이 하나 나오지 않았다" : reason;
            return false;
        }
        const auto deflected = [&world] {
            return std::any_of(world.Shots().begin(), world.Shots().end(), [](const loomzero::Shot& s) { return s.deflected; });
        };
        std::vector<Sfx> ev = StepSfx(world, PressShot());
        for (int t = 0; t < kTickLimit && !deflected(); ++t) {
            ev = StepSfx(world, Hold(0));
        }
        if (!deflected() || CountSfx(ev, Sfx::Deflect) != 1 || CountSfx(ev, Sfx::ShotHit) != 0) {
            reason = "막는 잡몹에 샷이 튕긴 틱에 Deflect 만 한 번 나지 않았다: " + SfxList(ev);
            return false;
        }
    }
    // 보스가 쓰러지면 BossExplode 만, 적 탄을 쏜 틱에는 EnemyShot
    {
        loomzero::World world;
        if (!MakeSlashWorld(world, kFlatRoom, reason, kSpawnShotWalkerScript) || !StepUntilGrounded(world, Hold(0))) {
            reason = reason.empty() ? "검사 배치가 틀렸다: 바닥에 서지 않았다" : reason;
            return false;
        }
        if (!world.SpawnDebugMob("Boss", 12.0f * kTileSize, kFloorTop)) {
            reason = "검사 배치가 틀렸다: 보스를 띄우지 못했다";
            return false;
        }
        world.ConsumeSfxEvents();
        world.KillMobAt(FirstLiveMob(world));
        std::vector<Sfx> ev = world.ConsumeSfxEvents();
        if (ev != std::vector<Sfx>{Sfx::BossExplode}) {
            reason = "보스를 쓰러뜨렸는데 BossExplode 만 한 번 나지 않았다: " + SfxList(ev);
            return false;
        }
        if (!world.SpawnDebugMob("Walker", 12.0f * kTileSize, kFloorTop)) {
            reason = "검사 배치가 틀렸다: 쏘는 잡몹을 띄우지 못했다";
            return false;
        }
        for (int t = 0; t < kTickLimit && world.EnemyShots().empty(); ++t) {
            ev = StepSfx(world, Hold(0));
        }
        if (world.EnemyShots().size() != 1 || CountSfx(ev, Sfx::EnemyShot) != 1) {
            reason = "잡몹이 적 탄 한 발을 쏜 틱에 EnemyShot 이 한 번 나지 않았다: " + SfxList(ev);
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    return true;
}

// 잡몹에 맞아 살아남은 틱에는 PlayerHurt, 쓰러진 틱에는 PlayerDie 만 난다. 문 전환은 열리기 시작하는 틱에 Door 를 한 번 낸다
bool RunHurtSfxTest(std::string& reason) {
    using loomzero::Sfx;
    {
        loomzero::World world;
        if (!MakeWorld(world, kShotRoom, reason)) {
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
            reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 잡몹이 하나 나오지 않았다";
            return false;
        }
        int hurts = 0;
        for (int t = 0; t < kTickLimit && player.deadTicks == 0; ++t) {
            OverlapPlayerWithMob(world);
            const int hpBefore = player.hp;
            const std::vector<Sfx> ev = StepSfx(world, Hold(0));
            const bool died = player.deadTicks > 0;
            const bool hurt = !died && player.hp < hpBefore;
            if (CountSfx(ev, Sfx::PlayerHurt) != (hurt ? 1 : 0) || CountSfx(ev, Sfx::PlayerDie) != (died ? 1 : 0)) {
                reason = std::string(died ? "쓰러진 틱에 PlayerDie 만" : "맞고 살아남은 틱에만 PlayerHurt 가") + " 한 번 나지 않았다: " +
                         SfxList(ev);
                return false;
            }
            hurts += hurt ? 1 : 0;
        }
        if (player.deadTicks == 0 || hurts == 0) {
            reason = "검사 배치가 틀렸다: 맞고 살아남은 뒤에 쓰러지지 않았다";
            return false;
        }
    }
    {
        loomzero::World world;
        std::string err;
        if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) || !world.LoadRooms(DoorRooms(), err)) {
            reason = err;
            return false;
        }
        PlacePlayer(world, 19.0f * kTileSize - kTuning.playerWidth, kFloorTop - kTuning.playerHeight);
        int doors = 0;
        bool opened = false;
        for (int t = 0; t < kTickLimit && !(opened && Phase(world) == loomzero::TransitionPhase::None); ++t) {
            const loomzero::TransitionPhase before = Phase(world);
            const std::vector<Sfx> ev = StepSfx(world, Hold(opened ? 0 : 1));
            const bool opening = before == loomzero::TransitionPhase::None && Phase(world) == loomzero::TransitionPhase::Opening;
            if (CountSfx(ev, Sfx::Door) != (opening ? 1 : 0)) {
                reason = "문이 열리기 시작한 틱에만 Door 가 한 번 나지 않았다: " + SfxList(ev);
                return false;
            }
            opened = opened || opening;
            doors += CountSfx(ev, Sfx::Door);
        }
        if (!opened || doors != 1 || world.CurrentRoom().name != "B") {
            reason = "문을 한 번 지나는 동안 Door 가 한 번 나지 않았다";
            return false;
        }
    }
    return true;
}

// 스크립트의 PlaySfx 는 부른 순서대로 효과음을 쌓고 범위 밖 값은 무시한다. 가져가지 않은 효과음은 kMaxPendingSfx 개까지만 쌓이고 Reset 이 비운다
bool RunPlaySfxVerbTest(std::string& reason) {
    using loomzero::Sfx;
    const std::string source = R"(
script Player
{
    initial state Idle
    {
        on JumpPressed
        {
            PlaySfx(Sfx.Door);
            PlaySfx(99);
            PlaySfx(-1);
            PlaySfx(Sfx.Jump);
        }

        on ShotPressed
        {
            for (int i = 0; i < )" + std::to_string(loomzero::kMaxPendingSfx + 10) + R"(; i++)
            {
                PlaySfx(Sfx.Land);
            }
        }
    }
}
)";
    loomzero::World world;
    if (!MakeScriptedWorld(world, source, false, reason)) {
        return false;
    }
    std::vector<Sfx> ev = StepSfx(world, PressJump());
    if (ev != std::vector<Sfx>{Sfx::Door, Sfx::Jump}) {
        reason = "PlaySfx 가 부른 순서대로 범위 안 효과음만 쌓지 않았다: " + SfxList(ev);
        return false;
    }
    world.ConsumeSfxEvents();
    world.Step(PressShot());
    if (world.PendingSfx().size() != loomzero::kMaxPendingSfx) {
        reason = "가져가지 않은 효과음이 kMaxPendingSfx 개에서 멈추지 않았다: " + std::to_string(world.PendingSfx().size());
        return false;
    }
    world.Reset();
    if (!world.PendingSfx().empty()) {
        reason = "Reset 이 쌓인 효과음을 비우지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// --- 세이버 탄 지우기 ---

// 탄 지우기 시험의 날아오는 적 탄 속도(px/s). 플레이어 쪽으로 느리게 오르며 날아가 베기를 누른 뒤 상자가 켜질 때까지 상자 자리 안에 머무는
// 자리 잡기 값이다
constexpr loom::Vec2 kCutBaitVelocity{-30.0f, -6.0f};
// 둘째 탄을 쏘기 전에 잡몹이 걸어갈 거리(칸)와 속도(px/s). 둘째 탄이 첫 탄 자리의 베기 상자에 닿지 않게 떨어뜨리는 자리 잡기 값이다
constexpr float kCutApartTiles = 4.0f;
constexpr float kCutApartWalk = 60.0f;

// 이번 틱에 새로 생긴 kind 불꽃(생긴 순서). 이번 틱에 생긴 불꽃은 남은 틱이 hitSparkTicks 그대로다
std::vector<loomzero::HitSpark> NewSparks(const loomzero::World& world, loomzero::HitSparkKind kind) {
    std::vector<loomzero::HitSpark> out;
    for (const loomzero::HitSpark& s : world.HitSparks()) {
        if (s.kind == kind && s.ticks == kTuning.hitSparkTicks) {
            out.push_back(s);
        }
    }
    return out;
}

// 베기 상자가 처음 켜진 프레임의 상자 자리. 몸통 가운데·발 기준으로 적어 두고 지금 몸통으로 월드 사각형을 만든다
struct SlashReach {
    float offsetX = 0.0f;
    float offsetY = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
    loomzero::HitBox At(const loomzero::Body& b) const { return {b.x + offsetX, Bottom(b) + offsetY, w, h}; }
};

// 탄 지우기 시험 배치. 실제 Player 스크립트와 시트에 ShooterOrder 로 쏘는 Walker(kShotRoom 오른쪽)를 붙여 띄우고, 빈자리에서 한 번 베어
// 상자가 처음 켜진 프레임의 자리를 reach 에 잰다. 끝나면 플레이어는 오른쪽을 보고 서 있고 베기는 끝나 있다
bool SetUpSaberCut(loomzero::World& world, ShooterOrder& order, SlashReach& reach, std::string& reason) {
    if (!LoadShooterModule(world, order, reason) || !world.LoadSprites(LoomZeroAssets(), reason) ||
        !world.LoadRoomText("test", kShotRoom, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 잡몹이 하나가 아니다";
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    world.Step(PressAttack());
    loomzero::HitBox box;
    for (int t = 0; !world.PlayerAttackBox(box) && t < kTickLimit; ++t) {
        world.Step(Hold(0));
    }
    if (!world.PlayerAttackBox(box)) {
        reason = "빈자리에서 벤 베기의 공격 상자가 켜지지 않았다";
        return false;
    }
    reach = {box.x - player.body.x, box.y - Bottom(player.body), box.w, box.h};
    for (int t = 0; world.IsSwinging() && t < kTickLimit; ++t) {
        world.Step(Hold(0));
    }
    world.Step(Hold(0));
    if (world.IsSwinging() || player.body.facing != 1) {
        reason = "검사 배치가 틀렸다: 빈자리 베기가 끝나지 않았거나 오른쪽을 보지 않는다";
        return false;
    }
    return true;
}

// 플레이어를 서 있는 높이 그대로 옮겨 처음 켜질 상자의 가로 가운데가 x 에 오게 한다
void PlaceReachAt(loomzero::World& world, const SlashReach& reach, float x) {
    world.TeleportPlayer(x - reach.offsetX, world.PlayerState().body.y);
}

// 탄 지우기 시험에서 적 탄이 처음 줄어든 틱의 모습
struct CutContact {
    loomzero::HitBox box;                     // 그 틱 판정에 쓴 베기 상자(틱 전 PlayerAttackBox. 서서 베는 동안 몸통은 그대로다)
    int onSteps = 0;                          // 베기를 누른 틱부터 그 틱까지 상자가 켜진 채 돈 틱 수
    int hitstop = 0;                          // 그 틱 뒤 남은 히트스톱
    int hp = 0;                               // 그 틱 뒤 플레이어 체력
    int facing = 0;                           // 그 틱 뒤 플레이어가 보는 쪽
    size_t left = 0;                          // 그 틱 뒤 남은 적 탄 수
    std::vector<loomzero::Sfx> sfx;           // 그 틱에 난 효과음
    std::vector<loomzero::Shot> shots;        // 그 틱 뒤 플레이어 샷
    std::vector<loomzero::EnemyShot> before;  // 그 틱 전 적 탄(쏜 순서)
    std::vector<loomzero::HitSpark> sparks;   // 그 틱에 생긴 지움 불꽃(생긴 순서)
};

// 베기를 누르고 적 탄 수가 줄 때까지 돌린다. 한계 틱 안에 상자가 켜진 틱에 줄면 true
bool SlashUntilCut(loomzero::World& world, CutContact& out, std::string& reason) {
    const loomzero::Player& p = world.PlayerState();
    loomzero::Input input = PressAttack();
    out.onSteps = 0;
    for (int t = 0; t < kTickLimit && !world.EnemyShots().empty(); ++t) {
        loomzero::HitBox box;
        const bool on = world.PlayerAttackBox(box);
        out.onSteps += on ? 1 : 0;
        out.before = world.EnemyShots();
        const float x0 = p.body.x;
        const float y0 = p.body.y;
        out.sfx = StepSfx(world, input);
        input = Hold(0);
        if (world.EnemyShots().size() == out.before.size()) {
            continue;
        }
        if (!on) {
            reason = "상자가 꺼진 틱에 적 탄이 지워졌다";
            return false;
        }
        if (std::fabs(p.body.x - x0) > kEps || std::fabs(p.body.y - y0) > kEps) {
            reason = "검사 배치가 틀렸다: 서서 베는 동안 몸통이 움직였다";
            return false;
        }
        out.box = box;
        out.hitstop = world.HitstopTicks();
        out.hp = p.hp;
        out.facing = p.body.facing;
        out.left = world.EnemyShots().size();
        out.shots = world.Shots();
        out.sparks = NewSparks(world, loomzero::HitSparkKind::Cut);
        return true;
    }
    reason = "베기를 눌렀는데 적 탄이 지워지지 않았다";
    return false;
}

// 그 틱 전 적 탄이 모두 지워졌고 Cut 소리가 탄 수만큼 났으며, 탄마다 이번 틱 자리(옮긴 뒤)를 그 틱 상자 안으로 당긴 자리에 플레이어가 보는 쪽
// 지움 불꽃이 쏜 순서로 하나씩 있고, 히트스톱·플레이어 샷·피해가 없는지
bool CheckCut(const CutContact& c, const std::string& what, std::string& reason) {
    const size_t n = c.before.size();
    if (c.left != 0 || CountSfx(c.sfx, loomzero::Sfx::Cut) != static_cast<int>(n) || c.sparks.size() != n || c.hitstop != 0 ||
        !c.shots.empty() || c.hp != kTuning.playerMaxHp) {
        reason = what + ": 닿은 적 탄이 모두 Cut 소리·지움 불꽃과 함께 지워지지 않았거나 히트스톱·플레이어 샷·피해가 생겼다: " + SfxList(c.sfx);
        return false;
    }
    for (size_t i = 0; i < n; ++i) {
        const loomzero::EnemyShot& s = c.before[i];
        const float x = std::clamp(s.x + PerTick(s.vx), Left(c.box), Right(c.box));
        const float y = std::clamp(s.y + PerTick(s.vy), Top(c.box), Bottom(c.box));
        const loomzero::HitSpark& spark = c.sparks[i];
        if (std::fabs(spark.x - x) > kEps || std::fabs(spark.y - y) > kEps || spark.facing != c.facing) {
            reason = what + ": 지움 불꽃이 탄 가운데를 상자 안으로 당긴 자리에 플레이어가 보는 쪽으로 남지 않았다";
            return false;
        }
    }
    return true;
}

// 켜진 베기 상자에 닿은 적 탄은 그 틱에 지워진다. 탄마다 Cut 소리와 지움 불꽃(탄 가운데를 그 틱 상자 안으로 당긴 자리, 플레이어가 보는 쪽)이
// 하나씩 나고, 히트스톱도 플레이어 샷도 없으며 플레이어는 맞지 않는다. 한 틱에 여러 발이 닿으면 모두 지운다
bool RunSaberCutTest(std::string& reason) {
    // (가) 날아오는 탄 한 발. 베기를 누를 때부터 상자 자리 안에 있으므로 상자가 처음 켜진 판정에 지운다. 탄은 플레이어 쪽으로 날아오므로
    // 불꽃이 탄의 쪽이 아니라 플레이어가 보는 쪽을 따르는지 가려진다
    {
        ShooterOrder order;
        loomzero::World world;
        SlashReach reach;
        if (!SetUpSaberCut(world, order, reach, reason)) {
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        order.velocity = kCutBaitVelocity;
        FireStep(world, order);
        if (world.EnemyShots().size() != 1) {
            reason = "잡몹이 적 탄을 한 발 쏘지 않았다";
            return false;
        }
        const float startX = world.EnemyShots().front().x;
        for (int t = 0; world.EnemyShots().size() == 1 &&
                        world.EnemyShots().front().x > startX - 3.0f * static_cast<float>(kTileSize) && t < kTickLimit;
             ++t) {
            world.Step(Hold(0));
        }
        if (world.EnemyShots().size() != 1) {
            reason = "검사 배치가 틀렸다: 적 탄이 기다리는 동안 사라졌다";
            return false;
        }
        PlaceReachAt(world, reach, world.EnemyShots().front().x);
        world.Step(Hold(0));
        if (world.EnemyShots().size() != 1 || player.body.facing != 1 || world.EnemyShots().front().vx >= 0.0f ||
            !framework::CircleBoxOverlap(world.EnemyShots().front(), reach.At(player.body)) ||
            framework::CircleBoxOverlap(world.EnemyShots().front(), world.PlayerHurtBox())) {
            reason = "검사 배치가 틀렸다: 플레이어 쪽으로 오는 적 탄이 베기 상자 자리에 오지 않았거나 피격 판정에 닿는다";
            return false;
        }
        CutContact c;
        if (!SlashUntilCut(world, c, reason) || !CheckCut(c, "날아오는 탄 한 발", reason)) {
            return false;
        }
        if (c.onSteps != 1) {
            reason = "상자 자리 안에 있던 적 탄이 상자가 처음 켜진 판정에 지워지지 않았다 (" + std::to_string(c.onSteps) + " 번째)";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    // (나) 같은 틱에 쏜 정지한 탄 두 발. 가운데가 상자 먼 끝 바로 바깥(반지름의 절반)에 있어도 상자에 닿으므로 둘 다 한 틱에 지우고,
    // 불꽃은 상자 끝으로 당긴 자리에 둘 남는다. 쏜 잡몹은 상자에 걸리지 않게 쏘자마자 쓰러뜨린다
    ShooterOrder order;
    loomzero::World world;
    SlashReach reach;
    if (!SetUpSaberCut(world, order, reach, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    order.velocity = {0.0f, 0.0f};
    order.damage2 = 1;
    FireStep(world, order);
    if (world.EnemyShots().size() != 2) {
        reason = "잡몹이 같은 틱에 적 탄을 두 발 쏘지 않았다";
        return false;
    }
    world.KillMobAt(FirstLiveMob(world));
    const loomzero::EnemyShot shot = world.EnemyShots().front();
    PlaceReachAt(world, reach, shot.x - shot.radius * 0.5f - reach.w * 0.5f);
    world.Step(Hold(0));
    const loomzero::HitBox at = reach.At(player.body);
    bool placed = world.EnemyShots().size() == 2;
    for (const loomzero::EnemyShot& s : world.EnemyShots()) {
        placed = placed && s.x > Right(at) && framework::CircleBoxOverlap(s, at) && !framework::CircleBoxOverlap(s, world.PlayerHurtBox());
    }
    if (!placed) {
        reason = "검사 배치가 틀렸다: 두 탄의 가운데가 상자 먼 끝 바깥에서 상자에 닿지 않거나 피격 판정에 닿는다";
        return false;
    }
    CutContact c;
    if (!SlashUntilCut(world, c, reason) || !CheckCut(c, "같은 틱에 닿은 두 발", reason)) {
        return false;
    }
    if (c.before.size() != 2) {
        reason = "같은 틱에 상자에 닿은 적 탄 두 발을 한 틱에 모두 지우지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 상자가 꺼진 프레임에는 상자 자리의 적 탄도 지우지 않는다. 정지한 탄 A 를 처음 켜질 상자 가운데에 두면 베기 전 서 있는 동안과 베기를 누른 뒤
// 상자가 켜지기 전 프레임에는 남고, 상자가 켜진 첫 판정에 지워진다. 상자가 꺼진 뒤 남은 베기 프레임에는 상자 자리로 옮겨 둔 다른 정지한 탄 B 가 남는다
bool RunSaberCutBoxOffTest(std::string& reason) {
    ShooterOrder order;
    loomzero::World world;
    SlashReach reach;
    if (!SetUpSaberCut(world, order, reach, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    // A 를 쏘고, 잡몹을 kCutApartTiles 칸 걸린 자리에서 B 를 쏘게 한 뒤 쓰러뜨린다(잡몹이 상자에 걸리지 않게)
    order.velocity = {0.0f, 0.0f};
    FireStep(world, order);
    if (world.EnemyShots().size() != 1) {
        reason = "잡몹이 적 탄을 한 발 쏘지 않았다";
        return false;
    }
    const float firstX = world.EnemyShots().front().x;
    order.walk = kCutApartWalk;
    for (int t = 0; LiveMobs(world) == 1 && std::fabs((*world.Mobs().begin()).body.x - firstX) < kCutApartTiles * kTileSize && t < kTickLimit;
         ++t) {
        world.Step(Hold(0));
    }
    order.walk = 0.0f;
    FireStep(world, order);
    if (LiveMobs(world) != 1 || world.EnemyShots().size() != 2) {
        reason = "검사 배치가 틀렸다: 잡몹이 걸어간 자리에서 둘째 탄을 쏘지 않았다";
        return false;
    }
    world.KillMobAt(FirstLiveMob(world));
    const loomzero::EnemyShot a = world.EnemyShots()[0];
    const loomzero::EnemyShot b = world.EnemyShots()[1];
    const auto has = [&world](const loomzero::EnemyShot& s) {
        return std::any_of(world.EnemyShots().begin(), world.EnemyShots().end(), [&s](const loomzero::EnemyShot& e) {
            return std::fabs(e.x - s.x) <= kEps && std::fabs(e.y - s.y) <= kEps;
        });
    };
    PlaceReachAt(world, reach, a.x);
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
        if (!has(a) || !has(b)) {
            reason = "베기 전 서 있는데(상자가 꺼져 있다) 적 탄이 지워졌다";
            return false;
        }
    }
    const loomzero::HitBox at = reach.At(player.body);
    const loomzero::HitBox hurt = world.PlayerHurtBox();
    if (!framework::CircleBoxOverlap(a, at) || framework::CircleBoxOverlap(b, at) || framework::CircleBoxOverlap(a, hurt) ||
        framework::CircleBoxOverlap(b, hurt)) {
        reason = "검사 배치가 틀렸다: A 만 상자 자리에 있지 않거나 탄이 피격 판정에 닿는다";
        return false;
    }
    // 베기를 누른다. 상자가 켜지기 전 프레임에는 A 가 남고 상자가 켜진 첫 판정에 지워진다
    loomzero::Input input = PressAttack();
    int windup = 0;
    int onSteps = 0;
    for (int t = 0; t < kTickLimit && has(a); ++t) {
        loomzero::HitBox box;
        const bool on = world.PlayerAttackBox(box);
        onSteps += on ? 1 : 0;
        world.Step(input);
        input = Hold(0);
        if (!has(b)) {
            reason = "상자에 닿지 않은 적 탄 B 가 지워졌다";
            return false;
        }
        if (!has(a) && (!on || onSteps != 1)) {
            reason = "상자 자리의 적 탄이 상자가 켜진 첫 판정이 아닌 틱에 지워졌다 (상자 " + std::string(on ? "켜짐" : "꺼짐") + ", 켜진 틱 " +
                     std::to_string(onSteps) + ")";
            return false;
        }
        windup += has(a) && !on && world.IsSwinging() ? 1 : 0;
    }
    if (has(a)) {
        reason = "상자가 켜졌는데 상자 자리의 적 탄을 지우지 않았다";
        return false;
    }
    if (windup == 0) {
        reason = "검사 배치가 틀렸다: 베기 첫 판정부터 상자가 켜져 있어 꺼진 프레임을 보지 못했다";
        return false;
    }
    // 상자가 꺼질 때까지 마저 돌리고, 꺼진 뒤 남은 베기 프레임 동안 B 를 상자 자리에 둔다
    loomzero::HitBox box;
    for (int t = 0; world.PlayerAttackBox(box) && t < kTickLimit; ++t) {
        world.Step(Hold(0));
        if (!has(b)) {
            reason = "상자에 닿지 않은 적 탄 B 가 지워졌다";
            return false;
        }
    }
    if (!world.IsSwinging()) {
        reason = "검사 배치가 틀렸다: 상자가 꺼진 뒤 남은 베기 프레임이 없다";
        return false;
    }
    PlaceReachAt(world, reach, b.x);
    if (!framework::CircleBoxOverlap(b, reach.At(player.body)) || framework::CircleBoxOverlap(b, world.PlayerHurtBox())) {
        reason = "검사 배치가 틀렸다: B 를 상자 자리에 두지 못했거나 피격 판정에 닿는다";
        return false;
    }
    int recovery = 0;
    for (int t = 0; world.IsSwinging() && t < kTickLimit; ++t) {
        if (world.PlayerAttackBox(box)) {
            reason = "검사 배치가 틀렸다: 꺼진 상자가 같은 베기에서 다시 켜졌다";
            return false;
        }
        world.Step(Hold(0));
        ++recovery;
        if (!has(b)) {
            reason = "상자가 꺼진 베기 프레임에 상자 자리의 적 탄이 지워졌다";
            return false;
        }
    }
    if (recovery == 0 || world.IsSwinging()) {
        reason = "검사 배치가 틀렸다: 상자가 꺼진 뒤 베기가 끝나지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// --- 못 베는 적 탄(ShotKind::Hard) ---

// Hard 탄 시험에서 한 틱 돌린 모습. 그 틱 전 베기 상자·적 탄과 그 틱에 난 효과음·불꽃, 그 틱 뒤 상태를 남긴다
struct ClangStep {
    loomzero::HitBox box;                          // 그 틱 판정에 쓴 베기 상자(틱 전 PlayerAttackBox)
    bool on = false;                               // 그 틱 판정에 베기 상자가 켜져 있었는지
    int hitstop = 0;                               // 그 틱 뒤 남은 히트스톱
    int hp = 0;                                    // 그 틱 뒤 플레이어 체력
    int facing = 0;                                // 그 틱 뒤 플레이어가 보는 쪽
    std::vector<loomzero::Sfx> sfx;                // 그 틱에 난 효과음
    std::vector<loomzero::Shot> shots;             // 그 틱 뒤 플레이어 샷
    std::vector<loomzero::EnemyShot> before;       // 그 틱 전 적 탄(쏜 순서)
    std::vector<loomzero::EnemyShot> after;        // 그 틱 뒤 적 탄(남은 순서)
    std::vector<loomzero::HitSpark> cutSparks;     // 그 틱에 생긴 지움 불꽃(생긴 순서)
    std::vector<loomzero::HitSpark> deflectSparks; // 그 틱에 생긴 튕김 불꽃(생긴 순서)
};

ClangStep StepClang(loomzero::World& world, const loomzero::Input& input) {
    ClangStep s;
    s.on = world.PlayerAttackBox(s.box);
    s.before = world.EnemyShots();
    s.sfx = StepSfx(world, input);
    const loomzero::Player& p = world.PlayerState();
    s.hitstop = world.HitstopTicks();
    s.hp = p.hp;
    s.facing = p.body.facing;
    s.shots = world.Shots();
    s.after = world.EnemyShots();
    s.cutSparks = NewSparks(world, loomzero::HitSparkKind::Cut);
    s.deflectSparks = NewSparks(world, loomzero::HitSparkKind::Deflect);
    return s;
}

// 그 틱에 적 탄이 줄지 않았고 지움·튕김 불꽃도 Cut·Deflect 소리도 나지 않았는지
bool QuietClang(const ClangStep& s) {
    return s.after.size() == s.before.size() && s.cutSparks.empty() && s.deflectSparks.empty() &&
           CountSfx(s.sfx, loomzero::Sfx::Cut) == 0 && CountSfx(s.sfx, loomzero::Sfx::Deflect) == 0;
}

// 베기를 누르고 상자가 처음 켜진 판정의 틱까지 돌려 그 틱 모습을 out 에 남긴다. 상자가 켜지기 전 틱에는 적 탄이 그대로여야 하고,
// 서서 베는 동안 몸통은 움직이지 않아야 한다
bool SlashUntilBoxOn(loomzero::World& world, ClangStep& out, std::string& reason) {
    const loomzero::Player& p = world.PlayerState();
    loomzero::Input input = PressAttack();
    for (int t = 0; t < kTickLimit; ++t) {
        const float x0 = p.body.x;
        const float y0 = p.body.y;
        ClangStep s = StepClang(world, input);
        input = Hold(0);
        if (std::fabs(p.body.x - x0) > kEps || std::fabs(p.body.y - y0) > kEps) {
            reason = "검사 배치가 틀렸다: 서서 베는 동안 몸통이 움직였다";
            return false;
        }
        if (s.on) {
            out = std::move(s);
            return true;
        }
        if (!QuietClang(s)) {
            reason = "베기 상자가 꺼진 틱에 적 탄이 지워지거나 불꽃·Cut·Deflect 소리가 났다: " + SfxList(s.sfx);
            return false;
        }
    }
    reason = "베기를 눌렀는데 공격 상자가 켜지지 않았다";
    return false;
}

// 베기가 끝날 때까지 돌리며 틱마다 적 탄이 줄지 않고 불꽃·Cut·Deflect 소리가 나지 않는지 본다. 상자가 켜진 판정에 남은 탄이 상자에 닿은
// 수를 touches 에 더한다(그 판정은 탄을 옮긴 뒤에 하므로 틱 뒤 자리로 잰다)
bool SlashRestQuiet(loomzero::World& world, int& touches, const std::string& what, std::string& reason) {
    for (int t = 0; world.IsSwinging() && t < kTickLimit; ++t) {
        const int hp = world.PlayerState().hp;
        const ClangStep s = StepClang(world, Hold(0));
        if (s.hp != hp) {
            reason = what + ": 검사 배치가 틀렸다: 베는 동안 플레이어가 맞았다";
            return false;
        }
        if (!QuietClang(s)) {
            reason = what + ": 이미 튕김 불꽃을 낸 Hard 탄에 베기 상자가 다시 닿았는데 탄이 지워지거나 불꽃·소리가 또 났다: " + SfxList(s.sfx);
            return false;
        }
        for (const loomzero::EnemyShot& shot : s.after) {
            touches += s.on && framework::CircleBoxOverlap(shot, s.box) ? 1 : 0;
        }
    }
    if (world.IsSwinging()) {
        reason = "검사 배치가 틀렸다: 베기가 끝나지 않았다";
        return false;
    }
    return true;
}

// 불꽃이 탄 가운데 (x, y) 를 상자 안으로 당긴 자리에 facing 쪽을 보고 남았는지
bool SparkAt(const loomzero::HitSpark& spark, const loomzero::HitBox& box, float x, float y, int facing) {
    return std::fabs(spark.x - std::clamp(x, Left(box), Right(box))) <= kEps &&
           std::fabs(spark.y - std::clamp(y, Top(box), Bottom(box))) <= kEps && spark.facing == facing;
}

// 같은 탄인지(쏜 뒤 바뀌지 않는 종류·피해와 자리로 가린다)
bool SameEnemyShot(const loomzero::EnemyShot& a, const loomzero::EnemyShot& b) {
    return a.kind == b.kind && a.damage == b.damage && std::fabs(a.x - b.x) <= kEps && std::fabs(a.y - b.y) <= kEps;
}

// Hard 탄 시험의 탄 피해. 맞았을 때 체력이 탄 피해만큼 주는지 1 과 가려지게 고른 자리 잡기 값이다
constexpr int kHardShotDamage = 2;

// 켜진 베기 상자에 닿은 Hard 탄은 지워지지 않는다. 처음 닿은 판정에만 Deflect 소리와 튕김 불꽃(탄 가운데를 상자 안으로 당긴 자리, 플레이어가
// 보는 쪽)이 한 번 나고 Cut 은 없다. 같은 베기에서 계속 겹쳐도, 다음 베기에 다시 닿아도 더 나지 않으며, 탄은 그대로 날아가 플레이어를 맞힌다
bool RunSaberCutHardTest(std::string& reason) {
    ShooterOrder order;
    loomzero::World world;
    SlashReach reach;
    if (!SetUpSaberCut(world, order, reach, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    order.velocity = kCutBaitVelocity;
    order.damage = kHardShotDamage;
    order.kind = static_cast<int64_t>(loomzero::ShotKind::Hard);
    FireStep(world, order);
    if (world.EnemyShots().size() != 1 || world.EnemyShots().front().kind != loomzero::ShotKind::Hard) {
        reason = "잡몹이 Hard 탄을 한 발 쏘지 않았다";
        return false;
    }
    // 플레이어 쪽으로 날아오는 탄의 가운데를 처음 켜질 상자 먼 끝 바로 안(반지름의 절반)에 둔다. 베기가 끝날 때까지 상자 안을 지나며
    // 피격 판정에는 닿지 않게 하는 배치다
    const float startX = world.EnemyShots().front().x;
    for (int t = 0; world.EnemyShots().size() == 1 && world.EnemyShots().front().x > startX - 3.0f * static_cast<float>(kTileSize) &&
                    t < kTickLimit;
         ++t) {
        world.Step(Hold(0));
    }
    // 쏜 잡몹은 베기에 걸려 히트스톱을 내지 않게 쓰러뜨린다
    world.KillMobAt(FirstLiveMob(world));
    const auto placeAtShot = [&]() {
        if (world.EnemyShots().size() != 1) {
            return false;
        }
        const loomzero::EnemyShot& shot = world.EnemyShots().front();
        PlaceReachAt(world, reach, shot.x + shot.radius * 0.5f - reach.w * 0.5f);
        world.Step(Hold(0));
        return world.EnemyShots().size() == 1 && player.body.facing == 1 && world.EnemyShots().front().vx < 0.0f &&
               framework::CircleBoxOverlap(world.EnemyShots().front(), reach.At(player.body)) &&
               !framework::CircleBoxOverlap(world.EnemyShots().front(), world.PlayerHurtBox());
    };
    if (!placeAtShot()) {
        reason = "검사 배치가 틀렸다: 플레이어 쪽으로 오는 Hard 탄이 베기 상자 자리에 오지 않았거나 피격 판정에 닿는다";
        return false;
    }
    // 첫 베기: 상자가 처음 켜진 판정에 튕김 불꽃과 Deflect 가 한 번만 나고 탄은 남는다
    ClangStep first;
    if (!SlashUntilBoxOn(world, first, reason)) {
        return false;
    }
    if (first.after.size() != 1 || first.after[0].kind != loomzero::ShotKind::Hard) {
        reason = "켜진 베기 상자에 닿은 Hard 탄이 지워졌다";
        return false;
    }
    const loomzero::EnemyShot& hit = first.after[0];
    if (!framework::CircleBoxOverlap(hit, first.box)) {
        reason = "검사 배치가 틀렸다: 상자가 처음 켜진 판정에 Hard 탄이 상자에 닿지 않았다";
        return false;
    }
    if (CountSfx(first.sfx, loomzero::Sfx::Deflect) != 1 || CountSfx(first.sfx, loomzero::Sfx::Cut) != 0 || !first.cutSparks.empty() ||
        first.deflectSparks.size() != 1 || first.hitstop != 0 || !first.shots.empty() || first.hp != kTuning.playerMaxHp) {
        reason = "Hard 탄이 베기 상자에 처음 닿은 틱에 Deflect 소리와 튕김 불꽃만 한 번 나지 않았거나 히트스톱·플레이어 샷·피해가 생겼다: " +
                 SfxList(first.sfx) + " (튕김 불꽃 " + std::to_string(first.deflectSparks.size()) + ", 지움 불꽃 " +
                 std::to_string(first.cutSparks.size()) + ")";
        return false;
    }
    if (first.facing != 1 || !SparkAt(first.deflectSparks[0], first.box, hit.x, hit.y, first.facing)) {
        reason = "튕김 불꽃이 탄 가운데를 상자 안으로 당긴 자리에 플레이어가 보는 쪽으로 남지 않았다";
        return false;
    }
    // 같은 베기의 남은 판정: 계속 겹쳐도 더 나지 않는다
    int touches = 0;
    if (!SlashRestQuiet(world, touches, "첫 베기의 남은 판정", reason)) {
        return false;
    }
    if (touches == 0) {
        reason = "검사 배치가 틀렸다: 첫 판정 뒤 켜진 베기 상자가 Hard 탄에 다시 닿은 판정이 없다";
        return false;
    }
    // 다음 베기: 다시 상자 자리에 맞춰 베어도 불꽃·소리가 없고 탄은 남는다
    if (!placeAtShot()) {
        reason = "검사 배치가 틀렸다: 다음 베기 전에 Hard 탄을 베기 상자 자리에 다시 두지 못했다";
        return false;
    }
    ClangStep second;
    if (!SlashUntilBoxOn(world, second, reason)) {
        return false;
    }
    if (second.after.size() != 1 || !framework::CircleBoxOverlap(second.after[0], second.box)) {
        reason = "검사 배치가 틀렸다: 다음 베기의 첫 판정에 Hard 탄이 남아 상자에 닿지 않았다";
        return false;
    }
    if (!QuietClang(second)) {
        reason = "이미 튕김 불꽃을 낸 Hard 탄이 다음 베기에 닿자 불꽃·소리가 또 났다: " + SfxList(second.sfx);
        return false;
    }
    if (!SlashRestQuiet(world, touches, "다음 베기의 남은 판정", reason)) {
        return false;
    }
    // 탄은 계속 날아가 플레이어를 맞히고, 체력은 탄 피해만큼 준다
    const int damage = world.EnemyShots().front().damage;
    for (int t = 0; t < kTickLimit && !world.EnemyShots().empty() && player.hp == kTuning.playerMaxHp; ++t) {
        world.Step(Hold(0));
    }
    if (damage != kHardShotDamage || player.hp != kTuning.playerMaxHp - damage || !world.EnemyShots().empty()) {
        reason = "베기에 튕긴 Hard 탄이 날아가 플레이어를 탄 피해만큼 맞히지 않았다 (체력 " + std::to_string(player.hp) + ", 남은 적 탄 " +
                 std::to_string(world.EnemyShots().size()) + ")";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 같은 틱에 Normal 과 Hard 가 함께 베기 상자에 닿으면 Normal 만 지우고 남은 Hard 는 쏜 순서 그대로다. 탄마다 Cut·지움 불꽃이나
// Deflect·튕김 불꽃이 쏜 순서로 하나씩 나고, 불꽃은 탄 가운데를 상자 안으로 당긴 자리에 남는다. 다음 베기에 다시 닿아도 Hard 는 더 나지 않는다.
// 탄 셋은 피해로 가리고, 지운 탄의 앞뒤에 남는 순서(Hard·Normal·Hard)와 지운 탄 자리를 뒤에서 메우면 뒤집히는 순서(Normal·Hard·Hard)를 둘 다 본다
bool RunSaberCutMixedTest(std::string& reason) {
    using loomzero::ShotKind;
    const std::vector<std::vector<ShotKind>> patterns{{ShotKind::Hard, ShotKind::Normal, ShotKind::Hard},
                                                      {ShotKind::Normal, ShotKind::Hard, ShotKind::Hard}};
    for (const std::vector<ShotKind>& kinds : patterns) {
        std::string what;
        for (const ShotKind k : kinds) {
            what += std::string(what.empty() ? "" : "·") + loomzero::ShotKindName(k);
        }
        ShooterOrder order;
        loomzero::World world;
        SlashReach reach;
        if (!SetUpSaberCut(world, order, reach, reason)) {
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        // 정지한 탄 셋을 같은 틱에 쏘고, 쏜 잡몹은 상자에 걸리지 않게 쓰러뜨린다
        order.velocity = {0.0f, 0.0f};
        order.damage = 1;
        order.damage2 = 2;
        order.damage3 = 3;
        order.kind = static_cast<int64_t>(kinds[0]);
        order.kind2 = static_cast<int64_t>(kinds[1]);
        order.kind3 = static_cast<int64_t>(kinds[2]);
        FireStep(world, order);
        const std::vector<loomzero::EnemyShot> fired = world.EnemyShots();
        bool firedOk = fired.size() == kinds.size();
        for (size_t i = 0; firedOk && i < fired.size(); ++i) {
            firedOk = fired[i].kind == kinds[i] && fired[i].damage == static_cast<int>(i) + 1;
        }
        if (!firedOk) {
            reason = what + ": 잡몹이 같은 틱에 고른 종류의 탄 셋을 쏜 순서대로 내지 않았다";
            return false;
        }
        world.KillMobAt(FirstLiveMob(world));
        // 가운데가 상자 먼 끝 바로 바깥(반지름의 절반)에 오게 두어 불꽃이 상자 끝으로 당겨지는지 가린다
        const loomzero::EnemyShot& shot = fired.front();
        PlaceReachAt(world, reach, shot.x - shot.radius * 0.5f - reach.w * 0.5f);
        world.Step(Hold(0));
        const loomzero::HitBox at = reach.At(player.body);
        bool placed = world.EnemyShots().size() == kinds.size();
        for (const loomzero::EnemyShot& s : world.EnemyShots()) {
            placed = placed && s.x > Right(at) && framework::CircleBoxOverlap(s, at) && !framework::CircleBoxOverlap(s, world.PlayerHurtBox());
        }
        if (!placed) {
            reason = what + ": 검사 배치가 틀렸다: 탄의 가운데가 상자 먼 끝 바깥에서 상자에 닿지 않거나 피격 판정에 닿는다";
            return false;
        }
        ClangStep first;
        if (!SlashUntilBoxOn(world, first, reason)) {
            return false;
        }
        std::vector<loomzero::EnemyShot> hard;
        std::vector<loomzero::EnemyShot> normal;
        for (const loomzero::EnemyShot& s : first.before) {
            (s.kind == ShotKind::Hard ? hard : normal).push_back(s);
        }
        bool kept = first.after.size() == hard.size();
        for (size_t i = 0; kept && i < hard.size(); ++i) {
            kept = SameEnemyShot(first.after[i], hard[i]);
        }
        if (!kept) {
            std::string left;
            for (const loomzero::EnemyShot& s : first.after) {
                left += std::string(left.empty() ? "" : ", ") + loomzero::ShotKindName(s.kind) + "(피해 " + std::to_string(s.damage) + ")";
            }
            reason = what + ": 같은 틱에 상자에 닿은 탄 가운데 Normal 만 지워지고 Hard 가 쏜 순서대로 남지 않았다 (남은 탄: " + left + ")";
            return false;
        }
        if (CountSfx(first.sfx, loomzero::Sfx::Cut) != static_cast<int>(normal.size()) ||
            CountSfx(first.sfx, loomzero::Sfx::Deflect) != static_cast<int>(hard.size()) || first.cutSparks.size() != normal.size() ||
            first.deflectSparks.size() != hard.size() || first.hitstop != 0 || !first.shots.empty() || first.hp != kTuning.playerMaxHp) {
            reason = what + ": 탄마다 Cut 소리·지움 불꽃이나 Deflect 소리·튕김 불꽃이 하나씩 나지 않았거나 히트스톱·플레이어 샷·피해가 생겼다: " +
                     SfxList(first.sfx);
            return false;
        }
        // 정지한 탄이라 판정 때 자리는 쏜 자리 그대로다
        for (size_t i = 0; i < normal.size(); ++i) {
            if (!SparkAt(first.cutSparks[i], first.box, normal[i].x, normal[i].y, first.facing)) {
                reason = what + ": 지움 불꽃이 탄 가운데를 상자 안으로 당긴 자리에 플레이어가 보는 쪽으로 남지 않았다";
                return false;
            }
        }
        for (size_t i = 0; i < hard.size(); ++i) {
            if (!SparkAt(first.deflectSparks[i], first.box, hard[i].x, hard[i].y, first.facing)) {
                reason = what + ": 튕김 불꽃이 탄 가운데를 상자 안으로 당긴 자리에 플레이어가 보는 쪽으로 남지 않았다";
                return false;
            }
        }
        int touches = 0;
        if (!SlashRestQuiet(world, touches, what + " 첫 베기의 남은 판정", reason)) {
            return false;
        }
        // 다음 베기: 남은 Hard 둘이 처음 켜진 상자에 다시 닿아도 불꽃·소리가 없고 순서도 그대로다
        ClangStep second;
        if (!SlashUntilBoxOn(world, second, reason)) {
            return false;
        }
        bool touching = second.after.size() == hard.size();
        for (const loomzero::EnemyShot& s : second.after) {
            touching = touching && framework::CircleBoxOverlap(s, second.box);
        }
        if (!touching) {
            reason = what + ": 검사 배치가 틀렸다: 다음 베기의 첫 판정에 남은 Hard 탄이 상자에 닿지 않았다";
            return false;
        }
        if (!QuietClang(second)) {
            reason = what + ": 이미 튕김 불꽃을 낸 Hard 탄이 다음 베기에 닿자 불꽃·소리가 또 났다: " + SfxList(second.sfx);
            return false;
        }
        if (!SlashRestQuiet(world, touches, what + " 다음 베기의 남은 판정", reason)) {
            return false;
        }
        kept = world.EnemyShots().size() == hard.size();
        for (size_t i = 0; kept && i < hard.size(); ++i) {
            kept = SameEnemyShot(world.EnemyShots()[i], hard[i]);
        }
        if (!kept) {
            reason = what + ": 다음 베기 뒤 남은 Hard 탄이 쏜 순서 그대로가 아니다";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    return true;
}

// 잡몹을 띄우자마자 enum 리터럴로 종류를 골라 Hard·Normal 탄을 차례로 쏘는 Walker. 탄은 피해(1, 2)로 가린다
constexpr std::string_view kKindLiteralWalkerScript = R"(
script Walker
{
    initial state Idle
    {
        enter
        {
            SetHp(100000);
            Shoot(vec2(-60.0, 0.0), 1, ShotKind.Hard);
            Shoot(vec2(-60.0, 0.0), 2, ShotKind.Normal);
        }
    }
}
)";

// 스크립트 Shoot 의 kind 가 EnemyShot::kind 로 들어가고 ShotKind 멤버 값이 아닌 정수(음수·멤버 수 이상)는 Normal 이 된다. enum 리터럴
// ShotKind.Hard·Normal 도 그 종류로 들어간다. 실제 Dummy 스크립트는 연습 설정 dummyShotKind 대로 쏜다(곧은 탄은 Shoot 으로, 조준·부채꼴은
// FireSpread 로 넘긴다)
bool RunShotKindTest(std::string& reason) {
    using loomzero::ShotKind;
    // (가) 호스트에서 넘긴 정수 kind
    {
        ShooterOrder order;
        loomzero::World world;
        if (!MakeShooterWorld(world, order, kShotRoom, reason)) {
            return false;
        }
        struct Case {
            int64_t kind;
            ShotKind expect;
        };
        const std::vector<Case> cases{{static_cast<int64_t>(ShotKind::Normal), ShotKind::Normal},
                                      {static_cast<int64_t>(ShotKind::Hard), ShotKind::Hard},
                                      {-1, ShotKind::Normal},
                                      {INT64_MIN, ShotKind::Normal},
                                      {loomzero::kShotKindCount, ShotKind::Normal},
                                      {INT64_MAX, ShotKind::Normal}};
        for (const Case& c : cases) {
            const size_t before = world.EnemyShots().size();
            order.kind = c.kind;
            FireStep(world, order);
            if (world.EnemyShots().size() != before + 1) {
                reason = "검사 배치가 틀렸다: kind " + std::to_string(c.kind) + " 로 쏜 탄이 한 발 생기지 않았다";
                return false;
            }
            if (world.EnemyShots().back().kind != c.expect) {
                reason = "Shoot 에 kind " + std::to_string(c.kind) + " 를 넘긴 탄이 " + loomzero::ShotKindName(c.expect) + " 가 아니다";
                return false;
            }
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    // (나) enum 리터럴
    {
        loomzero::World world;
        if (!MakeSlashWorld(world, kShotRoom, reason, kKindLiteralWalkerScript)) {
            return false;
        }
        for (int t = 0; t < kTickLimit && world.EnemyShots().empty(); ++t) {
            world.Step(Hold(0));
        }
        const std::vector<loomzero::EnemyShot>& shots = world.EnemyShots();
        if (shots.size() != 2 || shots[0].damage != 1 || shots[1].damage != 2) {
            reason = "검사 배치가 틀렸다: 잡몹이 띄워지자마자 탄 두 발을 쏜 순서대로 내지 않았다";
            return false;
        }
        if (shots[0].kind != ShotKind::Hard || shots[1].kind != ShotKind::Normal) {
            reason = "Shoot 에 enum 리터럴 ShotKind.Hard·ShotKind.Normal 을 넘긴 탄의 종류가 그와 다르다";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    // (다) 실제 Dummy 스크립트. 발사 방식마다 연습 설정 dummyShotKind 를 바꿔 가며 쏜 탄이 모두 그 종류인지 본다
    constexpr int kInterval = 12;
    for (const DummyFire mode : {DummyFire::Straight, DummyFire::Aimed, DummyFire::Spread}) {
        for (const ShotKind kind : {ShotKind::Hard, ShotKind::Normal}) {
            loomzero::World world;
            if (!MakeDummyWorld(world, mode, kInterval, reason)) {
                return false;
            }
            world.MutablePractice().dummyShotKind = kind;
            std::vector<FireEvent> events;
            CollectFires(world, kInterval * 2, events);
            const std::string what = std::string(loomzero::DummyFireName(mode)) + "·" + loomzero::ShotKindName(kind);
            if (events.empty()) {
                reason = what + ": 검사 배치가 틀렸다: 표적이 쏘지 않았다";
                return false;
            }
            for (const FireEvent& event : events) {
                for (const loomzero::EnemyShot& shot : event.shots) {
                    if (shot.kind != kind) {
                        reason = what + ": 표적이 연습 설정의 탄 종류와 다른 " + loomzero::ShotKindName(shot.kind) + " 탄을 쐈다";
                        return false;
                    }
                }
            }
            if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
                return false;
            }
        }
    }
    return true;
}

// --- 저스트 대시 ---

// 저스트 대시 시험의 적 탄 속도(px/s). 대시하는 플레이어와 마주 날아와 몇 판정 만에 엇갈려 지나가는 자리 잡기 값이다
constexpr loom::Vec2 kDodgeShotVelocity{-60.0f, 0.0f};

// 저스트 대시 시험 배치. 실제 Player 스크립트와 시트에 ShooterOrder 로 움직이는 Walker(kShotRoom 오른쪽, 걷지 않고 접촉 피해 contact)를
// 붙여 띄우고, 플레이어를 바닥에 세운 뒤 한 틱 더 둔다(착지한 틱에는 스크립트가 아직 공중 상태라 대시를 받지 않는다)
bool SetUpJustDash(loomzero::World& world, ShooterOrder& order, int contact, std::string& reason) {
    order.contact = contact;
    if (!LoadShooterModule(world, order, reason) || !world.LoadSprites(LoomZeroAssets(), reason) ||
        !world.LoadRoomText("test", kShotRoom, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 잡몹이 하나가 아니다";
        return false;
    }
    world.Step(Hold(0));
    return true;
}

// 플레이어를 서 있는 높이 그대로 옮겨 피격 판정 오른끝이 targetLeft 에서 gap 만큼 왼쪽에 오게 한다. 지금 프레임의 피격 판정으로 잰다
void PlaceHurtBoxLeftOf(loomzero::World& world, float targetLeft, float gap) {
    const loomzero::Player& player = world.PlayerState();
    const float offset = Right(world.PlayerHurtBox()) - player.body.x;
    world.TeleportPlayer(targetLeft - gap - offset, player.body.y);
}

// 대시를 누르기 전 피격 판정과 적 사이에 둘 거리. 회피 창 판정 수의 절반을 대시로 달리는 거리라 창 한가운데쯤에서 처음 겹친다
float DodgeApproachGap() { return PerTick(kTuning.dashSpeed) * static_cast<float>(kTuning.justDashWindowTicks) * 0.5f; }

// 저스트 대시 시험에서 대시가 처음 적에 닿은 틱(성공하거나 맞은 틱)의 모습
struct DodgeContact {
    int judgement = 0;               // 대시를 누른 틱의 판정을 1 로 센 판정 번호(닿기 전에는 히트스톱이 없다)
    int dashBefore = 0;              // 그 틱 전 dashTicks
    int frameBefore = -1;            // 그 틱 전(지난 틱 끝) 플레이어 시트 프레임
    int hp = 0;                      // 그 틱 뒤 플레이어 체력
    int chargeBefore = 0;            // 그 틱 전 버스터 충전 단계
    std::vector<loomzero::Sfx> sfx;  // 그 틱에 난 효과음
};

// 오른쪽으로 대시를 누르고 성공(Dodge 소리)하거나 맞을 때까지 돌린다. 대시가 끝나기 전에 둘 중 하나가 생기면 true.
// shotHeld 면 대시를 누르는 틱에 샷 키도 누르고 그 뒤 내내 누르고 있는다
bool DashUntilContact(loomzero::World& world, DodgeContact& out, std::string& reason, bool shotHeld = false) {
    const loomzero::Player& player = world.PlayerState();
    loomzero::Input input = PressDash(1);
    input.shotPressed = shotHeld;
    input.shotHeld = shotHeld;
    for (int judgement = 1; judgement < kTickLimit; ++judgement) {
        out.judgement = judgement;
        out.dashBefore = player.dashTicks;
        out.frameBefore = player.anim.animator.Frame();
        out.chargeBefore = player.charge;
        const int hpBefore = player.hp;
        out.sfx = StepSfx(world, input);
        input = Hold(0);
        input.shotHeld = shotHeld;
        out.hp = player.hp;
        if (CountSfx(out.sfx, loomzero::Sfx::Dodge) > 0 || player.hp != hpBefore) {
            return true;
        }
        if (player.dashTicks == 0) {
            break;
        }
    }
    reason = "검사 배치가 틀렸다: 대시가 끝날 때까지 적에 닿지 않았다";
    return false;
}

// 회피 창 안에 적 탄이 피격 판정에 겹치면 맞지 않고 저스트 대시에 성공한다. 그 틱에 창이 닫히고 Dodge 소리와 justDashInvulnTicks 성공 무적,
// justDashHitstopTicks 히트스톱, dodgeGhostTicks 잔상(그 틱 몸통과 지난 틱 끝 프레임)이 걸린다. 탄은 지워지지 않고 히트스톱 동안 멈췄다가
// 맞히지 않고 플레이어 뒤로 지나간다
bool RunJustDashShotTest(std::string& reason) {
    using loomzero::Sfx;
    // 성공 값이 다른 튜닝 값(피격 무적·피격 히트스톱 등)과 우연히 같아도 가려내도록 기본값에서 비튼다
    TuningGuard guard;
    loomzero::MutableTuning().justDashInvulnTicks = loomzero::kDefaultTuning.justDashInvulnTicks + 1;
    loomzero::MutableTuning().justDashHitstopTicks = loomzero::kDefaultTuning.justDashHitstopTicks + 1;
    loomzero::MutableTuning().dodgeGhostTicks = loomzero::kDefaultTuning.dodgeGhostTicks + 1;
    ShooterOrder order;
    loomzero::World world;
    if (!SetUpJustDash(world, order, 0, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    order.velocity = kDodgeShotVelocity;
    order.damage = 1;
    FireStep(world, order);
    if (world.EnemyShots().size() != 1) {
        reason = "잡몹이 적 탄을 한 발 쏘지 않았다";
        return false;
    }
    const loomzero::EnemyShot fired = world.EnemyShots().front();
    PlaceHurtBoxLeftOf(world, fired.x - fired.radius, DodgeApproachGap());
    DodgeContact c;
    if (!DashUntilContact(world, c, reason)) {
        return false;
    }
    if (c.hp != kTuning.playerMaxHp || CountSfx(c.sfx, Sfx::Dodge) != 1 || CountSfx(c.sfx, Sfx::PlayerHurt) != 0 ||
        c.judgement > kTuning.justDashWindowTicks) {
        reason = "회피 창 안에 겹친 적 탄에 맞지 않고 Dodge 소리와 함께 성공하지 않았다 (판정 " + std::to_string(c.judgement) + "): " +
                 SfxList(c.sfx);
        return false;
    }
    if (player.dodgeTicks != 0 || player.dodgeInvulnTicks != kTuning.justDashInvulnTicks || player.invulnTicks != 0 ||
        world.HitstopTicks() != kTuning.justDashHitstopTicks) {
        reason = "성공한 틱에 창이 닫히고 justDashInvulnTicks 성공 무적과 justDashHitstopTicks 히트스톱만 걸리지 않았다";
        return false;
    }
    const loomzero::DodgeGhost& ghost = world.Ghost();
    if (ghost.ticks != kTuning.dodgeGhostTicks || !SameBody(ghost.body, player.body) || ghost.frame < 0 || ghost.frame != c.frameBefore) {
        reason = "성공한 자리에 그 틱 몸통과 지난 틱 끝 프레임으로 dodgeGhostTicks 잔상이 남지 않았다";
        return false;
    }
    if (world.EnemyShots().size() != 1) {
        reason = "성공한 틱에 겹친 적 탄이 지워졌다";
        return false;
    }
    // 히트스톱 동안은 탄·플레이어·성공 무적 판정 수·잔상이 모두 멈춰 있다
    const loomzero::EnemyShot frozen = world.EnemyShots().front();
    const loomzero::Body body = player.body;
    for (int i = 0; i < kTuning.justDashHitstopTicks; ++i) {
        world.Step(Hold(0));
        if (world.EnemyShots().size() != 1 || world.EnemyShots().front().x != frozen.x || !SameBody(player.body, body) ||
            player.dodgeInvulnTicks != kTuning.justDashInvulnTicks || world.Ghost().ticks != kTuning.dodgeGhostTicks) {
            reason = "성공 히트스톱 동안 적 탄·플레이어·성공 무적·잔상이 멈춰 있지 않았다";
            return false;
        }
    }
    // 히트스톱이 끝나면 대시가 이어지고 탄은 맞히지 않고 플레이어 뒤로 지나간다
    const auto behind = [&world] {
        const loomzero::EnemyShot& s = world.EnemyShots().front();
        return s.x + s.radius < Left(world.PlayerHurtBox());
    };
    for (int t = 0; t < kTickLimit && world.EnemyShots().size() == 1 && !behind(); ++t) {
        world.Step(Hold(0));
        if (player.hp != kTuning.playerMaxHp) {
            reason = "성공한 뒤 지나가는 적 탄에 맞았다";
            return false;
        }
    }
    if (world.EnemyShots().size() != 1 || !behind()) {
        reason = "성공한 뒤 적 탄이 사라지지 않은 채 플레이어 뒤로 지나가지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 회피 창은 Dash 를 부른 틱의 판정부터 justDashWindowTicks 번이다. 서 있는 접촉 피해 잡몹 쪽으로 대시하는 배치를 저스트 대시 없이 돌려
// 처음 겹치는 판정 k 를 재고, 같은 배치를 창 길이만 바꿔 다시 돌린다. 창이 k 이면 그 판정(창의 마지막)에 성공하고, k - 1 이면 창이 지난
// 뒤라 아직 대시 중이어도 보통대로 맞는다
bool RunJustDashWindowTest(std::string& reason) {
    using loomzero::Sfx;
    TuningGuard guard;
    // 창 길이를 바꿔도 배치는 같아야 하므로 거리는 기본 창으로 한 번만 잰다
    const float gap = DodgeApproachGap();
    const auto run = [&reason, gap](bool justDash, DodgeContact& c) {
        ShooterOrder order;
        loomzero::World world;
        if (!SetUpJustDash(world, order, 1, reason)) {
            return false;
        }
        world.MutablePractice().justDash = justDash;
        PlaceHurtBoxLeftOf(world, Left((*world.Mobs().begin()).body), gap);
        return DashUntilContact(world, c, reason) && NoRuntimeErrors(world.RuntimeErrors(), reason);
    };
    DodgeContact probe;
    if (!run(false, probe)) {
        return false;
    }
    if (probe.hp >= kTuning.playerMaxHp) {
        reason = "저스트 대시를 껐는데 대시 중에 겹친 잡몹에 맞지 않았다: " + SfxList(probe.sfx);
        return false;
    }
    // 창을 k - 1 로 줄여도 한 판정은 남고, 그 판정 뒤에도 대시가 이어져야 창이 지나서 맞은 것이다
    if (probe.judgement < 2 || probe.dashBefore < 2) {
        reason = "검사 배치가 틀렸다: 대시 둘째 판정 뒤, 대시가 끝나기 전에 잡몹에 처음 겹치지 않았다 (판정 " +
                 std::to_string(probe.judgement) + ")";
        return false;
    }
    loomzero::MutableTuning().justDashWindowTicks = probe.judgement;
    DodgeContact last;
    if (!run(true, last)) {
        return false;
    }
    if (last.judgement != probe.judgement || last.hp != kTuning.playerMaxHp || CountSfx(last.sfx, Sfx::Dodge) != 1) {
        reason = "창의 마지막 판정에 처음 겹친 잡몹에 맞지 않고 성공하지 않았다 (판정 " + std::to_string(last.judgement) + "): " +
                 SfxList(last.sfx);
        return false;
    }
    loomzero::MutableTuning().justDashWindowTicks = probe.judgement - 1;
    DodgeContact late;
    if (!run(true, late)) {
        return false;
    }
    if (late.judgement != probe.judgement || late.hp != probe.hp || CountSfx(late.sfx, Sfx::Dodge) != 0 ||
        CountSfx(late.sfx, Sfx::PlayerHurt) != 1) {
        reason = "창이 지난 뒤(아직 대시 중) 처음 겹친 잡몹에 보통대로 맞지 않았다 (판정 " + std::to_string(late.judgement) + "): " +
                 SfxList(late.sfx);
        return false;
    }
    return true;
}

// 접촉 피해 잡몹 몸통도 회피 창 안에 겹치면 맞지 않고 성공하며, 대시는 이어져 잡몹을 지나간다. 성공 무적은 히트스톱 틱을 빼고
// justDashInvulnTicks 번의 판정이라, 겹친 채 두면 그다음 판정에 접촉 피해를 받는다
bool RunJustDashMobTest(std::string& reason) {
    using loomzero::Sfx;
    // (가) 성공한 대시가 잡몹을 지나간다
    {
        ShooterOrder order;
        loomzero::World world;
        if (!SetUpJustDash(world, order, 1, reason)) {
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        PlaceHurtBoxLeftOf(world, Left((*world.Mobs().begin()).body), DodgeApproachGap());
        DodgeContact c;
        if (!DashUntilContact(world, c, reason)) {
            return false;
        }
        if (c.hp != kTuning.playerMaxHp || CountSfx(c.sfx, Sfx::Dodge) != 1 || c.judgement > kTuning.justDashWindowTicks ||
            player.dodgeInvulnTicks != kTuning.justDashInvulnTicks || world.HitstopTicks() != kTuning.justDashHitstopTicks) {
            reason = "회피 창 안에 겹친 잡몹 몸통에 맞지 않고 성공하지 않았다 (판정 " + std::to_string(c.judgement) + "): " + SfxList(c.sfx);
            return false;
        }
        for (int t = 0; t < kTickLimit && (world.HitstopTicks() > 0 || player.dashTicks > 0 || player.dodgeInvulnTicks > 0); ++t) {
            world.Step(Hold(0));
        }
        world.Step(Hold(0));
        if (player.hp != kTuning.playerMaxHp || Left(world.PlayerHurtBox()) <= Right((*world.Mobs().begin()).body)) {
            reason = "성공한 대시가 맞지 않고 잡몹을 지나가지 않았다";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    // (나) 성공한 뒤 잡몹에 겹친 채 두면 히트스톱 뒤 justDashInvulnTicks 번의 판정 동안 맞지 않고 그다음 판정에 맞는다
    ShooterOrder order;
    loomzero::World world;
    if (!SetUpJustDash(world, order, 1, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    PlaceHurtBoxLeftOf(world, Left((*world.Mobs().begin()).body), DodgeApproachGap());
    DodgeContact c;
    if (!DashUntilContact(world, c, reason)) {
        return false;
    }
    if (CountSfx(c.sfx, Sfx::Dodge) != 1) {
        reason = "검사 배치가 틀렸다: 잡몹에 성공하지 않았다";
        return false;
    }
    for (int i = 0; i < kTuning.justDashHitstopTicks; ++i) {
        OverlapPlayerWithMob(world);
        world.Step(Hold(0));
    }
    if (world.HitstopTicks() != 0 || player.dodgeInvulnTicks != kTuning.justDashInvulnTicks) {
        reason = "성공 히트스톱이 justDashHitstopTicks 틱이 아니거나 그동안 성공 무적 판정 수가 줄었다";
        return false;
    }
    for (int i = 0; i < kTuning.justDashInvulnTicks; ++i) {
        OverlapPlayerWithMob(world);
        world.Step(Hold(0));
        if (player.hp != kTuning.playerMaxHp) {
            reason = "성공 무적 " + std::to_string(i + 1) + " 번째 판정에 겹친 잡몹에 맞았다";
            return false;
        }
    }
    OverlapPlayerWithMob(world);
    const std::vector<Sfx> ev = StepSfx(world, Hold(0));
    if (player.hp != kTuning.playerMaxHp - order.contact || CountSfx(ev, Sfx::PlayerHurt) != 1 || CountSfx(ev, Sfx::Dodge) != 0) {
        reason = "성공 무적이 끝난 다음 판정에 겹친 잡몹의 접촉 피해를 받지 않았다: " + SfxList(ev);
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 회피 창은 앞 대시가 끝난 틱 뒤 justDashCooldownTicks 틱이 지나야 다시 열린다. 그보다 한 틱 이르게 다시 대시하면 대시는 나가도 창이 없고,
// 그 대시가 끝난 뒤 간격을 다 채우고 대시하면 창이 열린다
bool RunJustDashCooldownTest(std::string& reason) {
    // 창은 누른 틱의 판정에서 하나 줄어도 남아야 보이고, 간격은 대시가 끝난 뒤 서 있는 상태로 돌아올 틱이 있어야 다시 누를 수 있다
    if (kTuning.justDashWindowTicks < 2 || kTuning.justDashCooldownTicks < 2) {
        reason = "검사가 의미 없다: 회피 창이나 간격이 두 틱보다 짧다";
        return false;
    }
    loomzero::World world;
    if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
        return false;
    }
    world.Step(Hold(0));
    const loomzero::Player& player = world.PlayerState();
    // dir 쪽으로 대시를 누르고 끝날 때까지 돌린다. 누른 틱 뒤 창이 열렸는지 opened 에 남긴다
    const auto dash = [&world, &player, &reason](int dir, bool& opened) {
        world.Step(PressDash(dir));
        if (player.dashTicks != kTuning.dashTicks - 1) {
            reason = "검사 배치가 틀렸다: 대시가 나가지 않았다";
            return false;
        }
        opened = player.dodgeTicks > 0;
        if (opened && player.dodgeTicks != kTuning.justDashWindowTicks - 1) {
            reason = "대시를 누른 틱에 창이 justDashWindowTicks 로 열리지 않았다";
            return false;
        }
        for (int t = 0; t < kTickLimit && player.dashTicks > 0; ++t) {
            world.Step(Hold(0));
        }
        if (player.dashTicks != 0 || player.dodgeTicks != 0) {
            reason = "대시가 끝났는데 창이 닫히지 않았다";
            return false;
        }
        return true;
    };
    bool opened = false;
    if (!dash(1, opened)) {
        return false;
    }
    if (!opened) {
        reason = "앞 대시가 없는 첫 대시에 창이 열리지 않았다";
        return false;
    }
    // 대시가 끝난 틱 뒤 justDashCooldownTicks - 1 틱을 서 있다가 다음 틱에 누르면 아직 간격이 남았다
    for (int t = 1; t < kTuning.justDashCooldownTicks; ++t) {
        world.Step(Hold(0));
    }
    if (!dash(-1, opened)) {
        return false;
    }
    if (opened) {
        reason = "앞 대시가 끝난 뒤 justDashCooldownTicks 틱이 지나기 전에 다시 대시했는데 창이 열렸다";
        return false;
    }
    for (int t = 0; t < kTuning.justDashCooldownTicks; ++t) {
        world.Step(Hold(0));
    }
    if (!dash(1, opened)) {
        return false;
    }
    if (!opened) {
        reason = "앞 대시가 끝난 뒤 justDashCooldownTicks 틱이 지나고 대시했는데 창이 열리지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 이어 붙이기 시험 한 번. 적 탄에 창 안에서 성공하고 히트스톱이 끝난 첫 틱(성공 무적의 첫 판정, 틱 1)에 제자리 대시 점프로 대시를 끊은 뒤
// 바로 떼어 낮게 뛴다. 틱 pressTick 에 오른쪽으로 다시 대시를 누르고 누른 틱 뒤 창이 열렸는지 opened 에, 처음 땅에 내려선 틱을 landed 에 남긴다
bool RedashAfterDodge(int pressTick, bool& opened, int& landed, std::string& reason) {
    ShooterOrder order;
    loomzero::World world;
    if (!SetUpJustDash(world, order, 0, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    order.velocity = kDodgeShotVelocity;
    order.damage = 1;
    FireStep(world, order);
    if (world.EnemyShots().size() != 1) {
        reason = "잡몹이 적 탄을 한 발 쏘지 않았다";
        return false;
    }
    const loomzero::EnemyShot fired = world.EnemyShots().front();
    PlaceHurtBoxLeftOf(world, fired.x - fired.radius, DodgeApproachGap());
    DodgeContact c;
    if (!DashUntilContact(world, c, reason)) {
        return false;
    }
    if (CountSfx(c.sfx, loomzero::Sfx::Dodge) != 1) {
        reason = "검사 배치가 틀렸다: 적 탄에 성공하지 않았다: " + SfxList(c.sfx);
        return false;
    }
    for (int t = 0; t < kTickLimit && world.HitstopTicks() > 0; ++t) {
        world.Step(Hold(0));
    }
    world.Step(PressJump(0));
    if (player.dashTicks != 0 || !player.dashJump || player.body.grounded || player.dodgeInvulnTicks <= 0) {
        reason = "검사 배치가 틀렸다: 성공 무적 첫 판정에 대시 점프로 대시를 끊지 못했다";
        return false;
    }
    landed = 0;
    for (int tick = 2; tick < pressTick; ++tick) {
        world.Step(Hold(0));
        if (landed == 0 && player.body.grounded) {
            landed = tick;
        }
        if (player.hp != kTuning.playerMaxHp) {
            reason = "검사 배치가 틀렸다: 다시 대시하기 전에 맞았다";
            return false;
        }
    }
    world.Step(PressDash(1));
    if (player.dashTicks != kTuning.dashTicks - 1) {
        reason = "검사 배치가 틀렸다: 틱 " + std::to_string(pressTick) + " 에 다시 누른 대시가 나가지 않았다(땅에 내려서 서 있지 않다)";
        return false;
    }
    opened = player.dodgeTicks > 0;
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 간격은 성공 무적 동안 줄지 않아 대시를 일찍 끊어도 무적을 이어 붙이지 못한다. 성공 무적 판정 수를 I, 간격을 C 로 두고 성공 무적 첫 판정을
// 틱 1 로 세면, 대시 점프로 대시를 끊고 내려선 뒤 다시 대시할 때 창은 틱 I + C + 1 에 처음 열린다. 간격을 대시가 끝난 틱부터 세는 규칙에서
// 가장 이른 때, 성공 무적의 마지막 판정(I), 무적이 끝난 직후(I + 1), 한 틱 이른 I + C 에는 대시가 나가도 창이 없다. 누르는 틱마다 같은 배치를
// 새로 돌린다(앞서 누른 대시가 간격을 다시 채우므로)
bool RunJustDashChainTest(std::string& reason) {
    if (kTuning.justDashWindowTicks < 2) {
        reason = "검사가 의미 없다: 회피 창이 누른 틱의 판정 뒤에 남지 않는다";
        return false;
    }
    const int invuln = kTuning.justDashInvulnTicks;
    const int cooldown = kTuning.justDashCooldownTicks;
    bool opened = false;
    int landed = 0;
    if (!RedashAfterDodge(invuln + cooldown + 1, opened, landed, reason)) {
        return false;
    }
    if (!opened) {
        reason = "성공 무적이 끝난 판정 뒤 justDashCooldownTicks 틱이 지나고 다시 대시했는데 창이 열리지 않았다";
        return false;
    }
    if (landed == 0) {
        reason = "검사 배치가 틀렸다: 다시 대시하기 전에 땅에 내려서지 않았다";
        return false;
    }
    struct Press {
        int tick;
        const char* what;
    };
    std::vector<Press> closed = {{invuln, "성공 무적의 마지막 판정"}, {invuln + 1, "성공 무적이 끝난 직후"}, {invuln + cooldown, "간격이 한 틱 남은 때"}};
    // 대시가 끝난 틱(틱 1)부터 간격을 세면 틱 cooldown + 1 에 열린다. 내려선 틱에는 스크립트가 아직 공중 상태라 그다음 틱부터 누를 수 있다
    const int oldEarliest = std::max(cooldown + 1, landed + 2);
    if (oldEarliest < invuln) {
        closed.insert(closed.begin(), {oldEarliest, "간격을 대시가 끝난 틱부터 세면 가장 이른 때"});
    }
    for (const Press& press : closed) {
        if (!RedashAfterDodge(press.tick, opened, landed, reason)) {
            return false;
        }
        if (opened) {
            reason = std::string(press.what) + "(틱 " + std::to_string(press.tick) + ")에 다시 대시했는데 창이 열렸다";
            return false;
        }
    }
    return true;
}

// 회피 창은 대시가 이어지는 동안만 열려 있다. 대시 중에 베어 대시 베기로 바꾸면 대시는 이어져도 창이 닫히고, 대시 점프하거나 벽에 막혀
// 대시가 끝나면 창도 닫힌다
bool RunJustDashCloseTest(std::string& reason) {
    // 누른 틱과 다음 틱의 판정에서 하나씩 줄어도 남아야 닫힌 것을 가려낸다
    if (kTuning.justDashWindowTicks < 3) {
        reason = "검사가 의미 없다: 회피 창이 대시 둘째 판정 뒤까지 남지 않는다";
        return false;
    }
    // 평지 바닥 left 에 서서 오른쪽으로 대시를 누르고 창이 열렸는지 본다
    const auto startDash = [&reason](loomzero::World& world, float left) {
        if (!MakeWorld(world, kFlatRoom, reason)) {
            return false;
        }
        PlacePlayer(world, left, kFloorTop - kTuning.playerHeight);
        for (int t = 0; t < 3; ++t) {
            world.Step(Hold(0));
        }
        world.Step(PressDash(1));
        const loomzero::Player& p = world.PlayerState();
        if (p.dashTicks <= 0 || p.dodgeTicks != kTuning.justDashWindowTicks - 1) {
            reason = "검사 배치가 틀렸다: 대시를 누른 틱 뒤 창이 열린 대시가 이어지지 않았다";
            return false;
        }
        return true;
    };
    // (가) 대시 베기: 대시는 이어지고 창은 닫혀 다시 열리지 않는다
    {
        loomzero::World world;
        if (!startDash(world, 2.0f * kTileSize)) {
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        world.Step(PressAttack(1));
        if (player.swing.tag != "dashslash" || player.dashTicks <= 0 || player.dodgeTicks != 0) {
            reason = "대시 중에 대시 베기로 바꿨는데 대시가 이어지며 창이 닫히지 않았다";
            return false;
        }
        for (int t = 0; t < kTickLimit && (world.IsSwinging() || player.dashTicks > 0); ++t) {
            world.Step(Hold(0));
            if (player.dodgeTicks != 0) {
                reason = "대시 베기로 닫힌 창이 대시가 이어지는 동안 다시 열렸다";
                return false;
            }
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    // (나) 대시 점프
    {
        loomzero::World world;
        if (!startDash(world, 2.0f * kTileSize)) {
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        world.Step(PressJump(1));
        if (!player.dashJump || player.body.grounded || player.dashTicks != 0 || player.dodgeTicks != 0) {
            reason = "대시 점프로 대시를 끝냈는데 창이 닫히지 않았다";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    // (다) 벽: 대시 한 판정 반 거리에서 벽 쪽으로 대시하면 둘째 판정에 막혀 대시와 창이 함께 끝난다
    loomzero::World world;
    if (!startDash(world, kRightWallLeft - kTuning.playerWidth - PerTick(kTuning.dashSpeed) * 1.5f)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    world.Step(Hold(0));
    if (player.dashTicks != 0 || player.dodgeTicks != 0 || std::fabs(Right(player.body) - kRightWallLeft) > kEps) {
        reason = "벽에 막혀 대시가 끝났는데 창이 닫히지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 연습 설정 justDash 를 끄면 대시를 시작해도 회피 창이 없어, 창 길이 안의 판정에 겹친 적 탄에 보통대로 맞고 탄은 사라진다
bool RunJustDashToggleTest(std::string& reason) {
    using loomzero::Sfx;
    ShooterOrder order;
    loomzero::World world;
    if (!SetUpJustDash(world, order, 0, reason)) {
        return false;
    }
    world.MutablePractice().justDash = false;
    const loomzero::Player& player = world.PlayerState();
    order.velocity = kDodgeShotVelocity;
    order.damage = 1;
    FireStep(world, order);
    if (world.EnemyShots().size() != 1) {
        reason = "잡몹이 적 탄을 한 발 쏘지 않았다";
        return false;
    }
    const loomzero::EnemyShot fired = world.EnemyShots().front();
    PlaceHurtBoxLeftOf(world, fired.x - fired.radius, DodgeApproachGap());
    DodgeContact c;
    if (!DashUntilContact(world, c, reason)) {
        return false;
    }
    if (c.judgement > kTuning.justDashWindowTicks) {
        reason = "검사 배치가 틀렸다: 회피 창 길이 안의 판정에 겹치지 않았다 (판정 " + std::to_string(c.judgement) + ")";
        return false;
    }
    if (c.hp != kTuning.playerMaxHp - order.damage || !world.EnemyShots().empty() || CountSfx(c.sfx, Sfx::Dodge) != 0 ||
        player.dodgeInvulnTicks != 0 || world.Ghost().ticks != 0) {
        reason = "저스트 대시를 껐는데 대시 중에 겹친 적 탄을 피했다: " + SfxList(c.sfx);
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 회피 창은 적에게만 듣는다. 가시 띠 오른쪽 돌 바닥에서 대시 한 판정 반 거리를 두고 가시 쪽으로 대시하면, 누른 틱 뒤에는 창이 열린 채
// 살아 있고 둘째 판정에 가시에 닿아 보통대로 쓰러진다
bool RunJustDashSpikeTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kSpikeRoom, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const float spikeRight = framework::TileOrigin(kSpikeLastTx + 1, kTileSize);
    PlacePlayer(world, spikeRight + PerTick(kTuning.dashSpeed) * 1.5f, kFloorTop - kTuning.playerHeight);
    for (int t = 0; t < 3; ++t) {
        world.Step(Hold(0));
    }
    if (player.deadTicks != 0 || !player.body.grounded) {
        reason = "검사 배치가 틀렸다: 가시 옆 돌 바닥에 살아서 서지 못했다";
        return false;
    }
    world.Step(PressDash(-1));
    if (player.deadTicks != 0 || player.dashTicks <= 0 || player.dodgeTicks <= 0) {
        reason = "검사 배치가 틀렸다: 가시에 닿기 전 판정에 창이 열린 대시가 이어지지 않았다";
        return false;
    }
    world.Step(Hold(0));
    if (player.deadTicks != kTuning.respawnTicks || player.hp != 0) {
        reason = "회피 창이 열린 대시로 가시에 닿았는데 쓰러지지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// --- 표식 격발 ---

// 첫 살아 있는 잡몹의 표식 남은 틱. 잡몹이 없으면 -1
int FirstMobMark(const loomzero::World& world) { return LiveMobs(world) == 0 ? -1 : (*world.Mobs().begin()).markTicks; }

// 이번 틱(TickCount)에 남은 피해 기록(남은 순서)
std::vector<loomzero::DamageRecord> DamageThisTick(const loomzero::World& world) {
    std::vector<loomzero::DamageRecord> out;
    for (const loomzero::DamageRecord& r : world.DamageLog()) {
        if (r.tick == world.TickCount()) {
            out.push_back(r);
        }
    }
    return out;
}

// 피해 기록이 출처 source 한 건뿐인지
bool OnlyDamage(const std::vector<loomzero::DamageRecord>& log, DamageSource source) {
    return log.size() == 1 && log[0].source == source;
}

// 실패 메시지용 피해 기록 목록("Saber 2, Mark 4" 꼴)
std::string DamageList(const std::vector<loomzero::DamageRecord>& log) {
    std::string out;
    for (const loomzero::DamageRecord& r : log) {
        const char* name = "Debug";
        switch (r.source) {
            case DamageSource::Shot: name = "Shot"; break;
            case DamageSource::ChargedShot: name = "ChargedShot"; break;
            case DamageSource::Saber: name = "Saber"; break;
            case DamageSource::Mark: name = "Mark"; break;
            case DamageSource::Debug: break;
        }
        out += (out.empty() ? "" : ", ") + std::string(name) + " " + std::to_string(r.damage);
    }
    return out;
}

// 베기 피해 damage 가 거는 세이버 히트스톱
int SaberHitstop(int damage) { return kTuning.saberHitstopTicks + damage * kTuning.saberHitstopPerDamage; }

// 표식 시험 배치. 실제 Player 스크립트와 시트에 walker 잡몹을 붙여 kSlashRoom(플레이어 바로 앞에 잡몹이 붙어 선다)에 띄운다.
// 끝나면 플레이어는 잡몹 쪽(오른쪽)을 보고 서 있다
bool MakeMarkWorld(loomzero::World& world, std::string& reason, std::string_view walker = kDummyWalkerScript) {
    if (!MakeSlashWorld(world, kSlashRoom, reason, walker)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1 || world.PlayerState().body.facing != 1) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 잡몹이 하나 나오지 않았거나 잡몹 쪽을 보지 않는다";
        return false;
    }
    return true;
}

// 샷 키를 누르고(그 틱에 일반 샷이 나간다) 차지가 다 찰 때까지 누르고 있는다. 틱을 돌릴 때마다 afterStep() 을 부르고 거짓이면 멈춘다.
// 다 찼으면 true
template <typename AfterStep>
bool ChargeShotKey(loomzero::World& world, AfterStep&& afterStep) {
    world.Step(PressShot());
    if (!afterStep()) {
        return false;
    }
    for (int t = 0; t < kTickLimit && world.PlayerState().charge < 2; ++t) {
        world.Step(HoldShot());
        if (!afterStep()) {
            return false;
        }
    }
    return world.PlayerState().charge >= 2;
}

// 바로 앞 잡몹에 차지샷을 맞혀 표식을 건다. 뗀 틱에 차지샷이 맞히고 잡몹이 살아남아 표식이 markTicks 로 걸렸는지 보고, 차지샷의 히트스톱과
// 흔들림이 끝날 때까지 돌린다(뒤에 보는 히트스톱·흔들림이 격발 몫만 남게)
bool MarkFirstMob(loomzero::World& world, std::string& reason) {
    if (!ChargeShotKey(world, [] { return true; })) {
        reason = "검사 배치가 틀렸다: 샷 차지가 다 차지 않았다";
        return false;
    }
    world.Step(Hold(0));
    if (!OnlyDamage(DamageThisTick(world), DamageSource::ChargedShot) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: 뗀 틱에 차지샷이 바로 앞 잡몹을 맞히지 않았거나 잡몹이 쓰러졌다";
        return false;
    }
    if (FirstMobMark(world) != kTuning.markTicks) {
        reason = "차지샷에 맞고 살아남은 잡몹에 그 틱 표식이 markTicks 로 걸리지 않았다 (" + std::to_string(FirstMobMark(world)) + ")";
        return false;
    }
    for (int t = 0; t < kTickLimit && (world.HitstopTicks() > 0 || world.Shake().Active()); ++t) {
        world.Step(Hold(0));
    }
    if (FirstMobMark(world) <= 0) {
        reason = "검사 배치가 틀렸다: 차지샷의 히트스톱·흔들림이 끝나기 전에 표식이 다 지났다";
        return false;
    }
    return true;
}

// 베기가 잡몹에 처음 피해를 준 틱의 모습
struct BurstStep {
    int damage = 0;                           // 그 베기의 피해(swing.damage)
    int saberHitstop = 0;                     // 그 베기 피해가 거는 세이버 히트스톱
    int hpBefore = 0;                         // 그 틱 전 잡몹 체력
    int hpAfter = -1;                         // 그 틱 뒤 잡몹 체력. 쓰러졌으면 -1
    int mark = -1;                            // 그 틱 뒤 표식 남은 틱. 쓰러졌으면 -1
    int instance = -1;                        // 벤 잡몹의 인스턴스 번호
    int hitstop = 0;                          // 그 틱 뒤 남은 히트스톱
    int facing = 0;                           // 그 틱 뒤 플레이어가 보는 쪽
    bool shake = false;                       // 그 틱에 약한 흔들림이 새로 걸렸는지
    bool shaking = false;                     // 그 틱 뒤 화면이 흔들리고 있는지
    loomzero::HitBox hurt;                    // 그 틱 전 잡몹 피격 판정(서 있는 잡몹이라 그 틱 판정 자리와 같다)
    std::vector<loomzero::Sfx> sfx;           // 그 틱에 난 효과음
    std::vector<loomzero::DamageRecord> log;  // 그 틱 피해 기록(남은 순서)
    std::vector<loomzero::HitSpark> bursts;   // 그 틱에 생긴 격발 불꽃
};

// 베기를 누르고 바로 앞 잡몹이 처음 피해를 입은 틱까지 돌린다. hitstopOffset 이 있으면 누른 틱 뒤 markBurstHitstopTicks 를 그 베기의 세이버
// 히트스톱 + offset(1 이상)으로 바꾼다(부른 쪽이 TuningGuard 를 든다)
bool SlashUntilMobHit(loomzero::World& world, BurstStep& out, std::string& reason, const int* hitstopOffset = nullptr) {
    const loomzero::Player& player = world.PlayerState();
    loomzero::Input input = PressAttack();
    for (int t = 0; t < kTickLimit; ++t) {
        if (LiveMobs(world) != 1) {
            reason = "검사 배치가 틀렸다: 벨 잡몹이 하나가 아니다";
            return false;
        }
        const loomzero::Mob& mob = *world.Mobs().begin();
        const loomzero::HitBox hurt = world.MobHurtBox(mob);
        const int hp = mob.hp;
        const int instance = mob.instance;
        std::vector<loomzero::Sfx> sfx = StepSfx(world, input);
        input = Hold(0);
        if (t == 0) {
            if (!world.IsSwinging() || player.swing.damage <= 0) {
                reason = "검사 배치가 틀렸다: 공격을 누른 틱에 베기가 시작되지 않았다";
                return false;
            }
            out.damage = player.swing.damage;
            out.saberHitstop = SaberHitstop(out.damage);
        }
        std::vector<loomzero::DamageRecord> log = DamageThisTick(world);
        if (log.empty()) {
            if (!world.IsSwinging()) {
                reason = "검사 배치가 틀렸다: 베기가 바로 앞 잡몹에 닿지 않고 끝났다";
                return false;
            }
            if (t == 0 && hitstopOffset != nullptr) {
                loomzero::MutableTuning().markBurstHitstopTicks = std::max(1, out.saberHitstop + *hitstopOffset);
            }
            continue;
        }
        if (t == 0 && hitstopOffset != nullptr) {
            reason = "검사 배치가 틀렸다: 베기를 누른 틱에 맞아 격발 히트스톱을 바꿀 틈이 없다";
            return false;
        }
        out.hurt = hurt;
        out.hpBefore = hp;
        out.instance = instance;
        out.sfx = std::move(sfx);
        out.log = std::move(log);
        out.hpAfter = LiveMobs(world) == 1 ? FirstMobHp(world) : -1;
        out.mark = FirstMobMark(world);
        out.hitstop = world.HitstopTicks();
        out.facing = player.body.facing;
        out.shake = ShakeStarted(world.Shake(), kTuning.shakeLightPx, kTuning.shakeLightTicks);
        out.shaking = world.Shake().Active();
        out.bursts = NewSparks(world, loomzero::HitSparkKind::MarkBurst);
        return true;
    }
    reason = "검사 배치가 틀렸다: 베기가 잡몹을 맞히지 않았다";
    return false;
}

// 격발 없이 베기만 맞은 틱인지: 기록은 그 베기 피해의 Saber 하나이고 체력도 그만큼만 줄며, 격발 불꽃·MarkBurst 소리·흔들림이 없고
// 명중 소리는 SaberHit 하나, 히트스톱은 세이버 몫이다
bool PlainSlashHit(const BurstStep& b) {
    return OnlyDamage(b.log, DamageSource::Saber) && b.log[0].damage == b.damage && b.hpAfter == b.hpBefore - b.damage && b.bursts.empty() &&
           CountSfx(b.sfx, loomzero::Sfx::MarkBurst) == 0 && CountSfx(b.sfx, loomzero::Sfx::SaberHit) == 1 && b.hitstop == b.saberHitstop &&
           !b.shaking;
}

// 격발 불꽃 하나가 피격 판정 가운데에 플레이어가 보는 쪽(오른쪽)으로 남았고, 히트스톱이 세이버 히트스톱과 markBurstHitstopTicks 가운데
// 긴 쪽이며 약한 흔들림이 걸렸는지
bool CheckBurstEffects(const BurstStep& b, const std::string& what, std::string& reason) {
    if (b.bursts.size() != 1 || b.facing != 1 || !SparkAt(b.bursts[0], b.hurt, b.hurt.x, b.hurt.y, b.facing)) {
        reason = what + ": 격발 불꽃이 피격 판정 가운데에 플레이어가 보는 쪽으로 하나 남지 않았다 (" + std::to_string(b.bursts.size()) + " 개)";
        return false;
    }
    const int expect = std::max(b.saberHitstop, kTuning.markBurstHitstopTicks);
    if (b.hitstop != expect || !b.shake) {
        reason = what + ": 히트스톱이 세이버 히트스톱과 markBurstHitstopTicks 가운데 긴 쪽(" + std::to_string(expect) + ")이 아니거나 약한 흔들림이 " +
                 "걸리지 않았다 (" + std::to_string(b.hitstop) + ")";
        return false;
    }
    return true;
}

// 살아남은 표식 잡몹의 격발 틱인지: 기록은 Saber(베기 피해) 다음 Mark(markBurstDamage) 이고 체력이 둘의 합만큼 줄며 표식은 0 이다.
// 소리는 MarkBurst 와 베기 명중 SaberHit 만 하나씩 나고 Mark 몫의 명중 소리는 없다
bool CheckBurst(const BurstStep& b, const std::string& what, std::string& reason) {
    const int burst = kTuning.markBurstDamage;
    if (b.log.size() != 2 || b.log[0].source != DamageSource::Saber || b.log[0].damage != b.damage || b.log[1].source != DamageSource::Mark ||
        b.log[1].damage != burst || b.log[0].mobInstance != b.instance || b.log[1].mobInstance != b.instance) {
        reason = what + ": 표식 잡몹을 벤 틱의 피해 기록이 그 잡몹의 Saber(베기 피해) 다음 Mark(markBurstDamage) 가 아니다 (" + DamageList(b.log) + ")";
        return false;
    }
    if (b.hpAfter != b.hpBefore - b.damage - burst || b.mark != 0) {
        reason = what + ": 체력이 베기 피해와 격발 피해의 합만큼 줄지 않았거나 표식이 남았다 (표식 " + std::to_string(b.mark) + ")";
        return false;
    }
    if (CountSfx(b.sfx, loomzero::Sfx::MarkBurst) != 1 || CountSfx(b.sfx, loomzero::Sfx::SaberHit) != 1 || CountSfx(b.sfx, loomzero::Sfx::ShotHit) != 0 ||
        CountSfx(b.sfx, loomzero::Sfx::Explode) != 0) {
        reason = what + ": 격발 틱에 MarkBurst 소리와 베기 명중 SaberHit 만 하나씩 나지 않았다: " + SfxList(b.sfx);
        return false;
    }
    return CheckBurstEffects(b, what, reason);
}

// 일반 샷은 표식을 걸지 않는다. 차지샷에 맞고 살아남은 잡몹에는 그 틱에 markTicks 표식이 걸리고, 차지샷 히트스톱 동안은 줄지 않다가 그 뒤
// 틱마다 하나씩 줄어 markTicks 틱 뒤 0 이 된다. 다 지난 뒤에도, 남아 있는 동안에도 다시 차지샷을 맞히면 처음 값으로 돌아가고, 그 사이 맞힌
// 일반 샷은 표식을 건드리지 않는다. 막는 잡몹에 튕긴 차지샷은 표식을 걸지 않는다
bool RunMarkApplyTest(std::string& reason) {
    const int full = kTuning.markTicks;
    if (full < 2 || kTuning.chargedShotHitstopTicks < 1) {
        reason = "검사 배치가 틀렸다: 표식 틱이 두 틱보다 짧거나 차지샷 히트스톱이 없다";
        return false;
    }
    {
        loomzero::World world;
        if (!MakeMarkWorld(world, reason)) {
            return false;
        }
        // (가) 누른 틱의 일반 샷이 맞혀도, 모으는 동안에도 표식이 없다
        bool pressed = false;
        if (!ChargeShotKey(world, [&] {
                if (!pressed) {
                    pressed = true;
                    if (!OnlyDamage(DamageThisTick(world), DamageSource::Shot)) {
                        reason = "검사 배치가 틀렸다: 샷 키를 누른 틱에 일반 샷이 바로 앞 잡몹을 맞히지 않았다";
                        return false;
                    }
                }
                if (FirstMobMark(world) != 0) {
                    reason = "일반 샷에 맞은 잡몹에 표식이 걸렸다";
                    return false;
                }
                return true;
            })) {
            reason = reason.empty() ? "검사 배치가 틀렸다: 샷 차지가 다 차지 않았다" : reason;
            return false;
        }
        // (나) 차지샷: 그 틱에 처음 값, 히트스톱 동안 그대로, 그 뒤 틱마다 하나씩 줄어 full 틱 뒤 0
        world.Step(Hold(0));
        if (!OnlyDamage(DamageThisTick(world), DamageSource::ChargedShot) || LiveMobs(world) != 1 || world.HitstopTicks() == 0) {
            reason = "검사 배치가 틀렸다: 뗀 틱에 차지샷이 바로 앞 잡몹을 맞히고 히트스톱을 걸지 않았거나 잡몹이 쓰러졌다";
            return false;
        }
        if (FirstMobMark(world) != full) {
            reason = "차지샷에 맞고 살아남은 잡몹에 그 틱 표식이 markTicks 로 걸리지 않았다 (" + std::to_string(FirstMobMark(world)) + ")";
            return false;
        }
        for (int t = 0; t < kTickLimit && world.HitstopTicks() > 0; ++t) {
            world.Step(Hold(0));
            if (FirstMobMark(world) != full) {
                reason = "차지샷 히트스톱 동안 표식이 줄었다 (" + std::to_string(FirstMobMark(world)) + ")";
                return false;
            }
        }
        for (int k = 1; k <= full; ++k) {
            world.Step(Hold(0));
            if (world.HitstopTicks() != 0 || FirstMobMark(world) != full - k) {
                reason = "히트스톱이 끝난 뒤 표식이 틱마다 하나씩 줄지 않았다 (" + std::to_string(k) + " 틱째 " + std::to_string(FirstMobMark(world)) + ")";
                return false;
            }
        }
        for (int t = 0; t < kStayTicks; ++t) {
            world.Step(Hold(0));
            if (FirstMobMark(world) != 0) {
                reason = "0 이 된 표식이 다시 생겼다";
                return false;
            }
        }
        // (다) 다 지난 뒤 다시 맞힌 차지샷은 처음 값으로 건다
        if (!MarkFirstMob(world, reason)) {
            return false;
        }
        // (라) 남은 표식 위에서: 누른 틱에 맞힌 일반 샷과 모으는 동안은 틱마다 하나씩 줄 뿐이고, 다시 맞힌 차지샷은 처음 값으로 되돌린다
        int expect = FirstMobMark(world);
        pressed = false;
        if (!ChargeShotKey(world, [&] {
                if (!pressed) {
                    pressed = true;
                    if (!OnlyDamage(DamageThisTick(world), DamageSource::Shot)) {
                        reason = "검사 배치가 틀렸다: 샷 키를 다시 누른 틱에 일반 샷이 바로 앞 잡몹을 맞히지 않았다";
                        return false;
                    }
                }
                expect = std::max(expect - 1, 0);
                if (world.HitstopTicks() != 0 || FirstMobMark(world) != expect) {
                    reason = "표식이 남은 잡몹이 일반 샷을 맞거나 샷을 모으는 동안 표식이 틱마다 하나씩 줄지 않았다 (" + std::to_string(FirstMobMark(world)) +
                             ", 기대 " + std::to_string(expect) + ")";
                    return false;
                }
                return true;
            })) {
            reason = reason.empty() ? "검사 배치가 틀렸다: 샷 차지가 다시 다 차지 않았다" : reason;
            return false;
        }
        if (expect <= 0) {
            reason = "검사 배치가 틀렸다: 샷을 다시 모으는 동안 표식이 다 지났다";
            return false;
        }
        world.Step(Hold(0));
        if (!OnlyDamage(DamageThisTick(world), DamageSource::ChargedShot) || FirstMobMark(world) != full) {
            reason = "표식이 남은 잡몹에 다시 맞힌 차지샷이 표식을 처음 값으로 되돌리지 않았다 (" + std::to_string(expect) + " 에서 " +
                     std::to_string(FirstMobMark(world)) + ")";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    // (마) 막는 잡몹에 튕긴 차지샷
    loomzero::World world;
    if (!MakeMarkWorld(world, reason, kGuardedWalkerScript) || !(*world.Mobs().begin()).guarded) {
        reason = reason.empty() ? "검사 배치가 틀렸다: 잡몹이 막고 있지 않다" : reason;
        return false;
    }
    const int hp0 = FirstMobHp(world);
    if (!ChargeShotKey(world, [] { return true; })) {
        reason = "검사 배치가 틀렸다: 샷 차지가 다 차지 않았다";
        return false;
    }
    const std::vector<loomzero::Sfx> ev = StepSfx(world, Hold(0));
    const bool deflected = std::any_of(world.Shots().begin(), world.Shots().end(), [](const loomzero::Shot& s) { return s.charged && s.deflected; });
    if (CountSfx(ev, loomzero::Sfx::Deflect) != 1 || !deflected) {
        reason = "검사 배치가 틀렸다: 뗀 틱에 차지샷이 막는 잡몹에 튕기지 않았다: " + SfxList(ev);
        return false;
    }
    for (int t = 0; t <= kStayTicks; ++t) {
        if (FirstMobMark(world) != 0 || FirstMobHp(world) != hp0 || !world.DamageLog().empty()) {
            reason = "막는 잡몹에 튕긴 차지샷이 표식을 걸었거나 피해를 주었다";
            return false;
        }
        world.Step(Hold(0));
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 표식이 남은 잡몹을 베면 표식이 터진다. 그 틱 피해 기록은 Saber(베기 피해) 다음 Mark(markBurstDamage) 이고 체력이 둘의 합만큼 줄며 표식은
// 0 이 된다. 격발 불꽃 하나(피격 판정 가운데, 플레이어가 보는 쪽)와 MarkBurst 소리 하나, 베기 명중 SaberHit 하나만 나고 Mark 몫의 명중 소리는
// 없다. 히트스톱은 세이버 히트스톱과 markBurstHitstopTicks 가운데 긴 쪽이고 약한 흔들림이 걸린다. 같은 베기의 남은 프레임이나 다음 베기에서는
// 다시 터지지 않는다
bool RunMarkBurstTest(std::string& reason) {
    {
        loomzero::World world;
        if (!MakeMarkWorld(world, reason) || !MarkFirstMob(world, reason)) {
            return false;
        }
        BurstStep b;
        if (!SlashUntilMobHit(world, b, reason) || !CheckBurst(b, "기본 튜닝", reason)) {
            return false;
        }
        // 히트스톱으로 멈춘 틱에는 불꽃 틱도 줄지 않아 격발 틱의 불꽃이 새것처럼 보이므로, 멈추지 않은 틱에서만 새 불꽃을 본다
        for (int t = 0; t < kTickLimit && world.IsSwinging(); ++t) {
            const bool frozen = world.HitstopTicks() > 0;
            const std::vector<loomzero::Sfx> ev = StepSfx(world, Hold(0));
            if (CountSfx(ev, loomzero::Sfx::MarkBurst) != 0 || (!frozen && !NewSparks(world, loomzero::HitSparkKind::MarkBurst).empty()) ||
                !DamageThisTick(world).empty()) {
                reason = "같은 베기의 남은 프레임에 표식이 다시 터졌거나 잡몹이 또 맞았다: " + SfxList(ev);
                return false;
            }
        }
        BurstStep again;
        if (!SlashUntilMobHit(world, again, reason)) {
            return false;
        }
        if (!PlainSlashHit(again) || again.mark != 0) {
            reason = "터진 표식이 다음 베기에 다시 터졌다 (" + DamageList(again.log) + "): " + SfxList(again.sfx);
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    // 히트스톱은 긴 쪽이다: markBurstHitstopTicks 를 그 베기의 세이버 히트스톱보다 한 틱 길게·짧게 바꿔 본다
    for (const int offset : {1, -1}) {
        const TuningGuard guard;
        loomzero::World world;
        BurstStep b;
        if (!MakeMarkWorld(world, reason) || !MarkFirstMob(world, reason) || !SlashUntilMobHit(world, b, reason, &offset) ||
            !CheckBurst(b, offset > 0 ? "격발 히트스톱이 세이버보다 긴 튜닝" : "격발 히트스톱이 세이버보다 짧은 튜닝", reason)) {
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    return true;
}

// 베기에 쓰러진 표식 잡몹도 격발 불꽃·MarkBurst 소리·히트스톱·약한 흔들림은 나지만, 피해 기록은 Saber 하나뿐이고 Mark 피해는 없다.
// 명중 소리 대신 Explode 가 한 번 난다
bool RunMarkBurstKillTest(std::string& reason) {
    loomzero::World world;
    if (!MakeMarkWorld(world, reason) || !MarkFirstMob(world, reason)) {
        return false;
    }
    world.SetMobHp(FirstLiveMob(world), 1);
    BurstStep b;
    if (!SlashUntilMobHit(world, b, reason)) {
        return false;
    }
    if (b.hpAfter != -1 || LiveMobs(world) != 0) {
        reason = "검사 배치가 틀렸다: 체력 1 인 표식 잡몹이 베기에 쓰러지지 않았다";
        return false;
    }
    if (!OnlyDamage(b.log, DamageSource::Saber) || b.log[0].damage != b.damage) {
        reason = "베기에 쓰러진 표식 잡몹의 피해 기록이 Saber 하나가 아니다 (" + DamageList(b.log) + ")";
        return false;
    }
    if (CountSfx(b.sfx, loomzero::Sfx::MarkBurst) != 1 || CountSfx(b.sfx, loomzero::Sfx::Explode) != 1 ||
        CountSfx(b.sfx, loomzero::Sfx::SaberHit) != 0 || CountSfx(b.sfx, loomzero::Sfx::ShotHit) != 0) {
        reason = "베기에 쓰러진 표식 잡몹에서 MarkBurst 와 Explode 만 하나씩 나지 않았다: " + SfxList(b.sfx);
        return false;
    }
    return CheckBurstEffects(b, "베기에 쓰러진 표식 잡몹", reason) && NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 베기에는 살아남고 격발의 Mark 피해로 쓰러진 표식 잡몹. 그 틱 피해 기록은 Saber 다음 Mark 이고 소리는 SaberHit·MarkBurst·Explode 차례로 나며,
// 잡몹 자리에 폭발이 하나 생기고 격발 불꽃·히트스톱·흔들림도 난다. 쓰러진 잡몹 칸은 같은 틱 끝에 걷혀 칸 수가 준다
bool RunMarkBurstFinishTest(std::string& reason) {
    if (kTuning.markBurstDamage < 1) {
        reason = "검사 배치가 틀렸다: 격발 피해가 없다";
        return false;
    }
    loomzero::World world;
    if (!MakeMarkWorld(world, reason) || !MarkFirstMob(world, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    // 베기를 누른 뒤 그 베기 피해를 읽어 체력을 베기 피해 + 1 로 맞춘다(베기에는 1 이 남고 격발 피해에 쓰러진다)
    world.Step(PressAttack());
    if (!world.IsSwinging() || player.swing.damage <= 0 || !DamageThisTick(world).empty()) {
        reason = "검사 배치가 틀렸다: 공격을 누른 틱에 베기가 시작되지 않았거나 그 틱에 맞았다";
        return false;
    }
    BurstStep b;
    b.damage = player.swing.damage;
    b.saberHitstop = SaberHitstop(b.damage);
    world.SetMobHp(FirstLiveMob(world), b.damage + 1);
    loomzero::Body body;
    size_t slots = 0;
    for (int t = 0; t < kTickLimit && b.log.empty(); ++t) {
        if (LiveMobs(world) != 1 || !world.IsSwinging()) {
            reason = "검사 배치가 틀렸다: 베기가 바로 앞 잡몹에 닿지 않고 끝났다";
            return false;
        }
        const loomzero::Mob& mob = *world.Mobs().begin();
        b.hurt = world.MobHurtBox(mob);
        b.hpBefore = mob.hp;
        b.instance = mob.instance;
        body = mob.body;
        slots = world.Mobs().Size();
        b.sfx = StepSfx(world, Hold(0));
        b.log = DamageThisTick(world);
    }
    if (b.log.empty() || b.hpBefore != b.damage + 1) {
        reason = "검사 배치가 틀렸다: 베기가 체력을 맞춘 잡몹을 맞히지 않았다";
        return false;
    }
    b.hitstop = world.HitstopTicks();
    b.facing = player.body.facing;
    b.shake = ShakeStarted(world.Shake(), kTuning.shakeLightPx, kTuning.shakeLightTicks);
    b.bursts = NewSparks(world, loomzero::HitSparkKind::MarkBurst);
    if (b.log.size() != 2 || b.log[0].source != DamageSource::Saber || b.log[0].damage != b.damage || b.log[1].source != DamageSource::Mark ||
        b.log[1].damage != kTuning.markBurstDamage || b.log[0].mobInstance != b.instance || b.log[1].mobInstance != b.instance) {
        reason = "베기에 살아남은 표식 잡몹의 피해 기록이 Saber 다음 Mark 가 아니다 (" + DamageList(b.log) + ")";
        return false;
    }
    if (b.sfx != std::vector<loomzero::Sfx>{loomzero::Sfx::SaberHit, loomzero::Sfx::MarkBurst, loomzero::Sfx::Explode}) {
        reason = "격발 피해에 쓰러진 틱의 소리가 SaberHit, MarkBurst, Explode 가 아니다: " + SfxList(b.sfx);
        return false;
    }
    int explosions = 0;
    bool atMob = true;
    for (const loomzero::Explosion& e : world.Explosions()) {
        if (e.ticks == kTuning.explosionTicks) {
            ++explosions;
            atMob = atMob && std::fabs(e.x - body.x) <= kEps && std::fabs(e.y - body.y) <= kEps;
        }
    }
    if (explosions != 1 || !atMob) {
        reason = "격발 피해에 쓰러진 잡몹 자리에 폭발이 하나 생기지 않았다 (" + std::to_string(explosions) + " 개)";
        return false;
    }
    if (LiveMobs(world) != 0 || world.Mobs().Size() != slots - 1) {
        reason = "격발 피해에 쓰러진 잡몹 칸이 같은 틱 끝에 걷히지 않았다 (칸 " + std::to_string(slots) + " 에서 " + std::to_string(world.Mobs().Size()) + ")";
        return false;
    }
    return CheckBurstEffects(b, "격발 피해에 쓰러진 표식 잡몹", reason) && NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 다 지난 표식은 터지지 않는다. 표식이 0 이 된 뒤 베면 기록은 Saber 하나이고 격발 불꽃·MarkBurst 소리·흔들림이 없으며 히트스톱은 세이버 몫이다
bool RunMarkExpiredTest(std::string& reason) {
    loomzero::World world;
    if (!MakeMarkWorld(world, reason) || !MarkFirstMob(world, reason)) {
        return false;
    }
    for (int t = 0; t < kTickLimit && FirstMobMark(world) > 0; ++t) {
        world.Step(Hold(0));
    }
    if (FirstMobMark(world) != 0) {
        reason = "검사 배치가 틀렸다: 표식이 다 지나지 않았다";
        return false;
    }
    BurstStep b;
    if (!SlashUntilMobHit(world, b, reason)) {
        return false;
    }
    if (!PlainSlashHit(b)) {
        reason = "다 지난 표식이 베기에 터졌다 (" + DamageList(b.log) + "): " + SfxList(b.sfx);
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 연습 설정 markBurst 를 끄면 차지샷이 표식을 걸지 않고 그 잡몹을 베어도 터지지 않는다. 다시 켜면 차지샷이 표식을 건다(설정이 가르는지 본다)
bool RunMarkToggleTest(std::string& reason) {
    loomzero::World world;
    if (!MakeMarkWorld(world, reason)) {
        return false;
    }
    world.MutablePractice().markBurst = false;
    if (!ChargeShotKey(world, [] { return true; })) {
        reason = "검사 배치가 틀렸다: 샷 차지가 다 차지 않았다";
        return false;
    }
    world.Step(Hold(0));
    if (!OnlyDamage(DamageThisTick(world), DamageSource::ChargedShot) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: 뗀 틱에 차지샷이 바로 앞 잡몹을 맞히지 않았거나 잡몹이 쓰러졌다";
        return false;
    }
    if (FirstMobMark(world) != 0) {
        reason = "markBurst 를 껐는데 차지샷이 표식을 걸었다";
        return false;
    }
    for (int t = 0; t < kTickLimit && (world.HitstopTicks() > 0 || world.Shake().Active()); ++t) {
        world.Step(Hold(0));
    }
    BurstStep b;
    if (!SlashUntilMobHit(world, b, reason)) {
        return false;
    }
    if (!PlainSlashHit(b)) {
        reason = "markBurst 를 끈 채 차지샷을 맞힌 잡몹을 베었는데 표식이 터졌다 (" + DamageList(b.log) + "): " + SfxList(b.sfx);
        return false;
    }
    // 베기가 끝날 때까지 돌리고 잠깐 서 있다가 다시 쏜다
    for (int t = 0; t < kTickLimit && world.IsSwinging(); ++t) {
        world.Step(Hold(0));
    }
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
    }
    world.MutablePractice().markBurst = true;
    return MarkFirstMob(world, reason) && NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// --- 누름을 받지 않는 상태의 샷 충전 ---

// 플레이어 스크립트의 지금 상태 이름
std::string PlayerScriptState(loomzero::World& world) {
    const loom::Scheduler* sched = world.ScriptScheduler();
    return sched == nullptr ? std::string() : std::string(sched->StateNameOf(world.PlayerState().instance));
}

// 샷 키를 누르고 충전이 다 찰 때까지 누르고 있다가 뗀 모습. 틱 수는 누른 틱을 1 로 센다
struct ChargeRun {
    std::string pressState;            // 누르기 전 플레이어 스크립트 상태
    bool pressFired = false;           // 누른 틱에 일반 샷이 나갔는지(샷 수가 늘었다)
    std::vector<loomzero::Sfx> pressSfx;  // 누른 틱에 난 효과음
    int toStart = -1;                  // 충전이 1(모으는 중)이 된 틱
    int toFull = -1;                   // 충전이 2(다 모음)가 된 틱
    bool releasedCharged = false;      // 뗀 틱에 차지샷이 나가고(ChargedShot 소리, 차지 머즐 플래시) 충전이 풀렸는지
};

// 지금 틱부터 샷 키를 누르고 충전이 2 가 될 때까지 누르고 있다가 뗀다. 충전은 0 에서 1 을 거쳐 2 로만 올라가야 한다
bool HoldShotUntilFull(loomzero::World& world, ChargeRun& out, std::string& reason) {
    const loomzero::Player& player = world.PlayerState();
    out.pressState = PlayerScriptState(world);
    const size_t shots = world.Shots().size();
    out.pressSfx = StepSfx(world, PressShot());
    out.pressFired = world.Shots().size() > shots;
    int last = 0;
    for (int t = 1; t <= kTickLimit; ++t) {
        if (t > 1) {
            world.Step(HoldShot());
        }
        if (player.charge < last || player.charge > last + 1) {
            reason = "샷 키를 누르고 있는 동안 충전이 0, 1, 2 차례로 오르지 않았다 (" + std::to_string(t) + " 틱째 " + std::to_string(last) + " 에서 " +
                     std::to_string(player.charge) + ")";
            return false;
        }
        if (player.charge == 1 && out.toStart < 0) {
            out.toStart = t;
        }
        last = player.charge;
        if (player.charge == 2) {
            out.toFull = t;
            break;
        }
    }
    if (out.toFull < 0) {
        reason = "샷 키를 누르고 있어도 충전이 다 차지 않았다 (누른 상태 " + out.pressState + ")";
        return false;
    }
    // 차지샷은 앞에 잡몹이 있으면 낸 틱에 맞고 사라지므로 샷 수 대신 소리와 머즐 플래시로 본다
    const std::vector<loomzero::Sfx> ev = StepSfx(world, Hold(0));
    out.releasedCharged = CountSfx(ev, loomzero::Sfx::ChargedShot) == 1 && player.muzzleTick == world.TickCount() && player.muzzleCharged &&
                          player.charge == 0;
    return true;
}

// 충전이 서서 누른 기준과 같은 틱에 1·2 가 되고 뗀 틱에 차지샷이 나갔는지
bool SameChargeTiming(const ChargeRun& run, const ChargeRun& base, const std::string& what, std::string& reason) {
    if (run.toStart != base.toStart || run.toFull != base.toFull || !run.releasedCharged) {
        reason = what + ": 누른 틱부터 센 충전이 서서 누른 것과 같은 틱에 1·2 가 되지 않았거나 뗀 틱에 차지샷이 나가지 않았다 (1: " +
                 std::to_string(run.toStart) + "/" + std::to_string(base.toStart) + ", 2: " + std::to_string(run.toFull) + "/" +
                 std::to_string(base.toFull) + ")";
        return false;
    }
    return true;
}

// 베기·밀려남처럼 샷 누름을 받지 않는 상태에서 누른 샷 키도 누르고 있으면 그 틱부터 충전을 센다. 스크립트 충전 상수는 옮겨 적지 않고
// 같은 방에서 서서 누른 기준과 충전이 1·2 가 되는 틱 수를 견준다. 이벤트로 새 상태에 들어간 틱은 update 가 돌지 않아 셈이 한 틱 밀리므로
// 충전하는 동안 공격 누름 같은 입력은 섞지 않는다. 그동안 일어나는 상태 전환(베기 끝, 착지)은 이벤트로 일어나지 않아 셈을 건너뛰지 않는다
//  (가) 서서 누르면 그 틱에 일반 샷과 Shot 소리가 나고, 누르고 있으면 차서 뗀 틱에 차지샷이 나간다(기준)
//  (나) 베기 상자가 켜진 틱에 누르면 그 틱에 일반 샷도 Shot 소리도 없고, 충전은 기준과 같은 틱에 찬다
//  (다) 베기가 끝나 IsSwinging 이 거짓이 된 바로 다음 틱(스크립트는 아직 베기 상태다)에 누르면 기준과 같은 틱에 찬다
bool RunShotChargeSlashTest(std::string& reason) {
    ChargeRun base;
    {
        loomzero::World world;
        if (!MakeSlashWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            reason = reason.empty() ? "검사 배치가 틀렸다: 바닥에 서지 않았다" : reason;
            return false;
        }
        if (!HoldShotUntilFull(world, base, reason)) {
            return false;
        }
        if (!base.pressFired || CountSfx(base.pressSfx, loomzero::Sfx::Shot) != 1 || !base.releasedCharged || base.toStart < 1 ||
            base.toFull <= base.toStart) {
            reason = "서서 누른 샷 키가 그 틱에 일반 샷과 Shot 소리를 내지 않았거나, 누르고 있어도 모으는 중을 거쳐 차서 차지샷이 나가지 않았다: " +
                     SfxList(base.pressSfx);
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    // (나) 베기 상자가 켜진 틱
    {
        loomzero::World world;
        if (!MakeSlashWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            reason = reason.empty() ? "검사 배치가 틀렸다: 바닥에 서지 않았다" : reason;
            return false;
        }
        world.Step(PressAttack());
        loomzero::HitBox box;
        for (int t = 0; t < kTickLimit && world.IsSwinging() && !world.PlayerAttackBox(box); ++t) {
            world.Step(Hold(0));
        }
        if (!world.PlayerAttackBox(box)) {
            reason = "검사 배치가 틀렸다: 베기 상자가 켜지지 않았다";
            return false;
        }
        ChargeRun run;
        if (!HoldShotUntilFull(world, run, reason)) {
            return false;
        }
        if (run.pressState != "Slash1") {
            reason = "검사 배치가 틀렸다: 베기 상자가 켜진 틱에 스크립트가 Slash1 이 아니다 (" + run.pressState + ")";
            return false;
        }
        if (run.pressFired || CountSfx(run.pressSfx, loomzero::Sfx::Shot) != 0) {
            reason = "베는 도중에 누른 샷 키가 그 틱에 일반 샷이나 Shot 소리를 냈다: " + SfxList(run.pressSfx);
            return false;
        }
        if (!SameChargeTiming(run, base, "베는 도중에 누른 샷 키", reason) || !NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    // (다) 베기가 끝난 바로 다음 틱
    loomzero::World world;
    if (!MakeSlashWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
        reason = reason.empty() ? "검사 배치가 틀렸다: 바닥에 서지 않았다" : reason;
        return false;
    }
    world.Step(PressAttack());
    for (int t = 0; t < kTickLimit && world.IsSwinging(); ++t) {
        world.Step(Hold(0));
    }
    if (world.IsSwinging()) {
        reason = "검사 배치가 틀렸다: 베기가 끝나지 않았다";
        return false;
    }
    ChargeRun run;
    if (!HoldShotUntilFull(world, run, reason)) {
        return false;
    }
    if (run.pressState != "Slash1") {
        reason = "검사 배치가 틀렸다: 베기가 끝난 다음 틱에 스크립트가 이미 Slash1 을 나갔다 (" + run.pressState + ")";
        return false;
    }
    return SameChargeTiming(run, base, "베기가 끝난 바로 다음 틱에 누른 샷 키", reason) && NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 맞고 밀려나는 동안(스크립트 Hurt) 누른 샷 키는 일반 샷 없이 그 틱부터 충전을 센다. 서서 누른 기준과 같은 틱에 1·2 가 되고 뗀 틱에 차지샷이
// 나간다(밀려남이 끝나 공중으로 가는 전환과 착지도 셈을 건너뛰지 않는다). 접촉 피해를 주는 잡몹에 겹쳐 맞고, 스크립트가 Hurt 에 들어간 뒤
// 아직 밀려나는 틱에 누른다
bool RunShotChargeHurtTest(std::string& reason) {
    ChargeRun base;
    {
        ShooterOrder order;
        loomzero::World world;
        if (!SetUpJustDash(world, order, 1, reason) || !HoldShotUntilFull(world, base, reason)) {
            return false;
        }
    }
    ShooterOrder order;
    loomzero::World world;
    if (!SetUpJustDash(world, order, 1, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    OverlapPlayerWithMob(world);
    world.Step(Hold(0));
    if (player.hp != kTuning.playerMaxHp - 1 || player.hurtTicks <= 0) {
        reason = "검사 배치가 틀렸다: 잡몹에 겹쳤는데 맞지 않았다";
        return false;
    }
    // 맞음 이벤트는 피격 히트스톱이 끝난 뒤 스크립트 틱에서 받으므로 스크립트가 Hurt 에 들어갈 때까지 돌린다
    for (int t = 0; t < kTickLimit && (world.HitstopTicks() > 0 || PlayerScriptState(world) != "Hurt") && player.hurtTicks > 0; ++t) {
        world.Step(Hold(0));
    }
    const int hp = player.hp;
    ChargeRun run;
    if (player.hurtTicks <= 0 || !HoldShotUntilFull(world, run, reason)) {
        reason = reason.empty() ? "검사 배치가 틀렸다: 스크립트가 Hurt 에 들어가기 전에 밀려남이 끝났다" : reason;
        return false;
    }
    if (run.pressState != "Hurt" || player.hp != hp) {
        reason = "검사 배치가 틀렸다: 누른 틱에 스크립트가 Hurt 가 아니었거나 충전하는 동안 또 맞았다 (" + run.pressState + ")";
        return false;
    }
    if (run.pressFired || CountSfx(run.pressSfx, loomzero::Sfx::Shot) != 0) {
        reason = "밀려나는 동안 누른 샷 키가 그 틱에 일반 샷이나 Shot 소리를 냈다: " + SfxList(run.pressSfx);
        return false;
    }
    return SameChargeTiming(run, base, "밀려나는 동안 누른 샷 키", reason) && NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 샷 키를 누른 입력(shotPressed)만 있고 누르고 있음(shotHeld)이 없으면 그 틱에 일반 샷은 나가지만 충전은 세지 않는다. 서서 누르고 있을 때
// 다 차는 틱 수보다 넉넉히 기다려도 충전은 0 이고 차지샷도 없다
bool RunShotPressWithoutHoldTest(std::string& reason) {
    loomzero::World world;
    if (!MakeSlashWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
        reason = reason.empty() ? "검사 배치가 틀렸다: 바닥에 서지 않았다" : reason;
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    loomzero::Input press = Hold(0);
    press.shotPressed = true;
    const size_t shots = world.Shots().size();
    const std::vector<loomzero::Sfx> ev = StepSfx(world, press);
    if (world.Shots().size() != shots + 1 || CountSfx(ev, loomzero::Sfx::Shot) != 1) {
        reason = "누르고 있음 없이 누른 샷 키가 그 틱에 일반 샷을 내지 않았다: " + SfxList(ev);
        return false;
    }
    // 기준: 같은 방에서 서서 누르고 있을 때 다 차는 틱 수
    ChargeRun base;
    {
        loomzero::World ref;
        if (!MakeSlashWorld(ref, kFlatRoom, reason) || !StepUntilGrounded(ref, Hold(0)) || !HoldShotUntilFull(ref, base, reason)) {
            reason = reason.empty() ? "검사 배치가 틀렸다: 기준 충전을 재지 못했다" : reason;
            return false;
        }
    }
    for (int t = 0; t < base.toFull + kStayTicks; ++t) {
        if (player.charge != 0 || ChargedShots(world) != 0) {
            reason = "누르고 있음 없이 누른 샷 키가 충전을 세었다 (" + std::to_string(t) + " 틱 뒤 충전 " + std::to_string(player.charge) + ")";
            return false;
        }
        world.Step(Hold(0));
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// --- 즉시 풀차지 ---

// 샷 키를 누르거나 뗀 틱에 나간 샷. 앞에 잡몹이 있으면 샷이 낸 틱에 맞고 사라질 수 있으므로 샷 수 대신 소리로 센다
struct ShotSfxCount {
    int normal = 0;   // Shot 소리(일반 샷)
    int charged = 0;  // ChargedShot 소리(차지샷)
};

ShotSfxCount StepShotSfx(loomzero::World& world, const loomzero::Input& input) {
    const std::vector<loomzero::Sfx> ev = StepSfx(world, input);
    return {CountSfx(ev, loomzero::Sfx::Shot), CountSfx(ev, loomzero::Sfx::ChargedShot)};
}

// 저스트 대시 성공으로 충전을 쥐는 시험의 모습
struct DodgeCharge {
    int chargeBefore = 0;                  // 성공 직전 버스터 충전 단계
    std::vector<loomzero::Sfx> eventSfx;  // 히트스톱이 끝난 첫 틱(스크립트가 JustDodge 이벤트를 받는 틱)에 난 효과음
};

// 저스트 대시 시험 배치에서 적 탄을 한 발 쏘게 하고 대시로 맞서 저스트 대시에 성공한 뒤, 성공 히트스톱 동안 충전이 그대로이고 샷이
// 나가지 않는지 보며 히트스톱이 끝난 첫 틱까지 돌린다. shotHeld 면 대시를 누를 때 샷 키도 눌러 내내 누르고 있는다. pressInHitstop 이면
// 성공 히트스톱의 첫 틱에 샷 키를 눌러 그 뒤로 누르고 있는다
bool DodgeForCharge(loomzero::World& world, ShooterOrder& order, bool shotHeld, DodgeCharge& out, std::string& reason,
                    bool pressInHitstop = false) {
    order.velocity = kDodgeShotVelocity;
    order.damage = 1;
    FireStep(world, order);
    if (world.EnemyShots().size() != 1) {
        reason = "검사 배치가 틀렸다: 잡몹이 적 탄을 한 발 쏘지 않았다";
        return false;
    }
    const loomzero::EnemyShot fired = world.EnemyShots().front();
    PlaceHurtBoxLeftOf(world, fired.x - fired.radius, DodgeApproachGap());
    DodgeContact c;
    if (!DashUntilContact(world, c, reason, shotHeld)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    if (CountSfx(c.sfx, loomzero::Sfx::Dodge) != 1 || c.hp != kTuning.playerMaxHp || world.HitstopTicks() == 0) {
        reason = "검사 배치가 틀렸다: 대시가 적 탄에 닿아 저스트 대시에 성공하지 않았다: " + SfxList(c.sfx);
        return false;
    }
    out.chargeBefore = c.chargeBefore;
    const int frozen = player.charge;
    loomzero::Input hold = Hold(0);
    hold.shotHeld = shotHeld || pressInHitstop;
    for (int t = 0; t < kTickLimit && world.HitstopTicks() > 0; ++t) {
        const ShotSfxCount frozenShots = StepShotSfx(world, pressInHitstop && t == 0 ? PressShot() : hold);
        if (player.charge != frozen || frozenShots.normal != 0 || frozenShots.charged != 0) {
            reason = "저스트 대시 성공 히트스톱 동안 충전 단계가 바뀌었거나 샷이 나갔다";
            return false;
        }
    }
    out.eventSfx = StepSfx(world, hold);
    return true;
}

// 즉시 풀차지 시험 배치. 저스트 대시 시험과 같은 방·잡몹으로 띄우고 설정을 고친 뒤 샷 키를 누르지 않은 채 저스트 대시에 성공한다
bool SetUpInstantCharge(loomzero::World& world, ShooterOrder& order, std::string& reason) {
    DodgeCharge dc;
    if (!SetUpJustDash(world, order, 0, reason)) {
        return false;
    }
    if (!DodgeForCharge(world, order, false, dc, reason)) {
        return false;
    }
    if (dc.chargeBefore != 0) {
        reason = "검사 배치가 틀렸다: 샷 키를 누르지 않았는데 성공 직전 충전이 있다";
        return false;
    }
    return true;
}

// 샷 키를 누르지 않은 채 저스트 대시에 성공하면 히트스톱이 끝난 첫 틱에 다 모은 충전(2)을 쥐고(충전 완료 소리 ChargeReady 한 번) 샷은
// 아직 없다. 쥔 충전은 기다려도 그대로이고,
// 샷 키를 누르는 그 틱에 차지샷 한 발만 나가며(일반 샷 없음) 충전이 0 이 된다. 같은 누름을 다 모이기 전까지 누르고 있다 떼도 차지샷이 또
// 나가지 않는다
bool RunInstantChargeBankedTest(std::string& reason) {
    ShooterOrder order;
    loomzero::World world;
    if (!SetUpJustDash(world, order, 0, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    DodgeCharge dc;
    if (!DodgeForCharge(world, order, false, dc, reason)) {
        return false;
    }
    if (dc.chargeBefore != 0 || player.charge != 2 || !world.Shots().empty() || CountSfx(dc.eventSfx, loomzero::Sfx::ChargeReady) != 1) {
        reason = "샷 키를 누르지 않은 채 저스트 대시에 성공했는데 히트스톱이 끝난 첫 틱에 다 모은 충전을 ChargeReady 소리와 함께 쥐지 않았거나 샷이 " +
                 std::string("나갔다 (충전 ") + std::to_string(dc.chargeBefore) + " -> " + std::to_string(player.charge) + "): " + SfxList(dc.eventSfx);
        return false;
    }
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
        if (player.charge != 2 || !world.Shots().empty()) {
            reason = "쥔 충전이 샷 키를 누르기 전에 풀렸거나 샷이 나갔다";
            return false;
        }
    }
    const ShotSfxCount press = StepShotSfx(world, PressShot());
    if (press.charged != 1 || press.normal != 0 || !player.muzzleCharged || player.muzzleTick != world.TickCount() || player.charge != 0) {
        reason = "쥔 충전이 있을 때 누른 샷 키가 그 틱에 차지샷 한 발만 내고 충전을 풀지 않았다 (차지샷 " + std::to_string(press.charged) +
                 ", 일반 샷 " + std::to_string(press.normal) + ", 충전 " + std::to_string(player.charge) + ")";
        return false;
    }
    // 같은 누름을 모으는 중(1)이 될 때까지 누르고 있다가 다 모이기 전에 뗀다
    for (int t = 0; t < kTickLimit && player.charge == 0; ++t) {
        if (StepShotSfx(world, HoldShot()).charged != 0) {
            reason = "차지샷을 낸 누름을 누르고 있는데 차지샷이 또 나갔다";
            return false;
        }
    }
    if (player.charge != 1) {
        reason = "차지샷을 낸 뒤 같은 누름을 누르고 있는데 충전이 처음부터 모으는 중(1)으로 다시 쌓이지 않았다 (" + std::to_string(player.charge) + ")";
        return false;
    }
    const ShotSfxCount release = StepShotSfx(world, Hold(0));
    if (release.charged != 0 || release.normal != 0 || player.charge != 0) {
        reason = "쥔 충전으로 차지샷을 낸 누름을 다 모이기 전에 뗐는데 샷이 또 나갔거나 충전이 남았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 샷 키를 누르고 있어 아직 다 모이지 않은 채(성공 직전 충전 2 미만) 저스트 대시에 성공하면 히트스톱이 끝난 첫 틱에 충전이 2 가 된다
// (ChargeReady 한 번).
//  (가) 바로 떼면 차지샷 한 발이 나가고 충전이 풀린다. 쥔 충전도 함께 버려서 다음에 누르면 일반 샷이다
//  (나) 떼지 않고 누르고 있는 동안 충전은 2 그대로이고(누른 틱 수로 센 단계로 내려가지 않는다), 떼면 차지샷 한 발이다
bool RunInstantChargeHeldTest(std::string& reason) {
    for (const bool keepHolding : {false, true}) {
        const std::string what = keepHolding ? "(나) 누르고 있다 뗌" : "(가) 바로 뗌";
        ShooterOrder order;
        loomzero::World world;
        if (!SetUpJustDash(world, order, 0, reason)) {
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        DodgeCharge dc;
        if (!DodgeForCharge(world, order, true, dc, reason)) {
            return false;
        }
        if (dc.chargeBefore >= 2) {
            reason = what + ": 검사 배치가 틀렸다: 저스트 대시 성공 직전에 충전이 이미 다 모였다";
            return false;
        }
        if (player.charge != 2 || CountSfx(dc.eventSfx, loomzero::Sfx::ChargeReady) != 1) {
            reason = what + ": 샷 키를 누른 채 저스트 대시에 성공했는데 히트스톱이 끝난 첫 틱에 충전이 ChargeReady 소리와 함께 2 가 되지 않았다 (" +
                     std::to_string(player.charge) + "): " + SfxList(dc.eventSfx);
            return false;
        }
        for (int t = 0; keepHolding && t < kStayTicks; ++t) {
            const ShotSfxCount held = StepShotSfx(world, HoldShot());
            if (player.charge != 2 || held.charged != 0 || held.normal != 0) {
                reason = what + ": 쥔 충전을 누르고 있는 동안 충전이 2 에서 내려갔거나 샷이 나갔다 (" + std::to_string(t + 1) + " 틱째 " +
                         std::to_string(player.charge) + ")";
                return false;
            }
        }
        const ShotSfxCount release = StepShotSfx(world, Hold(0));
        if (release.charged != 1 || release.normal != 0 || !player.muzzleCharged || player.muzzleTick != world.TickCount() || player.charge != 0) {
            reason = what + ": 쥔 충전을 뗀 틱에 차지샷 한 발만 나가고 충전이 풀리지 않았다 (차지샷 " + std::to_string(release.charged) + ")";
            return false;
        }
        world.Step(Hold(0));
        const ShotSfxCount again = StepShotSfx(world, PressShot());
        if (again.normal != 1 || again.charged != 0) {
            reason = what + ": 쥔 충전으로 차지샷을 낸 뒤 다시 누른 샷 키가 일반 샷이 아니다 (차지샷 " + std::to_string(again.charged) + ")";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    return true;
}

// 샷 키를 누르지 않은 채 저스트 대시에 성공하고 성공 히트스톱 동안 샷 키를 누르면(히트스톱 동안의 누름은 미뤄진다) 히트스톱이 끝난
// 첫 틱에 차지샷 한 발만 나가고(일반 샷 없음) 충전이 0 이 된다. 같은 누름을 다 모이기 전까지 누르고 있다 떼도 샷이 더 나가지 않는다
bool RunInstantChargePressInHitstopTest(std::string& reason) {
    ShooterOrder order;
    loomzero::World world;
    if (!SetUpJustDash(world, order, 0, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    DodgeCharge dc;
    if (!DodgeForCharge(world, order, false, dc, reason, true)) {
        return false;
    }
    if (dc.chargeBefore != 0) {
        reason = "검사 배치가 틀렸다: 샷 키를 누르지 않았는데 성공 직전 충전이 있다";
        return false;
    }
    const int charged = CountSfx(dc.eventSfx, loomzero::Sfx::ChargedShot);
    const int normal = CountSfx(dc.eventSfx, loomzero::Sfx::Shot);
    if (charged != 1 || normal != 0 || !player.muzzleCharged || player.muzzleTick != world.TickCount() || player.charge != 0) {
        reason = "성공 히트스톱 동안 누른 샷 키가 히트스톱이 끝난 첫 틱에 차지샷 한 발만 내고 충전을 풀지 않았다 (차지샷 " + std::to_string(charged) +
                 ", 일반 샷 " + std::to_string(normal) + ", 충전 " + std::to_string(player.charge) + "): " + SfxList(dc.eventSfx);
        return false;
    }
    // 같은 누름을 모으는 중(1)이 될 때까지 누르고 있다가 다 모이기 전에 뗀다
    for (int t = 0; t < kTickLimit && player.charge == 0; ++t) {
        const ShotSfxCount held = StepShotSfx(world, HoldShot());
        if (held.charged != 0 || held.normal != 0) {
            reason = "히트스톱 동안 누른 샷 키를 누르고 있는데 샷이 또 나갔다";
            return false;
        }
    }
    if (player.charge != 1) {
        reason = "차지샷을 낸 누름을 누르고 있는데 충전이 처음부터 모으는 중(1)으로 다시 쌓이지 않았다 (" + std::to_string(player.charge) + ")";
        return false;
    }
    const ShotSfxCount release = StepShotSfx(world, Hold(0));
    if (release.charged != 0 || release.normal != 0 || player.charge != 0) {
        reason = "히트스톱 동안 누른 샷 키를 다 모이기 전에 뗐는데 샷이 또 나갔거나 충전이 남았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 쥔 충전이 없을 때의 모습: 이벤트 틱에 충전 완료 소리가 없고(한 틱 안에 쥐었다 버리지도 않았다), 기다려도 충전이 0 이며, 누른 샷 키는
// 일반 샷 한 발이다
bool NoBankedCharge(loomzero::World& world, const DodgeCharge& dc, const std::string& what, std::string& reason) {
    const loomzero::Player& player = world.PlayerState();
    if (CountSfx(dc.eventSfx, loomzero::Sfx::ChargeReady) != 0) {
        reason = what + ": 저스트 대시에 성공한 뒤 히트스톱이 끝난 첫 틱에 충전 완료 소리가 났다: " + SfxList(dc.eventSfx);
        return false;
    }
    for (int t = 0; t <= kStayTicks; ++t) {
        if (player.charge != 0 || !world.Shots().empty()) {
            reason = what + ": 저스트 대시에 성공한 뒤 충전을 쥐었거나 샷이 나갔다 (충전 " + std::to_string(player.charge) + ")";
            return false;
        }
        world.Step(Hold(0));
    }
    const ShotSfxCount press = StepShotSfx(world, PressShot());
    if (press.normal != 1 || press.charged != 0 || player.muzzleCharged) {
        reason = what + ": 누른 샷 키가 일반 샷 한 발이 아니다 (차지샷 " + std::to_string(press.charged) + ")";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 연습 설정 instantCharge 를 끄면 저스트 대시에 성공해도 충전을 쥐지 않고, 누른 샷 키는 일반 샷이다
bool RunInstantChargeToggleOffTest(std::string& reason) {
    ShooterOrder order;
    loomzero::World world;
    if (!SetUpJustDash(world, order, 0, reason)) {
        return false;
    }
    world.MutablePractice().instantCharge = false;
    DodgeCharge dc;
    return DodgeForCharge(world, order, false, dc, reason) && NoBankedCharge(world, dc, "instantCharge 를 끔", reason);
}

// ChargeShot 어빌리티를 끈 채 저스트 대시에 성공하면 충전을 쥐지 않고, 누른 샷 키는 일반 샷이다
bool RunInstantChargeAbilityOffTest(std::string& reason) {
    ShooterOrder order;
    loomzero::World world;
    if (!SetUpJustDash(world, order, 0, reason)) {
        return false;
    }
    world.SetAbility(Ability::ChargeShot, false);
    DodgeCharge dc;
    return DodgeForCharge(world, order, false, dc, reason) && NoBankedCharge(world, dc, "ChargeShot 어빌리티를 끔", reason);
}

// 충전을 쥔 뒤 ChargeShot 어빌리티를 끄면 다음 틱에 충전이 0 이 되고 누른 샷 키는 일반 샷이다. 쥔 충전은 버린 것이라 어빌리티를 다시 켜도
// 돌아오지 않는다
bool RunInstantChargeAbilityLostTest(std::string& reason) {
    ShooterOrder order;
    loomzero::World world;
    if (!SetUpInstantCharge(world, order, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    if (player.charge != 2) {
        reason = "검사 배치가 틀렸다: 저스트 대시에 성공했는데 충전을 쥐지 않았다";
        return false;
    }
    world.SetAbility(Ability::ChargeShot, false);
    world.Step(Hold(0));
    if (player.charge != 0) {
        reason = "충전을 쥔 뒤 ChargeShot 어빌리티를 껐는데 다음 틱에 충전이 0 이 되지 않았다 (" + std::to_string(player.charge) + ")";
        return false;
    }
    const ShotSfxCount press = StepShotSfx(world, PressShot());
    if (press.normal != 1 || press.charged != 0) {
        reason = "충전 어빌리티를 끈 뒤 누른 샷 키가 일반 샷 한 발이 아니다 (차지샷 " + std::to_string(press.charged) + ")";
        return false;
    }
    world.Step(Hold(0));
    world.SetAbility(Ability::ChargeShot, true);
    world.Step(Hold(0));
    if (player.charge != 0) {
        reason = "버린 충전이 ChargeShot 어빌리티를 다시 켜자 돌아왔다";
        return false;
    }
    const ShotSfxCount again = StepShotSfx(world, PressShot());
    if (again.normal != 1 || again.charged != 0) {
        reason = "버린 충전이 ChargeShot 어빌리티를 다시 켠 뒤 누른 샷 키에 차지샷으로 나갔다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

}  // namespace

void RunLoomZeroTests(int& passed, int& failed) {
    RunTest("LoomZero/player_lands", RunPlayerLandsTest, passed, failed);
    RunTest("LoomZero/jump_height", RunJumpHeightTest, passed, failed);
    RunTest("LoomZero/jump_buffer", RunJumpBufferTest, passed, failed);
    RunTest("LoomZero/coyote_jump", RunCoyoteJumpTest, passed, failed);
    RunTest("LoomZero/wall_stops_run", RunWallStopsRunTest, passed, failed);
    RunTest("LoomZero/walker_patrol", RunWalkerPatrolTest, passed, failed);
    RunTest("LoomZero/offscreen_cull", RunOffscreenCullTest, passed, failed);
    RunTest("LoomZero/stress_spawn", RunStressSpawnTest, passed, failed);
    RunTest("LoomZero/reload_keeps_player", RunReloadKeepsPlayerTest, passed, failed);
    RunTest("LoomZero/one_way_platform", RunOneWayPlatformTest, passed, failed);
    RunTest("LoomZero/slope_run", RunSlopeRunTest, passed, failed);
    RunTest("LoomZero/gentle_slope_run", RunGentleSlopeRunTest, passed, failed);
    RunTest("LoomZero/walker_slope", RunWalkerSlopeTest, passed, failed);
    RunTest("LoomZero/slope_drawn_feet", RunSlopeDrawnFeetTest, passed, failed);
    RunTest("LoomZero/wall_slide_jump", RunWallSlideJumpTest, passed, failed);
    RunTest("LoomZero/wall_climb", RunWallClimbTest, passed, failed);
    RunTest("LoomZero/dash", RunDashTest, passed, failed);
    RunTest("LoomZero/door_transition", RunDoorTransitionTest, passed, failed);
    RunTest("LoomZero/shot_fire", RunShotFireTest, passed, failed);
    RunTest("LoomZero/charge_shot", RunChargeShotTest, passed, failed);
    RunTest("LoomZero/shot_muzzle", RunShotMuzzleTest, passed, failed);
    RunTest("LoomZero/shot_through_wall", RunShotThroughWallTest, passed, failed);
    RunTest("LoomZero/shot_kills_mob", RunShotKillsMobTest, passed, failed);
    RunTest("LoomZero/killed_spawn_respawn", RunKilledSpawnRespawnTest, passed, failed);
    RunTest("LoomZero/wall_slide_shot", RunWallSlideShotTest, passed, failed);
    RunTest("LoomZero/shot_across_door", RunShotAcrossDoorTest, passed, failed);
    RunTest("LoomZero/player_hurt", RunPlayerHurtTest, passed, failed);
    RunTest("LoomZero/player_death_respawn", RunPlayerDeathRespawnTest, passed, failed);
    RunTest("LoomZero/respawn_at_room_entry", RunRespawnAtRoomEntryTest, passed, failed);
    RunTest("LoomZero/pit_fall", RunPitFallTest, passed, failed);
    RunTest("LoomZero/pit_while_invulnerable", RunPitWhileInvulnerableTest, passed, failed);
    RunTest("LoomZero/walker_pit_edge", RunWalkerPitEdgeTest, passed, failed);
    RunTest("LoomZero/tall_room_camera", RunTallRoomCameraTest, passed, failed);
    RunTest("LoomZero/tall_door_transition", RunTallDoorTransitionTest, passed, failed);
    RunTest("LoomZero/vertical_cull", RunVerticalCullTest, passed, failed);
    RunTest("LoomZero/shot_vertical_cull", RunShotVerticalCullTest, passed, failed);
    RunTest("LoomZero/room_link_errors", RunRoomLinkErrorsTest, passed, failed);
    RunTest("LoomZero/room_parse_errors", RunRoomParseErrorsTest, passed, failed);
    RunTest("LoomZero/room_torches", RunRoomTorchTest, passed, failed);
    RunTest("LoomZero/ldtk_matches_text", RunLdtkMatchesTextTest, passed, failed);
    RunTest("LoomZero/ldtk_room_errors", RunLdtkRoomErrorsTest, passed, failed);
    RunTest("LoomZero/auto_tiles", RunAutoTilesTest, passed, failed);
    RunTest("LoomZero/ldtk_tile_layers", RunLdtkTileLayersTest, passed, failed);
    RunTest("LoomZero/ldtk_tile_errors", RunLdtkTileErrorsTest, passed, failed);
    RunTest("LoomZero/ldtk_sample_project", RunLdtkSampleProjectTest, passed, failed);
    RunTest("LoomZero/sprites_load", RunSpritesLoadTest, passed, failed);
    RunTest("LoomZero/sprite_sheet_errors", RunSpriteSheetErrorsTest, passed, failed);
    RunTest("LoomZero/player_anim_tags", RunPlayerAnimTagsTest, passed, failed);
    RunTest("LoomZero/mob_anim_tags", RunMobAnimTagsTest, passed, failed);
    RunTest("LoomZero/sprites_reload", RunSpritesReloadTest, passed, failed);
    RunTest("LoomZero/scripted_anim", RunScriptedAnimTest, passed, failed);
    RunTest("LoomZero/anim_verb_errors", RunAnimVerbErrorsTest, passed, failed);
    RunTest("LoomZero/script_seed", RunScriptSeedTest, passed, failed);
    RunTest("LoomZero/slash_combo", RunSlashComboTest, passed, failed);
    RunTest("LoomZero/slash_locks_movement", RunSlashLocksMovementTest, passed, failed);
    RunTest("LoomZero/air_slash", RunAirSlashTest, passed, failed);
    RunTest("LoomZero/hurt_cancels_slash", RunHurtCancelsSlashTest, passed, failed);
    RunTest("LoomZero/attack_box_events", RunAttackBoxEventsTest, passed, failed);
    RunTest("LoomZero/slash_interactions", RunSlashInteractionsTest, passed, failed);
    RunTest("LoomZero/slash_third_hit", RunSlashThirdHitTest, passed, failed);
    RunTest("LoomZero/dash_slash", RunDashSlashTest, passed, failed);
    RunTest("LoomZero/wall_slash", RunWallSlashTest, passed, failed);
    RunTest("LoomZero/charge_saber", RunChargeSaberTest, passed, failed);
    RunTest("LoomZero/enemy_shot_hits_player", RunEnemyShotHitsPlayerTest, passed, failed);
    RunTest("LoomZero/enemy_shot_blocked_by_solid", RunEnemyShotBlockedBySolidTest, passed, failed);
    RunTest("LoomZero/enemy_shot_blocked_by_slope", RunEnemyShotBlockedBySlopeTest, passed, failed);
    RunTest("LoomZero/enemy_shot_passes_one_way", RunEnemyShotPassesOneWayTest, passed, failed);
    RunTest("LoomZero/enemy_shot_invulnerable", RunEnemyShotInvulnerableTest, passed, failed);
    RunTest("LoomZero/enemy_shot_priority", RunEnemyShotPriorityTest, passed, failed);
    RunTest("LoomZero/enemy_shot_view_cull", RunEnemyShotViewCullTest, passed, failed);
    RunTest("LoomZero/enemy_shot_cleared", RunEnemyShotClearedTest, passed, failed);
    RunTest("LoomZero/player_hurt_box", RunPlayerHurtBoxTest, passed, failed);
    RunTest("LoomZero/player_hurt_slice", RunPlayerHurtSliceTest, passed, failed);
    RunTest("LoomZero/mob_hurt_slice", RunMobHurtSliceTest, passed, failed);
    RunTest("LoomZero/guard_deflects_shot", RunGuardDeflectsShotTest, passed, failed);
    RunTest("LoomZero/saber_ignores_guard", RunSaberIgnoresGuardTest, passed, failed);
    RunTest("LoomZero/turret_fires_at_player", RunTurretFiresAtPlayerTest, passed, failed);
    RunTest("LoomZero/turret_needs_sight", RunTurretNeedsSightTest, passed, failed);
    RunTest("LoomZero/turret_open_anim", RunTurretOpenAnimTest, passed, failed);
    RunTest("LoomZero/boss_room_lock", RunBossRoomLockTest, passed, failed);
    RunTest("LoomZero/boss_respawn", RunBossRespawnTest, passed, failed);
    RunTest("LoomZero/boss_not_culled", RunBossNotCulledTest, passed, failed);
    RunTest("LoomZero/boss_room_rules", RunBossRoomRulesTest, passed, failed);
    RunTest("LoomZero/boss_room_project", RunBossRoomProjectTest, passed, failed);
    RunTest("LoomZero/boss_host_functions", RunBossHostFunctionsTest, passed, failed);
    RunTest("LoomZero/boss_phase_watch", RunBossPhaseWatchTest, passed, failed);
    RunTest("LoomZero/hurt_hitstop", RunHurtHitstopTest, passed, failed);
    RunTest("LoomZero/saber_hitstop", RunSaberHitstopTest, passed, failed);
    RunTest("LoomZero/shot_hitstop", RunShotHitstopTest, passed, failed);
    RunTest("LoomZero/boss_defeat_hitstop", RunBossDefeatHitstopTest, passed, failed);
    RunTest("LoomZero/hit_spark", RunHitSparkTest, passed, failed);
    RunTest("LoomZero/move_dust", RunMoveDustTest, passed, failed);
    RunTest("LoomZero/mob_attack_box", RunMobAttackBoxTest, passed, failed);
    RunTest("LoomZero/spike_room", RunSpikeRoomTest, passed, failed);
    RunTest("LoomZero/spike_stand_kills", RunSpikeStandKillsTest, passed, failed);
    RunTest("LoomZero/spike_wall_kills", RunSpikeWallKillsTest, passed, failed);
    RunTest("LoomZero/spike_ceiling_kills", RunSpikeCeilingKillsTest, passed, failed);
    RunTest("LoomZero/spike_corner_touch", RunSpikeCornerTouchTest, passed, failed);
    RunTest("LoomZero/spike_invulnerable", RunSpikeInvulnerableTest, passed, failed);
    RunTest("LoomZero/spike_walker", RunSpikeWalkerTest, passed, failed);
    RunTest("LoomZero/spike_shots", RunSpikeShotsTest, passed, failed);
    RunTest("LoomZero/tuning_storage", RunTuningStorageTest, passed, failed);
    RunTest("LoomZero/ability_defaults", RunAbilityDefaultsTest, passed, failed);
    RunTest("LoomZero/ability_dash", RunAbilityDashTest, passed, failed);
    RunTest("LoomZero/ability_wall_jump", RunAbilityWallJumpTest, passed, failed);
    RunTest("LoomZero/ability_shot", RunAbilityShotTest, passed, failed);
    RunTest("LoomZero/ability_saber", RunAbilitySaberTest, passed, failed);
    RunTest("LoomZero/god_mode", RunGodModeTest, passed, failed);
    RunTest("LoomZero/mobs_invincible", RunMobsInvincibleTest, passed, failed);
    RunTest("LoomZero/kill_mob_at", RunKillMobAtTest, passed, failed);
    RunTest("LoomZero/damage_log", RunDamageLogTest, passed, failed);
    RunTest("LoomZero/spawn_debug_mob", RunSpawnDebugMobTest, passed, failed);
    RunTest("LoomZero/mob_control", RunMobControlTest, passed, failed);
    RunTest("LoomZero/player_hp_respawn_here", RunPlayerHpAndRespawnHereTest, passed, failed);
    RunTest("LoomZero/warp_to_room", RunWarpToRoomTest, passed, failed);
    RunTest("LoomZero/entry_parse", RunEntryParseTest, passed, failed);
    RunTest("LoomZero/practice_room_project", RunPracticeRoomProjectTest, passed, failed);
    RunTest("LoomZero/dummy_fire_modes", RunDummyFireModesTest, passed, failed);
    RunTest("LoomZero/dummy_settings_live", RunDummySettingsLiveTest, passed, failed);
    RunTest("LoomZero/camera_zoom_script", RunCameraZoomScriptTest, passed, failed);
    RunTest("LoomZero/camera_view_fit", RunCameraViewFitTest, passed, failed);
    RunTest("LoomZero/camera_tween", RunCameraTweenTest, passed, failed);
    RunTest("LoomZero/backdrop_room", RunBackdropRoomTest, passed, failed);
    RunTest("LoomZero/backdrop_placement", RunBackdropPlacementTest, passed, failed);
    RunTest("LoomZero/sfx_recipes", RunSfxRecipesTest, passed, failed);
    RunTest("LoomZero/move_sfx", RunMoveSfxTest, passed, failed);
    RunTest("LoomZero/charge_sfx", RunChargeSfxTest, passed, failed);
    RunTest("LoomZero/combat_sfx", RunCombatSfxTest, passed, failed);
    RunTest("LoomZero/hurt_sfx", RunHurtSfxTest, passed, failed);
    RunTest("LoomZero/play_sfx_verb", RunPlaySfxVerbTest, passed, failed);
    RunTest("LoomZero/saber_cut", RunSaberCutTest, passed, failed);
    RunTest("LoomZero/saber_cut_box_off", RunSaberCutBoxOffTest, passed, failed);
    RunTest("LoomZero/saber_cut_hard", RunSaberCutHardTest, passed, failed);
    RunTest("LoomZero/saber_cut_mixed", RunSaberCutMixedTest, passed, failed);
    RunTest("LoomZero/shot_kind", RunShotKindTest, passed, failed);
    RunTest("LoomZero/just_dash_shot", RunJustDashShotTest, passed, failed);
    RunTest("LoomZero/just_dash_window", RunJustDashWindowTest, passed, failed);
    RunTest("LoomZero/just_dash_mob", RunJustDashMobTest, passed, failed);
    RunTest("LoomZero/just_dash_cooldown", RunJustDashCooldownTest, passed, failed);
    RunTest("LoomZero/just_dash_chain", RunJustDashChainTest, passed, failed);
    RunTest("LoomZero/just_dash_close", RunJustDashCloseTest, passed, failed);
    RunTest("LoomZero/just_dash_toggle", RunJustDashToggleTest, passed, failed);
    RunTest("LoomZero/just_dash_spike", RunJustDashSpikeTest, passed, failed);
    RunTest("LoomZero/mark_apply", RunMarkApplyTest, passed, failed);
    RunTest("LoomZero/mark_burst", RunMarkBurstTest, passed, failed);
    RunTest("LoomZero/mark_burst_kill", RunMarkBurstKillTest, passed, failed);
    RunTest("LoomZero/mark_burst_finish", RunMarkBurstFinishTest, passed, failed);
    RunTest("LoomZero/mark_expired", RunMarkExpiredTest, passed, failed);
    RunTest("LoomZero/mark_toggle", RunMarkToggleTest, passed, failed);
    RunTest("LoomZero/shot_charge_slash", RunShotChargeSlashTest, passed, failed);
    RunTest("LoomZero/shot_charge_hurt", RunShotChargeHurtTest, passed, failed);
    RunTest("LoomZero/shot_press_without_hold", RunShotPressWithoutHoldTest, passed, failed);
    RunTest("LoomZero/instant_charge_banked", RunInstantChargeBankedTest, passed, failed);
    RunTest("LoomZero/instant_charge_held", RunInstantChargeHeldTest, passed, failed);
    RunTest("LoomZero/instant_charge_press_in_hitstop", RunInstantChargePressInHitstopTest, passed, failed);
    RunTest("LoomZero/instant_charge_toggle_off", RunInstantChargeToggleOffTest, passed, failed);
    RunTest("LoomZero/instant_charge_ability_off", RunInstantChargeAbilityOffTest, passed, failed);
    RunTest("LoomZero/instant_charge_ability_lost", RunInstantChargeAbilityLostTest, passed, failed);
}
