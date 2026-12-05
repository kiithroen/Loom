// 횡스크롤 샘플 헤드리스 테스트. 기대값은 Game/SideView/Tuning.h 의 튜닝 값으로 계산하고, 시간은 틱 수로 잰다

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>
#include <string_view>

#include "Game/SideView/Tuning.h"
#include "Game/SideView/World.h"
#include "TestSupport.h"

namespace {

using sideview::kTileSize;
using sideview::kTuning;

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

constexpr float kFloorTop = 9.0f * kTileSize;
constexpr float kEps = 0.001f;
// 한계 틱. 기대 동작이 이 안에 끝나지 않으면 실패로 본다(자리 잡기 값)
constexpr int kTickLimit = 2000;

bool MakeWorld(sideview::World& world, std::string_view room, std::string& reason) {
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_SIDEVIEW_DIR) / "Scripts", err) || !world.LoadRoomText("test", room, err)) {
        reason = err;
        return false;
    }
    return true;
}

bool NoRuntimeErrors(const sideview::World& world, std::string& reason) {
    if (!world.RuntimeErrors().empty()) {
        reason = "런타임 오류: " + world.RuntimeErrors().front().message;
        return false;
    }
    return true;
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
    world.TeleportPlayer(5.0f * kTileSize, 2.0f * kTileSize);
    if (!StepUntilGrounded(world, Hold(0))) {
        reason = "바닥에 닿지 않았다";
        return false;
    }
    const sideview::Body& body = world.PlayerState().body;
    if (std::fabs(body.y + body.h - kFloorTop) > kEps || body.vy != 0.0f) {
        reason = "발이 바닥 윗면에 붙지 않았다";
        return false;
    }
    // 서 있는 동안에도 계속 바닥에 붙어 있다
    for (int t = 0; t < 30; ++t) {
        world.Step(Hold(0));
        if (!world.PlayerState().body.grounded || std::fabs(body.y + body.h - kFloorTop) > kEps) {
            reason = "서 있는 동안 바닥에서 떨어졌다";
            return false;
        }
    }
    return NoRuntimeErrors(world, reason);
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
    // 끝까지 누르면 v^2/(2g) 만큼 오른다. 틱 단위 적분 오차는 한 틱 이동(jumpSpeed) 안이다
    const float full = JumpHeight(world, kTickLimit);
    const float expected = kTuning.jumpSpeed * kTuning.jumpSpeed / (2.0f * kTuning.gravity);
    if (full < 0.0f || std::fabs(full - expected) > kTuning.jumpSpeed) {
        reason = "끝까지 누른 점프 높이가 " + std::to_string(full) + " 로 기대 " + std::to_string(expected) + " 와 다르다";
        return false;
    }
    if (std::fabs(world.PlayerState().body.y - floorY) > kEps) {
        reason = "점프 뒤 같은 바닥에 내려오지 않았다";
        return false;
    }
    // 두 틱 만에 떼면 그때까지 오른 만큼(틱당 jumpSpeed 이하)에 끊은 속도로 오르는 높이를 더한 것보다 낮다
    world.Step(Hold(0));
    const int holdTicks = 2;
    const float hop = JumpHeight(world, holdTicks);
    const float hopLimit = holdTicks * kTuning.jumpSpeed +
                           kTuning.jumpCutSpeed * kTuning.jumpCutSpeed / (2.0f * kTuning.gravity) + kTuning.jumpCutSpeed;
    if (hop < 0.0f || hop > hopLimit) {
        reason = "일찍 뗀 점프 높이 " + std::to_string(hop) + " 가 한도 " + std::to_string(hopLimit) + " 를 넘는다";
        return false;
    }
    return NoRuntimeErrors(world, reason);
}

