#include "Loom/Assert.h"

#include <cstdio>
#include <cstdlib>

namespace loom {
namespace {

AssertHandler gAssertHandler = nullptr;

}  // namespace

void SetAssertHandler(AssertHandler handler) { gAssertHandler = handler; }

[[noreturn]] void AssertFail(const char* expr, const char* message, const char* file, int line) {
    if (gAssertHandler) {
        gAssertHandler(expr, message, file, line);
    } else {
        std::fprintf(stderr, "Loom assert failed (%s:%d): %s — %s\n", file, line, expr, message);
        std::fflush(stderr);
    }
    // 예외를 쓰지 않는 환경이므로 정리 없이 즉시 종료한다
    std::_Exit(1);
}

}  // namespace loom
