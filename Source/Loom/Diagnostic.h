#pragma once

#include <string>
#include <vector>

namespace loom {

// 런타임 오류가 났을 때 부르는 중이던 함수 하나와 그 함수가 있던 자리(맨 위는 오류 자리, 그 아래는 부른 자리)
struct StackFrame {
    std::string function;
    int line;
    int column;
    std::string file;
};

// 파서·컴파일러·VM 이 남기는 오류 하나. 런타임 오류만 호출 스택(맨 위부터)과 난 곳(스크립트 인스턴스와 상태)이 있다
struct Diagnostic {
    int line;
    int column;
    std::string message;
    std::vector<StackFrame> stack;
    std::string where;
    std::string file;
};

}  // namespace loom
