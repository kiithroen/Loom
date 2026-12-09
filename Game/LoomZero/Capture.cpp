// LoomZero 화면 확인용 캡처 도구(데스크톱 전용). 숨긴 창에서 정해진 입력으로 월드를 돌려 정해진 틱의 화면을 한 장의 PNG 시트로 모은다.
// 게임과 같은 HDR 캔버스·블룸 설정(BloomSettings)과 UI 레이어(kUiScale)로 그리고 화면 배율 kFrameScale 에서 최종 패스를 거친 화면을 찍는다.
// 사용: loom_loomzero_capture [장면] <출력.png>, loom_loomzero_capture --dump-host <매니페스트.json>.
// 장면은 먼저 장면 스크립트(CaptureScenes/*.loom, CaptureScript.h)에서 찾고(스크립트 이름의 소문자, 장면을 주지 않으면 Default),
// 없으면 아래 C++ 장면(CaptureScenes*.cpp)에서 찾는다. 장면 스크립트가 무엇을 하는지는 각 스크립트 머리 주석에 있다.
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
// turret·pit·climb·boss·spike·checkpoint·practice·cut·justdash·mark·zoom·outdoor·camera 는 기대한 움직임이 나오지 않으면 실패(종료 코드 1)다.
// 장면 스크립트는 Check 로 남긴 검사가 하나라도 false 면 실패다
// 장면이 World 의 개발 API(연습 설정·워프·디버그 스폰)를 쓰므로 개발 구성 전용이다
#ifndef LOOM_DEV
#error "개발 구성(Debug·RelWithDebInfo)에서만 빌드한다"
#endif
#include <fstream>
#include <sstream>

#include "CaptureCommon.h"
#include "CaptureScript.h"
#include "Loom/RuntimeTools.h"
#include "Loom/ScriptRuntime.h"
#include "TuningData.h"

namespace capture {
namespace {

constexpr int kSheetColumns = 3;
constexpr int kFrameScale = 2;
// C++ 장면 이름(사용법 안내용). 장면 스크립트 이름은 모듈에서 읽는다
constexpr std::string_view kCppSceneNames = "climb|pit|turret|boss|spike|checkpoint|practice|cut|justdash|mark|zoom|outdoor|camera";
// 이 틱에 대시를 누른다(땅에 있을 때만 나간다)
constexpr std::array<int, 2> kDashTicks{30, 280};
// 달리기 장면은 잡몹 몸통이 플레이어 몸통 앞 이 거리(픽셀) 안에 있으면 kAttackPeriod 틱마다 베기를 누른다
constexpr float kAttackReach = 20.0f;
constexpr int kAttackPeriod = 8;
// 전환 스크롤을 찍는 간격(틱)
constexpr int kScrollCaptureEvery = 16;

// 지금 화면을 그려 label 을 달고 시트에 더한다. hitBoxes·logicFrame 은 판정 테두리·로직 화면 테두리를 덧그릴지다
using RenderFn = std::function<void(const std::string& label, bool hitBoxes, bool logicFrame)>;

// 장면 스크립트 하나를 끝까지 돌린다. 턴(장면 런타임 Tick) → 끝났는지 보기 → 월드 Step 순서로 되풀이하고, 턴은 늘 Step 바로 전에 돈다.
// EndScene 을 부른 턴이 끝나거나 장면의 트랙이 모두 끝나면 더 Step 하지 않는다. 장면 스크립트 런타임 오류·안전 한도 초과·false 검사가 있으면 false
bool RunScriptScene(loom::ScriptRuntime& runtime, SceneHost& host, const std::string& script, const RenderFn& render) {
    host.SetCapture([&](const std::string& label) { render(label, host.HitBoxes(), host.LogicFrame()); });
    loom::Scheduler& scheduler = *runtime.Scheduler();
    scheduler.SpawnScript(script);
    const std::string scene = SceneNameOf(script);
    bool ok = true;
    for (;;) {
        runtime.Tick();
        if (!runtime.RuntimeErrors().empty()) {
            std::fprintf(stderr, "장면 스크립트 오류: %s\n", loom::FormatRuntimeError(runtime.RuntimeErrors().front()).c_str());
            ok = false;
            break;
        }
        if (host.EndRequested() || scheduler.Idle()) {
            break;
        }
        if (host.Ticks() >= kMaxSceneTicks) {
            std::fprintf(stderr, "%s 장면: %d 틱 안에 끝나지 않았다(EndScene 이 없다)\n", scene.c_str(), kMaxSceneTicks);
            ok = false;
            break;
        }
        host.Step();
    }
    // 장면 끝 검사: 하나라도 아니오면 남긴 순서대로 "이름(예/아니오)" 를 한 줄에 찍는다
    bool checksOk = true;
    std::string line;
    for (const SceneCheck& check : host.Checks()) {
        checksOk = checksOk && check.ok;
        line += (line.empty() ? "" : "·") + check.name + (check.ok ? "(예)" : "(아니오)");
    }
    if (!checksOk) {
        std::fprintf(stderr, "%s 장면: %s\n", scene.c_str(), line.c_str());
    }
    return ok && checksOk;
}

// C++ 장면 하나를 끝까지 돌린다. 틱마다 봇 입력 → BeforeStep → Step → AfterStep → (찍을 틱이면) 그리기 순서다. 장면 검사가 실패하면 false
bool RunCppScene(loomzero::World& world, Scene& scene, const RenderFn& render) {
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
        const StepBefore before = StepBefore::Take(world);
        world.Step(in);
        const StepEvents events = MeasureStep(before, world);
        const std::span<const int> captureTicks = scene.CaptureTicks();
        TickResult result;
        result.capture = std::find(captureTicks.begin(), captureTicks.end(), tick) != captureTicks.end();
        result.showBoxes = scene.ShowBoxes();
        const loomzero::Player& player = world.PlayerState();
        const std::string tag(player.anim.animator.Current());
        const int frame = player.anim.animator.ClipFrame();
        const TickView view{world, tick, before.hp, before.dead, before.phase, before.dodgeInvuln, before.charged, before.mark,
                            events.hit, events.killed, tag, frame, player, IsScrollShot(world, before.phase), MotionMark(world)};
        scene.AfterStep(view, result);
        sceneDone = result.sceneDone;
        if (result.capture) {
            char label[64];
            scene.Label(view, label, sizeof(label));
            render(label, result.showBoxes, scene.LogicFrame());
        }
    }
    return scene.Check(world, sceneDone);
}

// 장면 스크립트의 고정 방 본문. 장면 스크립트 폴더의 Rooms/<스크립트 이름>.txt 가 있으면 true 이고 text 에 본문을 담는다
bool ReadFixedRoom(const std::filesystem::path& sceneDir, const std::string& script, std::string& text) {
    std::ifstream file(sceneDir / kFixedRoomDir / (script + ".txt"), std::ios::binary);
    if (!file) {
        return false;
    }
    std::ostringstream body;
    body << file.rdbuf();
    text = body.str();
    return true;
}

}  // namespace

