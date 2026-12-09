// LoomZero 화면 확인용 캡처 도구(데스크톱 전용). 숨긴 창에서 정해진 입력으로 월드를 돌려 정해진 틱의 화면을 한 장의 PNG 시트로 모은다.
// 게임과 같은 HDR 캔버스·블룸 설정(BloomSettings)과 UI 레이어(kUiScale)로 그리고 화면 배율 kFrameScale 에서 최종 패스를 거친 화면을 찍는다.
// 사용: loom_loomzero_capture [slash|saber|shot|hurt|climb|pit|turret|boss|spike|checkpoint|practice|cut|justdash|mark|zoom|outdoor|camera] <출력.png>. 장면을 주지 않으면 시작 방을 오른쪽으로 달리고(막히면 점프·벽점프, 정해진 틱에 대시,
// 바로 앞에 잡몹이 있으면 베기를 연달아 누른다), slash 는 Stage2 왼쪽 문 앞에 서서 다가오는 잡몹을 땅 베기 2연타로 쓰러뜨린 뒤 뛰어
// 공중 베기를 하고, 베기 태그·프레임이 바뀌거나 잡몹이 맞을 때마다 판정 테두리를 덧그려 찍는다.
// saber 는 고정한 작은 방에서 땅 베기 3연타, 대시 베기, 버스터와 함께 모은 차지 베기, 벽 베기를 차례로 쓰고, 그 베기 태그·프레임이 바뀔 때와
// 충전 단계가 오를 때, 다 모은 뒤 불꽃이 도는 동안 판정 테두리를 덧그려 찍는다.
// shot 은 같은 자리에서 일반 샷을 몇 발 쏜 뒤 샷 키를 눌러 모았다가 떼어 차지샷을 내는 모습을 정해진 틱에 찍는다.
// hurt 는 시작점에서 베기 없이 오른쪽으로 달려 잡몹과 부딪히고, 처음 맞은 틱부터 정해진 틱 뒤의 화면(피격 색수차가 줄어드는 모습)을 찍는다.
// climb 은 Stage2 오른쪽 문으로 세로로 긴 Shaft 에 들어가 오른쪽 벽을 벽점프로 올라 위쪽 턱에 선 뒤 턱에서 떨어져 바닥으로 내려오고,
// 전환 스크롤과 카메라가 위아래로 일정 거리 움직일 때마다 찍는다. pit 은 Shaft 위쪽 출구로 Stage3 에 들어가 바닥 구덩이에 떨어져
// 쓰러지고 방 입구에서 다시 시작하는 모습을 찍는다. turret 은 고정한 작은 방에서 닫힌 포대에 샷을 쏴 튕겨 내고, 가까이 가 포대가 열려
// 탄을 쏘고 그 탄에 맞는 모습(적 탄이 날아오는 장과 맞은 장은 판정 테두리와 함께)을 찍는다. boss 는 Boss 방 왼쪽 문 앞에서 보스에게 샷을 쏘며 뛰어 피하고 보스가 뿔로 찌르게 한 뒤 보스를 쓰러뜨리고,
// 보스 등장(체력 칸)과 등장 줌, 적 탄이 날아가는 모습, 뿔 찌르기(판정 테두리와 함께), 폭발, 처치 뒤 문이 열린 모습을 찍는다.
// spike 는 고정한 작은 방(바닥·천장·벽 가시 띠)에서 오른쪽으로 달려 바닥 가시 위로 뛰어 내려앉아 쓰러지고 다시 시작하는 모습을 찍는다.
// checkpoint 는 시작 방 Stage1 에서 무적으로 달려 체크포인트를 밟고(꺼진 등, 밟은 틱의 판정 테두리, 켜진 등), 무적을 끄고 체력을 1 로 줄여 앞의 잡몹에게
// 맞아 쓰러진 뒤 체크포인트 자리에서 다시 시작하는 모습을 찍는다.
// practice 는 프로젝트의 Practice 방으로 워프해(WarpToRoom) 표적이 플레이어를 겨냥해 쏘게 하고(godMode·무적 켬), 디버그로 Walker 와 Turret 을 띄운 뒤
// 플레이어가 Walker 에게 다가가 샷과 베기를 하는 모습을 찍는다(방 전체, 날아가는 적 탄, 맞는 모습).
// cut 은 고정한 작은 방에서 표적이 곧은 탄을 쏘게 하고, 탄이 몸통 앞에 올 때마다 베어 Normal 탄을 몇 번 지운 뒤 못 베는 Hard 탄으로 바꿔
// 같은 식으로 벤다. Normal 탄을 지운 틱과 처음 지운 뒤 불꽃이 퍼지는 모습, Hard 탄이 베기 상자에 튕긴 틱과 상자를 지나 몸으로 가는 모습,
// Hard 탄에 맞은 틱을 찍는다(지운 틱·튕긴 틱·맞은 틱은 판정 테두리와 함께).
// justdash 는 고정한 작은 방에서 표적이 곧은 탄을 쏘게 하고, 첫 탄은 가까이 왔을 때 탄 쪽으로 대시해 회피 창 안에 겹치게 해 저스트 대시에 성공하고,
// 성공 무적·창 간격이 끝난 뒤 오는 탄은 멀 때 일찍 대시해 창이 지난 뒤 겹치게 해 맞는다. 성공 전에는 샷 키를 누르지 않고, 성공으로 쥔 다 모은 충전
// (즉시 풀차지)은 잔상을 다 찍은 뒤 샷 키를 한 번 눌러 차지샷으로 쏜다. 두 대시를 시작한 틱, 성공한 틱과 히트스톱, 히트스톱이 끝나 충전을 쥔 틱,
// 옅어지는 잔상(성공 무적 반짝임), 쥔 충전을 쏜 직후, 둘째 대시의 창이 닫힌 틱, 맞은 틱을 찍는다.
// mark 는 고정한 작은 방에서 쏘지 않는 표적에게 차지샷을 맞혀 표식을 걸고, 걸어가 베어 표식을 격발한 뒤, 그 자리에서 다시 차지샷으로 표식을 걸고
// 베지 않고 기다린다. 표식이 걸린 틱과 조준 틀이 숨 쉬는 모습, 격발한 틱과 격발 불꽃이 퍼지는 모습, 기다린 표식이 깜빡이는 구간과 꺼진 뒤를 찍는다.
// zoom 은 시작 방에서 연출 카메라를 시험한다: 멀리서 원래 화면으로 들어오는 줌 아웃, 달리다 잡몹(없으면 플레이어)을 당겨 보는 줌 인과 되돌아오기,
// 방 밖까지 보이는 큰 줌 아웃을 로직 화면 테두리와 함께 찍는다.
// outdoor 는 원경이 있는 야외 방 Outdoor 로 워프해 원경을 시험한다: 축소 배율에서 원래 화면으로 들어온 뒤 오른쪽으로 달려 언덕을 넘고
// (레이어가 깊이마다 다르게 흐르고 카메라를 따라 위아래로 움직인다), 달리는 채로 크게 줄였다가 돌아오는 모습을 찍는다.
// camera 는 로직 카메라를 시험한다: 시작 방에서 오른쪽으로 달려 카메라가 앞서 가고, 톡 쳐서 뒤돌아 쏴도 그대로이며, 왼쪽으로 이어 달리면 선행 오프셋이
// 반대쪽으로 넘어가는 모습을 찍고, 개발 방 Arena 로 워프해 복도에서 아레나로 걸어 들어가 고정 구역에 섞여 고정되고 아레나 안에서 좌우로 달려도 화면이
// 그대로인 모습을 로직 화면 테두리(고정 구역 사각형 포함)와 함께 찍는다.
// saber·turret·pit·climb·boss·spike·checkpoint·practice·cut·justdash·mark·zoom·outdoor·camera 는 기대한 움직임이 나오지 않으면 실패(종료 코드 1)다
// 장면이 World 의 개발 API(연습 설정·워프·디버그 스폰)를 쓰므로 개발 구성 전용이다
#ifndef LOOM_DEV
#error "개발 구성(Debug·RelWithDebInfo)에서만 빌드한다"
#endif
#include "CaptureCommon.h"
#include "TuningData.h"

