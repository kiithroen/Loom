#pragma once

#include <optional>
#include <string>

#include "Loom/Opcode.h"
#include "Loom/Value.h"

namespace loom {

// 연산 규칙(Docs/vm.md "연산 규칙")은 여기 한 곳에만 있다. VM 과 컴파일러의 상수 접기가 같이 부른다.
// 두 곳에 따로 적으면 언젠가 어긋나고, 그러면 접은 결과와 실행한 결과가 달라진다

// 이항 연산: ADD SUB MUL DIV MOD EQ NE LT LE. 실패하면 오류 메시지를 돌려준다. out 은 a·b 와 같은 값을 가리켜도 된다
std::optional<std::string> EvaluateBinary(Op op, const Value& a, const Value& b, Value& out);

// 단항 연산: NEG NOT
std::optional<std::string> EvaluateUnary(Op op, const Value& v, Value& out);

}  // namespace loom
