// 모듈 바이트코드 쓰기·읽기(SerializeModule·DeserializeModule)와 C++ 헤더 내보내기를 맡는다. 읽은 모듈의 검증은 SerializerValidate.cpp 다
#include "Loom/Serializer.h"
#include "Loom/SerializerInternal.h"

#include <cstring>
#include <format>
#include <optional>
#include <unordered_map>
#include <vector>

namespace loom {
namespace {

constexpr uint8_t kMagic[4] = {'L', 'O', 'O', 'M'};
constexpr uint32_t kFormatVersion = 6;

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
constexpr size_t kMinScript = 4 + 4 + 4 + 4 + kMinState + 4 + 4 + 4;
constexpr size_t kMinArray = 4 + 1 + 4;
constexpr size_t kMinConstant = 4 + 1 + kMinValue + 4;  // 이름, 타입, 값, 배열 번호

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
        for (const ConstantInfo& constant : script.constants) {
            collectString(constant.value);
        }
    }
    for (const ConstantInfo& constant : module.constants) {
        collectString(constant.value);
    }

    Writer w;
    auto writeConstants = [&](const std::vector<ConstantInfo>& constants) {
        w.WriteU32(static_cast<uint32_t>(constants.size()));
        for (const ConstantInfo& constant : constants) {
            w.WriteString(constant.name);
            w.WriteU8(static_cast<uint8_t>(constant.type));
            WriteValue(w, constant.value, stringTable);
            w.WriteI32(constant.array);
        }
    };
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
            // 인자마다 타입과 enum 타입 이름(없으면 빈 문자열)
            w.WriteU32(static_cast<uint32_t>(ev.params.size()));
            for (size_t p = 0; p < ev.params.size(); p++) {
                w.WriteU8(static_cast<uint8_t>(ev.params[p]));
                w.WriteString(p < ev.paramEnums.size() ? ev.paramEnums[p] : std::string());
            }
        }

        w.WriteU32(static_cast<uint32_t>(script.signals.size()));
        for (const std::string& sig : script.signals) {
            w.WriteString(sig);
        }
        writeConstants(script.constants);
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
    writeConstants(module.constants);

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
    // 맨 바깥·스크립트 const 목록. 타입·배열 번호가 맞는지는 ValidateModule 이 본다
    auto readConstants = [&](std::vector<ConstantInfo>& constants) {
        uint32_t count = 0;
        if (!r.ReadCount(count, kMinConstant)) {
            return false;
        }
        constants.resize(count);
        for (ConstantInfo& constant : constants) {
            uint8_t type = 0;
            if (!r.ReadString(constant.name) || !r.ReadU8(type) || type > static_cast<uint8_t>(ValueType::Color) ||
                !ReadValue(r, constant.value, stringTable) || !r.ReadI32(constant.array)) {
                return false;
            }
            constant.type = static_cast<ValueType>(type);
        }
        return true;
    };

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
            if (!r.ReadCount(paramCount, 1 + kMinString)) {
                return fail("이벤트 인자 목록을 읽을 수 없다");
            }
            script.events[e].params.resize(paramCount);
            script.events[e].paramEnums.resize(paramCount);
            for (uint32_t p = 0; p < paramCount; p++) {
                uint8_t pt = 0;
                if (!r.ReadU8(pt) || pt > static_cast<uint8_t>(ValueType::Color)) {
                    return fail("이벤트 인자 타입이 손상되었다");
                }
                script.events[e].params[p] = static_cast<ValueType>(pt);
                if (!r.ReadString(script.events[e].paramEnums[p])) {
                    return fail("이벤트 인자의 enum 타입이 손상되었다");
                }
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
        if (!readConstants(script.constants)) {
            return fail("스크립트 상수가 손상되었다");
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
    if (!readConstants(mod->constants)) {
        return fail("상수 목록이 손상되었다");
    }

    if (!r.AtEnd()) {
        return fail("바이트코드 끝에 알 수 없는 데이터가 남았다");
    }
    if (std::optional<std::string> error = detail::ValidateModule(*mod)) {
        return fail(std::move(*error));
    }
    // 문자열 값은 상수, 필드 초기값, 상수 배열 원소, 맨 바깥·스크립트 const 에만 있다(SerializeModule 이 모으는 곳과 같다)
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
        for (ConstantInfo& constant : script.constants) {
            remap(constant.value);
        }
    }
    for (ConstantInfo& constant : mod->constants) {
        remap(constant.value);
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