namespace capture {
namespace {

constexpr int kSheetColumns = 3;
constexpr int kFrameScale = 2;
// 이 틱에 대시를 누른다(땅에 있을 때만 나간다)
constexpr std::array<int, 2> kDashTicks{30, 280};
// 달리기 장면은 잡몹 몸통이 플레이어 몸통 앞 이 거리(픽셀) 안에 있으면 kAttackPeriod 틱마다 베기를 누른다
constexpr float kAttackReach = 20.0f;
constexpr int kAttackPeriod = 8;
// 전환 스크롤을 찍는 간격(틱)
constexpr int kScrollCaptureEvery = 16;

}  // namespace

// 바라보는 쪽 앞에서 가장 가까운 살아 있는 잡몹 몸통까지의 틈(픽셀). 높이가 겹치는 잡몹만 보고, 없으면 큰 값이다
float GapToMobAhead(const loomzero::World& world) {
    const loomzero::Body& p = world.PlayerState().body;
    float best = 1.0e9f;
    for (const loomzero::Mob& mob : world.Mobs()) {
        const loomzero::Body& m = mob.body;
        if (loomzero::Bottom(m) <= loomzero::Top(p) || loomzero::Top(m) >= loomzero::Bottom(p)) {
            continue;
        }
        const float gap = p.facing > 0 ? loomzero::Left(m) - loomzero::Right(p) : loomzero::Left(p) - loomzero::Right(m);
        if (gap >= -m.w) {
            best = std::min(best, gap);
        }
    }
    return best;
}

// 오른쪽으로 달리다 앞으로 나아가지 못하면 점프를 누른다. 땅에서는 점프, 벽에 붙은 공중에서는 벽점프가 된다. 점프 키는 계속 누르고 있는다.
// 바로 앞에 잡몹이 있으면 kAttackPeriod 틱마다 베기를 누른다(땅이면 2연타로 이어진다)
loomzero::Input RunRightBot(const loomzero::World& world, float lastX, int tick) {
    const loomzero::Body& body = world.PlayerState().body;
    loomzero::Input in;
    in.moveX = 1;
    in.jumpPressed = body.x <= lastX && !world.IsSwinging();
    in.jumpHeld = true;
    for (int at : kDashTicks) {
        in.dashPressed = in.dashPressed || tick == at;
    }
    in.attackPressed = GapToMobAhead(world) <= kAttackReach && tick % kAttackPeriod == 0;
    return in;
}

// 지금 방의 첫 살아 있는 잡몹. 없으면 nullptr
const loomzero::Mob* FirstMob(const loomzero::World& world) {
    auto it = world.Mobs().begin();
    return it != world.Mobs().end() ? &*it : nullptr;
}

// 이름이 name 인 방의 side 쪽(-1 왼쪽, 1 오른쪽) 문 앞으로 옮기고 그 자리를 다시 시작 자리로 삼는다. 방이나 그쪽 문이 없으면 false
bool WarpToDoor(loomzero::World& world, std::string_view name, int side) {
    const auto& rooms = world.Rooms();
    for (size_t i = 0; i < rooms.size(); ++i) {
        const loomzero::Room& room = rooms[i];
        const loomzero::Door* door = room.name == name ? room.DoorOn(side) : nullptr;
        if (door == nullptr) {
            continue;
        }
        // 몸통 옆면을 문 칸의 안쪽 면에, 발을 문 아래끝 바로 아래 칸의 윗면에 둔다
        const float w = loomzero::kTuning.playerWidth;
        const float x = side < 0 ? framework::CenterFromMinEdge(framework::TileOrigin(1, loomzero::kTileSize), w)
                                 : framework::CenterFromMaxEdge(framework::TileOrigin(room.width - 1, loomzero::kTileSize), w);
        const float feet = framework::TileOrigin(door->ty1 + 1, loomzero::kTileSize);
        world.WarpTo(static_cast<int>(i), x, feet - loomzero::kTuning.playerHeight * 0.5f);
        return true;
    }
    return false;
}

std::unique_ptr<Scene> MakeScene(std::string_view name) {
    for (auto make : {MakeBasicScene, MakeEnemyScene, MakeDodgeScene, MakeRoomScene}) {
        if (std::unique_ptr<Scene> scene = make(name)) {
            return scene;
        }
    }
    return nullptr;
}

}  // namespace capture

