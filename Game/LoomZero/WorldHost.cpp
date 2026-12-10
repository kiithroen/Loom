// LoomZero 호스트 바인딩. 등록 순서가 호스트 시그니처 순서라서 바꾸면 컴파일된 바이트코드와 호스트가 어긋난다.
// 순서를 바꾸지 않고 새 함수는 끝에 더한다

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Loom/StdLib.h"
#include "Tuning.h"
#include "World.h"

namespace loomzero {

namespace {

// 기믹을 Solid 로 둘 수 있는지: 사각형 모서리와 크기가 칸 격자에 맞고 멈춰 있다(속도 0, WaitMoveTo 이동 없음)
bool SolidReady(const Gimmick& g) {
    const auto onGrid = [](float v) {
        const float t = v / static_cast<float>(kTileSize);
        return std::fabs(t - std::round(t)) < 1e-4f;
    };
    return onGrid(Left(g)) && onGrid(Top(g)) && onGrid(g.w) && onGrid(g.h) && g.vx == 0.0f && g.vy == 0.0f && !g.move.active;
}

// Solid 기믹을 움직이려 했을 때의 런타임 오류 문구
std::string SolidMoveError(std::string_view verb) { return std::string(verb) + ": Solid 기믹은 움직일 수 없다(먼저 SetShape 로 모양을 바꾼다)"; }

}  // namespace

void World::RegisterHost() {
    auto& host = runtime_.Host();
    scriptRandom_ = loom::AddStandardLibrary(host);

    auto bodies = [this](int instance) { return FindBody(instance); };
    auto players = [this](int instance) { return FindPlayer(instance); };

    // 플레이어·잡몹 몸통 공통. 단위는 Docs/coordinates.md 규약이다(위치는 몸통 가운데 월드 픽셀, 속도는 px/s).
    // Pos 는 몸통 가운데(기믹이면 기믹 사각형 가운데), Facing 은 -1 왼쪽, 1 오른쪽. Pos 는 몸통과 기믹을 함께 찾으므로
    // BindObjectProperty 와 같은 꼴(object 속성, 찾지 못하면 같은 문구의 런타임 오류)을 직접 건다
    {
        loom::HostFunction pos{
            "Pos",
            {loom::HostType::Object},
            false,
            loom::HostType::Vec2,
            [this](loom::HostCall& call) -> std::optional<std::string> {
                const loom::Scheduler* sched = runtime_.Scheduler();
                const loom::ObjectHandle target =
                    call.args[0].type == loom::ValueType::Handle ? call.args[0].handle : loom::ObjectHandle::Null();
                const int instance = sched ? sched->ResolveHandle(target) : -1;
                if (const Body* b = FindBody(instance)) {
                    call.result = loom::Value::Vec2(b->x, b->y);
                } else if (const Gimmick* g = FindGimmick(instance)) {
                    call.result = loom::Value::Vec2(g->x, g->y);
                } else {
                    return std::string("유효하지 않은 object 핸들의 Pos 에 접근했다");
                }
                return std::nullopt;
            },
        };
        pos.objectMember = true;
        pos.property = true;
        host.Add(std::move(pos));
    }
    framework::BindObjectProperty(runtime_, "Facing", bodies, [](const Body& b) -> int64_t { return b.facing; });
    framework::BindSelf(host, "IsGrounded", bodies, [](const Body& b) { return b.grounded; });

    // 플레이어 점프. 점프할 수 있는지는 스크립트가 정한다. 대시 중에 뛰면 대시를 끝내고 착지할 때까지 대시 속도로 난다
    framework::BindSelf(host, "Jump", players, [this](Player& p) {
        feedback_.EmitSfx(Sfx::Jump);
        p.body.vy = -kTuning.jumpSpeed;
        p.body.grounded = false;
        if (p.dashTicks > 0) {
            p.dashTicks = 0;
            p.dashJump = true;
        }
    });
    framework::BindSelf(host, "CutJump", players, [](Player& p) {
        p.body.vy = std::max(p.body.vy, -kTuning.jumpCutSpeed);
    });

    // 잡몹 순찰. Walk 는 바라보는 쪽으로 걷는 속도(px/s)를 정한다
    framework::BindSelf(host, "Walk(speed)", mobs_, [](Mob& m, double speed) { m.walkSpeed = static_cast<float>(speed); });
    framework::BindSelf(host, "Turn", mobs_, [](Mob& m) { m.body.facing = -m.body.facing; });
    framework::BindSelf(host, "BlockedAhead", mobs_, [this](const Mob& m) { return WallAt(m.body, m.body.facing); });
    // 비행 잡몹은 떠 있으므로 낭떠러지가 없다
    framework::BindSelf(host, "LedgeAhead", mobs_, [this](const Mob& m) { return !m.flying && LedgeAhead(m.body); });

    // 플레이어 원웨이 내려가기·대시·벽 미끄럼·벽점프. 언제 쓸지는 스크립트가 정한다
    framework::BindSelf(host, "HoldingDown", players, [](const Player& p) { return p.downHeld; });
    framework::BindSelf(host, "DropThrough", players, [this](Player& p) { return DropThrough(p); });
    // 이번 틱에 누른 좌우 쪽으로, 누르지 않았으면 바라보는 쪽으로 대시한다. 저스트 대시가 켜져 있고 앞 대시가 끝난 뒤 간격이 지났으면
    // 회피 창을 연다(대시 중에 다시 부르면 간격이 차 있어 열리지 않는다). 벽점프 밀림은 끊는다
    auto startDash = [this](Player& p, int ticks) {
        feedback_.EmitSfx(Sfx::Dash);
        if (p.moveX != 0) {
            p.body.facing = p.moveX;
        }
        p.dashTicks = ticks;
        p.kickTicks = 0;
        p.dodgeTicks = kTuning.justDash && p.dodgeCooldownTicks == 0 ? kTuning.justDashWindowTicks : 0;
    };
    framework::BindSelf(host, "Dash", players, [startDash](Player& p) { startDash(p, kTuning.dashTicks); });
    // 공중 대시. 땅 대시처럼 시작하되 airDashTicks 동안 중력 없이 지금 높이로 날고, 끝난 뒤에는 대시 점프처럼 착지·벽 미끄럼까지 공중 좌우
    // 속도가 dashSpeed 다. 공중에서 몇 번 쓸지는 스크립트가 정한다
    framework::BindSelf(host, "AirDash", players, [startDash](Player& p) {
        startDash(p, kTuning.airDashTicks);
        p.airDash = true;
        p.dashJump = true;
        p.body.vy = 0.0f;
    });
    framework::BindSelf(host, "IsDashing", players, [](const Player& p) { return p.dashTicks > 0; });
    framework::BindSelf(host, "PushingWall", players, [this](const Player& p) -> int64_t { return PushingWall(p); });
    // 몸통 바로 옆에 붙은 벽 쪽(-1, 1, 없으면 0). 누르는 쪽을 먼저 본다. 벽 반대쪽을 눌러도 벽에 붙어 있는지 볼 때 쓴다
    framework::BindSelf(host, "TouchingWall", players, [this](const Player& p) -> int64_t { return AdjacentWall(p); });
    framework::BindSelf(host, "SetWallSlide(on)", players, [](Player& p, bool on) {
        p.wallSliding = on;
        if (on) {
            p.dashJump = false;
        }
    });
    framework::BindSelf(host, "WallJump", players, [this](Player& p) {
        const bool kicked = WallJump(p);
        if (kicked) {
            feedback_.EmitSfx(Sfx::Jump);
        }
        return kicked;
    });

    // 플레이어 샷. 언제 일반 샷·차지샷을 쏠지, 충전이 몇 단계인지는 스크립트가 정한다. Fire 는 샷이 지금 나갔는지 돌려준다(발사 간격 안이면
    // 기억했다가 간격이 끝나는 틱에 엔진이 낸다). 충전 단계(호스트 enum ChargeLevel)가 Full 로 바뀌는 순간 충전 완료 소리를 낸다. 스크립트는
    // 샷 키를 누르고 있는지(HoldingShot)와 스크립트 시계(Now)로 충전 틱을 잰다
    framework::BindSelf(host, "Fire(charged)", players, [this](Player& p, bool charged) { return Fire(p, charged); });
    framework::BindSelf(host, "HoldingShot", players, [](const Player& p) { return p.shotHeld; });
    framework::BindSelf(host, "SetCharge(level)", players, [this](Player& p, int64_t level) {
        const auto next = static_cast<ChargeLevel>(std::clamp<int64_t>(level, 0, static_cast<int64_t>(ChargeLevel::Count) - 1));
        if (next == ChargeLevel::Full && p.charge != ChargeLevel::Full) {
            feedback_.EmitSfx(Sfx::ChargeReady);
        }
        p.charge = next;
    });

    // 잡몹 체력. 띄운 뒤 스크립트가 정한다
    framework::BindSelf(host, "SetHp(hp)", mobs_, [](Mob& m, int64_t hp) {
        m.hp = static_cast<int>(hp);
        m.maxHp = m.hp;
    });
    // 막기. SetGuard 로 켜 두면 SetGuardSide 로 정한 쪽(GuardSide, 처음은 All)에서 온 플레이어 공격을 피해 없이 막는다. All 은 모든 샷을 튕기고
    // 베기는 그대로 맞는다. Front 는 잡몹이 보는 쪽에서 온 샷과 베기만 막는다. 막으면 잡몹은 on Guarded(int kind) 이벤트를 받는다(kind 는 StrikeKind).
    // 없는 side 는 All 로 둔다
    framework::BindSelf(host, "SetGuard(on)", mobs_, [](Mob& m, bool on) { m.guarded = on; });
    loom::HostEnum guardSide{"GuardSide", {}};
    for (size_t i = 0; i < kGuardSideNames.size(); ++i) {
        guardSide.members.emplace_back(std::string(kGuardSideNames[i]), static_cast<int64_t>(i));
    }
    host.AddEnum(std::move(guardSide));
    framework::BindSelf(host, "SetGuardSide(side)", mobs_, [](Mob& m, int64_t side) {
        m.guardSide = side >= 0 && side < static_cast<int64_t>(GuardSide::Count) ? static_cast<GuardSide>(side) : GuardSide::All;
    });

    // 장갑(Mob::armored). 켜 두면 시트 피격 상자(kHurtBox)가 켜진 프레임에만 맞고, 상자 밖 몸통에 닿은 플레이어 샷은 피해 없이 튕기며 베기는 피해가 없다
    framework::BindSelf(host, "SetArmor(on)", mobs_, [](Mob& m, bool on) { m.armored = on; });

    // 브레이크 게이지. SetPoise 는 최대치를 정하고 게이지를 다 채운다(0 이하는 0 이고 브레이크가 없다). DamagePoise 는 게이지를 amount 만큼 깎는다
    // (약점 공격처럼 스크립트가 정하는 감소, World::DamagePoise). 0 이 되면 잡몹은 on Broken() 을, 브레이크가 끝나면 on Recovered() 를 받는다
    framework::BindSelf(host, "SetPoise(max)", mobs_, [](Mob& m, int64_t max) {
        m.poiseMax = static_cast<int>(std::clamp<int64_t>(max, 0, std::numeric_limits<int>::max()));
        m.poise = m.poiseMax;
    });
    framework::BindSelf(host, "DamagePoise(amount)", mobs_, [this](Mob& m, int64_t amount) {
        DamagePoise(m, static_cast<int>(std::clamp<int64_t>(amount, 0, std::numeric_limits<int>::max())));
    });

    // 확정 딜 타임(보스의 큰 패턴 뒤 숨 고르기). OpenPunishWindow 는 ticks 틱 동안 그 잡몹의 접촉 피해를 끄고 숨 고르기를 그린다
    // (Mob::punishTicks, 0 이하면 바로 닫는다). 브레이크 중에는 아무것도 하지 않는다. PunishTicks 는 남은 틱이다
    framework::BindSelf(host, "OpenPunishWindow(ticks)", mobs_, [](Mob& m, int64_t ticks) {
        if (m.breakTicks > 0) {
            return;
        }
        const bool wasOpen = m.punishTicks > 0;
        m.punishTicks = static_cast<int>(std::clamp<int64_t>(ticks, 0, std::numeric_limits<int>::max()));
        m.punishLength = m.punishTicks;
        if (wasOpen && m.punishTicks == 0) {
            m.contactHeld = true;
        }
    });
    framework::BindObjectProperty(runtime_, "PunishTicks", mobs_, [](const Mob& m) -> int64_t { return m.punishTicks; });
    // 숨 고르기 김이 피어오르는 자리. offset 은 몸통 가운데에서 잰 (바라보는 쪽 거리, 아래쪽 거리) 픽셀이고 width 는 덩이를 펼칠 폭이다.
    // 부르지 않으면 몸통 윗변에서 피어오른다(World::SteamSourceOf)
    framework::BindSelf(host, "SetSteamSpot(offset, width)", mobs_, [](Mob& m, loom::Vec2 offset, double width) {
        m.steamSpot = true;
        m.steamForward = offset.x;
        m.steamDown = offset.y;
        m.steamWidth = static_cast<float>(std::max(width, 0.0));
    });

    // 피격. 잡몹이 플레이어와 겹치면 주는 피해는 스크립트가 정한다. IsHurt 는 플레이어가 맞고 밀려나는 중인지다
    framework::BindSelf(host, "SetContactDamage(damage)", mobs_, [](Mob& m, int64_t damage) {
        m.contactDamage = static_cast<int>(std::max<int64_t>(damage, 0));
    });
    framework::BindSelf(host, "IsHurt", players, [](const Player& p) { return p.hurtTicks > 0; });

    // 보스용. Hp·MaxHp 는 잡몹 체력(페이즈 조건), SetSize 는 발 가운데를 그대로 두고 몸통 크기를 바꾼다.
    // FacePlayer 는 플레이어 쪽을 보게 하고, Hop 은 서 있으면 위쪽 속도를 speed(px/s)로 정해 뛴다(뛰었는지 돌려준다. 비행 중이면 거짓)
    framework::BindObjectProperty(runtime_, "Hp", mobs_, [](const Mob& m) -> int64_t { return m.hp; });
    framework::BindObjectProperty(runtime_, "MaxHp", mobs_, [](const Mob& m) -> int64_t { return m.maxHp; });
    framework::BindSelf(host, "SetSize(w, h)", mobs_, [](Mob& m, double w, double h) {
        Body& b = m.body;
        const float feet = Bottom(b);
        b.w = static_cast<float>(w);
        b.h = static_cast<float>(h);
        b.y = feet - b.h * 0.5f;
    });
    framework::BindSelf(host, "FacePlayer", mobs_, [this](Mob& m) { m.body.facing = player_.body.x < m.body.x ? -1 : 1; });
    framework::BindSelf(host, "Hop(speed)", mobs_, [](Mob& m, double speed) {
        // 비행 잡몹은 세로 속도를 비행 이동이 정하므로 뛰지 않는다
        if (!m.body.grounded || m.flying) {
            return false;
        }
        m.body.vy = -static_cast<float>(speed);
        m.body.grounded = false;
        return true;
    });

    // 잡몹 사격. PlayerPos 는 플레이어 몸통 가운데(쓰러져 있으면 쓰러진 자리)이고, Shoot 은 몸통 가운데에서 velocity(px/s)로 kind(ShotKind) 적 탄을 낸다.
    // ShootLow 는 같은 탄을 몸통 아래끝 높이에서 낸다: 탄 원의 아래끝이 몸통 아래끝보다 kLowShotClearance 위에 오게 놓아, 서 있는 잡몹이 쏘면
    // 바닥을 스치며 날아가고 바닥 칸에 닿아 지워지지 않는다(바닥을 따라가는 파동·착지 불꽃). 없는 kind 는 Normal 로 쏜다.
    // SetShotLook 은 이 잡몹이 앞으로 쏘는 탄의 그림(ShotLook)을 정한다. 없는 값은 Plain 이다
    constexpr float kLowShotClearance = 0.5f;
    host.Bind("PlayerPos", [this]() { return loom::Vec2{player_.body.x, player_.body.y}; });
    loom::HostEnum shotKind{"ShotKind", {}};
    for (int i = 0; i < kShotKindCount; ++i) {
        shotKind.members.emplace_back(ShotKindName(static_cast<ShotKind>(i)), i);
    }
    host.AddEnum(std::move(shotKind));
    loom::HostEnum shotLook{"ShotLook", {}};
    for (size_t i = 0; i < kShotLookNames.size(); ++i) {
        shotLook.members.emplace_back(std::string(kShotLookNames[i]), static_cast<int64_t>(i));
    }
    host.AddEnum(std::move(shotLook));
    const auto fireShot = [this](const Mob& m, float y, loom::Vec2 velocity, int64_t damage, int64_t kind) {
        EnemyShot shot;
        shot.radius = kTuning.enemyShotRadius;
        shot.x = m.body.x;
        shot.y = y;
        shot.vx = velocity.x;
        shot.vy = velocity.y;
        shot.damage = static_cast<int>(std::max<int64_t>(damage, 0));
        shot.kind = kind >= 0 && kind < kShotKindCount ? static_cast<ShotKind>(kind) : ShotKind::Normal;
        shot.look = m.shotLook;
        enemyShots_.push_back(shot);
        feedback_.EmitSfx(Sfx::EnemyShot);
    };
    framework::BindSelf(host, "Shoot(velocity, damage, kind)", mobs_, [fireShot](const Mob& m, loom::Vec2 velocity, int64_t damage, int64_t kind) {
        fireShot(m, m.body.y, velocity, damage, kind);
    });
    framework::BindSelf(host, "ShootLow(velocity, damage, kind)", mobs_, [fireShot](const Mob& m, loom::Vec2 velocity, int64_t damage, int64_t kind) {
        fireShot(m, Bottom(m.body) - kTuning.enemyShotRadius - kLowShotClearance, velocity, damage, kind);
    });
    framework::BindSelf(host, "SetShotLook(look)", mobs_, [](Mob& m, int64_t look) {
        m.shotLook = look >= 0 && look < static_cast<int64_t>(ShotLook::Count) ? static_cast<ShotLook>(look) : ShotLook::Plain;
    });

    // 지금 방에서 두 점 사이를 가리는 고체(꽉 찬 칸·경사·문)가 없는지. 원웨이는 가리지 않는다
    host.Bind("LineOfSight(from, to)", [this](loom::Vec2 from, loom::Vec2 to) {
        return framework::LineOfSight(Grid(), from.x, from.y, to.x, to.y);
    });

    // 애니메이션. 부른 플레이어·잡몹이 상태로 고른 태그 대신 스크립트가 고른 태그를 튼다(AnimOverride).
    // PlayAnim 은 한 번(태그 repeat 만큼) 돌고 풀리고, LoopAnim 은 StopAnim 하거나 다른 태그를 틀 때까지 돈다.
    // WaitAnim 은 PlayAnim 하고 그 태그가 끝나거나 다른 태그로 바뀔 때까지 멈추며, 끊기면 덮어쓰기를 푼다.
    // 시트를 읽지 않았으면 아무것도 하지 않고 WaitAnim 은 바로 끝난다. 시트에 없는 태그는 런타임 오류다
    auto anims = [this](int instance) { return FindAnim(instance); };
    auto unknownTag = [](std::string_view tag) { return "캐릭터 시트에 태그 " + std::string(tag) + " 가 없다"; };
    auto animVerb = [this, unknownTag](std::string name, AnimOverride mode) {
        loom::HostFunction fn{
            std::move(name),
            {loom::HostType::String},
            false,
            std::nullopt,
            [this, unknownTag, mode](loom::HostCall& call) -> std::optional<std::string> {
                const std::string_view tag = call.strings.Get(call.args[0].stringId);
                CharacterAnim* anim = FindAnim(call.self);
                if (anim != nullptr && !PlayScriptedAnim(*anim, tag, mode)) {
                    return unknownTag(tag);
                }
                return std::nullopt;
            },
        };
        fn.paramNames = {"tag"};
        return fn;
    };
    host.Add(animVerb("PlayAnim", AnimOverride::Once));
    host.Add(animVerb("LoopAnim", AnimOverride::Loop));
    framework::BindSelf(host, "StopAnim", anims, [](CharacterAnim& a) { a.scripted = AnimOverride::None; });
    host.BindWait("WaitAnim(tag)", [this, unknownTag](loom::HostSelf self, std::string_view tag) -> loom::WaitResult<> {
        CharacterAnim* anim = FindAnim(self.id);
        if (anim == nullptr || anim->animator.Set() == nullptr) {
            return loom::WaitResult<>::Done();
        }
        if (!PlayScriptedAnim(*anim, tag, AnimOverride::Once)) {
            return loom::WaitResult<>::Fail(unknownTag(tag));
        }
        // 대기 중에 엔티티가 사라지거나 재생기가 옮겨 갈 수 있으므로 번호로 다시 찾는다
        const int id = self.id;
        std::string name(tag);
        auto playing = [this, id, name]() -> CharacterAnim* {
            CharacterAnim* a = FindAnim(id);
            return a != nullptr && a->scripted == AnimOverride::Once && a->animator.Current() == name ? a : nullptr;
        };
        return loom::WaitResult<>::Pending(
            [playing] {
                const CharacterAnim* a = playing();
                return a == nullptr || a->animator.IsFinished();
            },
            [playing] {
                if (CharacterAnim* a = playing()) {
                    a->scripted = AnimOverride::None;
                }
            });
    });
    // 베기. tag 를 PlayAnim 처럼 처음부터 한 번 틀고 그 태그가 끝나거나 다른 태그로 바뀔 때까지 멈춘다. 그동안 시트의 공격 상자(kAttackBox)가
    // attack 이벤트 프레임에서 켜져 겹친 잡몹의 체력을 damage 만큼 깎는다(한 베기에 잡몹마다 한 번). 좌우 이동은 시작할 때 정한다(SwingMove):
    // 땅에서 대시 중이면 남은 대시를 이어 달리고(대시 베기), 대시 없이 땅이거나 벽 미끄럼 중이면 끝날 때까지 서서 베며, 공중이면 입력대로 움직인다.
    // 대기가 끊기면(go·이벤트 다시 시작·맞음) 덮어쓰기를 풀어 베기도 끝난다.
    // 플레이어가 아니거나 시트를 읽지 않았으면 아무것도 하지 않고 바로 끝난다. 시트에 없는 태그는 런타임 오류다
    host.BindWait("WaitAttack(tag, damage)",
                  [this, unknownTag](loom::HostSelf self, std::string_view tag, int64_t damage) -> loom::WaitResult<> {
                      Player* player = FindPlayer(self.id);
                      if (player == nullptr || player->anim.animator.Set() == nullptr) {
                          return loom::WaitResult<>::Done();
                      }
                      if (!PlayScriptedAnim(player->anim, tag, AnimOverride::Once)) {
                          return loom::WaitResult<>::Fail(unknownTag(tag));
                      }
                      Swing& swing = player->swing;
                      swing.tag = std::string(tag);
                      swing.damage = static_cast<int>(std::max<int64_t>(damage, 0));
                      if (player->body.grounded) {
                          swing.move = player->dashTicks > 0 ? SwingMove::Dash : SwingMove::Stand;
                          // 땅에 서서 시작하는 베기는 누른 좌우 쪽으로 돌아서 벤다. 그래서 콤보의 타 사이에 방향을 바꿀 수 있다
                          if (swing.move == SwingMove::Stand && !player->wallSliding && player->moveX != 0) {
                              player->body.facing = player->moveX;
                          }
                      } else {
                          swing.move = player->wallSliding ? SwingMove::Stand : SwingMove::Free;
                      }
                      swing.hitMobs.clear();
                      swing.hitGimmicks.clear();
                      // 베기로 바꾸면(대시 베기 포함) 저스트 대시 창이 닫힌다
                      player->dodgeTicks = 0;
                      // 대기 중에 플레이어가 쓰러지거나 다시 시작할 수 있으므로 번호로 다시 찾는다
                      const int id = self.id;
                      std::string name(tag);
                      auto swinging = [this, id, name]() -> Player* {
                          Player* p = FindPlayer(id);
                          return p != nullptr && p->anim.scripted == AnimOverride::Once && p->anim.animator.Current() == name
                                     ? p
                                     : nullptr;
                      };
                      return loom::WaitResult<>::Pending(
                          [swinging] {
                              Player* p = swinging();
                              if (p == nullptr) {
                                  return true;
                              }
                              if (p->anim.animator.IsFinished()) {
                                  p->swing = {};
                                  return true;
                              }
                              return false;
                          },
                          [swinging] {
                              if (Player* p = swinging()) {
                                  p->anim.scripted = AnimOverride::None;
                                  p->swing = {};
                              }
                          });
                  });

    // 어빌리티. 스크립트가 HasAbility(Ability.Dash) 처럼 묻고, 꺼진 동작은 스크립트가 시작하지 않는다
    loom::HostEnum abilities{"Ability", {}};
    for (int i = 0; i < kAbilityCount; ++i) {
        abilities.members.emplace_back(AbilityName(static_cast<Ability>(i)), i);
    }
    host.AddEnum(std::move(abilities));
    host.Bind("HasAbility(ability)", [this](int64_t ability) {
        return ability >= 0 && ability < kAbilityCount && HasAbility(static_cast<Ability>(ability));
    });

    // 연습 표적(Dummy 스크립트)이 읽는 연습 설정. 호스트 enum 이름 DummyFire 와 겹치지 않게 함수는 DummyFireMode 다.
    // 간격은 1 틱 이상으로 돌려줘 스크립트의 되풀이가 한 틱에 끝없이 돌지 않게 한다. 매니페스트가 구성마다 달라지지 않게 출시 구성에서도
    // 등록하고, 그때는 기본값 상수(Practice)를 돌려준다
    loom::HostEnum dummyFire{"DummyFire", {}};
    for (int i = 0; i < kDummyFireCount; ++i) {
        dummyFire.members.emplace_back(DummyFireName(static_cast<DummyFire>(i)), i);
    }
    host.AddEnum(std::move(dummyFire));
    host.Bind("DummyHp", [this]() -> int64_t { return Practice().dummyHp; });
    host.Bind("DummyContactDamage", [this]() -> int64_t { return Practice().dummyContactDamage; });
    host.Bind("DummyFireMode", [this]() -> int64_t { return static_cast<int64_t>(Practice().dummyFire); });
    host.Bind("DummyFireIntervalTicks", [this]() -> int64_t { return std::max(Practice().dummyFireIntervalTicks, 1); });
    host.Bind("DummyShotSpeed", [this]() -> double { return Practice().dummyShotSpeed; });
    host.Bind("DummyShotDamage", [this]() -> int64_t { return Practice().dummyShotDamage; });
    host.Bind("DummyShotKind", [this]() -> int64_t { return static_cast<int64_t>(Practice().dummyShotKind); });
    host.Bind("DummySpreadCount", [this]() -> int64_t { return Practice().dummySpreadCount; });
    host.Bind("DummySpreadDeg", [this]() -> double { return Practice().dummySpreadDeg; });

    // 연출 카메라. 그리기만 바꾸고 잡몹 범위·샷 화면(로직 카메라)은 그대로다. ticks 는 틱 수(0.5s 같은 초 리터럴을 그대로 넘긴다)이고
    // 0 이하면 바로 바꾼다. CameraZoom 은 1 보다 크면 확대, 작으면 축소이고, CameraFocus 는 화면 가운데를 월드 점 pos 로,
    // CameraFollow 는 플레이어 추적으로 옮긴다
    auto ticksArg = [](int64_t ticks) { return static_cast<int>(std::clamp<int64_t>(ticks, 0, 60 * framework::kTickRate)); };
    host.Bind("CameraZoom(zoom, ticks)", [this, ticksArg](double zoom, int64_t ticks) {
        ZoomCamera(static_cast<float>(zoom), ticksArg(ticks));
    });
    host.Bind("CameraFocus(pos, ticks)", [this, ticksArg](loom::Vec2 pos, int64_t ticks) {
        FocusCamera(static_cast<float>(pos.x), static_cast<float>(pos.y), ticksArg(ticks));
    });
    host.Bind("CameraFollow(ticks)", [this, ticksArg](int64_t ticks) { FollowCamera(ticksArg(ticks)); });

    // 효과음. 스크립트가 골라야 하는 소리(베기 종류, 잡몹·보스 연출)를 PlaySfx(Sfx.Slash) 처럼 낸다. 범위 밖 값은 무시한다
    loom::HostEnum sfx{"Sfx", {}};
    for (int i = 0; i < kSfxCount; ++i) {
        sfx.members.emplace_back(SfxName(static_cast<Sfx>(i)), i);
    }
    host.AddEnum(std::move(sfx));
    host.Bind("PlaySfx(sfx)", [this](int64_t id) {
        if (id >= 0 && id < kSfxCount) {
            feedback_.EmitSfx(static_cast<Sfx>(id));
        }
    });

    // 기믹. Home 은 처음 자리, Target 은 경로 끝(적지 않았으면 처음 자리)의 사각형 가운데(월드 픽셀)이고 기믹이 아니면 런타임 오류다.
    // WaitMoveTo 는 부른 기믹을 pos(사각형 가운데)까지 speed(px/s)로 곧게 옮기고 닿을 때까지 멈춘다. 남은 거리가 한 틱 이동 이하인 틱에
    // 딱 그 자리에 놓고 속도를 0 으로 끄므로 넘어가지 않는다(MoveGimmicks). 이미 그 자리이거나 speed 가 0 이하면 바로 끝나고,
    // 대기가 끊기면(go·기믹이 사라짐) 그 자리에 멈춘다. 기믹이 아닌 스크립트가 부르거나 Solid 기믹을 옮기려 하면 런타임 오류다
    auto gimmicks = [this](int instance) { return FindGimmick(instance); };
    framework::BindObjectProperty(runtime_, "Home", gimmicks, [](const Gimmick& g) { return loom::Vec2{g.homeX, g.homeY}; });
    framework::BindObjectProperty(runtime_, "Target", gimmicks, [](const Gimmick& g) { return loom::Vec2{g.targetX, g.targetY}; });
    host.BindWait("WaitMoveTo(pos, speed)", [this](loom::HostSelf self, loom::Vec2 pos, double speed) -> loom::WaitResult<> {
        Gimmick* g = FindGimmick(self.id);
        if (g == nullptr) {
            return loom::WaitResult<>::Fail(GimmickOnlyError("WaitMoveTo"));
        }
        const auto x = static_cast<float>(pos.x);
        const auto y = static_cast<float>(pos.y);
        if (!std::isfinite(speed) || speed <= 0.0 || !std::isfinite(x) || !std::isfinite(y) || (g->x == x && g->y == y)) {
            return loom::WaitResult<>::Done();
        }
        if (g->shape == GimmickShape::Solid) {
            return loom::WaitResult<>::Fail(SolidMoveError("WaitMoveTo"));
        }
        g->move = {true, x, y, static_cast<float>(speed)};
        // 대기 중에 기믹이 사라질 수 있으므로 번호로 다시 찾는다
        const int id = self.id;
        return loom::WaitResult<>::Pending(
            [this, id] {
                const Gimmick* moving = FindGimmick(id);
                return moving == nullptr || !moving->move.active;
            },
            [this, id] {
                if (Gimmick* moving = FindGimmick(id)) {
                    moving->move.active = false;
                    moving->vx = 0.0f;
                    moving->vy = 0.0f;
                }
            });
    });

    // 기믹 self 동사. 부른 스크립트가 기믹이 아니면(플레이어·잡몹·스크립트 밖) 아무것도 하지 않고 런타임 오류다.
    // PlayerOnTop 은 살아 있는 플레이어가 지난 물리 단계 끝에 이 기믹 윗면에 서 있었는지(Player::gimmick)이고 원웨이가 아니면 거짓이다.
    // SetShape 는 충돌 모양(GimmickShape), SetVisible 은 그리기 여부, SetLook 은 그리기 상태(GimmickLook, 바뀌면 그 틱 수를 0 부터 센다),
    // WarpHome 은 처음 자리로 옮기고 속도·이동을 끄며, SetVelocity 는 속도(px/s)를 정하고 진행 중인 WaitMoveTo 이동을 끝낸다.
    // Solid 는 칸 격자에 맞고 멈춘 기믹만 될 수 있고(아니면 런타임 오류), Solid 인 동안 자리를 바꾸는 WarpHome·0 이 아닌 SetVelocity 는 런타임 오류다.
    // Solid 로 바뀌거나 Solid 에서 벗어나면 칸 덮어쓰기를 바로 다시 채운다
    loom::HostEnum shapeEnum{"GimmickShape",
                             {{"None", static_cast<int64_t>(GimmickShape::None)},
                              {"OneWay", static_cast<int64_t>(GimmickShape::OneWay)},
                              {"Solid", static_cast<int64_t>(GimmickShape::Solid)}}};
    host.AddEnum(std::move(shapeEnum));
    loom::HostEnum lookEnum{"GimmickLook", {}};
    for (size_t i = 0; i < kGimmickLookNames.size(); ++i) {
        lookEnum.members.emplace_back(std::string(kGimmickLookNames[i]), static_cast<int64_t>(i));
    }
    host.AddEnum(std::move(lookEnum));
    using GimmickVerbFn = std::function<std::optional<std::string>(Gimmick&, loom::HostCall&)>;
    auto gimmickVerb = [this](std::string name, std::vector<loom::HostType> params, std::vector<std::string> paramNames,
                              std::optional<loom::HostType> returns, GimmickVerbFn fn) {
        std::string verb = name;
        loom::HostFunction entry{
            std::move(name),
            std::move(params),
            false,
            returns,
            [this, verb, fn = std::move(fn)](loom::HostCall& call) -> std::optional<std::string> {
                Gimmick* g = FindGimmick(call.self);
                if (g == nullptr) {
                    return GimmickOnlyError(verb);
                }
                return fn(*g, call);
            },
        };
        entry.paramNames = std::move(paramNames);
        return entry;
    };
    host.Add(gimmickVerb("PlayerOnTop", {}, {}, loom::HostType::Bool, [this](Gimmick& g, loom::HostCall& call) -> std::optional<std::string> {
        const int index = player_.gimmick;
        const bool onTop = index >= 0 && gimmicks_.IsLive(static_cast<size_t>(index)) && &gimmicks_[static_cast<size_t>(index)] == &g &&
                           g.shape == GimmickShape::OneWay && player_.body.grounded && player_.deadTicks == 0;
        call.result = loom::Value::Bool(onTop);
        return std::nullopt;
    }));
    host.Add(gimmickVerb("SetShape", {loom::HostType::Int}, {"shape"}, std::nullopt,
                         [this](Gimmick& g, loom::HostCall& call) -> std::optional<std::string> {
                             const int64_t shape = call.args[0].integer;
                             if (shape != static_cast<int64_t>(GimmickShape::None) && shape != static_cast<int64_t>(GimmickShape::OneWay) &&
                                 shape != static_cast<int64_t>(GimmickShape::Solid)) {
                                 return "SetShape: GimmickShape 가 아니다(" + std::to_string(shape) + ")";
                             }
                             const auto next = static_cast<GimmickShape>(shape);
                             if (next == GimmickShape::Solid && g.shape != GimmickShape::Solid && !SolidReady(g)) {
                                 return std::string("SetShape: Solid 는 칸 격자에 맞고 멈춘 기믹만 쓸 수 있다");
                             }
                             const bool solidChanged = (next == GimmickShape::Solid) != (g.shape == GimmickShape::Solid);
                             g.shape = next;
                             if (solidChanged) {
                                 RebuildTileOverrides();
                             }
                             return std::nullopt;
                         }));
    host.Add(gimmickVerb("SetVisible", {loom::HostType::Bool}, {"on"}, std::nullopt,
                         [](Gimmick& g, loom::HostCall& call) -> std::optional<std::string> {
                             g.visible = call.args[0].boolean;
                             return std::nullopt;
                         }));
    host.Add(gimmickVerb("SetLook", {loom::HostType::Int}, {"look"}, std::nullopt,
                         [](Gimmick& g, loom::HostCall& call) -> std::optional<std::string> {
                             const int64_t look = call.args[0].integer;
                             if (look < 0 || look >= static_cast<int64_t>(GimmickLook::Count)) {
                                 return "SetLook: GimmickLook 이 아니다(" + std::to_string(look) + ")";
                             }
                             if (g.look != static_cast<GimmickLook>(look)) {
                                 g.look = static_cast<GimmickLook>(look);
                                 g.lookTicks = 0;
                             }
                             return std::nullopt;
                         }));
    host.Add(gimmickVerb("WarpHome", {}, {}, std::nullopt, [](Gimmick& g, loom::HostCall&) -> std::optional<std::string> {
        if (g.shape == GimmickShape::Solid && (g.x != g.homeX || g.y != g.homeY)) {
            return SolidMoveError("WarpHome");
        }
        g.x = g.homeX;
        g.y = g.homeY;
        g.vx = 0.0f;
        g.vy = 0.0f;
        g.move.active = false;
        return std::nullopt;
    }));
    host.Add(gimmickVerb("SetVelocity", {loom::HostType::Vec2}, {"velocity"}, std::nullopt,
                         [](Gimmick& g, loom::HostCall& call) -> std::optional<std::string> {
                             const auto vx = static_cast<float>(call.args[0].vec2.x);
                             const auto vy = static_cast<float>(call.args[0].vec2.y);
                             if (g.shape == GimmickShape::Solid && (vx != 0.0f || vy != 0.0f)) {
                                 return SolidMoveError("SetVelocity");
                             }
                             g.vx = vx;
                             g.vy = vy;
                             g.move.active = false;
                             return std::nullopt;
                         }));

    // 부서지는 벽. Solid 기믹은 플레이어 샷·베기 상자에 닿으면 on Struck(int kind) 이벤트를 받는다(kind 는 호스트 enum StrikeKind).
    // Explode 는 부른 기믹 사각형이 덮는 칸마다 그 가운데에 폭발을 남긴다(소리는 내지 않으니 PlaySfx 로 고른다)
    loom::HostEnum strikeEnum{"StrikeKind", {}};
    for (size_t i = 0; i < kStrikeKindNames.size(); ++i) {
        strikeEnum.members.emplace_back(std::string(kStrikeKindNames[i]), static_cast<int64_t>(i));
    }
    host.AddEnum(std::move(strikeEnum));
    host.Add(gimmickVerb("Explode", {}, {}, std::nullopt, [this](Gimmick& g, loom::HostCall&) -> std::optional<std::string> {
        const int columns = std::max(1, static_cast<int>(std::lround(g.w / static_cast<float>(kTileSize))));
        const int rows = std::max(1, static_cast<int>(std::lround(g.h / static_cast<float>(kTileSize))));
        for (int r = 0; r < rows; ++r) {
            for (int c = 0; c < columns; ++c) {
                feedback_.AddExplosion(Left(g) + (static_cast<float>(c) + 0.5f) * static_cast<float>(kTileSize),
                                       Top(g) + (static_cast<float>(r) + 0.5f) * static_cast<float>(kTileSize));
            }
        }
        return std::nullopt;
    }));

    // 비행 잡몹. SetFlying 은 중력을 끄고 켠다. 바뀔 때 세로 속도와 진행 중인 WaitFlyTo 이동을 버리고, 켜면 바닥 여부를 끈다.
    // WaitFlyTo 는 부른 비행 잡몹의 몸통 가운데를 pos 까지 speed(px/s)로 곧게 옮기고, 닿거나 지형에 막혀 이동이 끝날 때까지 멈춘다(MoveFlyingMob).
    // 이미 그 자리이거나 speed 가 0 이하면 바로 끝나고, 대기가 끊기면(go·watch·잡몹이 사라짐) 이동을 버리고 속도를 0 으로 둔다.
    // 비행이 꺼진 잡몹이 부르면 런타임 오류이고, 잡몹이 아닌 스크립트(플레이어·기믹)가 부르면 다른 잡몹 동사처럼 아무것도 하지 않고 바로 끝난다
    framework::BindSelf(host, "SetFlying(on)", mobs_, [](Mob& m, bool on) {
        if (m.flying == on) {
            return;
        }
        m.flying = on;
        m.fly.active = false;
        m.pushTicks = 0;
        m.body.vy = 0.0f;
        if (on) {
            m.body.grounded = false;
        }
    });
    host.BindWait("WaitFlyTo(pos, speed)", [this](loom::HostSelf self, loom::Vec2 pos, double speed) -> loom::WaitResult<> {
        Mob* m = mobs_.Find(self.id);
        if (m == nullptr) {
            return loom::WaitResult<>::Done();
        }
        if (!m->flying) {
            return loom::WaitResult<>::Fail("WaitFlyTo: 비행이 꺼진 잡몹이다(먼저 SetFlying(true) 를 부른다)");
        }
        const auto x = static_cast<float>(pos.x);
        const auto y = static_cast<float>(pos.y);
        if (!std::isfinite(speed) || speed <= 0.0 || !std::isfinite(x) || !std::isfinite(y) || (m->body.x == x && m->body.y == y)) {
            return loom::WaitResult<>::Done();
        }
        m->fly = {true, x, y, static_cast<float>(speed)};
        // 대기 중에 잡몹이 사라지거나 테이블 칸이 옮겨질 수 있으므로 번호로 다시 찾는다
        const int id = self.id;
        return loom::WaitResult<>::Pending(
            [this, id] {
                const Mob* flying = mobs_.Find(id);
                return flying == nullptr || !flying->fly.active;
            },
            [this, id] {
                if (Mob* flying = mobs_.Find(id)) {
                    flying->fly.active = false;
                    flying->body.vx = 0.0f;
                    flying->body.vy = 0.0f;
                }
            });
    });

    // 속성 칩. Element 는 속성 enum(None 은 칩 없음)이고, SetRewardChip 은 이 잡몹이 쓰러지면 해금하고 끼우는 칩(Mob::rewardChip)을 정한다.
    // 없는 값은 None(보상 없음)이다
    loom::HostEnum element{"Element", {}};
    for (size_t i = 0; i < kElementNames.size(); ++i) {
        element.members.emplace_back(std::string(kElementNames[i]), static_cast<int64_t>(i));
    }
    host.AddEnum(std::move(element));
    framework::BindSelf(host, "SetRewardChip(element)", mobs_, [](Mob& m, int64_t e) {
        m.rewardChip = e >= 0 && e < static_cast<int64_t>(Element::Count) ? static_cast<Element>(e) : Element::None;
    });

    // 스크립트 시계. 스크립트가 돈 틱 수라 wait 와 같이 히트스톱·문 전환 중에는 멈춘다. 플레이어가 점프 버퍼·코요테 시간을 마감 틱(Now + 길이)으로,
    // 샷 충전을 세기 시작한 틱으로 적어 update 에서 깎지 않게 한다
    host.Property("Now", [this]() -> int64_t { return scriptTicks_; });
    // SetCharge 에 넘기는 그리기용 충전 단계(없음, 모으는 중, 다 모음). 값은 Entities.h ChargeLevel 이다
    loom::HostEnum chargeLevel{"ChargeLevel", {}};
    for (size_t i = 0; i < kChargeLevelNames.size(); ++i) {
        chargeLevel.members.emplace_back(std::string(kChargeLevelNames[i]), static_cast<int64_t>(i));
    }
    host.AddEnum(std::move(chargeLevel));

    // 부른 잡몹 몸통 가운데에서 side 쪽(음수 왼쪽, 아니면 오른쪽)으로 가로로 잰 고체(꽉 찬 칸·경사·문)까지의 거리. reach 안에 없으면 -1,
    // 가운데가 고체 안이면 0 이다. 가운데에서 그쪽으로 d 만큼 뻗은 LineOfSight 는 d 가 이 거리보다 크면 막히고 작으면 막히지 않는다(World::WallDistance)
    framework::BindSelf(host, "WallDistance(side, reach)", mobs_,
                        [this](const Mob& m, int64_t side, double reach) { return WallDistance(m.body, side < 0 ? -1 : 1, reach); });
}

std::string World::GimmickOnlyError(std::string_view verb) { return std::string(verb) + " 는 기믹 스크립트에서만 부를 수 있다"; }

}  // namespace loomzero
