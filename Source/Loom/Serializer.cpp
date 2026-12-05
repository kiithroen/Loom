#include "Loom/Serializer.h"

#include <cstring>
#include <format>
#include <optional>
#include <unordered_map>
#include <vector>

namespace loom {
namespace {

constexpr uint8_t kMagic[4] = {'L', 'O', 'O', 'M'};
constexpr uint32_t kFormatVersion = 4;

class Writer {
public:
    void WriteU8(uint8_t v) { out_.push_back(v); }

    void WriteU32(uint32_t v) {
        out_.push_back(static_cast<uint8_t>(v & 0xFF));
        out_.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
        out_.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
        out_.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
    }

    void WriteI32(int32_t v) { WriteU32(static_cast<uint32_t>(v)); }

    void WriteU64(uint64_t v) {
        for (int i = 0; i < 8; i++) {
            out_.push_back(static_cast<uint8_t>((v >> (i * 8)) & 0xFF));
        }
    }

    void WriteI64(int64_t v) { WriteU64(static_cast<uint64_t>(v)); }

    void WriteF32(float v) {
        uint32_t bits = 0;
        std::memcpy(&bits, &v, sizeof(bits));
        WriteU32(bits);
    }

    void WriteF64(double v) {
        uint64_t bits = 0;
        std::memcpy(&bits, &v, sizeof(bits));
        WriteU64(bits);
    }

    void WriteBytes(const void* data, size_t size) {
        const auto* p = static_cast<const uint8_t*>(data);
        out_.insert(out_.end(), p, p + size);
    }

    void WriteString(std::string_view s) {
        WriteU32(static_cast<uint32_t>(s.size()));
        WriteBytes(s.data(), s.size());
    }

    std::vector<uint8_t> Take() { return std::move(out_); }

private:
    std::vector<uint8_t> out_;
};

class Reader {
public:
    explicit Reader(std::span<const uint8_t> bytes) : bytes_(bytes) {}

    bool HasBytes(size_t size) const { return size <= bytes_.size() - pos_; }

    bool ReadBytes(void* dst, size_t size) {
        if (!HasBytes(size)) {
            return false;
        }
        if (size > 0) {
            std::memcpy(dst, bytes_.data() + pos_, size);
        }
        pos_ += size;
        return true;
    }

    bool ReadU8(uint8_t& v) {
        if (!HasBytes(1)) {
            return false;
        }
        v = bytes_[pos_++];
        return true;
    }

    bool ReadU32(uint32_t& v) {
        if (!HasBytes(4)) {
            return false;
        }
        v = static_cast<uint32_t>(bytes_[pos_]) | (static_cast<uint32_t>(bytes_[pos_ + 1]) << 8) |
            (static_cast<uint32_t>(bytes_[pos_ + 2]) << 16) | (static_cast<uint32_t>(bytes_[pos_ + 3]) << 24);
        pos_ += 4;
        return true;
    }

    bool ReadI32(int32_t& v) {
        uint32_t u = 0;
        if (!ReadU32(u)) {
            return false;
        }
        v = static_cast<int32_t>(u);
        return true;
    }

    bool ReadU64(uint64_t& v) {
        if (!HasBytes(8)) {
            return false;
        }
        v = 0;
        for (int i = 0; i < 8; i++) {
            v |= static_cast<uint64_t>(bytes_[pos_ + i]) << (i * 8);
        }
        pos_ += 8;
        return true;
    }

    bool ReadI64(int64_t& v) {
        uint64_t u = 0;
        if (!ReadU64(u)) {
            return false;
        }
        v = static_cast<int64_t>(u);
        return true;
    }

    bool ReadF32(float& v) {
        uint32_t bits = 0;
        if (!ReadU32(bits)) {
            return false;
        }
        std::memcpy(&v, &bits, sizeof(v));
        return true;
    }

    bool ReadF64(double& v) {
        uint64_t bits = 0;
        if (!ReadU64(bits)) {
            return false;
        }
        std::memcpy(&v, &bits, sizeof(v));
        return true;
    }

    bool ReadString(std::string& out) {
        uint32_t len = 0;
        if (!ReadU32(len)) {
            return false;
        }
        if (!HasBytes(len)) {
            return false;
        }
        out.assign(reinterpret_cast<const char*>(bytes_.data() + pos_), len);
        pos_ += len;
        return true;
    }

