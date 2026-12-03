#include "Loom/Host.h"

#include "Loom/Opcode.h"

namespace loom {

int Host::Add(HostFunction function, std::string* error) {
    auto fail = [&](std::string msg) -> int {
        if (error) {
            *error = std::move(msg);
        }
        return -1;
    };
    if (functions_.size() >= kMaxHostFunctions) {
        return fail("호스트 함수는 65536 개까지다");
    }
    if (function.objectMember && (function.params.empty() || function.params[0] != HostType::Object)) {
        return fail("object 멤버는 첫 인자가 Object 여야 한다: " + function.name);
    }
    if (function.variadic && (function.objectMember ? function.params.size() < 2 : function.params.empty())) {
        return fail("가변 인자 함수는 반복할 인자 타입이 있어야 한다: " + function.name);
    }
    if (function.returns == HostType::Any) {
        return fail("호스트 함수는 아무 값(Any)을 돌려줄 수 없다: " + function.name);
    }
    // 멈출 수 있는 함수는 이름으로 드러낸다. 스크립트를 읽는 사람이 어디서 트랙이 멈추는지 알 수 있게
    bool waitName = function.name.starts_with("Wait");
    if (function.waits && !waitName) {
        return fail("멈출 수 있는 호스트 함수는 이름이 Wait 로 시작해야 한다: " + function.name);
    }
    if (!function.waits && waitName) {
        return fail("Wait 로 시작하는 호스트 함수는 멈출 수 있어야 한다(waits): " + function.name);
    }
    if (function.property) {
        bool validParams = function.objectMember ? (function.params.size() == 1) : function.params.empty();
        if (!validParams || function.variadic || !function.returns || function.waits) {
            return fail("속성은 인자 없이 값을 돌려주고 멈추지 않아야 한다: " + function.name);
        }
    }
    if (function.objectMember ? FindObjectMember(function.name) : Find(function.name)) {
        return fail("같은 이름의 호스트 함수가 이미 있다: " + function.name);
    }
    if (!function.objectMember && FindEnum(function.name)) {
        return fail("같은 이름의 호스트 enum 이 이미 있다: " + function.name);
    }
    functions_.push_back(std::move(function));
    return static_cast<int>(functions_.size() - 1);
}

const HostFunction* Host::Find(std::string_view name) const {
    int index = IndexOf(name);
    return index < 0 ? nullptr : &functions_[index];
}

int Host::IndexOf(std::string_view name) const {
    for (size_t i = 0; i < functions_.size(); i++) {
        if (!functions_[i].objectMember && functions_[i].name == name) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

const HostFunction* Host::FindObjectMember(std::string_view name) const {
    int index = IndexOfObjectMember(name);
    return index < 0 ? nullptr : &functions_[index];
}

int Host::IndexOfObjectMember(std::string_view name) const {
    for (size_t i = 0; i < functions_.size(); i++) {
        if (functions_[i].objectMember && functions_[i].name == name) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

std::string Host::DisplayName(int index) const {
    const HostFunction& fn = functions_[index];
    return fn.objectMember ? "object." + fn.name : fn.name;
}

bool Host::AddEnum(HostEnum def, std::string* error) {
    auto fail = [&](std::string msg) -> bool {
        if (error) {
            *error = std::move(msg);
        }
        return false;
    };
    if (def.name.empty()) {
        return fail("호스트 enum 이름이 비어 있다");
    }
    if (def.members.empty()) {
        return fail("호스트 enum 멤버가 비어 있다: " + def.name);
    }
    if (Find(def.name)) {
        return fail("같은 이름의 호스트 함수가 이미 있다: " + def.name);
    }
    if (FindEnum(def.name)) {
        return fail("같은 이름의 호스트 enum 이 이미 있다: " + def.name);
    }
    for (size_t i = 0; i < def.members.size(); i++) {
        if (def.members[i].first.empty()) {
            return fail("호스트 enum 멤버 이름이 비어 있다: " + def.name);
        }
        for (size_t j = 0; j < i; j++) {
            if (def.members[j].first == def.members[i].first) {
                return fail("중복된 호스트 enum 멤버다: " + def.name + "." + def.members[i].first);
            }
        }
    }
    enums_.push_back(std::move(def));
    return true;
}

bool Host::Enum(std::string name, std::initializer_list<HostEnumMember> members, std::string* error) {
    HostEnum def;
    def.name = std::move(name);
    def.members.reserve(members.size());
    for (const HostEnumMember& m : members) {
        def.members.emplace_back(std::string(m.name), m.value);
    }
    return AddEnum(std::move(def), error);
}

const HostEnum* Host::FindEnum(std::string_view name) const {
    for (const HostEnum& e : enums_) {
        if (e.name == name) {
            return &e;
        }
    }
    return nullptr;
}

const char* HostTypeName(HostType type) {
    switch (type) {
        case HostType::Bool: return "bool";
        case HostType::Int: return "int";
        case HostType::Float: return "float";
        case HostType::String: return "string";
        case HostType::Object: return "object";
        case HostType::Vec2: return "vec2";
        case HostType::Vec3: return "vec3";
        case HostType::Vec4: return "vec4";
        case HostType::Quat: return "quat";
        case HostType::Color: return "color";
        case HostType::Any: return "아무 값";
    }
    return "?";
}

}  // namespace loom