StepBefore StepBefore::Take(const loomzero::World& world) {
    StepBefore b;
    const loomzero::Player& player = world.PlayerState();
    b.hp = player.hp;
    b.dead = player.deadTicks > 0;
    b.phase = world.CurrentTransition().phase;
    b.explosions = world.Explosions().size();
    b.dodgeInvuln = player.dodgeInvulnTicks;
    b.charged = std::count_if(world.Shots().begin(), world.Shots().end(), [](const loomzero::Shot& s) { return s.charged; });
    b.mark = FirstMob(world) != nullptr ? FirstMob(world)->markTicks : 0;
    for (const loomzero::Mob& mob : world.Mobs()) {
        b.flash += mob.flashTicks;
    }
    return b;
}

StepEvents MeasureStep(const StepBefore& before, const loomzero::World& world) {
    int flash = 0;
    for (const loomzero::Mob& mob : world.Mobs()) {
        flash += mob.flashTicks;
    }
    StepEvents events;
    events.killed = world.Explosions().size() > before.explosions;
    events.hit = events.killed || flash > before.flash;
    return events;
}

const char* MotionMark(const loomzero::World& world) {
    const loomzero::Player& player = world.PlayerState();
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
    return motion;
}

bool IsScrollShot(const loomzero::World& world, loomzero::TransitionPhase phaseBefore) {
    const loomzero::Transition& transition = world.CurrentTransition();
    return (transition.phase == loomzero::TransitionPhase::Scrolling && transition.tick % kScrollCaptureEvery == 1) ||
           (phaseBefore != loomzero::TransitionPhase::None && transition.phase == loomzero::TransitionPhase::None);
}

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
    for (auto make : {MakeEnemyScene, MakeDodgeScene, MakeRoomScene}) {
        if (std::unique_ptr<Scene> scene = make(name)) {
            return scene;
        }
    }
    return nullptr;
}

}  // namespace capture

