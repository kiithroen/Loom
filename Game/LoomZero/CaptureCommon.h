// LoomZero 캡처 도구의 C++ 장면 공용 선언. 장면 스크립트(CaptureScenes/*.loom, CaptureScript.h)로 옮기지 않은 장면은 Scene 하나가
// 입력 봇·고정 방·상태·검사·화면 표식을 맡고, Capture.cpp 의 main 이 틱 루프와 시트 조립을 맡는다. 장면 구현은 CaptureScenes*.cpp 에 나눠 둔다
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Framework/App.h"
#include "Framework/AssetDir.h"
#include "Framework/DebugFont.h"
#include "Framework/FrameSheet.h"
#include "Renderer.h"
#include "Tuning.h"
#include "World.h"
#include "raylib.h"

namespace capture {

// climb·pit 이 같이 쓰는 세로로 긴 방
inline constexpr std::string_view kClimbRoom = "Shaft";

// Step 바로 전에 잰 월드 값. 두 장면 경로(C++ 장면의 틱 루프와 장면 스크립트 호스트)가 같은 값을 같은 때에 잰다
struct StepBefore {
    int hp = 0;
    bool dead = false;
    loomzero::TransitionPhase phase = loomzero::TransitionPhase::None;
    size_t explosions = 0;
    int dodgeInvuln = 0;
    std::ptrdiff_t charged = 0;  // 화면의 차지샷 수
    int mark = 0;                // 첫 잡몹의 표식 남은 틱(잡몹이 없으면 0)
    int flash = 0;               // 잡몹 번쩍임 남은 틱의 합

    static StepBefore Take(const loomzero::World& world);
};

// Step 하나에서 일어난 일. killed 는 폭발이 늘었는지, hit 는 쓰러졌거나 잡몹 번쩍임 합이 늘었는지다
struct StepEvents {
    bool hit = false;
    bool killed = false;
};
StepEvents MeasureStep(const StepBefore& before, const loomzero::World& world);
// 화면 라벨 끝에 붙이는 움직임 표식: " D" 대시(대시 점프 포함), " W" 벽 미끄럼, " X" 베는 중, 문 전환 중이면 " O" 열림·" S" 스크롤·" C" 닫힘.
// 뒤의 것이 앞의 것을 덮고, 없으면 빈 문자열이다
const char* MotionMark(const loomzero::World& world);
// 전환 스크롤을 찍을 틱인지: 스크롤의 첫 틱부터 일정 틱마다, 그리고 전환이 끝난 틱. phaseBefore 는 지난 Step 전의 전환 단계다
bool IsScrollShot(const loomzero::World& world, loomzero::TransitionPhase phaseBefore);

// 한 틱을 진행한 뒤 main 이 장면에 넘기는 읽기 전용 값. *Before 는 Step 전에 잰 값이다
struct TickView {
    loomzero::World& world;
    int tick;
    int hpBefore;
    bool deadBefore;
    loomzero::TransitionPhase phaseBefore;
    int dodgeInvulnBefore;
    std::ptrdiff_t chargedBefore;  // 차지샷 수
    int markBefore;                // 첫 잡몹의 표식 남은 틱
    bool hit;                      // 이번 틱에 잡몹이 맞았는지
    bool killed;                   // 이번 틱에 잡몹이 쓰러졌는지
    const std::string& tag;        // 플레이어 애니메이션 태그와 그 안의 프레임
    int frame;
    const loomzero::Player& player;
    bool scrollShot;               // 전환 스크롤을 찍을 틱인지
    const char* motion;            // 화면 라벨에 붙이는 움직임 표식
};

// 장면이 한 틱의 끝에 정하는 값. capture 는 이 틱을 시트에 담을지, showBoxes 는 판정 테두리를 덧그릴지, sceneDone 은 장면을 끝낼지다
struct TickResult {
    bool capture = false;
    bool showBoxes = false;
    bool sceneDone = false;
};

// 장면 하나의 계약. 기본 구현은 아무것도 하지 않는 장면이다
class Scene {
public:
    virtual ~Scene() = default;
    // 찍을 틱. 비어 있으면 AfterStep 이 capture 를 정한다
    virtual std::span<const int> CaptureTicks() const { return {}; }
    // 틱 한도. 0 이면 CaptureTicks 의 마지막 틱까지 돈다
    virtual int TickLimit() const { return 0; }
    // 프로젝트 방 대신 쓰는 고정 방의 이름과 본문. 이름이 비면 프로젝트 방을 읽는다
    virtual std::string_view FixedRoomName() const { return {}; }
    virtual std::string_view FixedRoomText() const { return {}; }
    // 방과 스크립트를 읽은 뒤 월드를 장면에 맞게 세운다. 실패하면 이유를 stderr 에 적고 false 를 돌려준다
    virtual bool Setup(loomzero::World& /*world*/) { return true; }
    virtual bool LogicFrame() const { return false; }
    virtual bool ShowBoxes() const { return false; }
    // 이 틱의 입력. lastX 는 지난 틱의 플레이어 몸통 x 다
    virtual loomzero::Input Bot(loomzero::World& world, int tick, float lastX) = 0;
    // 입력을 정한 뒤 Step 전에 월드에 거는 연출
    virtual void BeforeStep(loomzero::World& /*world*/, int /*tick*/) {}
    virtual void AfterStep(const TickView& /*view*/, TickResult& /*result*/) {}
    virtual void Label(const TickView& view, char* out, std::size_t size) const = 0;
    // 장면 끝의 검사. 기대한 움직임이 나오지 않았으면 이유를 stderr 에 적고 false 를 돌려준다
    virtual bool Check(loomzero::World& /*world*/, bool /*sceneDone*/) { return true; }
};

// 장면 이름으로 C++ 장면을 만든다. 모르는 이름은 nullptr 이다
std::unique_ptr<Scene> MakeScene(std::string_view name);
// 장면 파일마다 자기 장면을 만드는 함수. 자기 이름이 아니면 nullptr 이다
std::unique_ptr<Scene> MakeEnemyScene(std::string_view name);
std::unique_ptr<Scene> MakeDodgeScene(std::string_view name);
std::unique_ptr<Scene> MakeRoomScene(std::string_view name);

// 바라보는 쪽 앞에서 가장 가까운 살아 있는 잡몹 몸통까지의 틈(픽셀). 높이가 겹치는 잡몹만 보고, 없으면 큰 값이다
float GapToMobAhead(const loomzero::World& world);
// 오른쪽으로 달리다 막히면 점프하고, 정해진 틱에 대시하며, 앞에 잡몹이 있으면 베는 입력
loomzero::Input RunRightBot(const loomzero::World& world, float lastX, int tick);
// 지금 방의 첫 살아 있는 잡몹. 없으면 nullptr
const loomzero::Mob* FirstMob(const loomzero::World& world);
// 이름이 name 인 방의 side 쪽(-1 왼쪽, 1 오른쪽) 문 앞으로 옮기고 그 자리를 다시 시작 자리로 삼는다. 방이나 그쪽 문이 없으면 false
bool WarpToDoor(loomzero::World& world, std::string_view name, int side);

}  // namespace capture
