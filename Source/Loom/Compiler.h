#pragma once

#include <memory>
#include <vector>

#include "Loom/Ast.h"
#include "Loom/Diagnostic.h"
#include "Loom/Proto.h"
#include "Loom/Value.h"

namespace loom {

struct CompileOptions {
    int tickRate = 60;  // 초 리터럴(0.5s)을 틱으로 바꿀 때 곱한다
};

struct CompileResult {
    std::unique_ptr<Proto> proto;  // 오류가 있으면 비었다
    std::vector<Diagnostic> diagnostics;
};

// 식 하나를 "값을 계산해 돌려주는" 코드로 컴파일한다. 문자열 상수는 strings 에 인터닝한다
CompileResult CompileExpression(const Expr& expr, StringPool& strings, const CompileOptions& options = {});

}  // namespace loom
