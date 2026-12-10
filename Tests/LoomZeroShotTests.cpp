// LoomZero 문 전환·샷·피격 테스트: 문 전환과 카메라, 샷·차지샷·머즐, 샷이 잡몹·벽·문과 만나는 경우(버스터 틈 안의 벽·잡몹 포함), 플레이어 피격·죽음·다시 시작, 구덩이, 세로로 긴 방, 화면 밖 정리,
// 베기·밀려남 중에 누른 샷 키의 충전

#include "LoomZeroTestSupport.h"

using namespace loomzero_test;

namespace {

constexpr float kDoorTop = 5.0f * kTileSize;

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
    // 누른 틱에 버스터 끝(BusterX: 바라보는 쪽 몸통 끝에서 busterReach 앞, BusterY: 발에서 busterHeight 위)에서 나와 그 틱에 한 틱 이동(PerTick(shotSpeed))만큼 간다
    world.Step(PressShot());
    if (shots.size() != 1) {
        reason = "샷 키를 눌렀는데 샷이 한 발 나가지 않았다";
        return false;
    }
    const loomzero::Shot& first = shots.front();
    if (std::fabs(first.x - first.radius - (loomzero::BusterX(body) + PerTick(kTuning.shotSpeed))) > kEps ||
        std::fabs(first.y - loomzero::BusterY(body)) > kEps ||
        first.vx != kTuning.shotSpeed ||
        first.radius != kTuning.shotRadius || first.damage != kTuning.shotDamage || first.charged) {
        reason = "샷이 오른쪽 버스터 끝에서 일반 샷 크기·피해로 shotSpeed 로 나가지 않았다";
        return false;
    }
    // 일반 샷은 화면에 maxShots 발까지다. 발사 간격이 끝날 때마다 다시 눌러도 더 늘지 않는다
    const int presses = kTuning.maxShots + 2;
    if (loomzero::BusterX(body) + static_cast<float>(presses * kTuning.shotFireInterval) * PerTick(kTuning.shotSpeed) >= kRightWallLeft) {
        reason = "검사 배치가 틀렸다: 첫 샷이 벽에 닿기 전에 다 누르지 못한다";
        return false;
    }
    for (int i = 1; i < presses; ++i) {
        WaitFireInterval(world);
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
    // 왼쪽을 보면 왼쪽 버스터 끝(몸통 왼쪽에서 busterReach 앞)에서 왼쪽으로 나간다
    world.Step(Hold(-1));
    world.Step(PressShot());
    if (shots.size() != 1 || std::fabs(shots.front().x + shots.front().radius - (loomzero::BusterX(body) - PerTick(kTuning.shotSpeed))) > kEps ||
        shots.front().vx != -kTuning.shotSpeed) {
        reason = "왼쪽을 볼 때 샷이 왼쪽 버스터 끝에서 왼쪽으로 나가지 않았다";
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
    if (ChargedShots(world) != 0 || player.charge != loomzero::ChargeLevel::None) {
        reason = "바로 뗀 샷 키가 차지샷을 쏘았거나 충전이 남았다";
        return false;
    }
    // 누르고 있으면 모으는 중(1)을 먼저 거친다. 다 모으기 전에 떼면 차지샷이 나가지 않는다
    world.Step(PressShot());
    for (int t = 0; t < kTickLimit && player.charge == loomzero::ChargeLevel::None; ++t) {
        world.Step(HoldShot());
    }
    if (player.charge != loomzero::ChargeLevel::Charging) {
        reason = "샷 키를 누르고 있는데 충전이 모으는 중(1)을 거치지 않았다";
        return false;
    }
    world.Step(Hold(0));
    if (ChargedShots(world) != 0 || player.charge != loomzero::ChargeLevel::None) {
        reason = "다 모으기 전에 뗐는데 차지샷이 나갔거나 충전이 남았다";
        return false;
    }
    // 다 모은 뒤 떼면 차지샷이 한 발 나가고 충전이 풀린다. 모으는 동안 충전 단계는 내려가지 않는다
    world.Step(PressShot());
    loomzero::ChargeLevel last = loomzero::ChargeLevel::None;
    for (int t = 0; t < kTickLimit && player.charge != loomzero::ChargeLevel::Full; ++t) {
        world.Step(HoldShot());
        if (player.charge < last) {
            reason = "모으는 동안 충전 단계가 내려갔다";
            return false;
        }
        last = player.charge;
    }
    if (player.charge != loomzero::ChargeLevel::Full) {
        reason = "샷 키를 누르고 있어도 충전이 다 차지 않았다";
        return false;
    }
    world.Step(Hold(0));
    if (ChargedShots(world) != 1 || player.charge != loomzero::ChargeLevel::None) {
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

// 충전 틱: 샷 키를 누른 틱을 1 틱째로 세어 Player 의 CHARGE_START 틱째에 Charging, CHARGE_FULL 틱째에 Full 이 된다. 다 모인 다음
// 틱에 떼면 차지샷이 나가고, 다 모이는 틱에 떼면(그 앞 틱까지 CHARGE_FULL - 1 틱 눌렀다) 차지샷 없이 충전이 풀린다.
// 모으는 동안 대시·베기를 시작해 이벤트로 상태가 바뀌어(그 틱은 update 가 돌지 않는다) 셈은 스크립트 시계로 재므로 밀리지 않는다
bool RunChargeTimingTest(std::string& reason) {
    const int start = ScriptInt("Player", "CHARGE_START");
    const int full = ScriptInt("Player", "CHARGE_FULL");
    if (start < 2 || full <= start) {
        reason = "검사 배치가 틀렸다: Player 의 CHARGE_START·CHARGE_FULL 을 읽지 못했거나 1 < CHARGE_START < CHARGE_FULL 이 아니다";
        return false;
    }
    // 섞는 대시·베기 누름은 단계가 바뀌는 틱을 피한다(누른 틱은 update 가 돌지 않아 그 틱에 바뀔 단계는 다음 틱에 SetCharge 한다)
    const int dashAt = 2;
    const int slashAt = start + 2;
    if (slashAt >= full) {
        reason = "검사 배치가 틀렸다: CHARGE_START + 2 가 CHARGE_FULL 보다 작지 않다";
        return false;
    }
    for (const int mode : {0, 1, 2}) {
        const bool early = mode == 0;
        const bool mixed = mode == 2;
        loomzero::World world;
        if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            reason = reason.empty() ? "시작 바닥에 서지 않았다" : reason;
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        const int release = early ? full : full + 1;
        for (int t = 1; t < release; ++t) {
            loomzero::Input in = t == 1 ? PressShot() : HoldShot();
            in.dashPressed = mixed && t == dashAt;
            in.attackPressed = in.attackHeld = mixed && t == slashAt;
            world.Step(in);
            if ((in.dashPressed && player.dashTicks <= 0) || (in.attackPressed && !world.IsSwinging())) {
                reason = "검사 배치가 틀렸다: 모으는 동안 누른 " + std::string(in.dashPressed ? "대시" : "공격") + "가 시작되지 않았다";
                return false;
            }
            const loomzero::ChargeLevel expected =
                t >= full ? loomzero::ChargeLevel::Full : (t >= start ? loomzero::ChargeLevel::Charging : loomzero::ChargeLevel::None);
            if (player.charge != expected) {
                reason = std::string(mixed ? "대시·베기를 섞어 " : "") + "누른 틱부터 " + std::to_string(t) + " 틱째 충전이 " + ChargeName(player.charge) +
                         " 로 기대 " + ChargeName(expected) + " 와 다르다 (CHARGE_START " + std::to_string(start) + ", CHARGE_FULL " + std::to_string(full) + ")";
                return false;
            }
        }
        world.Step(Hold(0));
        if (ChargedShots(world) != (early ? 0u : 1u) || player.charge != loomzero::ChargeLevel::None) {
            reason = std::string(early ? "다 모이는 틱에 뗐는데 차지샷이 나갔거나" : "다 모인 다음 틱에 뗐는데 차지샷이 한 발 나가지 않았거나") + " 충전이 남았다";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    return true;
}

// 샷 키를 매 틱 새로 누르는 입력(누르고 있지 않아 모이지 않는다)
loomzero::Input TapShot(int moveX = 0) {
    loomzero::Input in = Hold(moveX);
    in.shotPressed = true;
    return in;
}

// 지금 틱부터 n 틱을 input 으로 돌리며 그동안 나간 일반 샷·차지샷 수를 소리로 센다
struct FiredCount {
    int normal = 0;
    int charged = 0;
};
FiredCount StepFired(loomzero::World& world, const loomzero::Input& input, int n) {
    FiredCount out;
    for (int t = 0; t < n; ++t) {
        const std::vector<loomzero::Sfx> ev = StepSfx(world, input);
        out.normal += CountSfx(ev, loomzero::Sfx::Shot);
        out.charged += CountSfx(ev, loomzero::Sfx::ChargedShot);
    }
    return out;
}

// 플레이어 샷은 앞 발사로부터 shotFireInterval 틱이 지나야 나간다. 간격 안에 누른 샷은 버리지 않고 한 발만 기억했다가 간격이 끝나는 틱에 낸다
//  (가) 간격 안에서 매 틱 눌러도 그동안은 나가지 않고, 간격이 끝나는 틱에 한 발만 나간다. 그 뒤로 누르지 않으면 더 나가지 않는다
//  (나) 간격 안에 누르지 않았으면 간격이 끝나도 나가지 않는다
//  (다) 간격 안에 뗀 다 모은 차지샷도 기억했다가 간격이 끝나는 틱에 차지샷으로 낸다. 먼저 기억한 일반 샷은 차지샷으로 바뀌어 한 발만 나간다
//      (간격을 모으는 시간보다 길게 늘려 본다)
//  (라) 기억한 샷은 간격이 끝나는 틱에 베고 있으면 버린다(베기가 끝난 뒤에도 나가지 않는다)
bool RunShotFireIntervalTest(std::string& reason) {
    const int interval = kTuning.shotFireInterval;
    if (interval < 2) {
        reason = "검사 배치가 틀렸다: shotFireInterval 이 2 틱보다 짧아 간격 안에 누를 틱이 없다";
        return false;
    }
    // (가)·(나)
    {
        loomzero::World world;
        if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        if (StepFired(world, PressShot(), 1).normal != 1) {
            reason = "샷 키를 누른 틱에 일반 샷이 나가지 않았다";
            return false;
        }
        const int64_t first = player.muzzleTick;
        const FiredCount inside = StepFired(world, TapShot(), interval - 1);
        if (inside.normal != 0 || inside.charged != 0 || player.muzzleTick != first) {
            reason = "발사 간격 안에 누른 샷이 간격이 끝나기 전에 나갔다 (" + std::to_string(inside.normal) + " 발)";
            return false;
        }
        const FiredCount atEnd = StepFired(world, Hold(0), 1);
        if (atEnd.normal != 1 || atEnd.charged != 0 || player.muzzleTick != first + interval) {
            reason = "발사 간격 안에 누른 샷이 간격이 끝나는 틱(" + std::to_string(interval) + " 틱 뒤)에 한 발 나가지 않았다 (" +
                     std::to_string(atEnd.normal) + " 발, 머즐 틱 차 " + std::to_string(player.muzzleTick - first) + ")";
            return false;
        }
        const FiredCount after = StepFired(world, Hold(0), 2 * interval);
        if (after.normal != 0 || after.charged != 0) {
            reason = "간격 안에 여러 번 누른 샷이 한 발보다 많이 기억되었다 (" + std::to_string(after.normal) + " 발 더)";
            return false;
        }
        // (나)
        const FiredCount lone = StepFired(world, PressShot(), 1);
        const FiredCount idle = StepFired(world, Hold(0), 2 * interval);
        if (lone.normal != 1 || idle.normal != 0 || idle.charged != 0) {
            reason = "간격 안에 누르지 않았는데 간격이 끝난 뒤 샷이 나갔다";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    // (다) 간격을 모으는 시간보다 길게 늘린다
    for (const bool queueNormalFirst : {false, true}) {
        const std::string what = queueNormalFirst ? "(다) 일반 샷을 기억한 뒤" : "(다)";
        const TuningGuard guard;
        loomzero::MutableTuning().shotFireInterval = kTickLimit / 4;
        loomzero::World world;
        if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        if (StepFired(world, PressShot(), 1).normal != 1) {
            reason = what + ": 샷 키를 누른 틱에 일반 샷이 나가지 않았다";
            return false;
        }
        const int64_t first = player.muzzleTick;
        FiredCount fired;
        if (queueNormalFirst) {
            const FiredCount tap = StepFired(world, Hold(0), 1);
            const FiredCount press = StepFired(world, PressShot(), 1);
            fired.normal += tap.normal + press.normal;
        }
        for (int t = 0; t < kTickLimit && player.charge != loomzero::ChargeLevel::Full; ++t) {
            const FiredCount held = StepFired(world, HoldShot(), 1);
            fired.normal += held.normal;
            fired.charged += held.charged;
        }
        if (player.charge != loomzero::ChargeLevel::Full || world.TickCount() + 1 >= first + loomzero::kTuning.shotFireInterval) {
            reason = what + ": 검사 배치가 틀렸다: 발사 간격 안에 다 모으지 못했다";
            return false;
        }
        const FiredCount release = StepFired(world, Hold(0), 1);
        fired.normal += release.normal;
        fired.charged += release.charged;
        if (fired.normal != 0 || fired.charged != 0 || player.charge != loomzero::ChargeLevel::None) {
            reason = what + ": 간격 안에 뗀 차지샷이 그 틱에 나갔거나(일반 샷 " + std::to_string(fired.normal) + ", 차지샷 " +
                     std::to_string(fired.charged) + ") 충전이 풀리지 않았다";
            return false;
        }
        const int remaining = static_cast<int>(first + loomzero::kTuning.shotFireInterval - world.TickCount());
        const FiredCount before = StepFired(world, Hold(0), remaining - 1);
        const FiredCount atEnd = StepFired(world, Hold(0), 1);
        if (before.normal != 0 || before.charged != 0 || atEnd.normal != 0 || atEnd.charged != 1 || !player.muzzleCharged ||
            player.muzzleTick != first + loomzero::kTuning.shotFireInterval) {
            reason = what + ": 간격 안에 뗀 차지샷이 간격이 끝나는 틱에 차지샷 한 발로 나가지 않았다 (끝 틱 일반 " + std::to_string(atEnd.normal) +
                     ", 차지 " + std::to_string(atEnd.charged) + ")";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    // (라) 간격이 끝나기 한 틱 전에 베기를 시작한다
    {
        loomzero::World world;
        if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        StepFired(world, PressShot(), 1);
        const FiredCount inside = StepFired(world, TapShot(), interval - 2);
        world.Step(PressAttack());
        if (!world.IsSwinging() || inside.normal != 0) {
            reason = "검사 배치가 틀렸다: 간격이 끝나기 전에 베기가 시작되지 않았다";
            return false;
        }
        FiredCount swing;
        for (int t = 0; t < kTickLimit && world.IsSwinging(); ++t) {
            const FiredCount s = StepFired(world, Hold(0), 1);
            swing.normal += s.normal;
            swing.charged += s.charged;
        }
        const FiredCount after = StepFired(world, Hold(0), 2 * interval);
        if (swing.normal != 0 || after.normal != 0 || swing.charged != 0 || after.charged != 0) {
            reason = "간격이 끝나는 틱에 베고 있었는데 기억한 샷이 버려지지 않고 나갔다";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    return true;
}

// 샷이 나간 틱을 머즐 플래시 틱(muzzleTick)으로 적고(차지샷이면 muzzleCharged), 나가지 않은 샷(maxShots)은 적지 않는다.
// 샷은 낸 자리 x(startX, 버스터 끝에 샷 뒤끝을 붙인 가운데)를 지닌다. 다시 시작하면 머즐 플래시 틱이 지워진다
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
    const float spawnX = loomzero::BusterX(body) + kTuning.shotRadius;
    if (std::fabs(shots.front().startX - spawnX) > kEps || std::fabs(shots.front().x - (spawnX + PerTick(kTuning.shotSpeed))) > kEps) {
        reason = "샷의 낸 자리 x 가 오른쪽 버스터 끝 + 반지름이 아니다";
        return false;
    }
    // maxShots 발이 날아가는 동안 누른 샷은 나가지 않고 머즐 플래시 틱도 그대로다. 발사 간격이 끝날 때마다 누른다
    int64_t lastFired = player.muzzleTick;
    for (int i = 1; i < kTuning.maxShots + 2; ++i) {
        WaitFireInterval(world);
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
    // 다 모은 차지샷을 떼면 그 틱이 차지샷 머즐 플래시로 적힌다. 낸 자리는 버스터 끝에서 차지샷 반지름만큼 밖이다
    for (int t = 0; t < kTickLimit && !shots.empty(); ++t) {
        world.Step(Hold(0));
    }
    world.Step(PressShot());
    for (int t = 0; t < kTickLimit && player.charge != loomzero::ChargeLevel::Full; ++t) {
        world.Step(HoldShot());
    }
    world.Step(Hold(0));
    if (ChargedShots(world) != 1 || player.muzzleTick != world.TickCount() || !player.muzzleCharged) {
        reason = "차지샷을 낸 틱이 차지샷 머즐 플래시로 적히지 않았다";
        return false;
    }
    for (const loomzero::Shot& shot : shots) {
        if (shot.charged && std::fabs(shot.startX - (loomzero::BusterX(body) + kTuning.chargedShotRadius)) > kEps) {
            reason = "차지샷의 낸 자리 x 가 오른쪽 버스터 끝 + 차지샷 반지름이 아니다";
            return false;
        }
    }
    // 왼쪽을 보면 낸 자리는 왼쪽 버스터 끝 - 반지름이다
    for (int t = 0; t < kTickLimit && !shots.empty(); ++t) {
        world.Step(Hold(0));
    }
    world.Step(Hold(-1));
    world.Step(PressShot());
    if (shots.size() != 1 || std::fabs(shots.front().startX - (loomzero::BusterX(body) - kTuning.shotRadius)) > kEps || player.muzzleCharged) {
        reason = "왼쪽을 볼 때 샷의 낸 자리 x 가 왼쪽 버스터 끝 - 반지름이 아니거나 차지샷으로 적혔다";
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

// 몸통 오른쪽이 오른쪽 벽 면(kRightWallLeft)에서 gap px 앞에 오게 바닥에 세운다(오른쪽을 본다)
bool StandBeforeRightWall(loomzero::World& world, float gap, std::string& reason) {
    const loomzero::Body& b = world.PlayerState().body;
    PlacePlayer(world, kRightWallLeft - gap - b.w, kFloorTop - b.h);
    if (!StepUntilGrounded(world, Hold(0)) || b.facing != 1 || std::fabs(Right(b) - (kRightWallLeft - gap)) > kEps) {
        reason = "검사 배치가 틀렸다: 오른쪽 벽 앞 바닥에 오른쪽을 보고 서지 않았다";
        return false;
    }
    return true;
}

// 이번 틱에 생긴(남은 틱이 hitSparkTicks 그대로인) 불꽃 중 kinds 에 든 종류가 (x, y) 에 있는지
bool HasFreshSpark(const loomzero::World& world, std::initializer_list<loomzero::HitSparkKind> kinds, float x, float y) {
    return std::any_of(world.HitSparks().begin(), world.HitSparks().end(), [&](const loomzero::HitSpark& s) {
        return s.ticks == kTuning.hitSparkTicks && std::find(kinds.begin(), kinds.end(), s.kind) != kinds.end() && std::fabs(s.x - x) < kEps &&
               std::fabs(s.y - y) < kEps;
    });
}

// 플레이어 샷은 지형을 지나가므로 몸통 끝과 버스터 끝 사이 틈 안에 벽 면이 있어도(벽에 붙어 서도) 막히지 않고 벽을 지나 날아간다.
// 그래서 벽에 붙어 서서 벽 너머의 잡몹을 쏠 수 있다. 오른쪽 벽(붙어 서기·틈 가운데에 면)과 왼쪽 벽 모두 같다
bool RunShotPointBlankWallTest(std::string& reason) {
    if (kTuning.busterReach <= 0.0f) {
        reason = "검사가 의미 없다: busterReach 가 0 이라 몸통 끝과 버스터 끝 사이 틈이 없다";
        return false;
    }
    using loomzero::HitSparkKind;
    for (const float gap : {0.0f, kTuning.busterReach * 0.5f}) {
        loomzero::World world;
        if (!MakeWorld(world, kFlatRoom, reason) || !StandBeforeRightWall(world, gap, reason)) {
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        world.Step(PressShot());
        if (world.Shots().size() != 1 || player.muzzleTick != world.TickCount() ||
            HasFreshSpark(world, {HitSparkKind::Deflect}, kRightWallLeft, loomzero::BusterY(player.body))) {
            reason = "벽 면이 몸통 끝에서 " + std::to_string(gap) + "px 앞인데 샷이 벽에 막혔거나 나가지 않았다";
            return false;
        }
    }
    {
        // 왼쪽 벽(0번째 열)에 붙어 왼쪽을 본다
        loomzero::World world;
        if (!MakeWorld(world, kFlatRoom, reason)) {
            return false;
        }
        const loomzero::Body& body = world.PlayerState().body;
        const float wallRight = kTileSize;
        PlacePlayer(world, wallRight, kFloorTop - body.h);
        if (!StepUntilGrounded(world, Hold(-1)) || body.facing != -1 || std::fabs(Left(body) - wallRight) > kEps) {
            reason = "검사 배치가 틀렸다: 왼쪽 벽에 붙어 왼쪽을 보고 서지 않았다";
            return false;
        }
        world.Step(PressShot(-1));
        if (world.Shots().size() != 1 || HasFreshSpark(world, {HitSparkKind::Deflect}, wallRight, loomzero::BusterY(body))) {
            reason = "왼쪽 벽에 붙어 쏜 샷이 벽에 막혔거나 나가지 않았다";
            return false;
        }
    }
    return true;
}

// 피격 판정이 몸통 끝과 버스터 끝 사이 틈에만 걸친 잡몹(버스터 끝에서 나온 샷 원과는 겹치지 않는다)도 그 틱에 맞는다. 불꽃은 틈 안에 남는다
bool RunShotPointBlankMobTest(std::string& reason) {
    if (kTuning.busterReach <= 0.0f) {
        reason = "검사가 의미 없다: busterReach 가 0 이라 몸통 끝과 버스터 끝 사이 틈이 없다";
        return false;
    }
    loomzero::World world;
    if (!MakeSlashWorld(world, kSlashRoom, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 잡몹이 하나 나오지 않았다";
        return false;
    }
    const loomzero::Mob& mob = *world.Mobs().begin();
    const loomzero::Body& body = world.PlayerState().body;
    const loomzero::HitBox hurt = world.MobHurtBox(mob);
    // 몸통 오른쪽을 피격 판정 오른쪽 끝에서 busterReach 의 절반 뒤에 둔다. 틈 [Right, BusterX] 가운데에 피격 판정 끝이 온다
    world.TeleportPlayer(Right(hurt) - kTuning.busterReach * 0.5f - body.w * 0.5f, Bottom(mob.body) - body.h * 0.5f);
    const float busterY = loomzero::BusterY(body);
    if (body.facing != 1 || Right(hurt) <= Right(body) || Right(hurt) >= loomzero::BusterX(body) || Top(hurt) >= busterY + kTuning.shotRadius ||
        Bottom(hurt) <= busterY - kTuning.shotRadius) {
        reason = "검사 배치가 틀렸다: 피격 판정 오른쪽 끝이 틈 안에 오지 않았거나 버스터 높이의 샷과 세로로 겹치지 않는다";
        return false;
    }
    const int hp0 = mob.hp;
    const float tip = loomzero::BusterX(body);
    world.Step(PressShot());
    if (mob.hp != hp0 - kTuning.shotDamage || !world.Shots().empty()) {
        reason = "틈에 걸친 잡몹이 쏜 틱에 일반 샷 한 발에 맞지 않았다";
        return false;
    }
    const bool sparkInGap = std::any_of(world.HitSparks().begin(), world.HitSparks().end(), [&](const loomzero::HitSpark& s) {
        return s.kind == loomzero::HitSparkKind::Shot && s.ticks == kTuning.hitSparkTicks && s.x < tip;
    });
    if (!sparkInGap) {
        reason = "틈에 걸친 잡몹을 맞힌 불꽃이 버스터 끝 안쪽에 남지 않았다";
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
    for (int t = 0; t < kTickLimit && (world.PlayerState().charge != loomzero::ChargeLevel::Full || !world.Shots().empty()); ++t) {
        world.Step(HoldShot());
    }
    world.Step(HoldShot(1));
    if (LiveMobs(world) != 1 || world.PlayerState().charge != loomzero::ChargeLevel::Full || !world.Shots().empty() ||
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
    if (shots.size() != 1 || shots.front().vx != -kTuning.shotSpeed || shots.front().x + shots.front().radius > loomzero::BusterX(body) + kEps) {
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
    for (int t = 0; t < kTickLimit && player.charge != loomzero::ChargeLevel::Full; ++t) {
        world.Step(HoldShot());
    }
    for (int t = 0; t < kTickLimit && Phase(world) == loomzero::TransitionPhase::None; ++t) {
        world.Step(HoldShot(1));
    }
    if (player.charge != loomzero::ChargeLevel::Full || Phase(world) == loomzero::TransitionPhase::None) {
        reason = "검사 배치가 틀렸다: 다 모으지 못했거나 문 전환이 시작되지 않았다";
        return false;
    }
    // 전환 중에 뗀 샷 키는 전환이 끝난 다음 틱에 뗀 것으로 가서 차지샷이 나가고 충전이 풀린다
    for (int t = 0; t < kTickLimit && Phase(world) != loomzero::TransitionPhase::None; ++t) {
        world.Step(Hold(0));
    }
    world.Step(Hold(0));
    if (world.CurrentRoom().name != "B" || player.charge != loomzero::ChargeLevel::None || ChargedShots(world) != 1) {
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
    if (room.height != MapRows(kTallRoom) || room.PixelHeight() <= static_cast<float>(loomzero::kViewHeight)) {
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
    int toStart = -1;                  // 충전이 Charging 이 된 틱
    int toFull = -1;                   // 충전이 Full 이 된 틱
    bool releasedCharged = false;      // 뗀 틱에 차지샷이 나가고(ChargedShot 소리, 차지 머즐 플래시) 충전이 풀렸는지
};

// 지금 틱부터 샷 키를 누르고 충전이 Full 이 될 때까지 누르고 있다가 뗀다. 충전은 None 에서 Charging 을 거쳐 Full 로만 올라가야 한다
bool HoldShotUntilFull(loomzero::World& world, ChargeRun& out, std::string& reason) {
    const loomzero::Player& player = world.PlayerState();
    out.pressState = PlayerScriptState(world);
    const size_t shots = world.Shots().size();
    out.pressSfx = StepSfx(world, PressShot());
    out.pressFired = world.Shots().size() > shots;
    loomzero::ChargeLevel last = loomzero::ChargeLevel::None;
    for (int t = 1; t <= kTickLimit; ++t) {
        if (t > 1) {
            world.Step(HoldShot());
        }
        if (player.charge < last || static_cast<int>(player.charge) > static_cast<int>(last) + 1) {
            reason = "샷 키를 누르고 있는 동안 충전이 None, Charging, Full 차례로 오르지 않았다 (" + std::to_string(t) + " 틱째 " + ChargeName(last) + " 에서 " +
                     ChargeName(player.charge) + ")";
            return false;
        }
        if (player.charge == loomzero::ChargeLevel::Charging && out.toStart < 0) {
            out.toStart = t;
        }
        last = player.charge;
        if (player.charge == loomzero::ChargeLevel::Full) {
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
                          player.charge == loomzero::ChargeLevel::None;
    return true;
}

// 충전이 서서 누른 기준과 같은 틱에 Charging·Full 이 되고 뗀 틱에 차지샷이 나갔는지
bool SameChargeTiming(const ChargeRun& run, const ChargeRun& base, const std::string& what, std::string& reason) {
    if (run.toStart != base.toStart || run.toFull != base.toFull || !run.releasedCharged) {
        reason = what + ": 누른 틱부터 센 충전이 서서 누른 것과 같은 틱에 Charging·Full 이 되지 않았거나 뗀 틱에 차지샷이 나가지 않았다 (Charging: " +
                 std::to_string(run.toStart) + "/" + std::to_string(base.toStart) + ", Full: " + std::to_string(run.toFull) + "/" +
                 std::to_string(base.toFull) + ")";
        return false;
    }
    return true;
}

// 베기·밀려남처럼 샷 누름을 받지 않는 상태에서 누른 샷 키도 누르고 있으면 그 틱부터 충전을 센다. 스크립트 충전 상수는 옮겨 적지 않고
// 같은 방에서 서서 누른 기준과 충전이 Charging·Full 이 되는 틱 수를 견준다. 그동안 일어나는 상태 전환(베기 끝, 착지)도 셈을 건너뛰지 않는다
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

// 맞고 밀려나는 동안(스크립트 Hurt) 누른 샷 키는 일반 샷 없이 그 틱부터 충전을 센다. 서서 누른 기준과 같은 틱에 Charging·Full 이 되고 뗀 틱에 차지샷이
// 나간다(밀려남이 끝나 공중으로 가는 전환과 착지도 셈을 건너뛰지 않는다). 접촉 피해를 주는 잡몹의 왼쪽 끝에 조금 겹쳐 맞고(밀려난 뒤
// 무적이 끝나도 다시 닿지 않는다), 스크립트가 Hurt 에 들어간 뒤 아직 밀려나는 틱에 누른다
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
    PlaceHurtBoxLeftOf(world, Left((*world.Mobs().begin()).body), -2.0f);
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
        if (player.charge != loomzero::ChargeLevel::None || ChargedShots(world) != 0) {
            reason = "누르고 있음 없이 누른 샷 키가 충전을 세었다 (" + std::to_string(t) + " 틱 뒤 충전 " + ChargeName(player.charge) + ")";
            return false;
        }
        world.Step(Hold(0));
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

}  // namespace

void RunLoomZeroShotTests(int& passed, int& failed) {
    RunTest("LoomZero/door_transition", RunDoorTransitionTest, passed, failed);
    RunTest("LoomZero/shot_fire", RunShotFireTest, passed, failed);
    RunTest("LoomZero/charge_shot", RunChargeShotTest, passed, failed);
    RunTest("LoomZero/charge_timing", RunChargeTimingTest, passed, failed);
    RunTest("LoomZero/shot_fire_interval", RunShotFireIntervalTest, passed, failed);
    RunTest("LoomZero/shot_muzzle", RunShotMuzzleTest, passed, failed);
    RunTest("LoomZero/shot_through_wall", RunShotThroughWallTest, passed, failed);
    RunTest("LoomZero/shot_point_blank_wall", RunShotPointBlankWallTest, passed, failed);
    RunTest("LoomZero/shot_point_blank_mob", RunShotPointBlankMobTest, passed, failed);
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
    RunTest("LoomZero/shot_charge_slash", RunShotChargeSlashTest, passed, failed);
    RunTest("LoomZero/shot_charge_hurt", RunShotChargeHurtTest, passed, failed);
    RunTest("LoomZero/shot_press_without_hold", RunShotPressWithoutHoldTest, passed, failed);
}
