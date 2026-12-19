#pragma once

#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "Loom/Opcode.h"
#include "Loom/Value.h"

namespace loom {

// private 선언의 내부 이름 접두사. 맨 바깥 private 는 "__private#<파일 번호>#<이름>" 이라 파일이 달라도 겹치지 않는다.
// private 스크립트 멤버는 "__private#<선언한 스크립트>#<이름>"(PrivateMemberName)이라 조상·자손의 같은 이름과 겹치지 않는다
inline constexpr std::string_view kPrivateSymbolPrefix = "__private#";

// private 스크립트 멤버의 내부 이름. owner 는 멤버를 선언한 스크립트의 표시 이름(네임스페이스 스크립트는 "Ns.이름")이라
// 파일 순서가 바뀌어도 같다. 호스트가 소스에 쓴 이름으로 찾는 FindField·FindConstant 에는 걸리지 않는다
inline std::string PrivateMemberName(std::string_view owner, std::string_view name) {
    std::string out;
    out.reserve(kPrivateSymbolPrefix.size() + owner.size() + 1 + name.size());
    out.append(kPrivateSymbolPrefix);
    out.append(owner);
    out.push_back('#');
    out.append(name);
    return out;
}

// 오류·호출 스택에 보일 이름. 내부 이름에서 private 접두사("__private#<파일 번호 또는 선언한 스크립트>#")를 지운다.
// 함수·트랙 블록 이름처럼 다른 이름을 감싼 경우도 있어 이름 안의 모든 접두사를 지운다
inline std::string DisplaySymbolName(std::string_view name) {
    auto keyChar = [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' || c == '.' ||
               c == '-';  // 파일 없이 컴파일한 원문(CompileSource)의 파일 번호는 -1 이다
    };
    std::string out;
    out.reserve(name.size());
    size_t pos = 0;
    while (pos < name.size()) {
        const size_t at = name.find(kPrivateSymbolPrefix, pos);
        if (at == std::string_view::npos) {
            out.append(name.substr(pos));
            break;
        }
        out.append(name.substr(pos, at - pos));
        size_t cur = at + kPrivateSymbolPrefix.size();
        while (cur < name.size() && keyChar(name[cur])) {
            cur++;
        }
        if (cur < name.size() && name[cur] == '#') {
            pos = cur + 1;
        } else {
            out.append(name.substr(at, cur - at));
            pos = cur;
        }
    }
    return out;
}

// 스크립트 멤버 하나(시그널·필드)의 표시 이름. private 멤버면 내부 이름의 접두사를 뺀 꼬리를 가리킨다(복사하지 않는다)
inline std::string_view MemberDisplayName(std::string_view name) {
    if (name.starts_with(kPrivateSymbolPrefix)) {
        const size_t sep = name.find('#', kPrivateSymbolPrefix.size());
        if (sep != std::string_view::npos) {
            return name.substr(sep + 1);
        }
    }
    return name;
}

struct SourcePos {
    int line;
    int column;
    int file = -1;
};

enum class ProtoKind {
    Function,  // main 과 선언한 함수
    Track,     // track 블록(TRACK 이 띄운다)
    Handler,   // 스크립트 상태의 핸들러(enter, exit, update, on 이벤트)
    Condition, // watch 의 조건. 건 함수의 지역 변수를 받아 bool 을 돌려준다
    Defer,     // defer 의 본문. 건 함수의 지역 변수를 받아 읽기만 한다
};

// 컴파일된 함수 하나. 이름은 Lua 의 함수 원형(prototype)에서 왔다
struct Proto {
    std::string name;                  // 맨 바깥 문장들은 "main"
    int numParams = 0;                 // 인자는 r0 부터 차례로 들어온다. 트랙 블록이면 받은 바깥 변수의 수
    ProtoKind kind = ProtoKind::Function;
    int script = -1;                   // 핸들러와 그 안의 트랙 블록이 속한 스크립트(Module::scripts 의 번호). GETF·SETF·GO 가 그 스크립트를 쓴다
    std::vector<Instruction> code;
    std::vector<SourcePos> positions;  // code 와 같은 길이. 명령마다 소스 자리(오류·디스어셈블)
    std::vector<Value> constants;      // LOADK 가 번호로 가리키는 상수
    int maxRegisters = 0;              // 이 함수가 쓰는 레지스터 수. VM 이 호출할 때 값 스택에 이만큼 마련한다
};

// 스크립트의 필드 하나. 인스턴스를 만들 때 initial 로 채운다
struct FieldInfo {
    std::string name;  // private 필드는 내부 이름(PrivateMemberName)이라 FindField 가 소스의 이름으로 찾지 못한다
    ValueType type;
    Value initial;
};

// 호스트가 넣는 값(스폰 필드 초기값, SetField)의 타입을 field 타입의 필드가 받는지. 같은 타입이거나 int -> float, nil -> handle 이면 받는다
inline bool FieldAcceptsType(ValueType field, ValueType value) {
    return value == field || (field == ValueType::Float && value == ValueType::Int) ||
           (field == ValueType::Handle && value == ValueType::Nil);
}

// 스크립트가 받는 이벤트 하나. 모든 상태(상속한 핸들러 포함)에서 인자의 타입과 enum 타입이 같다
struct EventInfo {
    std::string name;
    std::vector<ValueType> params;
    // params 와 같은 자리의 enum 타입 이름. enum 이 아닌 인자는 빈 문자열이고, enum 인자의 params 는 Int 다.
    // 이름은 컴파일러의 모듈 안 이름이다: 호스트 enum 은 등록 이름, 네임스페이스 enum 은 "Ns.이름",
    // private enum 은 "__private#<파일 번호>#이름"(DisplaySymbolName 으로 표시 이름). 호스트 enum 이름과는 그 enum 일 때만 같다
    std::vector<std::string> paramEnums;
};

// 모듈에 남긴 const 하나(맨 바깥·스크립트). 컴파일러는 쓰인 자리에 값을 인라인하고, 이것은 호스트·테스트가 이름으로 읽는 사본이다.
// 스칼라 상수는 value 에 값이 있고 array 가 -1 이다(enum 은 int, 초 리터럴은 틱 수 int). 스칼라 요소의 상수 배열은 array 가
// Module::arrays 의 번호이고 type 이 요소 타입, value 는 nil 이다. 레코드 상수·레코드 배열은 남기지 않는다(행 번호는 모듈 밖에서 뜻이 없다).
// private 상수(맨 바깥·스크립트 멤버)는 CompileOptions::exportPrivateConstants 일 때만 내부 이름으로 남긴다
struct ConstantInfo {
    std::string name;
    ValueType type = ValueType::Nil;
    Value value;
    int array = -1;
};

inline const ConstantInfo* FindConstantIn(const std::vector<ConstantInfo>& constants, std::string_view target) {
    for (const ConstantInfo& constant : constants) {
        if (constant.name == target) {
            return &constant;
        }
    }
    return nullptr;
}

// on 핸들러 칸의 값. 상태가 ignore 로 막은 이벤트다. 스크립트 바로 아래의 on 으로 넘기지 않고 버린다
inline constexpr int kIgnoredHandler = -2;

// 스크립트의 상태 하나. 핸들러는 Module::functions 의 번호이고, 없으면 -1
struct StateInfo {
    std::string name;
    int enter = -1;
    int exit = -1;
    int update = -1;
    std::vector<int> on;  // ScriptInfo::events 의 번호마다 on 핸들러. 이 상태가 받지 않는 이벤트는 -1, ignore 로 막은 이벤트는 kIgnoredHandler
};

// 스크립트 하나. 호스트가 게임 오브젝트마다 인스턴스를 만든다(Scheduler::SpawnScript)
struct ScriptInfo {
    std::string name;
    std::vector<FieldInfo> fields;
    std::vector<StateInfo> states;
    StateInfo any;  // 스크립트 바로 아래의 update·on 핸들러. 모든 상태에 붙는다(enter·exit 는 늘 -1)
    std::vector<EventInfo> events;  // 어느 상태든 on 핸들러를 둔 이벤트(처음 나온 순서)
    std::vector<std::string> signals;  // 선언한 순서. EMIT·WAITS 가 번호로 가리킨다. private 시그널은 내부 이름이다
    std::vector<ConstantInfo> constants;  // 스크립트 const(상속을 펼쳐 조상 것 포함). 스칼라 다음에 배열, 각각 조상 것이 앞이다
    int initial = -1;  // 처음 상태. 상태가 없으면 -1

