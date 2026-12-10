// LoomZero 연출 테스트: 연출 카메라(줌·화면 맞춤·보간), 로직 카메라(선행 오프셋·고정 구역·전환), 원경, 소리 조리법·이동·충전·전투·피격 소리와 소리 재생 동사

#include <limits>

#include "LoomZeroTestSupport.h"

using namespace loomzero_test;

namespace {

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
// 세로 시야(칸으로 나누어떨어지지 않는다)에 통째로 드는 줄 수. 이 높이의 고정 구역은 시야보다 낮아 세로로 고정된다
constexpr int kViewRows = loomzero::kViewHeight / kTileSize;

// 시야보다 낮은 고정 구역의 세로 로직 카메라(문서 규칙): 구역 가운데를 화면 가운데에 두고 방 안으로 자른다(방이 시야보다 낮으면 방
// 아래끝을 화면 아래끝에 맞춘다)
int LowZoneCameraY(const loomzero::CameraLock& lock, const loomzero::Room& room) {
    const float viewH = static_cast<float>(loomzero::kViewHeight);
    const float pos = (static_cast<float>(lock.ty) + static_cast<float>(lock.h) * 0.5f) * kTileSize - viewH * 0.5f;
    const float roomH = room.PixelHeight();
    return framework::SnapToPixel(roomH >= viewH ? std::clamp(pos, 0.0f, roomH - viewH) : roomH - viewH);
}

// 줌 아웃해도 방 안에 드는 넓은 방(화면의 3배 너비, 최소 높이의 2배). 플레이어는 바닥 가운데에서 시작한다
std::string WideCameraRoom() {
    const int w = loomzero::kViewTilesX * 3;
    const int h = loomzero::kMinRoomTilesY * 2;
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
    module += DummyGimmickScripts();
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
        const int logicX = ExpectedCamera(b.x + world.CameraLead(), room.PixelWidth(), static_cast<float>(loomzero::kVirtualWidth));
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
    // 그리기 카메라는 축마다 방이 보이는 폭보다 넓으면 방 안으로 자르고, 좁으면 가로는 방을 가운데 두고 세로는 방 아래끝을 화면 아래끝에
    // 맞춘다. 배율은 범위로 자른다.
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
        std::fabs(cam.y - (roomH - cam.Height())) > kEps) {
        reason = "방보다 넓은 화면이 가로로 방을 가운데 두지 않았거나 세로로 방 아래끝에 맞추지 않았다";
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

// --- 로직 카메라: 선행 오프셋과 고정 구역 -------------------------------------------------------------------------

// 잡몹 없는 넓은 평지(화면의 3배 너비, 최소 높이라 시야보다 낮다). 플레이어는 바닥 가운데에서 오른쪽을 보고 시작한다
std::string LeadRoom() {
    const int w = loomzero::kViewTilesX * 3;
    const int h = loomzero::kMinRoomTilesY;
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

// 고정 구역 밖의 로직 카메라: 몸통 가운데 x 에 선행 오프셋을 더한 점과 몸통 가운데 y 를 화면 가운데에 두고 방 끝에서 자른 값이다
bool FollowsLead(const loomzero::World& world) {
    const loomzero::Body& b = world.PlayerState().body;
    const loomzero::Room& room = world.CurrentRoom();
    return world.CameraX() == ExpectedCamera(b.x + world.CameraLead(), room.PixelWidth(), static_cast<float>(loomzero::kVirtualWidth)) &&
           world.CameraY() == ExpectedCamera(b.y, room.PixelHeight(), static_cast<float>(loomzero::kViewHeight));
}

// 선행 오프셋: 시작·다시 시작하면 바라보는 쪽 × cameraLead 로 바로 맞는다. 지금 방향과 반대쪽으로 cameraLeadTurnTicks 틱 이어 달려야 방향이 바뀌고,
// 그 틱부터 틱마다 PerTick(cameraLeadSpeed) 만큼만 옮겨져 반대 크기에 닿는다. 멈추거나 톡 쳐서 뒤돌아 쏘면 그대로다.
// 로직 카메라는 늘 (몸통 x + 오프셋) 기준으로 잘린 값이다
bool RunCameraLeadTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, LeadRoom(), reason)) {
        return false;
    }
    const float lead = kTuning.cameraLead;
    const float step = PerTick(kTuning.cameraLeadSpeed);
    const int turn = std::max(1, kTuning.cameraLeadTurnTicks);
    if (lead <= 0.0f || step <= 0.0f || step >= 2.0f * lead || turn < 2 || kTuning.runSpeed < kTuning.cameraLeadMinSpeed) {
        reason = "검사 배치가 틀렸다: 선행 튜닝이 시험의 전제(크기·빠르기 > 0, 한 틱에 넘어가지 않음, 뒤돌기 틱 2 이상, 달리기가 문턱 이상)를 벗어난다";
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    if (player.body.facing != 1 || world.CameraLead() != lead || !FollowsLead(world)) {
        reason = "시작할 때 선행 오프셋이 바라보는 쪽 크기가 아니거나 로직 카메라가 (몸통 x + 오프셋) 기준이 아니다";
        return false;
    }
    // dir 쪽으로 ticks 틱 달리며 오프셋을 본다. 반대쪽이면 turn 번째 틱부터, 같은 쪽이면 첫 틱부터 dir × lead 로 step 씩 다가간다
    auto run = [&](int dir, int ticks, const char* what) {
        float expected = world.CameraLead();
        const bool reverse = expected * static_cast<float>(dir) < 0.0f;
        for (int t = 1; t <= ticks; ++t) {
            world.Step(Hold(dir));
            if (!reverse || t >= turn) {
                const float target = static_cast<float>(dir) * lead;
                expected = expected < target ? std::min(target, expected + step) : std::max(target, expected - step);
            }
            if (std::fabs(world.CameraLead() - expected) > kEps || !FollowsLead(world)) {
                reason = std::string(what) + ": 틱 " + std::to_string(t) + " 선행 오프셋 " + std::to_string(world.CameraLead()) + "(기대 " +
                         std::to_string(expected) + ")이거나 로직 카메라가 (몸통 x + 오프셋) 기준이 아니다";
                return false;
            }
        }
        return true;
    };
    const int cross = static_cast<int>(std::ceil(2.0f * lead / step));
    if (!run(1, kStayTicks / 4, "오른쪽으로 달리기") || !run(-1, turn + cross, "왼쪽으로 뒤돌아 달리기")) {
        return false;
    }
    if (world.CameraLead() != -lead) {
        reason = "왼쪽으로 달려 반대 크기에 닿지 않았다";
        return false;
    }
    // 멈추면 그대로다
    for (int t = 0; t < kStayTicks / 4; ++t) {
        world.Step(Hold(0));
        if (world.CameraLead() != -lead || !FollowsLead(world)) {
            reason = "멈춘 뒤 선행 오프셋이 바뀌었다";
            return false;
        }
    }
    // 톡 쳐서 뒤돌고(turn 보다 짧게) 서서 쏜다. 바라보는 쪽은 바뀌어도 오프셋은 그대로다
    if (!run(1, turn - 1, "톡 쳐서 뒤돌기")) {
        return false;
    }
    if (player.body.facing != 1) {
        reason = "검사 배치가 틀렸다: 톡 쳐서 뒤돌지 않았다";
        return false;
    }
    world.Step(PressShot());
    for (int t = 0; t < kStayTicks / 4; ++t) {
        world.Step(Hold(0));
        if (world.CameraLead() != -lead || !FollowsLead(world)) {
            reason = "톡 쳐서 뒤돌아 쏘았는데 선행 오프셋이 바뀌었다";
            return false;
        }
    }
    if (!run(1, turn + cross, "오른쪽으로 뒤돌아 달리기") || world.CameraLead() != lead) {
        if (reason.empty()) {
            reason = "오른쪽으로 달려 선행 크기에 닿지 않았다";
        }
        return false;
    }
    // 넘어가는 중에 다시 시작하면 다시 시작 자리의 바라보는 쪽 크기로 바로 맞는다(흐르지 않는다)
    if (!run(-1, turn + 2, "다시 시작 전 뒤돌기") || world.CameraLead() == -lead || player.body.facing != -1) {
        if (reason.empty()) {
            reason = "검사 배치가 틀렸다: 넘어가는 중이 아니다";
        }
        return false;
    }
    world.SetRespawnHere();
    world.RespawnPlayer();
    if (world.CameraLead() != -lead || !FollowsLead(world)) {
        reason = "다시 시작한 뒤 선행 오프셋이 바라보는 쪽 크기로 바로 맞지 않았다: " + std::to_string(world.CameraLead());
        return false;
    }
    world.Reset();
    if (world.CameraLead() != lead || !FollowsLead(world)) {
        reason = "Reset 뒤 선행 오프셋이 시작점의 바라보는 쪽 크기로 바로 맞지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 선행 방향을 끄는 조건: 밀리는 동안(hurtTicks)과 가로 속력이 cameraLeadMinSpeed 보다 작을 때는 방향을 바꾸지 않는다. 뒤돌기 틱을 1 로,
// 문턱을 밀림·달리기 속력에 맞춰 두어 조건이 없으면 바로 방향이 바뀌게 한다(문턱은 같으면 넘은 것으로 본다)
bool RunCameraLeadConditionsTest(std::string& reason) {
    const float lead = kTuning.cameraLead;
    if (kTuning.hurtKnockSpeed <= 0.0f || kTuning.hurtTicks < 2 || lead <= 0.0f) {
        reason = "검사 배치가 틀렸다: 밀림 속력·틱이나 선행 크기가 0 이다";
        return false;
    }
    {
        // 오른쪽을 보고 선 플레이어에게 Walker 가 부딪혀 왼쪽으로 밀린다
        TuningGuard guard;
        loomzero::MutableTuning().cameraLeadTurnTicks = 1;
        loomzero::MutableTuning().cameraLeadMinSpeed = kTuning.hurtKnockSpeed;
        loomzero::World world;
        const std::string room =
            "####################\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#...P.....w........#\n"
            "####################\n";
        if (!MakeWorld(world, room, reason)) {
            return false;
        }
        // 맞은 틱 다음부터 hurtTicks 틱 동안 밀린다. 마지막 밀림 틱에는 물리 뒤 hurtTicks 가 이미 0 이다
        const loomzero::Player& player = world.PlayerState();
        int knocked = 0;
        bool hit = false;
        for (int t = 0; t < kTickLimit && !(hit && player.hurtTicks == 0 && player.body.vx == 0.0f); ++t) {
            world.Step(Hold(0));
            hit = hit || player.hurtTicks > 0;
            if (player.body.vx != 0.0f) {
                ++knocked;
                if (player.body.vx > -kTuning.hurtKnockSpeed + kEps || player.body.facing != 1) {
                    reason = "검사 배치가 틀렸다: 오른쪽을 본 채 왼쪽으로 밀리지 않았다";
                    return false;
                }
            }
            if (world.CameraLead() != lead) {
                reason = "밀리는 동안 선행 방향이 바뀌었다(밀린 틱 " + std::to_string(knocked) + ")";
                return false;
            }
        }
        if (knocked != kTuning.hurtTicks) {
            reason = "검사 배치가 틀렸다: Walker 에 부딪혀 hurtTicks 틱 밀리지 않았다(" + std::to_string(knocked) + ")";
            return false;
        }
    }
    {
        // 달리기 속력이 문턱보다 작으면 왼쪽으로 달려도 그대로고, 문턱과 같으면 바로 바뀐다
        TuningGuard guard;
        loomzero::MutableTuning().cameraLeadTurnTicks = 1;
        loomzero::MutableTuning().cameraLeadMinSpeed = std::nextafter(kTuning.runSpeed, std::numeric_limits<float>::infinity());
        loomzero::World world;
        if (!MakeWorld(world, LeadRoom(), reason)) {
            return false;
        }
        for (int t = 0; t < kStayTicks / 4; ++t) {
            world.Step(Hold(-1));
            if (world.CameraLead() != lead || world.PlayerState().body.vx >= 0.0f) {
                reason = "문턱보다 느리게 달렸는데 선행 방향이 바뀌었다";
                return false;
            }
        }
        loomzero::MutableTuning().cameraLeadMinSpeed = kTuning.runSpeed;
        world.Step(Hold(-1));
        if (std::fabs(world.CameraLead() - (lead - PerTick(kTuning.cameraLeadSpeed))) > kEps) {
            reason = "문턱과 같은 속력으로 달렸는데 선행 방향이 바뀌지 않았다";
            return false;
        }
        return NoRuntimeErrors(world.RuntimeErrors(), reason);
    }
}

// 고정 구역 시험 방: 평지, 바닥 가운데 오른쪽에 화면 크기(가로는 화면과 같고 세로는 시야에 드는 줄 수) 고정 구역이 있다.
// 플레이어는 구역 왼쪽 바깥 바닥에서 시작한다
std::string LockRoom() {
    const int w = loomzero::kViewTilesX * 3;
    const int h = kViewRows + 4;
    std::string text;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const bool wall = x == 0 || x == w - 1 || y == 0 || y == h - 1;
            text += wall ? '#' : (y == h - 2 && x == 10 ? 'P' : '.');
        }
        text += '\n';
    }
    // 바닥 줄 위로 시야에 드는 줄 수, 가로 30칸부터 한 화면 너비
    return text + "\nlock = 30 " + std::to_string(h - 1 - kViewRows) + " " + std::to_string(loomzero::kViewTilesX) + " " +
           std::to_string(kViewRows) + "\n";
}

// 시험이 따로 세는 로직 카메라(문서 규칙): 축마다 (몸통 + 선행) 가운데를 몸통 가운데가 든 구역 안으로, 그다음 방 안으로 자르고,
// 구역이 바뀌면 그 순간 자리에서 cameraLockBlendTicks 틱 동안 smoothstep 으로 섞는다. 반올림은 섞은 뒤에 한다
struct LockModel {
    float x = 0.0f;
    float y = 0.0f;
    int zone = -1;
    float fromX = 0.0f;
    float fromY = 0.0f;
    int k = 0;
    int n = 0;

