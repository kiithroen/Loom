// LoomZero 적 탄·피격 판정·포대 테스트: 적 탄과 지형·무적·우선순위·화면 밖 정리, 플레이어·잡몹 피격 슬라이스, 막기와 튕김, 포대 사격·시야·열림 애니메이션

#include "LoomZeroTestSupport.h"

using namespace loomzero_test;

namespace {

// 시트 JSON 셀 사용자 데이터로 frames 마다 hurtbox 이벤트를 다는 셀 목록(쉼표로 이은 셀들, 앞뒤 쉼표는 없다)
std::string HurtEventCels(const std::vector<int>& frames) {
    std::string out;
    for (const int f : frames) {
        out += std::string(out.empty() ? "" : ", ") + "{ \"frame\": " + std::to_string(f) + ", \"data\": \"hurtbox\" }";
    }
    return out;
}

// 시트 JSON meta.layers 맨 앞에 끼울, frames 마다 hurtbox 이벤트만 단 레이어(뒤에 쉼표가 붙는다). 이벤트는 모든 레이어의 셀에서 읽는다
std::string HurtEventLayer(const std::vector<int>& frames) {
    return "{ \"name\": \"hurtbox_events\", \"opacity\": 255, \"blendMode\": \"normal\", \"cels\": [" + HurtEventCels(frames) + "] }, ";
}

// 시트 파일 하나의 글자 바꾸기. from 은 그 파일에 한 번만 나와야 한다
struct SheetEdit {
    std::string file;
    std::string from;
    std::string to;
};

// world 가 읽은 실제 Walker 시트에 slice 를 hurtbox 슬라이스로 더하고 모든 프레임에 hurtbox 이벤트를 다는 고치기
std::vector<SheetEdit> WalkerHurtEdits(const loomzero::World& world, const HurtSlice& slice) {
    const framework::SpriteAnimSet* set = SheetNamed(world, "Walker");
    std::vector<int> frames;
    for (int f = 0; set != nullptr && f < static_cast<int>(set->frames.size()); ++f) {
        frames.push_back(f);
    }
    return {{"Walker.json", "\"slices\": [", "\"slices\": [" + HurtSliceJson(slice)},
            {"Walker.json", "\"layers\": [", "\"layers\": [" + HurtEventLayer(frames)}};
}

// world 가 읽은 Walker 시트에서 피벗 기준 사각형(왼쪽 끝 x 는 피벗에서 앞쪽으로, 아래 끝은 바닥에서 bottom 높이, 너비 w, 높이 h)을
// 캔버스 좌표 슬라이스로 옮긴다
HurtSlice WalkerSliceAt(const loomzero::World& world, int x, int bottom, int w, int h) {
    const framework::SpriteAnimSet* set = SheetNamed(world, "Walker");
    const int px = set != nullptr ? set->pivotX : 0;
    const int py = set != nullptr ? set->pivotY : 0;
    return {px + x, py - bottom - h, w, h};
}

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
    // 몸통 아래쪽 띠: 몸통 뒤 끝에서 가운데 조금 앞까지, 바닥에서 몇 px 높이. 플레이어 샷은 그 위를 지난다
    const int halfW = static_cast<int>(kTuning.mobWidth * 0.5f);
    const auto lowSlice = [halfW](const loomzero::World& w) { return WalkerSliceAt(w, -halfW, 0, halfW + 4, 6); };
    {
        loomzero::World world;
        if (!MakeSlashWorld(world, kShotRoom, reason, kFacingWalkerScript)) {
            return false;
        }
        const HurtSlice slice = lowSlice(world);
        if (!LoadEditedSheets(world, WalkerHurtEdits(world, slice), reason)) {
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
    // 베기가 몸통에만 닿는다: 상자를 시트 왼쪽 끝에 두면 플레이어(왼쪽) 쪽을 보는 잡몹은 그림이 뒤집혀 상자가 먼 쪽 끝에 온다.
    // 플레이어는 1타 베기 상자가 가장 멀리 닿는 끝(플레이어 시트에서 읽는다)이 몸통 앞끝과 피격 상자 앞끝 사이 가운데에 오게 세운다
    {
        loomzero::World world;
        if (!MakeSlashWorld(world, kShotRoom, reason, kFacingWalkerScript) ||
            !LoadEditedSheets(world, WalkerHurtEdits(world, WalkerSliceAt(world, -halfW, 0, 3, static_cast<int>(kTuning.mobHeight))), reason)) {
            return false;
        }
        if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
            reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 잡몹이 하나 나오지 않았다";
            return false;
        }
        world.Step(Hold(0));
        const loomzero::Mob& mob = *world.Mobs().begin();
        const framework::SpriteAnimSet* playerSet = SheetNamed(world, loomzero::kPlayerSheet);
        const int clip = playerSet != nullptr ? playerSet->FindClip("slash1") : -1;
        bool armed = false;
        int reach = 0;
        for (int f = clip >= 0 ? playerSet->clips[static_cast<size_t>(clip)].from : 0;
             clip >= 0 && f <= playerSet->clips[static_cast<size_t>(clip)].to; ++f) {
            framework::AnimRect r;
            if (framework::AnimBoxAt(*playerSet, playerSet->FindBox("attack"), f, false, false, r)) {
                reach = armed ? std::max(reach, r.x + r.w) : r.x + r.w;
                armed = true;
            }
        }
        const loomzero::HitBox farHurt = world.MobHurtBox(mob);
        if (!armed || !world.MobDrawnFlipped(mob) || world.PlayerState().body.facing != 1 || Left(farHurt) <= Left(mob.body)) {
            reason = "검사 배치가 틀렸다: 1타 베기 상자가 없거나 플레이어가 오른쪽을 보지 않거나 피격 상자가 몸통 먼 쪽에 있지 않다";
            return false;
        }
        world.TeleportPlayer((Left(mob.body) + Left(farHurt)) * 0.5f - static_cast<float>(reach), world.PlayerState().body.y);
        world.Step(Hold(0));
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
    if (!MakeSlashWorld(world, kSlashRoom, reason) || !LoadEditedSheets(world, WalkerHurtEdits(world, lowSlice(world)), reason)) {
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

}  // namespace

void RunLoomZeroEnemyTests(int& passed, int& failed) {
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
}
