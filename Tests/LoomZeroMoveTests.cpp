// LoomZero 이동·물리 테스트: 착지·점프(높이·버퍼·코요테 시간)·벽·원웨이·경사·잡몹 순찰·화면 밖 정리와 스폰·핫 리로드·벽 미끄럼·대시

#include "LoomZeroTestSupport.h"

using namespace loomzero_test;

namespace {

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
loomzero::Input PressDownJump() { return {0, true, true, true}; }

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

// 공중에서 떨어져 착지하는 같은 배치에서 press 번째 Step 에 점프를 눌러 끝까지 누르고 있을 때 뛰어오른(위로 움직이기 시작한) Step 번호.
// 뛰지 않고 착지 뒤 kStayTicks 가 지나면 -1, 배치에 실패하면 -2 다
int JumpStepAfterPress(int press, std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return -2;
    }
    PlacePlayer(world, 5.0f * kTileSize, 3.0f * kTileSize);
    int landed = -1;
    for (int t = 0; t < kTickLimit; ++t) {
        world.Step(t < press ? Hold(0) : (t == press ? PressJump() : Hold(0, true)));
        const loomzero::Body& b = world.PlayerState().body;
        if (b.vy < 0.0f) {
            return t;
        }
        if (b.grounded && landed < 0) {
            landed = t;
        }
        if (landed >= 0 && t >= press && t - landed > kStayTicks) {
            return -1;
        }
    }
    return -2;
}

// 점프 버퍼: 착지 직전에 누른 점프는 땅 상태가 처음 점프를 받는 틱(땅에서 누르면 그 틱에 바로 뛰는 첫 틱)에 뛴다. 누른 점프는 누른 틱부터
// JUMP_BUFFER 틱 동안 기억하므로, 그 틱보다 JUMP_BUFFER - 1 틱 앞까지 누른 점프가 거기서 뛰고 더 일찍 누른 점프는 사라진다
bool RunJumpBufferTest(std::string& reason) {
    const int buffer = ScriptInt("Player", "JUMP_BUFFER");
    if (buffer < 1) {
        reason = "검사 배치가 틀렸다: Player 의 JUMP_BUFFER 를 읽지 못했거나 1 틱보다 짧다";
        return false;
    }
    // 착지한 Step 을 기준 삼아 그 앞뒤로 누르는 틱을 옮겨 본다
    int landed = -1;
    {
        loomzero::World world;
        if (!MakeWorld(world, kFlatRoom, reason)) {
            return false;
        }
        PlacePlayer(world, 5.0f * kTileSize, 3.0f * kTileSize);
        for (int t = 0; t < kTickLimit && landed < 0; ++t) {
            world.Step(Hold(0));
            if (world.PlayerState().body.grounded) {
                landed = t;
            }
        }
    }
    if (landed < buffer + 1) {
        reason = "검사 배치가 틀렸다: 착지하지 않았거나 버퍼를 재기에 너무 빨리 착지했다";
        return false;
    }
    // ground: 누른 그 Step 에 바로 뛰는 첫 Step(땅 상태가 점프를 받기 시작한 틱)
    int ground = -1;
    for (int press = landed; press <= landed + 4 && ground < 0; ++press) {
        const int jumped = JumpStepAfterPress(press, reason);
        if (jumped == -2) {
            return false;
        }
        if (jumped == press) {
            ground = press;
        }
    }
    if (ground < 0) {
        reason = "착지한 뒤 누른 점프가 그 틱에 나가지 않았다";
        return false;
    }
    for (int press = ground - buffer; press < ground; ++press) {
        const int jumped = JumpStepAfterPress(press, reason);
        if (jumped == -2) {
            return false;
        }
        const int expected = press >= ground - (buffer - 1) ? ground : -1;
        if (jumped != expected) {
            reason = "땅에서 점프를 받는 틱보다 " + std::to_string(ground - press) + " 틱 앞에 누른 점프가 " +
                     (expected < 0 ? "사라지지 않았다" : "그 틱에 나가지 않았다") + " (뛴 틱 " + std::to_string(jumped) + ", 받는 틱 " +
                     std::to_string(ground) + ", JUMP_BUFFER " + std::to_string(buffer) + ")";
            return false;
        }
    }
    return true;
}