    static float Axis(float center, float lockMin, float lockSize, float roomSize, float view) {
        float pos = center - view * 0.5f;
        if (lockSize > 0.0f) {
            pos = lockSize >= view ? std::clamp(pos, lockMin, lockMin + lockSize - view) : lockMin + (lockSize - view) * 0.5f;
        }
        return roomSize >= view ? std::clamp(pos, 0.0f, roomSize - view) : roomSize - view;
    }
    static int ZoneAt(const loomzero::Room& room, float px, float py) {
        for (size_t i = 0; i < room.cameraLocks.size(); ++i) {
            const loomzero::CameraLock& l = room.cameraLocks[i];
            const float t = static_cast<float>(kTileSize);
            if (px >= l.tx * t && px < (l.tx + l.w) * t && py >= l.ty * t && py < (l.ty + l.h) * t) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }
    void Goal(const loomzero::World& world, int z, float& gx, float& gy) const {
        const loomzero::Room& room = world.CurrentRoom();
        const loomzero::Body& b = world.PlayerState().body;
        const float t = static_cast<float>(kTileSize);
        const loomzero::CameraLock none{};
        const loomzero::CameraLock& l = z >= 0 ? room.cameraLocks[static_cast<size_t>(z)] : none;
        gx = Axis(b.x + world.CameraLead(), l.tx * t, l.w * t, room.PixelWidth(), static_cast<float>(loomzero::kVirtualWidth));
        gy = Axis(b.y, l.ty * t, l.h * t, room.PixelHeight(), static_cast<float>(loomzero::kViewHeight));
    }
    // 섞지 않고 지금 자리에 맞춘다(시작·다시 시작)
    void Snap(const loomzero::World& world) {
        const loomzero::Body& b = world.PlayerState().body;
        zone = ZoneAt(world.CurrentRoom(), b.x, b.y);
        k = n = 0;
        Goal(world, zone, x, y);
    }
    void Step(const loomzero::World& world) {
        const loomzero::Body& b = world.PlayerState().body;
        const int z = ZoneAt(world.CurrentRoom(), b.x, b.y);
        if (z != zone) {
            zone = z;
            fromX = x;
            fromY = y;
            k = 0;
            n = kTuning.cameraLockBlendTicks;
        }
        float gx = 0.0f;
        float gy = 0.0f;
        Goal(world, z, gx, gy);
        if (k < n) {
            ++k;
            const float t = static_cast<float>(k) / static_cast<float>(n);
            const float s = t * t * (3.0f - 2.0f * t);
            gx = fromX + (gx - fromX) * s;
            gy = fromY + (gy - fromY) * s;
        }
        x = gx;
        y = gy;
    }
    bool Matches(const loomzero::World& world) const {
        return world.CameraX() == framework::SnapToPixel(x) && world.CameraY() == framework::SnapToPixel(y) && world.CameraLockZone() == zone &&
               world.CameraLockBlending() == (k < n);
    }
};

// 고정 구역: 몸통 가운데가 구역에 들면 그 순간 카메라 자리에서 cameraLockBlendTicks 틱 동안 섞여 옮겨지고, 그 뒤 화면 크기 구역에 고정되어 구역 안에서
// 달리고 뛰어도 그대로다. 나가면 다시 섞여 따라가고, 섞는 중에 다시 들면 그 순간 자리에서 다시 섞는다. 다시 시작은 섞지 않고 바로 맞춘다
bool RunCameraLockTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, LockRoom(), reason)) {
        return false;
    }
    const loomzero::Room& room = world.CurrentRoom();
    const int blend = kTuning.cameraLockBlendTicks;
    if (room.cameraLocks.size() != 1 || blend < 2) {
        reason = "검사 배치가 틀렸다: 고정 구역이 하나가 아니거나 섞는 틱이 2 보다 작다";
        return false;
    }
    const loomzero::CameraLock lock = room.cameraLocks.front();
    const int lockX = lock.tx * kTileSize;
    const int lockY = LowZoneCameraY(lock, room);
    const float lockLeft = static_cast<float>(lockX);
    const float lockRight = static_cast<float>((lock.tx + lock.w) * kTileSize);
    LockModel model;
    model.Snap(world);
    if (!model.Matches(world) || world.CameraLockZone() != -1) {
        reason = "시작할 때 로직 카메라가 구역 밖 규칙과 다르다";
        return false;
    }
    const loomzero::Body& b = world.PlayerState().body;
    int tick = 0;
    auto step = [&](const loomzero::Input& in, const char* what) {
        world.Step(in);
        model.Step(world);
        ++tick;
        if (!model.Matches(world)) {
            reason = std::string(what) + ": 틱 " + std::to_string(tick) + " 카메라 (" + std::to_string(world.CameraX()) + ", " +
                     std::to_string(world.CameraY()) + ") 구역 " + std::to_string(world.CameraLockZone()) + (world.CameraLockBlending() ? " 섞는 중" : "") +
                     ", 기대 (" + std::to_string(framework::SnapToPixel(model.x)) + ", " + std::to_string(framework::SnapToPixel(model.y)) + ") 구역 " +
                     std::to_string(model.zone) + (model.k < model.n ? " 섞는 중" : "");
            return false;
        }
        return true;
    };
    // 들어가기: 구역에 든 틱부터 blend 틱 동안 섞이고, 들기 직전 카메라와 구역 카메라는 눈에 띄게 다르다
    int before = world.CameraX();
    while (world.CameraLockZone() < 0) {
        before = world.CameraX();
        if (tick > kTickLimit || !step(Hold(1), "구역으로 달리기")) {
            reason = reason.empty() ? "구역에 들지 못했다" : reason;
            return false;
        }
    }
    if (std::abs(before - lockX) <= 2 * kTileSize || std::abs(world.CameraX() - lockX) <= kTileSize) {
        reason = "검사 배치가 틀렸다: 구역에 들 때 카메라가 구역 카메라와 가깝거나 섞지 않고 옮겨졌다";
        return false;
    }
    // 든 틱이 섞기의 첫 틱이고 blend 번째 틱에 구역 카메라에 닿는다
    for (int t = 2; t <= blend; ++t) {
        if (!step(Hold(1), "들어가며 섞기")) {
            return false;
        }
        if (world.CameraLockBlending() != (t < blend)) {
            reason = "섞기가 cameraLockBlendTicks 틱째에 끝나지 않았다(틱 " + std::to_string(t) + ")";
            return false;
        }
    }
    if (world.CameraLockBlending() || world.CameraX() != lockX || world.CameraY() != lockY) {
        reason = "섞기가 끝났는데 카메라가 화면 크기 구역에 고정되지 않았다";
        return false;
    }
    // 구역 안에서 달리고 뛰어도 그대로다
    const std::vector<loomzero::Input> inside = {Hold(1), PressJump(1), Hold(1, true), Hold(0), Hold(-1), PressJump(-1), Hold(-1, true)};
    for (const loomzero::Input& in : inside) {
        for (int t = 0; t < kStayTicks / 8; ++t) {
            if (!step(in, "구역 안에서 움직이기")) {
                return false;
            }
            if (world.CameraX() != lockX || world.CameraY() != lockY) {
                reason = "화면 크기 구역 안에서 움직였는데 카메라가 움직였다";
                return false;
            }
            if (b.x < lockLeft + kTileSize || b.x > lockRight - kTileSize) {
                reason = "검사 배치가 틀렸다: 구역 안에서 움직이다 구역 끝에 닿았다";
                return false;
            }
        }
    }
    // 나가기: 다시 섞여 따라가고, 다 섞이면 구역 밖 규칙 그대로다
    while (world.CameraLockZone() >= 0) {
        if (tick > kTickLimit || !step(Hold(-1), "구역 밖으로 달리기")) {
            reason = reason.empty() ? "구역을 나가지 못했다" : reason;
            return false;
        }
    }
    for (int t = 1; t < blend; ++t) {
        if (!step(Hold(-1), "나가며 섞기")) {
            return false;
        }
    }
    if (world.CameraLockBlending() || !FollowsLead(world)) {
        reason = "나가며 섞기가 끝났는데 로직 카메라가 구역 밖 규칙과 다르다";
        return false;
    }
    // 섞는 중에 다시 들고 나면 그 순간 자리에서 다시 섞는다
    while (world.CameraLockZone() < 0) {
        if (tick > kTickLimit || !step(Hold(1), "다시 들기")) {
            reason = reason.empty() ? "구역에 다시 들지 못했다" : reason;
            return false;
        }
    }
    for (int t = 0; t < blend / 4; ++t) {
        if (!step(Hold(1), "다시 들어 섞기")) {
            return false;
        }
    }
    bool restarted = false;
    for (int t = 0; t < blend * 3; ++t) {
        const bool wasBlending = world.CameraLockBlending();
        if (!step(Hold(-1), "섞는 중에 나가기")) {
            return false;
        }
        restarted = restarted || (wasBlending && world.CameraLockZone() < 0);
    }
    if (!restarted) {
        reason = "검사 배치가 틀렸다: 섞는 중에 구역을 나가지 못했다";
        return false;
    }
    // 구역 안에서 다시 시작하면 섞지 않고 구역 카메라에 바로 맞는다
    world.TeleportPlayer(lockLeft + static_cast<float>(lock.w * kTileSize) * 0.5f, b.y);
    world.SetRespawnHere();
    world.RespawnPlayer();
    model.Snap(world);
    if (world.CameraLockZone() != 0 || world.CameraLockBlending() || world.CameraX() != lockX || world.CameraY() != lockY) {
        reason = "구역 안에서 다시 시작했는데 카메라가 구역 카메라에 바로 맞지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 고정 구역의 크기 규칙: 화면보다 큰 구역은 화면이 구역 안에 머물게 자르고(구역 끝까지는 따라간다), 화면보다 작은 구역은 구역 가운데를 화면
// 가운데에 둔다. 그 뒤 방 안으로 자른다. 다시 시작은 섞지 않으므로 그 자리의 값이 바로 나온다
bool RunCameraLockSizesTest(std::string& reason) {
    // 60x18 칸. 왼쪽 위 큰 구역(바닥 위 턱에 선다)과 오른쪽 아래 작은 구역(바닥에 선다)
    std::string text;
    for (int y = 0; y < 18; ++y) {
        for (int x = 0; x < 60; ++x) {
            const bool wall = x == 0 || x == 59 || y == 0 || y == 17 || (y >= 12 && x >= 5 && x <= 34);
            text += wall ? '#' : (y == 11 && x == 10 ? 'P' : '.');
        }
        text += '\n';
    }
    text += "\nlock = 5 1 30 13\nlock = 42 13 10 4\n";
    loomzero::World world;
    if (!MakeWorld(world, text, reason)) {
        return false;
    }
    const loomzero::Room& room = world.CurrentRoom();
    const float t = static_cast<float>(kTileSize);
    const float viewW = static_cast<float>(loomzero::kVirtualWidth);
    const float viewH = static_cast<float>(loomzero::kViewHeight);
    const float lead = kTuning.cameraLead;
    const loomzero::CameraLock big = room.cameraLocks[0];
    const loomzero::CameraLock small = room.cameraLocks[1];
    if (big.w * t <= viewW || big.h * t <= viewH || small.w * t >= viewW || small.h * t >= viewH || lead >= t * 4.0f) {
        reason = "검사 배치가 틀렸다: 큰 구역이 화면보다 크지 않거나 작은 구역이 화면보다 작지 않거나 선행이 너무 크다";
        return false;
    }
    // feetY 에 발을 두고 몸통 가운데 x 에서 다시 시작해 카메라를 본다
    auto respawnAt = [&](float x, float feetY, int expectX, int expectY, int zone, const char* what) {
        world.TeleportPlayer(x, feetY - kTuning.playerHeight * 0.5f);
        world.SetRespawnHere();
        world.RespawnPlayer();
        if (world.CameraLockZone() != zone || world.CameraLockBlending() || world.CameraX() != expectX || world.CameraY() != expectY) {
            reason = std::string(what) + ": 카메라 (" + std::to_string(world.CameraX()) + ", " + std::to_string(world.CameraY()) + ") 구역 " +
                     std::to_string(world.CameraLockZone()) + ", 기대 (" + std::to_string(expectX) + ", " + std::to_string(expectY) + ") 구역 " +
                     std::to_string(zone);
            return false;
        }
        return true;
    };
    // 큰 구역: 세로는 턱 위 몸통을 따르면 구역 아래끝을 넘으므로 구역 아래끝에서 화면 높이 위로 잘린다(구역 밖이라면 따라갔을 값과 다르다)
    const float ledgeFeet = 12.0f * t;
    const float bodyY = ledgeFeet - kTuning.playerHeight * 0.5f;
    const int bigY = framework::SnapToPixel((big.ty + big.h) * t - viewH);
    if (bigY == ExpectedCamera(bodyY, room.PixelHeight(), viewH)) {
        reason = "검사 배치가 틀렸다: 큰 구역이 세로 카메라를 바꾸지 않는다";
        return false;
    }
    const float bigLeft = big.tx * t;
    const float bigRight = (big.tx + big.w) * t;
    const float midX = bigLeft + viewW * 0.5f;
    if (!respawnAt(bigLeft + t, ledgeFeet, framework::SnapToPixel(bigLeft), bigY, 0, "큰 구역 왼쪽 끝") ||
        !respawnAt(midX, ledgeFeet, framework::SnapToPixel(midX + lead - viewW * 0.5f), bigY, 0, "큰 구역 가운데") ||
        !respawnAt(bigRight - t, ledgeFeet, framework::SnapToPixel(bigRight - viewW), bigY, 0, "큰 구역 오른쪽 끝")) {
        return false;
    }
    // 작은 구역: 가운데를 화면 가운데에 두고, 세로는 방 아래끝에서 잘린다
    const float floorFeet = 17.0f * t;
    const float smallCenterX = (small.tx + small.w * 0.5f) * t;
    const int smallX = framework::SnapToPixel(smallCenterX - viewW * 0.5f);
    const int smallY = framework::SnapToPixel(std::min((small.ty + small.h * 0.5f) * t - viewH * 0.5f, room.PixelHeight() - viewH));
    if (!respawnAt(small.tx * t + t, floorFeet, smallX, smallY, 1, "작은 구역 왼쪽") ||
        !respawnAt((small.tx + small.w) * t - t, floorFeet, smallX, smallY, 1, "작은 구역 오른쪽")) {
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 문 전환의 끝 카메라는 들어와 멈출 자리에서 로직 카메라 규칙(선행 오프셋·고정 구역)으로 정한다. 들어온 자리가 화면 크기 고정 구역 안인 방으로 넘어가면
// 스크롤이 구역 카메라에서 끝나고, 닫힘 끝과 그다음 틱에도 카메라가 그대로다(섞지 않는다)
bool RunCameraLockTransitionTest(std::string& reason) {
    const std::string a =
        "####################\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................#\n"
        "#..................|\n"
        "#..................|\n"
        "#.P................|\n"
        "####################\n"
        "\n"
        "right = B\n";
    // 24x24 칸. 왼쪽 문(A 문과 같은 세 칸)은 가운데 높이이고 문 아래 턱에 내려선다. 문 앞 화면 크기(세로는 시야에 드는 줄 수) 구역이 고정 구역이다
    std::string b;
    for (int y = 0; y < 24; ++y) {
        for (int x = 0; x < 24; ++x) {
            const bool door = x == 0 && y >= 11 && y <= 13;
            const bool wall = x == 23 || y == 0 || y == 23 || (x == 0 && !door) || (y == 14 && x <= 8);
            b += door ? '|' : (wall ? '#' : '.');
        }
        b += '\n';
    }
    b += "\nleft = A\nlock = 0 6 " + std::to_string(loomzero::kViewTilesX) + " " + std::to_string(kViewRows) + "\n";
    loomzero::World world;
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) || !world.LoadRooms({{"A", a}, {"B", b}}, err)) {
        reason = err;
        return false;
    }
    const loomzero::Room* to = FindRoom(world, "B");
    const loomzero::CameraLock lock = to->cameraLocks.front();
    // 구역 너비는 화면과 같아 구역 왼쪽 끝에, 높이는 시야보다 낮아 구역 가운데에 화면 가운데가 온다
    const int lockX = lock.tx * kTileSize;
    const int lockY = LowZoneCameraY(lock, *to);
    if (lock.h * kTileSize >= loomzero::kViewHeight) {
        reason = "검사 배치가 틀렸다: 구역이 시야보다 낮지 않다";
        return false;
    }
    if (!StepUntilTransition(world, 1)) {
        reason = "문 전환이 시작되지 않았다";
        return false;
    }
    while (Phase(world) == loomzero::TransitionPhase::Opening) {
        world.Step(Hold(1));
    }
    const loomzero::Transition& tr = world.CurrentTransition();
    const loomzero::Body& body = world.PlayerState().body;
    // 고정 구역이 없었다면 세로 카메라는 몸통 가운데를 따랐을 것이다(구역이 끝 카메라를 바꾸는지 보는 전제)
    if (ExpectedCamera(body.y, to->PixelHeight(), static_cast<float>(loomzero::kViewHeight)) == lockY ||
        to->CameraLockAt(tr.endX, body.y) != 0) {
        reason = "검사 배치가 틀렸다: 들어온 자리가 구역 밖이거나 구역이 세로 카메라를 바꾸지 않는다";
        return false;
    }
    if (static_cast<int>(tr.endCameraX) != lockX || static_cast<int>(tr.endCameraY) != lockY) {
        reason = "끝 카메라가 들어온 자리의 고정 구역 카메라가 아니다: (" + std::to_string(tr.endCameraX) + ", " + std::to_string(tr.endCameraY) + ")";
        return false;
    }
    int lastX = world.CameraX();
    int lastY = world.CameraY();
    while (Phase(world) != loomzero::TransitionPhase::None) {
        lastX = world.CameraX();
        lastY = world.CameraY();
        world.Step(Hold(0));
    }
    if (lastX != lockX || lastY != lockY || world.CameraX() != lockX || world.CameraY() != lockY || world.CameraLockZone() != 0 ||
        world.CameraLockBlending()) {
        reason = "닫힘 끝에서 카메라가 튀었거나 섞기 시작했다";
        return false;
    }
    world.Step(Hold(0));
    if (world.CameraX() != lockX || world.CameraY() != lockY || world.CameraLockBlending()) {
        reason = "전환 다음 틱에 카메라가 튀었다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 프로젝트의 개발 방 Arena: Entry 가 있는 복도 끝의 아레나에 화면 크기 고정 구역이 하나 있다. 워프해 복도에서 아레나로 걸어 들어가면 섞인 뒤 구역에
// 고정되고(복도에서와 다른 화면이다), 아레나 안에서 좌우로 달려도 그대로다
bool RunCameraLockArenaTest(std::string& reason) {
    loomzero::World world;
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) ||
        !world.LoadRoomDirectory(fs::path(LOOM_LOOMZERO_DIR) / "Rooms", err)) {
        reason = err;
        return false;
    }
    const int arena = world.FindRoomIndex("Arena");
    if (arena < 0) {
        reason = "Arena 방이 없다";
        return false;
    }
    world.WarpToRoom(arena);
    const loomzero::Room& room = world.CurrentRoom();
    if (world.CurrentRoomIndex() != arena || room.entryTx < 0 || room.cameraLocks.size() != 1 ||
        room.cameraLocks.front().w * kTileSize > loomzero::kVirtualWidth || room.cameraLocks.front().h * kTileSize > loomzero::kViewHeight ||
        world.CameraLockZone() != -1) {
        reason = "Arena 에 Entry 와 화면 이하 크기 고정 구역 하나가 없거나 Entry 가 구역 안이다";
        return false;
    }
    const loomzero::CameraLock lock = room.cameraLocks.front();
    const int lockX = lock.tx * kTileSize;
    const int lockY = LowZoneCameraY(lock, room);
    int corridorX = world.CameraX();
    int corridorY = world.CameraY();
    int t = 0;
    for (; t < kTickLimit && world.CameraLockZone() < 0; ++t) {
        corridorX = world.CameraX();
        corridorY = world.CameraY();
        world.Step(Hold(1));
    }
    if (world.CameraLockZone() != 0 || (corridorX == lockX && corridorY == lockY)) {
        reason = "복도에서 아레나로 걸어 들어가지 못했거나 복도 화면이 아레나 화면과 같다";
        return false;
    }
    for (int k = 0; k < kTuning.cameraLockBlendTicks; ++k) {
        world.Step(Hold(1));
    }
    if (world.CameraX() != lockX || world.CameraY() != lockY) {
        reason = "아레나에 들어가 섞인 뒤 카메라가 구역에 고정되지 않았다";
        return false;
    }
    for (const int dir : {1, -1, 1}) {
        for (int k = 0; k < kStayTicks / 2; ++k) {
            world.Step(Hold(dir));
            if (world.CameraX() != lockX || world.CameraY() != lockY || world.CameraLockZone() != 0) {
                reason = "아레나 안에서 좌우로 달렸는데 카메라가 움직였거나 구역을 나갔다";
                return false;
            }
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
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
    switch (player.charge) {
        case loomzero::ChargeLevel::Charging: return loomzero::SfxLoop::Charging;
        case loomzero::ChargeLevel::Full: return loomzero::SfxLoop::Charged;
        default: return loomzero::SfxLoop::None;
    }
}

// level 이 Full 에 닿을 때까지 input 으로 돌리며 틱마다 루프 효과음이 충전 단계를 따르는지, 충전 완료 소리가 Full 이 된 틱에만 한 번 나는지 본다.
// 다 찬 뒤에도 몇 틱 더 누르고 있어 소리가 다시 나지 않는지 본다
bool ChargeUntilFull(loomzero::World& world, const loomzero::Input& input, const loomzero::ChargeLevel& level, std::string& reason) {
    bool sawCharging = false;
    for (int t = 0; t < kTickLimit && level != loomzero::ChargeLevel::Full; ++t) {
        const std::vector<loomzero::Sfx> ev = StepSfx(world, input);
        if (CountSfx(ev, loomzero::Sfx::ChargeReady) != (level == loomzero::ChargeLevel::Full ? 1 : 0)) {
            reason = "충전 완료 소리가 다 찬 틱에만 한 번 나지 않았다: " + SfxList(ev);
            return false;
        }
        if (world.CurrentLoop() != ExpectedLoop(world.PlayerState())) {
            reason = "루프 효과음이 충전 단계를 따르지 않는다";
            return false;
        }
        sawCharging = sawCharging || world.CurrentLoop() == loomzero::SfxLoop::Charging;
    }
    if (level != loomzero::ChargeLevel::Full || !sawCharging) {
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
// (모으는 중 Charging, 다 모음 Charged, 없으면 None). 베기 키는 모으지 않아 오래 누르고 있어도 루프·충전 완료 소리가 없고 떼도 소리가 없다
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
    // 세이버: 누르는 순간의 1타는 Slash 이고, 누르고 있는 동안 루프·충전 완료 소리가 없으며 떼도 소리가 나지 않는다
    ev = StepSfx(world, PressHoldAttack());
    if (CountSfx(ev, Sfx::Slash) != 1 || player.swing.tag != "slash1") {
        reason = "베기를 누른 틱에 1타가 나가면서 Slash 소리가 한 번 나지 않았다: " + SfxList(ev);
        return false;
    }
    for (int t = 0; t < kStayTicks; ++t) {
        ev = StepSfx(world, HoldAttack());
        if (CountSfx(ev, Sfx::ChargeReady) != 0 || world.CurrentLoop() != loomzero::SfxLoop::None) {
            reason = "베기 키를 누르고 있는데 충전 루프나 충전 완료 소리가 났다: " + SfxList(ev);
            return false;
        }
    }
    ev = StepSfx(world, Hold(0));
    if (!ev.empty() || world.IsSwinging()) {
        reason = "오래 누른 베기 키를 뗐는데 소리가 나거나 베기가 나갔다: " + SfxList(ev);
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
                if (s == Sfx::Slash || s == Sfx::SlashFinish) {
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
        if (!world.SpawnDebugMob("VoltHunter", 12.0f * kTileSize, kFloorTop)) {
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

}  // namespace

void RunLoomZeroPresentationTests(int& passed, int& failed) {
    RunTest("LoomZero/camera_zoom_script", RunCameraZoomScriptTest, passed, failed);
    RunTest("LoomZero/camera_view_fit", RunCameraViewFitTest, passed, failed);
    RunTest("LoomZero/camera_tween", RunCameraTweenTest, passed, failed);
    RunTest("LoomZero/camera_lead", RunCameraLeadTest, passed, failed);
    RunTest("LoomZero/camera_lead_conditions", RunCameraLeadConditionsTest, passed, failed);
    RunTest("LoomZero/camera_lock", RunCameraLockTest, passed, failed);
    RunTest("LoomZero/camera_lock_sizes", RunCameraLockSizesTest, passed, failed);
    RunTest("LoomZero/camera_lock_transition", RunCameraLockTransitionTest, passed, failed);
    RunTest("LoomZero/camera_lock_arena", RunCameraLockArenaTest, passed, failed);
    RunTest("LoomZero/backdrop_room", RunBackdropRoomTest, passed, failed);
    RunTest("LoomZero/backdrop_placement", RunBackdropPlacementTest, passed, failed);
    RunTest("LoomZero/sfx_recipes", RunSfxRecipesTest, passed, failed);
    RunTest("LoomZero/move_sfx", RunMoveSfxTest, passed, failed);
    RunTest("LoomZero/charge_sfx", RunChargeSfxTest, passed, failed);
    RunTest("LoomZero/combat_sfx", RunCombatSfxTest, passed, failed);
    RunTest("LoomZero/hurt_sfx", RunHurtSfxTest, passed, failed);
    RunTest("LoomZero/play_sfx_verb", RunPlaySfxVerbTest, passed, failed);
}
