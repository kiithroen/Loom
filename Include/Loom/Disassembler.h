#pragma once

#include "Loom/Api.h"

#include <string>

#include "Loom/Proto.h"

namespace loom {

// 바이트코드를 사람이 읽게 찍는다. 한 줄에 명령 하나: 번호, 소스 자리, 이름, 피연산자, 주석. main 다음에 함수들을 찍는다
LOOM_API std::string Disassemble(const Module& module, const StringPool& strings);

}  // namespace loom
