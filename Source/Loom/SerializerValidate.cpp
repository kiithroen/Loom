// 바이트코드에서 읽은 모듈의 번호·참조·효과 검증을 맡는다. VM 은 명령을 검사 없이 돌리므로 DeserializeModule 이 여기를 거친다
#include "Loom/SerializerInternal.h"

#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace loom::detail {
namespace {

#define LOOM_OP_COUNT(name, text, format) +1
constexpr int kOpCount = 0 LOOM_OPCODES(LOOM_OP_COUNT);
#undef LOOM_OP_COUNT

bool HandlerInRange(int handler, const Module& m) {
    return handler >= -1 && handler < static_cast<int>(m.functions.size());
}

// 상태의 핸들러 칸은 그 스크립트의 핸들러 함수를 가리켜야 한다. 스케줄러는 핸들러를 그 스크립트의 인스턴스 필드로 돌리고,
// on 핸들러에는 이벤트의 인자를 r0 부터 넣는다. allowIgnore 는 상태에만 참이다. 모든 상태에 붙는 칸(ScriptInfo::any)은 ignore 를 가질 수 없다
std::optional<std::string> ValidateState(const StateInfo& state, int scriptIndex, const Module& m, bool allowIgnore) {
    const ScriptInfo& script = m.scripts[scriptIndex];
    if (!HandlerInRange(state.enter, m) || !HandlerInRange(state.exit, m) || !HandlerInRange(state.update, m)) {
        return std::format("{} 스크립트의 {} 상태가 없는 핸들러를 가리킨다", script.name, state.name);
    }
    if (state.on.size() != script.events.size()) {
        return std::format("{} 스크립트의 {} 상태의 이벤트 핸들러 수가 이벤트 수와 다르다", script.name, state.name);
    }
    for (int handler : state.on) {
        if (!HandlerInRange(handler, m) && !(allowIgnore && handler == kIgnoredHandler)) {
            return std::format("{} 스크립트의 {} 상태가 없는 이벤트 핸들러를 가리킨다", script.name, state.name);
        }
    }
    auto checkHandler = [&](int handler, size_t params) -> std::optional<std::string> {
        if (handler < 0) {
            return std::nullopt;
        }
        const Proto& fn = *m.functions[handler];
        if (fn.kind != ProtoKind::Handler || fn.script != scriptIndex) {
            return std::format("{} 스크립트의 {} 상태가 그 스크립트의 핸들러가 아닌 {} 함수를 가리킨다", script.name,
                               state.name, fn.name);
        }
        if (fn.numParams != static_cast<int>(params)) {
            return std::format("{} 스크립트의 {} 상태의 {} 핸들러가 받는 인자 수가 맞지 않는다", script.name,
                               state.name, fn.name);
        }
        return std::nullopt;
    };
    for (int handler : {state.enter, state.exit, state.update}) {
        if (auto error = checkHandler(handler, 0)) {
            return error;
        }
    }
    for (size_t e = 0; e < state.on.size(); e++) {
        if (auto error = checkHandler(state.on[e], script.events[e].params.size())) {
            return error;
        }
    }
    return std::nullopt;
}

// 멈출 수 있는 호스트 함수는 이름이 Wait 로 시작한다(Host::Add 가 지킨다). object 멤버의 이름은 앞에 "object." 가 붙는다.
// 돌리는 호스트의 이름 목록이 모듈의 것과 같은지는 CheckHost 가 보므로 이름만으로 안다
bool HostWaits(std::string_view name) {
    constexpr std::string_view kObjectPrefix = "object.";
    if (name.starts_with(kObjectPrefix)) {
        name.remove_prefix(kObjectPrefix.size());
    }
    return name.starts_with("Wait");
}

// 함수 하나의 명령이 가리키는 레지스터·상수·함수·필드·상태·시그널·배열 번호와 점프 대상이 범위 안인지,
// CALL·TRACK·WATCH·DEFER 가 부르는 함수의 종류와 스크립트가 맞는지 본다.
// VM 은 컴파일러가 만든 코드를 믿고 검사 없이 돌리므로, 바이트코드에서 읽은 함수는 여기서 걸러 낸다
std::optional<std::string> ValidateFunction(const Proto& fn, const Module& m) {
    const int regs = fn.maxRegisters;
    const int codeSize = static_cast<int>(fn.code.size());
    const ScriptInfo* script = fn.script >= 0 ? &m.scripts[fn.script] : nullptr;
    auto bad = [&](int pc, std::string_view what) {
        return std::format("{} 함수의 {} 번 명령이 잘못되었다({})", fn.name, pc, what);
    };
    auto reg = [&](int r) { return r >= 0 && r < regs; };
    // CALLHOSTV 다음 워드는 명령이 아니라 인자 수다. WATCH 다음 워드는 끊겼을 때 갈 곳의 JMP 다. 점프가 그 자리에 떨어지면 안 된다
    std::vector<bool> dataWord(static_cast<size_t>(codeSize), false);
    for (int pc = 0; pc + 1 < codeSize; pc++) {
        if ((fn.code[pc] & 0xFF) < static_cast<uint32_t>(kOpCount)) {
            Op op = GetOp(fn.code[pc]);
            if (op == Op::CallHostV) {
                dataWord[static_cast<size_t>(pc + 1)] = true;
                pc++;
            } else if (op == Op::Watch) {
                dataWord[static_cast<size_t>(pc + 1)] = true;
            }
        }
    }
    auto jumpOk = [&](int pc, int sbx) {
        int target = pc + 1 + sbx;
        return target >= 0 && target < codeSize && !dataWord[static_cast<size_t>(target)];
    };
    auto function = [&](int index) -> const Proto* {
        return index < static_cast<int>(m.functions.size()) ? m.functions[index].get() : nullptr;
    };
    // 불린 함수는 부른 트랙의 인스턴스에서 돈다. 스크립트 밖의 함수(-1)는 필드·상태·시그널을 쓰지 못하니 어디서든 불러도 되고,
    // 스크립트의 함수는 같은 스크립트에서만 불러야 그 필드·상태·시그널 번호가 인스턴스와 맞는다
    auto sameScript = [&](const Proto& callee) { return callee.script < 0 || callee.script == fn.script; };

    for (int pc = 0; pc < codeSize; pc++) {
        Instruction i = fn.code[pc];
        if ((i & 0xFF) >= static_cast<uint32_t>(kOpCount)) {
            return bad(pc, "모르는 명령");
        }
        Op op = GetOp(i);
        int a = GetA(i);
        int b = GetB(i);
        int c = GetC(i);
        int bx = GetBx(i);
        switch (op) {
            case Op::LoadNil:
            case Op::LoadBool:
            case Op::Self:
            case Op::Wait:
            case Op::Return:
                if (!reg(a)) return bad(pc, "레지스터");
                break;
            case Op::Move:
            case Op::NegI:
            case Op::NegF:
            case Op::Not:
            case Op::ToFloat:
            case Op::GetX:
            case Op::GetY:
            case Op::GetZ:
            case Op::GetW:
            case Op::NegV:
            case Op::Len:
                if (!reg(a) || !reg(b)) return bad(pc, "레지스터");
                break;
            case Op::MakeVec3:
                if (!reg(a) || !reg(b) || !reg(b + 2)) return bad(pc, "레지스터");
                break;
            case Op::MakeVec4:
            case Op::MakeQuat:
            case Op::MakeColor:
                if (!reg(a) || !reg(b) || !reg(b + 3)) return bad(pc, "레지스터");
                break;
            case Op::LoadK:
                if (!reg(a)) return bad(pc, "레지스터");
                if (bx >= static_cast<int>(fn.constants.size())) return bad(pc, "상수 번호");
                break;
            case Op::Jmp:
                if (!jumpOk(pc, GetSBx(i))) return bad(pc, "점프 대상");
                break;
            case Op::JmpF:
            case Op::JmpT:
                if (!reg(a)) return bad(pc, "레지스터");
                if (!jumpOk(pc, GetSBx(i))) return bad(pc, "점프 대상");
                break;
            case Op::Call: {
                const Proto* callee = function(bx);
                if (!callee) return bad(pc, "함수 번호");
                if (callee->kind != ProtoKind::Function) return bad(pc, "함수 종류");
                if (!sameScript(*callee)) return bad(pc, "다른 스크립트의 함수");
                if (!reg(a) || a + callee->numParams > regs) return bad(pc, "레지스터");
                break;
            }
            case Op::Track: {
                const Proto* callee = function(bx);
                if (!callee) return bad(pc, "함수 번호");
                if (callee->kind != ProtoKind::Track) return bad(pc, "함수 종류");
                if (!sameScript(*callee)) return bad(pc, "다른 스크립트의 함수");
                if (a > regs || a > callee->maxRegisters) return bad(pc, "넘기는 변수 수");
                break;
            }
            case Op::Watch: {
                const Proto* condition = function(bx);
                if (!condition) return bad(pc, "함수 번호");
                if (condition->kind != ProtoKind::Condition) return bad(pc, "함수 종류");
                if (!sameScript(*condition)) return bad(pc, "다른 스크립트의 함수");
                if (a > regs || a > condition->maxRegisters) return bad(pc, "넘기는 변수 수");
                if (pc + 1 >= codeSize || GetOp(fn.code[pc + 1]) != Op::Jmp ||
                    !jumpOk(pc + 1, GetSBx(fn.code[pc + 1]))) {
                    return bad(pc, "끊겼을 때 갈 곳");
                }
                break;
            }
            case Op::Defer: {
                const Proto* body = function(bx);
                if (!body) return bad(pc, "함수 번호");
                if (body->kind != ProtoKind::Defer) return bad(pc, "함수 종류");
                if (!sameScript(*body)) return bad(pc, "다른 스크립트의 함수");
                if (a > regs || a > body->maxRegisters) return bad(pc, "넘기는 변수 수");
                break;
            }
            case Op::Join:
            case Op::Unwatch:
            case Op::Undefer: break;
            case Op::GetF:
                if (!script || !reg(a) || b >= static_cast<int>(script->fields.size())) return bad(pc, "필드");
                break;
            case Op::SetF:
                if (!script || !reg(b) || a >= static_cast<int>(script->fields.size())) return bad(pc, "필드");
                break;
            case Op::Go:
                if (!script || bx >= static_cast<int>(script->states.size())) return bad(pc, "상태 번호");
                break;
            case Op::IsState:
                if (!script || !reg(a) || bx >= static_cast<int>(script->states.size())) return bad(pc, "상태 번호");
                break;
            case Op::Emit:
            case Op::WaitSignal:
                if (!script || bx >= static_cast<int>(script->signals.size())) return bad(pc, "시그널 번호");
                break;
            case Op::CallHost:
                if (!reg(a)) return bad(pc, "레지스터");
                if (bx >= static_cast<int>(m.hostNames.size())) return bad(pc, "호스트 함수 번호");
                break;
            case Op::CallHostV:
                if (!reg(a)) return bad(pc, "레지스터");
                if (bx >= static_cast<int>(m.hostNames.size())) return bad(pc, "호스트 함수 번호");
                if (pc + 1 >= codeSize || a + static_cast<int64_t>(fn.code[pc + 1]) > regs) {
                    return bad(pc, "인자 수");
                }
                pc++;  // 다음 워드는 인자 수다
                break;
            case Op::LoadElem:
                if (!reg(a)) return bad(pc, "레지스터");
                if (bx >= static_cast<int>(m.arrays.size())) return bad(pc, "배열 번호");
                break;
            case Op::CheckBounds:
                if (!reg(a)) return bad(pc, "레지스터");
                break;
            default:  // ABC: 결과와 두 피연산자 모두 레지스터
                if (!reg(a) || !reg(b) || !reg(c)) return bad(pc, "레지스터");
                break;
        }
    }
    // 마지막 워드가 CALLHOSTV 의 인자 수면 그 값이 RETURN 처럼 보여도 명령이 아니다
    if (codeSize == 0 || dataWord[static_cast<size_t>(codeSize - 1)] || GetOp(fn.code.back()) != Op::Return) {
        return std::format("{} 함수가 RETURN 으로 끝나지 않는다", fn.name);
    }

    // watch·defer 짝 흐름 분석: 명령 위치마다 이 함수에서 건 defer 수와 watch 중첩을 추적해
    // 갈림길에서 수가 맞는지, UNWATCH·UNDEFER 가 이 블록에서 건 것만 푸는지 본다
    struct FlowState {
        int defers = 0;
        std::vector<int> watchDefers;
        bool operator==(const FlowState&) const = default;
    };
    std::vector<std::optional<FlowState>> visited(static_cast<size_t>(codeSize));
    std::vector<int> worklist;
    auto pushState = [&](int nextPc, const FlowState& st) -> std::optional<std::string> {
        if (nextPc < 0 || nextPc >= codeSize || dataWord[static_cast<size_t>(nextPc)]) {
            return bad(nextPc, "흐름이 명령 밖으로 나간다");
        }
        if (!visited[static_cast<size_t>(nextPc)]) {
            visited[static_cast<size_t>(nextPc)] = st;
            worklist.push_back(nextPc);
        } else if (*visited[static_cast<size_t>(nextPc)] != st) {
            return bad(nextPc, "갈림길에서 watch·defer 수가 맞지 않는다");
        }
        return std::nullopt;
    };
    visited[0] = FlowState{};
    worklist.push_back(0);
    while (!worklist.empty()) {
        int pc = worklist.back();
        worklist.pop_back();
        FlowState st = *visited[static_cast<size_t>(pc)];
        Instruction i = fn.code[static_cast<size_t>(pc)];
        Op op = GetOp(i);
        int a = GetA(i);
        switch (op) {
            case Op::Defer:
                st.defers++;
                if (auto err = pushState(pc + 1, st)) return err;
                break;
            case Op::Undefer: {
                int base = st.watchDefers.empty() ? 0 : st.watchDefers.back();
                if (st.defers - a < base) {
                    return bad(pc, "이 블록에서 건 defer 보다 많이 푼다");
                }
                st.defers -= a;
                if (auto err = pushState(pc + 1, st)) return err;
                break;
            }
            case Op::Watch: {
                if (st.watchDefers.size() >= static_cast<size_t>(kMaxWatchNesting)) {
                    return bad(pc, "watch 가 너무 깊게 겹쳤다");
                }
                int cutPc = (pc + 1) + 1 + GetSBx(fn.code[static_cast<size_t>(pc + 1)]);
                if (auto err = pushState(cutPc, st)) return err;
                st.watchDefers.push_back(st.defers);
                if (auto err = pushState(pc + 2, st)) return err;
                break;
            }
            case Op::Unwatch:
                if (st.watchDefers.empty()) {
                    return bad(pc, "걸린 watch 없이 UNWATCH 했다");
                }
                if (st.defers != st.watchDefers.back()) {
                    return bad(pc, "watch 블록의 defer 가 풀리지 않은 채 UNWATCH 했다");
                }
                st.watchDefers.pop_back();
                if (auto err = pushState(pc + 1, st)) return err;
                break;
            case Op::Jmp:
                if (auto err = pushState(pc + 1 + GetSBx(i), st)) return err;
                break;
            case Op::JmpF:
            case Op::JmpT:
                if (auto err = pushState(pc + 1 + GetSBx(i), st)) return err;
                if (auto err = pushState(pc + 1, st)) return err;
                break;
            case Op::CallHostV:
                if (auto err = pushState(pc + 2, st)) return err;
                break;
            case Op::Return:
            case Op::Go:
                break;
            default:
                if (auto err = pushState(pc + 1, st)) return err;
                break;
        }
    }
    return std::nullopt;
}

// 함수마다 멈출 수 있는지(WAIT·WAITS·TRACK·JOIN·멈추는 호스트 함수)와 go 할 수 있는지를 CALL 을 따라 전이적으로 정하고,
// 멈출 수 없는 자리(update·exit 핸들러, watch 조건, defer 본문)의 함수가 그렇지 않은지 본다. exit·조건·defer 는 go 도 할 수 없다.
// 컴파일러의 InferEffects 와 같은 규칙이고, VM 은 그 자리에서 멈추거나 go 하면 컴파일러의 버그로 보고 assert 로 멈춘다.
// ValidateFunction 을 모두 통과한 뒤에 부른다(CALL 의 함수 번호가 범위 안이다)
std::optional<std::string> ValidateEffects(const Module& m) {
    const size_t count = m.functions.size();
    struct Effect {
        bool may = false;
        int via = -1;           // 부른 함수 때문에 그렇다면 그 함수. 직접 그렇다면 -1
        std::string_view what;  // 직접 그렇게 만든 명령 이름이나 호스트 함수 이름
    };
    std::vector<Effect> waits(count);
    std::vector<Effect> goes(count);
    std::vector<std::vector<int>> calls(count);
    for (size_t f = 0; f < count; f++) {
        const Proto& fn = *m.functions[f];
        for (size_t pc = 0; pc < fn.code.size(); pc++) {
            Op op = GetOp(fn.code[pc]);
            int bx = GetBx(fn.code[pc]);
            std::string_view what;
            switch (op) {
                case Op::Wait:
                case Op::WaitSignal:
                case Op::Track:
                case Op::Join: what = OpName(op); break;
                case Op::CallHost:
                case Op::CallHostV:
                    if (HostWaits(m.hostNames[bx])) {
                        what = m.hostNames[bx];
                    }
                    break;
                case Op::Go:
                    if (!goes[f].may) {
                        goes[f] = {true, -1, OpName(op)};
                    }
                    break;
                case Op::Call: calls[f].push_back(bx); break;
                default: break;
            }
            if (!what.empty() && !waits[f].may) {
                waits[f] = {true, -1, what};
            }
            if (op == Op::CallHostV) {
                pc++;  // 다음 워드는 인자 수다
            }
        }
    }
    // 성질은 거짓에서 참으로만 바뀌므로 함수 수만큼 돌기 전에 끝난다. 이미 그런 함수만 via 로 적으니 까닭의 길은 돌지 않는다
    for (bool changed = true; changed;) {
        changed = false;
        for (size_t f = 0; f < count; f++) {
            for (int callee : calls[f]) {
                if (!waits[f].may && waits[callee].may) {
                    waits[f] = {true, callee, {}};
                    changed = true;
                }
                if (!goes[f].may && goes[callee].may) {
                    goes[f] = {true, callee, {}};
                    changed = true;
                }
            }
        }
    }
    auto path = [&](const std::vector<Effect>& effects, size_t f) {
        std::string out;
        for (int at = effects[f].via; at >= 0; at = effects[at].via) {
            out += m.functions[at]->name + " → ";
            f = static_cast<size_t>(at);
        }
        return out + std::string(effects[f].what);
    };

    // 멈출 수 없는 자리와 그 이름. go 도 할 수 없는 자리는 noGo
    std::vector<std::string_view> noWait(count);
    std::vector<bool> noGo(count, false);
    for (size_t f = 0; f < count; f++) {
        if (m.functions[f]->kind == ProtoKind::Condition) {
            noWait[f] = "watch 조건";
            noGo[f] = true;
        } else if (m.functions[f]->kind == ProtoKind::Defer) {
            noWait[f] = "defer";
            noGo[f] = true;
        }
    }
    for (const ScriptInfo& script : m.scripts) {
        auto mark = [&](const StateInfo& state) {
            if (state.update >= 0) {
                noWait[state.update] = "update";
            }
            if (state.exit >= 0) {
                noWait[state.exit] = "exit";
                noGo[state.exit] = true;
            }
        };
        for (const StateInfo& state : script.states) {
            mark(state);
        }
        mark(script.any);
    }
    for (size_t f = 0; f < count; f++) {
        const std::string& name = m.functions[f]->name;
        if (!noWait[f].empty() && waits[f].may) {
            return std::format("{} 함수는 멈출 수 없는 자리({})인데 멈출 수 있다: {}", name, noWait[f], path(waits, f));
        }
        if (noGo[f] && goes[f].may) {
            return std::format("{} 함수는 go 할 수 없는 자리({})인데 go 할 수 있다: {}", name, noWait[f], path(goes, f));
        }
    }
    return std::nullopt;
}

// 맨 바깥·스크립트 const 하나. 스칼라는 값이 그 타입이고, 상수 배열은 있는 배열을 가리키며 요소 타입이 같고 값이 nil 이다
std::optional<std::string> ValidateConstant(const ConstantInfo& constant, const Module& m) {
    if (constant.array < 0) {
        if (constant.array != -1 || constant.value.type != constant.type) {
            return std::format("{} 상수의 값 타입이 상수 타입과 다르다", constant.name);
        }
        return std::nullopt;
    }
    if (static_cast<size_t>(constant.array) >= m.arrays.size() || constant.value.type != ValueType::Nil ||
        m.arrays[static_cast<size_t>(constant.array)].elementType != constant.type) {
        return std::format("{} 상수가 가리키는 상수 배열이 잘못되었다", constant.name);
    }
    return std::nullopt;
}

}  // namespace

