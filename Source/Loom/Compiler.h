#pragma once

#include <memory>
#include <vector>

#include "Loom/Ast.h"
#include "Loom/Diagnostic.h"
#include "Loom/Host.h"
#include "Loom/Proto.h"
#include "Loom/Value.h"

namespace loom {

struct CompileOptions {
    int tickRate = 60;  // 초 리터럴(0.5s)을 틱으로 바꿀 때 곱한다
    bool foldConstants = true;  // 상수 식을 컴파일 타임에 계산한다. 끄면 VM 이 계산한다(loom dis --no-fold, 테스트)
};

struct CompileResult {
    std::unique_ptr<Module> module;  // 오류가 있으면 비었다
    std::vector<Diagnostic> diagnostics;
};

// 프로그램을 Module 하나로 컴파일한다. 맨 바깥 문장들이 0 번(main), 선언한 함수가 1 번부터다. 문자열 상수는 strings 에 인터닝한다.
// host 의 함수를 이름으로 부를 수 있고, 인자 타입을 호출 자리에서 검사한다
CompileResult CompileProgram(const std::vector<StmtPtr>& program, StringPool& strings, const Host& host,
                             const CompileOptions& options = {});

}  // namespace loom
