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
}

// 오브젝트 속성(Pos·Hp·IsAlive 등)과 플레이어 기본 조회
void World::RegisterObjectHost() {
    auto& host = runtime_.Host();

    {
        loom::HostFunction posFn{
            "Pos",
            {loom::HostType::Object},
            false,
            loom::HostType::Vec2,
            [this](loom::HostCall& call) -> std::optional<std::string> {
                loom::ObjectHandle target =
                    call.args[0].type == loom::ValueType::Handle ? call.args[0].handle : loom::ObjectHandle::Null();
                const Actor* actor = FindActorByHandle(target);
                if (!actor) {
                    return std::string("유효하지 않은 object 핸들의 Pos 에 접근했다");
                }
                call.result = loom::Value::Vec2({actor->x, actor->y});
                return std::nullopt;
            },
        };
        posFn.objectMember = true;
        posFn.property = true;
        host.Add(std::move(posFn));
    }
    {
        loom::HostFunction hpFn{
            "Hp",
            {loom::HostType::Object},
            false,
            loom::HostType::Int,
            [this](loom::HostCall& call) -> std::optional<std::string> {
                loom::ObjectHandle target =
                    call.args[0].type == loom::ValueType::Handle ? call.args[0].handle : loom::ObjectHandle::Null();
                const Actor* actor = FindActorByHandle(target);
                if (!actor) {
                    return std::string("유효하지 않은 object 핸들의 Hp 에 접근했다");
                }
                call.result = loom::Value::Int(actor->hp);
                return std::nullopt;
            },
        };
        hpFn.objectMember = true;
        hpFn.property = true;
        host.Add(std::move(hpFn));
    }
    host.ObjectProperty("IsAlive", [this](loom::ObjectHandle target) -> bool {
        auto* sched = runtime_.Scheduler();
        return sched && sched->IsAlive(target);
    });
    host.ObjectProperty("MaxHp", [this](loom::ObjectHandle target) -> int64_t {
        const Actor* actor = FindActorByHandle(target);
        return actor ? static_cast<int64_t>(actor->maxHp) : 0;
    });
    host.ObjectProperty("Speed", [this](loom::ObjectHandle target) -> double {
        const Actor* actor = FindActorByHandle(target);
        return actor ? static_cast<double>(actor->speed) : 0.0;
    });
    host.ObjectProperty("Damage", [this](loom::ObjectHandle target) -> int64_t {
        const Actor* actor = FindActorByHandle(target);
        return actor ? static_cast<int64_t>(actor->damage) : 0;
    });
    host.ObjectProperty("Facing", [this](loom::ObjectHandle target) -> loom::Vec2 {
        const Actor* actor = FindActorByHandle(target);
        if (!actor) {
            return {0.0f, 1.0f};
        }
        auto [fx, fy] = DirectionDelta(actor->facing);
        return {static_cast<float>(fx), static_cast<float>(fy)};
    });
    host.Bind("PlayerPos", [this]() -> loom::Vec2 { return {player_.x, player_.y}; });
    host.Bind("PlayerHp", [this]() -> int64_t { return player_.hp; });
    host.Bind("PlayerMaxHp", [this]() -> int64_t { return player_.maxHp; });
    host.Bind("PlayerAttackDamage", [this]() -> int64_t { return player_.damage; });
    host.Bind("LastAttackWasCounter", [this]() -> bool { return player_.lastAttackWasCounter; });
    host.Bind("FireSwordBeam", [this](bool empowered) { FirePlayerSwordBeam(empowered); });
}

// 오브젝트 이벤트 보내기(Send)와 로그(Log)
void World::RegisterLogHost() {
    auto& host = runtime_.Host();

    loom::HostFunction sendFn{
        "Send",
        {loom::HostType::Object, loom::HostType::String, loom::HostType::Any},
        true,
        loom::HostType::Bool,
        [this](loom::HostCall& call) -> std::optional<std::string> {
            loom::ObjectHandle target =
                call.args[0].type == loom::ValueType::Handle ? call.args[0].handle : loom::ObjectHandle::Null();
            auto* sched = runtime_.Scheduler();
            if (!sched || !sched->IsAlive(target)) {
                call.result = loom::Value::Bool(false);
                return std::nullopt;
            }
            loom::SendResult result =
                sched->SendEvent(target, call.strings.Get(call.args[1].stringId), call.args.subspan(2));
            if (result.status == loom::SendStatus::Error) {
                return result.error;
            }
            call.result = loom::Value::Bool(result.status == loom::SendStatus::Queued);
            return std::nullopt;
        },
    };
    sendFn.objectMember = true;
    host.Add(std::move(sendFn));

    loom::HostFunction logFn{
        "Log",
        {loom::HostType::String, loom::HostType::Any},
        true,
        std::nullopt,
        [this](loom::HostCall& call) -> std::optional<std::string> {
            std::string out;
            if (auto err = loom::FormatValues(call.strings.Get(call.args[0].stringId), call.args.subspan(1),
                                              call.strings, out)) {
                return err;
            }
            PushLog(std::move(out));
            return std::nullopt;
        },
    };
    logFn.formatParam = 0;
    host.Add(std::move(logFn));
}

}  // namespace game
