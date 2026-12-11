#pragma once

// 엔티티 없이 띄우는 스크립트 인스턴스 하나를 붙잡는 칸(게임 모드·방 컨트롤러·스킬·유물처럼 한 칸에 하나만 도는 것).
// 엔티티와 짝짓는 스크립트는 loom::ObjectTable 을 쓴다. 헤드리스(raylib 없음)라 시뮬레이션과 테스트가 같이 쓴다

#include <span>
#include <string_view>

#include "Loom/Scheduler.h"
#include "Loom/Value.h"

namespace framework {

// 인스턴스 번호와 함께 세대가 붙은 핸들을 들고, 살아 있는지·지우기·보내기는 핸들로 한다. 스크립트가 스스로 끝난 뒤
// 스케줄러가 번호를 다른 인스턴스에 다시 줘도 이 칸이 그 인스턴스를 지우거나 이벤트를 보내지 않는다.
// 스케줄러는 부를 때마다 받는다(스크립트를 다시 읽으면 스케줄러가 바뀐다)
class ScriptSlot {
public:
    // 띄운 뒤 Despawn·Forget 하지 않았으면 참이다. 스크립트가 스스로 끝났어도 참이다(살아 있는지는 IsAlive)
    bool Holds() const { return instance_ >= 0; }
    bool IsAlive(const loom::Scheduler* sched) const { return sched && sched->IsAlive(handle_); }
    // 띄운 인스턴스 번호(비었으면 -1). 호스트 함수의 self.id 와 맞춰 보는 데만 쓴다. 끝난 뒤에도 남으므로 살아 있는지는 IsAlive 로 본다
    int Instance() const { return instance_; }

    // 들고 있던 인스턴스가 살아 있으면 지우고 script 를 새로 띄운다. 띄우지 못하면 빈 칸으로 false 다. enter 는 다음 Tick 에 돈다
    bool Spawn(loom::Scheduler& sched, std::string_view script, std::span<const loom::FieldInit> fields = {}) {
        Despawn(&sched);
        const loom::SpawnResult spawned = sched.SpawnScript(script, fields);
        if (!spawned.Ok()) {
            return false;
        }
        instance_ = spawned.instance;
        handle_ = sched.HandleOf(instance_);
        return true;
    }

    // 살아 있으면 지우고(exit 를 돈다) 칸을 비운다. exit 동안에는 아직 칸을 들고 있다
    void Despawn(loom::Scheduler* sched) {
        const loom::ObjectHandle prev = handle_;
        if (sched) {
            sched->Despawn(prev);
        }
        if (handle_ == prev) {
            Forget();
        }
    }

    // 지우지 않고 칸만 비운다. 스크립트를 다시 읽어 스케줄러가 바뀌었을 때 쓴다(새 스케줄러에서는 옛 번호·핸들이 다른 인스턴스와 맞을 수 있다)
    void Forget() {
        instance_ = -1;
        handle_ = {};
    }

    // 살아 있을 때만 이벤트를 보낸다. 이벤트가 큐에 들어갔으면 true 다(죽었거나, 선언하지 않은 이벤트거나, 인자가 맞지 않으면 false)
    bool Send(loom::Scheduler* sched, std::string_view event, std::span<const loom::Value> args = {}) const {
        if (!IsAlive(sched)) {
            return false;
        }
        return sched->SendEvent(handle_, event, args).status == loom::SendStatus::Queued;
    }

    // 살아 있을 때만 필드를 바꾼다
    bool SetField(loom::Scheduler* sched, std::string_view name, loom::Value value) const {
        return IsAlive(sched) && sched->SetField(handle_, name, value);
    }

private:
    int instance_ = -1;
    loom::ObjectHandle handle_;
};

}  // namespace framework
