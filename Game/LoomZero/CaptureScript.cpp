// LoomZero 캡처 도구의 장면 스크립트 호스트(CaptureScript.h). 함수 이름·인자·반환 타입의 원본은 이 등록이고,
// build.bat 이 --dump-host 로 CaptureScenes/host_manifest.json 에 옮긴다
#ifndef LOOM_DEV
#error "개발 구성(Debug·RelWithDebInfo)에서만 빌드한다"
#endif
#include "CaptureScript.h"

#include <cctype>
#include <cmath>
#include <cstdio>

#include "Loom/StdLib.h"

namespace capture {
namespace {

// 스크립트의 Button enum. 값은 순서대로 0 부터다
enum class Button { Jump, Dash, Shot, Attack, Down, Count };
constexpr std::array<std::string_view, static_cast<size_t>(Button::Count)> kButtonNames{"Jump", "Dash", "Shot", "Attack", "Down"};

std::string ButtonName(int64_t button) {
    return button >= 0 && button < static_cast<int64_t>(kButtonNames.size()) ? std::string(kButtonNames[static_cast<size_t>(button)])
                                                                               : std::to_string(button);
}

}  // namespace

SceneHost::SceneHost(loomzero::World& world, loom::Host& host) : world_(world) { Register(host); }

void SceneHost::Step() {
    before_ = StepBefore::Take(world_);
    world_.Step(input_);
    events_ = MeasureStep(*before_, world_);
    input_.jumpPressed = false;
    input_.dashPressed = false;
    input_.shotPressed = false;
    input_.attackPressed = false;
    ++ticks_;
}

void SceneHost::Register(loom::Host& host) {
    loom::AddStandardLibrary(host);

    // 장면 진행. Tick 은 이 장면에서 진행한 Step 수이고 턴에서 정한 입력은 Step Tick+1 에 들어간다.
    // EndScene 은 이 턴이 끝나면 더 Step 하지 않고 장면을 끝낸다. Check 는 장면 끝 검사 하나를 남긴다(하나라도 false 면 종료 코드 1)
    host.Property("Tick", [this]() -> int64_t { return ticks_; });
    host.Bind("EndScene", [this]() { endRequested_ = true; });
    host.Bind("Check(name, ok)", [this](std::string name, bool ok) { checks_.push_back({std::move(name), ok}); });

    // 찍기. Capture 는 부른 그 순간의 월드(지난 Step 뒤, 이 턴에 바꾼 것 포함)를 라벨과 함께 시트에 더한다. 라벨 포맷은 FormatLabel 이다.
    // SetHitBoxes·SetLogicFrame 은 그 뒤에 찍는 화면에 판정 테두리·로직 화면 테두리를 덧그릴지 정한다(처음은 둘 다 끔)
    loom::HostFunction capture{"Capture(format, args)", {loom::HostType::String, loom::HostType::Any}, true, std::nullopt,
                               [this](loom::HostCall& call) -> std::optional<std::string> {
                                   std::string label;
                                   if (std::optional<std::string> error =
                                           FormatLabel(call.strings.Get(call.args[0].stringId), call.args.subspan(1), call.strings, label)) {
                                       return error;
                                   }
                                   if (!capture_) {
                                       return "Capture: 화면을 찍을 수 없다";
                                   }
                                   capture_(label);
                                   return std::nullopt;
                               }};
    host.Add(std::move(capture));
    host.Bind("SetHitBoxes(on)", [this](bool on) { hitBoxes_ = on; });
    host.Bind("SetLogicFrame(on)", [this](bool on) { logicFrame_ = on; });

    // 입력. 다음 Step 의 입력을 정한다. Move·Hold·Release 는 바꿀 때까지 이어지고, Press 는 다음 Step 한 번만 누른 사건을 보낸다
    // (누르고 있는 것과 따로다. 누르고 있는 키를 다시 Press 하면 뗀 사건 없이 누른 사건만 간다). ClearInput 은 모두 놓는다.
    // Dash 는 누르기만, Down 은 누르고 있기만 있다
    loom::HostEnum button{"Button", {}};
    for (size_t i = 0; i < kButtonNames.size(); ++i) {
        button.members.emplace_back(std::string(kButtonNames[i]), static_cast<int64_t>(i));
    }
    host.AddEnum(std::move(button));
    host.Add({"Move(dx)", {loom::HostType::Int}, false, std::nullopt, [this](loom::HostCall& call) -> std::optional<std::string> {
                  const int64_t dx = call.args[0].integer;
                  if (dx < -1 || dx > 1) {
                      return "Move: dx 는 -1·0·1 이어야 한다(" + std::to_string(dx) + ")";
                  }
                  input_.moveX = static_cast<int>(dx);
                  return std::nullopt;
              }});
    host.Add({"Press(button)", {loom::HostType::Int}, false, std::nullopt, [this](loom::HostCall& call) -> std::optional<std::string> {
                  switch (static_cast<Button>(call.args[0].integer)) {
                      case Button::Jump: input_.jumpPressed = true; return std::nullopt;
                      case Button::Dash: input_.dashPressed = true; return std::nullopt;
                      case Button::Shot: input_.shotPressed = true; return std::nullopt;
                      case Button::Attack: input_.attackPressed = true; return std::nullopt;
                      default: return "Press: " + ButtonName(call.args[0].integer) + " 는 누르는 키가 아니다";
                  }
              }});
    const auto setHeld = [this](int64_t which, bool held) -> bool {
        switch (static_cast<Button>(which)) {
            case Button::Jump: input_.jumpHeld = held; return true;
            case Button::Shot: input_.shotHeld = held; return true;
            case Button::Attack: input_.attackHeld = held; return true;
            case Button::Down: input_.downHeld = held; return true;
            default: return false;
        }
    };
    host.Add({"Hold(button)", {loom::HostType::Int}, false, std::nullopt, [setHeld](loom::HostCall& call) -> std::optional<std::string> {
                  if (!setHeld(call.args[0].integer, true)) {
                      return "Hold: " + ButtonName(call.args[0].integer) + " 는 누르고 있는 키가 아니다";
                  }
                  return std::nullopt;
              }});
    host.Add({"Release(button)", {loom::HostType::Int}, false, std::nullopt, [setHeld](loom::HostCall& call) -> std::optional<std::string> {
                  if (!setHeld(call.args[0].integer, false)) {
                      return "Release: " + ButtonName(call.args[0].integer) + " 는 누르고 있는 키가 아니다";
                  }
                  return std::nullopt;
              }});
    host.Bind("ClearInput", [this]() { input_ = {}; });

    // 지난 Step 의 값. *BeforeStep 은 지난 Step 바로 전(그 턴이 끝난 뒤)에 잰 값이고 아직 Step 이 없으면 지금 값이다.
    // StepHit·StepKilled 는 지난 Step 에 잡몹이 맞았는지·쓰러졌는지(아직 Step 이 없으면 false), ScrollShot 은 전환 스크롤을 찍을 틱인지다
    host.Property("HpBeforeStep", [this]() -> int64_t { return before_ ? before_->hp : world_.PlayerState().hp; });
    host.Property("DeadBeforeStep", [this]() { return before_ ? before_->dead : world_.PlayerState().deadTicks > 0; });
    host.Property("DodgeInvulnBeforeStep", [this]() -> int64_t {
        return before_ ? before_->dodgeInvuln : world_.PlayerState().dodgeInvulnTicks;
    });
    host.Property("ChargedShotsBeforeStep", [this]() -> int64_t {
        return before_ ? before_->charged : StepBefore::Take(world_).charged;
    });
    host.Property("MarkBeforeStep", [this]() -> int64_t { return before_ ? before_->mark : StepBefore::Take(world_).mark; });
    host.Property("StepHit", [this]() { return events_.hit; });
    host.Property("StepKilled", [this]() { return events_.killed; });
    host.Property("ScrollShot", [this]() {
        return IsScrollShot(world_, before_ ? before_->phase : world_.CurrentTransition().phase);
    });

    // 지금 월드 조회(플레이어·잡몹·샷·카메라·연출)
    host.Property("PlayerX", [this]() -> double { return world_.PlayerState().body.x; });
    host.Property("PlayerGrounded", [this]() { return world_.PlayerState().body.grounded; });
    host.Property("PlayerWallSliding", [this]() { return world_.PlayerState().wallSliding; });
    host.Property("PlayerDashTicks", [this]() -> int64_t { return world_.PlayerState().dashTicks; });
    host.Property("PlayerHp", [this]() -> int64_t { return world_.PlayerState().hp; });
    host.Property("PlayerCharge", [this]() -> int64_t { return world_.PlayerState().charge; });
    host.Property("PlayerSaberCharge", [this]() -> int64_t { return world_.PlayerState().saberCharge; });
    host.Property("IsSwinging", [this]() { return world_.IsSwinging(); });
    // 베는 중이면 지금 베기 태그, 아니면 빈 문자열
    host.Property("SwingTag", [this]() -> std::string_view {
        return world_.IsSwinging() ? std::string_view(world_.PlayerState().swing.tag) : std::string_view{};
    });
    // 플레이어 애니메이션의 지금 태그와 그 태그 안의 프레임
    host.Property("AnimTag", [this]() -> std::string_view { return world_.PlayerState().anim.animator.Current(); });
    host.Property("AnimFrame", [this]() -> int64_t { return world_.PlayerState().anim.animator.ClipFrame(); });
    host.Property("AttackBoxOn", [this]() {
        loomzero::HitBox box;
        return world_.PlayerAttackBox(box);
    });
    // 라벨 끝에 붙이는 움직임 표식(MotionMark: 앞에 빈칸 하나, 없으면 빈 문자열)
    host.Property("Motion", [this]() -> std::string_view { return MotionMark(world_); });
    host.Property("MobCount", [this]() -> int64_t { return static_cast<int64_t>(world_.Mobs().Size()); });
    // 바라보는 쪽 앞에서 가장 가까운 잡몹 몸통까지의 틈(픽셀). 높이가 겹치는 잡몹만 보고, 없으면 큰 값이다
    host.Property("GapToMobAhead", [this]() -> double { return GapToMobAhead(world_); });
    host.Property("ShotCount", [this]() -> int64_t { return static_cast<int64_t>(world_.Shots().size()); });
    host.Property("ChargedShotCount", [this]() -> int64_t {
        return std::count_if(world_.Shots().begin(), world_.Shots().end(), [](const loomzero::Shot& s) { return s.charged; });
    });
    host.Property("CameraX", [this]() -> int64_t { return world_.CameraX(); });
    host.Property("Aberration", [this]() -> double { return world_.Aberration().Amplitude(); });
    // 화면 흔들림 오프셋(캔버스 픽셀)을 반올림한 값. -0 도 그대로 둔다
    host.Property("ShakeX", [this]() -> double { return std::round(world_.Shake().Offset().x); });
    host.Property("ShakeY", [this]() -> double { return std::round(world_.Shake().Offset().y); });
    host.Property("HitstopTicks", [this]() -> int64_t { return world_.HitstopTicks(); });

    // 준비. WarpToDoor 는 이름이 room 인 방의 side 쪽(-1 왼쪽, 1 오른쪽) 문 앞으로 옮기고 그 자리를 다시 시작 자리로 삼는다
    host.Add({"WarpToDoor(room, side)", {loom::HostType::String, loom::HostType::Int}, false, std::nullopt,
              [this](loom::HostCall& call) -> std::optional<std::string> {
                  const std::string room = call.strings.GetString(call.args[0].stringId);
                  if (!WarpToDoor(world_, room, call.args[1].integer < 0 ? -1 : 1)) {
                      return "WarpToDoor: " + room + " 방이나 그쪽 문이 없다";
                  }
                  return std::nullopt;
              }});
}

std::string SceneNameOf(std::string_view script) {
    std::string name(script);
    for (char& c : name) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return name;
}

std::string FindSceneScript(const loom::Module& module, std::string_view scene) {
    const std::string wanted = scene.empty() ? SceneNameOf(kDefaultSceneScript) : std::string(scene);
    for (const loom::ScriptInfo& script : module.scripts) {
        if (SceneNameOf(script.name) == wanted) {
            return script.name;
        }
    }
    return {};
}

std::optional<std::string> FormatLabel(std::string_view format, std::span<const loom::Value> args, const loom::StringPool& strings,
                                       std::string& out) {
    size_t i = 0;
    while (i < format.size()) {
        const char c = format[i];
        if ((c == '{' || c == '}') && i + 1 < format.size() && format[i + 1] == c) {
            out += c;
            i += 2;
            continue;
        }
        if (c == '}') {
            return "라벨 포맷이 잘못되었다(여는 { 가 없는 } 가 있다)";
        }
        if (c != '{') {
            out += c;
            ++i;
            continue;
        }
        const size_t close = format.find('}', i);
        if (close == std::string_view::npos) {
            return "라벨 포맷이 잘못되었다(닫는 } 가 없다)";
        }
        const std::string_view field = format.substr(i + 1, close - i - 1);
        const size_t colon = field.find(':');
        const std::string_view digits = field.substr(0, colon);
        std::string_view spec = colon == std::string_view::npos ? std::string_view{} : field.substr(colon + 1);
        const auto allDigits = [](std::string_view s) {
            return !s.empty() && std::all_of(s.begin(), s.end(), [](char d) { return d >= '0' && d <= '9'; });
        };
        if (!allDigits(digits) || digits.size() > 3) {
            return "라벨 포맷이 잘못되었다({" + std::string(field) + "} 는 인자 번호가 아니다)";
        }
        const size_t index = static_cast<size_t>(std::stoi(std::string(digits)));
        if (index >= args.size()) {
            return "라벨 포맷의 {" + std::string(field) + "} 에 넣을 인자가 없다(인자 " + std::to_string(args.size()) + "개)";
        }
        const loom::Value& value = args[index];
        if (colon == std::string_view::npos) {
            out += loom::ToDisplayString(value, strings);
        } else {
            const bool sign = spec.starts_with('+');
            if (sign) {
                spec.remove_prefix(1);
            }
            if (spec.size() < 2 || spec.size() > 3 || spec[0] != 'F' || !allDigits(spec.substr(1))) {
                return "라벨 포맷의 {" + std::string(field) + "} 는 모르는 꼴이다(F자릿수나 +F자릿수만 된다)";
            }
            if (value.type != loom::ValueType::Int && value.type != loom::ValueType::Float) {
                return "라벨 포맷의 {" + std::string(field) + "} 에는 수만 넣을 수 있다";
            }
            const double number = value.type == loom::ValueType::Int ? static_cast<double>(value.integer) : value.number;
            char buffer[64];
            std::snprintf(buffer, sizeof(buffer), sign ? "%+.*f" : "%.*f", std::stoi(std::string(spec.substr(1))), number);
            out += buffer;
        }
        i = close + 1;
    }
    return std::nullopt;
}

}  // namespace capture
