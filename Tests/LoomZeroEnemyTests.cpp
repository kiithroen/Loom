// LoomZero 적 탄·피격 판정·포대·비행 잡몹·방패병 테스트: 적 탄과 지형·무적·우선순위·화면 밖 정리, 플레이어·잡몹 피격 슬라이스, 막기와 튕김,
// 포대 사격·시야·열림 애니메이션, 비행 물리와 WaitFlyTo, Flyer 행동·쓰러뜨리기·베기 높이, 앞쪽 막기(샷·베기·Guarded 이벤트),
// 방패병 방패 부수기·사격 틈·다시 시작·낭떠러지·돌아서기·막기 밀림(거리·벽·낭떠러지·등 뒤)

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


// --- 비행 잡몹 -------------------------------------------------------------------------------------------------

// 시험이 비행 시험 잡몹에 주는 명령과 스크립트가 알린 횟수. 월드보다 오래 살아야 한다
struct FlyOrder {
    bool on = true;         // 틱마다 SetFlying 에 넘긴다
    bool go = false;        // 참인 틱에 WaitFlyTo(target, speed)를 건다
    loom::Vec2 target{};
    double speed = 0.0;
    float walk = 0.0f;      // 틱마다 Walk 에 넘기는 속도(px/s, 바라보는 쪽 기준)
    bool cancel = false;    // 참이면 watch 가 비행 대기를 끊는다
    int arrived = 0;        // WaitFlyTo 가 돌아온 횟수
    int cancelled = 0;      // watch 가 끊은 횟수
};

// 비행 시험 잡몹. 틱마다 비행·걷기를 명령대로 정하고, 명령이 오면 WaitFlyTo 를 건 뒤 돌아오면 알린다(명령 한 번에 한 번). 명령이 끊으라고 하면 그만둔다.
// 체력은 시험 중 쓰러지지 않을 만큼 크게 잡은 자리 잡기 값이다
constexpr std::string_view kFlyTestScript = R"(
script Walker
{
    initial state Idle
    {
        enter
        {
            SetHp(100000);
            watch (FlyCancel())
            {
                while (true)
                {
                    wait until FlyGo();
                    WaitFlyTo(FlyTarget(), FlySpeed());
                    FlyArrived();
                    wait until !FlyGo();
                }
            }
            else
            {
                FlyCancelled();
            }
        }

        update
        {
            SetFlying(FlyOn());
            Walk(FlyWalk());
        }
    }
}
)";

// 비행 시험 잡몹이 방 가운데 높이 떠서 시작하는 방. 플레이어는 왼쪽 바닥에 선다
constexpr std::string_view kFlyRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.........w........#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.P................#\n"
    "####################\n";

constexpr float kCeilingBottom = 1.0f * kTileSize;
constexpr float kLeftWallRight = 1.0f * kTileSize;

// 실제 Player 스크립트에 비행 시험 잡몹을 붙여 kFlyRoom 에 띄우고 플레이어가 바닥에 설 때까지 돌린다
bool MakeFlyWorld(loomzero::World& world, FlyOrder& order, std::string& reason) {
    loom::Host& host = world.Host();
    host.Bind("FlyOn", [&order]() { return order.on; });
    host.Bind("FlyGo", [&order]() { return order.go; });
    host.Bind("FlyTarget", [&order]() { return order.target; });
    host.Bind("FlySpeed", [&order]() { return order.speed; });
    host.Bind("FlyWalk", [&order]() { return static_cast<double>(order.walk); });
    host.Bind("FlyCancel", [&order]() { return order.cancel; });
    host.Bind("FlyArrived", [&order]() { order.arrived++; });
    host.Bind("FlyCancelled", [&order]() { order.cancelled++; });
    if (!MakeSlashWorld(world, kFlyRoom, reason, kFlyTestScript)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 잡몹이 하나 나오지 않았다";
        return false;
    }
    // 잡몹 스크립트가 아직 한 번도 돌지 않았을 수 있으니 한 틱 더 돌려 비행 설정을 받게 한다
    world.Step(Hold(0));
    if ((*world.Mobs().begin()).flying != order.on) {
        reason = "검사 배치가 틀렸다: 시험 잡몹이 비행 명령을 받지 않았다";
        return false;
    }
    return true;
}

// 이번 틱에만 비행 이동을 명령하고 한 틱 돌린다
void FlyStep(loomzero::World& world, FlyOrder& order, loom::Vec2 target, double speed) {
    order.target = target;
    order.speed = speed;
    order.go = true;
    world.Step(Hold(0));
    order.go = false;
}

const loomzero::Mob& FirstMob(const loomzero::World& world) { return *world.Mobs().begin(); }

