#pragma once

#include <vector>

#include "Loom/Opcode.h"
#include "Loom/Value.h"

namespace loom {

struct SourcePos {
    int line;
    int column;
};

// 컴파일된 코드 한 덩어리(지금은 식 하나, 나중에는 함수 하나). 이름은 Lua 의 함수 원형(prototype)에서 왔다
struct Proto {
    std::vector<Instruction> code;
    std::vector<SourcePos> positions;  // code 와 같은 길이. 명령마다 소스 자리(오류·디스어셈블)
    std::vector<Value> constants;      // LOADK 가 번호로 가리키는 상수
    int maxRegisters = 0;              // VM 이 마련할 레지스터 수
};

}  // namespace loom
