// LoomZero 보스·타격감·가시·체크포인트 테스트: 보스 방 잠금·재등장·호스트 함수·단계 감시, 히트스톱·피격 불꽃·이동 먼지, 잡몹 공격 상자, 가시 방,
// 체크포인트 밟기·문과의 순서·다시 시작 규칙

#include <set>

#include "LoomZeroTestSupport.h"

using namespace loomzero_test;

namespace {

// 실제 Player 스크립트에 bossScript 를 Boss 로 붙인 모듈로 rooms 와 시트를 띄운다. 나머지 스폰 스크립트는 빈 것이다
bool MakeBossModuleWorld(loomzero::World& world, const std::vector<loomzero::RoomSource>& rooms, std::string_view bossScript,
                         std::string& reason) {
    std::ifstream file(fs::path(LOOM_LOOMZERO_DIR) / "Scripts" / "Player" / "Player.loom", std::ios::binary);
    if (!file) {
        reason = "Player.loom 을 열지 못했다";
        return false;
    }
    std::string module((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    module += bossScript;
    module += kDummyWalkerScript;
    module += kDummyTurretScript;
    module += kDummyFlyerScript;
    module += kDummyShieldGuardScript;
    module += kDummyWallCannonScript;
    module += kDummyPracticeScript;
    module += DummyGimmickScripts();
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

// 보스 방에서 쓰러지면 그 방 입구(문으로 들어온 자리)에서 다시 시작하고, 보스는 처음 체력으로 다시 나온다. 문은 계속 잠겨 있다.
// 쓰러뜨린 보스의 처치 기록은 다시 시작해도 남는다: 그 뒤 쓰러지면 보스 없이 문이 열린 채 다시 시작한다. 쓰러질 때마다 재도전 횟수가 하나 는다
bool RunBossRespawnTest(std::string& reason) {
    const NoHurtHitstop noHitstop;
    loomzero::World world;
    // 보스 방 바닥 줄 5칸을 가시로 바꿔 보스를 쓰러뜨린 뒤에도 쓰러질 곳을 둔다(입구와 보스 자리 사이)
    std::vector<loomzero::RoomSource> rooms = BossRooms();
    std::string& arena = rooms[kArenaIndex].text;
    arena.replace(arena.find("####################\n\n"), 20, "#####^##############");
    constexpr int kArenaSpikeTx = 5;
    if (!MakeBossModuleWorld(world, rooms, LethalBossScript(), reason)) {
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
    if (world.RetryCount() != 1) {
        reason = "체력이 다해 쓰러졌는데 재도전 횟수가 1 이 아니다";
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
    world.DamageMob(static_cast<size_t>(again), world.Mobs()[static_cast<size_t>(again)].hp);
    if (!world.BossDefeated(kArenaIndex) || world.DoorsLocked()) {
        reason = "검사 배치가 틀렸다: 보스를 쓰러뜨렸는데 처치가 적히지 않았거나 문이 잠겼다";
        return false;
    }
    PlacePlayer(world, framework::TileOrigin(kArenaSpikeTx, kTileSize) + (static_cast<float>(kTileSize) - player.body.w) * 0.5f,
                kFloorTop - player.body.h);
    for (int t = 0; t < kTickLimit && player.deadTicks == 0; ++t) {
        world.Step(Hold(0));
    }
    if (player.deadTicks == 0 || world.RetryCount() != 2) {
        reason = "보스를 쓰러뜨린 뒤 가시에 쓰러지지 않았거나 재도전 횟수가 2 가 아니다";
        return false;
    }
    for (int t = 0; t < kTickLimit && player.deadTicks != 0; ++t) {
        world.Step(Hold(0));
    }
    world.Step(Hold(0));
    if (player.deadTicks != 0 || std::fabs(player.body.x - entryX) > kEps || std::fabs(player.body.y - entryY) > kEps) {
        reason = "보스를 쓰러뜨린 뒤 쓰러져 보스 방 입구에서 다시 시작하지 않았다";
        return false;
    }
    if (BossIndex(world) >= 0 || world.FindBoss() != nullptr || !world.BossDefeated(kArenaIndex) || world.DoorsLocked()) {
        reason = "쓰러뜨린 보스가 다시 시작한 뒤 다시 나왔거나 처치 기록이 지워졌거나 문이 잠겼다";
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

// 프로젝트 방 묶음: 임시 보스 방 Boss 는 Stage3 오른쪽 문에서 들어가고, 보스 스폰은 그 방과 개발 방 MidBoss(중간 보스 WallCannon 아레나)에만 있다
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
    std::set<std::string> bossRooms;
    for (const loomzero::Room& room : world.Rooms()) {
        if (room.bossSpawn >= 0) {
            bossRooms.insert(room.name);
        }
    }
    if (bossRooms != std::set<std::string>{"Boss", "MidBoss"}) {
        reason = "보스 스폰이 있는 방이 Boss·MidBoss 가 아니다";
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
    module += DummyGimmickScripts();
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

// --- 체크포인트와 다시 시작 규칙 ----------------------------------------------------------------------------

// 체크포인트 방. 플레이어는 4칸에서 시작하고 왼쪽 바닥 1~2칸이 가시다. 체크포인트는 가운데 바닥 위, 오른쪽 문(5~8번째 줄)은 B 로 이어진다
constexpr std::string_view kCheckpointRoomMap =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................|\n"
    "#..................|\n"
    "#..................|\n"
    "#...P..............|\n"
    "#^^#################\n"
    "\n"
    "right = B\n";
constexpr std::string_view kCheckpointRoomB =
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
    "left = A\n";

// A 방(체크포인트 줄 checkpointLine)과 B 방
std::vector<loomzero::RoomSource> CheckpointRooms(std::string_view checkpointLine) {
    return {{"A", std::string(kCheckpointRoomMap) + std::string(checkpointLine) + "\n"}, {"B", std::string(kCheckpointRoomB)}};
}

// 실제 스크립트로 rooms 를 띄운다
bool MakeRoomsWorld(loomzero::World& world, const std::vector<loomzero::RoomSource>& rooms, std::string& reason) {
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) || !world.LoadRooms(rooms, err) ||
        !world.LoadSprites(LoomZeroAssets(), err)) {
        reason = err;
        return false;
    }
    return true;
}

// 몸통이 체크포인트 판정 구역에 겹치는지(맞닿기만 하면 겹치지 않는다)
bool OverlapsCheckpoint(const loomzero::Body& b, const loomzero::Checkpoint& cp) {
    const auto t = static_cast<float>(kTileSize);
    return Right(b) > static_cast<float>(cp.tx) * t && Left(b) < static_cast<float>(cp.tx + cp.w) * t && Bottom(b) > static_cast<float>(cp.ty) * t &&
           Top(b) < static_cast<float>(cp.ty + cp.h) * t;
}

// 몸통이 체크포인트 자리(아래 가운데)에 서 있고 그 쪽을 바라보는지
bool StandsAtCheckpoint(const loomzero::Player& player, const loomzero::Checkpoint& cp, int facing) {
    return player.deadTicks == 0 && std::fabs(player.body.x - cp.SpotX()) < kEps && std::fabs(Bottom(player.body) - cp.SpotFeetY()) < kEps &&
           player.body.facing == facing;
}

// 다시 시작 자리가 checkpoint 번 체크포인트 자리(room 방, 바라보는 쪽 facing)인지
bool RespawnAtCheckpoint(const loomzero::World& world, int room, int checkpoint, int facing) {
    const loomzero::World::RespawnPoint& r = world.CurrentRespawn();
    const loomzero::Checkpoint& cp = world.Rooms()[static_cast<size_t>(room)].checkpoints[static_cast<size_t>(checkpoint)];
    return r.room == room && r.checkpoint == checkpoint && r.x == cp.SpotX() && r.feetY == cp.SpotFeetY() && r.facing == facing;
}

// 다시 시작할 때까지 돌린다
void StepUntilRespawned(loomzero::World& world, const loomzero::Input& input) {
    for (int t = 0; t < kTickLimit && world.PlayerState().deadTicks != 0; ++t) {
        world.Step(input);
    }
}

// 달려서 체크포인트에 처음 겹친 틱에 다시 시작 자리(아래 가운데, 그 틱에 바라본 쪽)를 옮기고 켠다. 이미 그 자리면 다시 정하지 않는다.
// 가시에 쓰러지면 재도전 횟수가 하나 늘고 체크포인트 자리에서 다시 시작하며, 켜진 상태는 남는다. 개발 API RespawnPlayer 는 세지 않는다.
// Reset 은 켜진 상태와 재도전 횟수를 지운다. 쓰러져 있는 동안은 구역에 몸통이 있어도 밟지 않는다
bool RunCheckpointStepTest(std::string& reason) {
    const NoHurtHitstop noHitstop;
    loomzero::World world;
    if (!MakeRoomsWorld(world, CheckpointRooms("checkpoint = 9 6 1 3"), reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const loomzero::Checkpoint& cp = world.CurrentRoom().checkpoints.at(0);
    if (world.CurrentRespawn().checkpoint != -1 || world.CheckpointActive(0, 0) || world.RetryCount() != 0 || !StepUntilGrounded(world, Hold(0))) {
        reason = "검사 배치가 틀렸다: 처음부터 체크포인트가 켜졌거나 재도전 횟수가 0 이 아니거나 바닥에 서지 않았다";
        return false;
    }
    bool reached = false;
    for (int t = 0; t < kTickLimit && !reached; ++t) {
        world.Step(Hold(1));
        reached = OverlapsCheckpoint(player.body, cp);
        if (reached != (world.CurrentRespawn().checkpoint == 0)) {
            reason = "몸통이 체크포인트에 처음 겹친 틱에 다시 시작 자리가 옮겨지지 않았다(또는 겹치기 전에 옮겨졌다)";
            return false;
        }
    }
    if (!reached || !RespawnAtCheckpoint(world, 0, 0, 1) || !world.CheckpointActive(0, 0)) {
        reason = "체크포인트를 밟았는데 다시 시작 자리가 아래 가운데·오른쪽을 보는 자리가 아니거나 켜지지 않았다";
        return false;
    }
    // 구역 안에서 뒤돌아도 이미 다시 시작 자리라 바라보는 쪽이 바뀌지 않는다
    world.TeleportPlayer(cp.SpotX(), cp.SpotFeetY() - player.body.h * 0.5f);
    world.Step(Hold(-1));
    if (player.body.facing != -1 || !OverlapsCheckpoint(player.body, cp)) {
        reason = "검사 배치가 틀렸다: 구역 안에서 왼쪽을 보지 않았다";
        return false;
    }
    if (!RespawnAtCheckpoint(world, 0, 0, 1)) {
        reason = "이미 다시 시작 자리인 체크포인트를 다시 밟아 자리를 다시 정했다";
        return false;
    }
    for (int t = 0; t < kTickLimit && player.deadTicks == 0; ++t) {
        world.Step(Hold(-1));
    }
    if (player.deadTicks == 0 || world.RetryCount() != 1) {
        reason = "가시에 쓰러지지 않았거나 재도전 횟수가 1 이 아니다";
        return false;
    }
    StepUntilRespawned(world, Hold(0));
    if (!StandsAtCheckpoint(player, cp, 1) || !world.CheckpointActive(0, 0) || !RespawnAtCheckpoint(world, 0, 0, 1)) {
        reason = "체크포인트 자리에서 그 때 바라본 쪽으로 다시 시작하지 않았거나 켜진 상태가 지워졌다";
        return false;
    }
    world.RespawnPlayer();
    if (world.RetryCount() != 1 || !StandsAtCheckpoint(player, cp, 1)) {
        reason = "개발 API RespawnPlayer 가 재도전 횟수를 셌거나 체크포인트 자리에서 다시 시작하지 않았다";
        return false;
    }
    world.Reset();
    if (world.RetryCount() != 0 || world.CheckpointActive(0, 0) || world.CurrentRespawn().checkpoint != -1) {
        reason = "Reset 이 재도전 횟수나 체크포인트 켜진 상태를 지우지 않았다";
        return false;
    }
    // 쓰러진 몸통을 구역에 옮겨 두어도 다시 시작할 때까지 밟지 않는다
    for (int t = 0; t < kTickLimit && player.deadTicks == 0; ++t) {
        world.Step(Hold(-1));
    }
    while (player.deadTicks > 1) {
        world.TeleportPlayer(cp.SpotX(), cp.SpotFeetY() - player.body.h * 0.5f);
        world.Step(Hold(0));
        if (world.CurrentRespawn().checkpoint != -1 || world.CheckpointActive(0, 0)) {
            reason = "쓰러져 있는 동안 체크포인트를 밟았다";
            return false;
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 다시 시작 자리는 문과 체크포인트 가운데 마지막에 지난 쪽이다: 체크포인트 → 문(들어온 자리) → 돌아와 다시 밟은 체크포인트(왼쪽을 보는 자리)
bool RunCheckpointDoorOrderTest(std::string& reason) {
    const NoHurtHitstop noHitstop;
    loomzero::World world;
    if (!MakeRoomsWorld(world, CheckpointRooms("checkpoint = 9 6 1 3"), reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const loomzero::Checkpoint& cp = world.CurrentRoom().checkpoints.at(0);
    for (int t = 0; t < kTickLimit && world.CurrentRespawn().checkpoint != 0; ++t) {
        world.Step(Hold(1));
    }
    if (!RespawnAtCheckpoint(world, 0, 0, 1) || !StepUntilTransition(world, 1)) {
        reason = "검사 배치가 틀렸다: 체크포인트를 밟지 못했거나 오른쪽 문으로 나가지 못했다";
        return false;
    }
    FinishTransition(world);
    const loomzero::World::RespawnPoint& r = world.CurrentRespawn();
    if (world.CurrentRoomIndex() != 1 || r.room != 1 || r.checkpoint != -1 || r.x != player.body.x || r.feetY != Bottom(player.body) ||
        !world.CheckpointActive(0, 0)) {
        reason = "체크포인트 뒤에 문을 지났는데 다시 시작 자리가 들어온 자리가 아니거나 A 체크포인트가 꺼졌다";
        return false;
    }
    if (!StepUntilTransition(world, -1)) {
        reason = "검사 배치가 틀렸다: B 의 왼쪽 문으로 돌아가지 못했다";
        return false;
    }
    FinishTransition(world);
    if (world.CurrentRoomIndex() != 0 || r.room != 0 || r.checkpoint != -1 || r.x != player.body.x) {
        reason = "A 로 돌아왔는데 다시 시작 자리가 들어온 자리가 아니다";
        return false;
    }
    for (int t = 0; t < kTickLimit && r.checkpoint != 0; ++t) {
        world.Step(Hold(-1));
    }
    if (!RespawnAtCheckpoint(world, 0, 0, -1)) {
        reason = "문을 지난 뒤 다시 밟은 체크포인트가 다시 시작 자리(왼쪽을 보는 자리)가 되지 않았다";
        return false;
    }
    for (int t = 0; t < kTickLimit && player.deadTicks == 0; ++t) {
        world.Step(Hold(-1));
    }
    StepUntilRespawned(world, Hold(0));
    if (world.RetryCount() != 1 || !StandsAtCheckpoint(player, cp, -1)) {
        reason = "다시 밟은 체크포인트 자리에서 왼쪽을 보며 다시 시작하지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 문 전환이 시작된 틱에는 문 옆 체크포인트에 몸통이 겹쳐 있어도 밟지 않는다
bool RunCheckpointTransitionTest(std::string& reason) {
    loomzero::World world;
    if (!MakeRoomsWorld(world, CheckpointRooms("checkpoint = 18 6 1 3"), reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const loomzero::Checkpoint& cp = world.CurrentRoom().checkpoints.at(0);
    world.Step(Hold(0));
    PlacePlayer(world, kRightWallLeft - player.body.w, kFloorTop - player.body.h);
    world.Step(Hold(1));
    if (Phase(world) == loomzero::TransitionPhase::None || !OverlapsCheckpoint(player.body, cp)) {
        reason = "검사 배치가 틀렸다: 체크포인트에 겹친 채 문 전환이 시작되지 않았다";
        return false;
    }
    if (world.CurrentRespawn().checkpoint != -1 || world.CheckpointActive(0, 0)) {
        reason = "문 전환이 시작된 틱에 체크포인트를 밟았다";
        return false;
    }
    FinishTransition(world);
    if (world.CurrentRoomIndex() != 1 || world.CheckpointActive(0, 0) || world.CurrentRespawn().room != 1) {
        reason = "문 전환 중에 체크포인트가 켜졌거나 B 의 들어온 자리가 다시 시작 자리가 아니다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 바닥 줄 10칸이 가시이고 바로 왼쪽 바닥 위에 체크포인트가 있다
constexpr std::string_view kCheckpointSpikeRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.P................#\n"
    "##########^#########\n"
    "\n"
    "checkpoint = 7 6 3 3\n";

// 같은 틱에 체크포인트를 밟고 가시에 쓰러지면 그 체크포인트에서 다시 시작한다(체크포인트를 구덩이·가시보다 먼저 본다)
bool RunCheckpointSameTickSpikeTest(std::string& reason) {
    const NoHurtHitstop noHitstop;
    loomzero::World world;
    if (!MakeWorld(world, kCheckpointSpikeRoom, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const loomzero::Checkpoint& cp = world.CurrentRoom().checkpoints.at(0);
    const auto spikeLeft = static_cast<float>(10 * kTileSize);
    if (cp.SpotX() + player.body.w * 0.5f >= spikeLeft - 1.0f) {
        reason = "검사 배치가 틀렸다: 체크포인트 자리에 선 몸통이 가시에 닿는다";
        return false;
    }
    world.Step(Hold(0));
    // 몸통 가운데를 체크포인트 오른쪽 끝(가시 칸 왼쪽 끝)에 두어 두 칸에 걸쳐 내려앉게 한다
    world.TeleportPlayer(spikeLeft, kFloorTop - 0.5f - player.body.h * 0.5f);
    world.Step(Hold(0));
    if (player.deadTicks == 0) {
        reason = "검사 배치가 틀렸다: 가시에 쓰러지지 않았다";
        return false;
    }
    if (!RespawnAtCheckpoint(world, 0, 0, player.body.facing) || !world.CheckpointActive(0, 0)) {
        reason = "가시에 쓰러진 틱에 겹친 체크포인트를 밟지 않았다";
        return false;
    }
    StepUntilRespawned(world, Hold(0));
    if (!StandsAtCheckpoint(player, cp, world.CurrentRespawn().facing) || world.RetryCount() != 1) {
        reason = "같은 틱에 밟은 체크포인트에서 다시 시작하지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 다시 시작은 방을 처음 상태로 되돌린다: 잡몹을 모두 지우고(디버그로 띄운 것 포함) 스폰 지점에서 처음 상태로 다시 띄우며, 샷·적 탄·효과를 지운다
bool RunRespawnResetsRoomTest(std::string& reason) {
    const TuningGuard guard;
    loomzero::MutableTuning().hurtHitstopTicks = 0;
    // 자리 잡기 값: 다시 시작하기 직전까지 샷·적 탄·폭발이 남아 있게 짧게 잡는다
    loomzero::MutableTuning().respawnTicks = 2;
    ShooterOrder order;
    loomzero::World world;
    if (!LoadShooterModule(world, order, reason) || !world.LoadRoomText("test", kSpikeRoom, reason)) {
        return false;
    }
    const auto onlyMob = [&world]() -> const loomzero::Mob* {
        for (size_t i = 0; i < world.Mobs().Size(); ++i) {
            if (world.Mobs().IsLive(i)) {
                return &world.Mobs()[i];
            }
        }
        return nullptr;
    };
    const auto mobIndex = [&world]() {
        for (size_t i = 0; i < world.Mobs().Size(); ++i) {
            if (world.Mobs().IsLive(i)) {
                return i;
            }
        }
        return world.Mobs().Size();
    };
    if (LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: 잡몹이 하나 나오지 않았다";
        return false;
    }
    const loomzero::Body spawned = onlyMob()->body;
    world.Step(Hold(0));
    const int hp0 = onlyMob()->hp;
    // 잡몹을 걷게 하고 체력을 바꾼 뒤, 제자리에 머무는 적 탄을 쏘게 하고 디버그 잡몹을 하나 더 띄운다
    order.walk = 40.0f;  // 자리 잡기 값(px/s): 우리 안에서 조금 걸어 자리를 바꾼다
    for (int t = 0; t < kStayTicks / 4; ++t) {
        world.Step(Hold(0));
    }
    order.walk = 0.0f;
    world.SetMobHp(mobIndex(), hp0 + 3);
    order.velocity = {0.0f, 0.0f};
    FireStep(world, order);
    const float cageFloor = kFloorTop;
    if (!world.SpawnDebugMob("Walker", 6.5f * static_cast<float>(kTileSize), cageFloor) || LiveMobs(world) != 2 ||
        world.EnemyShots().size() != 1 || std::fabs(onlyMob()->body.x - spawned.x) < kEps) {
        reason = "검사 배치가 틀렸다: 잡몹이 걷지 않았거나 적 탄·디버그 잡몹이 나오지 않았다";
        return false;
    }
    // 가시 띠 오른쪽 바닥에서 샷을 쏘고 다음 틱에 가시 위에 내려선다
    PlacePlayer(world, 15.0f * static_cast<float>(kTileSize), kFloorTop - kTuning.playerHeight);
    world.Step(Hold(0));
    world.Step(PressShot(-1));
    const float spikeTop = framework::TileOrigin(world.CurrentRoom().height - 1, kTileSize);
    PlaceOverSpikeFloor(world, spikeTop - kTuning.playerHeight);
    world.Step(Hold(0));
    const loomzero::Player& player = world.PlayerState();
    world.Step(Hold(0));
    if (player.deadTicks != 1 || world.Shots().empty() || world.EnemyShots().empty() || world.Explosions().empty()) {
        reason = "검사 배치가 틀렸다: 가시에 쓰러지지 않았거나 다시 시작 직전에 샷·적 탄·폭발이 없다";
        return false;
    }
    world.Step(Hold(0));
    const loomzero::Mob* mob = onlyMob();
    if (player.deadTicks != 0 || LiveMobs(world) != 1 || mob == nullptr || mob->debug) {
        reason = "다시 시작했는데 잡몹이 스폰 지점의 하나만 남지 않았다";
        return false;
    }
    if (mob->body.x != spawned.x || mob->body.y != spawned.y || mob->body.facing != spawned.facing) {
        reason = "다시 띄운 잡몹이 처음 스폰된 자리·방향이 아니다";
        return false;
    }
    if (!world.Shots().empty() || !world.EnemyShots().empty() || !world.Explosions().empty() || !world.HitSparks().empty() ||
        world.RetryCount() != 1) {
        reason = "다시 시작했는데 샷·적 탄·효과가 남았거나 재도전 횟수가 1 이 아니다";
        return false;
    }
    world.Step(Hold(0));
    if (onlyMob() == nullptr || onlyMob()->hp != hp0) {
        reason = "다시 띄운 잡몹의 체력이 처음 체력이 아니다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

}  // namespace

void RunLoomZeroBossTests(int& passed, int& failed) {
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
    RunTest("LoomZero/checkpoint_step", RunCheckpointStepTest, passed, failed);
    RunTest("LoomZero/checkpoint_door_order", RunCheckpointDoorOrderTest, passed, failed);
    RunTest("LoomZero/checkpoint_transition", RunCheckpointTransitionTest, passed, failed);
    RunTest("LoomZero/checkpoint_same_tick_spike", RunCheckpointSameTickSpikeTest, passed, failed);
    RunTest("LoomZero/respawn_resets_room", RunRespawnResetsRoomTest, passed, failed);
}
