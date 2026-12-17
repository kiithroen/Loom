#include "Loom/Vm.h"

#include <algorithm>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "Loom/Assert.h"
#include "Loom/Operations.h"

namespace loom {

bool CheckHost(const Module& module, const Host& host, std::string* error) {
    bool same = module.hostNames.size() == host.Size();
    for (size_t i = 0; same && i < host.Size(); i++) {
        same = module.hostNames[i] == host.DisplayName(static_cast<int>(i));
    }
    if (!same) {
        if (error) {
            *error = "컴파일할 때와 다른 호스트로 돌리려 한다";
        }
        return false;
    }
    if (module.hostSignatures.size() != host.Size()) {
        if (error) {
            *error = "모듈에 호스트 함수 시그니처가 없다";
        }
        return false;
    }
    for (size_t i = 0; i < host.Size(); i++) {
        std::string signature = host.Signature(static_cast<int>(i));
        if (module.hostSignatures[i] != signature) {
            if (error) {
                *error = std::format("{} 호스트 함수의 시그니처가 컴파일할 때와 다르다(컴파일: {}, 지금: {})",
                                     module.hostNames[i], module.hostSignatures[i], signature);
            }
            return false;
        }
    }
    // CALLHOST 는 인자 수를 호스트 함수에서 읽는다. 바이트코드에서 읽은 모듈은 호스트를 알 때에야 레지스터 범위를 볼 수 있다
    for (const auto& fn : module.functions) {
        for (size_t pc = 0; pc < fn->code.size(); pc++) {
            Instruction i = fn->code[pc];
            Op op = GetOp(i);
            if (op == Op::CallHostV) {
                if (pc + 1 >= fn->code.size()) {
                    if (error) {
                        *error = std::format("{} 함수의 {} 번 명령이 잘못되었다(인자 수 누락)", fn->name, pc);
                    }
                    return false;
                }
                uint32_t hostIdx = GetBx(i);
                if (static_cast<size_t>(hostIdx) >= host.Size()) {
                    if (error) {
                        *error = std::format("{} 함수의 {} 번 명령이 잘못된 호스트 함수 번호를 부른다", fn->name, pc);
                    }
                    return false;
                }
                const HostFunction& hf = host.At(hostIdx);
                size_t argc = static_cast<size_t>(fn->code[pc + 1]);
                size_t minArgs = hf.params.empty() ? 0 : hf.params.size() - 1;
                if (!hf.variadic || argc < minArgs ||
                    static_cast<size_t>(GetA(i)) >= static_cast<size_t>(fn->maxRegisters) ||
                    argc > static_cast<size_t>(fn->maxRegisters) - static_cast<size_t>(GetA(i))) {
                    if (error) {
                        *error = std::format("{} 함수의 {} 번 명령이 잘못된 가변 인자를 넘긴다", fn->name, pc);
                    }
                    return false;
                }
                pc++;  // 다음 워드는 인자 수다
                continue;
            }
            if (op != Op::CallHost) {
                continue;
            }
            uint32_t hostIdx = GetBx(i);
            if (static_cast<size_t>(hostIdx) >= host.Size()) {
                if (error) {
                    *error = std::format("{} 함수의 {} 번 명령이 잘못된 호스트 함수 번호를 부른다", fn->name, pc);
                }
                return false;
            }
            const HostFunction& hf = host.At(hostIdx);
            size_t argc = hf.params.size();
            if (hf.variadic || static_cast<size_t>(GetA(i)) >= static_cast<size_t>(fn->maxRegisters) ||
                static_cast<size_t>(GetA(i)) + argc > static_cast<size_t>(fn->maxRegisters)) {
                if (error) {
                    *error = std::format("{} 함수의 {} 번 명령이 레지스터 밖의 인자를 넘긴다", fn->name, pc);
                }
                return false;
            }
        }
    }
    return true;
}

namespace {

std::string FileNameOf(const Module& module, int file) {
    if (file >= 0 && file < static_cast<int>(module.files.size())) {
        return module.files[file];
    }
    return {};
}

// 호출 스택에 찍을 함수 이름. 이름이 없는 트랙 블록·watch 조건은 자리로 부른다. private 내부 접두사는 뺀다
std::string FrameName(const Proto& proto) {
    switch (proto.kind) {
        case ProtoKind::Track: return "track 블록(" + DisplaySymbolName(proto.name) + ")";
        case ProtoKind::Condition: return "watch 조건(" + DisplaySymbolName(proto.name) + ")";
        case ProtoKind::Defer: return "defer(" + DisplaySymbolName(proto.name) + ")";
        default: return DisplaySymbolName(proto.name);
    }
}

const char* ModeName(TrackMode mode) {
    switch (mode) {
        case TrackMode::Exit: return "exit";
        case TrackMode::Condition: return "watch 조건";
        case TrackMode::Defer: return "defer";
        default: return "update";
    }
}

}  // namespace

Track::Track(const Module& module, int function, std::span<const Value> captured, TrackOwner owner, TrackMode mode) {
    Reset(module, function, captured, owner, mode);
}

Track::~Track() = default;
Track::Track(Track&&) noexcept = default;
Track& Track::operator=(Track&&) noexcept = default;

struct Track::ChildScratchGuard {
    Track& owner;
    std::unique_ptr<Track> child;

