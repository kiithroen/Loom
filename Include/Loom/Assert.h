#pragma once

namespace loom {

using AssertHandler = void (*)(const char* expr, const char* message, const char* file, int line);

void SetAssertHandler(AssertHandler handler);
[[noreturn]] void AssertFail(const char* expr, const char* message, const char* file, int line);

}  // namespace loom

#define LOOM_ASSERT(expr, msg)                                       \
    do {                                                             \
        if (!(expr)) {                                               \
            ::loom::AssertFail(#expr, (msg), __FILE__, __LINE__);    \
        }                                                            \
    } while (false)

#define LOOM_UNREACHABLE(msg) ::loom::AssertFail("unreachable", (msg), __FILE__, __LINE__)
