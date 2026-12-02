#pragma once

#include <vector>

#include "Loom/Ast.h"
#include "Loom/Compiler.h"

namespace loom {

// 프로그램을 Module 하나로 컴파일한다. 맨 바깥 문장들이 0 번(main), 선언한 함수가 1 번부터다. 문자열 상수는 strings 에 인터닝한다.
// host 의 함수를 이름으로 부를 수 있고, 인자 타입을 호출 자리에서 검사한다
CompileResult CompileProgram(const std::vector<StmtPtr>& program, StringPool& strings, const Host& host,
                             const CompileOptions& options = {});

}  // namespace loom