bool RunJumpBufferTest(std::string& reason) {
    sideview::World world;
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return false;
    }
    // 떨어지는 중 착지 직전에 누른 점프는 땅에 닿자마자 뛴다
    world.TeleportPlayer(5.0f * kTileSize, 3.0f * kTileSize);
    for (int t = 0; t < kTickLimit; ++t) {
        const sideview::Body& b = world.PlayerState().body;
        if (kFloorTop - (b.y + b.h) < b.vy * 2.0f) {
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
    return NoRuntimeErrors(world, reason);
}

bool RunWallStopsRunTest(std::string& reason) {
    sideview::World world;
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return false;
    }
    const float wallLeft = 19.0f * kTileSize;
    const sideview::Body& body = world.PlayerState().body;
    const int ticks = static_cast<int>(std::ceil((wallLeft - body.x) / kTuning.runSpeed)) + 10;
    for (int t = 0; t < ticks; ++t) {
        world.Step(Hold(1));
        if (body.x + body.w > wallLeft + kEps) {
            reason = "몸통이 벽을 파고들었다";
            return false;
        }
    }
    if (std::fabs(body.x + body.w - wallLeft) > kEps || body.vx != 0.0f || body.facing != 1) {
        reason = "벽에 붙어 멈추지 않았다";
        return false;
    }
    return NoRuntimeErrors(world, reason);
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
                const float center = b.x + b.w * 0.5f;
                if (center < platformLeft || center > platformRight) {
                    reason = "발판 잡몹이 발판 밖으로 나갔다";
                    return false;
                }
            } else if (b.x < kTileSize - kEps || b.x + b.w > 19.0f * kTileSize + kEps) {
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
    return NoRuntimeErrors(world, reason);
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
    world.TeleportPlayer(spawnX - 4.0f * kTileSize, standY);
    world.Step(Hold(0));
    for (int t = 0; t < 30; ++t) {
        world.Step(Hold(0));
    }
    if (LiveMobs(world) != 1 || world.Mobs().Size() != 1) {
        reason = "스폰 지점이 화면에 들어왔는데 잡몹이 하나 나오지 않았다";
        return false;
    }
    // 카메라가 왼쪽 끝으로 돌아가면 범위 밖 잡몹을 지우고 빈 칸을 걷어 낸다
    world.TeleportPlayer(2.0f * kTileSize, standY);
    world.Step(Hold(0));
    const float viewRight = world.CameraX() + static_cast<float>(sideview::kVirtualWidth) + kTuning.cullMargin;
    if (spawnX - kTuning.mobWidth <= viewRight) {
        reason = "검사 배치가 틀렸다: 돌아온 화면 범위에 잡몹이 남는다";
        return false;
    }
    if (LiveMobs(world) != 0 || world.Mobs().Size() != 0) {
        reason = "화면 밖으로 나간 잡몹이 지워지지 않았거나 칸이 남았다";
        return false;
    }
    // 다시 다가가면 같은 스폰 지점에서 되살아난다
    world.TeleportPlayer(spawnX - 4.0f * kTileSize, standY);
    world.Step(Hold(0));
    if (LiveMobs(world) != 1) {
        reason = "스폰 지점에 다시 다가갔는데 잡몹이 되살아나지 않았다";
        return false;
    }
    return NoRuntimeErrors(world, reason);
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
    return NoRuntimeErrors(world, reason);
}

bool RunRoomParseErrorsTest(std::string& reason) {
    sideview::Room room;
    std::string err;
    std::string noPlayer(kFlatRoom);
    noPlayer[noPlayer.find('P')] = '.';
    if (sideview::ParseRoom("x", noPlayer, room, err) || err.find("'P'") == std::string::npos) {
        reason = "플레이어 시작점이 없는 방을 받아들였다";
        return false;
    }
    std::string badGlyph(kFlatRoom);
    badGlyph[badGlyph.find('.')] = '?';
    if (sideview::ParseRoom("x", badGlyph, room, err) || err.find("'?'") == std::string::npos) {
        reason = "모르는 글자가 있는 방을 받아들였다";
        return false;
    }
    const std::string_view nineLines = kFlatRoom.substr(0, kFlatRoom.rfind('\n', kFlatRoom.size() - 2) + 1);
    if (sideview::ParseRoom("x", nineLines, room, err) || err.find("줄") == std::string::npos) {
        reason = "줄 수가 모자란 방을 받아들였다";
        return false;
    }
    return true;
}

}  // namespace

void RunSideviewTests(int& passed, int& failed) {
    RunTest("Sideview/player_lands", RunPlayerLandsTest, passed, failed);
    RunTest("Sideview/jump_height", RunJumpHeightTest, passed, failed);
    RunTest("Sideview/jump_buffer", RunJumpBufferTest, passed, failed);
    RunTest("Sideview/wall_stops_run", RunWallStopsRunTest, passed, failed);
    RunTest("Sideview/walker_patrol", RunWalkerPatrolTest, passed, failed);
    RunTest("Sideview/offscreen_cull", RunOffscreenCullTest, passed, failed);
    RunTest("Sideview/reload_keeps_player", RunReloadKeepsPlayerTest, passed, failed);
    RunTest("Sideview/room_parse_errors", RunRoomParseErrorsTest, passed, failed);
}