    ChildScratchGuard(Track& owner, int function, std::span<const Value> captured, TrackMode mode)
        : owner(owner), child(std::move(owner.scratchChild_)) {
        if (child) {
            child->Reset(*owner.module_, function, captured, owner.owner_, mode);
        } else {
            child = std::make_unique<Track>(*owner.module_, function, captured, owner.owner_, mode);
        }
        child->nestLevel_ = owner.nestLevel_ + 1;
        child->SetBudget(owner.budget_);
    }

    ~ChildScratchGuard() {
        child->ClearScratch();
        if (!owner.scratchChild_) {
            owner.scratchChild_ = std::move(child);
        }
    }

    ChildScratchGuard(const ChildScratchGuard&) = delete;
    ChildScratchGuard& operator=(const ChildScratchGuard&) = delete;
};

void Track::Reset(const Module& module, int function, std::span<const Value> captured, TrackOwner owner, TrackMode mode) {
    module_ = &module;
    owner_ = owner;
    mode_ = mode;
    nestLevel_ = 0;
    goTarget_ = 0;
    waitSignal_ = 0;
    stack_.clear();
    frames_.clear();
    if (state_ == TrackState::Failed || !error_.message.empty()) {
        error_ = Diagnostic{};
    }
    state_ = TrackState::Ready;
    waitTicks_ = 0;
    spawnFunction_ = 0;
    spawnCaptured_ = 0;
    watches_.clear();
    defers_.clear();
    budget_ = kDefaultInstructionBudget;
    if (hostWait_) {
        hostWait_ = nullptr;
    }
    if (hostCancel_) {
        hostCancel_ = nullptr;
    }
    if (!hostWaitName_.empty()) {
        hostWaitName_.clear();
    }
    hostResultSlot_ = 0;
    result_ = Value{};
    Enter(module.functions[function].get(), 0);
    std::copy(captured.begin(), captured.end(), stack_.begin());
}

void Track::ClearScratch() {
    stack_.clear();
    frames_.clear();
    watches_.clear();
    defers_.clear();
    if (hostWait_) {
        hostWait_ = nullptr;
    }
    if (hostCancel_) {
        hostCancel_ = nullptr;
    }
    if (!hostWaitName_.empty()) {
        hostWaitName_.clear();
    }
    result_ = Value{};
    if (state_ == TrackState::Failed || !error_.message.empty()) {
        error_ = Diagnostic{};
    }
    concatScratch_.clear();
    if (!errorScratch_.empty()) {
        errorScratch_.clear();
    }
    if (scratchChild_) {
        scratchChild_->ClearScratch();
    }
}

bool Track::PollHostWait() {
    Value result;
    if (!hostWait_(result)) {
        return false;
    }
    stack_[hostResultSlot_] = result;
    hostWait_ = nullptr;
    hostCancel_ = nullptr;
    hostWaitName_.clear();
    return true;
}

void Track::MarkStrings(StringPool& strings) const {
    for (const Value& v : stack_) {
        strings.MarkValue(v);
    }
    strings.MarkValue(result_);
}

void Track::CancelHostWait() {
    hostWait_ = nullptr;
    hostWaitName_.clear();
    if (HostCancel cancel = std::exchange(hostCancel_, nullptr)) {
        cancel();
    }
}

std::string_view Track::TopFunctionName() const {
    if (frames_.empty()) {
        return {};
    }
    return frames_.back().proto->name;
}

int Track::TopLine() const {
    if (frames_.empty()) {
        return 0;
    }
    const Frame& frame = frames_.back();
    if (frame.proto->positions.empty()) {
        return 0;
    }
    size_t idx = (frame.pc > 0 && frame.pc <= frame.proto->positions.size()) ? frame.pc - 1 : 0;
    return frame.proto->positions[idx].line;
}

// 조건 함수를 따로 트랙으로 끝까지 돌린다. 건 함수의 지역 변수를 복사해 넘긴다(조건은 그것을 읽기만 한다).
// 오류면 그 오류를 이 트랙의 것으로 삼고 nullopt
std::optional<bool> Track::RunCondition(const Watch& watch, const Host& host, StringPool& strings) {
    // 건 함수가 돌아갔는데 watch 가 남았다(풀지 않고 빠져나갔다). 컴파일러·VM 의 버그다
    LOOM_ASSERT(watch.depth <= frames_.size(), "건 함수가 끝났는데 watch 가 남아 있다");
    const Value* locals = stack_.data() + frames_[watch.depth - 1].base;
    ChildScratchGuard guard(*this, watch.function, std::span<const Value>(locals, watch.captured),
                            TrackMode::Condition);
    Track& condition = *guard.child;
    TrackState state = condition.Resume(host, strings);
    budget_ = condition.Budget();
    if (state == TrackState::Failed) {
        // 조건의 스택 아래에 건 트랙의 스택을 잇는다. 이 트랙의 프레임은 모두 pc 를 맡겨 둔 상태다
        error_ = condition.Error();
        AppendStack(error_.stack, frames_.back().pc);
        return std::nullopt;
    }
    return condition.Result().boolean;
}

std::optional<Diagnostic> Track::RunDefer(const Host& host, StringPool& strings) {
    Defer defer = defers_.back();
    defers_.pop_back();
    LOOM_ASSERT(defer.depth <= frames_.size(), "건 함수가 끝났는데 defer 가 남아 있다");
    const Value* locals = stack_.data() + frames_[defer.depth - 1].base;
    ChildScratchGuard guard(*this, defer.function, std::span<const Value>(locals, defer.captured), TrackMode::Defer);
    Track& body = *guard.child;
    TrackState state = body.Resume(host, strings);
    budget_ = body.Budget();
    if (state == TrackState::Failed) {
        return body.Error();
    }
    return std::nullopt;
}

bool Track::RunDefers(size_t count, size_t pc, const Host& host, StringPool& strings) {
    // 돌린 defer 가 자기 인스턴스를 Despawn 하면 스케줄러가 이 트랙의 남은 defer 를 그 자리에서 모두 돌려(Unwind) 목록이 빈다
    for (size_t k = 0; k < count && !defers_.empty(); k++) {
        if (std::optional<Diagnostic> error = RunDefer(host, strings)) {
            // defer 본문의 스택 아래에 건 트랙의 스택을 잇는다
            error_ = std::move(*error);
            AppendStack(error_.stack, pc);
            state_ = TrackState::Failed;
            return false;
        }
    }
    return true;
}

std::vector<Diagnostic> Track::Unwind(const Host& host, StringPool& strings) {
    std::vector<Diagnostic> errors;
    if (state_ == TrackState::Finished || state_ == TrackState::Failed) {
        defers_.clear();
        return errors;
    }
    while (!defers_.empty()) {
        if (std::optional<Diagnostic> error = RunDefer(host, strings)) {
            // 멈춘 트랙은 이어 돌 자리를 프레임에 맡겨 두었다. 그 아래로 끊긴 자리의 스택을 잇는다
            AppendStack(error->stack, frames_.back().pc);
            errors.push_back(std::move(*error));
        }
    }
    return errors;
}

TrackState Track::Abandon(size_t pc, const Host& host, StringPool& strings) {
    frames_.back().pc = pc;
    if (RunDefers(defers_.size(), pc, host, strings)) {
        state_ = TrackState::Finished;
    }
    return state_;
}

// index 번 watch 로 끊는다. 멈춘 호스트 함수를 끊고, 그 watch 를 건 뒤에 건 defer 를 돌리고, 안쪽 watch 도 함께 풀고,
// 건 함수까지 프레임을 버리고, 끊겼을 때 갈 곳에서 이어 돌게 한다. defer 가 오류면 이 트랙이 오류로 멈추고 false
bool Track::Cut(size_t index, const Host& host, StringPool& strings) {
    CancelHostWait();
    if (OwnerGone()) {
        return false;
    }
    // 조건·onCancel·돌린 defer 가 자기 인스턴스를 Despawn 했으면 스케줄러가 이 트랙의 defer 를 이미 모두 돌렸다(그 트랙은 다시 돌지 않는다)
    size_t mark = watches_[index].deferMark;
    if (!RunDefers(defers_.size() > mark ? defers_.size() - mark : 0, frames_.back().pc, host, strings)) {
        return false;
    }
    if (OwnerGone()) {
        return false;
    }
    const Watch& watch = watches_[index];
    frames_.resize(watch.depth);
    frames_.back().pc = watch.cutPc;
    watches_.resize(index);
    state_ = TrackState::Ready;
    return true;
}

bool Track::CheckWatches(const Host& host, StringPool& strings) {
    for (size_t w = 0; w < watches_.size(); w++) {
        std::optional<bool> fired = RunCondition(watches_[w], host, strings);
        if (!fired) {
            state_ = TrackState::Failed;
            CancelHostWait();
            return true;
        }
        // 조건이 자기 인스턴스를 Despawn 했다. 스케줄러가 이 트랙을 끊고 defer 를 이미 돌렸으니 남은 조건을 보지 않고 끝낸다
        if (OwnerGone()) {
            state_ = TrackState::Finished;
            return true;
        }
        if (*fired) {
            Cut(w, host, strings);
            return true;
        }
    }
    return false;
}

TrackState Track::FailAtGo(std::string message) {
    LOOM_ASSERT(state_ == TrackState::Going, "go 하지 않은 트랙을 go 자리에서 멈추려 한다");
    return Fail(frames_.back().pc, std::move(message));
}

// 런타임 오류로 멈춘다. 자리는 방금 꺼낸 명령(pc - 1)이다. 그때의 호출 스택을 함께 남긴다
TrackState Track::Fail(size_t pc, std::string message) {
    const auto& positions = frames_.back().proto->positions;
    SourcePos at{0, 0, -1};
    if (!positions.empty()) {
        size_t idx = (pc > 0 && pc <= positions.size()) ? pc - 1 : 0;
        at = positions[idx];
    }
    error_ = {at.line, at.column, std::move(message), {}, {}, FileNameOf(*module_, at.file)};
    AppendStack(error_.stack, pc);
    state_ = TrackState::Failed;
    return state_;
}

// 맨 위 프레임부터 함수 이름과 자리를 붙인다. 맨 위는 topPc, 그 아래는 맡겨 둔 pc(부른 명령 다음)의 앞 명령 자리다
void Track::AppendStack(std::vector<StackFrame>& stack, size_t topPc) const {
    for (size_t k = frames_.size(); k-- > 0;) {
        const Frame& frame = frames_[k];
        if (frame.proto->positions.empty()) {
            stack.push_back({FrameName(*frame.proto), 0, 0, {}});
            continue;
        }
        size_t pc = k + 1 == frames_.size() ? topPc : frame.pc;
        size_t idx = (pc > 0 && pc <= frame.proto->positions.size()) ? pc - 1 : 0;
        const SourcePos& at = frame.proto->positions[idx];
        stack.push_back({FrameName(*frame.proto), at.line, at.column, FileNameOf(*module_, at.file)});
    }
}

std::span<const Value> Track::Captured() const {
    return std::span<const Value>(stack_.data() + frames_.back().base, spawnCaptured_);
}

// 함수 하나의 창을 연다. 값 스택이 모자라면 base + maxRegisters 까지 늘린다
void Track::Enter(const Proto* callee, size_t base) {
    if (stack_.size() < base + callee->maxRegisters) {
        stack_.resize(base + callee->maxRegisters);
    }
    frames_.push_back({callee, 0, base});
}

TrackState Track::Resume(const Host& host, StringPool& strings) {
    LOOM_ASSERT(state_ != TrackState::Finished && state_ != TrackState::Failed, "끝난 트랙은 이어 돌 수 없다");
    state_ = TrackState::Ready;
    // 겹친 트랙은 처음부터 한 번만 돈다. 너무 깊으면 첫 명령의 자리로 멈춘다
    if (nestLevel_ > kMaxNestedTracks) {
        return Fail(1, std::format("defer·watch 조건이 너무 깊게 겹쳤다({}단을 넘는다)", kMaxNestedTracks));
    }

    // 지금 함수의 것을 지역 변수에 꺼내 둔다. 부르기·돌아오기로 함수가 바뀌거나 스택이 커지면(포인터가 바뀐다) 다시 꺼낸다
    const Proto* proto = nullptr;
    const Instruction* code = nullptr;
    const Value* K = nullptr;
    Value* R = nullptr;
    size_t pc = 0;
    auto load = [&] {
        Frame& frame = frames_.back();
        proto = frame.proto;
        code = proto->code.data();
        K = proto->constants.data();
        R = stack_.data() + frame.base;
        pc = frame.pc;
    };
    load();

    int64_t budget = budget_;
    const HostDispatch* const hostDispatch = host.DispatchData();
    const auto* const functions = module_->functions.data();
    Value* const fields = owner_.fields ? owner_.fields->data() : nullptr;
    char* const signals = owner_.signals ? owner_.signals->data() : nullptr;
    const bool* const checkAlive = (mode_ != TrackMode::Exit && mode_ != TrackMode::Defer) ? owner_.alive : nullptr;

    // 명령 해석 고리. 꺼내고(fetch) → 가르고(decode) → 한다(execute).
    // pc 는 꺼낸 직후 다음 명령을 가리킨다. 점프 거리 sBx 는 그 다음 명령에서부터 잰다
    for (;;) {
        Instruction i = code[pc++];
        // 대기 없는 고리가 호스트를 세우지 못하게 한다. 이 트랙만 오류로 멈추고 다른 트랙은 계속 돈다
        if (budget <= 0) {
            budget_ = budget;
            return Fail(pc, "한 틱의 명령 예산을 다 써서 멈췄다");
        }
        budget--;
        Op op = GetOp(i);
        int a = GetA(i);

        switch (op) {
            case Op::Move: R[a] = R[GetB(i)]; break;
            case Op::LoadK: R[a] = K[GetBx(i)]; break;
            case Op::LoadNil: R[a] = Value::Nil(); break;
            case Op::LoadBool: R[a] = Value::Bool(GetB(i) != 0); break;
            // 타입별 명령은 피연산자의 종류 표시를 보지 않는다. 타입은 컴파일러가 맞췄다(정적 타입).
            // 쓰는 값에는 종류 표시를 붙인다. Any 인자(print)와 EQ·NE 가 그것을 본다.
            // 연산 규칙(넘침, 자르기, 0 으로 나누기)은 Operations.cpp 한 곳에 있고, 컴파일러의 상수 접기도 같은 함수를 쓴다
            case Op::AddI: R[a] = Value::Int(IntAdd(R[GetB(i)].integer, R[GetC(i)].integer)); break;
            case Op::SubI: R[a] = Value::Int(IntSub(R[GetB(i)].integer, R[GetC(i)].integer)); break;
            case Op::MulI: R[a] = Value::Int(IntMul(R[GetB(i)].integer, R[GetC(i)].integer)); break;
            case Op::DivI: {
                int64_t lhs = R[GetB(i)].integer;
                int64_t rhs = R[GetC(i)].integer;
                if (rhs == 0) {
                    budget_ = budget;
                    return Fail(pc, "정수를 0으로 나눴다");
                }
                R[a] = Value::Int(lhs == std::numeric_limits<int64_t>::min() && rhs == -1 ? lhs : lhs / rhs);
                break;
            }
            case Op::ModI: {
                int64_t lhs = R[GetB(i)].integer;
                int64_t rhs = R[GetC(i)].integer;
                if (rhs == 0) {
                    budget_ = budget;
                    return Fail(pc, "정수를 0으로 나눴다");
                }
                R[a] = Value::Int(rhs == -1 ? 0 : lhs % rhs);
                break;
            }
            case Op::AddF: R[a] = Value::Float(R[GetB(i)].number + R[GetC(i)].number); break;
            case Op::SubF: R[a] = Value::Float(R[GetB(i)].number - R[GetC(i)].number); break;
            case Op::MulF: R[a] = Value::Float(R[GetB(i)].number * R[GetC(i)].number); break;
            case Op::DivF: R[a] = Value::Float(R[GetB(i)].number / R[GetC(i)].number); break;
            case Op::ModF: R[a] = Value::Float(FloatMod(R[GetB(i)].number, R[GetC(i)].number)); break;
            case Op::NegI: R[a] = Value::Int(IntNeg(R[GetB(i)].integer)); break;
            case Op::NegF: R[a] = Value::Float(-R[GetB(i)].number); break;
            case Op::Concat: {
                std::string_view lhs = strings.Get(R[GetB(i)].stringId);
                std::string_view rhs = strings.Get(R[GetC(i)].stringId);
                concatScratch_.clear();
                concatScratch_.reserve(lhs.size() + rhs.size());
                concatScratch_.append(lhs);
                concatScratch_.append(rhs);
                R[a] = Value::String(strings.InternDynamic(concatScratch_));
                break;
            }
            case Op::NegV: EvalNegV(R[GetB(i)], R[a]); break;
            case Op::MakeVec2:
                R[a] = Value::Vec2(static_cast<float>(R[GetB(i)].number), static_cast<float>(R[GetC(i)].number));
                break;
            case Op::MakeVec3: {
                int b = GetB(i);
                float x = static_cast<float>(R[b].number);
                float y = static_cast<float>(R[b + 1].number);
                float z = static_cast<float>(R[b + 2].number);
                R[a] = Value::Vec3(x, y, z);
                break;
            }
            case Op::MakeVec4: {
                int b = GetB(i);
                float x = static_cast<float>(R[b].number);
                float y = static_cast<float>(R[b + 1].number);
                float z = static_cast<float>(R[b + 2].number);
                float w = static_cast<float>(R[b + 3].number);
                R[a] = Value::Vec4(x, y, z, w);
                break;
            }
            case Op::MakeQuat: {
                int b = GetB(i);
                float x = static_cast<float>(R[b].number);
                float y = static_cast<float>(R[b + 1].number);
                float z = static_cast<float>(R[b + 2].number);
                float w = static_cast<float>(R[b + 3].number);
                R[a] = Value::Quat(x, y, z, w);
                break;
            }
            case Op::MakeColor: {
                int b = GetB(i);
                float r = static_cast<float>(R[b].number);
                float g = static_cast<float>(R[b + 1].number);
                float bl = static_cast<float>(R[b + 2].number);
                float al = static_cast<float>(R[b + 3].number);
                R[a] = Value::Color(r, g, bl, al);
                break;
            }
            case Op::GetX: {
                const Value& v = R[GetB(i)];
                float c = 0.0f;
                switch (v.type) {
                    case ValueType::Vec2: c = v.vec2.x; break;
                    case ValueType::Vec3: c = v.vec3.x; break;
                    case ValueType::Vec4: c = v.vec4.x; break;
                    case ValueType::Quat: c = v.quat.x; break;
                    case ValueType::Color: c = v.color.r; break;
                    default: break;
                }
                R[a] = Value::Float(static_cast<double>(c));
                break;
            }
            case Op::GetY: {
                const Value& v = R[GetB(i)];
                float c = 0.0f;
                switch (v.type) {
                    case ValueType::Vec2: c = v.vec2.y; break;
                    case ValueType::Vec3: c = v.vec3.y; break;
                    case ValueType::Vec4: c = v.vec4.y; break;
                    case ValueType::Quat: c = v.quat.y; break;
                    case ValueType::Color: c = v.color.g; break;
                    default: break;
                }
                R[a] = Value::Float(static_cast<double>(c));
                break;
            }
            case Op::GetZ: {
                const Value& v = R[GetB(i)];
                float c = 0.0f;
                switch (v.type) {
                    case ValueType::Vec3: c = v.vec3.z; break;
                    case ValueType::Vec4: c = v.vec4.z; break;
                    case ValueType::Quat: c = v.quat.z; break;
                    case ValueType::Color: c = v.color.b; break;
                    default: break;
                }
                R[a] = Value::Float(static_cast<double>(c));
                break;
            }
            case Op::GetW: {
                const Value& v = R[GetB(i)];
                float c = 0.0f;
                switch (v.type) {
                    case ValueType::Vec4: c = v.vec4.w; break;
                    case ValueType::Quat: c = v.quat.w; break;
                    case ValueType::Color: c = v.color.a; break;
                    default: break;
                }
                R[a] = Value::Float(static_cast<double>(c));
                break;
            }
            case Op::AddV: EvalAddV(R[GetB(i)], R[GetC(i)], R[a]); break;
            case Op::SubV: EvalSubV(R[GetB(i)], R[GetC(i)], R[a]); break;
            case Op::MulVS: EvalMulVS(R[GetB(i)], R[GetC(i)], R[a]); break;
            case Op::DivVS: EvalDivVS(R[GetB(i)], R[GetC(i)], R[a]); break;
            case Op::MulV: EvalMulV(R[GetB(i)], R[GetC(i)], R[a]); break;
            case Op::Not: R[a] = Value::Bool(!R[GetB(i)].boolean); break;
            case Op::Eq: R[a] = Value::Bool(ValuesEqual(R[GetB(i)], R[GetC(i)])); break;
            case Op::Ne: R[a] = Value::Bool(!ValuesEqual(R[GetB(i)], R[GetC(i)])); break;
            case Op::LtI: R[a] = Value::Bool(R[GetB(i)].integer < R[GetC(i)].integer); break;
            case Op::LeI: R[a] = Value::Bool(R[GetB(i)].integer <= R[GetC(i)].integer); break;
            case Op::LtF: R[a] = Value::Bool(R[GetB(i)].number < R[GetC(i)].number); break;
            case Op::LeF: R[a] = Value::Bool(R[GetB(i)].number <= R[GetC(i)].number); break;
            case Op::Jmp: pc += GetSBx(i); break;
            // 조건이 bool 인 것은 컴파일러가 보장한다(정적 타입)
            case Op::JmpF:
            case Op::JmpT:
                if (R[a].boolean == (op == Op::JmpT)) {
                    pc += GetSBx(i);
                }
                break;
            case Op::Call: {
                // 인자는 이미 R[A] 부터 놓여 있다. 그 칸을 불린 함수의 r0 으로 삼아 창을 연다. 인자를 옮기지 않는다
                if (frames_.size() >= kMaxCallDepth) {
                    budget_ = budget;
                    return Fail(pc, std::format("호출이 너무 깊다({}단을 넘는다)", kMaxCallDepth));
                }
                frames_.back().pc = pc;
                Enter(functions[GetBx(i)].get(), frames_.back().base + a);
                load();
                continue;
            }
            // int 를 float 자리(변수·인자·반환값)에 넣을 때 컴파일러가 낸다. R[B] 가 int 인 것도 컴파일러가 보장한다
            case Op::ToFloat: R[a] = Value::Float(static_cast<double>(R[GetB(i)].integer)); break;
            case Op::CallHost:
            case Op::CallHostV: {
                // 인자 개수가 고정이거나(CALLHOST) 다음 워드에 있다(CALLHOSTV). R[A] 부터 보여 주고 결과는 R[A] 에 둔다.
                // 호스트 함수는 C++ 함수라 프레임을 쌓지 않는다. 돌아오면 바로 다음 명령이다
                uint32_t hostIdx = GetBx(i);
                const HostDispatch& dispatch = hostDispatch[hostIdx];
                size_t argc = op == Op::CallHostV ? static_cast<size_t>(code[pc++]) : static_cast<size_t>(dispatch.argc);
                // 콜백이 이 인스턴스를 Despawn 하면 스케줄러가 그 자리에서 이 트랙의 defer 를 돌린다. 그 오류 스택이 이 자리를 쓴다
                frames_.back().pc = pc;
                if (!dispatch.waits) {
                    HostCall call{std::span<const Value>(R + a, argc), Value::Nil(), strings, owner_.instance,
                                  owner_.handle};
                    errorScratch_.clear();
                    budget_ = budget;
                    bool ok = dispatch.callback(call, errorScratch_);
                    budget = budget_;
                    if (!ok) {
                        std::string err = std::move(errorScratch_);
                        errorScratch_.clear();
                        return Fail(pc, std::move(err));
                    }
                    if (checkAlive && !*checkAlive) {
                        return Abandon(pc, host, strings);
                    }
                    R[a] = call.result;
                    break;
                }
                const HostFunction& function = host.At(hostIdx);
                HostWaitCall call{std::span<const Value>(R + a, argc), Value::Nil(), strings, {}, {},
                                  owner_.instance, owner_.handle};
                budget_ = budget;
                std::optional<std::string> error = function.waitCallback(call);
                budget = budget_;
                if (error) {
                    return Fail(pc, std::move(*error));
                }
                if (checkAlive && !*checkAlive) {
                    return Abandon(pc, host, strings);
                }
                // 멈추는 호스트 함수: 끝났는지 묻는 함수를 맡아 두고 멈춘다. 끝나면 스케줄러가 결과를 R[A] 에 넣고 다음 명령부터 이어 돌린다
                if (call.waitUntil) {
                    LOOM_ASSERT(mode_ == TrackMode::Normal, "멈출 수 없는 모드에서 멈추는 호스트 함수를 불렀다");
                    frames_.back().pc = pc;
                    hostWait_ = std::move(call.waitUntil);
                    hostCancel_ = std::move(call.onCancel);
                    hostWaitName_ = function.name;
                    hostResultSlot_ = frames_.back().base + a;
                    state_ = TrackState::HostWaiting;
                    budget_ = budget;
                    return state_;
                }
                R[a] = call.result;
                break;
            }
            // 새 트랙을 만드는 일은 스케줄러가 한다. 여기서는 무엇을 띄울지 남기고 돌아간다. 스케줄러는 만든 뒤 바로 이어 돌린다
            case Op::Track:
                frames_.back().pc = pc;
                spawnFunction_ = GetBx(i);
                spawnCaptured_ = a;
                state_ = TrackState::Spawning;
                budget_ = budget;
                return state_;
            // 띄운 트랙이 다 끝났는지는 스케줄러가 안다. 이미 끝났으면 스케줄러가 바로 이어 돌린다
            case Op::Join:
                frames_.back().pc = pc;
                state_ = TrackState::Joining;
                budget_ = budget;
                return state_;
            // 스크립트 인스턴스의 필드. 핸들러와 그 트랙 블록에만 나온다(컴파일러가 보장한다)
            case Op::GetF: R[a] = fields[GetB(i)]; break;
            case Op::SetF: fields[a] = R[GetB(i)]; break;
            case Op::Self: R[a] = Value::Handle(owner_.handle); break;
            case Op::IsState: R[a] = Value::Bool(owner_.state && *owner_.state == GetBx(i)); break;
            case Op::LoadElem: {
                const ConstArray& arr = module_->arrays[GetBx(i)];
                int64_t idx = R[a].integer;
                if (idx < 0 || static_cast<size_t>(idx) >= arr.elements.size()) {
                    budget_ = budget;
                    return Fail(pc, std::format("배열 범위를 벗어났다(인덱스: {}, 길이: {})", idx, arr.elements.size()));
                }
                R[a] = arr.elements[static_cast<size_t>(idx)];
                break;
            }
            case Op::CheckBounds: {
                int64_t idx = R[a].integer;
                size_t len = static_cast<size_t>(GetBx(i));
                if (idx < 0 || static_cast<size_t>(idx) >= len) {
                    budget_ = budget;
                    return Fail(pc, std::format("배열 범위를 벗어났다(인덱스: {}, 길이: {})", idx, len));
                }
                break;
            }
            // 표 참조는 Module::arrays 의 번호다. 컴파일러가 상수 배열 이름에서만 만들지만 읽은 모듈의 값은 믿지 않고 범위를 본다
            case Op::Index: {
                if (R[GetB(i)].type != ValueType::Int || R[GetC(i)].type != ValueType::Int) {
                    budget_ = budget;
                    return Fail(pc, "배열 표 참조와 인덱스는 정수여야 한다");
                }
                int64_t ref = R[GetB(i)].integer;
                if (ref < 0 || static_cast<size_t>(ref) >= module_->arrays.size()) {
                    budget_ = budget;
                    return Fail(pc, std::format("잘못된 표 참조다({})", ref));
                }
                const ConstArray& arr = module_->arrays[static_cast<size_t>(ref)];
                int64_t idx = R[GetC(i)].integer;
                if (idx < 0 || static_cast<size_t>(idx) >= arr.elements.size()) {
                    budget_ = budget;
                    return Fail(pc, std::format("배열 범위를 벗어났다(인덱스: {}, 길이: {})", idx, arr.elements.size()));
                }
                R[a] = arr.elements[static_cast<size_t>(idx)];
                break;
            }
            case Op::Len: {
                if (R[GetB(i)].type != ValueType::Int) {
                    budget_ = budget;
                    return Fail(pc, "배열 표 참조는 정수여야 한다");
                }
                int64_t ref = R[GetB(i)].integer;
                if (ref < 0 || static_cast<size_t>(ref) >= module_->arrays.size()) {
                    budget_ = budget;
                    return Fail(pc, std::format("잘못된 표 참조다({})", ref));
                }
                R[a] = Value::Int(static_cast<int64_t>(module_->arrays[static_cast<size_t>(ref)].elements.size()));
                break;
            }
            // 상태 바꾸기는 스케줄러가 한다(이 트랙을 포함해 인스턴스의 트랙을 끊고 exit → enter)
            case Op::Go:
                LOOM_ASSERT(mode_ != TrackMode::Exit && mode_ != TrackMode::Condition && mode_ != TrackMode::Defer,
                            "exit/condition/defer 에서 go 하려 한다");
                frames_.back().pc = pc;  // 끊길 때 defer 의 오류 스택이 이 자리를 쓴다
                goTarget_ = GetBx(i);
                state_ = TrackState::Going;
                budget_ = budget;
                return state_;
            case Op::Emit:
                signals[GetBx(i)] = 1;
                if (owner_.onEmit) {
                    owner_.onEmit(owner_.traceUser, owner_.instance, GetBx(i));
                }
                break;
            // 다음 명령(JMP)이 끊겼을 때 갈 곳이다. 걸고 나서 바로 한 번 본다. 참이면 몸통을 한 줄도 돌리지 않는다
            case Op::Watch: {
                size_t cutPc = pc + 1 + GetSBx(code[pc]);
                pc++;
                watches_.push_back({frames_.size(), static_cast<int>(GetBx(i)), a, cutPc, defers_.size()});
                frames_.back().pc = pc;  // 조건이 오류면 스택에 이 자리(WATCH 와 같은 자리의 JMP)가 찍힌다
                budget_ = budget;
                std::optional<bool> fired = RunCondition(watches_.back(), host, strings);
                budget = budget_;
                if (!fired) {
                    state_ = TrackState::Failed;
                    return state_;
                }
                if (checkAlive && !*checkAlive) {
                    return Abandon(pc, host, strings);
                }
                if (*fired) {
                    watches_.pop_back();
                    pc = cutPc;
                }
                break;
            }
            // UNWATCH·UNDEFER 는 이 함수에서 건 것만 푼다. 컴파일러는 늘 짝을 맞춰 내지만, 조작된 바이트코드가
            // 빈 목록을 꺼내거나 부른 쪽이 건 것을 건드리지 못하게 한다
            case Op::Unwatch:
                if (!watches_.empty() && watches_.back().depth == frames_.size()) {
                    watches_.pop_back();
                }
                break;
            case Op::Defer: defers_.push_back({frames_.size(), static_cast<int>(GetBx(i)), a}); break;
            case Op::Undefer: {
                size_t count = 0;
                while (count < static_cast<size_t>(a) && count < defers_.size() &&
                       defers_[defers_.size() - 1 - count].depth == frames_.size()) {
                    count++;
                }
                frames_.back().pc = pc;
                budget_ = budget;
                if (!RunDefers(count, pc, host, strings)) {
                    return state_;
                }
                budget = budget_;
                if (checkAlive && !*checkAlive) {
                    return Abandon(pc, host, strings);
                }
                break;
            }
            // 켜져 있으면 지나간다. 아니면 멈추고, 스케줄러가 돌 트랙을 고를 때 시그널이 켜졌는지 본다
            case Op::WaitSignal:
                if (signals[GetBx(i)]) {
                    break;
                }
                LOOM_ASSERT(mode_ == TrackMode::Normal, "멈출 수 없는 모드에서 WAITS 로 멈추려 한다");
                frames_.back().pc = pc;
                waitSignal_ = GetBx(i);
                state_ = TrackState::SignalWaiting;
                budget_ = budget;
                return state_;
            case Op::Wait: {
                // 0 이하면 멈추지 않는다(wait 0 은 바로 다음 문장). 멈출 때는 pc 를 맡겨 두고 Resume 에서 빠져나간다
                int64_t ticks = R[a].integer;
                if (ticks <= 0) {
                    break;
                }
                // update·exit 에서 멈추는 것은 컴파일러가 막는다(함수를 거치는 것도). 여기 오면 컴파일러의 버그다
                LOOM_ASSERT(mode_ == TrackMode::Normal, "멈출 수 없는 모드에서 WAIT 로 멈추려 한다");
                frames_.back().pc = pc;
                waitTicks_ = ticks;
                state_ = TrackState::Waiting;
                budget_ = budget;
                return state_;
            }
            case Op::Return: {
                // 결과는 이 함수의 r0 자리(= 부른 쪽의 CALL A)에 둔다. 부른 쪽은 거기서 결과를 읽는다
                Value result = R[a];
                // 이 함수 안에서 걸고 아직 풀지 않은 defer(블록 안의 return)를 안쪽 것부터 돌린다. 결과는 그 전에 계산했다
                size_t pending = 0;
                while (pending < defers_.size() && defers_[defers_.size() - 1 - pending].depth == frames_.size()) {
                    pending++;
                }
                if (pending > 0) {
                    frames_.back().pc = pc;
                    budget_ = budget;
                    if (!RunDefers(pending, pc, host, strings)) {
                        return state_;
                    }
                    budget = budget_;
                    if (checkAlive && !*checkAlive) {
                        return Abandon(pc, host, strings);
                    }
                    R = stack_.data() + frames_.back().base;
                }
                size_t base = frames_.back().base;
                frames_.pop_back();
                // 이 함수 안에서 걸고 아직 풀지 않은 watch(몸통 안의 return)는 함께 풀린다
                while (!watches_.empty() && watches_.back().depth > frames_.size()) {
                    watches_.pop_back();
                }
                if (frames_.empty()) {
                    result_ = result;
                    state_ = TrackState::Finished;
                    budget_ = budget;
                    return state_;
                }
                stack_[base] = result;
                load();
                continue;
            }
        }
    }
}

}  // namespace loom
