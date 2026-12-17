#pragma once

#include "Loom/Api.h"

#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <queue>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Loom/Diagnostic.h"
#include "Loom/Host.h"
#include "Loom/Proto.h"
#include "Loom/Vm.h"

namespace loom {

enum class SendStatus { Queued, Ignored, Error };

struct SendResult {
    SendStatus status;
    std::string error;
    bool Ok() const { return status != SendStatus::Error; }
};

struct FieldInit {
    std::string_view name;
    Value value;
};

struct SpawnResult {
    int instance = -1;
    std::string error;
    bool Ok() const { return instance >= 0; }
};

struct TraceHooks {
    std::function<void(int64_t tick, int instance, std::string_view script, std::string_view fromState,
                       std::string_view toState)>
        onTransition;  // script 는 표시 이름(DisplaySymbolName)
    std::function<void(int64_t tick, int instance, std::string_view event, bool handled)> onEvent;
    std::function<void(int64_t tick, int instance, std::string_view signal)> onEmit;  // signal 은 표시 이름(MemberDisplayName)
};

struct TrackSnapshot {
    int trackId = -1;
    int instance = -1;
    TrackState state = TrackState::Ready;
    int64_t remainingWaitTicks = 0;
    std::string_view waitSignal;  // 기다리는 시그널의 표시 이름(MemberDisplayName)
    std::string_view waitHost;
    int liveChildren = 0;
    std::string function;  // 맨 위 프레임 함수의 표시 이름(DisplaySymbolName)
    int line = 0;
};

// 인스턴스 하나가 한 틱에 할 수 있는 상태 전환(go) 수. 넘으면 그 go 를 런타임 오류로 막는다(같은 틱에 상태가 서로 go 하는 무한 순환을 끊는다)
constexpr int kMaxTransitionsPerTick = 64;

struct TickStats {
    int64_t tick = 0;
    int64_t instructionsExecuted = 0;
    int activeInstances = 0;
    int activeTracks = 0;
    int eventsDispatched = 0;
    size_t dynamicStrings = 0;
    size_t gcFreedStrings = 0;
    int64_t tickTimeUs = 0;
};

// 트랙들을 틱 단위로 돌린다. 게임은 프레임마다(고정 틱마다) Tick 을 한 번 부른다.
// 한 틱에는 돌 때가 된 트랙을 만든 순서대로 이어 돌린다. 순서가 늘 같으므로 실행이 결정적이다
class LOOM_API Scheduler {
public:
    // host 가 module 을 컴파일한 호스트와 다르면 LOOM_ASSERT 실패한다(실패를 받으려면 Create 사용)
    Scheduler(const Module& module, const Host& host, StringPool& strings);
    static std::unique_ptr<Scheduler> Create(const Module& module, const Host& host, StringPool& strings,
                                             std::string* error = nullptr);
    // 트랙이 인스턴스·스케줄러를 가리키므로 복사하지 않는다. 복사 연산을 지워 두면 MSVC 가 DLL 로 내보낼 때
    // 복사할 수 없는 멤버(std::deque<Track>)의 복사 생성자를 만들려다 실패하지 않는다
    Scheduler(const Scheduler&) = delete;
    Scheduler& operator=(const Scheduler&) = delete;

    // function 번 함수(인자 없음)를 도는 트랙을 만들고 번호를 돌려준다. 다음 Tick 에 처음 돈다
    int Spawn(int function);

    // script 번 스크립트의 인스턴스를 만들고 번호를 돌려준다. 필드를 초기값으로 채우고 initial 상태의 enter 를 띄운다(다음 Tick 에 돈다)
    int SpawnScript(int script);
    // 이름으로 스크립트 인스턴스를 만든다. 없는 스크립트면 -1
    int SpawnScript(std::string_view name);
    // 초기 필드값을 덮어써서 스크립트 인스턴스를 만든다. 실패하면 인스턴스를 만들지 않고 오류를 돌려준다
    SpawnResult SpawnScript(int script, std::span<const FieldInit> fields);
    SpawnResult SpawnScript(std::string_view name, std::span<const FieldInit> fields);
    // 인스턴스를 파괴한다. 이미 파괴됐거나 없는 번호면 false. 돌던 트랙과 대기 이벤트를 끊고 지금 상태의 exit 를 돌린다
    bool Despawn(int instance);
    bool Despawn(ObjectHandle handle);
    // 모든 트랙을 끊는다. 멈춘 호스트 함수의 onCancel 을 부르고 exit 는 돌리지 않는다.
    // 스케줄러를 버리거나 바꾸기 전에 부른다(소멸자는 onCancel 을 부르지 않는다)
    void KillAll();
    bool IsAlive(int instance) const;
    bool IsAlive(ObjectHandle handle) const;
    ObjectHandle HandleOf(int instance) const;
    int ResolveHandle(ObjectHandle handle) const;
    int StateOf(int instance) const;
    std::string_view StateNameOf(int instance) const;
    std::string_view StateNameOf(ObjectHandle handle) const;
    // 내부 이름이다(맨 바깥 private 스크립트는 "__private#..."). 다시 찾을 때 쓰고, 화면에는 DisplaySymbolName 을 씌운다
    std::string_view ScriptNameOf(int instance) const;
    std::string_view ScriptNameOf(ObjectHandle handle) const;