int main(int argc, char** argv) {
    using namespace capture;
    const std::filesystem::path dir = framework::DesktopAssetDir(LOOM_LOOMZERO_DIR);
    const std::filesystem::path sceneDir = dir / kSceneScriptDir;
    // 장면 스크립트 호스트 매니페스트만 쓰고 끝낸다(build.bat 이 CaptureScenes/host_manifest.json 을 갱신한다)
    if (const std::optional<std::filesystem::path> manifest = loom::FindDumpHostArg(argc, argv)) {
        loomzero::World world;
        loom::ScriptRuntime runtime;
        SceneHost host(world, runtime.Host());
        return loom::DumpHostManifest(runtime.Host(), *manifest);
    }
    if (argc < 2 || argc > 3) {
        std::fprintf(stderr, "사용: loom_loomzero_capture [장면] <출력.png>\n");
        return 2;
    }
    const std::string_view sceneName = argc == 3 ? std::string_view(argv[1]) : std::string_view{};
    const char* outPath = argv[argc - 1];
    // 방을 읽을 때 플레이어를 튜닝 크기로 세우므로 튜닝을 먼저 읽는다
    std::string err;
    if (!loomzero::LoadTuning(dir / "Data", err)) {
        std::fprintf(stderr, "튜닝 로드 실패: %s\n", err.c_str());
        return 1;
    }

    // 장면 스크립트는 게임 월드의 스크립트 런타임과 따로 도는 이 런타임에서 돈다
    loomzero::World world;
    loom::ScriptRuntime sceneRuntime;
    SceneHost sceneHost(world, sceneRuntime.Host());
    if (!sceneRuntime.LoadDirectory(sceneDir, err, framework::kTickRate)) {
        std::fprintf(stderr, "장면 스크립트 로드 실패: %s\n", err.c_str());
        return 1;
    }
    const std::string script = FindSceneScript(*sceneRuntime.Module(), sceneName);
    std::unique_ptr<Scene> cppScene = script.empty() ? MakeScene(sceneName) : nullptr;
    if (script.empty() && cppScene == nullptr) {
        std::string names;
        for (const loom::ScriptInfo& info : sceneRuntime.Module()->scripts) {
            if (info.name != kDefaultSceneScript) {
                names += SceneNameOf(info.name) + "|";
            }
        }
        std::fprintf(stderr, "사용: loom_loomzero_capture [%s%s] <출력.png>\n", names.c_str(), std::string(kCppSceneNames).c_str());
        return 2;
    }
    // 고정 방을 쓰는 장면은 프로젝트 방 대신 고정한 작은 방 하나를 쓴다
    std::string fixedName;
    std::string fixedText;
    if (cppScene != nullptr) {
        fixedName = cppScene->FixedRoomName();
        fixedText = cppScene->FixedRoomText();
    } else if (ReadFixedRoom(sceneDir, script, fixedText)) {
        fixedName = script;
    }
    const bool fixedRoom = !fixedName.empty();

    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(FLAG_WINDOW_HIDDEN);
    InitWindow(loomzero::kVirtualWidth, loomzero::kVirtualHeight, "loom_loomzero_capture");
    framework::LoadDebugFont();  // 게임처럼 오류 띠를 한글 디버그 글꼴로 그린다

    loomzero::SpriteSheet art;
    const bool roomsLoaded = fixedRoom ? true : world.LoadRoomDirectory(dir / "Rooms", err);
    if (!roomsLoaded || !world.LoadScripts(dir / "Scripts", err) || (fixedRoom && !world.LoadRoomText(fixedName, fixedText, err)) ||
        !world.LoadSprites(dir / "Assets", err) || !art.Load(dir, world.Sprites(), err)) {
        std::fprintf(stderr, "리소스 로드 실패: %s\n", err.c_str());
        framework::UnloadDebugFont();
        CloseWindow();
        return 1;
    }
    if (cppScene != nullptr && !cppScene->Setup(world)) {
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
        loomzero::RenderOverlay overlay;
        const RenderFn render = [&](const std::string& label, bool hitBoxes, bool logicFrame) {
            overlay.hitBoxes = hitBoxes;
            overlay.logicFrame = logicFrame;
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
            sheet.Add(screen, label);
        };
        const bool ok = cppScene != nullptr ? RunCppScene(world, *cppScene, render) : RunScriptScene(sceneRuntime, sceneHost, script, render);
        if (!ok) {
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
