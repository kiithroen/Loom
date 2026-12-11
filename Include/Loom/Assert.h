#pragma once

#include "Loom/Api.h"

namespace loom {

// 어서트 실패 시 std::_Exit(1) 직전에 호출되는 사용자 정의 핸들러
using AssertHandler = void (*)(const char* expr, const char* message, const char* file, int line);

LOOM_API void SetAssertHandler(AssertHandler handler);
// 등록된 핸들러(없으면 stderr 출력)를 호출한 뒤 즉시 프로세스를 종료한다
[[noreturn]] LOOM_API void AssertFail(const char* expr, const char* message, const char* file, int line);

}  // namespace loom

#define LOOM_ASSERT(expr, msg)                                       \
    do {                                                             \
        if (!(expr)) {                                               \
            ::loom::AssertFail(#expr, (msg), __FILE__, __LINE__);    \
        }                                                            \
    } while (false)

#define LOOM_UNREACHABLE(msg) ::loom::AssertFail("unreachable", (msg), __FILE__, __LINE__)
