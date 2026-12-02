#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Loom/Opcode.h"
#include "Loom/Value.h"

namespace loom {

struct SourcePos {
    int line;
    int column;
};

// 컴파일된 함수 하나. 이름은 Lua 의 함수 원형(prototype)에서 왔다
struct Proto {
    std::string name;                  // 맨 바깥 문장들은 "main"
    int numParams = 0;                 // 인자는 r0 부터 차례로 들어온다. 트랙 블록이면 받은 바깥 변수의 수
    bool track = false;                // 트랙 블록인가(TRACK 이 띄운다)
    std::vector<Instruction> code;
    std::vector<SourcePos> positions;  // code 와 같은 길이. 명령마다 소스 자리(오류·디스어셈블)
    std::vector<Value> constants;      // LOADK 가 번호로 가리키는 상수
    int maxRegisters = 0;              // 이 함수가 쓰는 레지스터 수. VM 이 호출할 때 값 스택에 이만큼 마련한다
};

// 컴파일한 프로그램 하나. 0 번이 맨 바깥 문장들(main)이고, 1 번부터 선언한 순서대로 함수, 그 뒤가 트랙 블록이다.
// CALL·TRACK 이 번호로 가리킨다
struct Module {
    std::vector<std::unique_ptr<Proto>> functions;
    // 컴파일할 때 쓴 호스트의 함수 이름. CALLHOST 가 번호로 가리킨다. 디스어셈블이 이름을 보이고,
    // VM 은 돌리는 호스트가 컴파일한 호스트와 같은지 이것으로 맞춰 본다
    std::vector<std::string> hostNames;
};

}  // namespace loom
