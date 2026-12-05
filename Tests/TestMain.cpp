// 테스트 실행 파일 공통 main. 실행 파일마다 RunTestBundle 하나를 링크해 그 계층·게임의 묶음만 돌린다.
// --update 를 주면 골든 기대 파일을 다시 쓰고 집계 줄을 찍지 않는다

#include <cstdio>
#include <exception>
#include <string>

#include "TestSupport.h"

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#ifdef _MSC_VER
#include <crtdbg.h>
#include <cstdlib>
#endif

namespace {

void DisableCrashDialogs() {
#ifdef _MSC_VER
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
    _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG);
    _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
    _CrtSetReportMode(_CRT_WARN, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG);
    _CrtSetReportFile(_CRT_WARN, _CRTDBG_FILE_STDERR);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    _set_error_mode(_OUT_TO_STDERR);
#endif
#ifdef _WIN32
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#endif
}

}  // namespace

int main(int argc, char** argv) {
    DisableCrashDialogs();
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    // 테스트가 도중에 죽어도 어디까지 돌았는지 보이게 출력을 버퍼에 모으지 않는다
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const bool update = argc > 1 && std::string(argv[1]) == "--update";
    try {
        int passed = 0;
        int failed = 0;
        RunTestBundle(update, passed, failed);
        if (update) {
            return 0;
        }
        std::printf("\n%d 통과, %d 실패\n", passed, failed);
        return failed == 0 ? 0 : 1;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "예외: %s\n", e.what());
        return 3;
    }
}
