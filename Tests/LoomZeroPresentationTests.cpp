// LoomZero 연출 테스트: 연출 카메라(줌·화면 맞춤·보간), 원경, 소리 조리법·이동·충전·전투·피격 소리와 소리 재생 동사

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

}  // namespace

void RunLoomZeroPresentationTests(int& passed, int& failed) {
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
}