// 비행은 중력을 받지 않고(떠서 그대로 머문다), 걸어도 벽을 지나지 않고 벽 면에 멈춘다. 비행을 끄면 다시 떨어져 바닥에 선다
bool RunFlyingMobPhysicsTest(std::string& reason) {
    loomzero::World world;
    FlyOrder order;
    if (!MakeFlyWorld(world, order, reason)) {
        return false;
    }
    const loomzero::Mob& mob = FirstMob(world);
    const float y0 = mob.body.y;
    const float x0 = mob.body.x;
    if (!mob.flying || mob.body.grounded || Bottom(mob.body) >= kFloorTop) {
        reason = "검사 배치가 틀렸다: 시험 잡몹이 떠서 비행하고 있지 않다";
        return false;
    }
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
        if (mob.body.y != y0 || mob.body.x != x0 || mob.body.vy != 0.0f || mob.body.grounded) {
            reason = "비행 잡몹이 제자리에 머물지 않고 움직였다(중력을 받았다)";
            return false;
        }
    }
    // 바라보는 쪽(플레이어가 있는 왼쪽)으로 걸어 왼쪽 벽까지 간다. 한 틱 이동은 자리 잡기 값이다
    if (mob.body.facing != -1) {
        reason = "검사 배치가 틀렸다: 시험 잡몹이 왼쪽을 보지 않는다";
        return false;
    }
    order.walk = 2.5f * static_cast<float>(framework::kTickRate);
    bool reached = false;
    for (int t = 0; t < kTickLimit && !reached; ++t) {
        world.Step(Hold(0));
        if (Left(mob.body) < kLeftWallRight - kEps || mob.body.y != y0) {
            reason = "비행 잡몹이 벽을 지나갔거나 걷는 동안 높이가 바뀌었다";
            return false;
        }
        reached = std::fabs(Left(mob.body) - kLeftWallRight) <= kEps;
    }
    for (int t = 0; reached && t < kStayTicks; ++t) {
        world.Step(Hold(0));
        if (std::fabs(Left(mob.body) - kLeftWallRight) > kEps || mob.body.vx != 0.0f || mob.body.y != y0) {
            reason = "벽에 막힌 비행 잡몹이 벽 면에 머물지 않거나 막힌 축 속도가 0 이 아니다";
            return false;
        }
    }
    if (!reached) {
        reason = "비행 잡몹이 걸어서 벽 면에 닿지 않았다";
        return false;
    }
    order.walk = 0.0f;
    order.on = false;
    if (!StepUntilGrounded(world, Hold(0)) || mob.flying) {
        reason = "플레이어 착지 대기가 틀렸다";
        return false;
    }
    for (int t = 0; t < kTickLimit && !mob.body.grounded; ++t) {
        world.Step(Hold(0));
    }
    if (!mob.body.grounded || std::fabs(Bottom(mob.body) - kFloorTop) > kEps) {
        reason = "비행을 끈 잡몹이 떨어져 바닥에 서지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// WaitFlyTo 는 곧게 speed 로 날아 남은 거리가 한 틱 이동 이하인 틱에 목표 좌표에 정확히 놓고 끝난다. 지나치지 않고, 끝난 뒤 그 자리에 머문다.
// 이미 그 자리면 멈추지 않고 바로 끝난다
bool RunWaitFlyToArrivesTest(std::string& reason) {
    loomzero::World world;
    FlyOrder order;
    if (!MakeFlyWorld(world, order, reason)) {
        return false;
    }
    const loomzero::Mob& mob = FirstMob(world);
    // 목표 거리와 속도는 자리 잡기 값이다. 걸리는 틱 수(거리 / 한 틱 이동)가 정수에 가깝지 않게 고른다
    const float sx = mob.body.x;
    const float sy = mob.body.y;
    const loom::Vec2 target{sx + 37.3f, sy - 21.7f};
    const double speed = 50.0;
    const float tx = static_cast<float>(target.x);
    const float ty = static_cast<float>(target.y);
    const float step = PerTick(static_cast<float>(speed));
    const float dist = std::sqrt((tx - sx) * (tx - sx) + (ty - sy) * (ty - sy));
    const int expectedTicks = static_cast<int>(std::ceil(dist / step));
    if (std::fabs(dist / step - std::round(dist / step)) < 0.1f) {
        reason = "검사 배치가 틀렸다: 걸리는 틱 수가 정수에 너무 가깝다";
        return false;
    }
    FlyStep(world, order, target, speed);
    int ticks = 1;
    float prevRemaining = dist;
    while (mob.fly.active && ticks < kTickLimit) {
        const float remaining = std::sqrt((tx - mob.body.x) * (tx - mob.body.x) + (ty - mob.body.y) * (ty - mob.body.y));
        // 출발점에서 목표 쪽으로 곧게, 한 틱에 정확히 한 틱 이동만큼 다가간다(부동소수 오차만 허용)
        const float along = ((mob.body.x - sx) * (tx - sx) + (mob.body.y - sy) * (ty - sy)) / dist;
        if (std::fabs(prevRemaining - remaining - step) > 0.01f || along > dist || std::fabs(along + remaining - dist) > 0.01f) {
            reason = "비행 중 " + std::to_string(ticks) + " 틱에 곧게 한 틱 이동만큼 다가가지 않았거나 목표를 지나쳤다";
            return false;
        }
        prevRemaining = remaining;
        world.Step(Hold(0));
        ticks++;
    }
    if (ticks != expectedTicks || mob.body.x != tx || mob.body.y != ty || mob.body.vx != 0.0f || mob.body.vy != 0.0f) {
        reason = "WaitFlyTo 가 " + std::to_string(ticks) + " 틱 만에 끝났거나(기대 " + std::to_string(expectedTicks) +
                 ") 목표 좌표에 정확히 놓이지 않았거나 속도가 남았다";
        return false;
    }
    // 물리 단계가 이동을 끝낸 틱의 다음 스크립트 단계에서 대기가 돌아온다
    if (order.arrived != 0) {
        reason = "도착한 물리 단계보다 먼저 대기가 돌아왔다";
        return false;
    }
    world.Step(Hold(0));
    if (order.arrived != 1) {
        reason = "도착한 다음 틱에 WaitFlyTo 가 돌아오지 않았다";
        return false;
    }
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
        if (mob.body.x != tx || mob.body.y != ty) {
            reason = "도착한 비행 잡몹이 그 자리에 머물지 않았다";
            return false;
        }
    }
    FlyStep(world, order, target, speed);
    if (order.arrived != 2 || mob.fly.active || mob.body.x != tx || mob.body.y != ty) {
        reason = "이미 그 자리인데 WaitFlyTo 가 같은 틱에 끝나지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 지형이 앞길을 막으면 WaitFlyTo 는 막힌 틱에 끝나고 속도를 0 으로 둔다. 벽, 천장(가로로는 더 갈 수 있어도), 바닥 모두 같다.
// 대기가 끊기면 이동을 버리고 속도를 0 으로 두어 그 자리에 멈춘다
bool RunWaitFlyToBlockedTest(std::string& reason) {
    struct Case {
        const char* what;
        float dx;  // 출발점에서 목표까지(자리 잡기 값). 목표는 지형 너머다
        float dy;
    };
    const Case cases[] = {{"오른쪽 벽", 400.0f, 0.0f}, {"천장", -60.0f, -120.0f}, {"바닥", 30.0f, 200.0f}};
    const double speed = 120.0;  // 자리 잡기 값
    for (const Case& c : cases) {
        loomzero::World world;
        FlyOrder order;
        if (!MakeFlyWorld(world, order, reason)) {
            return false;
        }
        const loomzero::Mob& mob = FirstMob(world);
        FlyStep(world, order, {mob.body.x + c.dx, mob.body.y + c.dy}, speed);
        int contact = -1;  // 몸통이 지형 면에 처음 닿은 틱
        int ended = -1;    // 물리 단계가 이동을 끝낸 틱
        for (int t = 1; t < kTickLimit && order.arrived == 0; ++t) {
            if (Right(mob.body) > kRightWallLeft + kEps || Top(mob.body) < kCeilingBottom - kEps || Bottom(mob.body) > kFloorTop + kEps) {
                reason = std::string(c.what) + ": 비행 잡몹이 지형을 지나갔다";
                return false;
            }
            const bool touching = std::fabs(Right(mob.body) - kRightWallLeft) <= kEps || std::fabs(Top(mob.body) - kCeilingBottom) <= kEps ||
                                  std::fabs(Bottom(mob.body) - kFloorTop) <= kEps;
            if (touching && contact < 0) {
                contact = t;
            }
            if (!mob.fly.active && ended < 0) {
                ended = t;
                if (mob.body.vx != 0.0f || mob.body.vy != 0.0f) {
                    reason = std::string(c.what) + ": 막혀 끝난 비행의 속도가 0 이 아니다";
                    return false;
                }
            }
            world.Step(Hold(0));
        }
        // 면에 정확히 닿는 틱에는 막히지 않을 수 있어 다음 틱(더 갈 수 없는 틱)까지 허용한다. 대기는 끝난 다음 틱에 돌아온다
        if (contact < 0 || ended < contact || ended > contact + 1 || order.arrived != 1) {
            reason = std::string(c.what) + ": 막힌 틱에 WaitFlyTo 가 끝나지 않았다(닿은 틱 " + std::to_string(contact) + ", 끝난 틱 " +
                     std::to_string(ended) + ")";
            return false;
        }
        const float x = mob.body.x;
        const float y = mob.body.y;
        for (int t = 0; t < kStayTicks; ++t) {
            world.Step(Hold(0));
            if (mob.body.x != x || mob.body.y != y) {
                reason = std::string(c.what) + ": 막혀 끝난 비행 잡몹이 면을 따라 미끄러지거나 움직였다";
                return false;
            }
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    // 대기 끊기
    loomzero::World world;
    FlyOrder order;
    if (!MakeFlyWorld(world, order, reason)) {
        return false;
    }
    const loomzero::Mob& mob = FirstMob(world);
    FlyStep(world, order, {mob.body.x + 120.0f, mob.body.y}, 30.0);
    for (int t = 0; t < 10; ++t) {
        world.Step(Hold(0));
    }
    if (!mob.fly.active || mob.body.vx <= 0.0f) {
        reason = "검사 배치가 틀렸다: 비행 이동이 진행 중이 아니다";
        return false;
    }
    order.cancel = true;
    world.Step(Hold(0));
    if (order.cancelled != 1 || order.arrived != 0 || mob.fly.active || mob.body.vx != 0.0f || mob.body.vy != 0.0f) {
        reason = "끊긴 WaitFlyTo 가 이동을 버리고 속도를 0 으로 두지 않았다";
        return false;
    }
    const float x = mob.body.x;
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
        if (mob.body.x != x) {
            reason = "끊긴 비행 잡몹이 계속 움직였다";
            return false;
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 비행이 꺼진 잡몹이 WaitFlyTo 를 부르면 런타임 오류이고 움직이지 않는다
bool RunWaitFlyToNeedsFlyingTest(std::string& reason) {
    loomzero::World world;
    FlyOrder order;
    order.on = false;
    if (!MakeFlyWorld(world, order, reason)) {
        return false;
    }
    const loomzero::Mob& mob = FirstMob(world);
    for (int t = 0; t < kTickLimit && !mob.body.grounded; ++t) {
        world.Step(Hold(0));
    }
    if (mob.flying || !mob.body.grounded || !world.RuntimeErrors().empty()) {
        reason = "검사 배치가 틀렸다: 비행을 끈 잡몹이 바닥에 서지 않았다";
        return false;
    }
    const float x = mob.body.x;
    const float y = mob.body.y;
    FlyStep(world, order, {x + 40.0f, y - 40.0f}, 60.0);
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
    }
    const auto& errors = world.RuntimeErrors();
    const bool reported = std::any_of(errors.begin(), errors.end(), [](const loom::Diagnostic& d) {
        return d.message.find("WaitFlyTo") != std::string::npos;
    });
    if (!reported || mob.fly.active || mob.body.x != x || mob.body.y != y || order.arrived != 0) {
        reason = "비행이 꺼진 잡몹의 WaitFlyTo 가 런타임 오류가 되지 않았거나 잡몹이 움직였다";
        return false;
    }
    return true;
}

// 실제 Flyer 시험 방. 천장이 높아 Flyer 가 머무는 높이를 천장이 막지 않는다(점프 베기가 못 닿을 만큼 높게 머물면 시험이 잡는다).
// Flyer 스폰 칸은 바닥 한 칸 위(서서 쏜 버스터 높이)이고 플레이어는 왼쪽 끝에 선다
constexpr std::string_view kFlyerRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#................f.#\n"
    "#.P................#\n"
    "####################\n";
constexpr int kFlyerTx = 17;
constexpr int kFlyerTy = 9;
constexpr float kFlyerFloorTop = 11.0f * kTileSize;
// 덤비게 할 때 플레이어 몸통 왼쪽 끝을 둘 칸. Flyer 가 플레이어 양쪽 위로 오갈 자리가 트여 있다(자리 잡기 값)
constexpr int kFlyerNearTx = 12;

// Scripts/Enemies/<script>.loom 의 'const <형> name = <수>;' 값. 시험이 스크립트 상수를 옮겨 적지 않고 원본에서 읽는다. 못 찾으면 NaN 이다.
// 초 리터럴(수 뒤에 s)이면 seconds 가 참이고 value 는 초다
struct ScriptNumber {
    float value = std::nanf("");
    bool seconds = false;
};
ScriptNumber EnemyNumber(std::string_view script, std::string_view name) {
    std::ifstream file(fs::path(LOOM_LOOMZERO_DIR) / "Scripts" / "Enemies" / (std::string(script) + ".loom"), std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    for (const char* type : {"float", "int"}) {
        const std::string key = "const " + std::string(type) + " " + std::string(name) + " = ";
        const size_t at = text.find(key);
        if (at != std::string::npos) {
            char* end = nullptr;
            ScriptNumber n;
            n.value = std::strtof(text.c_str() + at + key.size(), &end);
            n.seconds = end != nullptr && *end == 's';
            return n;
        }
    }
    return {};
}
float EnemyConst(std::string_view script, std::string_view name) { return EnemyNumber(script, name).value; }
// 틱 수 상수. 초 리터럴이면 가장 가까운 틱 수로 바꾼다. 못 찾으면 -1
int EnemyTicks(std::string_view script, std::string_view name) {
    const ScriptNumber n = EnemyNumber(script, name);
    if (std::isnan(n.value)) {
        return -1;
    }
    return n.seconds ? framework::SecondsToTicks(n.value) : static_cast<int>(n.value);
}
float FlyerConst(std::string_view name) { return EnemyConst("Flyer", name); }

// 실제 스크립트·시트로 kFlyerRoom 에 띄우고 Flyer 하나가 나와 비행을 켤 때까지 돌린다. 플레이어는 맞아도 체력이 줄지 않는다(godMode)
bool MakeFlyerWorld(loomzero::World& world, std::string& reason, bool god = true) {
    if (!MakeWorld(world, kFlyerRoom, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1 || world.MobScript(FirstMob(world)) != "Flyer" || !FirstMob(world).flying) {
        reason = "검사 배치가 틀렸다: Flyer 가 하나 나와 비행하고 있지 않다";
        return false;
    }
    world.MutablePractice().godMode = god;
    return true;
}

// 플레이어를 kFlyerNearTx 바닥에 세운다
void PlacePlayerNearFlyer(loomzero::World& world) { PlacePlayer(world, static_cast<float>(kFlyerNearTx * kTileSize), kFlyerFloorTop - kTuning.playerHeight); }

float Dist(float ax, float ay, float bx, float by) { return std::sqrt((ax - bx) * (ax - bx) + (ay - by) * (ay - by)); }

// Flyer 는 멀리 있거나 가린 플레이어에게는 스폰 자리 위아래로 떠다니기만 하고, 가까이 오면 플레이어 머리 위 비스듬한 자리로 날아가
// 플레이어를 겨냥해 쏘기를 양쪽을 바꿔 가며 되풀이한다. 베어지지 않는 탄을 섞고, 플레이어가 멀어지면 스폰 자리로 돌아간다
bool RunFlyerHoversAndShootsTest(std::string& reason) {
    loomzero::World world;
    if (!MakeFlyerWorld(world, reason)) {
        return false;
    }
    const float range = FlyerConst("RANGE");
    const float leash = FlyerConst("LEASH");
    const float bob = FlyerConst("BOB");
    if (!(range > 0.0f && leash > range && bob >= 0.0f)) {
        reason = "Flyer.loom 에서 RANGE·LEASH·BOB 을 읽지 못했다";
        return false;
    }
    const loomzero::Mob& flyer = FirstMob(world);
    const loomzero::Body& pb = world.PlayerState().body;
    const float homeX = framework::TileCenter(kFlyerTx, kTileSize);
    const float homeY = framework::TileOrigin(kFlyerTy + 1, kTileSize) - flyer.body.h * 0.5f;
    if (Dist(pb.x, pb.y, homeX, homeY) <= leash) {
        reason = "검사 배치가 틀렸다: 시작 자리의 플레이어가 LEASH 안이다";
        return false;
    }
    auto nearHome = [&]() { return std::fabs(flyer.body.x - homeX) <= kEps && std::fabs(flyer.body.y - homeY) <= bob + kEps; };
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
        if (!world.EnemyShots().empty() || !nearHome()) {
            reason = "멀리 있는 플레이어에게 Flyer 가 쏘았거나 스폰 자리 근처에서 떠다니지 않았다";
            return false;
        }
    }
    PlacePlayerNearFlyer(world);
    if (Dist(pb.x, pb.y, homeX, homeY) >= range) {
        reason = "검사 배치가 틀렸다: 다가간 자리가 RANGE 밖이다";
        return false;
    }
    // 쏜 틱마다 Flyer·플레이어 자리와 새 탄. 탄 수는 자리 잡기 값이다
    constexpr int kShots = 6;
    int lastSide = 0;
    bool sawNormal = false;
    bool sawHard = false;
    int fired = 0;
    for (int t = 0; t < kTickLimit * 2 && fired < kShots; ++t) {
        const size_t before = world.EnemyShots().size();
        world.Step(Hold(0));
        if (world.EnemyShots().size() <= before) {
            continue;
        }
        fired++;
        const loomzero::EnemyShot& shot = world.EnemyShots().back();
        const float dx = pb.x - flyer.body.x;
        const float dy = pb.y - flyer.body.y;
        const int side = flyer.body.x > pb.x ? 1 : -1;
        if (Bottom(flyer.body) >= Top(pb) || std::fabs(dx) < (pb.w + flyer.body.w) * 0.5f) {
            reason = std::to_string(fired) + " 번째 탄: Flyer 가 플레이어 머리 위 비스듬한 자리에서 쏘지 않았다";
            return false;
        }
        const float speed = std::sqrt(shot.vx * shot.vx + shot.vy * shot.vy);
        const float len = std::sqrt(dx * dx + dy * dy);
        if (speed <= 0.0f || (shot.vx * dx + shot.vy * dy) / (speed * len) < 0.9999f) {
            reason = std::to_string(fired) + " 번째 탄이 플레이어를 겨냥하지 않는다";
            return false;
        }
        if (side == lastSide) {
            reason = std::to_string(fired) + " 번째 탄: 쏜 뒤 플레이어 반대쪽으로 자리를 옮기지 않았다";
            return false;
        }
        lastSide = side;
        sawNormal = sawNormal || shot.kind == loomzero::ShotKind::Normal;
        sawHard = sawHard || shot.kind == loomzero::ShotKind::Hard;
    }
    if (fired < kShots || !sawNormal || !sawHard) {
        reason = "Flyer 가 되풀이해 쏘지 않았거나 일반 탄과 베어지지 않는 탄을 섞지 않았다";
        return false;
    }
    PlacePlayer(world, framework::TileOrigin(2, kTileSize), kFlyerFloorTop - kTuning.playerHeight);
    if (Dist(pb.x, pb.y, homeX, homeY) <= leash) {
        reason = "검사 배치가 틀렸다: 물러난 자리가 LEASH 안이다";
        return false;
    }
    for (int t = 0; t < kTickLimit && (!nearHome() || !world.EnemyShots().empty()); ++t) {
        world.Step(Hold(0));
    }
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
        if (!world.EnemyShots().empty() || !nearHome()) {
            reason = "플레이어가 멀어졌는데 Flyer 가 스폰 자리로 돌아가 떠다니지 않았다";
            return false;
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// Flyer 는 일반 샷 몇 발에 쓰러지고(체력 / 샷 피해), 몸통에 닿으면 접촉 피해를 준다
bool RunFlyerShotDownTest(std::string& reason) {
    {
        loomzero::World world;
        if (!MakeFlyerWorld(world, reason)) {
            return false;
        }
        const int hp = FirstMob(world).hp;
        const int expected = (hp + kTuning.shotDamage - 1) / kTuning.shotDamage;
        if (hp <= 0 || kTuning.shotDamage <= 0 || world.PlayerState().body.facing != 1) {
            reason = "검사 배치가 틀렸다: Flyer 체력이 없거나 플레이어가 오른쪽을 보지 않는다";
            return false;
        }
        int shots = 0;
        for (; shots < expected + 1 && LiveMobs(world) == 1; ++shots) {
            world.Step(PressShot());
            for (int t = 0; t < kTickLimit && !world.Shots().empty(); ++t) {
                world.Step(Hold(0));
            }
        }
        if (LiveMobs(world) != 0 || shots != expected) {
            reason = "Flyer 가 샷 " + std::to_string(expected) + " 발에 쓰러지지 않았다(" + std::to_string(shots) + " 발)";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    loomzero::World world;
    if (!MakeFlyerWorld(world, reason, false)) {
        return false;
    }
    const int damage = FirstMob(world).contactDamage;
    OverlapPlayerWithMob(world);
    world.Step(Hold(0));
    if (damage <= 0 || world.PlayerState().hp != kTuning.playerMaxHp - damage) {
        reason = "Flyer 몸통에 닿았는데 접촉 피해를 받지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 플레이어 시트 attack 상자를 프레임 frame 에서 몸통 b 에 둔 월드 사각형. 꺼진 프레임이면 false
bool AttackBoxAt(const framework::SpriteAnimSet& set, int frame, const loomzero::Body& b, bool flip, loomzero::HitBox& out) {
    framework::AnimRect r;
    if (!framework::AnimBoxAt(set, set.FindBox("attack"), frame, flip, false, r)) {
        return false;
    }
    out = {b.x + static_cast<float>(r.x) + static_cast<float>(r.w) * 0.5f, Bottom(b) + static_cast<float>(r.y) + static_cast<float>(r.h) * 0.5f,
           static_cast<float>(r.w), static_cast<float>(r.h)};
    return true;
}

// 머무는 자리의 Flyer 에게 땅에서 베는 상자(서서·대시 베기의 모든 프레임, 어느 쪽을 보든)는 닿지 않고, 끝까지 누른 점프 꼭대기의
// 공중 베기 상자는 닿는다. 실제 시트 상자와 실제 스크립트가 머무는 자리로 재고, 실제로 서서 베어도 체력이 그대로이며 점프해 베면 준다
bool RunFlyerSlashReachTest(std::string& reason) {
    loomzero::World world;
    if (!MakeFlyerWorld(world, reason)) {
        return false;
    }
    const loomzero::Mob& flyer = FirstMob(world);
    const loomzero::Player& player = world.PlayerState();
    const framework::SpriteAnimSet* set = SheetNamed(world, loomzero::kPlayerSheet);
    if (set == nullptr || set->FindBox("attack") < 0) {
        reason = "플레이어 시트에 attack 상자가 없다";
        return false;
    }
    // 머무는 자리에 닿아 겨누기 시작하는 틱(aim 태그로 바뀐 틱)까지 돌린다
    auto stepUntilAim = [&]() {
        bool aiming = flyer.anim.animator.Current() == "aim";
        for (int t = 0; t < kTickLimit; ++t) {
            world.Step(Hold(0));
            const bool now = flyer.anim.animator.Current() == "aim";
            if (now && !aiming) {
                return true;
            }
            aiming = now;
        }
        return false;
    };
    PlacePlayerNearFlyer(world);
    if (!stepUntilAim() || !player.body.grounded) {
        reason = "Flyer 가 머무는 자리에서 겨누지 않았거나 플레이어가 서 있지 않다";
        return false;
    }
    const loomzero::HitBox hover = world.MobHurtBox(flyer);
    // 땅 베기 태그의 모든 프레임 상자(양쪽)는 머무는 Flyer 에 닿지 않는다
    int groundBoxes = 0;
    for (const char* tag : {"slash1", "slash2", "slash3", "dashslash"}) {
        const int clip = set->FindClip(tag);
        if (clip < 0) {
            reason = std::string("플레이어 시트에 ") + tag + " 태그가 없다";
            return false;
        }
        for (int f = set->clips[static_cast<size_t>(clip)].from; f <= set->clips[static_cast<size_t>(clip)].to; ++f) {
            for (const bool flip : {false, true}) {
                loomzero::HitBox box;
                if (AttackBoxAt(*set, f, player.body, flip, box)) {
                    groundBoxes++;
                    if (loomzero::BoxesOverlap(box, hover)) {
                        reason = std::string(tag) + " 의 프레임 " + std::to_string(f) + " 상자가 머무는 Flyer 에 닿는다";
                        return false;
                    }
                }
            }
        }
    }
    // 끝까지 누른 점프의 꼭대기(틱 적분 오차만큼 낮춰 잡는다)에서 Flyer 쪽을 본 공중 베기 상자 중 하나는 닿는다
    loomzero::Body apex = player.body;
    apex.y -= FullJumpRise() - PerTick(kTuning.jumpSpeed);
    const bool flyerLeft = flyer.body.x < player.body.x;
    bool airReach = false;
    const int air = set->FindClip("airslash");
    for (int f = air < 0 ? 1 : set->clips[static_cast<size_t>(air)].from; air >= 0 && f <= set->clips[static_cast<size_t>(air)].to; ++f) {
        loomzero::HitBox box;
        airReach = airReach || (AttackBoxAt(*set, f, apex, flyerLeft, box) && loomzero::BoxesOverlap(box, hover));
    }
    if (groundBoxes == 0 || !airReach) {
        reason = "땅 베기 상자가 없거나 점프 꼭대기의 공중 베기 상자가 머무는 Flyer 에 닿지 않는다";
        return false;
    }
    // 실제로 Flyer 쪽을 보고 서서 연달아 벤다. 누르는 간격은 자리 잡기 값이다
    const int hp = flyer.hp;
    world.Step(Hold(flyerLeft ? -1 : 1));
    int boxTicks = 0;
    for (int t = 0; t < 90; ++t) {
        world.Step(t % 8 == 0 ? PressAttack() : Hold(0));
        loomzero::HitBox box;
        if (world.PlayerAttackBox(box)) {
            boxTicks++;
            if (loomzero::BoxesOverlap(box, world.MobHurtBox(flyer))) {
                reason = "서서 벤 상자가 Flyer 에 닿았다";
                return false;
            }
        }
        if (!player.body.grounded || LiveMobs(world) != 1 || flyer.hp != hp) {
            reason = "서서 베는 동안 플레이어가 떴거나 Flyer 체력이 줄었다";
            return false;
        }
    }
    for (int t = 0; t < kTickLimit && world.IsSwinging(); ++t) {
        world.Step(Hold(0));
    }
    if (boxTicks == 0) {
        reason = "검사 배치가 틀렸다: 서서 베는 동안 공격 상자가 켜지지 않았다";
        return false;
    }
    // 다음 머무는 자리에서 겨누기 시작하면 그쪽을 보고 끝까지 눌러 뛰어 꼭대기에서 벤다
    if (!stepUntilAim()) {
        reason = "Flyer 가 다음 자리에서 겨누지 않았다";
        return false;
    }
    world.Step(Hold(flyer.body.x < player.body.x ? -1 : 1));
    world.Step(PressJump());
    for (int t = 0; t < kTickLimit && player.body.vy < 0.0f; ++t) {
        world.Step(Hold(0, true));
    }
    loomzero::Input slash = PressAttack();
    slash.jumpHeld = true;
    world.Step(slash);
    for (int t = 0; t < kTickLimit && world.IsSwinging() && LiveMobs(world) == 1 && flyer.hp == hp; ++t) {
        world.Step(Hold(0, true));
    }
    if (LiveMobs(world) == 1 && flyer.hp == hp) {
        reason = "점프 꼭대기에서 벤 공중 베기가 Flyer 에 닿지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// --- 앞쪽 막기(GuardSide.Front)와 방패병 ------------------------------------------------------------------------

// 시험이 정하는 앞쪽 막기 잡몹(kFrontGuardScript)의 막기·보는 쪽과, 그 잡몹들이 받은 Guarded 이벤트 kind 를 받은 순서대로 적은 기록
struct FrontGuardOrder {
    bool on = true;
    int facing = -1;
    std::vector<int64_t> guarded;
};

// Walker 자리에 띄우는 앞쪽 막기 잡몹. 틱마다 FrontGuardOrder 대로 막기를 켜고 끄고 보는 쪽을 맞추며, Guarded 를 받으면 kind 를 적는다.
// 체력은 시험 중 쓰러지지 않을 만큼 크게 잡은 자리 잡기 값이다
constexpr std::string_view kFrontGuardScript = R"(
script Walker
{
    on Guarded(int kind)
    {
        ReportGuarded(kind);
    }

    initial state Idle
    {
        enter
        {
            SetHp(100000);
            SetGuardSide(GuardSide.Front);
        }

        update
        {
            SetGuard(OrderGuard());
            if (self.Facing != OrderFacing())
            {
                Turn();
            }
        }
    }
}
)";

// 앞쪽 막기 시험 방. 바닥 잡몹이 튕긴 샷(뒤쪽 위로 45도)이 원웨이 발판 위 잡몹을 지난다(포대 튕김 시험과 같은 배치)
constexpr std::string_view kFrontDeflectRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.........w........#\n"
    "#.........=........#\n"
    "#..................#\n"
    "#.P..........w.....#\n"
    "####################\n";

// 실제 Player 스크립트에 kFrontGuardScript 를 Walker 로 붙인 모듈로 room 과 시트를 띄우고, 플레이어가 바닥에 선 뒤 잡몹이 막기와 보는 쪽을
// 맞추게 한 틱 더 둔다
bool MakeFrontGuardWorld(loomzero::World& world, FrontGuardOrder& order, std::string_view room, std::string& reason) {
    std::ifstream file(fs::path(LOOM_LOOMZERO_DIR) / "Scripts" / "Player" / "Player.loom", std::ios::binary);
    if (!file) {
        reason = "Player.loom 을 열지 못했다";
        return false;
    }
    std::string module((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    module += kFrontGuardScript;
    module += kDummyTurretScript;
    module += kDummyFlyerScript;
    module += kDummyShieldGuardScript;
    module += kDummyWallCannonScript;
    module += kDummyBossScript;
    module += kDummyPracticeScript;
    module += DummyGimmickScripts();
    loom::Host& host = world.Host();
    host.Bind("OrderGuard", [&order]() { return order.on; });
    host.Bind("OrderFacing", [&order]() { return static_cast<int64_t>(order.facing); });
    host.Bind("ReportGuarded(kind)", [&order](int64_t kind) { order.guarded.push_back(kind); });
    std::string err;
    if (!world.LoadSource(module, err) || !world.LoadRoomText("test", room, err) || !world.LoadSprites(LoomZeroAssets(), err)) {
        reason = err;
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0))) {
        reason = "검사 배치가 틀렸다: 플레이어가 바닥에 서지 않았다";
        return false;
    }
    world.Step(Hold(0));
    return true;
}

constexpr int64_t StrikeValue(loomzero::StrikeKind kind) { return static_cast<int64_t>(kind); }

// charged 인 플레이어 샷이 처음 튕긴 틱까지 손을 놓고 돌린다. 그 틱에 막은 잡몹 guard 는 체력·피격 번쩍임이 그대로이고 막기 번쩍임이 막 켜졌으며,
// 방패 면(보는 쪽 피격 판정 끝)에 튕김 불꽃 하나와 튕김 소리 하나가 났고, 샷은 뒤쪽 위로 날아가야 한다
bool StepUntilFrontDeflect(loomzero::World& world, const loomzero::Mob& guard, bool charged, std::string& reason) {
    const int hp = guard.hp;
    for (int t = 0; t < kTickLimit; ++t) {
        const std::vector<loomzero::Sfx> sfx = StepSfx(world, Hold(0));
        const auto shot = std::find_if(world.Shots().begin(), world.Shots().end(),
                                       [charged](const loomzero::Shot& s) { return s.deflected && s.charged == charged; });
        if (shot == world.Shots().end()) {
            continue;
        }
        const std::vector<loomzero::HitSpark> sparks = NewSparks(world, loomzero::HitSparkKind::Deflect);
        const loomzero::HitBox hurt = world.MobHurtBox(guard);
        const float face = guard.body.facing > 0 ? Right(hurt) : Left(hurt);
        if (sparks.size() != 1 || std::fabs(sparks[0].x - face) > kEps || CountSfx(sfx, loomzero::Sfx::Deflect) != 1) {
            reason = std::string(charged ? "차지샷" : "일반 샷") + "이 튕긴 틱에 방패 면에 튕김 불꽃·소리가 하나씩 나지 않았다: " + SfxList(sfx);
            return false;
        }
        if (guard.hp != hp || guard.flashTicks != 0 || guard.guardFlashTicks != kTuning.guardFlashTicks || shot->vx * guard.body.facing <= 0.0f ||
            shot->vy >= 0.0f) {
            reason = std::string(charged ? "차지샷" : "일반 샷") + "이 피해 없이 막기 번쩍임과 함께 뒤쪽 위로 튕기지 않았다";
            return false;
        }
        return true;
    }
    reason = std::string(charged ? "차지샷" : "일반 샷") + "이 앞쪽 막기에 튕기지 않았다";
    return false;
}

// 화면의 플레이어 샷이 모두 사라질 때까지 돌린다. 샷이 몸통 other 를 지나갔으면 crossed 를 켠다
bool StepUntilShotsGone(loomzero::World& world, const loomzero::Body& other, bool& crossed) {
    for (int t = 0; t < kTickLimit && !world.Shots().empty(); ++t) {
        world.Step(Hold(0));
        for (const loomzero::Shot& s : world.Shots()) {
            crossed = crossed || framework::CircleBoxOverlap(s, other);
        }
    }
    return world.Shots().empty();
}

// 앞쪽 막기는 보는 쪽에서 온 일반 샷·차지샷을 피해 없이 튕기고, 튕길 때마다 Guarded(Shot·ChargedShot)를 한 번씩 받는다.
// 튕긴 샷은 길에 있는 다른 잡몹(그 샷을 등 뒤에서 맞을 쪽을 본다)을 지나가도 맞히지 않고 Guarded 도 더 보내지 않는다
bool RunFrontGuardDeflectsShotsTest(std::string& reason) {
    loomzero::World world;
    FrontGuardOrder order;
    if (!MakeFrontGuardWorld(world, order, kFrontDeflectRoom, reason)) {
        return false;
    }
    // 스폰 순서는 방 텍스트 위 줄부터다. 둘째가 바닥 잡몹이다
    auto it = world.Mobs().begin();
    const loomzero::Mob& upper = *it;
    const loomzero::Mob& guard = *++it;
    if (LiveMobs(world) != 2 || world.PlayerState().body.facing != 1 || !guard.guarded || guard.guardSide != loomzero::GuardSide::Front ||
        guard.body.facing != -1 || upper.body.facing != -1) {
        reason = "검사 배치가 틀렸다: 앞쪽 막기 잡몹 둘이 플레이어 쪽을 보고 막고 있지 않다";
        return false;
    }
    const int hp0 = guard.hp;
    const int upperHp0 = upper.hp;
    bool crossedUpper = false;
    world.Step(PressShot());
    if (!StepUntilFrontDeflect(world, guard, false, reason) || !StepUntilShotsGone(world, upper.body, crossedUpper)) {
        return false;
    }
    if (order.guarded != std::vector<int64_t>{StrikeValue(loomzero::StrikeKind::Shot)}) {
        reason = "튕긴 일반 샷 하나에 Guarded(Shot)가 한 번 가지 않았다(" + std::to_string(order.guarded.size()) + " 번)";
        return false;
    }
    // 차지샷. 모으기 시작하는 틱에 나간 일반 샷이 먼저 튕긴다
    world.Step(PressShot());
    for (int t = 0; t < kTickLimit && world.PlayerState().charge < 2; ++t) {
        world.Step(HoldShot());
    }
    world.Step(Hold(0));
    if (ChargedShots(world) != 1) {
        reason = "다 모은 뒤 뗐는데 차지샷이 나가지 않았다";
        return false;
    }
    if (!StepUntilFrontDeflect(world, guard, true, reason) || !StepUntilShotsGone(world, upper.body, crossedUpper)) {
        return false;
    }
    if (!crossedUpper) {
        reason = "검사가 의미 없다: 튕긴 샷이 위쪽 잡몹을 지나지 않았다";
        return false;
    }
    world.Step(Hold(0));
    const std::vector<int64_t> expected = {StrikeValue(loomzero::StrikeKind::Shot), StrikeValue(loomzero::StrikeKind::Shot),
                                           StrikeValue(loomzero::StrikeKind::ChargedShot)};
    if (order.guarded != expected) {
        reason = "튕긴 샷마다 Guarded 가 한 번씩, 샷 종류대로 가지 않았다(" + std::to_string(order.guarded.size()) + " 번)";
        return false;
    }
    if (guard.hp != hp0 || upper.hp != upperHp0) {
        reason = "튕긴 샷이 잡몹을 맞혔다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 앞쪽 막기 시험 방. 플레이어 오른쪽 바닥에 잡몹 하나가 선다
constexpr std::string_view kFrontGuardRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.P..........w.....#\n"
    "####################\n";

// 앞쪽 막기를 등지고 온 일반 샷·차지샷과, 막기를 끈 잡몹의 앞에서 온 샷은 피해를 주고 Guarded 를 보내지 않는다
bool RunFrontGuardBackShotTest(std::string& reason) {
    loomzero::World world;
    FrontGuardOrder order;
    if (!MakeFrontGuardWorld(world, order, kFrontGuardRoom, reason)) {
        return false;
    }
    const loomzero::Mob& guard = FirstMob(world);
    order.facing = 1;
    world.Step(Hold(0));
    if (LiveMobs(world) != 1 || !guard.guarded || guard.body.facing != 1 || world.PlayerState().body.facing != 1) {
        reason = "검사 배치가 틀렸다: 앞쪽 막기 잡몹이 플레이어를 등지고 막고 있지 않다";
        return false;
    }
    // 일반 샷 하나를 쏘고 사라질 때까지 돌려 체력이 그 피해만큼 줄었는지 본다
    auto shotHits = [&world, &guard](std::string& why, const char* what) {
        const int hp = guard.hp;
        world.Step(PressShot());
        for (int t = 0; t < kTickLimit && !world.Shots().empty(); ++t) {
            world.Step(Hold(0));
        }
        if (guard.hp != hp - kTuning.shotDamage) {
            why = std::string(what) + " 샷이 피해를 주지 않았다";
            return false;
        }
        return true;
    };
    if (!shotHits(reason, "등 뒤에서 온")) {
        return false;
    }
    // 등 뒤에서 온 차지샷. 모으기 시작하는 틱에 나간 일반 샷도 맞는다
    const int hp = guard.hp;
    world.Step(PressShot());
    for (int t = 0; t < kTickLimit && world.PlayerState().charge < 2; ++t) {
        world.Step(HoldShot());
    }
    world.Step(Hold(0));
    for (int t = 0; t < kTickLimit && !world.Shots().empty(); ++t) {
        world.Step(Hold(0));
    }
    if (guard.hp != hp - kTuning.shotDamage - kTuning.chargedShotDamage) {
        reason = "등 뒤에서 온 차지샷이 피해를 주지 않았다";
        return false;
    }
    // 막기를 끈 잡몹은 앞에서 온 샷에 맞는다. 차지샷 히트스톱이 풀려야 잡몹 스크립트가 돈다
    order.on = false;
    order.facing = -1;
    for (int t = 0; t < kTickLimit && (guard.guarded || guard.body.facing != -1); ++t) {
        world.Step(Hold(0));
    }
    if (guard.guarded || guard.body.facing != -1) {
        reason = "검사 배치가 틀렸다: 잡몹이 막기를 끄고 플레이어 쪽을 보지 않는다";
        return false;
    }
    if (!shotHits(reason, "막기를 끈 잡몹의 앞에서 온")) {
        return false;
    }
    world.Step(Hold(0));
    if (!order.guarded.empty()) {
        reason = "맞은 샷이 Guarded 를 보냈다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 베기 한 번을 끝까지 돌리고(그 뒤 kStayTicks 를 더 둔다) 그동안 난 튕김 불꽃·튕김 소리·세이버 명중 소리 수와 히트스톱이 걸렸는지 센다
struct SlashTally {
    int deflectSparks = 0;
    int deflectSfx = 0;
    int saberHitSfx = 0;
    bool hitstop = false;
    float sparkX = 0.0f;
};
SlashTally SlashOnce(loomzero::World& world) {
    SlashTally tally;
    auto step = [&world, &tally](const loomzero::Input& input) {
        const std::vector<loomzero::Sfx> sfx = StepSfx(world, input);
        const std::vector<loomzero::HitSpark> sparks = NewSparks(world, loomzero::HitSparkKind::Deflect);
        if (!sparks.empty()) {
            tally.sparkX = sparks.front().x;
        }
        tally.deflectSparks += static_cast<int>(sparks.size());
        tally.deflectSfx += CountSfx(sfx, loomzero::Sfx::Deflect);
        tally.saberHitSfx += CountSfx(sfx, loomzero::Sfx::SaberHit);
        tally.hitstop = tally.hitstop || world.HitstopTicks() > 0;
    };
    step(PressAttack());
    for (int t = 0; t < kTickLimit && world.IsSwinging(); ++t) {
        step(Hold(0));
    }
    for (int t = 0; t < kStayTicks; ++t) {
        step(Hold(0));
    }
    return tally;
}

// 앞쪽 막기는 보는 쪽에 선 플레이어의 베기를 피해·히트스톱 없이 막고, 베기 상자가 여러 틱 겹쳐도 한 베기에 Guarded(Slash)를 한 번만 보낸다.
// 막을 때 방패 면에 튕김 불꽃 하나와 튕김 소리 하나가 난다. 등 뒤에 선 플레이어의 베기와, 막기를 끈 잡몹을 앞에서 벤 베기는 피해를 준다
bool RunFrontGuardSlashTest(std::string& reason) {
    loomzero::World world;
    FrontGuardOrder order;
    if (!MakeFrontGuardWorld(world, order, kSlashRoom, reason)) {
        return false;
    }
    const loomzero::Mob& guard = FirstMob(world);
    if (LiveMobs(world) != 1 || !guard.guarded || guard.body.facing != -1 || world.PlayerState().body.facing != 1 ||
        world.PlayerState().body.x >= guard.body.x) {
        reason = "검사 배치가 틀렸다: 앞쪽 막기 잡몹이 왼쪽에 선 플레이어를 보고 막고 있지 않다";
        return false;
    }
    const int hp = guard.hp;
    for (int n = 1; n <= 2; ++n) {
        const SlashTally tally = SlashOnce(world);
        const float face = Left(world.MobHurtBox(guard));
        if (guard.hp != hp || tally.hitstop || tally.saberHitSfx != 0) {
            reason = "앞에서 벤 베기가 막히지 않고 피해나 히트스톱, 세이버 명중 소리를 냈다";
            return false;
        }
        if (tally.deflectSparks != 1 || tally.deflectSfx != 1 || std::fabs(tally.sparkX - face) > kEps) {
            reason = "막힌 베기 하나에 방패 면의 튕김 불꽃·소리가 하나씩 나지 않았다(" + std::to_string(tally.deflectSparks) + ", " +
                     std::to_string(tally.deflectSfx) + ")";
            return false;
        }
        if (order.guarded != std::vector<int64_t>(static_cast<size_t>(n), StrikeValue(loomzero::StrikeKind::Slash))) {
            reason = "막힌 베기 " + std::to_string(n) + " 번에 Guarded(Slash)가 " + std::to_string(n) + " 번 가지 않았다(" +
                     std::to_string(order.guarded.size()) + " 번)";
            return false;
        }
    }
    order.facing = 1;
    world.Step(Hold(0));
    if (guard.body.facing != 1 || !CheckSingleSlash(world, reason)) {
        reason = "등 뒤에서 벤 베기: " + reason;
        return false;
    }
    order.on = false;
    order.facing = -1;
    world.Step(Hold(0));
    if (guard.guarded || guard.body.facing != -1 || !CheckSingleSlash(world, reason)) {
        reason = "막기를 끈 잡몹을 앞에서 벤 베기: " + reason;
        return false;
    }
    world.Step(Hold(0));
    if (order.guarded.size() != 2) {
        reason = "맞은 베기가 Guarded 를 보냈다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 방패병 시험 방. 플레이어 오른쪽 바닥에 방패병이 선다
constexpr std::string_view kShieldGuardRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.P.......s........#\n"
    "####################\n";

// 실제 스크립트·시트로 room 에 띄우고 방패병 하나가 나와 앞쪽 막기를 켤 때까지 돌린다. 플레이어는 맞아도 체력이 줄지 않는다(godMode)
bool MakeShieldGuardWorld(loomzero::World& world, std::string_view room, std::string& reason) {
    if (!MakeWorld(world, room, reason)) {
        return false;
    }
    world.MutablePractice().godMode = true;
    if (!StepUntilGrounded(world, Hold(0))) {
        reason = "검사 배치가 틀렸다: 플레이어가 바닥에 서지 않았다";
        return false;
    }
    world.Step(Hold(0));
    if (LiveMobs(world) != 1 || world.MobScript(FirstMob(world)) != "ShieldGuard" || !FirstMob(world).guarded ||
        FirstMob(world).guardSide != loomzero::GuardSide::Front) {
        reason = "검사 배치가 틀렸다: 방패병이 하나 나와 앞쪽 막기를 켜지 않았다";
        return false;
    }
    return true;
}

// 플레이어를 방패병 앞(보는 쪽) 바닥에, 몸통 앞끝을 방패병 몸통 앞끝에서 gap 만큼 떨어뜨려 세운다(gap 이 음수면 겹친다)
void PlacePlayerBeforeGuard(loomzero::World& world, float gap) {
    const loomzero::Body& g = FirstMob(world).body;
    const float top = Bottom(g) - kTuning.playerHeight;
    if (g.facing < 0) {
        PlacePlayer(world, Left(g) - gap - kTuning.playerWidth, top);
    } else {
        PlacePlayer(world, Right(g) + gap, top);
    }
}

// 방패병이 한 번 쏘고 방패를 다시 들 때까지 input 으로 돌린다(샷 키를 쥐고 기다리면 충전이 모인다). 쏘는 거리 안(RANGE 의 절반 앞)에 서서 기다린다.
// 다시 든 틱부터 FIRE_COOLDOWN 동안은 막은 채로 걸으므로, 막고 있어야 하는 시험을 사격 주기와 상관없이 그 뒤에 한다
bool WaitFireCycle(loomzero::World& world, std::string& reason, const loomzero::Input& input = Hold(0)) {
    const loomzero::Mob& guard = FirstMob(world);
    const float range = EnemyConst("ShieldGuard", "RANGE");
    if (std::isnan(range)) {
        reason = "ShieldGuard.loom 에서 RANGE 를 읽지 못했다";
        return false;
    }
    PlacePlayerBeforeGuard(world, range * 0.5f);
    for (int t = 0; t < kTickLimit && guard.guarded; ++t) {
        world.Step(input);
    }
    for (int t = 0; t < kTickLimit && !guard.guarded; ++t) {
        world.Step(input);
    }
    if (!guard.guarded) {
        reason = "가까이 선 플레이어에게 방패병이 방패를 내렸다가 다시 들지 않았다";
        return false;
    }
    return true;
}

// 방패병의 앞쪽 막기를 앞에서 베어 부순다. 방패병이 막고 있는 동안 몸통에 조금 겹쳐 베고, 막힌 다음 틱에 막기가 꺼지고 stagger 를 트는지 본다
bool BreakShield(loomzero::World& world, std::string& reason) {
    const loomzero::Mob& guard = FirstMob(world);
    const int hp = guard.hp;
    PlacePlayerBeforeGuard(world, -2.0f);
    world.Step(PressAttack());
    bool blocked = false;
    for (int t = 0; t < kTickLimit && world.IsSwinging() && !blocked; ++t) {
        blocked = !NewSparks(world, loomzero::HitSparkKind::Deflect).empty();
        if (!blocked) {
            if (!guard.guarded) {
                reason = "검사 배치가 틀렸다: 베기가 닿기 전에 방패병이 막기를 껐다";
                return false;
            }
            world.Step(Hold(0));
        }
    }
    if (!blocked) {
        reason = "앞에서 벤 베기가 방패에 막히지 않았다";
        return false;
    }
    world.Step(Hold(0));
    if (guard.guarded || guard.anim.animator.Current() != "stagger" || guard.hp != hp) {
        reason = "앞에서 벤 베기가 피해 없이 방패를 부수지 않았다(막기가 꺼지고 stagger 를 틀어야 한다)";
        return false;
    }
    return true;
}

// 방패병은 앞에서 온 샷을 튕기고, 앞에서 벤 베기에는 피해 없이 방패를 잃는다. 휘청인 뒤로는 다시 막지 않고, 앞에서 쏜 샷에 맞는다
bool RunShieldGuardBreakTest(std::string& reason) {
    loomzero::World world;
    if (!MakeShieldGuardWorld(world, kShieldGuardRoom, reason)) {
        return false;
    }
    const loomzero::Mob& guard = FirstMob(world);
    if (!WaitFireCycle(world, reason)) {
        return false;
    }
    const int hp0 = guard.hp;
    PlacePlayerBeforeGuard(world, kTileSize * 2.0f);
    world.Step(PressShot());
    bool deflected = false;
    for (int t = 0; t < kTickLimit && !world.Shots().empty() && !deflected; ++t) {
        world.Step(Hold(0));
        deflected = std::any_of(world.Shots().begin(), world.Shots().end(), [](const loomzero::Shot& s) { return s.deflected; });
    }
    if (!deflected || guard.hp != hp0) {
        reason = "방패병이 앞에서 온 샷을 피해 없이 튕기지 않았다";
        return false;
    }
    if (!BreakShield(world, reason)) {
        return false;
    }
    // 휘청임이 끝나고 걷기와 사격(막기를 내리는 자리)을 한 번 넘게 거친 뒤에도 막기는 다시 켜지지 않는다
    PlacePlayerBeforeGuard(world, EnemyConst("ShieldGuard", "RANGE") * 0.5f);
    bool fired = false;
    for (int t = 0; t < kTickLimit && (!fired || guard.anim.animator.Current() == "shoot"); ++t) {
        world.Step(Hold(0));
        fired = fired || guard.anim.animator.Current() == "shoot";
        if (guard.guarded) {
            reason = "방패를 잃은 방패병이 다시 막았다";
            return false;
        }
    }
    if (!fired) {
        reason = "방패를 잃은 방패병이 쏘지 않았다";
        return false;
    }
    PlacePlayerBeforeGuard(world, kTileSize * 2.0f);
    const int hp = guard.hp;
    world.Step(PressShot());
    for (int t = 0; t < kTickLimit && !world.Shots().empty(); ++t) {
        world.Step(Hold(0));
    }
    if (guard.hp != hp - kTuning.shotDamage) {
        reason = "방패를 잃은 방패병이 앞에서 온 샷에 맞지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 방패병이 쏘려고 방패를 내린 동안(막기를 끈 동안)은 앞에서 쏜 샷이 맞는다. 쏜 뒤에는 방패를 다시 든다
bool RunShieldGuardLoweredTest(std::string& reason) {
    loomzero::World world;
    if (!MakeShieldGuardWorld(world, kShieldGuardRoom, reason)) {
        return false;
    }
    const loomzero::Mob& guard = FirstMob(world);
    const float range = EnemyConst("ShieldGuard", "RANGE");
    if (std::isnan(range)) {
        reason = "ShieldGuard.loom 에서 RANGE 를 읽지 못했다";
        return false;
    }
    // 쏘는 거리 안, 샷이 금방 닿는 자리에 선다
    PlacePlayerBeforeGuard(world, range * 0.5f);
    for (int t = 0; t < kTickLimit && guard.guarded; ++t) {
        world.Step(Hold(0));
    }
    if (guard.guarded || guard.anim.animator.Current() != "shoot") {
        reason = "가까이 선 플레이어에게 방패병이 방패를 내리고 쏘려 하지 않았다";
        return false;
    }
    const int hp = guard.hp;
    world.Step(PressShot());
    bool loweredAtHit = false;
    for (int t = 0; t < kTickLimit && !world.Shots().empty(); ++t) {
        world.Step(Hold(0));
        if (guard.hp != hp) {
            loweredAtHit = !guard.guarded;
            break;
        }
    }
    if (guard.hp != hp - kTuning.shotDamage || !loweredAtHit) {
        reason = "방패를 내린 방패병이 앞에서 온 샷에 맞지 않았다";
        return false;
    }
    bool fired = false;
    for (int t = 0; t < kTickLimit && !guard.guarded; ++t) {
        world.Step(Hold(0));
        fired = fired || !world.EnemyShots().empty();
    }
    if (!fired || !guard.guarded || guard.guardSide != loomzero::GuardSide::Front) {
        reason = "방패를 내린 방패병이 쏜 뒤 방패를 다시 들지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 방패를 잃은 방패병도 다시 시작하면 새로 띄워져 방패를 든다(방패를 잃은 방패병은 다시 막지 않는다. shield_guard_break 가 본다)
bool RunShieldGuardRespawnTest(std::string& reason) {
    loomzero::World world;
    if (!MakeShieldGuardWorld(world, kShieldGuardRoom, reason) || !WaitFireCycle(world, reason) || !BreakShield(world, reason)) {
        return false;
    }
    world.MutablePractice().godMode = false;
    world.SetPlayerHp(1);
    OverlapPlayerWithMob(world);
    bool died = false;
    for (int t = 0; t < kTickLimit; ++t) {
        const bool deadBefore = world.PlayerState().deadTicks > 0;
        world.Step(Hold(0));
        died = died || world.PlayerState().deadTicks > 0;
        if (deadBefore && world.PlayerState().deadTicks == 0) {
            world.Step(Hold(0));
            const loomzero::Mob& guard = FirstMob(world);
            if (LiveMobs(world) != 1 || world.MobScript(guard) != "ShieldGuard" || !guard.guarded || guard.guardSide != loomzero::GuardSide::Front) {
                reason = "다시 시작한 뒤 방패병이 새로 띄워져 방패를 들지 않았다";
                return false;
            }
            return NoRuntimeErrors(world.RuntimeErrors(), reason);
        }
    }
    reason = died ? "쓰러진 뒤 다시 시작하지 않았다" : "방패병 몸통에 닿아 쓰러지지 않았다";
    return false;
}

// 방패병이 막은 채 걷는 동안 앞에서 gap 떨어진 자리에서 샷(charged 면 다 모은 차지샷)을 쏘고, 앞쪽 막기가 그 샷을 튕겨 밀리기 시작한 틱까지 돌린다.
// 차지샷은 사격 주기를 기다리는 동안 샷 키를 쥐어 모아 두었다가 gap 에 선 틱에 뗀다
bool ShootGuardUntilPushed(loomzero::World& world, bool charged, float gap, std::string& reason) {
    const loomzero::Mob& guard = FirstMob(world);
    if (!WaitFireCycle(world, reason, charged ? HoldShot() : Hold(0))) {
        return false;
    }
    if (charged && world.PlayerState().charge != 2) {
        reason = "검사 배치가 틀렸다: 사격 주기를 기다리는 동안 충전이 다 모이지 않았다";
        return false;
    }
    PlacePlayerBeforeGuard(world, gap);
    world.Step(charged ? Hold(0) : PressShot());
    for (int t = 0; t < kTickLimit && guard.pushTicks == 0 && !world.Shots().empty(); ++t) {
        world.Step(Hold(0));
    }
    if (guard.pushTicks == 0) {
        reason = charged ? "앞에서 쏜 차지샷이 방패병을 밀지 않았다" : "앞에서 쏜 샷이 방패병을 밀지 않았다";
        return false;
    }
    return true;
}

// 앞쪽 막기가 튕긴 샷은 방패병을 샷이 날아가던 쪽(방패병 뒤쪽)으로 민다: 튕긴 틱 다음 틱부터 guardPushTicks 틱 동안 틱마다 guardPushSpeed 로
// 밀리고, 그동안 걷지 않으며 막기와 체력은 그대로다. 차지샷은 chargedGuardPushTicks 틱 동안 밀어 일반 샷보다 멀리 민다
bool RunShieldGuardPushTest(std::string& reason) {
    loomzero::World world;
    if (!MakeShieldGuardWorld(world, kShieldGuardRoom, reason)) {
        return false;
    }
    if (kTuning.chargedGuardPushTicks <= kTuning.guardPushTicks || kTuning.guardPushTicks <= 0 || kTuning.guardPushSpeed <= 0.0f) {
        reason = "차지샷 밀림 틱이 일반 샷보다 길지 않거나 밀림이 없다";
        return false;
    }
    const loomzero::Mob& guard = FirstMob(world);
    for (const bool charged : {false, true}) {
        const int hp = guard.hp;
        if (!ShootGuardUntilPushed(world, charged, 3.0f * kTileSize, reason)) {
            return false;
        }
        const int ticks = charged ? kTuning.chargedGuardPushTicks : kTuning.guardPushTicks;
        const float dir = world.PlayerState().body.x < guard.body.x ? 1.0f : -1.0f;
        const float x0 = guard.body.x;
        if (guard.pushTicks != ticks || guard.pushVx * dir <= 0.0f) {
            reason = std::string(charged ? "차지샷" : "일반 샷") + " 밀림이 그 틱 수가 아니거나 샷이 날아가던 쪽이 아니다(" + std::to_string(guard.pushTicks) + " 틱)";
            return false;
        }
        for (int t = 0; t < ticks; ++t) {
            world.Step(Hold(0));
            if (!guard.guarded || guard.hp != hp) {
                reason = "밀리는 동안 막기가 꺼졌거나 체력이 줄었다";
                return false;
            }
        }
        const float moved = (guard.body.x - x0) * dir;
        const float expected = framework::PerTick(kTuning.guardPushSpeed) * static_cast<float>(ticks);
        if (guard.pushTicks != 0 || std::fabs(moved - expected) > kEps) {
            reason = std::string(charged ? "차지샷" : "일반 샷") + " 밀린 거리가 틀렸다: " + std::to_string(moved) + " (기대 " + std::to_string(expected) + ")";
            return false;
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 시험에서 밀림을 길게 늘인 틱 수. 방패병이 방 끝이나 낭떠러지에 닿을 만큼 미는 자리 잡기 값이다
constexpr int kLongPushTicks = 600;

// 밀리는 방패병은 벽을 뚫지 않고 벽에 붙어 선다. 밀리는 동안에도 앞에서 온 샷은 막아 튕기고(피해 없음) 밀림을 처음부터 다시 센다
bool RunShieldGuardPushWallTest(std::string& reason) {
    TuningGuard tuning;
    loomzero::MutableTuning().guardPushTicks = kLongPushTicks;
    loomzero::World world;
    if (!MakeShieldGuardWorld(world, kShieldGuardRoom, reason)) {
        return false;
    }
    const loomzero::Mob& guard = FirstMob(world);
    const int hp = guard.hp;
    if (!ShootGuardUntilPushed(world, false, 2.0f * kTileSize, reason)) {
        return false;
    }
    const loomzero::Room& room = world.CurrentRoom();
    const float wall = static_cast<float>((room.width - 1) * kTileSize);
    // 밀리는 중에 한 발 더 쏜다
    world.Step(Hold(0));
    PlacePlayerBeforeGuard(world, 2.0f * kTileSize);
    world.Step(PressShot());
    bool again = false;
    for (int t = 0; t < kTickLimit && guard.pushTicks > 0; ++t) {
        const int before = guard.pushTicks;
        world.Step(Hold(0));
        again = again || guard.pushTicks > before;
        if (Right(guard.body) > wall + kEps || guard.hp != hp || !guard.guarded) {
            reason = "밀리는 방패병이 벽을 뚫었거나 밀리는 동안 맞았다";
            return false;
        }
    }
    if (!again || std::fabs(Right(guard.body) - wall) > kEps) {
        reason = "밀리는 중에 쏜 샷이 다시 밀지 않았거나 벽에 붙어 서지 않았다(오른쪽 끝 " + std::to_string(Right(guard.body)) + ", 벽 " + std::to_string(wall) + ")";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 방패병 밀림 낭떠러지 시험 방. 플레이어와 방패병이 같은 단 위에 서고, 단은 방패병 뒤에서 끝난다
constexpr std::string_view kShieldGuardPushLedgeRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.P.......s........#\n"
    "############.......#\n"
    "#..................#\n"
    "####################\n";
constexpr float kShieldGuardPushLedgeTop = 7.0f * kTileSize;
constexpr float kShieldGuardPushLedgeX = 12.0f * kTileSize;

// 땅에 선 방패병은 밀려도 낭떠러지 끝에서 멈추고 떨어지지 않는다
bool RunShieldGuardPushLedgeTest(std::string& reason) {
    TuningGuard tuning;
    loomzero::MutableTuning().guardPushTicks = kLongPushTicks;
    loomzero::World world;
    if (!MakeShieldGuardWorld(world, kShieldGuardPushLedgeRoom, reason)) {
        return false;
    }
    const loomzero::Mob& guard = FirstMob(world);
    if (!ShootGuardUntilPushed(world, false, 2.0f * kTileSize, reason)) {
        return false;
    }
    const float step = framework::PerTick(kTuning.guardPushSpeed);
    for (int t = 0; t < kTickLimit && guard.pushTicks > 0; ++t) {
        world.Step(Hold(0));
        if (!guard.body.grounded || std::fabs(Bottom(guard.body) - kShieldGuardPushLedgeTop) > kEps) {
            reason = "밀리는 방패병이 낭떠러지에서 떨어졌다";
            return false;
        }
    }
    if (std::fabs(Right(guard.body) - kShieldGuardPushLedgeX) > step + kEps) {
        reason = "밀리는 방패병이 낭떠러지 끝에서 멈추지 않았다(오른쪽 끝 " + std::to_string(Right(guard.body)) + ")";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 등 뒤에서 쏜 샷은 막기에 막히지 않고 맞으며 방패병을 밀지 않는다
bool RunShieldGuardBackNoPushTest(std::string& reason) {
    loomzero::World world;
    if (!MakeShieldGuardWorld(world, kShieldGuardRoom, reason) || !WaitFireCycle(world, reason)) {
        return false;
    }
    const loomzero::Mob& guard = FirstMob(world);
    const loomzero::Body& g = guard.body;
    const float behind = g.facing < 0 ? Right(g) + 2.0f * kTileSize + kTuning.playerWidth * 0.5f : Left(g) - 2.0f * kTileSize - kTuning.playerWidth * 0.5f;
    PlacePlayer(world, behind - kTuning.playerWidth * 0.5f, Bottom(g) - kTuning.playerHeight);
    world.Step(Hold(g.facing));
    PlacePlayer(world, behind - kTuning.playerWidth * 0.5f, Bottom(g) - kTuning.playerHeight);
    const int hp = guard.hp;
    world.Step(PressShot());
    bool pushed = false;
    for (int t = 0; t < kTickLimit && !world.Shots().empty(); ++t) {
        world.Step(Hold(0));
        pushed = pushed || guard.pushTicks > 0;
    }
    if (guard.hp != hp - kTuning.shotDamage || pushed) {
        reason = "등 뒤에서 쏜 샷이 맞지 않았거나 방패병을 밀었다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 방패병 낭떠러지 시험 방. 방패병은 높은 단 위에, 플레이어는 단 왼쪽 아래 바닥에 선다
constexpr std::string_view kShieldGuardLedgeRoom =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#........s.........#\n"
    "#.......#########..#\n"
    "#.P.....#########..#\n"
    "####################\n";
constexpr float kShieldGuardLedgeTop = 7.0f * kTileSize;
constexpr float kShieldGuardLedgeX = 8.0f * kTileSize;

// 방패병은 플레이어 쪽으로 걷다가 낭떠러지 앞에서 멈춰 서고 떨어지지 않는다. 막은 채 걸으면 guard, 막은 채 서면 guardidle 을 튼다
bool RunShieldGuardLedgeTest(std::string& reason) {
    loomzero::World world;
    if (!MakeShieldGuardWorld(world, kShieldGuardLedgeRoom, reason)) {
        return false;
    }
    const loomzero::Mob& guard = FirstMob(world);
    bool walkedGuarded = false;
    bool stoodGuarded = false;
    for (int t = 0; t < kTickLimit && !stoodGuarded; ++t) {
        world.Step(Hold(0));
        if (!guard.body.grounded || std::fabs(Bottom(guard.body) - kShieldGuardLedgeTop) > kEps) {
            reason = "방패병이 낭떠러지에서 떨어졌다";
            return false;
        }
        const std::string_view tag = guard.anim.animator.Current();
        if (guard.guarded && guard.walkSpeed != 0.0f && guard.body.vx != 0.0f) {
            walkedGuarded = true;
            if (tag != "guard") {
                reason = "막은 채 걷는 방패병이 guard 를 틀지 않았다: " + std::string(tag);
                return false;
            }
        }
        // 사격을 마치고 다시 막는 틱에도 걷기 속도가 잠깐 0 이므로 낭떠러지 한 칸 안에서 선 것만 센다
        stoodGuarded = walkedGuarded && guard.guarded && guard.walkSpeed == 0.0f && guard.anim.scripted == loomzero::AnimOverride::None &&
                       Left(guard.body) < kShieldGuardLedgeX + kTileSize;
        if (stoodGuarded && tag != "guardidle") {
            reason = "막은 채 선 방패병이 guardidle 을 틀지 않았다: " + std::string(tag);
            return false;
        }
    }
    if (!stoodGuarded || guard.body.facing != -1) {
        reason = "방패병이 플레이어 쪽으로 걷다가 낭떠러지 앞에서 막은 채 멈춰 서지 않았다";
        return false;
    }
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
        if (!guard.body.grounded || std::fabs(Bottom(guard.body) - kShieldGuardLedgeTop) > kEps) {
            reason = "멈춰 선 방패병이 낭떠러지에서 떨어졌다";
            return false;
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 플레이어가 등 뒤로 넘어가면 방패병은 TURN_DELAY 틱 동안 줄곧 등 뒤에 있은 뒤에야 돌아선다
bool RunShieldGuardTurnDelayTest(std::string& reason) {
    loomzero::World world;
    if (!MakeShieldGuardWorld(world, kShieldGuardRoom, reason)) {
        return false;
    }
    const loomzero::Mob& guard = FirstMob(world);
    const int delay = EnemyTicks("ShieldGuard", "TURN_DELAY");
    if (delay <= 1 || guard.body.facing != -1) {
        reason = "검사 배치가 틀렸다: TURN_DELAY 를 읽지 못했거나 방패병이 플레이어 쪽을 보지 않는다";
        return false;
    }
    // 방패병 등 뒤(오른쪽) 바닥으로 옮긴다
    const loomzero::Body& g = guard.body;
    PlacePlayer(world, Right(g) + kTileSize * 2.0f, Bottom(g) - kTuning.playerHeight);
    int ticks = 0;
    while (ticks < kTickLimit && guard.body.facing == -1) {
        world.Step(Hold(0));
        ++ticks;
    }
    if (ticks != delay) {
        reason = "방패병이 등 뒤의 플레이어에게 TURN_DELAY(" + std::to_string(delay) + " 틱) 만에 돌아서지 않았다(" + std::to_string(ticks) + " 틱)";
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
    RunTest("LoomZero/flying_mob_physics", RunFlyingMobPhysicsTest, passed, failed);
    RunTest("LoomZero/wait_fly_to_arrives", RunWaitFlyToArrivesTest, passed, failed);
    RunTest("LoomZero/wait_fly_to_blocked", RunWaitFlyToBlockedTest, passed, failed);
    RunTest("LoomZero/wait_fly_to_needs_flying", RunWaitFlyToNeedsFlyingTest, passed, failed);
    RunTest("LoomZero/flyer_hovers_and_shoots", RunFlyerHoversAndShootsTest, passed, failed);
    RunTest("LoomZero/flyer_shot_down", RunFlyerShotDownTest, passed, failed);
    RunTest("LoomZero/flyer_slash_reach", RunFlyerSlashReachTest, passed, failed);
    RunTest("LoomZero/front_guard_deflects_shots", RunFrontGuardDeflectsShotsTest, passed, failed);
    RunTest("LoomZero/front_guard_back_shot", RunFrontGuardBackShotTest, passed, failed);
    RunTest("LoomZero/front_guard_slash", RunFrontGuardSlashTest, passed, failed);
    RunTest("LoomZero/shield_guard_break", RunShieldGuardBreakTest, passed, failed);
    RunTest("LoomZero/shield_guard_lowered", RunShieldGuardLoweredTest, passed, failed);
    RunTest("LoomZero/shield_guard_respawn", RunShieldGuardRespawnTest, passed, failed);
    RunTest("LoomZero/shield_guard_ledge", RunShieldGuardLedgeTest, passed, failed);
    RunTest("LoomZero/shield_guard_turn_delay", RunShieldGuardTurnDelayTest, passed, failed);
    RunTest("LoomZero/shield_guard_push", RunShieldGuardPushTest, passed, failed);
    RunTest("LoomZero/shield_guard_push_wall", RunShieldGuardPushWallTest, passed, failed);
    RunTest("LoomZero/shield_guard_push_ledge", RunShieldGuardPushLedgeTest, passed, failed);
    RunTest("LoomZero/shield_guard_back_no_push", RunShieldGuardBackNoPushTest, passed, failed);
}
