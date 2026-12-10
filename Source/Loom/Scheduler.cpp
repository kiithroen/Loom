#include "Loom/Scheduler.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <utility>
#include <vector>

#include "Loom/Assert.h"

namespace loom {

namespace {

bool CoerceFieldValue(const FieldInfo& field, Value input, StringPool& strings, bool pinString, Value& out,
                      std::string& error) {
    ValueType want = field.type;
    if (!FieldAcceptsType(want, input.type)) {
        error = std::format("{} 필드의 타입이 맞지 않는다(기대: {}, 받은 값: {})", field.name, TypeName(want),
                            TypeName(input.type));
        return false;
    }
    Value val = input;
    if (want == ValueType::Float && val.type == ValueType::Int) {
        val = Value::Float(static_cast<double>(val.integer));
    } else if (want == ValueType::Handle && val.type == ValueType::Nil) {
        val = Value::Handle(ObjectHandle::Null());
    }
    if (want == ValueType::String) {
        if (!strings.IsValid(val.stringId)) {
            error = std::format("{} 필드의 문자열이 유효하지 않다", field.name);
            return false;
        }
        if (pinString) {
            val = Value::String(strings.Intern(strings.Get(val.stringId)));
        }
    }
    out = val;
    return true;
}

}  // namespace

Scheduler::Scheduler(const Module& module, const Host& host, StringPool& strings)
    : module_(module), host_(host), strings_(strings) {
    std::string err;
    LOOM_ASSERT(CheckHost(module, host, &err), err.c_str());
}

std::unique_ptr<Scheduler> Scheduler::Create(const Module& module, const Host& host, StringPool& strings,
                                             std::string* error) {
    if (!CheckHost(module, host, error)) {
        return nullptr;
    }
    return std::make_unique<Scheduler>(module, host, strings);
}

int Scheduler::Spawn(int function) {
    int id = nextTrackId_++;
    tracks_.push_back({id, Track(module_, function), now_, -1, 0, -1, -1, true});
    return id;
}

bool Scheduler::IsAlive(int instance) const {
    return instance >= 0 && instance < static_cast<int>(instances_.size()) && instances_[instance].instance &&
           instances_[instance].instance->alive;
}

ObjectHandle Scheduler::HandleOf(int instance) const {
    if (!IsAlive(instance)) {
        return ObjectHandle::Null();
    }
    return {static_cast<uint32_t>(instance), instances_[instance].generation};
}

int Scheduler::ResolveHandle(ObjectHandle handle) const {
    if (!handle.IsValid() || handle.id >= instances_.size()) {
        return -1;
    }
    const Slot& slot = instances_[handle.id];
    if (!slot.instance || !slot.instance->alive || slot.generation != handle.generation) {
        return -1;
    }
    return static_cast<int>(handle.id);
}

bool Scheduler::IsAlive(ObjectHandle handle) const { return ResolveHandle(handle) >= 0; }

bool Scheduler::Despawn(ObjectHandle handle) { return Despawn(ResolveHandle(handle)); }

int Scheduler::StateOf(int instance) const {
    return IsAlive(instance) ? instances_[instance].instance->state : -1;
}

std::string_view Scheduler::StateNameOf(int instance) const {
    if (!IsAlive(instance)) {
        return {};
    }
    const Instance& in = *instances_[instance].instance;
    return in.state >= 0 ? std::string_view(module_.scripts[in.script].states[in.state].name) : std::string_view{};
}

std::string_view Scheduler::StateNameOf(ObjectHandle handle) const { return StateNameOf(ResolveHandle(handle)); }

std::string_view Scheduler::ScriptNameOf(int instance) const {
    if (!IsAlive(instance)) {
        return {};
    }
    return module_.scripts[instances_[instance].instance->script].name;
}

std::string_view Scheduler::ScriptNameOf(ObjectHandle handle) const { return ScriptNameOf(ResolveHandle(handle)); }

std::optional<Value> Scheduler::GetField(int instance, std::string_view name) const {
    if (!IsAlive(instance)) {
        return std::nullopt;
    }
    const Instance& in = *instances_[instance].instance;
    int fi = module_.scripts[in.script].FindField(name);
    if (fi < 0) {
        return std::nullopt;
    }
    return in.fields[fi];
}

std::optional<Value> Scheduler::GetField(ObjectHandle handle, std::string_view name) const {
    return GetField(ResolveHandle(handle), name);
}

bool Scheduler::SetField(int instance, std::string_view name, Value value, std::string* error) {
    if (!IsAlive(instance)) {
        if (error) {
            *error = "유효하지 않은 인스턴스다";
        }
        return false;
    }
    Instance& in = *instances_[instance].instance;
    const ScriptInfo& info = module_.scripts[in.script];
    int fi = info.FindField(name);
    if (fi < 0) {
        if (error) {
            *error = std::format("{} 스크립트에 없는 필드다: {}", info.name, name);
        }
        return false;
    }
    Value coerced;
    std::string err;
    if (!CoerceFieldValue(info.fields[fi], value, strings_, false, coerced, err)) {
        if (error) {
            *error = std::move(err);
        }
        return false;
    }
    in.fields[fi] = coerced;
    return true;
}

bool Scheduler::SetField(ObjectHandle handle, std::string_view name, Value value, std::string* error) {
    return SetField(ResolveHandle(handle), name, value, error);
}

const Track* Scheduler::FindTrack(int id) const {
    for (const Entry& entry : tracks_) {
        if (entry.id == id) {
            return &entry.track;
        }
    }
    return nullptr;
}

const Track& Scheduler::At(int id) const {
    const Track* track = FindTrack(id);
    LOOM_ASSERT(track != nullptr, "없는 트랙 번호다");
    return *track;
}

// 트랙을 끊는다. 멈춘 호스트 함수에 알리고, unwind 면 걸린 defer 를 안쪽 것부터 돌린다(오류는 모아 둔다).
// 이미 끊긴 트랙도 남은 defer 는 돌린다. 끊기며 돌던 defer 가 자기 인스턴스를 Despawn 하면 남은 것이 exit 보다 먼저 돌아야 한다
void Scheduler::Kill(Entry& entry, bool unwind) {
    if (!entry.killed) {
        entry.killed = true;
        if (!entry.keep) {
            hasDeadTracks_ = true;
        }
        entry.track.CancelHostWait();
    }
    if (unwind) {
        // 지난 틱에 예산을 다 쓰고 멈춘 트랙이어도 defer 는 이 틱의 예산으로 돈다
        Refill(entry);
        int instance = entry.instance;
        int64_t before = entry.track.Budget();
        for (Diagnostic& error : entry.track.Unwind(host_, strings_)) {
            Report(std::move(error), instance);
        }
        currentTickStats_.instructionsExecuted += (before - entry.track.Budget());
    }
}

// 인스턴스의 트랙을 끊는다. event 가 0 이상이면 그 이벤트의 핸들러와 그 트랙 블록만 끊는다.
// 나중에 만든 트랙부터 끊어 자식 트랙의 defer 가 부모의 것보다 먼저 돈다(defer 는 안쪽 것부터 돈다)
void Scheduler::KillTracks(int instance, int event) {
    for (size_t i = tracks_.size(); i-- > 0;) {
        Entry& entry = tracks_[i];
        if (entry.instance == instance && (event < 0 || entry.event == event)) {
            Kill(entry);
        }
    }
}

// 스케줄러를 버리거나 바꾸기 전에 부른다. exit 처럼 defer 도 돌리지 않는다
void Scheduler::KillAll() {
    for (Entry& entry : tracks_) {
        Kill(entry, false);
    }
}

bool Scheduler::Despawn(int instance) {
    if (!IsAlive(instance)) {
        return false;
    }
    Instance& in = *instances_[instance].instance;
    in.alive = false;
    activeInstances_--;
    hasDeadInstances_ = true;
    // defer·exit 안에서 또 Despawn 해도(다른 오브젝트든 자기든) 안쪽은 Sweep 하지 않는다. 바깥이 아직 트랙 목록과 그 인스턴스의 필드로 돌고 있다
    despawnDepth_++;
    // 이 인스턴스의 update 가 돌다가 Despawn 했으면 그 update 의 defer 도 exit 보다 먼저 돈다. update 는 트랙 목록에 없다
    if (updateTrack_ && updateInstance_ == instance) {
        for (Diagnostic& error : updateTrack_->Unwind(host_, strings_)) {
            Report(std::move(error), instance);
        }
    }
    KillTracks(instance, -1);
    std::erase_if(events_, [instance](const PendingEvent& pending) {
        return pending.target.id == static_cast<uint32_t>(instance);
    });
    // 이미 exit 를 도는 중이면(exit 가 자기를 Despawn 했다) 다시 돌리지 않는다
    if (in.state >= 0 && !in.exiting) {
        int exit = module_.scripts[in.script].states[in.state].exit;
        if (exit >= 0) {
            in.exiting = true;
            ScratchGuard scratch(*this, module_, exit, OwnerOf(instance), TrackMode::Exit);
            scratch.track.SetBudget(budget_);
            int64_t before = scratch.track.Budget();
            if (scratch.track.Resume(host_, strings_) == TrackState::Failed) {
                Report(scratch.track.Error(), instance);
            }
            currentTickStats_.instructionsExecuted += (before - scratch.track.Budget());
            in.exiting = false;
        }
    }
    despawnDepth_--;
    if (!ticking_ && despawnDepth_ == 0) {
        Sweep();
    }
    return true;
}

void Scheduler::Sweep() {
    if (hasDeadTracks_) {
        std::erase_if(tracks_, [](const Entry& entry) {
            if (entry.keep) {
                return false;
            }
            TrackState state = entry.track.State();
            return entry.killed || state == TrackState::Finished || state == TrackState::Failed;
        });
        hasDeadTracks_ = false;
    }
    if (hasDeadInstances_) {
        for (size_t i = 0; i < instances_.size(); i++) {
            Slot& slot = instances_[i];
            if (slot.instance && !slot.instance->alive) {
                slot.instance.reset();
                freeInstances_.push(static_cast<int>(i));
            }
        }
        hasDeadInstances_ = false;
    }
}

int Scheduler::SpawnScript(int script) {
    return SpawnScript(script, {}).instance;
}

int Scheduler::SpawnScript(std::string_view name) {
    int script = module_.FindScript(name);
    return script >= 0 ? SpawnScript(script) : -1;
}

SpawnResult Scheduler::SpawnScript(int script, std::span<const FieldInit> fields) {
    if (script < 0 || script >= static_cast<int>(module_.scripts.size())) {
        return {-1, std::format("없는 스크립트다: {}", script)};
    }
    const ScriptInfo& info = module_.scripts[script];
    std::vector<Value> values;
    values.reserve(info.fields.size());
    for (const FieldInfo& field : info.fields) {
        values.push_back(field.initial);
    }
    if (!fields.empty()) {
        std::vector<bool> assigned(info.fields.size(), false);
        for (const FieldInit& init : fields) {
            int fi = info.FindField(init.name);
            if (fi < 0) {
                return {-1, std::format("{} 스크립트에 없는 필드다: {}", info.name, init.name)};
            }
            if (assigned[fi]) {
                return {-1, std::format("{} 스크립트의 필드를 중복 지정했다: {}", info.name, init.name)};
            }
            Value val;
            std::string err;
            if (!CoerceFieldValue(info.fields[fi], init.value, strings_, true, val, err)) {
                return {-1, std::move(err)};
            }
            values[fi] = val;
            assigned[fi] = true;
        }
    }

    auto instance = std::make_unique<Instance>();
    instance->script = script;
    instance->state = info.initial;
    instance->fields = std::move(values);
    instance->signals.assign(info.signals.size(), char{0});
    int index = -1;
    if (!freeInstances_.empty()) {
        index = freeInstances_.top();
        freeInstances_.pop();
        instances_[index].instance = std::move(instance);
        // 세대 0 은 빈 핸들 몫이다. 넘쳐서 0 이 되면 1 로 건너뛴다
        uint32_t next = instances_[index].generation + 1;
        instances_[index].generation = next == 0 ? 1 : next;
    } else {
        instances_.push_back({std::move(instance), 1});
        index = static_cast<int>(instances_.size() - 1);
    }
    activeInstances_++;
    if (info.initial >= 0) {
        EnterState(index);
    }
    return {index, {}};
}

SpawnResult Scheduler::SpawnScript(std::string_view name, std::span<const FieldInit> fields) {
    int script = module_.FindScript(name);
    if (script < 0) {
        return {-1, std::format("없는 스크립트다: {}", name)};
    }
    return SpawnScript(script, fields);
}

TrackOwner Scheduler::OwnerOf(int instance) {
    Instance& in = *instances_[instance].instance;
    return {&in.fields, &in.signals, &in.alive, &in.state, instance, HandleOf(instance),
            traceHooks_.onEmit ? &Scheduler::HandleEmit : nullptr, traceHooks_.onEmit ? this : nullptr};
}

// 지금 상태의 enter 를 트랙으로 띄운다. 지금 틱에 돌고 있으면 이번 바퀴에 돈다(뒤에 붙으므로)
void Scheduler::EnterState(int instance) {
    Instance& in = *instances_[instance].instance;
    in.enteredTick = now_;
    int enter = module_.scripts[in.script].states[in.state].enter;
    if (enter >= 0) {
        tracks_.push_back({nextTrackId_++, Track(module_, enter, {}, OwnerOf(instance)), now_, -1, 0, instance});
    }
}

// 지금 상태의 update 를 처음부터 끝까지 한 번 돌린다. 멈출 수 없으니 트랙 목록에 넣지 않고 그 자리에서 돌린다.
// 이번 틱에 상태에 들어왔으면 건너뛴다(enter 가 먼저 돈 뒤 다음 틱부터 update 가 돈다).
// go 하면 상태를 바꾼다. 그 상태의 트랙은 끊겨서 이번 틱에 돌지 않는다
// 모든 상태에 붙는 update 가 먼저 돈다. 그것이 go 하면 상태가 바뀌었으니 (옛) 상태의 update 는 이번 틱에 돌지 않는다
void Scheduler::RunUpdate(int instance) {
    if (!IsAlive(instance)) {
        return;
    }
    Instance& in = *instances_[instance].instance;
    if (in.enteredTick == now_) {
        return;
    }
    const ScriptInfo& script = module_.scripts[in.script];
    if (RunUpdateHandler(instance, script.any.update)) {
        return;
    }
    if (!IsAlive(instance)) {
        return;
    }
    if (in.state >= 0) {
        RunUpdateHandler(instance, script.states[in.state].update);
    }
}

// update 핸들러 하나를 그 자리에서 끝까지 돌린다. go 했으면 상태를 바꾸고 true
Scheduler::ScratchGuard::ScratchGuard(Scheduler& scheduler, const Module& module, int function, TrackOwner owner,
                                    TrackMode mode)
    : scheduler(scheduler),
      track([&]() -> Track& {
          if (scheduler.scratchDepth_ < scheduler.scratchTracks_.size()) {
              Track& reused = scheduler.scratchTracks_[scheduler.scratchDepth_];
              reused.Reset(module, function, {}, owner, mode);
              return reused;
          }
          return scheduler.scratchTracks_.emplace_back(module, function, std::span<const Value>{}, owner, mode);
      }()) {
    scheduler.scratchDepth_++;
}

Scheduler::ScratchGuard::~ScratchGuard() {
    track.ClearScratch();
    scheduler.scratchDepth_--;
}

bool Scheduler::RunUpdateHandler(int instance, int update) {
    if (update < 0) {
        return false;
    }
    ScratchGuard scratch(*this, module_, update, OwnerOf(instance), TrackMode::Update);
    scratch.track.SetBudget(budget_);
    // 도는 동안(go 로 defer 를 돌리는 동안도) 이 인스턴스가 Despawn 되면 Despawn 이 이 트랙의 defer 를 돌릴 수 있게 알려 둔다
    struct UpdateGuard {
        Scheduler& scheduler;
        Track* track;
        int instance;
        UpdateGuard(Scheduler& s, Track& t, int i)
            : scheduler(s), track(std::exchange(s.updateTrack_, &t)), instance(std::exchange(s.updateInstance_, i)) {}
        ~UpdateGuard() {
            scheduler.updateTrack_ = track;
            scheduler.updateInstance_ = instance;
        }
    } running(*this, scratch.track, instance);
    int64_t before = scratch.track.Budget();
    TrackState state = scratch.track.Resume(host_, strings_);
    currentTickStats_.instructionsExecuted += (before - scratch.track.Budget());
    if (state == TrackState::Going && !CountTransition(instance)) {
        state = scratch.track.FailAtGo(TransitionLimitMessage());
    }
    if (state == TrackState::Failed) {
        Report(scratch.track.Error(), instance);
    } else if (state == TrackState::Going) {
        // update 는 트랙 목록에 없어 Transition 이 끊지 않는다. 걸린 defer 를 여기서 돌린다
        int64_t unwindBefore = scratch.track.Budget();
        for (Diagnostic& error : scratch.track.Unwind(host_, strings_)) {
            Report(std::move(error), instance);
        }
        currentTickStats_.instructionsExecuted += (unwindBefore - scratch.track.Budget());
        Transition(instance, scratch.track.GoTarget());
        return true;
    }
    return false;
}

bool Scheduler::CountTransition(int instance) {
    Instance& in = *instances_[instance].instance;
    if (in.transitionTick != now_) {
        in.transitionTick = now_;
        in.transitionCount = 0;
    }
    return ++in.transitionCount <= kMaxTransitionsPerTick;
}

std::string Scheduler::TransitionLimitMessage() const {
    return std::format("한 틱에 상태를 너무 많이 바꿨다({}번을 넘는다)", kMaxTransitionsPerTick);
}

// go: 인스턴스의 트랙을 모두 끊고, 지금 상태의 exit 를 그 자리에서 끝까지 돌린 뒤, 새 상태의 enter 를 띄운다.
// 같은 상태로 가도(go Closed) 똑같이 exit → enter 다
void Scheduler::Transition(int instance, int target) {
    Instance& in = *instances_[instance].instance;
    // 이미 파괴된 인스턴스다(Despawn 된 뒤 끊긴 트랙이 마저 돌다 go 했다). exit 는 Despawn 이 이미 돌렸다
    if (!in.alive) {
        return;
    }
    KillTracks(instance, -1);
    // 끊긴 트랙의 defer 가 자기를 Despawn 했다. exit 는 Despawn 이 이미 돌렸다
    if (!in.alive) {
        return;
    }
    int exit = module_.scripts[in.script].states[in.state].exit;
    if (exit >= 0) {
        // exit 는 멈출 수도 go 할 수도 없다. 그 자리에서 끝나거나 오류로 멈춘다. exit 가 자기를 Despawn 하면 Despawn 은 exit 를 다시 돌리지 않는다
        in.exiting = true;
        ScratchGuard scratch(*this, module_, exit, OwnerOf(instance), TrackMode::Exit);
        scratch.track.SetBudget(budget_);
        int64_t before = scratch.track.Budget();
        if (scratch.track.Resume(host_, strings_) == TrackState::Failed) {
            Report(scratch.track.Error(), instance);
        }
        currentTickStats_.instructionsExecuted += (before - scratch.track.Budget());
        in.exiting = false;
    }
    if (!in.alive) {
        return;
    }
    // 시그널은 상태를 나갈 때까지 켜진 채다. 새 상태는 모두 꺼진 채로 시작한다
    std::fill(in.signals.begin(), in.signals.end(), char{0});
    int fromState = in.state;
    in.state = target;
    if (traceHooks_.onTransition) {
        const ScriptInfo& script = module_.scripts[in.script];
        std::string_view fromName = fromState >= 0 ? std::string_view(script.states[fromState].name) : std::string_view{};
        std::string_view toName = target >= 0 ? std::string_view(script.states[target].name) : std::string_view{};
        traceHooks_.onTransition(now_, instance, script.name, fromName, toName);
    }
    EnterState(instance);
}

// 지금 틱에 돌 때가 됐나. 멈춘 호스트 함수는 끝났는지 물어본다(끝났으면 결과가 들어간다)
bool Scheduler::Runnable(Entry& entry) {
    if (entry.killed) {
        return false;
    }
    switch (entry.track.State()) {
        case TrackState::Ready:
        case TrackState::Waiting: return entry.wakeTick <= now_;
        case TrackState::Joining: return entry.liveChildren == 0;
        case TrackState::HostWaiting: return entry.track.PollHostWait();
        case TrackState::SignalWaiting: return (*entry.track.Owner().signals)[entry.track.WaitSignal()] != 0;
        default: return false;
    }
}

SendResult Scheduler::SendEvent(int instance, std::string_view event, std::span<const Value> args) {
    if (!IsAlive(instance)) {
        return {SendStatus::Error, std::format("없는 인스턴스다: {}", instance)};
    }
    const ScriptInfo& script = module_.scripts[instances_[instance].instance->script];
    for (size_t i = 0; i < script.events.size(); i++) {
        const EventInfo& info = script.events[i];
        if (info.name != event) {
            continue;
        }
        if (args.size() != info.params.size()) {
            return {SendStatus::Error,
                    std::format("{} 이벤트는 인자를 {}개 받는다(받은 수: {})", event, info.params.size(), args.size())};
        }
        // 호스트가 준 값이라 컴파일 타임에 모른다. 여기서 핸들러의 인자 타입과 맞춘다(int 는 float 자리에 들어간다)
        std::vector<Value> values(args.begin(), args.end());
        for (size_t a = 0; a < values.size(); a++) {
            ValueType want = info.params[a];
            if (want == ValueType::Float && values[a].type == ValueType::Int) {
                values[a] = Value::Float(static_cast<double>(values[a].integer));
            } else if (want == ValueType::Handle && values[a].type == ValueType::Nil) {
                values[a] = Value::Handle(ObjectHandle::Null());
            } else if (values[a].type != want) {
                return {SendStatus::Error,
                        std::format("{} 이벤트의 인자 타입이 맞지 않는다(기대: {}, 받은 값: {})", event,
                                    TypeName(want), TypeName(values[a].type))};
            }
            if (want == ValueType::String && !strings_.IsValid(values[a].stringId)) {
                return {SendStatus::Error, std::format("{} 이벤트의 {}번째 인자 문자열이 유효하지 않다", event, a + 1)};
            }
        }
        events_.push_back({HandleOf(instance), static_cast<int>(i), std::move(values)});
        return {SendStatus::Queued, {}};
    }
    return {SendStatus::Ignored, {}};
}

SendResult Scheduler::SendEvent(ObjectHandle target, std::string_view event, std::span<const Value> args) {
    int index = ResolveHandle(target);
    if (index < 0) {
        return {SendStatus::Error, std::format("없는 인스턴스다: {}", ToDisplayString(Value::Handle(target), strings_))};
    }
    return SendEvent(index, event, args);
}

// 쌓인 이벤트를 보낸 순서대로 처리한다. 지금 상태에 on 핸들러가 있으면 그 이벤트의 이전 핸들러(와 트랙 블록)를 끊고
// 새 인자로 띄워 그 자리에서 첫 대기까지 돌린다. 그래서 한 틱에 같은 이벤트가 둘 와도 둘 다 돈다(앞의 것이 멈춰 있을 때만 끊긴다).
// 핸들러가 go 하면 뒤 이벤트는 새 상태의 핸들러로 간다
void Scheduler::DispatchEvents() {
    std::vector<PendingEvent> events = std::exchange(events_, {});
    for (PendingEvent& pending : events) {
        int instance = ResolveHandle(pending.target);
        if (instance < 0) {
            continue;
        }
        currentTickStats_.eventsDispatched++;
        // 지금 상태의 on 핸들러가 이긴다. 없으면 모든 상태에 붙는 것을 쓴다. 상태가 ignore 로 막았으면 버린다
        Instance& in = *instances_[instance].instance;
        const ScriptInfo& script = module_.scripts[in.script];
        int handler = in.state >= 0 ? script.states[in.state].on[pending.event] : -1;
        if (handler == kIgnoredHandler) {
            if (traceHooks_.onEvent) {
                traceHooks_.onEvent(now_, instance, script.events[pending.event].name, false);
            }
            continue;
        }
        if (handler < 0) {
            handler = script.any.on[pending.event];
        }
        if (handler < 0) {
            if (traceHooks_.onEvent) {
                traceHooks_.onEvent(now_, instance, script.events[pending.event].name, false);
            }
            continue;
        }
        if (traceHooks_.onEvent) {
            traceHooks_.onEvent(now_, instance, script.events[pending.event].name, true);
        }
        KillTracks(instance, pending.event);
        // 끊긴 핸들러의 defer 가 자기를 Despawn 했으면 새 핸들러를 띄우지 않는다
        if (!in.alive) {
            continue;
        }
        tracks_.push_back({nextTrackId_++, Track(module_, handler, pending.args, OwnerOf(instance)), now_, -1, 0,
                           instance, pending.event});
        Run(static_cast<int>(tracks_.size() - 1));
    }
}

void Scheduler::FlushEvents() {
    struct TickGuard {
        bool& ticking;
        bool prev;
        explicit TickGuard(bool& t) : ticking(t), prev(std::exchange(t, true)) {}
        ~TickGuard() { ticking = prev; }
    } guard(ticking_);

    size_t trackStart = tracks_.size();
    DispatchEvents();
    for (size_t i = trackStart; i < tracks_.size(); i++) {
        if (Runnable(tracks_[i])) {
            Run(static_cast<int>(i));
        }
    }
}

void Scheduler::Tick() {
    auto startTime = std::chrono::steady_clock::now();
    currentTickStats_ = {};
    currentTickStats_.tick = now_;

    struct TickGuard {
        bool& ticking;
        bool prev;
        explicit TickGuard(bool& t) : ticking(t), prev(std::exchange(t, true)) {}
        ~TickGuard() { ticking = prev; }
    } guard(ticking_);

    // 한 틱의 순서: 이벤트 처리 → update → 트랙 재개. update 는 인스턴스를 만든 순서대로 돈다(도중에 새로 만든 것은 다음 틱부터)
    DispatchEvents();
    size_t count = instances_.size();
    for (size_t i = 0; i < count; i++) {
        Instance* in = instances_[i].instance.get();
        if (!in || !in->alive || in->enteredTick == now_) {
            continue;
        }
        const ScriptInfo& script = module_.scripts[in->script];
        if (script.any.update >= 0) {
            if (RunUpdateHandler(static_cast<int>(i), script.any.update)) {
                continue;
            }
            in = instances_[i].instance.get();
            if (!in || !in->alive) {
                continue;
            }
        }
        if (in->state >= 0) {
            int stateUpdate = script.states[in->state].update;
            if (stateUpdate >= 0) {
                RunUpdateHandler(static_cast<int>(i), stateUpdate);
            }
        }
    }
    // 돌 트랙이 없을 때까지 만든 순서대로 몇 바퀴 돈다. 자식 트랙이 이 틱에 끝나면 앞 번호인 부모가 다음 바퀴에 합류에서 풀려
    // 같은 틱에 이어 돈다. 한 번 돈 트랙은 wait(다음 틱 이후)나 합류에서 멈추므로, 합류가 풀릴 때 말고는 같은 틱에 다시 돌지 않는다
    // watch 조건은 첫 바퀴에서 트랙마다 재개하기 전에 한 번 본다(돌 차례가 아니어도). 앞 번호 트랙이 이 틱에 바꾼 값을 본다
    if (!tracks_.empty()) {
        bool progress = true;
        bool first = true;
        while (progress) {
            progress = false;
            // 번호로 돈다. 돌다가 트랙이 늘어도(트랙 블록) 새 트랙은 뒤에 붙어 이번 바퀴에 돈다
            for (size_t i = 0; i < tracks_.size(); i++) {
                // 끊기거나 오류로 끝나면 무언가 바뀐 것이다(오류면 부모가 합류에서 풀릴 수 있다). 한 바퀴 더 돈다
                if (first && tracks_[i].track.HasWatches() && CheckWatches(static_cast<int>(i))) {
                    progress = true;
                }
                if (Runnable(tracks_[i])) {
                    Run(static_cast<int>(i));
                    progress = true;
                }
            }
            first = false;
        }
    }
    Sweep();
    currentTickStats_.activeInstances = activeInstances_;
    if (!tracks_.empty()) {
        for (const Entry& entry : tracks_) {
            TrackState st = entry.track.State();
            if (!entry.killed && st != TrackState::Finished && st != TrackState::Failed) {
                currentTickStats_.activeTracks++;
            }
        }
    }
    if (gcPending_ || (gcThreshold_ > 0 && strings_.DynamicCount() >= gcThreshold_)) {
        currentTickStats_.gcFreedStrings = CollectGarbageNow();
    }
    currentTickStats_.dynamicStrings = strings_.DynamicCount();
    auto endTime = std::chrono::steady_clock::now();
    currentTickStats_.tickTimeUs =
        std::chrono::duration_cast<std::chrono::microseconds>(endTime - startTime).count();
    lastTickStats_ = currentTickStats_;
    now_++;
}

size_t Scheduler::CollectGarbage() {
    // 틱 도중에는 돌고 있는 update·exit·defer 의 임시 트랙과 꺼내 둔 이벤트 인자가 루트에 없다. 틱 끝으로 미룬다
    if (ticking_) {
        gcPending_ = true;
        return 0;
    }
    return CollectGarbageNow();
}

// 루트(트랙의 레지스터·결과, 살아 있는 인스턴스의 필드, 쌓인 이벤트 인자)에서 닿는 문자열만 남긴다. 틱 밖에서만 부른다
size_t Scheduler::CollectGarbageNow() {
    gcPending_ = false;
    for (const Entry& entry : tracks_) {
        if (entry.killed) {
            continue;
        }
        loom::TrackState st = entry.track.State();
        if (st == loom::TrackState::Finished) {
            strings_.MarkValue(entry.track.Result());  // Spawn 으로 띄운 트랙의 결과는 호스트가 At(id) 로 읽는다
        } else if (st != loom::TrackState::Failed) {
            entry.track.MarkStrings(strings_);
        }
    }
    for (const Slot& slot : instances_) {
        if (!slot.instance || !slot.instance->alive) {
            continue;
        }
        for (const Value& field : slot.instance->fields) {
            strings_.MarkValue(field);
        }
    }
    for (const PendingEvent& event : events_) {
        for (const Value& arg : event.args) {
            strings_.MarkValue(arg);
        }
    }
    return strings_.Sweep();
}

// watch 가 걸린 트랙의 조건을 본다. 끊겼으면 이 틱에 바로 이어 돌게 하고, 조건이 오류면 오류로 끝낸다. 둘 중 하나면 true
bool Scheduler::CheckWatches(int index) {
    Entry& entry = tracks_[index];
    TrackState state = entry.track.State();
    if (entry.killed || !entry.track.HasWatches() || state == TrackState::Finished || state == TrackState::Failed) {
        return false;
    }
    Refill(entry);
    int64_t before = entry.track.Budget();
    bool triggered = entry.track.CheckWatches(host_, strings_);
    currentTickStats_.instructionsExecuted += (before - entry.track.Budget());
    if (!triggered) {
        return false;
    }
    if (tracks_[index].killed) {
        if (tracks_[index].track.State() == TrackState::Failed) {
            Report(tracks_[index].track.Error(), tracks_[index].instance);
        }
        return false;
    }
    if (tracks_[index].track.State() == TrackState::Failed) {
        End(index);
        return true;
    }
    tracks_[index].wakeTick = now_;
    return true;
}

// 틱마다 처음 돌 때(watch 조건을 볼 때 포함) 명령 예산을 다시 채운다. 같은 틱에 여러 번 돌면 남은 예산을 이어 쓴다
void Scheduler::Refill(Entry& entry) {
    if (entry.budgetTick != now_) {
        entry.budgetTick = now_;
        entry.track.SetBudget(budget_);
    }
}

// 런타임 오류를 모아 둔다. 스크립트 인스턴스의 것이면 어느 인스턴스의 어느 상태에서 났는지 붙인다
void Scheduler::Report(Diagnostic error, int instance) {
    if (instance >= 0) {
        const Instance& in = *instances_[instance].instance;
        const ScriptInfo& script = module_.scripts[in.script];
        error.where = in.state >= 0
                          ? std::format("인스턴스 {} ({}, 상태 {})", instance, script.name, script.states[in.state].name)
                          : std::format("인스턴스 {} ({})", instance, script.name);
    }
    errors_.push_back(std::move(error));
}

// 끝났거나 오류로 멈춘 트랙을 정리한다. 오류는 모아 두고, 부모는 합류에서 풀려 이어 돈다
void Scheduler::End(int index) {
    if (!tracks_[index].keep) {
        hasDeadTracks_ = true;
    }
    if (tracks_[index].track.State() == TrackState::Failed) {
        Report(tracks_[index].track.Error(), tracks_[index].instance);
    }
    if (int parentId = tracks_[index].parent; parentId >= 0) {
        for (Entry& entry : tracks_) {
            if (entry.id == parentId) {
                entry.liveChildren--;
                break;
            }
        }
    }
}

// 트랙 하나를 멈출 때까지 돌린다. 트랙 블록을 띄우면(Spawning) 새 트랙을 만들고 바로 이어 돌린다.
// tracks_ 에 새 트랙을 붙이면 원소가 옮겨질 수 있으니 참조를 들고 있지 않고 번호로 찾는다
void Scheduler::Run(int index) {
    Refill(tracks_[index]);
    for (;;) {
        int64_t before = tracks_[index].track.Budget();
        TrackState state = tracks_[index].track.Resume(host_, strings_);
        currentTickStats_.instructionsExecuted += (before - tracks_[index].track.Budget());
        switch (state) {
            case TrackState::Waiting:
                // wait n 은 n 틱 뒤에 깬다. wait 1 이면 다음 틱이다
                tracks_[index].wakeTick = now_ + tracks_[index].track.WaitTicks();
                return;
            case TrackState::Spawning: {
                const Track& parent = tracks_[index].track;
                int parentId = tracks_[index].id;
                int inst = tracks_[index].instance;
                int ev = tracks_[index].event;
                Track child(module_, parent.SpawnFunction(), parent.Captured(), parent.Owner());
                tracks_.push_back({nextTrackId_++, std::move(child), now_, parentId, 0, inst, ev});
                tracks_[index].liveChildren++;
                continue;
            }
            case TrackState::Joining:
                if (tracks_[index].liveChildren == 0) {
                    continue;
                }
                return;
            case TrackState::Finished:
            case TrackState::Failed:
                // 오류로 멈춘 트랙도 끝난 것으로 친다
                End(index);
                return;
            case TrackState::Going:
                if (!CountTransition(tracks_[index].instance)) {
                    tracks_[index].track.FailAtGo(TransitionLimitMessage());
                    End(index);
                    return;
                }
                Transition(tracks_[index].instance, tracks_[index].track.GoTarget());
                return;
            case TrackState::HostWaiting:
            case TrackState::SignalWaiting:
            case TrackState::Ready: return;
        }
    }
}

bool Scheduler::Idle() const {
    for (const Entry& entry : tracks_) {
        TrackState state = entry.track.State();
        if (!entry.killed && state != TrackState::Finished && state != TrackState::Failed) {
            return false;
        }
    }
    return true;
}

void Scheduler::HandleEmit(void* user, int instance, int signal) {
    auto* self = static_cast<Scheduler*>(user);
    if (!self || !self->traceHooks_.onEmit || instance < 0 ||
        instance >= static_cast<int>(self->instances_.size()) || !self->instances_[instance].instance) {
        return;
    }
    const ScriptInfo& script = self->module_.scripts[self->instances_[instance].instance->script];
    if (signal >= 0 && signal < static_cast<int>(script.signals.size())) {
        self->traceHooks_.onEmit(self->now_, instance, script.signals[signal]);
    }
}

void Scheduler::SetTraceHooks(TraceHooks hooks) {
    traceHooks_ = std::move(hooks);
    auto fn = traceHooks_.onEmit ? &Scheduler::HandleEmit : nullptr;
    void* user = traceHooks_.onEmit ? this : nullptr;
    for (Entry& entry : tracks_) {
        entry.track.SetEmitHook(fn, user);
    }
}

std::vector<int> Scheduler::LiveInstances() const {
    std::vector<int> out;
    for (int i = 0; i < static_cast<int>(instances_.size()); ++i) {
        if (IsAlive(i)) {
            out.push_back(i);
        }
    }
    return out;
}

std::vector<TrackSnapshot> Scheduler::InspectTracks(int instanceFilter) const {
    std::vector<TrackSnapshot> out;
    for (const Entry& entry : tracks_) {
        if (entry.killed) {
            continue;
        }
        TrackState state = entry.track.State();
        if (state == TrackState::Finished || state == TrackState::Failed) {
            continue;
        }
        if (instanceFilter >= 0 && entry.instance != instanceFilter) {
            continue;
        }
        TrackSnapshot snap;
        snap.trackId = entry.id;
        snap.instance = entry.instance;
        snap.state = state;
        if (state == TrackState::Waiting) {
            snap.remainingWaitTicks = entry.wakeTick > now_ ? (entry.wakeTick - now_) : 0;
        } else if (state == TrackState::SignalWaiting && entry.instance >= 0 &&
                   entry.instance < static_cast<int>(instances_.size()) && instances_[entry.instance].instance) {
            const ScriptInfo& script = module_.scripts[instances_[entry.instance].instance->script];
            int sig = entry.track.WaitSignal();
            if (sig >= 0 && sig < static_cast<int>(script.signals.size())) {
                snap.waitSignal = script.signals[sig];
            }
        } else if (state == TrackState::HostWaiting) {
            snap.waitHost = entry.track.WaitHostName();
        }
        snap.liveChildren = entry.liveChildren;
        snap.function = entry.track.TopFunctionName();
        snap.line = entry.track.TopLine();
        out.push_back(snap);
    }
    return out;
}

}  // namespace loom
