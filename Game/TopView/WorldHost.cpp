// 호스트 바인딩 등록. RegisterHost 가 역할별 등록 함수를 정해진 순서로 부른다. 오브젝트 속성과 Send·Log 도 여기 둔다

#include "WorldInternal.h"

#include "Loom/StdLib.h"

namespace game {
using namespace detail;

// 스크립트에 노출하는 호스트 함수·속성·enum을 모두 등록한다. 등록 순서가 호스트 시그니처 순서이므로
// 바꾸면 컴파일된 바이트코드와 호스트가 어긋나 로드가 거부된다. 아래 역할별 등록 함수의 호출 순서와
// 각 함수 안의 등록 순서를 바꾸지 않는다
void World::RegisterHost() {
    random_ = loom::AddStandardLibrary(runtime_.Host());
    RegisterObjectHost();
    RegisterEnemyHost();
    RegisterRoomHost();
    RegisterPlayerStatHost();
    RegisterLogHost();
    RegisterEnemyWaitHost();
    RegisterPlayerActionHost();
    RegisterShopHost();
}

// 오브젝트 속성(Pos·Hp·IsAlive 등)과 플레이어 기본 조회
void World::RegisterObjectHost() {
    auto& host = runtime_.Host();

    // object 속성은 플레이어·적(Actor)에서 찾는다. 못 찾으면 런타임 오류
    auto actors = [this](int instance) { return FindActorByInstance(instance); };
    loom::BindObjectProperty(runtime_, "Pos", actors, [](const Actor& a) { return loom::Vec2{a.x, a.y}; });
    loom::BindObjectProperty(runtime_, "Hp", actors, [](const Actor& a) -> int64_t { return a.hp; });
    host.ObjectProperty("IsAlive", [this](loom::ObjectHandle target) -> bool {
        auto* sched = runtime_.Scheduler();
        return sched && sched->IsAlive(target);
    });
    loom::BindObjectProperty(runtime_, "MaxHp", actors, [](const Actor& a) -> int64_t { return a.maxHp; });
    loom::BindObjectProperty(runtime_, "Speed", actors, [](const Actor& a) -> double { return a.speed; });
    loom::BindObjectProperty(runtime_, "Damage", actors, [](const Actor& a) -> int64_t { return a.damage; });
    loom::BindObjectProperty(runtime_, "Facing", actors, [](const Actor& a) {
        auto [fx, fy] = DirectionDelta(a.facing);
        return loom::Vec2{static_cast<float>(fx), static_cast<float>(fy)};
    });
    // 기절 중인지(stunTicks > 0). 기절 길이의 원본은 C++ 이고, 스크립트의 기절·그로기 상태는 이것이 꺼질 때까지 기다린다
    loom::BindObjectProperty(runtime_, "IsStunned", actors, [](const Actor& a) { return a.stunTicks > 0; });
    host.Bind("PlayerPos", [this]() -> loom::Vec2 { return {player_.x, player_.y}; });
    host.Bind("PlayerHp", [this]() -> int64_t { return player_.hp; });
    host.Bind("PlayerMaxHp", [this]() -> int64_t { return player_.maxHp; });
    host.Bind("PlayerAttackDamage", [this]() -> int64_t { return PlayerAttackPower(); });
    host.Bind("LastAttackWasCounter", [this]() -> bool { return player_.lastAttackWasCounter; });
    host.Bind("FireSwordBeam(empowered)", [this](bool empowered) { FirePlayerSwordBeam(empowered); });
}

// 오브젝트 이벤트 보내기(Send)와 로그(Log)
void World::RegisterLogHost() {
    auto& host = runtime_.Host();

    loom::HostFunction sendFn{
        "Send(event, args)",
        {loom::HostType::Object, loom::HostType::String, loom::HostType::Any},
        true,
        loom::HostType::Bool,
        [this](loom::HostCall& call, std::string& error) -> bool {
            loom::ObjectHandle target =
                call.args[0].type == loom::ValueType::Handle ? call.args[0].handle : loom::ObjectHandle::Null();
            auto* sched = runtime_.Scheduler();
            if (!sched || !sched->IsAlive(target)) {
                call.result = loom::Value::Bool(false);
                return true;
            }
            loom::SendResult result =
                sched->SendEvent(target, call.strings.Get(call.args[1].stringId), call.args.subspan(2));
            if (result.status == loom::SendStatus::Error) {
                error = std::move(result.error);
                return false;
            }
            call.result = loom::Value::Bool(result.status == loom::SendStatus::Queued);
            return true;
        },
    };
    sendFn.objectMember = true;
    host.Add(std::move(sendFn));

    loom::HostFunction logFn{
        "Log(format, args)",
        {loom::HostType::String, loom::HostType::Any},
        true,
        std::nullopt,
        [this](loom::HostCall& call, std::string& error) -> bool {
            std::string out;
            if (auto err = loom::FormatValues(call.strings.Get(call.args[0].stringId), call.args.subspan(1),
                                              call.strings, out)) {
                error = std::move(*err);
                return false;
            }
            PushLog(std::move(out));
            return true;
        },
    };
    logFn.formatParam = 0;
    host.Add(std::move(logFn));
}

}  // namespace game