    std::optional<Value> GetField(int instance, std::string_view name) const;
    std::optional<Value> GetField(ObjectHandle handle, std::string_view name) const;
    bool SetField(int instance, std::string_view name, Value value, std::string* error = nullptr);
    bool SetField(ObjectHandle handle, std::string_view name, Value value, std::string* error = nullptr);

    // 인스턴스에 이벤트를 보낸다. 쌓아 뒀다가 다음 Tick 처음에 처리한다. 그때 지금 상태에 on 핸들러가 있으면 트랙으로 띄워 첫 대기까지
    // 돌리고(같은 이벤트의 핸들러가 멈춰 있으면 끊고 처음부터), 없으면 버린다.
    // 선언하지 않은 이벤트면 Ignored, 없는 인스턴스거나 인자가 맞지 않으면 Error 를 돌려준다
    SendResult SendEvent(int instance, std::string_view event, std::span<const Value> args);
    SendResult SendEvent(ObjectHandle target, std::string_view event, std::span<const Value> args);

    // 지금 틱을 돈다. 먼저 인스턴스마다 지금 상태의 update 를 한 번 돌리고, 그다음 돌 때가 된 트랙(새 트랙, wait 가 끝난 트랙,
    // 띄운 트랙이 다 끝난 트랙, 멈춘 호스트 함수가 끝난 트랙)을 Resume 한다. 시계를 한 틱 넘긴다
    void Tick();
    // 시계(now_)를 진행하지 않고 대기 중인 이벤트 큐와 그로 인해 새로 진입한 enter 트랙만 첫 대기까지 즉시 실행한다
    void FlushEvents();

    // 지난번 뒤로 생긴 런타임 오류(오류로 멈춘 트랙, update·exit 핸들러)를 생긴 순서대로 꺼낸다
    std::vector<Diagnostic> TakeErrors() { return std::exchange(errors_, {}); }

    // 트랙 하나(update·exit 핸들러 한 번도)가 한 틱에 돌 수 있는 명령 수. 넘으면 그 트랙만 런타임 오류로 멈춘다
    void SetInstructionBudget(int64_t budget) { budget_ = budget; }
    int64_t InstructionBudget() const { return budget_; }

    int64_t Now() const { return now_; }  // 다음 Tick 이 돌 틱. 처음은 0 이다
    bool Idle() const;                    // 돌 트랙이 남지 않았다(모두 끝났거나 오류로 멈췄다)
    const Track* FindTrack(int id) const;
    const Track& At(int id) const;
    int Size() const { return static_cast<int>(tracks_.size()); }  // 현재 보관 중인 트랙 수(살아 있는 트랙 + Spawn 으로 띄운 트랙)

    // 동적 문자열을 회수하고 회수한 수를 돌려준다. 틱 도중(호스트 함수 안)에 부르면 회수를 이번 틱 끝으로 미루고 0 을 돌려준다
    size_t CollectGarbage();
    void SetGcThreshold(size_t threshold) { gcThreshold_ = threshold; }
    size_t GcThreshold() const { return gcThreshold_; }

    void SetTraceHooks(TraceHooks hooks);
    std::vector<TrackSnapshot> InspectTracks(int instanceFilter = -1) const;
    // 살아 있는 스크립트 인스턴스 번호를 오름차순으로 돌려준다(트랙이 없는 인스턴스도 넣는다)
    std::vector<int> LiveInstances() const;
    const TickStats& LastTickStats() const { return lastTickStats_; }

private:
    struct Entry {
        int id = 0;
        Track track;
        int64_t wakeTick;      // 이 틱이 되면 이어 돈다(wait)
        int parent;            // 이 트랙을 띄운 트랙의 id. 없으면 -1
        int liveChildren = 0;  // 이 트랙이 띄워 아직 안 끝난 트랙 수. 0 이 되면 합류(JOIN)에서 풀린다
        int instance = -1;     // 이 트랙이 속한 스크립트 인스턴스. 없으면(main) -1
        int event = -1;        // on 핸들러(와 그 트랙 블록)면 그 이벤트 번호. 같은 이벤트가 다시 오면 끊는다
        bool keep = false;     // Spawn 으로 띄워 끝난 뒤에도 At(id) 로 결과를 읽을 수 있게 남긴다
        bool killed = false;   // go·Despawn·재시작으로 끊겼다. 다시 돌지 않는다
        int64_t budgetTick = -1;  // 명령 예산을 마지막으로 채운 틱. 틱이 바뀌면 다시 채운다
    };

