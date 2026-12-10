// LoomZero 캡처 도구의 장면 스크립트 호스트. 장면 스크립트(CaptureScenes/*.loom)는 게임 월드의 스크립트 런타임과 따로 도는
// 캡처 도구 자신의 loom::ScriptRuntime 에서 돌고, 여기 건 함수로 다음 Step 의 입력을 정하고 월드를 읽고 화면을 찍고 검사를 남긴다.
// 한 턴은 장면 런타임의 Tick 한 번이고 월드 Step 바로 전에 돈다. 그래서 턴은 지난 Step 뒤의 월드를 보고, 턴에서 정한 입력은 다음 Step 에 들어간다
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Loom/Host.h"
#include "Loom/Proto.h"
#include "Loom/RuntimeTools.h"
#include "Loom/ScriptRuntime.h"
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
    int flash = 0;               // 잡몹 번쩍임 남은 틱의 합
    float x = 0.0f;              // 플레이어 몸통 가운데 x·y
    float y = 0.0f;
    int charge = 0;              // 버스터 충전 단계(ChargeLevel)
    std::string swingTag;        // 베는 중이면 베기 태그, 아니면 빈 문자열
    int animFrame = 0;           // 플레이어 애니메이션 태그 안의 프레임
    int hitstop = 0;
    float cameraLead = 0.0f;
    int enemyShots = 0;
    int firstMobHp = -1;         // 지금 방의 첫 살아 있는 잡몹 체력(없으면 -1)과 몸통 가운데(없으면 0)
    float firstMobX = 0.0f;
    float firstMobY = 0.0f;
    int bossHp = -1;             // 보스 체력·브레이크 게이지·남은 브레이크 틱(보스가 없으면 -1)과 애니메이션 태그(없으면 빈 문자열)
    int bossPoise = -1;
    int bossBreak = -1;
    std::string bossTag;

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

// 장면 스크립트 원문들에서 `script 이름 : 조상` 의 조상 이름을 모은다(주석·문자열 안은 보지 않는다). 조상은 장면들이 상속하는 뼈대라
// 장면 목록에 들지 않는다. 이름 오름차순이고 겹치지 않는다
std::vector<std::string> FindAncestorScripts(std::span<const loom::FolderFile> files);
// 장면 스크립트 폴더(하위 폴더 포함)를 읽어 runtime 에 올리고, 장면 스크립트 이름(모듈의 스크립트 순서, 조상 제외)을 scenes 에 채운다.
// 실패하면 error 에 사유를 적고 false 다
bool LoadSceneScripts(loom::ScriptRuntime& runtime, const std::filesystem::path& sceneDir, std::vector<std::string>& scenes,
                      std::string& error);
// 장면 이름에 맞는 장면 스크립트 이름(scenes 중에서). 스크립트 이름을 ASCII 소문자로 바꾼 것이 장면 이름이고, 빈 장면 이름은
// kDefaultSceneScript 다. 없으면 빈 문자열
std::string FindSceneScript(std::span<const std::string> scenes, std::string_view scene);
// 스크립트 이름을 장면 이름(ASCII 소문자)으로 바꾼다
std::string SceneNameOf(std::string_view script);

// 장면 script 의 고정 방 본문. 장면 스크립트 폴더의 Rooms/<script>.txt 가 있으면 true 이고 text 에 본문을 담는다
bool ReadFixedRoom(const std::filesystem::path& sceneDir, const std::string& script, std::string& text);
// 장면 script 가 도는 월드를 읽는다. 고정 방이 있으면 그 방 하나, 없으면 게임 폴더 Rooms 의 프로젝트 방들이고, 게임 스크립트와
// 스프라이트 시트도 읽는다(그리기 자원은 읽지 않는다). 방을 읽을 때 플레이어를 튜닝 크기로 세우므로 튜닝(LoadTuning)을 먼저 읽어 둔다.
// 실패하면 error 에 사유를 적고 false 다
bool LoadSceneWorld(loomzero::World& world, const std::filesystem::path& gameDir, const std::string& script, std::string& error);

// 장면 스크립트 script 를 처음부터 끝까지 돌린다. 턴(장면 런타임 Tick) → 끝났는지 보기 → 월드 Step 순서로 되풀이하고, 턴은 늘 Step 바로 전에 돈다.
// EndScene 을 부른 턴이 끝나거나 장면의 트랙이 모두 끝나면 더 Step 하지 않는다. 화면은 host 의 SetCapture 로 받는다.
// 장면 스크립트 런타임 오류, 안전 한도 초과, false 검사, 게임 월드 런타임 오류가 있으면 false 이고 report 에 사유 줄을 적는다(줄마다 줄바꿈으로 끝난다)
bool RunScene(loom::ScriptRuntime& runtime, SceneHost& host, const loomzero::World& world, const std::string& script, std::string& report);

// 화면 라벨을 조립한다. {n} 은 n 번째 인자를 Loom 표시 꼴로, {n:F자릿수}·{n:+F자릿수} 는 수를 고정 소수점(+ 는 부호를 늘 붙인다)으로 넣고,
// {{ }} 는 중괄호 글자다. 잘못된 포맷이면 까닭을 돌려준다
std::optional<std::string> FormatLabel(std::string_view format, std::span<const loom::Value> args, const loom::StringPool& strings,
                                       std::string& out);

}  // namespace capture