// 코요테 시간: 걸어서 선반을 나간 뒤 잠깐은 공중에서도 뛰고, 그 시간이 지나면 못 뛴다. 나간 뒤 기다린 틱을 늘려 가며 뛸 수 있는 구간이
// 앞쪽에 한 덩어리로 끝나고 그 길이가 Player 의 COYOTE 인지 본다. 코요테 점프 뒤나 땅에서 뛴 뒤에는 다시 못 뛴다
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
    // 나간 틱(땅 상태가 공중으로 보낸 틱) 뒤 COYOTE - 1 틱까지 누른 점프가 뛴다
    if (expired != ScriptInt("Player", "COYOTE")) {
        reason = "코요테 시간이 Player 의 COYOTE 틱이 아니다 (나간 뒤 " + std::to_string(expired) + " 틱째부터 못 뛴다, COYOTE " +
                 std::to_string(ScriptInt("Player", "COYOTE")) + ")";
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
constexpr float kHillLeft = 8.0f * kTileSize;
constexpr float kHillTop = 7.0f * kTileSize;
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

    // 뛰면 벽 반대쪽으로 차고 오르고, wallKickTicks 틱 동안은 벽 쪽 입력을 무시하고 wallKickSpeed 로 밀려난다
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
    const float kickDistance = kTuning.wallKickTicks * PerTick(kTuning.wallKickSpeed);
    if (std::fabs(body.x - (x0 - kickDistance)) > kEps) {
        reason = "벽점프 밀림 거리가 wallKickTicks 틱 동안 wallKickSpeed 로 간 거리와 다르다";
        return false;
    }
    world.Step(Hold(1, true));
    if (std::fabs(body.x - (x0 - kickDistance + PerTick(kTuning.runSpeed))) > kEps) {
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

// 공중에서 오른쪽 벽에 붙어 벽 미끄럼이 켜진 월드
bool MakeWallSlideWorld(loomzero::World& world, std::string& reason) {
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return false;
    }
    PlacePlayer(world, kRightWallLeft - kTuning.playerWidth, 2.0f * kTileSize);
    for (int t = 0; t < 4; ++t) {
        world.Step(Hold(1));
    }
    if (!world.PlayerState().wallSliding || world.PlayerState().body.grounded) {
        reason = "검사 배치가 틀렸다: 공중에서 벽 미끄럼이 켜지지 않았다";
        return false;
    }
    return true;
}

// 벽 미끄럼 중에 벽 쪽 입력을 놓으면(반대쪽·중립) Player 의 WALL_STICK 동안 벽에 붙어 미끄러지다 떨어지고, 반대쪽을 누르고 있었으면
// 떨어진 뒤 그쪽으로 달린다. 붙어 있는 동안 누른 점프는 벽 반대쪽으로 차는 벽점프이고, 밀림이 끝나도 누른 반대쪽으로 이어 간다
bool RunWallStickTest(std::string& reason) {
    const int stick = ScriptInt("Player", "WALL_STICK");
    if (stick < 2) {
        reason = "검사 배치가 틀렸다: Player 의 WALL_STICK 이 없거나 2 틱보다 짧다";
        return false;
    }
    for (const int away : {-1, 0}) {
        loomzero::World world;
        if (!MakeWallSlideWorld(world, reason)) {
            return false;
        }
        const loomzero::Body& body = world.PlayerState().body;
        for (int t = 0; t < stick; ++t) {
            world.Step(Hold(away));
            if (!world.PlayerState().wallSliding || std::fabs(Right(body) - kRightWallLeft) > kEps ||
                body.vy > kTuning.wallSlideSpeed + kEps) {
                reason = "벽 쪽 입력을 놓은 지 WALL_STICK 이 지나기 전에 벽 미끄럼이 풀렸다(입력 " + std::to_string(away) + ", 틱 " +
                         std::to_string(t) + ")";
                return false;
            }
        }
        world.Step(Hold(away));
        if (world.PlayerState().wallSliding) {
            reason = "벽 쪽 입력을 놓고 WALL_STICK 이 지났는데 벽 미끄럼이 꺼지지 않았다(입력 " + std::to_string(away) + ")";
            return false;
        }
        if (away != 0 && std::fabs(Right(body) - (kRightWallLeft - PerTick(kTuning.runSpeed))) > kEps) {
            reason = "벽에서 떨어진 틱에 누른 반대쪽으로 달리지 않았다";
            return false;
        }
    }

    loomzero::World world;
    if (!MakeWallSlideWorld(world, reason)) {
        return false;
    }
    const loomzero::Body& body = world.PlayerState().body;
    world.Step(Hold(-1));
    const float x0 = body.x;
    world.Step(PressJump(-1));
    if (std::fabs(body.vy - (PerTick(kTuning.gravity) - kTuning.wallJumpSpeed)) > kEps || body.facing != -1 ||
        world.PlayerState().wallSliding) {
        reason = "벽 반대쪽을 누르고 붙어 있는 동안 누른 점프가 벽점프가 되지 않았다";
        return false;
    }
    for (int t = 1; t < kTuning.wallKickTicks; ++t) {
        world.Step(Hold(-1, true));
    }
    world.Step(Hold(-1, true));
    if (std::fabs(body.x - (x0 - kTuning.wallKickTicks * PerTick(kTuning.wallKickSpeed) - PerTick(kTuning.runSpeed))) > kEps) {
        reason = "벽점프 밀림이 끝난 뒤 누른 반대쪽으로 이어 달리지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 공중에서 대시를 누르면 airDashTicks 틱 동안 반대 입력을 무시하고 높이를 지킨 채 dashSpeed 로 날고, 끝나면 떨어지며 착지할 때까지 공중 좌우
// 속도가 dashSpeed 다. 공중 대시는 땅에 닿을 때까지 한 번이고 착지하면 다시 쓴다. 어빌리티 AirDash 가 꺼져 있으면 나가지 않는다
bool RunAirDashTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return false;
    }
    const loomzero::Body& body = world.PlayerState().body;
    const loomzero::Player& player = world.PlayerState();
    const float airDistance = PerTick(kTuning.dashSpeed) * static_cast<float>(kTuning.airDashTicks);
    // 공중에 띄워 떨어지기 시작한 자리
    auto lift = [&]() {
        PlacePlayer(world, 2.0f * kTileSize, 2.0f * kTileSize);
        world.Step(Hold(0));
        world.Step(Hold(0));
    };
    lift();
    if (body.grounded || kTuning.airDashTicks < 2 || Right(body) + airDistance + PerTick(kTuning.dashSpeed) * 4.0f >= kRightWallLeft) {
        reason = "검사 배치가 틀렸다: 공중이 아니거나 공중 대시가 벽에 닿는다";
        return false;
    }
    const float x0 = body.x;
    const float y0 = body.y;
    // 누른 틱이 대시 첫 틱이다. 마지막 틱을 뺀 동안은 공중 대시가 이어지고, 마지막 틱이 지나면 끝난다
    world.Step(PressDash(1));
    for (int t = 1; t < kTuning.airDashTicks - 1; ++t) {
        world.Step(Hold(-1));
        if (std::fabs(body.y - y0) > kEps || !player.airDash) {
            reason = "공중 대시 중에 높이가 바뀌었거나 공중 대시가 끝났다(틱 " + std::to_string(t) + ")";
            return false;
        }
    }
    world.Step(Hold(-1));
    if (std::fabs(body.x - (x0 + airDistance)) > kEps || std::fabs(body.y - y0) > kEps || player.dashTicks != 0 || player.airDash) {
        reason = "공중 대시가 airDashTicks 틱 동안 높이를 지키며 dashSpeed 로 간 거리를 날지 않았다";
        return false;
    }
    float lastX = body.x;
    float lastY = body.y;
    world.Step(Hold(1));
    if (std::fabs(body.x - lastX - PerTick(kTuning.dashSpeed)) > kEps || body.y <= lastY) {
        reason = "공중 대시가 끝난 뒤 떨어지지 않았거나 공중 좌우 속도가 dashSpeed 가 아니다";
        return false;
    }
    lastY = body.y;
    world.Step(PressDash(1));
    if (player.dashTicks != 0 || body.y <= lastY) {
        reason = "땅에 닿기 전에 공중 대시가 두 번 나갔다";
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0))) {
        reason = "공중 대시 뒤 착지하지 않았다";
        return false;
    }
    lift();
    world.Step(PressDash(1));
    if (player.dashTicks != kTuning.airDashTicks - 1 || !player.airDash) {
        reason = "착지한 뒤 다시 공중 대시가 나가지 않았다";
        return false;
    }
    StepUntilGrounded(world, Hold(0));
    world.SetAbility(loomzero::Ability::AirDash, false);
    lift();
    world.Step(PressDash(1));
    if (player.dashTicks != 0 || player.airDash) {
        reason = "어빌리티 AirDash 가 꺼졌는데 공중 대시가 나갔다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

}  // namespace

void RunLoomZeroMoveTests(int& passed, int& failed) {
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
    RunTest("LoomZero/wall_stick", RunWallStickTest, passed, failed);
    RunTest("LoomZero/air_dash", RunAirDashTest, passed, failed);
    RunTest("LoomZero/dash", RunDashTest, passed, failed);
}
