// LoomZero 캡처 도구의 장면 스크립트 호스트(CaptureScript.h). 함수 이름·인자·반환 타입의 원본은 이 등록이고,
// build.bat 이 --dump-host 로 CaptureScenes/host_manifest.json 에 옮긴다
#ifndef LOOM_DEV
#error "개발 구성(Debug·RelWithDebInfo)에서만 빌드한다"
#endif
#include "CaptureScript.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

#include "Loom/StdLib.h"
#include "TuningData.h"

namespace capture {
namespace {

// 전환 스크롤을 찍는 간격(틱)
constexpr int kScrollCaptureEvery = 16;

// 스크립트의 Button enum. 값은 순서대로 0 부터다
enum class Button { Jump, Dash, Shot, Attack, Down, Count };
constexpr std::array<std::string_view, static_cast<size_t>(Button::Count)> kButtonNames{"Jump", "Dash", "Shot", "Attack", "Down"};

std::string ButtonName(int64_t button) {
    return button >= 0 && button < static_cast<int64_t>(kButtonNames.size()) ? std::string(kButtonNames[static_cast<size_t>(button)])
                                                                               : std::to_string(button);
}

// 튜닝 필드 표(TuningGroups)에서 이름이 name 인 첫 필드. 없으면 nullptr
const loomzero::TuningField* FindTuningField(std::string_view name) {
    for (const loomzero::TuningGroup& group : loomzero::TuningGroups()) {
        for (const loomzero::TuningField& field : group.fields) {
            if (name == field.name) {
                return &field;
            }
        }
    }
    return nullptr;
}

// 플레이어 몸통(또는 피격 판정) 오른쪽 끝 right 에서 오른쪽 앞(0 이상)에 있는 적 탄 앞끝(x - radius)까지의 가장 작은 틈. 없으면 큰 값이다.
// 틈은 float 로 잰다
double EnemyShotGapAhead(const loomzero::World& world, float right) {
    float best = 1.0e9f;
    for (const loomzero::EnemyShot& s : world.EnemyShots()) {
        const float gap = s.x - s.radius - right;
        if (gap >= 0.0f) {
            best = std::min(best, gap);
        }
    }
    return best;
}

// 플레이어 피격 판정 쪽으로 가로로 날아오는 적 탄 가운데 탄 앞끝에서 피격 판정의 가까운 끝까지 틈이 가장 작은 탄(아직 닿지 않아 틈이 0 이상인 탄만,
// 같으면 먼저 쏜 탄). 없으면 nullptr 이고 gap 은 그대로다
const loomzero::EnemyShot* IncomingEnemyShot(const loomzero::World& world, float& gap) {
    const loomzero::HitBox hurt = world.PlayerHurtBox();
    const loomzero::EnemyShot* best = nullptr;
    for (const loomzero::EnemyShot& s : world.EnemyShots()) {
        float g = -1.0f;
        if (s.vx < 0.0f) {
            g = s.x - s.radius - loomzero::Right(hurt);
        } else if (s.vx > 0.0f) {
            g = loomzero::Left(hurt) - (s.x + s.radius);
        }
        if (g >= 0.0f && (best == nullptr || g < gap)) {
            best = &s;
            gap = g;
        }
    }
    return best;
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
    for (const loomzero::Mob& mob : world.Mobs()) {
        b.flash += mob.flashTicks;
    }
    b.x = player.body.x;
    b.y = player.body.y;
    b.charge = static_cast<int>(player.charge);
    b.swingTag = world.IsSwinging() ? player.swing.tag : std::string{};
    b.animFrame = player.anim.animator.ClipFrame();
    b.hitstop = world.HitstopTicks();
    b.cameraLead = world.CameraLead();
    b.enemyShots = static_cast<int>(world.EnemyShots().size());
    auto first = world.Mobs().begin();
    if (first != world.Mobs().end()) {
        b.firstMobHp = (*first).hp;
        b.firstMobX = (*first).body.x;
        b.firstMobY = (*first).body.y;
    }
    if (const loomzero::Mob* boss = world.FindBoss()) {
        b.bossHp = boss->hp;
        b.bossPoise = boss->poise;
        b.bossBreak = boss->breakTicks;
        b.bossTag = std::string(boss->anim.animator.Current());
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
        // 몸통 옆면을 문 칸의 안쪽 면에(문 전환이 걸어 들이는 자리), 발을 문 아래끝 바로 아래 칸의 윗면에 둔다
        const float x = room.DoorEntryX(side, loomzero::kTuning.playerWidth);
        const float feet = framework::TileOrigin(door->ty1 + 1, loomzero::kTileSize);
        world.WarpTo(static_cast<int>(i), x, feet - loomzero::kTuning.playerHeight * 0.5f);
        return true;
    }
    return false;
}

SceneHost::SceneHost(loomzero::World& world, loom::Host& host) : world_(world) { Register(host); }

void SceneHost::Step() {
    before_ = StepBefore::Take(world_);
    world_.Step(input_);
    events_ = MeasureStep(*before_, world_);
    sfx_ = world_.ConsumeSfxEvents();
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
    // 아래 *BeforeStep 은 이름에서 BeforeStep 을 뗀 지금 값 속성(PlayerX, BossHp, …)과 뜻이 같다(대상이 없을 때의 값도 같다)
    const auto last = [this]() { return before_ ? *before_ : StepBefore::Take(world_); };
    host.Property("PlayerXBeforeStep", [last]() -> double { return last().x; });
    host.Property("PlayerYBeforeStep", [last]() -> double { return last().y; });
    host.Property("PlayerChargeBeforeStep", [last]() -> int64_t { return last().charge; });
    host.Property("SwingTagBeforeStep", [last]() -> std::string { return last().swingTag; });
    host.Property("AnimFrameBeforeStep", [last]() -> int64_t { return last().animFrame; });
    host.Property("HitstopTicksBeforeStep", [last]() -> int64_t { return last().hitstop; });
    host.Property("CameraLeadBeforeStep", [last]() -> double { return last().cameraLead; });
    host.Property("EnemyShotCountBeforeStep", [last]() -> int64_t { return last().enemyShots; });
    host.Property("FirstMobHpBeforeStep", [last]() -> int64_t { return last().firstMobHp; });
    host.Property("FirstMobXBeforeStep", [last]() -> double { return last().firstMobX; });
    host.Property("FirstMobYBeforeStep", [last]() -> double { return last().firstMobY; });
    host.Property("BossHpBeforeStep", [last]() -> int64_t { return last().bossHp; });
    host.Property("BossPoiseBeforeStep", [last]() -> int64_t { return last().bossPoise; });
    host.Property("BossBreakTicksBeforeStep", [last]() -> int64_t { return last().bossBreak; });
    host.Property("BossAnimTagBeforeStep", [last]() -> std::string { return last().bossTag; });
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
    host.Property("PlayerCharge", [this]() -> int64_t { return static_cast<int64_t>(world_.PlayerState().charge); });
    // PlayerCharge 의 값(없음, 모으는 중, 다 모음). 값은 Entities.h ChargeLevel 이다
    loom::HostEnum chargeLevel{"ChargeLevel", {}};
    for (size_t i = 0; i < loomzero::kChargeLevelNames.size(); ++i) {
        chargeLevel.members.emplace_back(std::string(loomzero::kChargeLevelNames[i]), static_cast<int64_t>(i));
    }
    host.AddEnum(std::move(chargeLevel));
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

    // 플레이어 몸통(월드 픽셀). PlayerY 는 가운데 y, PlayerTop·PlayerFeetY 는 위·아래 끝 y, PlayerRight 는 오른쪽 끝 x, PlayerFacing 은
    // 바라보는 쪽(-1 왼쪽, 1 오른쪽), PlayerDeadTicks 는 쓰러진 뒤 다시 시작까지 남은 틱(살아 있으면 0)이다
    host.Property("PlayerY", [this]() -> double { return world_.PlayerState().body.y; });
    host.Property("PlayerTop", [this]() -> double { return loomzero::Top(world_.PlayerState().body); });
    host.Property("PlayerFeetY", [this]() -> double { return loomzero::Bottom(world_.PlayerState().body); });
    host.Property("PlayerRight", [this]() -> double { return loomzero::Right(world_.PlayerState().body); });
    host.Property("PlayerFacing", [this]() -> int64_t { return world_.PlayerState().body.facing; });
    host.Property("PlayerDeadTicks", [this]() -> int64_t { return world_.PlayerState().deadTicks; });

    // 방과 화면 크기(월드 픽셀). RoomName·RoomWidth·RoomHeight 는 지금 방, RoomHasBackdrop 은 지금 방이 원경이 있는 야외 방인지,
    // InTransition 은 문 전환(열림·스크롤·닫힘) 중인지, TileSize 는 칸 크기, ViewWidth·ViewHeight 는 카메라가 비추는 화면 크기다
    host.Property("RoomName", [this]() -> std::string_view { return world_.CurrentRoom().name; });
    host.Property("RoomWidth", [this]() -> double { return world_.CurrentRoom().PixelWidth(); });
    host.Property("RoomHeight", [this]() -> double { return world_.CurrentRoom().PixelHeight(); });
    host.Property("RoomHasBackdrop", [this]() { return !world_.CurrentRoom().backdrop.empty(); });
    host.Property("InTransition", [this]() { return world_.CurrentTransition().phase != loomzero::TransitionPhase::None; });
    host.Property("TileSize", []() -> int64_t { return loomzero::kTileSize; });
    host.Property("ViewWidth", []() -> int64_t { return loomzero::kVirtualWidth; });
    host.Property("ViewHeight", []() -> int64_t { return loomzero::kViewHeight; });

    // 로직 카메라(월드 픽셀). CameraY 는 CameraX 와 짝이고, CameraLead 는 선행 오프셋(바라보는 쪽 크기가 양수, 반대쪽이면 음수)이다.
    // CameraFollowsLead 는 카메라가 고정 구역 밖에서 (몸통 x + 선행 오프셋, 몸통 y)를 화면 가운데에 두고 방 끝에서 자른 자리에 있는지다.
    // CameraLockZone 은 지금 든 고정 구역 번호(없으면 -1), CameraLockBlending 은 구역 카메라로 섞는 중인지, CameraLockCount 는 지금 방의 고정 구역 수다.
    // CameraLockX·Y·Width·Height(zone) 는 지금 방 zone 번 고정 구역 사각형(월드 픽셀)이고 없는 번호는 런타임 오류다
    host.Property("CameraY", [this]() -> int64_t { return world_.CameraY(); });
    host.Property("CameraLead", [this]() -> double { return world_.CameraLead(); });
    host.Property("CameraFollowsLead", [this]() {
        const loomzero::Body& b = world_.PlayerState().body;
        const loomzero::Room& room = world_.CurrentRoom();
        const auto axis = [](float center, float roomSize, float view) {
            const float pos = center - view * 0.5f;
            return framework::SnapToPixel(roomSize >= view ? std::clamp(pos, 0.0f, roomSize - view) : roomSize - view);
        };
        return world_.CameraLockZone() < 0 &&
               world_.CameraX() == axis(b.x + world_.CameraLead(), room.PixelWidth(), static_cast<float>(loomzero::kVirtualWidth)) &&
               world_.CameraY() == axis(b.y, room.PixelHeight(), static_cast<float>(loomzero::kViewHeight));
    });
    host.Property("CameraLockZone", [this]() -> int64_t { return world_.CameraLockZone(); });
    host.Property("CameraLockBlending", [this]() { return world_.CameraLockBlending(); });
    host.Property("CameraLockCount", [this]() -> int64_t { return static_cast<int64_t>(world_.CurrentRoom().cameraLocks.size()); });
    const auto lockField = [this](const char* name, int loomzero::CameraLock::*member) {
        return [this, name, member](loom::HostCall& call) -> std::optional<std::string> {
            const auto& locks = world_.CurrentRoom().cameraLocks;
            const int64_t zone = call.args[0].integer;
            if (zone < 0 || zone >= static_cast<int64_t>(locks.size())) {
                return std::string(name) + ": 고정 구역 " + std::to_string(zone) + " 이 없다(구역 " + std::to_string(locks.size()) + "개)";
            }
            const int value = locks[static_cast<size_t>(zone)].*member;
            call.result = loom::Value::Int(value * loomzero::kTileSize);
            return std::nullopt;
        };
    };
    host.Add({"CameraLockX(zone)", {loom::HostType::Int}, false, loom::HostType::Int, lockField("CameraLockX", &loomzero::CameraLock::tx)});
    host.Add({"CameraLockY(zone)", {loom::HostType::Int}, false, loom::HostType::Int, lockField("CameraLockY", &loomzero::CameraLock::ty)});
    host.Add({"CameraLockWidth(zone)", {loom::HostType::Int}, false, loom::HostType::Int,
              lockField("CameraLockWidth", &loomzero::CameraLock::w)});
    host.Add({"CameraLockHeight(zone)", {loom::HostType::Int}, false, loom::HostType::Int,
              lockField("CameraLockHeight", &loomzero::CameraLock::h)});

    // 그리기 카메라(연출 줌·초점). ViewZoom 은 배율, ViewX·ViewY 는 화면 왼쪽 위(월드 픽셀)이고, ViewOnLogicCamera 는 연출이 없어
    // 배율 1 에 로직 카메라(CameraX, CameraY)와 같은 자리인지다. ZoomCamera 는 배율을 ticks 틱 동안 옮기고(0 이면 바로),
    // FocusCamera 는 화면 가운데를 월드 (x, y) 로 ticks 틱 동안 옮기며, FollowCamera 는 ticks 틱 동안 다시 로직 카메라를 따라간다
    host.Property("ViewZoom", [this]() -> double { return world_.ViewCamera().zoom; });
    host.Property("ViewX", [this]() -> double { return world_.ViewCamera().x; });
    host.Property("ViewY", [this]() -> double { return world_.ViewCamera().y; });
    host.Property("ViewOnLogicCamera", [this]() {
        const loomzero::RenderCamera cam = world_.ViewCamera();
        return cam.zoom == 1.0f && cam.x == static_cast<float>(world_.CameraX()) && cam.y == static_cast<float>(world_.CameraY());
    });
    host.Bind("ZoomCamera(zoom, ticks)", [this](double zoom, int64_t ticks) {
        world_.ZoomCamera(static_cast<float>(zoom), static_cast<int>(ticks));
    });
    host.Bind("FocusCamera(x, y, ticks)", [this](double x, double y, int64_t ticks) {
        world_.FocusCamera(static_cast<float>(x), static_cast<float>(y), static_cast<int>(ticks));
    });
    host.Bind("FollowCamera(ticks)", [this](int64_t ticks) { world_.FollowCamera(static_cast<int>(ticks)); });

    // 체크포인트(지금 방의 index 번). CheckpointCount 는 지금 방의 체크포인트 수, CheckpointActive 는 켜졌는지, CheckpointSpotX·FeetY 는
    // 다시 시작 자리(몸통 가운데 x, 발 높이, 월드 픽셀)이고 없는 번호는 런타임 오류다. RetryCount 는 쓰러져 다시 시작한 횟수다
    host.Property("CheckpointCount", [this]() -> int64_t { return static_cast<int64_t>(world_.CurrentRoom().checkpoints.size()); });
    host.Bind("CheckpointActive(index)", [this](int64_t index) { return world_.CheckpointActive(world_.CurrentRoomIndex(), static_cast<int>(index)); });
    const auto spotField = [this](const char* name, bool feet) {
        return [this, name, feet](loom::HostCall& call) -> std::optional<std::string> {
            const auto& points = world_.CurrentRoom().checkpoints;
            const int64_t index = call.args[0].integer;
            if (index < 0 || index >= static_cast<int64_t>(points.size())) {
                return std::string(name) + ": 체크포인트 " + std::to_string(index) + " 이 없다(체크포인트 " + std::to_string(points.size()) + "개)";
            }
            const loomzero::Checkpoint& cp = points[static_cast<size_t>(index)];
            call.result = loom::Value::Float(feet ? cp.SpotFeetY() : cp.SpotX());
            return std::nullopt;
        };
    };
    host.Add({"CheckpointSpotX(index)", {loom::HostType::Int}, false, loom::HostType::Float, spotField("CheckpointSpotX", false)});
    host.Add({"CheckpointSpotFeetY(index)", {loom::HostType::Int}, false, loom::HostType::Float, spotField("CheckpointSpotFeetY", true)});
    host.Property("RetryCount", [this]() -> int64_t { return world_.RetryCount(); });
    host.Bind("SetPlayerHp(hp)", [this](int64_t hp) { world_.SetPlayerHp(static_cast<int>(hp)); });

    // 지금 방의 첫 살아 있는 잡몹 몸통 가운데(월드 픽셀, 없으면 0)와 왼쪽으로 날아가는 플레이어 샷 수
    host.Property("FirstMobX", [this]() -> double { return FirstMob(world_) != nullptr ? FirstMob(world_)->body.x : 0.0f; });
    host.Property("FirstMobY", [this]() -> double { return FirstMob(world_) != nullptr ? FirstMob(world_)->body.y : 0.0f; });
    host.Property("LeftwardShotCount", [this]() -> int64_t {
        return std::count_if(world_.Shots().begin(), world_.Shots().end(), [](const loomzero::Shot& s) { return s.vx < 0.0f; });
    });

    host.Property("PlayerDead", [this]() { return world_.PlayerState().deadTicks > 0; });
    // 저스트 대시: 남은 회피 창·성공 무적(판정 수)·창이 다시 열리기까지 남은 틱
    host.Property("PlayerDodgeTicks", [this]() -> int64_t { return world_.PlayerState().dodgeTicks; });
    host.Property("PlayerDodgeInvulnTicks", [this]() -> int64_t { return world_.PlayerState().dodgeInvulnTicks; });
    host.Property("PlayerDodgeCooldownTicks", [this]() -> int64_t { return world_.PlayerState().dodgeCooldownTicks; });
    // 튕겨 나간 플레이어 샷 수
    host.Property("DeflectedShotCount", [this]() -> int64_t {
        return std::count_if(world_.Shots().begin(), world_.Shots().end(), [](const loomzero::Shot& s) { return s.deflected; });
    });

    // 적 탄. EnemyShotsOfKind 는 kind(ShotKind) 인 적 탄 수다. *GapFromBody·*GapFromHurtBox 는 플레이어 몸통(피격 판정) 오른쪽 끝에서
    // 오른쪽 앞에 있는 적 탄 앞끝까지의 가장 작은 틈(픽셀, 지나친 탄은 빼고 없으면 큰 값)이다
    host.Property("EnemyShotCount", [this]() -> int64_t { return static_cast<int64_t>(world_.EnemyShots().size()); });
    loom::HostEnum shotKind{"ShotKind", {}};
    for (int i = 0; i < loomzero::kShotKindCount; ++i) {
        shotKind.members.emplace_back(loomzero::ShotKindName(static_cast<loomzero::ShotKind>(i)), i);
    }
    host.AddEnum(std::move(shotKind));
    host.Bind("EnemyShotsOfKind(kind)", [this](int64_t kind) -> int64_t {
        return std::count_if(world_.EnemyShots().begin(), world_.EnemyShots().end(),
                             [kind](const loomzero::EnemyShot& s) { return static_cast<int64_t>(s.kind) == kind; });
    });
    host.Property("EnemyShotGapFromBody", [this]() { return EnemyShotGapAhead(world_, loomzero::Right(world_.PlayerState().body)); });
    host.Property("EnemyShotGapFromHurtBox", [this]() { return EnemyShotGapAhead(world_, loomzero::Right(world_.PlayerHurtBox())); });
    // 양쪽에서 피격 판정 쪽으로 날아오는 가장 가까운 적 탄(IncomingEnemyShot)의 틈(없으면 큰 값)과 종류(ShotKind, 없으면 -1)
    host.Property("IncomingShotGap", [this]() -> double {
        float gap = 1.0e9f;
        IncomingEnemyShot(world_, gap);
        return gap;
    });
    host.Property("IncomingShotKind", [this]() -> int64_t {
        float gap = 0.0f;
        const loomzero::EnemyShot* shot = IncomingEnemyShot(world_, gap);
        return shot != nullptr ? static_cast<int64_t>(shot->kind) : -1;
    });

    // 지금 방의 첫 살아 있는 잡몹(FirstMobPresent 는 그런 잡몹이 있는지). 없으면 FirstMobHp 는 -1, FirstMobGuarded 는 false, FirstMobHurtGap 은 큰 값이다.
    // FirstMobHurtGap 은 첫 잡몹 피격 판정 왼쪽 끝에서 플레이어 몸통 오른쪽 끝까지의 틈(픽셀, 겹치면 음수)이다.
    // ScriptMobGap(script) 은 이름이 script 인 잡몹(여럿이면 마지막으로 찾은 것)의 몸통 왼쪽 끝에서 플레이어 몸통 오른쪽 끝까지의 틈이고,
    // 그런 잡몹이 없으면 아주 작은 값(-1e9)이다
    host.Property("FirstMobPresent", [this]() { return FirstMob(world_) != nullptr; });
    host.Property("FirstMobHp", [this]() -> int64_t { return FirstMob(world_) != nullptr ? FirstMob(world_)->hp : -1; });
    host.Property("FirstMobGuarded", [this]() { return FirstMob(world_) != nullptr && FirstMob(world_)->guarded; });
    host.Property("FirstMobHurtGap", [this]() -> double {
        const loomzero::Mob* mob = FirstMob(world_);
        return mob != nullptr ? loomzero::Left(world_.MobHurtBox(*mob)) - loomzero::Right(world_.PlayerState().body) : 1.0e9f;
    });
    host.Bind("ScriptMobGap(script)", [this](std::string script) -> double {
        float gap = -1.0e9f;
        for (const loomzero::Mob& mob : world_.Mobs()) {
            if (world_.MobScript(mob) == script) {
                gap = loomzero::Left(mob.body) - loomzero::Right(world_.PlayerState().body);
            }
        }
        return gap;
    });

    // 보스(지금 방의 첫 살아 있는 보스 잡몹, FindBoss. BossPresent 는 그런 보스가 있는지). 없으면 BossHp·BossMaxHp 는 -1, BossGuarded·BossAttackBoxOn 은 false,
    // BossAnimTag 는 빈 문자열, BossGapX 는 큰 값이다. BossGapX 는 보스 몸통 가운데 x 에서 플레이어 몸통 가운데 x 를 뺀 값이다.
    // BossAttackBoxOn 은 보스 공격 상자가 켜졌는지, DoorsLocked 는 문이 잠겼는지, BossDefeatedHere 는 지금 방의 보스 처치가 적혔는지다
    host.Property("BossPresent", [this]() { return world_.FindBoss() != nullptr; });
    host.Property("BossHp", [this]() -> int64_t { return world_.FindBoss() != nullptr ? world_.FindBoss()->hp : -1; });
    host.Property("BossMaxHp", [this]() -> int64_t { return world_.FindBoss() != nullptr ? world_.FindBoss()->maxHp : -1; });
    host.Property("BossGuarded", [this]() { return world_.FindBoss() != nullptr && world_.FindBoss()->guarded; });
    host.Property("BossAttackBoxOn", [this]() {
        loomzero::HitBox attack;
        return world_.FindBoss() != nullptr && world_.MobAttackBox(*world_.FindBoss(), attack);
    });
    host.Property("BossAnimTag", [this]() -> std::string_view {
        return world_.FindBoss() != nullptr ? world_.FindBoss()->anim.animator.Current() : std::string_view{};
    });
    // 보스의 맞는 부위(World::MobHurtRegion). BossHurtOn 은 지금 맞는 부위가 있는지(장갑 보스는 시트 피격 상자가 켜진 프레임만), BossHurtBottom 은
    // 그 아래 끝 y 다(없으면 큰 값). 장갑 보스의 약점 높이를 노리는 봇이 쓴다
    host.Property("BossHurtOn", [this]() {
        loomzero::HitBox hurt;
        return world_.FindBoss() != nullptr && world_.MobHurtRegion(*world_.FindBoss(), hurt);
    });
    host.Property("BossHurtBottom", [this]() -> double {
        loomzero::HitBox hurt;
        return world_.FindBoss() != nullptr && world_.MobHurtRegion(*world_.FindBoss(), hurt) ? loomzero::Bottom(hurt) : 1.0e9f;
    });
    host.Property("BossGapX", [this]() -> double {
        const loomzero::Mob* boss = world_.FindBoss();
        return boss != nullptr ? boss->body.x - world_.PlayerState().body.x : 1.0e9f;
    });
    host.Property("DoorsLocked", [this]() { return world_.DoorsLocked(); });
    host.Property("BossDefeatedHere", [this]() { return world_.BossDefeated(world_.CurrentRoomIndex()); });
    // 보스 브레이크 게이지(없으면 BossPoise·BossPoiseMax·BossBreakTicks 는 -1, BossBreakWarning 은 false). BossBreakTicks 는 남은 브레이크 틱(0 이면 브레이크가 아니다),
    // BossBreakWarning 은 브레이크가 끝나기 전 예고 구간인지다
    host.Property("BossPoise", [this]() -> int64_t { return world_.FindBoss() != nullptr ? world_.FindBoss()->poise : -1; });
    host.Property("BossPoiseMax", [this]() -> int64_t { return world_.FindBoss() != nullptr ? world_.FindBoss()->poiseMax : -1; });
    host.Property("BossBreakTicks", [this]() -> int64_t { return world_.FindBoss() != nullptr ? world_.FindBoss()->breakTicks : -1; });
    host.Property("BossBreakWarning", [this]() {
        return world_.FindBoss() != nullptr && loomzero::World::BreakWarning(*world_.FindBoss());
    });
    // 보스 확정 딜 타임(없으면 BossPunishTicks 는 -1, BossPunishWarning 은 false). BossPunishTicks 는 남은 딜 타임 틱(0 이면 딜 타임이 아니다),
    // BossPunishWarning 은 딜 타임이 끝나기 전 김을 끊는 예고 구간인지다
    host.Property("BossPunishTicks", [this]() -> int64_t { return world_.FindBoss() != nullptr ? world_.FindBoss()->punishTicks : -1; });
    host.Property("BossPunishWarning", [this]() {
        return world_.FindBoss() != nullptr && loomzero::World::PunishWarning(*world_.FindBoss());
    });

    // 효과음. Sfx 는 게임의 효과음 enum 과 같은 멤버다. StepSfxCount 는 지난 Step 에 난 sfx 효과음 수다(Step 마다 대기열을 비워 센다)
    loom::HostEnum sfxEnum{"Sfx", {}};
    for (int i = 0; i < loomzero::kSfxCount; ++i) {
        sfxEnum.members.emplace_back(loomzero::SfxName(static_cast<loomzero::Sfx>(i)), i);
    }
    host.AddEnum(std::move(sfxEnum));
    host.Bind("StepSfxCount(sfx)", [this](int64_t sfx) -> int64_t {
        return std::count(sfx_.begin(), sfx_.end(), static_cast<loomzero::Sfx>(sfx));
    });

    // 튜닝. 필드는 tuning.json 표(TuningGroups)의 필드 이름으로 찾고(표 순서 첫 일치), 종류가 다르거나 없는 이름은 런타임 오류다.
    // TuningInt·TuningFloat 은 지금 값을 읽고, SetTuningBool 은 켜고 끄는 필드를 바꾼다(이 장면이 도는 동안만, 파일은 건드리지 않는다)
    const auto tuningField = [](const std::string& name, loomzero::TuningKind kind) -> const loomzero::TuningField* {
        const loomzero::TuningField* field = FindTuningField(name);
        return field != nullptr && field->kind == kind ? field : nullptr;
    };
    host.Add({"TuningInt(name)", {loom::HostType::String}, false, loom::HostType::Int,
              [tuningField](loom::HostCall& call) -> std::optional<std::string> {
                  const std::string name = call.strings.GetString(call.args[0].stringId);
                  const loomzero::TuningField* field = tuningField(name, loomzero::TuningKind::Int);
                  if (field == nullptr) {
                      return "TuningInt: 정수 튜닝 " + name + " 이 없다";
                  }
                  call.result = loom::Value::Int(loomzero::kTuning.*field->intMember);
                  return std::nullopt;
              }});
    host.Add({"TuningFloat(name)", {loom::HostType::String}, false, loom::HostType::Float,
              [tuningField](loom::HostCall& call) -> std::optional<std::string> {
                  const std::string name = call.strings.GetString(call.args[0].stringId);
                  const loomzero::TuningField* field = tuningField(name, loomzero::TuningKind::Float);
                  if (field == nullptr) {
                      return "TuningFloat: 실수 튜닝 " + name + " 이 없다";
                  }
                  call.result = loom::Value::Float(loomzero::kTuning.*field->floatMember);
                  return std::nullopt;
              }});
    host.Add({"SetTuningBool(name, on)", {loom::HostType::String, loom::HostType::Bool}, false, std::nullopt,
              [tuningField](loom::HostCall& call) -> std::optional<std::string> {
                  const std::string name = call.strings.GetString(call.args[0].stringId);
                  const loomzero::TuningField* field = tuningField(name, loomzero::TuningKind::Bool);
                  if (field == nullptr) {
                      return "SetTuningBool: 켜고 끄는 튜닝 " + name + " 이 없다";
                  }
                  loomzero::MutableTuning().*field->boolMember = call.args[1].boolean;
                  return std::nullopt;
              }});

    // 준비. WarpToDoor 는 이름이 room 인 방의 side 쪽(-1 왼쪽, 1 오른쪽) 문 앞으로 옮기고 그 자리를 다시 시작 자리로 삼는다
    host.Add({"WarpToDoor(room, side)", {loom::HostType::String, loom::HostType::Int}, false, std::nullopt,
              [this](loom::HostCall& call) -> std::optional<std::string> {
                  const std::string room = call.strings.GetString(call.args[0].stringId);
                  if (!WarpToDoor(world_, room, call.args[1].integer < 0 ? -1 : 1)) {
                      return "WarpToDoor: " + room + " 방이나 그쪽 문이 없다";
                  }
                  return std::nullopt;
              }});

    // 개발 API. WarpToRoom 은 이름이 room 인 방으로 옮기고 그 자리를 다시 시작 자리로 삼는다(없으면 런타임 오류).
    // SpawnDebugMob 은 이름이 script 인 잡몹을 지금 방 맨 아래 칸 줄의 윗면 위, tileX 칸 열 가운데에 띄운다(띄우지 못하면 런타임 오류).
    // 연습 설정: SetGodMode 는 피해를 막고, SetMobsInvincible 은 잡몹 체력을 깎지 않으며, SetDummyHp 는 표적(Dummy) 체력이고,
    // SetDummyFire 는 표적의 사격 방식(DummyFire)을, SetDummyFireInterval 은 쏘는 간격(틱)을, SetDummyShotSpeed 는 탄 속도(px/s)를,
    // SetDummyShotKind 는 표적이 쏘는 탄 종류(ShotKind)를 정한다
    // FinishBoss 는 살아 있는 보스(없으면 아무것도 안 함)에게 남은 체력만큼, DamageBoss 는 amount 만큼(0 이하면 아무것도 안 함) 피해를 준다
    host.Add({"WarpToRoom(room)", {loom::HostType::String}, false, std::nullopt,
              [this](loom::HostCall& call) -> std::optional<std::string> {
                  const std::string room = call.strings.GetString(call.args[0].stringId);
                  const int index = world_.FindRoomIndex(room);
                  if (index < 0) {
                      return "WarpToRoom: " + room + " 방이 없다";
                  }
                  world_.WarpToRoom(index);
                  return std::nullopt;
              }});
    host.Add({"SpawnDebugMob(script, tileX)", {loom::HostType::String, loom::HostType::Int}, false, std::nullopt,
              [this](loom::HostCall& call) -> std::optional<std::string> {
                  const std::string script = call.strings.GetString(call.args[0].stringId);
                  const float feet = framework::TileOrigin(world_.CurrentRoom().height - 1, loomzero::kTileSize);
                  const float x = framework::TileCenter(static_cast<int>(call.args[1].integer), loomzero::kTileSize);
                  if (!world_.SpawnDebugMob(script, x, feet)) {
                      return "SpawnDebugMob: " + script + " 잡몹을 띄우지 못했다";
                  }
                  return std::nullopt;
              }});
    host.Bind("SetGodMode(on)", [this](bool on) { world_.MutablePractice().godMode = on; });
    host.Bind("SetMobsInvincible(on)", [this](bool on) { world_.MutablePractice().mobsInvincible = on; });
    host.Bind("SetDummyHp(hp)", [this](int64_t hp) { world_.MutablePractice().dummyHp = static_cast<int>(hp); });
    loom::HostEnum dummyFire{"DummyFire", {}};
    for (int i = 0; i < loomzero::kDummyFireCount; ++i) {
        dummyFire.members.emplace_back(loomzero::DummyFireName(static_cast<loomzero::DummyFire>(i)), i);
    }
    host.AddEnum(std::move(dummyFire));
    host.Add({"SetDummyFire(mode)", {loom::HostType::Int}, false, std::nullopt,
              [this](loom::HostCall& call) -> std::optional<std::string> {
                  const int64_t mode = call.args[0].integer;
                  if (mode < 0 || mode >= loomzero::kDummyFireCount) {
                      return "SetDummyFire: DummyFire 가 아니다(" + std::to_string(mode) + ")";
                  }
                  world_.MutablePractice().dummyFire = static_cast<loomzero::DummyFire>(mode);
                  return std::nullopt;
              }});
    host.Bind("SetDummyFireInterval(ticks)", [this](int64_t ticks) { world_.MutablePractice().dummyFireIntervalTicks = static_cast<int>(ticks); });
    host.Bind("SetDummyShotSpeed(speed)", [this](double speed) { world_.MutablePractice().dummyShotSpeed = static_cast<float>(speed); });
    host.Add({"SetDummyShotKind(kind)", {loom::HostType::Int}, false, std::nullopt,
              [this](loom::HostCall& call) -> std::optional<std::string> {
                  const int64_t kind = call.args[0].integer;
                  if (kind < 0 || kind >= loomzero::kShotKindCount) {
                      return "SetDummyShotKind: ShotKind 가 아니다(" + std::to_string(kind) + ")";
                  }
                  world_.MutablePractice().dummyShotKind = static_cast<loomzero::ShotKind>(kind);
                  return std::nullopt;
              }});
    host.Bind("FinishBoss", [this]() {
        const auto& mobs = world_.Mobs();
        for (size_t i = 0; i < mobs.Size(); ++i) {
            if (mobs.IsLive(i) && mobs[i].boss) {
                world_.DamageMob(i, mobs[i].hp);
                return;
            }
        }
    });
    host.Bind("DamageBoss(amount)", [this](int64_t amount) {
        const auto& mobs = world_.Mobs();
        for (size_t i = 0; i < mobs.Size() && amount > 0; ++i) {
            if (mobs.IsLive(i) && mobs[i].boss) {
                world_.DamageMob(i, static_cast<int>(amount));
                return;
            }
        }
    });

    // 경고 한 줄을 stderr 에 적는다(실패가 아니다)
    host.Bind("Warn(message)", [](std::string message) { std::fprintf(stderr, "%s\n", message.c_str()); });

    // 지금 방 기믹(index 는 방 데이터의 기믹 순서). GimmickX·Y 는 지금 가운데, Width·Height 는 크기, HomeX·Y 와 TargetX·Y 는 처음 자리와
    // 경로 끝 가운데(월드 픽셀)이고 없는 번호는 런타임 오류다. PlayerGimmick 은 플레이어가 서 있는 기믹 번호이고 아니면 -1 이다
    host.Property("GimmickCount", [this]() -> int64_t { return static_cast<int64_t>(world_.Gimmicks().Size()); });
    const auto gimmickField = [this](const char* name, float loomzero::Gimmick::*member) {
        return [this, name, member](loom::HostCall& call) -> std::optional<std::string> {
            const auto& gimmicks = world_.Gimmicks();
            const int64_t index = call.args[0].integer;
            if (index < 0 || index >= static_cast<int64_t>(gimmicks.Size()) || !gimmicks.IsLive(static_cast<size_t>(index))) {
                return std::string(name) + ": 기믹 " + std::to_string(index) + " 이 없다(기믹 칸 " + std::to_string(gimmicks.Size()) + "개)";
            }
            call.result = loom::Value::Float(gimmicks[static_cast<size_t>(index)].*member);
            return std::nullopt;
        };
    };
    using G = loomzero::Gimmick;
    host.Add({"GimmickX(index)", {loom::HostType::Int}, false, loom::HostType::Float, gimmickField("GimmickX", &G::x)});
    host.Add({"GimmickY(index)", {loom::HostType::Int}, false, loom::HostType::Float, gimmickField("GimmickY", &G::y)});
    host.Add({"GimmickWidth(index)", {loom::HostType::Int}, false, loom::HostType::Float, gimmickField("GimmickWidth", &G::w)});
    host.Add({"GimmickHeight(index)", {loom::HostType::Int}, false, loom::HostType::Float, gimmickField("GimmickHeight", &G::h)});
    host.Add({"GimmickHomeX(index)", {loom::HostType::Int}, false, loom::HostType::Float, gimmickField("GimmickHomeX", &G::homeX)});
    host.Add({"GimmickHomeY(index)", {loom::HostType::Int}, false, loom::HostType::Float, gimmickField("GimmickHomeY", &G::homeY)});
    host.Add({"GimmickTargetX(index)", {loom::HostType::Int}, false, loom::HostType::Float, gimmickField("GimmickTargetX", &G::targetX)});
    host.Add({"GimmickTargetY(index)", {loom::HostType::Int}, false, loom::HostType::Float, gimmickField("GimmickTargetY", &G::targetY)});
    host.Property("PlayerGimmick", [this]() -> int64_t { return world_.PlayerState().gimmick; });

    // 지금 방 기믹의 상태(번호는 위와 같다). GimmickOneWay 는 충돌 모양이 원웨이인지, GimmickVisible 은 그려지는지, GimmickShaking 은
    // 그리기 상태가 흔들림인지이고 없는 번호는 런타임 오류다
    const auto gimmickFlag = [this](const char* name, bool (*get)(const loomzero::Gimmick&)) {
        return [this, name, get](loom::HostCall& call) -> std::optional<std::string> {
            const auto& gimmicks = world_.Gimmicks();
            const int64_t index = call.args[0].integer;
            if (index < 0 || index >= static_cast<int64_t>(gimmicks.Size()) || !gimmicks.IsLive(static_cast<size_t>(index))) {
                return std::string(name) + ": 기믹 " + std::to_string(index) + " 이 없다(기믹 칸 " + std::to_string(gimmicks.Size()) + "개)";
            }
            call.result = loom::Value::Bool(get(gimmicks[static_cast<size_t>(index)]));
            return std::nullopt;
        };
    };
    host.Add({"GimmickOneWay(index)", {loom::HostType::Int}, false, loom::HostType::Bool,
              gimmickFlag("GimmickOneWay", [](const G& g) { return g.shape == loomzero::GimmickShape::OneWay; })});
    host.Add({"GimmickVisible(index)", {loom::HostType::Int}, false, loom::HostType::Bool,
              gimmickFlag("GimmickVisible", [](const G& g) { return g.visible; })});
    host.Add({"GimmickShaking(index)", {loom::HostType::Int}, false, loom::HostType::Bool,
              gimmickFlag("GimmickShaking", [](const G& g) { return g.look == loomzero::GimmickLook::Shake; })});

    // GimmickSolid 는 충돌 모양이 Solid(칸을 고체로 덮어쓰는 부서지는 벽)인지다. 없는 번호는 런타임 오류다
    host.Add({"GimmickSolid(index)", {loom::HostType::Int}, false, loom::HostType::Bool,
              gimmickFlag("GimmickSolid", [](const G& g) { return g.shape == loomzero::GimmickShape::Solid; })});

    // 속성 칩. Element 는 게임의 속성 enum 과 같은 멤버다. EquippedChip 은 끼운 칩(칩이 없으면 None), ChipUnlocked 는 element 칩을 해금했는지,
    // ChargedShotElement 는 화면의 첫 차지샷(쏜 순서)에 실린 속성이고 차지샷이 없으면 -1 이다. SetChip 은 element 칩을 해금하고 끼운다(None 은 칩을 뺀다).
    // 없는 element 는 런타임 오류다
    loom::HostEnum element{"Element", {}};
    for (size_t i = 0; i < loomzero::kElementNames.size(); ++i) {
        element.members.emplace_back(std::string(loomzero::kElementNames[i]), static_cast<int64_t>(i));
    }
    host.AddEnum(std::move(element));
    const auto elementArg = [](loom::HostCall& call, const char* name, loomzero::Element& out) -> std::optional<std::string> {
        const int64_t value = call.args[0].integer;
        if (value < 0 || value >= static_cast<int64_t>(loomzero::Element::Count)) {
            return std::string(name) + ": Element 가 아니다(" + std::to_string(value) + ")";
        }
        out = static_cast<loomzero::Element>(value);
        return std::nullopt;
    };
    host.Property("EquippedChip", [this]() -> int64_t { return static_cast<int64_t>(world_.EquippedChip()); });
    host.Add({"ChipUnlocked(element)", {loom::HostType::Int}, false, loom::HostType::Bool,
              [this, elementArg](loom::HostCall& call) -> std::optional<std::string> {
                  loomzero::Element element = loomzero::Element::None;
                  if (std::optional<std::string> error = elementArg(call, "ChipUnlocked", element)) {
                      return error;
                  }
                  call.result = loom::Value::Bool(world_.ChipUnlocked(element));
                  return std::nullopt;
              }});
    host.Property("ChargedShotElement", [this]() -> int64_t {
        const auto& shots = world_.Shots();
        const auto it = std::find_if(shots.begin(), shots.end(), [](const loomzero::Shot& s) { return s.charged; });
        return it != shots.end() ? static_cast<int64_t>(it->element) : -1;
    });
    host.Add({"SetChip(element)", {loom::HostType::Int}, false, std::nullopt,
              [this, elementArg](loom::HostCall& call) -> std::optional<std::string> {
                  loomzero::Element element = loomzero::Element::None;
                  if (std::optional<std::string> error = elementArg(call, "SetChip", element)) {
                      return error;
                  }
                  world_.SetChipUnlocked(element, true);
                  world_.EquipChip(element);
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

std::vector<std::string> FindAncestorScripts(std::span<const loom::FolderFile> files) {
    std::vector<std::string> ancestors;
    for (const loom::FolderFile& file : files) {
        // 주석·문자열을 건너뛰며 이름과 기호 토큰을 뽑고, 끝의 네 토큰이 script 이름 : 조상 이면 조상을 적는다
        const std::string_view text = file.text;
        std::array<std::string_view, 4> recent{};
        size_t i = 0;
        const auto isName = [](char c, bool first) {
            return c == '_' || std::isalpha(static_cast<unsigned char>(c)) || (!first && std::isdigit(static_cast<unsigned char>(c)));
        };
        while (i < text.size()) {
            const char c = text[i];
            if (std::isspace(static_cast<unsigned char>(c))) {
                ++i;
                continue;
            }
            if (text.substr(i, 2) == "//") {
                const size_t end = text.find('\n', i);
                i = end == std::string_view::npos ? text.size() : end;
                continue;
            }
            if (text.substr(i, 2) == "/*") {
                const size_t end = text.find("*/", i + 2);
                i = end == std::string_view::npos ? text.size() : end + 2;
                continue;
            }
            std::string_view token;
            if (c == '"') {
                size_t j = i + 1;
                while (j < text.size() && text[j] != '"' && text[j] != '\n') {
                    j += text[j] == '\\' && j + 1 < text.size() ? 2 : 1;
                }
                i = std::min(j + 1, text.size());
                token = "\"";
            } else if (isName(c, true)) {
                size_t j = i + 1;
                while (j < text.size() && isName(text[j], false)) {
                    ++j;
                }
                token = text.substr(i, j - i);
                i = j;
            } else {
                token = text.substr(i, 1);
                ++i;
            }
            std::rotate(recent.begin(), recent.begin() + 1, recent.end());
            recent.back() = token;
            if (recent[0] == "script" && isName(recent[1].front(), true) && recent[2] == ":" && isName(recent[3].front(), true)) {
                ancestors.emplace_back(recent[3]);
            }
        }
    }
    std::sort(ancestors.begin(), ancestors.end());
    ancestors.erase(std::unique(ancestors.begin(), ancestors.end()), ancestors.end());
    return ancestors;
}

bool LoadSceneScripts(loom::ScriptRuntime& runtime, const std::filesystem::path& sceneDir, std::vector<std::string>& scenes,
                      std::string& error) {
    std::vector<loom::FolderFile> files;
    if (!loom::ReadFolderFiles(sceneDir, ".loom", "장면 스크립트", files, error)) {
        return false;
    }
    // 유닛은 files 의 원문을 빌려 쓴다. LoadUnits 가 끝날 때까지 files 가 살아 있다
    std::vector<loom::SourceUnit> units;
    units.reserve(files.size());
    for (const loom::FolderFile& file : files) {
        units.push_back({file.name, file.text});
    }
    if (!runtime.LoadUnits(units, error, framework::kTickRate)) {
        return false;
    }
    const std::vector<std::string> ancestors = FindAncestorScripts(files);
    scenes.clear();
    for (const loom::ScriptInfo& info : runtime.Module()->scripts) {
        if (!std::binary_search(ancestors.begin(), ancestors.end(), info.name)) {
            scenes.push_back(info.name);
        }
    }
    return true;
}

std::string FindSceneScript(std::span<const std::string> scenes, std::string_view scene) {
    const std::string wanted = scene.empty() ? SceneNameOf(kDefaultSceneScript) : std::string(scene);
    for (const std::string& script : scenes) {
        if (SceneNameOf(script) == wanted) {
            return script;
        }
    }
    return {};
}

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

bool LoadSceneWorld(loomzero::World& world, const std::filesystem::path& gameDir, const std::string& script, std::string& error) {
    std::string fixedText;
    const bool fixedRoom = ReadFixedRoom(gameDir / kSceneScriptDir, script, fixedText);
    const bool roomsLoaded = fixedRoom ? true : world.LoadRoomDirectory(gameDir / "Rooms", error);
    return roomsLoaded && world.LoadScripts(gameDir / "Scripts", error) && (!fixedRoom || world.LoadRoomText(script, fixedText, error)) &&
           world.LoadSprites(gameDir / "Assets", error);
}

bool RunScene(loom::ScriptRuntime& runtime, SceneHost& host, const loomzero::World& world, const std::string& script, std::string& report) {
    loom::Scheduler& scheduler = *runtime.Scheduler();
    scheduler.SpawnScript(script);
    const std::string scene = SceneNameOf(script);
    bool ok = true;
    for (;;) {
        runtime.Tick();
        if (!runtime.RuntimeErrors().empty()) {
            report += "장면 스크립트 오류: " + loom::FormatRuntimeError(runtime.RuntimeErrors().front()) + "\n";
            ok = false;
            break;
        }
        if (host.EndRequested() || scheduler.Idle()) {
            break;
        }
        if (host.Ticks() >= kMaxSceneTicks) {
            report += scene + " 장면: " + std::to_string(kMaxSceneTicks) + " 틱 안에 끝나지 않았다(EndScene 이 없다)\n";
            ok = false;
            break;
        }
        host.Step();
    }
    // 장면 끝 검사: 하나라도 아니오면 남긴 순서대로 "이름(예/아니오)" 를 한 줄에 적는다
    bool checksOk = true;
    std::string line;
    for (const SceneCheck& check : host.Checks()) {
        checksOk = checksOk && check.ok;
        line += (line.empty() ? "" : "·") + check.name + (check.ok ? "(예)" : "(아니오)");
    }
    if (!checksOk) {
        report += scene + " 장면: " + line + "\n";
    }
    bool worldOk = true;
    if (!world.RuntimeErrors().empty()) {
        report += "런타임 오류: " + loom::FormatDiagnostic(world.RuntimeErrors().front()) + "\n";
        worldOk = false;
    }
    return ok && checksOk && worldOk;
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