// 읽은 모듈의 번호들이 서로 맞는지 본다. 틀리면 그 이유
std::optional<std::string> ValidateModule(const Module& m) {
    if (m.functions.empty()) {
        return "함수가 하나도 없다(main 이 있어야 한다)";
    }
    // 호스트는 0 번 함수를 인스턴스 없이 띄운다(Scheduler::Spawn)
    if (m.functions[0]->kind != ProtoKind::Function || m.functions[0]->script != -1) {
        return "0 번 함수(main)가 스크립트 밖의 일반 함수가 아니다";
    }
    for (const auto& fn : m.functions) {
        if (fn->numParams < 0 || fn->maxRegisters < fn->numParams || fn->maxRegisters > kMaxRegisters) {
            return std::format("{} 함수의 레지스터 수가 잘못되었다", fn->name);
        }
        if (fn->script < -1 || fn->script >= static_cast<int>(m.scripts.size())) {
            return std::format("{} 함수가 없는 스크립트를 가리킨다", fn->name);
        }
        for (const SourcePos& pos : fn->positions) {
            if (pos.file < -1 || pos.file >= static_cast<int>(m.files.size())) {
                return std::format("{} 함수의 소스 위치가 없는 파일을 가리킨다", fn->name);
            }
        }
    }
    for (int s = 0; s < static_cast<int>(m.scripts.size()); s++) {
        const ScriptInfo& script = m.scripts[s];
        if (script.initial < -1 || script.initial >= static_cast<int>(script.states.size()) ||
            (script.initial < 0 && !script.states.empty())) {
            return std::format("{} 스크립트의 처음 상태가 잘못되었다", script.name);
        }
        for (const FieldInfo& field : script.fields) {
            if (field.initial.type != field.type) {
                return std::format("{} 스크립트의 {} 필드 초기값 타입이 필드 타입과 다르다", script.name, field.name);
            }
        }
        for (const ConstantInfo& constant : script.constants) {
            if (auto error = ValidateConstant(constant, m)) {
                return std::format("{} 스크립트의 {}", script.name, *error);
            }
        }
        // enum 타입 이름은 params 와 같은 자리에 있고(읽을 때 같은 수로 채운다), enum 인자는 정수로 넘어온다
        for (const EventInfo& event : script.events) {
            for (size_t p = 0; p < event.params.size(); p++) {
                if (!event.paramEnums[p].empty() && event.params[p] != ValueType::Int) {
                    return std::format("{} 스크립트의 {} 이벤트의 enum 타입 인자가 int 가 아니다", script.name, event.name);
                }
            }
        }
        for (const StateInfo& state : script.states) {
            if (auto error = ValidateState(state, s, m, true)) {
                return error;
            }
        }
        // 모든 상태에 붙는 칸은 update·on 만 가진다. 스케줄러는 그 enter·exit 를 돌리지 않는다
        if (script.any.enter != -1 || script.any.exit != -1) {
            return std::format("{} 스크립트의 모든 상태에 붙는 칸이 enter·exit 를 가진다", script.name);
        }
        if (auto error = ValidateState(script.any, s, m, false)) {
            return error;
        }
    }
    for (const ConstantInfo& constant : m.constants) {
        if (auto error = ValidateConstant(constant, m)) {
            return error;
        }
    }
    for (const auto& fn : m.functions) {
        if (auto error = ValidateFunction(*fn, m)) {
            return error;
        }
    }
    return ValidateEffects(m);
}

}  // namespace loom::detail
