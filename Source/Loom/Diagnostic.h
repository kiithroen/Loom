#pragma once

#include <string>

namespace loom {

// 파서·컴파일러·VM 이 남기는 오류 하나
struct Diagnostic {
    int line;
    int column;
    std::string message;
};

}  // namespace loom
