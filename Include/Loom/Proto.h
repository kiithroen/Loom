#pragma once

#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "Loom/Opcode.h"
#include "Loom/Value.h"

namespace loom {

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
    std::string name;
    ValueType type;
    Value initial;
};

// 호스트가 넣는 값(스폰 필드 초기값, SetField)의 타입을 field 타입의 필드가 받는지. 같은 타입이거나 int -> float, nil -> handle 이면 받는다
inline bool FieldAcceptsType(ValueType field, ValueType value) {
    return value == field || (field == ValueType::Float && value == ValueType::Int) ||
           (field == ValueType::Handle && value == ValueType::Nil);
}

// 스크립트가 받는 이벤트 하나. 모든 상태에서 인자가 같다
struct EventInfo {
    std::string name;
    std::vector<ValueType> params;
};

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
    std::vector<std::string> signals;  // 선언한 순서. EMIT·WAITS 가 번호로 가리킨다
    int initial = -1;  // 처음 상태. 상태가 없으면 -1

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
    std::vector<ConstArray> arrays;    // 상수 배열 목록(LOADELEM 이 번호로 가리킨다)

    int FindScript(std::string_view target) const {
        for (size_t i = 0; i < scripts.size(); i++) {
            if (scripts[i].name == target) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }
};

}  // namespace loom