    // 개수를 읽고, 항목 하나가 적어도 minBytes 바이트라면 남은 바이트에 다 들어가는지 본다(손상된 개수로 큰 메모리를 잡지 않게)
    bool ReadCount(uint32_t& count, size_t minBytes) {
        if (!ReadU32(count)) {
            return false;
        }
        return static_cast<uint64_t>(count) * minBytes <= bytes_.size() - pos_;
    }

    bool AtEnd() const { return pos_ == bytes_.size(); }

private:
    std::span<const uint8_t> bytes_;
    size_t pos_ = 0;
};

void WriteValue(Writer& w, const Value& v, const std::unordered_map<uint32_t, uint32_t>& stringTable) {
    w.WriteU8(static_cast<uint8_t>(v.type));
    switch (v.type) {
        case ValueType::Nil: break;
        case ValueType::Bool: w.WriteU8(v.boolean ? 1 : 0); break;
        case ValueType::Int: w.WriteI64(v.integer); break;
        case ValueType::Float: w.WriteF64(v.number); break;
        case ValueType::String: {
            auto it = stringTable.find(v.stringId.index);
            w.WriteU32(it != stringTable.end() ? it->second : 0);
            break;
        }
        case ValueType::Handle:
            w.WriteU32(v.handle.id);
            w.WriteU32(v.handle.generation);
            break;
        case ValueType::Vec2:
            w.WriteF32(v.vec2.x);
            w.WriteF32(v.vec2.y);
            break;
        case ValueType::Vec3:
            w.WriteF32(v.vec3.x);
            w.WriteF32(v.vec3.y);
            w.WriteF32(v.vec3.z);
            break;
        case ValueType::Vec4:
            w.WriteF32(v.vec4.x);
            w.WriteF32(v.vec4.y);
            w.WriteF32(v.vec4.z);
            w.WriteF32(v.vec4.w);
            break;
        case ValueType::Quat:
            w.WriteF32(v.quat.x);
            w.WriteF32(v.quat.y);
            w.WriteF32(v.quat.z);
            w.WriteF32(v.quat.w);
            break;
        case ValueType::Color:
            w.WriteF32(v.color.r);
            w.WriteF32(v.color.g);
            w.WriteF32(v.color.b);
            w.WriteF32(v.color.a);
            break;
    }
}

bool ReadValue(Reader& r, Value& v, const std::vector<StringId>& stringTable) {
    uint8_t rawType = 0;
    if (!r.ReadU8(rawType) || rawType > static_cast<uint8_t>(ValueType::Color)) {
        return false;
    }
    ValueType type = static_cast<ValueType>(rawType);
    switch (type) {
        case ValueType::Nil: v = Value::Nil(); return true;
        case ValueType::Bool: {
            uint8_t b = 0;
            if (!r.ReadU8(b)) return false;
            v = Value::Bool(b != 0);
            return true;
        }
        case ValueType::Int: {
            int64_t i = 0;
            if (!r.ReadI64(i)) return false;
            v = Value::Int(i);
            return true;
        }
        case ValueType::Float: {
            double f = 0.0;
            if (!r.ReadF64(f)) return false;
            v = Value::Float(f);
            return true;
        }
        case ValueType::String: {
            uint32_t idx = 0;
            if (!r.ReadU32(idx) || idx >= stringTable.size()) return false;
            v = Value::String(stringTable[idx]);
            return true;
        }
        case ValueType::Handle: {
            ObjectHandle h;
            if (!r.ReadU32(h.id) || !r.ReadU32(h.generation)) return false;
            v = Value::Handle(h);
            return true;
        }
        case ValueType::Vec2: {
            Vec2 vec;
            if (!r.ReadF32(vec.x) || !r.ReadF32(vec.y)) return false;
            v = Value::Vec2(vec);
            return true;
        }
        case ValueType::Vec3: {
            Vec3 vec;
            if (!r.ReadF32(vec.x) || !r.ReadF32(vec.y) || !r.ReadF32(vec.z)) return false;
            v = Value::Vec3(vec);
            return true;
        }
        case ValueType::Vec4: {
            Vec4 vec;
            if (!r.ReadF32(vec.x) || !r.ReadF32(vec.y) || !r.ReadF32(vec.z) || !r.ReadF32(vec.w)) return false;
            v = Value::Vec4(vec);
            return true;
        }
        case ValueType::Quat: {
            Quat q;
            if (!r.ReadF32(q.x) || !r.ReadF32(q.y) || !r.ReadF32(q.z) || !r.ReadF32(q.w)) return false;
            v = Value::Quat(q);
            return true;
        }
        case ValueType::Color: {
            Color c;
            if (!r.ReadF32(c.r) || !r.ReadF32(c.g) || !r.ReadF32(c.b) || !r.ReadF32(c.a)) return false;
            v = Value::Color(c);
            return true;
        }
    }
    return false;
}

void WriteStateInfo(Writer& w, const StateInfo& state) {
    w.WriteString(state.name);
    w.WriteI32(state.enter);
    w.WriteI32(state.exit);
    w.WriteI32(state.update);
    w.WriteU32(static_cast<uint32_t>(state.on.size()));
    for (int handler : state.on) {
        w.WriteI32(handler);
    }
}

bool ReadStateInfo(Reader& r, StateInfo& state) {
    if (!r.ReadString(state.name) || !r.ReadI32(state.enter) || !r.ReadI32(state.exit) || !r.ReadI32(state.update)) {
        return false;
    }
    uint32_t onCount = 0;
    if (!r.ReadCount(onCount, 4)) {
        return false;
    }
    state.on.resize(onCount);
    for (uint32_t i = 0; i < onCount; i++) {
        if (!r.ReadI32(state.on[i])) {
            return false;
        }
    }
    return true;
}

// 항목 하나의 최소 바이트 수(ReadCount 의 상한 계산)
constexpr size_t kMinString = 4;
constexpr size_t kMinValue = 1;
constexpr size_t kMinFunction = 4 + 4 + 1 + 4 + 4 + 4 + 4;  // 이름, numParams, kind, script, maxRegisters, 코드 수, 상수 수
constexpr size_t kMinInstruction = 4 + 12;                    // 명령 + 소스 위치
constexpr size_t kMinField = 4 + 1 + kMinValue;
constexpr size_t kMinState = 4 + 4 * 3 + 4;
constexpr size_t kMinEvent = 4 + 4;
constexpr size_t kMinScript = 4 + 4 + 4 + 4 + kMinState + 4 + 4;
constexpr size_t kMinArray = 4 + 1 + 4;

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
    auto check = [&](int handler, size_t params) -> std::optional<std::string> {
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
        if (auto error = check(handler, 0)) {
            return error;
        }
    }
    for (size_t e = 0; e < state.on.size(); e++) {
        if (auto error = check(state.on[e], script.events[e].params.size())) {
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
    for (const auto& fn : m.functions) {
        if (auto error = ValidateFunction(*fn, m)) {
            return error;
        }
    }
    return ValidateEffects(m);
}

}  // namespace

std::vector<uint8_t> SerializeModule(const Module& module, const StringPool& strings) {
    // 1. 모듈이 참조하는 문자열 상수 수집
    std::vector<StringId> stringIds;
    std::unordered_map<uint32_t, uint32_t> stringTable;
    auto collectString = [&](const Value& v) {
        if (v.type == ValueType::String) {
            auto [it, inserted] = stringTable.emplace(v.stringId.index, static_cast<uint32_t>(stringIds.size()));
            if (inserted) {
                stringIds.push_back(v.stringId);
            }
        }
    };
    for (const auto& fn : module.functions) {
        for (const Value& c : fn->constants) {
            collectString(c);
        }
    }
    for (const ConstArray& arr : module.arrays) {
        for (const Value& elem : arr.elements) {
            collectString(elem);
        }
    }
    for (const ScriptInfo& script : module.scripts) {
        for (const FieldInfo& field : script.fields) {
            collectString(field.initial);
        }
    }

    Writer w;
    w.WriteBytes(kMagic, sizeof(kMagic));
    w.WriteU32(kFormatVersion);

    // 문자열 테이블
    w.WriteU32(static_cast<uint32_t>(stringIds.size()));
    for (StringId id : stringIds) {
        w.WriteString(strings.Get(id));
    }

    // hostNames 와 같은 순서의 hostSignatures
    w.WriteU32(static_cast<uint32_t>(module.hostNames.size()));
    for (size_t i = 0; i < module.hostNames.size(); i++) {
        w.WriteString(module.hostNames[i]);
        w.WriteString(i < module.hostSignatures.size() ? std::string_view(module.hostSignatures[i]) : std::string_view{});
    }

    // files
    w.WriteU32(static_cast<uint32_t>(module.files.size()));
    for (const std::string& file : module.files) {
        w.WriteString(file);
    }

    // functions
    w.WriteU32(static_cast<uint32_t>(module.functions.size()));
    for (const auto& fn : module.functions) {
        w.WriteString(fn->name);
        w.WriteI32(fn->numParams);
        w.WriteU8(static_cast<uint8_t>(fn->kind));
        w.WriteI32(fn->script);
        w.WriteI32(fn->maxRegisters);

        w.WriteU32(static_cast<uint32_t>(fn->code.size()));
        for (Instruction inst : fn->code) {
            w.WriteU32(inst);
        }
        for (const SourcePos& pos : fn->positions) {
            w.WriteI32(pos.line);
            w.WriteI32(pos.column);
            w.WriteI32(pos.file);
        }
        w.WriteU32(static_cast<uint32_t>(fn->constants.size()));
        for (const Value& c : fn->constants) {
            WriteValue(w, c, stringTable);
        }
    }

    // scripts
    w.WriteU32(static_cast<uint32_t>(module.scripts.size()));
    for (const ScriptInfo& script : module.scripts) {
        w.WriteString(script.name);
        w.WriteI32(script.initial);

        w.WriteU32(static_cast<uint32_t>(script.fields.size()));
        for (const FieldInfo& field : script.fields) {
            w.WriteString(field.name);
            w.WriteU8(static_cast<uint8_t>(field.type));
            WriteValue(w, field.initial, stringTable);
        }

        w.WriteU32(static_cast<uint32_t>(script.states.size()));
        for (const StateInfo& state : script.states) {
            WriteStateInfo(w, state);
        }
        WriteStateInfo(w, script.any);

        w.WriteU32(static_cast<uint32_t>(script.events.size()));
        for (const EventInfo& ev : script.events) {
            w.WriteString(ev.name);
            w.WriteU32(static_cast<uint32_t>(ev.params.size()));
            for (ValueType pt : ev.params) {
                w.WriteU8(static_cast<uint8_t>(pt));
            }
        }

        w.WriteU32(static_cast<uint32_t>(script.signals.size()));
        for (const std::string& sig : script.signals) {
            w.WriteString(sig);
        }
    }

    w.WriteU32(static_cast<uint32_t>(module.arrays.size()));
    for (const ConstArray& arr : module.arrays) {
        w.WriteString(arr.name);
        w.WriteU8(static_cast<uint8_t>(arr.elementType));
        w.WriteU32(static_cast<uint32_t>(arr.elements.size()));
        for (const Value& elem : arr.elements) {
            WriteValue(w, elem, stringTable);
        }
    }

    return w.Take();
}

DeserializeResult DeserializeModule(std::span<const uint8_t> bytes, StringPool& strings) {
    auto fail = [](std::string msg) -> DeserializeResult { return {nullptr, std::move(msg)}; };

    Reader r(bytes);
    uint8_t magic[4]{};
    if (!r.ReadBytes(magic, sizeof(magic)) || std::memcmp(magic, kMagic, sizeof(kMagic)) != 0) {
        return fail("잘못된 바이트코드 매직 헤더다");
    }
    uint32_t version = 0;
    if (!r.ReadU32(version) || version != kFormatVersion) {
        return fail("지원하지 않는 바이트코드 버전이다");
    }

    uint32_t strCount = 0;
    if (!r.ReadCount(strCount, kMinString)) {
        return fail("문자열 테이블을 읽을 수 없다");
    }
    // 읽는 동안은 테이블 순번(1 부터)을 임시 StringId 로 쓰고, 검증을 통과한 뒤에야 풀에 인터닝해 바꿔 끼운다.
    // 거부한 입력의 문자열이 영구 문자열로 풀에 남지 않는다
    std::vector<std::string> texts;
    std::vector<StringId> stringTable;
    texts.reserve(strCount);
    stringTable.reserve(strCount);
    for (uint32_t i = 0; i < strCount; i++) {
        std::string text;
        if (!r.ReadString(text)) {
            return fail("문자열 테이블이 손상되었다");
        }
        texts.push_back(std::move(text));
        stringTable.push_back(StringId{i + 1});
    }

    auto mod = std::make_unique<Module>();

    uint32_t hostCount = 0;
    if (!r.ReadCount(hostCount, 2 * kMinString)) {
        return fail("호스트 이름 목록을 읽을 수 없다");
    }
    mod->hostNames.resize(hostCount);
    mod->hostSignatures.resize(hostCount);
    for (uint32_t i = 0; i < hostCount; i++) {
        if (!r.ReadString(mod->hostNames[i]) || !r.ReadString(mod->hostSignatures[i])) {
            return fail("호스트 이름이 손상되었다");
        }
    }

    uint32_t fileCount = 0;
    if (!r.ReadCount(fileCount, kMinString)) {
        return fail("파일 목록을 읽을 수 없다");
    }
    mod->files.resize(fileCount);
    for (uint32_t i = 0; i < fileCount; i++) {
        if (!r.ReadString(mod->files[i])) {
            return fail("파일 이름이 손상되었다");
        }
    }

    uint32_t fnCount = 0;
    if (!r.ReadCount(fnCount, kMinFunction)) {
        return fail("함수 목록을 읽을 수 없다");
    }
    mod->functions.reserve(fnCount);
    for (uint32_t i = 0; i < fnCount; i++) {
        auto fn = std::make_unique<Proto>();
        uint8_t kind = 0;
        if (!r.ReadString(fn->name) || !r.ReadI32(fn->numParams) || !r.ReadU8(kind) ||
            kind > static_cast<uint8_t>(ProtoKind::Defer) || !r.ReadI32(fn->script) ||
            !r.ReadI32(fn->maxRegisters)) {
            return fail("함수 헤더가 손상되었다");
        }
        fn->kind = static_cast<ProtoKind>(kind);

        uint32_t codeCount = 0;
        if (!r.ReadCount(codeCount, kMinInstruction)) {
            return fail("함수 코드 길이를 읽을 수 없다");
        }
        fn->code.resize(codeCount);
        for (uint32_t c = 0; c < codeCount; c++) {
            if (!r.ReadU32(fn->code[c])) {
                return fail("함수 코드가 손상되었다");
            }
        }
        fn->positions.resize(codeCount);
        for (uint32_t c = 0; c < codeCount; c++) {
            if (!r.ReadI32(fn->positions[c].line) || !r.ReadI32(fn->positions[c].column) ||
                !r.ReadI32(fn->positions[c].file)) {
                return fail("소스 위치 테이블이 손상되었다");
            }
        }

        uint32_t constCount = 0;
        if (!r.ReadCount(constCount, kMinValue)) {
            return fail("상수 테이블을 읽을 수 없다");
        }
        fn->constants.resize(constCount);
        for (uint32_t k = 0; k < constCount; k++) {
            if (!ReadValue(r, fn->constants[k], stringTable)) {
                return fail("상수 값이 손상되었다");
            }
        }
        mod->functions.push_back(std::move(fn));
    }

    uint32_t scriptCount = 0;
    if (!r.ReadCount(scriptCount, kMinScript)) {
        return fail("스크립트 목록을 읽을 수 없다");
    }
    mod->scripts.resize(scriptCount);
    for (uint32_t s = 0; s < scriptCount; s++) {
        ScriptInfo& script = mod->scripts[s];
        if (!r.ReadString(script.name) || !r.ReadI32(script.initial)) {
            return fail("스크립트 헤더가 손상되었다");
        }

        uint32_t fieldCount = 0;
        if (!r.ReadCount(fieldCount, kMinField)) {
            return fail("필드 목록을 읽을 수 없다");
        }
        script.fields.resize(fieldCount);
        for (uint32_t f = 0; f < fieldCount; f++) {
            uint8_t ftype = 0;
            if (!r.ReadString(script.fields[f].name) || !r.ReadU8(ftype) ||
                ftype > static_cast<uint8_t>(ValueType::Color) ||
                !ReadValue(r, script.fields[f].initial, stringTable)) {
                return fail("필드 정보가 손상되었다");
            }
            script.fields[f].type = static_cast<ValueType>(ftype);
        }

        uint32_t stateCount = 0;
        if (!r.ReadCount(stateCount, kMinState)) {
            return fail("상태 목록을 읽을 수 없다");
        }
        script.states.resize(stateCount);
        for (uint32_t st = 0; st < stateCount; st++) {
            if (!ReadStateInfo(r, script.states[st])) {
                return fail("상태 정보가 손상되었다");
            }
        }
        if (!ReadStateInfo(r, script.any)) {
            return fail("공통 핸들러 정보가 손상되었다");
        }

        uint32_t eventCount = 0;
        if (!r.ReadCount(eventCount, kMinEvent)) {
            return fail("이벤트 목록을 읽을 수 없다");
        }
        script.events.resize(eventCount);
        for (uint32_t e = 0; e < eventCount; e++) {
            if (!r.ReadString(script.events[e].name)) {
                return fail("이벤트 이름이 손상되었다");
            }
            uint32_t paramCount = 0;
            if (!r.ReadCount(paramCount, 1)) {
                return fail("이벤트 인자 목록을 읽을 수 없다");
            }
            script.events[e].params.resize(paramCount);
            for (uint32_t p = 0; p < paramCount; p++) {
                uint8_t pt = 0;
                if (!r.ReadU8(pt) || pt > static_cast<uint8_t>(ValueType::Color)) {
                    return fail("이벤트 인자 타입이 손상되었다");
                }
                script.events[e].params[p] = static_cast<ValueType>(pt);
            }
        }

        uint32_t signalCount = 0;
        if (!r.ReadCount(signalCount, kMinString)) {
            return fail("시그널 목록을 읽을 수 없다");
        }
        script.signals.resize(signalCount);
        for (uint32_t sig = 0; sig < signalCount; sig++) {
            if (!r.ReadString(script.signals[sig])) {
                return fail("시그널 이름이 손상되었다");
            }
        }
    }

    uint32_t arrayCount = 0;
    if (!r.ReadCount(arrayCount, kMinArray)) {
        return fail("상수 배열 목록을 읽을 수 없다");
    }
    mod->arrays.resize(arrayCount);
    for (uint32_t a = 0; a < arrayCount; a++) {
        ConstArray& arr = mod->arrays[a];
        if (!r.ReadString(arr.name)) {
            return fail("상수 배열 이름이 손상되었다");
        }
        uint8_t et = 0;
        if (!r.ReadU8(et) || et > static_cast<uint8_t>(ValueType::Color)) {
            return fail("상수 배열 요소 타입이 손상되었다");
        }
        arr.elementType = static_cast<ValueType>(et);
        uint32_t elemCount = 0;
        if (!r.ReadCount(elemCount, kMinValue)) {
            return fail("상수 배열 길이를 읽을 수 없다");
        }
        arr.elements.resize(elemCount);
        for (uint32_t e = 0; e < elemCount; e++) {
            if (!ReadValue(r, arr.elements[e], stringTable) || arr.elements[e].type != arr.elementType) {
                return fail("상수 배열 요소가 손상되었다");
            }
        }
    }

    if (!r.AtEnd()) {
        return fail("바이트코드 끝에 알 수 없는 데이터가 남았다");
    }
    if (std::optional<std::string> error = ValidateModule(*mod)) {
        return fail(std::move(*error));
    }
    // 문자열 값은 상수, 필드 초기값, 상수 배열 원소에만 있다(SerializeModule 이 모으는 곳과 같다)
    std::vector<StringId> interned;
    interned.reserve(texts.size());
    for (const std::string& text : texts) {
        interned.push_back(strings.Intern(text));
    }
    auto remap = [&interned](Value& v) {
        if (v.type == ValueType::String) {
            v.stringId = interned[v.stringId.index - 1];
        }
    };
    for (auto& fn : mod->functions) {
        for (Value& constant : fn->constants) {
            remap(constant);
        }
    }
    for (ScriptInfo& script : mod->scripts) {
        for (FieldInfo& field : script.fields) {
            remap(field.initial);
        }
    }
    for (ConstArray& array : mod->arrays) {
        for (Value& element : array.elements) {
            remap(element);
        }
    }
    return {std::move(mod), {}};
}

std::string EmitBytecodeHeader(std::span<const uint8_t> bytes, std::string_view symbolName,
                               std::string_view namespaceName) {
    std::string out;
    out += "#pragma once\n\n#include <cstddef>\n#include <cstdint>\n\n";
    if (!namespaceName.empty()) {
        out += std::format("namespace {} {{\n\n", namespaceName);
    }
    if (bytes.empty()) {
        out += std::format("inline constexpr uint8_t {}[1] = {{ 0x00 }};\n", symbolName);
        out += std::format("inline constexpr size_t {}Size = 0;\n", symbolName);
    } else {
        out += std::format("inline constexpr uint8_t {}[] = {{\n", symbolName);
        for (size_t i = 0; i < bytes.size(); i++) {
            if (i % 16 == 0) {
                out += "   ";
            }
            out += std::format(" 0x{:02X}", bytes[i]);
            if (i + 1 < bytes.size()) {
                out += ",";
            }
            if (i % 16 == 15 || i + 1 == bytes.size()) {
                out += "\n";
            }
        }
        out += "};\n";
        out += std::format("inline constexpr size_t {}Size = {};\n", symbolName, bytes.size());
    }
    if (!namespaceName.empty()) {
        out += std::format("\n}}  // namespace {}\n", namespaceName);
    }
    return out;
}

}  // namespace loom