int main(int argc, char** argv) {
    using namespace capture;
    const std::string_view sceneName = argc == 3 ? std::string_view(argv[1]) : std::string_view{};
    std::unique_ptr<Scene> scenePtr = MakeScene(sceneName);
    if (argc < 2 || argc > 3 || scenePtr == nullptr) {
        std::fprintf(stderr, "사용: loom_loomzero_capture [slash|saber|shot|hurt|climb|pit|turret|boss|spike|checkpoint|practice|cut|justdash|mark|zoom|outdoor|camera] <출력.png>\n");
        return 2;
    }
    Scene& scene = *scenePtr;
    const char* outPath = argv[argc - 1];
    // 방을 읽을 때 플레이어를 튜닝 크기로 세우므로 튜닝을 먼저 읽는다
    const std::filesystem::path dir = framework::DesktopAssetDir(LOOM_LOOMZERO_DIR);
    std::string err;
    if (!loomzero::LoadTuning(dir / "Data", err)) {
        std::fprintf(stderr, "튜닝 로드 실패: %s\n", err.c_str());
        return 1;
    }
    loomzero::RenderOverlay overlay;
    overlay.hitBoxes = scene.ShowBoxes();
    overlay.logicFrame = scene.LogicFrame();
    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(FLAG_WINDOW_HIDDEN);
    InitWindow(loomzero::kVirtualWidth, loomzero::kVirtualHeight, "loom_loomzero_capture");
    framework::LoadDebugFont();  // 게임처럼 오류 띠를 한글 디버그 글꼴로 그린다

    loomzero::World world;
    loomzero::SpriteSheet art;
    // 고정 방을 쓰는 장면은 프로젝트 방 대신 고정한 작은 방 하나를 쓴다
    const bool fixedRoom = !scene.FixedRoomName().empty();
    const bool roomsLoaded = fixedRoom ? true : world.LoadRoomDirectory(dir / "Rooms", err);
    if (!roomsLoaded || !world.LoadScripts(dir / "Scripts", err) ||
        (fixedRoom && !world.LoadRoomText(scene.FixedRoomName(), scene.FixedRoomText(), err)) ||
        !world.LoadSprites(dir / "Assets", err) || !art.Load(dir, world.Sprites(), err)) {
        std::fprintf(stderr, "리소스 로드 실패: %s\n", err.c_str());
        framework::UnloadDebugFont();
        CloseWindow();
        return 1;
    }
    if (!scene.Setup(world)) {
        art.Unload();
        framework::UnloadDebugFont();
        CloseWindow();
        return 1;
    }

    int code = 0;
    RenderTexture2D screen = LoadRenderTexture(loomzero::kVirtualWidth * kFrameScale, loomzero::kVirtualHeight * kFrameScale);
    {
        framework::Canvas canvas(loomzero::kVirtualWidth, loomzero::kVirtualHeight, true, loomzero::BloomSettings());
        canvas.SetUiScale(loomzero::kUiScale);
        framework::FrameSheet sheet(kSheetColumns, 1);
        float lastX = -1.0f;
        bool sceneDone = false;
        for (int tick = 1; !sceneDone; ++tick) {
            const int limit = scene.TickLimit();
            if (tick > (limit > 0 ? limit : scene.CaptureTicks().back())) {
                break;
            }
            const loomzero::Input in = scene.Bot(world, tick, lastX);
            scene.BeforeStep(world, tick);
            lastX = world.PlayerState().body.x;
            const int hpBefore = world.PlayerState().hp;
            const bool deadBefore = world.PlayerState().deadTicks > 0;
            const loomzero::TransitionPhase phaseBefore = world.CurrentTransition().phase;
            const size_t explosionsBefore = world.Explosions().size();
            const int dodgeInvulnBefore = world.PlayerState().dodgeInvulnTicks;  // justdash 장면: 성공 무적이 새로 걸렸는지 본다
            // justdash 장면: 차지샷이 새로 나갔는지 본다
            const auto chargedBefore = std::count_if(world.Shots().begin(), world.Shots().end(), [](const loomzero::Shot& s) { return s.charged; });
            const int markBefore = FirstMob(world) != nullptr ? FirstMob(world)->markTicks : 0;  // mark 장면: 표식이 새로 걸리거나 꺼졌는지 본다
            int flashBefore = 0;
            for (const loomzero::Mob& mob : world.Mobs()) {
                flashBefore += mob.flashTicks;
            }
            world.Step(in);
            const std::span<const int> captureTicks = scene.CaptureTicks();
            TickResult result;
            result.capture = std::find(captureTicks.begin(), captureTicks.end(), tick) != captureTicks.end();
            result.showBoxes = scene.ShowBoxes();
            const loomzero::Player& player = world.PlayerState();
            const std::string tag(player.anim.animator.Current());
            const int frame = player.anim.animator.ClipFrame();
            // 이번 틱에 잡몹이 맞았는지(번쩍임이 새로 켜졌거나 쓰러져 폭발이 생겼다)
            int flashAfter = 0;
            for (const loomzero::Mob& mob : world.Mobs()) {
                flashAfter += mob.flashTicks;
            }
            const bool killed = world.Explosions().size() > explosionsBefore;
            const bool hit = killed || flashAfter > flashBefore;
            const loomzero::Transition& transition = world.CurrentTransition();
            // 전환 스크롤의 첫 틱부터 kScrollCaptureEvery 틱마다, 그리고 전환이 끝난 틱
            const bool scrollShot = (transition.phase == loomzero::TransitionPhase::Scrolling && transition.tick % kScrollCaptureEvery == 1) ||
                                    (phaseBefore != loomzero::TransitionPhase::None && transition.phase == loomzero::TransitionPhase::None);
            // D 대시(대시 점프 포함), W 벽 미끄럼, X 베는 중, 문 전환 중이면 O 열림·S 스크롤·C 닫힘
            const char* motion = player.dashTicks > 0 || player.dashJump ? " D" : (player.wallSliding ? " W" : "");
            if (world.IsSwinging()) {
                motion = " X";
            }
            switch (world.CurrentTransition().phase) {
                case loomzero::TransitionPhase::Opening: motion = " O"; break;
                case loomzero::TransitionPhase::Scrolling: motion = " S"; break;
                case loomzero::TransitionPhase::Closing: motion = " C"; break;
                case loomzero::TransitionPhase::None: break;
            }
            const TickView view{world, tick, hpBefore, deadBefore, phaseBefore, dodgeInvulnBefore, chargedBefore, markBefore,
                                hit, killed, tag, frame, player, scrollShot, motion};
            scene.AfterStep(view, result);
            sceneDone = result.sceneDone;
            if (result.capture) {
                overlay.hitBoxes = result.showBoxes;
                canvas.SetAberration(world.Aberration().Amplitude());
                canvas.Begin();
                loomzero::RenderWorld(world, art, overlay);
                canvas.End();
                canvas.BeginUi();
                loomzero::RenderUi(world, overlay);
                canvas.EndUi();
                canvas.ApplyPostFx();
                BeginTextureMode(screen);
                canvas.PresentTo(screen.texture.width, screen.texture.height, BLACK, true);
                EndTextureMode();
                char label[64];
                scene.Label(view, label, sizeof(label));
                sheet.Add(screen, label);
            }
        }
        if (!scene.Check(world, sceneDone)) {
            code = 1;
        }
        if (!world.RuntimeErrors().empty()) {
            std::fprintf(stderr, "런타임 오류: %s\n", loom::FormatDiagnostic(world.RuntimeErrors().front()).c_str());
            code = 1;
        }
        if (!sheet.Export(outPath)) {
            std::fprintf(stderr, "PNG 저장 실패: %s\n", outPath);
            code = 1;
        } else {
            std::printf("저장: %s\n", outPath);
        }
    }
    UnloadRenderTexture(screen);
    art.Unload();
    framework::UnloadDebugFont();
    CloseWindow();
    return code;
}
