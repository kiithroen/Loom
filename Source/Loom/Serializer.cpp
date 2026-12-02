#include "Loom/Serializer.h"

#include <cstring>
#include <format>
#include <unordered_map>

namespace loom {
namespace {

constexpr uint8_t kMagic[4] = {'L', 'O', 'O', 'M'};
constexpr uint32_t kFormatVersion = 2;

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

    bool ReadBytes(void* dst, size_t size) {
        if (pos_ + size > bytes_.size()) {
            return false;
        }
        if (size > 0) {
            std::memcpy(dst, bytes_.data() + pos_, size);
        }
        pos_ += size;
        return true;
    }

    bool ReadU8(uint8_t& v) {
        if (pos_ + 1 > bytes_.size()) {
            return false;
        }
        v = bytes_[pos_++];
        return true;
    }

    bool ReadU32(uint32_t& v) {
        if (pos_ + 4 > bytes_.size()) {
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
        if (pos_ + 8 > bytes_.size()) {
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
        if (pos_ + len > bytes_.size()) {
            return false;
        }
        out.assign(reinterpret_cast<const char*>(bytes_.data() + pos_), len);
        pos_ += len;
        return true;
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
    if (!r.ReadU32(onCount)) {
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

    // hostNames
    w.WriteU32(static_cast<uint32_t>(module.hostNames.size()));
    for (const std::string& name : module.hostNames) {
        w.WriteString(name);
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
    if (!r.ReadU32(strCount)) {
        return fail("문자열 테이블을 읽을 수 없다");
    }
    std::vector<StringId> stringTable;
    stringTable.reserve(strCount);
    for (uint32_t i = 0; i < strCount; i++) {
        std::string text;
        if (!r.ReadString(text)) {
            return fail("문자열 테이블이 손상되었다");
        }
        stringTable.push_back(strings.Intern(text));
    }

    auto mod = std::make_unique<Module>();

    uint32_t hostCount = 0;
    if (!r.ReadU32(hostCount)) {
        return fail("호스트 이름 목록을 읽을 수 없다");
    }
    mod->hostNames.resize(hostCount);
    for (uint32_t i = 0; i < hostCount; i++) {
        if (!r.ReadString(mod->hostNames[i])) {
            return fail("호스트 이름이 손상되었다");
        }
    }

    uint32_t fileCount = 0;
    if (!r.ReadU32(fileCount)) {
        return fail("파일 목록을 읽을 수 없다");
    }
    mod->files.resize(fileCount);
    for (uint32_t i = 0; i < fileCount; i++) {
        if (!r.ReadString(mod->files[i])) {
            return fail("파일 이름이 손상되었다");
        }
    }

    uint32_t fnCount = 0;
    if (!r.ReadU32(fnCount)) {
        return fail("함수 목록을 읽을 수 없다");
    }
    mod->functions.reserve(fnCount);
    for (uint32_t i = 0; i < fnCount; i++) {
        auto fn = std::make_unique<Proto>();
        uint8_t kind = 0;
        if (!r.ReadString(fn->name) || !r.ReadI32(fn->numParams) || !r.ReadU8(kind) ||
            kind > static_cast<uint8_t>(ProtoKind::Condition) || !r.ReadI32(fn->script) ||
            !r.ReadI32(fn->maxRegisters)) {
            return fail("함수 헤더가 손상되었다");
        }
        fn->kind = static_cast<ProtoKind>(kind);

        uint32_t codeCount = 0;
        if (!r.ReadU32(codeCount)) {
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
        if (!r.ReadU32(constCount)) {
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
    if (!r.ReadU32(scriptCount)) {
        return fail("스크립트 목록을 읽을 수 없다");
    }
    mod->scripts.resize(scriptCount);
    for (uint32_t s = 0; s < scriptCount; s++) {
        ScriptInfo& script = mod->scripts[s];
        if (!r.ReadString(script.name) || !r.ReadI32(script.initial)) {
            return fail("스크립트 헤더가 손상되었다");
        }

        uint32_t fieldCount = 0;
        if (!r.ReadU32(fieldCount)) {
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
        if (!r.ReadU32(stateCount)) {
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
        if (!r.ReadU32(eventCount)) {
            return fail("이벤트 목록을 읽을 수 없다");
        }
        script.events.resize(eventCount);
        for (uint32_t e = 0; e < eventCount; e++) {
            if (!r.ReadString(script.events[e].name)) {
                return fail("이벤트 이름이 손상되었다");
            }
            uint32_t paramCount = 0;
            if (!r.ReadU32(paramCount)) {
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
        if (!r.ReadU32(signalCount)) {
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
    if (!r.ReadU32(arrayCount)) {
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
        if (!r.ReadU32(elemCount)) {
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