    // 스크립트 인스턴스 하나. 필드와 지금 상태. 필드는 그 인스턴스의 모든 트랙이 함께 쓴다
    struct Instance {
        int script;
        std::vector<Value> fields;
        std::vector<char> signals;  // 켜졌으면 1. 상태를 나갈 때 모두 끈다
        int state;
        int64_t enteredTick = -1;   // 지금 상태에 들어온 틱. 이 틱에는 update 를 돌리지 않는다
        bool alive = true;
        bool exiting = false;       // exit 를 도는 중이다. 그 exit 가 자기를 Despawn 해도 exit 를 다시 돌리지 않는다
        int64_t transitionTick = -1;  // transitionCount 를 센 틱
        int transitionCount = 0;      // 그 틱에 한 상태 전환 수
    };

    struct Slot {
        std::unique_ptr<Instance> instance;
        uint32_t generation = 0;
    };

    void Transition(int instance, int target);
    // 이번 틱의 상태 전환을 하나 센다. 상한(kMaxTransitionsPerTick)을 넘으면 false
    bool CountTransition(int instance);
    std::string TransitionLimitMessage() const;
    size_t CollectGarbageNow();
    void EnterState(int instance);
    void DispatchEvents();

    // 쌓인 이벤트 하나
    struct PendingEvent {
        ObjectHandle target;
        int event;
        std::vector<Value> args;
    };
    TrackOwner OwnerOf(int instance);

    bool Runnable(Entry& entry);
    void Run(int index);
    void Refill(Entry& entry);
    bool RunUpdateHandler(int instance, int update);
    void Report(Diagnostic error, int instance);
    bool CheckWatches(int index);
    void End(int index);
    void Kill(Entry& entry, bool unwind = true);
    void KillTracks(int instance, int event);
    void Sweep();
    static void HandleEmit(void* user, int instance, int signal);

    // update·exit 처럼 끝까지 한 번 돌고 버리는 트랙의 버퍼를 재사용한다.
    // std::deque 라서 중첩 호출(update -> Despawn -> exit)로 뒤에 새 원소를 붙여도 바깥 Track& 참조가 무효화되지 않는다
    struct ScratchGuard {
        Scheduler& scheduler;
        Track& track;

        ScratchGuard(Scheduler& scheduler, const Module& module, int function, TrackOwner owner, TrackMode mode);
        ~ScratchGuard();
        ScratchGuard(const ScratchGuard&) = delete;
        ScratchGuard& operator=(const ScratchGuard&) = delete;
    };

    const Module& module_;
    const Host& host_;
    StringPool& strings_;
    // 만든 순서. keep=false 인 트랙은 끝나거나 끊기면 틱 끝에 지운다.
    // deque 라서 뒤에 붙여도 원소가 옮겨지지 않는다. 트랙이 Resume 하는 도중에 호스트 함수가 SpawnScript 로 트랙을 붙여도
    // 돌고 있는 트랙은 제자리에 있다
    std::deque<Entry> tracks_;
    std::deque<Track> scratchTracks_;
    size_t scratchDepth_ = 0;
    Track* updateTrack_ = nullptr;  // 지금 도는 update 핸들러(트랙 목록에 없는 임시 트랙)와 그 인스턴스. Despawn 이 그 defer 를 돌린다
    int updateInstance_ = -1;
    std::vector<Slot> instances_;  // 필드를 트랙이 포인터로 가리키므로 옮겨지지 않게 따로 둔다
    std::priority_queue<int, std::vector<int>, std::greater<int>> freeInstances_;
    std::vector<int> deadInstances_;
    int activeInstances_ = 0;
    bool hasDeadTracks_ = false;
    std::vector<Diagnostic> errors_;
    std::vector<PendingEvent> events_;  // 보낸 순서
    std::vector<PendingEvent> dispatchEvents_;
    int nextTrackId_ = 0;
    bool ticking_ = false;
    bool gcPending_ = false;  // 틱 도중에 CollectGarbage 를 불렀다. 틱 끝에 회수한다
    int despawnDepth_ = 0;  // Despawn 이 겹친 깊이(exit 안에서 또 Despawn). 가장 바깥 Despawn 만 틱 밖에서 Sweep 한다
    int64_t now_ = 0;
    int64_t budget_ = kDefaultInstructionBudget;
    size_t gcThreshold_ = 256;
    TraceHooks traceHooks_;
    TickStats currentTickStats_{};
    TickStats lastTickStats_{};
};

}  // namespace loom
