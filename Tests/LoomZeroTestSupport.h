// LoomZero 헤드리스 테스트. 기대값은 튜닝 값(RunLoomZeroTests 가 먼저 읽는 Data/tuning.json, kTuning)으로 계산하고, 시간은 틱 수로 잰다.
// 튜닝 속도는 초당 값이라 한 틱 이동은 PerTick 으로 바꿔 계산한다. 몸통 위치는 가운데이고 모서리는 Left·Right·Top·Bottom 으로 구한다
// 여러 테스트 파일이 같이 쓰는 방 텍스트·월드 세우기·입력·진행 도우미. 한 파일만 쓰는 도우미는 그 파일의 익명 네임스페이스에 있다.
// 함수와 상수는 inline 이라 헤더에서 정의가 하나로 합쳐지고, 전역 상태(가짜 시트)도 한 정의만 생긴다
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <map>
#include <memory>
#include <numbers>
#include <sstream>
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
#include "Game/LoomZero/TuningData.h"
#include "Game/LoomZero/World.h"
#include "Loom/RuntimeTools.h"
#include "TestSupport.h"

namespace loomzero_test {
using framework::PerTick;
using loomzero::Bottom;
using loomzero::kTileSize;
using loomzero::kTuning;
using loomzero::Left;
using loomzero::Right;
using loomzero::Top;

// 20x10 평지. 플레이어는 왼쪽 바닥에서 시작한다
inline constexpr std::string_view kFlatRoom =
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
inline constexpr std::string_view kPatrolRoom =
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
inline constexpr std::string_view kWideRoom =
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
inline constexpr std::string_view kShotRoom =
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
inline constexpr std::string_view kOneWayRoom =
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
inline constexpr std::string_view kLedgeRoom =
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

// 문으로 이어진 세 방 A(시작, 20칸) - B(40칸) - C(20칸). 문은 모두 5~8번째 줄이다. A·B 에 잡몹이 하나씩 있다
inline constexpr std::string_view kDoorRoomA =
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
inline constexpr std::string_view kDoorRoomB =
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
inline constexpr std::string_view kDoorRoomC =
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

inline std::vector<loomzero::RoomSource> DoorRooms() {
    return {{"A", std::string(kDoorRoomA)}, {"B", std::string(kDoorRoomB)}, {"C", std::string(kDoorRoomC)}};
}

// 시작 방(오른쪽 문)과 보스 방(왼쪽 문, 보스 하나, 바닥에 구덩이 없음). 문은 모두 5~8번째 줄이다
inline constexpr std::string_view kBossStartRoom =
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
inline constexpr std::string_view kBossArena =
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
inline constexpr int kArenaIndex = 1;

inline std::vector<loomzero::RoomSource> BossRooms() {
    return {{"Start", std::string(kBossStartRoom)}, {"Arena", std::string(kBossArena)}};
}

// 바닥 줄 9~12칸이 구덩이다. 왼쪽 잡몹은 구덩이 앞에서 돌고, 구덩이 칸에 놓인 잡몹은 바로 떨어진다. 플레이어는 구덩이 오른쪽에서 시작한다
inline constexpr std::string_view kPitRoom =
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
inline constexpr int kPitFirstTx = 9;
inline constexpr int kPitLastTx = 12;

// 높이가 다른 문으로 이어진 세 방 A(10줄) - T(24줄) - C(10줄). A 오른쪽 문(5~8줄)은 T 왼쪽 아래 문(19~22줄)에, T 오른쪽 위 문(3~6줄,
// 아래끝이 7번째 줄 턱 윗면)은 C 왼쪽 문(5~8줄)에 이어진다
inline constexpr std::string_view kTallDoorA =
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
inline constexpr std::string_view kTallDoorT =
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
inline constexpr std::string_view kTallDoorC =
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

inline std::vector<loomzero::RoomSource> TallDoorRooms() {
    return {{"A", std::string(kTallDoorA)}, {"T", std::string(kTallDoorT)}, {"C", std::string(kTallDoorC)}};
}

// 24줄 높이 방. 플레이어는 왼쪽 위 턱에서 시작하고, 잡몹 스폰 지점은 바닥 줄 위에 있다(가로로는 늘 화면 안이다)
inline constexpr std::string_view kTallRoom =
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

inline constexpr float kFloorTop = 9.0f * kTileSize;
inline constexpr float kRightWallLeft = 19.0f * kTileSize;
inline constexpr float kEps = 0.001f;
// 한계 틱. 기대 동작이 이 안에 끝나지 않으면 실패로 본다(자리 잡기 값)
inline constexpr int kTickLimit = 2000;
// 아무 일도 없어야 하는 동안 지켜보는 틱(자리 잡기 값)
inline constexpr int kStayTicks = 120;

inline fs::path LoomZeroAssets() { return fs::path(LOOM_LOOMZERO_DIR) / "Assets"; }

// 샘플 스크립트와 캐릭터 시트에 방 하나. 시트를 읽어 두어야 스크립트의 WaitAnim 이 게임과 같은 틱을 기다린다
inline bool MakeWorld(loomzero::World& world, std::string_view room, std::string& reason) {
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

// --- 스크립트 상수 ---------------------------------------------------------------------------------------------
// 테스트는 스크립트의 수치를 옮겨 적지 않고, 실제 스크립트 폴더(Scripts/)를 컴파일한 모듈에 남은 상수로 읽는다(Docs/scripts.md 상수 읽기).
// 그래서 상수를 표·조상 스크립트·식(A + 1)으로 옮겨도 그대로 읽힌다. 값은 접은 결과라 초 리터럴(0.5s)은 틱 수 int 다

// ReadScriptsWithProbe 가 Scripts/ 의 파일 뒤에 한 파일로 더하는 탐침 소스. 비면 더하지 않는다
inline std::string g_scriptProbe;

// loom::FolderReader 계약으로 폴더를 읽고 g_scriptProbe 를 마지막 파일로 더한다
inline bool ReadScriptsWithProbe(const fs::path& dir, std::string_view ext, std::string_view noun, std::vector<loom::FolderFile>& out,
                                 std::string& error) {
    if (!loom::ReadFolderFiles(dir, ext, noun, out, error)) {
        return false;
    }
    if (!g_scriptProbe.empty()) {
        out.push_back({"TestProbe.loom", g_scriptProbe});
    }
    return true;
}

// Scripts/ 에 probe 를 더해 컴파일한 모듈. probe 는 맨 바깥 선언만 둔 소스로, 스크립트 enum 멤버처럼 모듈에 남지 않는 이름을 맨 바깥 상수로
// 옮겨 읽을 때 쓴다(비면 Scripts/ 만). probe 마다 처음 부를 때 한 번 컴파일해 둔다. 컴파일하지 못하면 nullptr 이다
inline const loom::Module* CompiledScripts(std::string_view probe = {}) {
    static std::map<std::string, std::unique_ptr<loomzero::World>, std::less<>> worlds;
    auto it = worlds.find(probe);
    if (it == worlds.end()) {
        auto world = std::make_unique<loomzero::World>();
        g_scriptProbe = std::string(probe);
        std::string err;
        if (!world->LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err, ReadScriptsWithProbe)) {
            world.reset();
        }
        g_scriptProbe.clear();
        it = worlds.emplace(std::string(probe), std::move(world)).first;
    }
    return it->second ? it->second->ScriptModule() : nullptr;
}

// 스크립트 script 의 상수 name. script 가 비면 맨 바깥 상수다. 없으면 nullptr
inline const loom::ConstantInfo* ScriptConstant(std::string_view script, std::string_view name, std::string_view probe = {}) {
    const loom::Module* module = CompiledScripts(probe);
    if (module == nullptr) {
        return nullptr;
    }
    if (script.empty()) {
        return module->FindConstant(name);
    }
    const int index = module->FindScript(script);
    return index < 0 ? nullptr : module->scripts[static_cast<size_t>(index)].FindConstant(name);
}

// 수 상수(int·float)의 값. 없거나 수 스칼라가 아니면 NaN 이다
inline float ScriptNumber(std::string_view script, std::string_view name) {
    const loom::ConstantInfo* c = ScriptConstant(script, name);
    if (c == nullptr || c->array >= 0) {
        return std::nanf("");
    }
    if (c->type == loom::ValueType::Int) {
        return static_cast<float>(c->value.integer);
    }
    return c->type == loom::ValueType::Float ? static_cast<float>(c->value.number) : std::nanf("");
}

// int 상수(틱 수·개수·피해)의 값. 없거나 int 스칼라가 아니면 -1 이다
inline int ScriptInt(std::string_view script, std::string_view name) {
    const loom::ConstantInfo* c = ScriptConstant(script, name);
    return c != nullptr && c->array < 0 && c->type == loom::ValueType::Int ? static_cast<int>(c->value.integer) : -1;
}

// int 상수 배열(enum 값을 담은 표 포함)의 요소. 없거나 int 배열이 아니면 빈 목록이다
inline std::vector<int64_t> ScriptInts(std::string_view script, std::string_view name) {
    std::vector<int64_t> out;
    const loom::ConstantInfo* c = ScriptConstant(script, name);
    const loom::Module* module = CompiledScripts();
    const loom::ConstArray* array = c != nullptr && module != nullptr ? module->ArrayOf(*c) : nullptr;
    if (array == nullptr || array->elementType != loom::ValueType::Int) {
        return out;
    }
    for (const loom::Value& v : array->elements) {
        out.push_back(v.integer);
    }
    return out;
}

// 충전 단계의 호스트 enum 멤버 이름(실패 메시지용)
inline std::string ChargeName(loomzero::ChargeLevel level) { return std::string(loomzero::kChargeLevelNames[static_cast<size_t>(level)]); }

// 몸통 왼쪽 위 모서리가 (left, top)에 오게 플레이어를 옮긴다. 검사 배치는 타일 면에 맞춘 모서리로 적는다
inline void PlacePlayer(loomzero::World& world, float left, float top) {
    const loomzero::Body& b = world.PlayerState().body;
    world.TeleportPlayer(framework::CenterFromMinEdge(left, b.w), framework::CenterFromMinEdge(top, b.h));
}

inline size_t LiveMobs(const loomzero::World& world) {
    size_t n = 0;
    for (const loomzero::Mob& mob : world.Mobs()) {
        (void)mob;
        n++;
    }
    return n;
}

inline loomzero::Input Hold(int moveX, bool jump = false) { return {moveX, false, jump}; }
inline loomzero::Input PressJump(int moveX = 0) { return {moveX, true, true}; }
inline loomzero::Input PressDash(int moveX = 0) { return {moveX, false, false, false, true}; }
inline loomzero::Input PressShot(int moveX = 0) {
    loomzero::Input in = Hold(moveX);
    in.shotPressed = true;
    in.shotHeld = true;
    return in;
}
inline loomzero::Input HoldShot(int moveX = 0) {
    loomzero::Input in = Hold(moveX);
    in.shotHeld = true;
    return in;
}

inline size_t ChargedShots(const loomzero::World& world) {
    return static_cast<size_t>(std::count_if(world.Shots().begin(), world.Shots().end(),
                                             [](const loomzero::Shot& s) { return s.charged; }));
}

// 앞 샷의 발사 간격(shotFireInterval)이 끝날 때까지 input 으로 돌린다. 간격 안에 누른 샷은 그 틱에 나가지 않고 간격 끝에 나가므로,
// 누른 틱에 샷이 나가는지 보는 시험이 누르기 전에 부른다
inline void WaitFireInterval(loomzero::World& world, const loomzero::Input& input = loomzero::Input{}) {
    for (int t = 0; t < kTickLimit && world.PlayerState().fireCooldownTicks > 0; ++t) {
        world.Step(input);
    }
}

// 끝까지 누른 점프가 오르는 높이 v^2/(2g). 틱 단위 적분 오차는 한 틱 이동(PerTick(jumpSpeed)) 안이다
inline float FullJumpRise() { return kTuning.jumpSpeed * kTuning.jumpSpeed / (2.0f * kTuning.gravity); }

// 착지할 때까지 돌리고 착지했는지 돌려준다
inline bool StepUntilGrounded(loomzero::World& world, const loomzero::Input& input) {
    for (int t = 0; t < kTickLimit; ++t) {
        world.Step(input);
        if (world.PlayerState().body.grounded) {
            return true;
        }
    }
    return false;
}

// 바닥 가운데의 두 칸 높이 언덕. 8~9칸이 오르막, 10~11칸이 꼭대기(7번째 줄 윗면), 12~13칸이 내리막이다
inline constexpr std::string_view kSlopeRoom =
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
inline constexpr float kHillRight = 14.0f * kTileSize;

// 완만한 경사(2:1)로 오르내리는 두 칸 높이 언덕. 왼쪽은 6~8칸 아래 단(가운데 7칸이 반칸 블록 쉼터)과 9~10칸 위 단, 11~12칸이 꼭대기
// (7번째 줄 윗면), 오른쪽은 13~14칸 위 단과 15~16칸 아래 단이다
inline constexpr std::string_view kGentleSlopeRoom =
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

inline loomzero::TransitionPhase Phase(const loomzero::World& world) { return world.CurrentTransition().phase; }

// 문 쪽으로 누른 채 전환이 시작될 때까지 돌린다
inline bool StepUntilTransition(loomzero::World& world, int moveX) {
    for (int t = 0; t < kTickLimit; ++t) {
        world.Step(Hold(moveX));
        if (Phase(world) != loomzero::TransitionPhase::None) {
            return true;
        }
    }
    return false;
}

inline const loomzero::Room* FindRoom(const loomzero::World& world, std::string_view name) {
    for (const loomzero::Room& room : world.Rooms()) {
        if (room.name == name) {
            return &room;
        }
    }
    return nullptr;
}

// 카메라 한 축의 규칙: 몸통 가운데를 화면 가운데에 두고 방 밖을 비추지 않게 자른 뒤(방이 시야보다 낮으면 방 아래끝을 화면 아래끝에
// 맞춘다) 정수 픽셀로 반올림한다
inline int ExpectedCamera(float center, float roomSize, float viewSize) {
    const float pos = center - viewSize * 0.5f;
    return framework::SnapToPixel(roomSize >= viewSize ? std::clamp(pos, 0.0f, roomSize - viewSize) : roomSize - viewSize);
}

// 플레이어 몸통 가운데를 첫 잡몹 몸통 가운데에 맞추고 발을 잡몹 발 높이에 둔다
inline void OverlapPlayerWithMob(loomzero::World& world) {
    const loomzero::Body& mb = (*world.Mobs().begin()).body;
    world.TeleportPlayer(mb.x, Bottom(mb) - world.PlayerState().body.h * 0.5f);
}

// 피격 히트스톱을 끄고 끝나면 파일 값(LoadedTuning)으로 되돌린다. 무적·밀림·다시 시작을 틱 수로 재는 시험에 쓴다(피격 히트스톱과 이 규칙들이
// 맞물리는 것은 hurt_hitstop 시험이 본다)
struct NoHurtHitstop {
    NoHurtHitstop() { loomzero::MutableTuning().hurtHitstopTicks = 0; }
    NoHurtHitstop(const NoHurtHitstop&) = delete;
    NoHurtHitstop& operator=(const NoHurtHitstop&) = delete;
    ~NoHurtHitstop() { loomzero::MutableTuning().hurtHitstopTicks = loomzero::LoadedTuning().hurtHitstopTicks; }
};

// LDtk 프로젝트 고정 데이터. 로더가 읽는 필드만 적은 최소 JSON 을 만든다
struct LdtkEntity {
    std::string name;
    int px = 0;
    int py = 0;
    float pivotX = 0.5f;
    float pivotY = 1.0f;
    int w = kTileSize;
    int h = kTileSize;
    std::string fields;  // fieldInstances 원소 JSON(쉼표로 이음). 비면 필드가 없다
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

inline std::string LdtkStringField(std::string_view id, std::string_view type, std::string_view value) {
    return "{\"__identifier\":\"" + std::string(id) + "\",\"__type\":\"" + std::string(type) + "\",\"__value\":\"" +
           std::string(value) + "\"}";
}

// 아래 가운데가 칸 (tx, ty)의 바닥 가운데에 오도록 기준점·크기에 맞춰 px 를 정한 엔티티
inline LdtkEntity LdtkEntityAt(std::string name, int tx, int ty, float pivotX, float pivotY, int w = kTileSize, int h = kTileSize) {
    const float left = static_cast<float>(tx * kTileSize + kTileSize / 2) - static_cast<float>(w) * 0.5f;
    const float top = static_cast<float>((ty + 1) * kTileSize - h);
    return {std::move(name), static_cast<int>(left + pivotX * static_cast<float>(w)),
            static_cast<int>(top + pivotY * static_cast<float>(h)), pivotX, pivotY, w, h};
}

// tilesets 는 defs.tilesets 원소 JSON(쉼표로 이음)이다. 비면 키를 넣지 않는다
inline std::string LdtkProjectJson(const std::vector<LdtkLevel>& levels, int grid = kTileSize, const std::string& tilesets = "") {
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
                        std::to_string((e.py - (e.pivotY == 1.0f ? 1 : 0)) / grid) + "],\"fieldInstances\":[" + e.fields + "]}";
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
inline LdtkLevel LdtkLevelFromText(std::string_view name, std::string_view text) {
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
        if (key == "lock") {
            // 카메라 고정 구역은 기준점을 가운데에 둔 CameraLock 엔티티로 옮겨 기준점과 상관없이 사각형을 읽는지 본다
            int tx = 0;
            int ty = 0;
            int w = 0;
            int h = 0;
            std::istringstream(value) >> tx >> ty >> w >> h;
            level.entities.push_back({"CameraLock", tx * kTileSize + w * kTileSize / 2, ty * kTileSize + h * kTileSize / 2, 0.5f, 0.5f,
                                      w * kTileSize, h * kTileSize});
            continue;
        }
        if (key == "checkpoint") {
            // 체크포인트는 프로젝트 정의처럼 기준점을 아래 가운데에 둔 Checkpoint 엔티티로 옮긴다(고정 구역과 다른 기준점)
            int tx = 0;
            int ty = 0;
            int w = 0;
            int h = 0;
            std::istringstream(value) >> tx >> ty >> w >> h;
            level.entities.push_back({"Checkpoint", tx * kTileSize + w * kTileSize / 2, (ty + h) * kTileSize, 0.5f, 1.0f, w * kTileSize,
                                      h * kTileSize});
            continue;
        }
        if (key == "gimmick") {
            // 기믹은 스크립트 이름 엔티티로 옮기고 기준점을 왼쪽 아래에 둔다(프로젝트 정의의 왼쪽 위와 다른 기준점). 경로 끝을 적지 않았으면
            // To 필드를 null 로 둔다
            std::istringstream in(value);
            std::string script;
            int tx = 0;
            int ty = 0;
            int w = 0;
            int h = 0;
            in >> script >> tx >> ty >> w >> h;
            int toTx = 0;
            int toTy = 0;
            const bool hasTo = static_cast<bool>(in >> toTx >> toTy);
            const std::string to = hasTo ? "{\"cx\":" + std::to_string(toTx) + ",\"cy\":" + std::to_string(toTy) + "}" : "null";
            level.entities.push_back({script, tx * kTileSize, (ty + h) * kTileSize, 0.0f, 1.0f, w * kTileSize, h * kTileSize,
                                      "{\"__identifier\":\"To\",\"__type\":\"Point\",\"__value\":" + to + "}"});
            continue;
        }
        level.fields.push_back(LdtkStringField(key == "left" ? "Left" : (key == "right" ? "Right" : "Backdrop"), "String", value));
    }
    for (int ty = 0; ty < static_cast<int>(level.rows.size()); ++ty) {
        for (int tx = 0; tx < static_cast<int>(level.rows[static_cast<size_t>(ty)].size()); ++tx) {
            switch (level.rows[static_cast<size_t>(ty)][static_cast<size_t>(tx)]) {
                case 'P': level.entities.push_back(LdtkEntityAt("Player", tx, ty, 0.5f, 0.5f)); break;
                case '*': level.entities.push_back(LdtkEntityAt("Torch", tx, ty, 0.0f, 0.0f)); break;
                case 'w': level.entities.push_back(LdtkEntityAt("Walker", tx, ty, 0.5f, 1.0f)); break;
                case 't': level.entities.push_back(LdtkEntityAt("Turret", tx, ty, 0.5f, 1.0f)); break;
                case 'f': level.entities.push_back(LdtkEntityAt("Flyer", tx, ty, 0.5f, 1.0f)); break;
                case 's': level.entities.push_back(LdtkEntityAt("ShieldGuard", tx, ty, 0.5f, 1.0f)); break;
                case 'C': level.entities.push_back(LdtkEntityAt("WallCannon", tx, ty, 0.5f, 1.0f)); break;
                case 'd': level.entities.push_back(LdtkEntityAt("Dummy", tx, ty, 0.5f, 1.0f)); break;
                case 'E': level.entities.push_back(LdtkEntityAt("Entry", tx, ty, 0.5f, 1.0f)); break;
                case 'B': level.entities.push_back(LdtkEntityAt("VoltHunter", tx, ty, 0.5f, 1.0f, 2 * kTileSize, 2 * kTileSize)); break;
                default: break;
            }
        }
    }
    std::reverse(level.entities.begin(), level.entities.end());
    return level;
}

inline bool ParseTextRooms(const std::vector<loomzero::RoomSource>& sources, std::vector<loomzero::Room>& out, std::string& error) {
    for (const loomzero::RoomSource& source : sources) {
        loomzero::Room room;
        if (!loomzero::ParseRoom(source.name, source.text, room, error)) {
            return false;
        }
        out.push_back(std::move(room));
    }
    return true;
}

// --- 캐릭터 애니메이션 -----------------------------------------------------------------------------------------

inline const framework::SpriteAnimSet* SheetNamed(const loomzero::World& world, std::string_view name) {
    for (const loomzero::CharacterSheet& sheet : world.Sprites()) {
        if (sheet.name == name) {
            return sheet.set.get();
        }
    }
    return nullptr;
}

// FolderReader 는 함수 포인터라 가짜 폴더 내용을 전역에 둔다
inline std::vector<loom::FolderFile> g_fakeSheets;

inline bool ReadFakeSheets(const fs::path& /*dir*/, std::string_view /*ext*/, std::string_view /*noun*/,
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
inline std::string HurtSliceJson(const HurtSlice& r) {
    return "\n   { \"name\": \"hurtbox\", \"keys\": [{ \"frame\": 0, \"bounds\": {\"x\": " + std::to_string(r.x) +
           ", \"y\": " + std::to_string(r.y) + ", \"w\": " + std::to_string(r.w) + ", \"h\": " + std::to_string(r.h) + " } }] },";
}

// --- 스크립트 애니메이션 동사 --------------------------------------------------------------------------------

// PlayAnim·WaitAnim 으로 튼 태그가 끝날 때까지의 틱(앞으로 도는 태그만, 아니면 -1). 태그 repeat 만큼(없으면 한 바퀴) 돈다.
// 재생기는 튼 틱의 Step 에는 시간을 더하지 않고 그 뒤 틱마다 1000 ms × 틱 레이트 단위로 센다
inline int ScriptedPlayTicks(const framework::SpriteAnimSet& set, std::string_view tag) {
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

// GimmickKinds 표의 기믹 스크립트마다 빈 스크립트. 실제 기믹 스크립트를 쓰지 않는 모듈이 월드의 모듈 검사를 지나게 붙인다
inline std::string DummyGimmickScripts() {
    std::string out;
    for (const loomzero::GimmickKind& kind : loomzero::GimmickKinds()) {
        out += "\nscript " + std::string(kind.script) + " { initial state Idle { } }\n";
    }
    return out;
}

// source 의 플레이어에 방 스폰 글자가 띄우는 잡몹 스크립트와 기믹 스크립트(빈 것)를 붙여 잡몹 없는 방에 띄운다
inline bool MakeScriptedWorld(loomzero::World& world, std::string_view source, bool sprites, std::string& reason) {
    std::string module(source);
    for (const loomzero::SpawnGlyph& glyph : loomzero::SpawnGlyphs()) {
        module += "script " + std::string(glyph.script) + " { initial state Idle { } }\n";
    }
    module += DummyGimmickScripts();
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

// --- 근접 베기 ------------------------------------------------------------------------------------------------

// 베기 시험 방. 플레이어 바로 오른쪽 칸에 잡몹 하나가 붙어 서 있다(상자가 닿는 거리)
inline constexpr std::string_view kSlashRoom =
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
inline constexpr std::string_view kDummyTurretScript = "\nscript Turret { initial state Idle { } }\n";
// 같은 까닭의 Flyer 빈 스크립트
inline constexpr std::string_view kDummyFlyerScript = "\nscript Flyer { initial state Idle { } }\n";
// 같은 까닭의 ShieldGuard 빈 스크립트
inline constexpr std::string_view kDummyShieldGuardScript = "\nscript ShieldGuard { initial state Idle { } }\n";
// 같은 까닭의 VoltHunter(보스 1) 빈 스크립트
inline constexpr std::string_view kDummyBossScript = "\nscript VoltHunter { initial state Idle { } }\n";
// 같은 까닭의 WallCannon 빈 스크립트
inline constexpr std::string_view kDummyWallCannonScript = "\nscript WallCannon { initial state Idle { } }\n";
// 같은 까닭의 Dummy 빈 스크립트
inline constexpr std::string_view kDummyPracticeScript = "\nscript Dummy { initial state Idle { } }\n";

// 가만히 서 있는 잡몹. 체력은 시험 중 쓰러지지 않을 만큼 크게 잡은 자리 잡기 값이다
inline constexpr std::string_view kDummyWalkerScript = R"(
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

inline loomzero::Input PressAttack(int moveX = 0) {
    loomzero::Input in = Hold(moveX);
    in.attackPressed = true;
    return in;
}

// 실제 Player 스크립트에 가만히 서 있는 Walker 를 붙인 모듈로 방과 시트를 띄운다. 베기 피해는 스크립트 값이라 시험이 옮겨 적지 않고
// 플레이어의 swing.damage 로 읽는다
inline bool MakeSlashWorld(loomzero::World& world, std::string_view room, std::string& reason,
                    std::string_view walker = kDummyWalkerScript) {
    std::ifstream file(fs::path(LOOM_LOOMZERO_DIR) / "Scripts" / "Player" / "Player.loom", std::ios::binary);
    if (!file) {
        reason = "Player.loom 을 열지 못했다";
        return false;
    }
    std::string module((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    module += walker;
    module += kDummyTurretScript;
    module += kDummyFlyerScript;
    module += kDummyShieldGuardScript;
    module += kDummyWallCannonScript;
    module += kDummyBossScript;
    module += kDummyPracticeScript;
    module += DummyGimmickScripts();
    std::string err;
    if (!world.LoadSource(module, err) || !world.LoadRoomText("test", room, err) || !world.LoadSprites(LoomZeroAssets(), err)) {
        reason = err;
        return false;
    }
    return true;
}

// 첫 잡몹 체력. 잡몹이 없으면 -1
inline int FirstMobHp(const loomzero::World& world) {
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
inline void StepLogging(loomzero::World& world, const loomzero::Input& input, std::vector<SlashHit>& hits, std::vector<std::string>& tags) {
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
inline bool CheckSingleSlash(loomzero::World& world, std::string& reason) {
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

// --- 세이버 확장: 3타, 대시 베기, 벽 베기 -------------------------------------------------------------------------

inline loomzero::Input HoldAttack(int moveX = 0) {
    loomzero::Input in = Hold(moveX);
    in.attackHeld = true;
    return in;
}

inline loomzero::Input PressHoldAttack(int moveX = 0) {
    loomzero::Input in = PressAttack(moveX);
    in.attackHeld = true;
    return in;
}

// 땅 3연타 입력. 첫 틱에 1타를 누르고, 1타·2타 태그가 도는 동안 태그마다 한 번(히트스톱이 아닌 틱에) 다시 눌러 다음 타로 잇는다.
// 한 타가 끝난 틱과 다음 타가 시작하는 틱 사이에 베기가 아닌 틱이 하나 끼므로 끝은 3타 태그를 본 뒤 베기가 멈춘 것으로 본다
struct ComboInput {
    std::vector<std::string> tags;  // 본 베기 태그(바뀔 때마다)
    std::string pressedFor;
    bool started = false;

    loomzero::Input Next(const loomzero::World& world) {
        if (!started) {
            started = true;
            return PressAttack();
        }
        const std::string tag(world.PlayerState().anim.animator.Current());
        if (world.HitstopTicks() == 0 && world.IsSwinging() && (tag == "slash1" || tag == "slash2") && pressedFor != tag) {
            pressedFor = tag;
            return PressAttack();
        }
        return Hold(0);
    }
    void Observe(const loomzero::World& world) {
        const std::string tag(world.PlayerState().anim.animator.Current());
        if (tag.rfind("slash", 0) == 0 && (tags.empty() || tags.back() != tag)) {
            tags.push_back(tag);
        }
    }
    bool Done(const loomzero::World& world) const { return started && tags.size() >= 3 && !world.IsSwinging(); }
    bool Complete() const { return tags == std::vector<std::string>{"slash1", "slash2", std::string(loomzero::kComboFinishTag)}; }
};

// --- 구덩이 ---------------------------------------------------------------------------------------------------

// 몸통 윗변이 top 에서 멈춘 채 떨어지기 시작해 방 아래 끝(bottom) 이하로 내려가기까지의 틱. 물리처럼 틱마다 중력을 더해 maxFallSpeed 로
// 자르고 PerTick 만큼 옮긴다. 한계 틱 안에 못 지나면 -1
inline int TicksToFallBelow(float top, float bottom) {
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
inline void PlaceOverPit(loomzero::World& world) {
    const float pitCenter = framework::TileOrigin(kPitFirstTx, kTileSize) +
                            static_cast<float>((kPitLastTx - kPitFirstTx + 1) * kTileSize) * 0.5f;
    PlacePlayer(world, pitCenter - kTuning.playerWidth * 0.5f, kFloorTop - 2.0f * kTileSize);
}

// 적 탄 시험용 잡몹. 쏘라는 명령(OrderFire)이 있는 틱에 명령의 속도로 쏘고, 접촉 피해와 걷는 속도도 명령에서 읽는다. 시험이 명령을 정한다
inline constexpr std::string_view kShooterWalkerScript = R"(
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
inline bool LoadShooterModule(loomzero::World& world, ShooterOrder& order, std::string& reason) {
    std::ifstream file(fs::path(LOOM_LOOMZERO_DIR) / "Scripts" / "Player" / "Player.loom", std::ios::binary);
    if (!file) {
        reason = "Player.loom 을 열지 못했다";
        return false;
    }
    std::string module((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    module += kShooterWalkerScript;
    module += kDummyTurretScript;
    module += kDummyFlyerScript;
    module += kDummyShieldGuardScript;
    module += kDummyWallCannonScript;
    module += kDummyBossScript;
    module += kDummyPracticeScript;
    module += DummyGimmickScripts();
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
inline bool MakeShooterWorld(loomzero::World& world, ShooterOrder& order, std::string_view room, std::string& reason) {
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
inline void FireStep(loomzero::World& world, ShooterOrder& order, const loomzero::Input& input = Hold(0)) {
    order.fire = true;
    world.Step(input);
    order.fire = false;
}

// 적 탄이 모두 사라질 때까지 돌리며 마지막으로 보인 탄을 lastSeen 에 남긴다. 한계 틱 안에 사라지면 true
inline bool StepUntilNoEnemyShots(loomzero::World& world, loomzero::EnemyShot& lastSeen) {
    for (int t = 0; t < kTickLimit; ++t) {
        if (world.EnemyShots().empty()) {
            return true;
        }
        lastSeen = world.EnemyShots().front();
        world.Step(Hold(0));
    }
    return false;
}

template <typename Box>
bool CheckNewSpark(const loomzero::World& world, const Box& target, loomzero::HitSparkKind kind, int facing, const char* what,
                   std::string& reason);

// kTurretRoom 에 더해, 바닥 포대에서 뒤쪽 위로 튕긴 샷이 지나는 자리의 원웨이 발판 위에 포대 하나를 더 둔다. 둘 다 여는 거리 밖이다
inline constexpr std::string_view kDeflectRoom =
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

// 막는 잡몹은 베기를 막지 못한다. 막는 잡몹을 베면 베기 피해만큼 체력이 준다
inline constexpr std::string_view kGuardedWalkerScript = R"(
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

// --- 보스 틀 -----------------------------------------------------------------------------------------------

// 살아 있는 보스의 칸 인덱스. 없으면 -1
inline int BossIndex(const loomzero::World& world) {
    for (size_t i = 0; i < world.Mobs().Size(); ++i) {
        if (world.Mobs().IsLive(i) && world.Mobs()[i].boss) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

// --- 타격감: 히트스톱·화면 흔들림 ---------------------------------------------------------------------------------

// 플레이어 몸통의 위치·속도가 같은지
inline bool SameBody(const loomzero::Body& a, const loomzero::Body& b) {
    return std::fabs(a.x - b.x) <= kEps && std::fabs(a.y - b.y) <= kEps && std::fabs(a.vx - b.vx) <= kEps &&
           std::fabs(a.vy - b.vy) <= kEps;
}

// 화면 흔들림이 세기 px, 남은 틱 ticks 로 막 시작했는지
inline bool ShakeStarted(const framework::ScreenShake& shake, float px, int ticks) {
    return shake.ticks == ticks && shake.totalTicks == ticks && std::fabs(shake.magnitude - px) <= kEps;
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

// 이번 틱에 생긴(남은 틱이 dustTicks 그대로인) kind 먼지 수
inline int NewDusts(const loomzero::World& world, loomzero::DustKind kind) {
    return static_cast<int>(std::count_if(world.Dusts().begin(), world.Dusts().end(), [kind](const loomzero::Dust& d) {
        return d.kind == kind && d.ticks == kTuning.dustTicks;
    }));
}

// 공격 상자 테스트용 보스: 실제 보스 1 시트로 움직이지 않고 플레이어 쪽을 보며 번개 돌진 태그(dash, 프레임마다 공격 상자)를 잠깐씩 돌렸다 멈춘다
inline constexpr std::string_view kBossDashScript = R"(
script Player
{
    initial state Idle
    {
    }
}

script VoltHunter
{
    initial state Ram
    {
        enter
        {
            SetContactDamage(3);
            while (true)
            {
                FacePlayer();
                LoopAnim("dash");
                wait 0.1s;
                StopAnim();
                wait 0.3s;
            }
        }
    }
}
)";

inline constexpr std::string_view kBossDashRoom =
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
inline bool StepUntilVulnerable(loomzero::World& world) {
    for (int t = 0; t < kTickLimit && world.PlayerState().invulnTicks > 0; ++t) {
        world.Step(Hold(0));
    }
    return world.PlayerState().invulnTicks == 0;
}

// --- 가시 -------------------------------------------------------------------------------------------------------

// 왼쪽은 잡몹 우리(벽 x=8 로 갈린다)이고 플레이어도 거기서 시작한다. 오른쪽에 바닥 가시 띠(9~12칸), 천장에 떠 있는 가시 띠(14~17칸, 아랫변이
// 5번째 줄 아래), 오른쪽 벽에 붙은 가시 둘(18칸)이 있다
inline constexpr std::string_view kSpikeRoom =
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
inline constexpr int kSpikeFirstTx = 9;
inline constexpr int kSpikeLastTx = 12;

// 몸통 윗변이 top 인 채 가시 바닥(x 범위의 가운데) 위에 선다
inline void PlaceOverSpikeFloor(loomzero::World& world, float top) {
    const float center = framework::TileOrigin(kSpikeFirstTx, kTileSize) +
                         static_cast<float>((kSpikeLastTx - kSpikeFirstTx + 1) * kTileSize) * 0.5f;
    PlacePlayer(world, center - kTuning.playerWidth * 0.5f, top);
}

// --- 연습 방 ------------------------------------------------------------------------------------------------

using loomzero::Ability;
using loomzero::DamageSource;
using loomzero::DummyFire;

// MutableTuning 을 쓰는 시험이 끝나면 파일 값(LoadedTuning)으로 되돌리는 보호 객체. 튜닝 저장소는 프로세스 전체가 공유하므로
// 시험이 값을 남기지 않게 한다. 기능 토글(justDash)을 바꾸는 시험도 이것을 든다
struct TuningGuard {
    TuningGuard() = default;
    TuningGuard(const TuningGuard&) = delete;
    TuningGuard& operator=(const TuningGuard&) = delete;
    ~TuningGuard() { loomzero::MutableTuning() = loomzero::LoadedTuning(); }
};

// 연습 표적과 플레이어가 마주 서는 방. 플레이어는 왼쪽, 표적은 오른쪽 바닥이다
inline constexpr std::string_view kDummyRoom =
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

// 연습 표적 시험. 새 탄이 생긴 틱마다 그 탄들을 모은다
struct FireEvent {
    int tick = 0;
    std::vector<loomzero::EnemyShot> shots;
};

// ticks 틱을 돌린다. 이 호출의 첫 틱 번호는 firstTick 이다
inline void CollectFires(loomzero::World& world, int ticks, std::vector<FireEvent>& events, int firstTick = 1) {
    for (int t = 0; t < ticks; ++t) {
        const size_t before = world.EnemyShots().size();
        world.Step(Hold(0));
        if (world.EnemyShots().size() > before) {
            events.push_back({firstTick + t, {world.EnemyShots().begin() + static_cast<std::ptrdiff_t>(before), world.EnemyShots().end()}});
        }
    }
}

// 표적과 플레이어가 마주 선 방. 탄이 플레이어에 닿기 전에 시험이 끝나도록 느린 탄속(튜닝 샷 속도의 일부)을 쓴다
inline bool MakeDummyWorld(loomzero::World& world, DummyFire mode, int interval, std::string& reason) {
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

// 한 틱 돌리고 그 틱에 난 효과음을 난 순서로 돌려준다. 돌리기 전에 쌓여 있던 것은 버린다
inline std::vector<loomzero::Sfx> StepSfx(loomzero::World& world, const loomzero::Input& input) {
    world.ConsumeSfxEvents();
    world.Step(input);
    return world.ConsumeSfxEvents();
}

inline int CountSfx(const std::vector<loomzero::Sfx>& events, loomzero::Sfx sfx) {
    return static_cast<int>(std::count(events.begin(), events.end(), sfx));
}

// 실패 메시지용 효과음 이름 목록
inline std::string SfxList(const std::vector<loomzero::Sfx>& events) {
    std::string out = "[";
    for (size_t i = 0; i < events.size(); ++i) {
        out += (i > 0 ? ", " : "") + std::string(loomzero::SfxName(events[i]));
    }
    return out + "]";
}

// 첫 살아 있는 잡몹 칸 번호. 없으면 잡몹 칸 수
inline size_t FirstLiveMob(const loomzero::World& world) {
    size_t i = 0;
    while (i < world.Mobs().Size() && !world.Mobs().IsLive(i)) {
        ++i;
    }
    return i;
}

// 이번 틱에 새로 생긴 kind 불꽃(생긴 순서). 이번 틱에 생긴 불꽃은 남은 틱이 hitSparkTicks 그대로다
inline std::vector<loomzero::HitSpark> NewSparks(const loomzero::World& world, loomzero::HitSparkKind kind) {
    std::vector<loomzero::HitSpark> out;
    for (const loomzero::HitSpark& s : world.HitSparks()) {
        if (s.kind == kind && s.ticks == kTuning.hitSparkTicks) {
            out.push_back(s);
        }
    }
    return out;
}

// 불꽃이 탄 가운데 (x, y) 를 상자 안으로 당긴 자리에 facing 쪽을 보고 남았는지
inline bool SparkAt(const loomzero::HitSpark& spark, const loomzero::HitBox& box, float x, float y, int facing) {
    return std::fabs(spark.x - std::clamp(x, Left(box), Right(box))) <= kEps &&
           std::fabs(spark.y - std::clamp(y, Top(box), Bottom(box))) <= kEps && spark.facing == facing;
}

// --- 저스트 대시 ---

// 저스트 대시 시험의 적 탄 속도(px/s). 대시하는 플레이어와 마주 날아와 몇 판정 만에 엇갈려 지나가는 자리 잡기 값이다
inline constexpr loom::Vec2 kDodgeShotVelocity{-60.0f, 0.0f};

// 저스트 대시 시험 배치. 실제 Player 스크립트와 시트에 ShooterOrder 로 움직이는 Walker(kShotRoom 오른쪽, 걷지 않고 접촉 피해 contact)를
// 붙여 띄우고, 플레이어를 바닥에 세운 뒤 한 틱 더 둔다(착지한 틱에는 스크립트가 아직 공중 상태라 대시를 받지 않는다)
inline bool SetUpJustDash(loomzero::World& world, ShooterOrder& order, int contact, std::string& reason) {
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
inline void PlaceHurtBoxLeftOf(loomzero::World& world, float targetLeft, float gap) {
    const loomzero::Player& player = world.PlayerState();
    const float offset = Right(world.PlayerHurtBox()) - player.body.x;
    world.TeleportPlayer(targetLeft - gap - offset, player.body.y);
}

// 대시를 누르기 전 피격 판정과 적 사이에 둘 거리. 회피 창 판정 수의 절반을 대시로 달리는 거리라 창 한가운데쯤에서 처음 겹친다
inline float DodgeApproachGap() { return PerTick(kTuning.dashSpeed) * static_cast<float>(kTuning.justDashWindowTicks) * 0.5f; }

// 저스트 대시 시험에서 대시가 처음 적에 닿은 틱(성공하거나 맞은 틱)의 모습
struct DodgeContact {
    int judgement = 0;               // 대시를 누른 틱의 판정을 1 로 센 판정 번호(닿기 전에는 히트스톱이 없다)
    int dashBefore = 0;              // 그 틱 전 dashTicks
    int frameBefore = -1;            // 그 틱 전(지난 틱 끝) 플레이어 시트 프레임
    int hp = 0;                      // 그 틱 뒤 플레이어 체력
    loomzero::ChargeLevel chargeBefore = loomzero::ChargeLevel::None;  // 그 틱 전 버스터 충전 단계
    std::vector<loomzero::Sfx> sfx;  // 그 틱에 난 효과음
};

// 오른쪽으로 대시를 누르고 성공(Dodge 소리)하거나 맞을 때까지 돌린다. 대시가 끝나기 전에 둘 중 하나가 생기면 true
inline bool DashUntilContact(loomzero::World& world, DodgeContact& out, std::string& reason) {
    const loomzero::Player& player = world.PlayerState();
    loomzero::Input input = PressDash(1);
    for (int judgement = 1; judgement < kTickLimit; ++judgement) {
        out.judgement = judgement;
        out.dashBefore = player.dashTicks;
        out.frameBefore = player.anim.animator.Frame();
        out.chargeBefore = player.charge;
        const int hpBefore = player.hp;
        out.sfx = StepSfx(world, input);
        input = Hold(0);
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

}  // namespace loomzero_test

// LoomZero 이동·물리 테스트
void RunLoomZeroMoveTests(int& passed, int& failed);
// LoomZero 문 전환·샷·피격 테스트
void RunLoomZeroShotTests(int& passed, int& failed);
// LoomZero 방·스프라이트·스크립트 데이터 테스트
void RunLoomZeroDataTests(int& passed, int& failed);
// LoomZero 베기 테스트
void RunLoomZeroSlashTests(int& passed, int& failed);
// LoomZero 적 탄·피격 판정·포대 테스트
void RunLoomZeroEnemyTests(int& passed, int& failed);
// LoomZero 보스·타격감·가시 테스트
void RunLoomZeroBossTests(int& passed, int& failed);
// LoomZero 튜닝 저장·어빌리티·연습 기능 테스트
void RunLoomZeroPracticeTests(int& passed, int& failed);
// LoomZero 연출 테스트
void RunLoomZeroPresentationTests(int& passed, int& failed);
// LoomZero 지우기·저스트 대시 테스트
void RunLoomZeroDodgeTests(int& passed, int& failed);
// LoomZero 기믹(움직이는 발판) 테스트
void RunLoomZeroGimmickTests(int& passed, int& failed);
// LoomZero 보스 피격 규칙(샷 간격·브레이크 게이지) 테스트
void RunLoomZeroBreakTests(int& passed, int& failed);
// LoomZero 중간 보스(WallCannon) 테스트
void RunLoomZeroMidBossTests(int& passed, int& failed);
// LoomZero 보스 1(VoltHunter) 테스트
void RunLoomZeroVoltHunterTests(int& passed, int& failed);
// LoomZero 속성 칩 테스트
void RunLoomZeroChipTests(int& passed, int& failed);
// LoomZero 캡처 장면 테스트(장면 스크립트 컴파일, 모든 장면을 끝까지 돌린 검사)
void RunLoomZeroCaptureTests(int& passed, int& failed);