    // 이름으로 찾은 스크립트 상수. 없으면 nullptr
    const ConstantInfo* FindConstant(std::string_view target) const { return FindConstantIn(constants, target); }

    // 이름으로 찾은 이벤트(on 핸들러를 둔 것). 없으면 nullptr. 호스트가 핸들러의 인자 타입·enum 타입을 자기 이벤트 목록과 맞출 때 쓴다
    const EventInfo* FindEvent(std::string_view target) const {
        for (const EventInfo& event : events) {
            if (event.name == target) {
                return &event;
            }
        }
        return nullptr;
    }
    int FindState(std::string_view target) const {
        for (size_t i = 0; i < states.size(); i++) {
            if (states[i].name == target) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }
    int FindField(std::string_view target) const {
        for (size_t i = 0; i < fields.size(); i++) {
            if (fields[i].name == target) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }
};

// 컴파일 타임 상수 배열
struct ConstArray {
    std::string name;
    ValueType elementType = ValueType::Int;
    std::vector<Value> elements;
};

// 컴파일한 프로그램 하나. 0 번이 맨 바깥 문장들(main)이고, 1 번부터 선언한 순서대로 함수, 그 뒤가 트랙 블록이다.
// CALL·TRACK 이 번호로 가리킨다
struct Module {
    std::vector<std::unique_ptr<Proto>> functions;
    // 컴파일할 때 쓴 호스트의 함수 이름. CALLHOST 가 번호로 가리킨다. 디스어셈블이 이름을 보이고,
    // VM 은 돌리는 호스트가 컴파일한 호스트와 같은지 이것으로 맞춰 본다
    std::vector<std::string> hostNames;
    // 같은 순서의 호스트 함수 시그니처(Host::Signature). 이름이 같아도 인자·반환 타입이 다르면 VM 이 값을 잘못 읽으므로 함께 맞춰 본다
    std::vector<std::string> hostSignatures;
    std::vector<ScriptInfo> scripts;  // 선언한 순서
    std::vector<std::string> files;    // 다중 파일 컴파일 시 입력 파일 이름(단일 파일은 비어 있음)
    std::vector<ConstArray> arrays;    // 상수 배열 목록(LOADELEM 이 번호로, 표 참조가 값으로 가리킨다)
    std::vector<ConstantInfo> constants;  // 맨 바깥 const(선언 순서). 언어 내장 TickRate 는 넣지 않는다

    int FindScript(std::string_view target) const {
        for (size_t i = 0; i < scripts.size(); i++) {
            if (scripts[i].name == target) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    // 이름으로 찾은 맨 바깥 상수. 없으면 nullptr. 스크립트 상수는 ScriptInfo::FindConstant 로 찾는다
    const ConstantInfo* FindConstant(std::string_view target) const { return FindConstantIn(constants, target); }

    // 상수 배열 constant 의 요소. 배열이 아니면(또는 번호가 범위 밖이면) nullptr
    const ConstArray* ArrayOf(const ConstantInfo& constant) const {
        if (constant.array < 0 || static_cast<size_t>(constant.array) >= arrays.size()) {
            return nullptr;
        }
        return &arrays[static_cast<size_t>(constant.array)];
    }
};

}  // namespace loom
