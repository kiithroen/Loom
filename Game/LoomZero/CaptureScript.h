// LoomZero 캡처 도구의 장면 스크립트 호스트. 장면 스크립트(CaptureScenes/*.loom)는 게임 월드의 스크립트 런타임과 따로 도는
// 캡처 도구 자신의 loom::ScriptRuntime 에서 돌고, 여기 건 함수로 다음 Step 의 입력을 정하고 월드를 읽고 화면을 찍고 검사를 남긴다.
// 한 턴은 장면 런타임의 Tick 한 번이고 월드 Step 바로 전에 돈다. 그래서 턴은 지난 Step 뒤의 월드를 보고, 턴에서 정한 입력은 다음 Step 에 들어간다
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Loom/Host.h"
#include "Loom/Proto.h"
#include "Loom/Value.h"
#include "World.h"

namespace capture {

// Step 바로 전에 잰 월드 값. 장면 스크립트 호스트가 월드를 한 Step 진행할 때마다 잰다
struct StepBefore {
    int hp = 0;
    bool dead = false;
    loomzero::TransitionPhase phase = loomzero::TransitionPhase::None;
    size_t explosions = 0;
    int dodgeInvuln = 0;
    std::ptrdiff_t charged = 0;  // 화면의 차지샷 수
    int mark = 0;                // 첫 잡몹의 표식 남은 틱(잡몹이 없으면 0)
    int flash = 0;               // 잡몹 번쩍임 남은 틱의 합
    int hitstop = 0;             // 남은 히트스톱 틱(0 보다 크면 이 Step 은 멈춘다)

    static StepBefore Take(const loomzero::World& world);
};

// Step 하나에서 일어난 일. killed 는 폭발이 늘었는지, hit 는 쓰러졌거나 잡몹 번쩍임 합이 늘었는지, fizzles 는 새로 생긴 약한 불꽃(보스 샷 간격) 수다
struct StepEvents {
    bool hit = false;
    bool killed = false;
    int fizzles = 0;
};
StepEvents MeasureStep(const StepBefore& before, const loomzero::World& world);
// 화면 라벨 끝에 붙이는 움직임 표식: " D" 대시(대시 점프 포함), " W" 벽 미끄럼, " X" 베는 중, 문 전환 중이면 " O" 열림·" S" 스크롤·" C" 닫힘.
// 뒤의 것이 앞의 것을 덮고, 없으면 빈 문자열이다
const char* MotionMark(const loomzero::World& world);
// 전환 스크롤을 찍을 틱인지: 스크롤의 첫 틱부터 일정 틱마다, 그리고 전환이 끝난 틱. phaseBefore 는 지난 Step 전의 전환 단계다
bool IsScrollShot(const loomzero::World& world, loomzero::TransitionPhase phaseBefore);

// 바라보는 쪽 앞에서 가장 가까운 살아 있는 잡몹 몸통까지의 틈(픽셀). 높이가 겹치는 잡몹만 보고, 없으면 큰 값이다
float GapToMobAhead(const loomzero::World& world);
// 지금 방의 첫 살아 있는 잡몹. 없으면 nullptr
const loomzero::Mob* FirstMob(const loomzero::World& world);
// 이름이 name 인 방의 side 쪽(-1 왼쪽, 1 오른쪽) 문 앞으로 옮기고 그 자리를 다시 시작 자리로 삼는다. 방이나 그쪽 문이 없으면 false
bool WarpToDoor(loomzero::World& world, std::string_view name, int side);

// 장면 스크립트 폴더(게임 폴더 아래)와 그 아래 고정 방 폴더. 고정 방은 "<스크립트 이름>.txt" 이고 방 이름이 스크립트 이름이다
inline constexpr std::string_view kSceneScriptDir = "CaptureScenes";
inline constexpr std::string_view kFixedRoomDir = "Rooms";
// 장면 이름 없이 부르면 도는 장면 스크립트
inline constexpr std::string_view kDefaultSceneScript = "Default";
// 장면이 EndScene 없이 이만큼 Step 을 넘기면 실패로 끝낸다(끝나지 않는 장면을 막는 안전 한도)
inline constexpr int kMaxSceneTicks = 6000;

// 장면 스크립트가 Check 로 남긴 검사 하나
struct SceneCheck {
    std::string name;
    bool ok = false;
};

// 장면 스크립트가 부르는 캡처 호스트. 만들 때 host 에 표준 라이브러리와 캡처 호스트 함수·enum 을 건다(등록 순서가 매니페스트 순서다).
// 입력·검사·장면 끝 요청·덧그림 설정을 모으고, Step 이 모은 입력으로 월드를 진행한다
class SceneHost {
public:
    // label 을 단 지금 월드 화면을 시트에 한 장 더한다
    using CaptureFn = std::function<void(const std::string& label)>;

    SceneHost(loomzero::World& world, loom::Host& host);
    SceneHost(const SceneHost&) = delete;
    SceneHost& operator=(const SceneHost&) = delete;

    void SetCapture(CaptureFn capture) { capture_ = std::move(capture); }
    // Step 전 값을 재고, 모은 입력으로 월드를 한 Step 진행한 뒤 그 Step 의 사건과 난 효과음을 재고 누름(Press)을 비운다
    void Step();

    int Ticks() const { return ticks_; }  // 이 장면에서 진행한 Step 수(스크립트의 Tick)
    bool EndRequested() const { return endRequested_; }
    bool HitBoxes() const { return hitBoxes_; }
    bool LogicFrame() const { return logicFrame_; }
    const std::vector<SceneCheck>& Checks() const { return checks_; }

private:
    void Register(loom::Host& host);

    loomzero::World& world_;
    CaptureFn capture_;
    loomzero::Input input_;  // 다음 Step 의 입력. 누름(*Pressed)은 Step 마다 비우고 나머지는 바꿀 때까지 이어진다
    int ticks_ = 0;
    bool endRequested_ = false;
    bool hitBoxes_ = false;
    bool logicFrame_ = false;
    std::vector<SceneCheck> checks_;
    std::optional<StepBefore> before_;  // 지난 Step 전에 잰 값. 아직 Step 이 없으면 비어 있다
    StepEvents events_;                 // 지난 Step 의 사건
    std::vector<loomzero::Sfx> sfx_;    // 지난 Step 에 난 효과음(Step 이 대기열을 비워 가져온다)
};

// 장면 이름에 맞는 스크립트 이름. 스크립트 이름을 ASCII 소문자로 바꾼 것이 장면 이름이고, 빈 장면 이름은 kDefaultSceneScript 다. 없으면 빈 문자열
std::string FindSceneScript(const loom::Module& module, std::string_view scene);
// 스크립트 이름을 장면 이름(ASCII 소문자)으로 바꾼다
std::string SceneNameOf(std::string_view script);

// 화면 라벨을 조립한다. {n} 은 n 번째 인자를 Loom 표시 꼴로, {n:F자릿수}·{n:+F자릿수} 는 수를 고정 소수점(+ 는 부호를 늘 붙인다)으로 넣고,
// {{ }} 는 중괄호 글자다. 잘못된 포맷이면 까닭을 돌려준다
std::optional<std::string> FormatLabel(std::string_view format, std::span<const loom::Value> args, const loom::StringPool& strings,
                                       std::string& out);

}  // namespace capture
