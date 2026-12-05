// 골든 테스트 러너. Tests/<단계>/*.loom 마다 출력을 만들어 옆의 기대 파일과 글자 그대로 비교한다.
//   Tests/Lexer/foo.loom  →  Tests/Lexer/foo.tokens
// 파일 안에 "---" 만 있는 줄이 있으면 그 줄로 사례를 나눠 따로 돌리고, 출력도 "---" 줄로 이어 붙인다(loom::ForEachCase)
// 다르면 지금 출력을 foo.actual 로 남긴다. --update 를 주면 기대 파일을 지금 출력으로 다시 쓴다(쓴 뒤 눈으로 확인한다)

#include <algorithm>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

#include "Loom/Compiler.h"
#include "Loom/Debug.h"
#include "Loom/Lexer.h"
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

struct Suite {
    const char* folder;     // Tests 아래 폴더
    const char* extension;  // 기대 파일 확장자
    std::function<std::string(const std::string&)> run;
    const char* label = nullptr;  // 결과 줄에 폴더 대신 보일 이름
    bool update = true;           // --update 때 기대 파일을 쓰는가. 같은 기대 파일을 다른 방법으로 다시 확인하는 묶음은 쓰지 않는다
};

void WriteAll(const fs::path& path, const std::string& text) {
    std::ofstream file(path, std::ios::binary);
    file << text;
}

// 줄 끝을 \n 으로 맞춘다. git 이 체크아웃할 때 CRLF 로 바꿔도 비교가 깨지지 않게.
std::string NormalizeNewlines(std::string text) {
    text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());
    // 윈도우 편집기가 기대 파일 앞에 붙이는 UTF-8 BOM 도 뗀다
    if (text.starts_with("\xEF\xBB\xBF")) {
        text.erase(0, 3);
    }
    return text;
}

loom::CompileOptions NoFold() {
    loom::CompileOptions options;
    options.foldConstants = false;
    return options;
}

// 처음 다른 줄 번호(1 부터)
int FirstDifferentLine(const std::string& a, const std::string& b) {
    std::istringstream sa(a), sb(b);
    std::string la, lb;
    for (int line = 1;; line++) {
        bool ha = static_cast<bool>(std::getline(sa, la));
        bool hb = static_cast<bool>(std::getline(sb, lb));
        if (!ha && !hb) {
            return 0;
        }
        if (ha != hb || la != lb) {
            return line;
        }
    }
    return 0;
}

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

std::string ReadAll(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::ostringstream buffer;
    buffer << file.rdbuf();
    return buffer.str();
}

int Run(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    bool update = argc > 1 && std::string(argv[1]) == "--update";

    const Suite suites[] = {
        {"Lexer", ".tokens", [](const std::string& source) { return loom::DumpTokens(loom::Lex(source)); }},
        {"Parser", ".ast", [](const std::string& source) { return loom::DumpAst(source); }},
        {"Compiler", ".dis", [](const std::string& source) { return loom::DumpDisassembly(source); }},
        // Vm 은 상수 접기를 끄고 돌려 VM 의 명령을 거치게 하고, 켜고 한 번 더 돌려 같은 기대 파일과 견준다.
        // 두 번째가 통과하면 접은 결과(컴파일 타임)와 실행 결과(VM)가 같다는 뜻이다
        {"Vm", ".out", [](const std::string& source) { return loom::DumpRun(source, nullptr, NoFold()); }},
        {"Vm", ".out", [](const std::string& source) { return loom::DumpRun(source); }, "Vm(접기)", false},
        // 틱이 흐르는 실행. 줄마다 그 줄을 찍은 틱이 붙는다
        {"Tracks", ".out", [](const std::string& source) { return loom::DumpTicks(source); }},
        // 같은 기대 파일을 바이트코드 왕복(직렬화 → 역직렬화 검증)을 거친 모듈로 다시 확인한다.
        // 컴파일러가 낸 모든 모듈이 역직렬화 검증을 통과하고, 읽은 모듈이 같은 코드·같은 실행 결과를 내야 한다
        {"Compiler", ".dis", [](const std::string& source) { return loom::DumpDisassemblyBytecode(source); },
         "Compiler(바이트코드)", false},
        {"Vm", ".out", [](const std::string& source) { return loom::DumpRunBytecode(source, nullptr, NoFold()); },
         "Vm(바이트코드)", false},
        {"Tracks", ".out", [](const std::string& source) { return loom::DumpTicksBytecode(source); },
         "Tracks(바이트코드)", false},
    };

    int passed = 0;
    int failed = 0;
    for (const Suite& suite : suites) {
        fs::path folder = fs::path(LOOM_TESTS_DIR) / suite.folder;
        // 디렉터리 순회 순서는 정해져 있지 않으니 이름순으로 정렬해 돈다
        std::vector<fs::path> inputs;
        for (const auto& entry : fs::directory_iterator(folder)) {
            if (entry.path().extension() == ".loom") {
                inputs.push_back(entry.path());
            }
        }
        std::sort(inputs.begin(), inputs.end());

        for (const fs::path& input : inputs) {
            std::string actual = loom::ForEachCase(ReadAll(input), suite.run);
            fs::path expectedPath = input;
            expectedPath.replace_extension(suite.extension);
            fs::path actualPath = input;
            actualPath.replace_extension(".actual");
            std::string name = std::string(suite.label ? suite.label : suite.folder) + "/" + input.filename().string();

            if (update && !suite.update) {
                continue;
            }
            if (update) {
                WriteAll(expectedPath, actual);
                fs::remove(actualPath);
                std::printf("UPDATE %s\n", name.c_str());
                continue;
            }
            if (!fs::exists(expectedPath)) {
                WriteAll(actualPath, actual);
                std::printf("FAIL   %s (기대 파일 없음)\n", name.c_str());
                failed++;
                continue;
            }
            std::string expected = NormalizeNewlines(ReadAll(expectedPath));
            if (expected == NormalizeNewlines(actual)) {
                fs::remove(actualPath);
                std::printf("PASS   %s\n", name.c_str());
                passed++;
            } else {
                WriteAll(actualPath, actual);
                std::printf("FAIL   %s (%d번째 줄부터 다르다)\n", name.c_str(),
                            FirstDifferentLine(expected, NormalizeNewlines(actual)));
                failed++;
            }
        }
    }

    if (update) {
        return 0;
    }

    RunCoreApiTests(passed, failed);
    RunCoreRuntimeTests(passed, failed);
    RunGameDungeonTests(passed, failed);
    RunGameCombatTests(passed, failed);
    RunGameProgressTests(passed, failed);
    RunGameFeelTests(passed, failed);
    std::printf("\n%d 통과, %d 실패\n", passed, failed);
    return failed == 0 ? 0 : 1;
}

int main(int argc, char** argv) {
    DisableCrashDialogs();
    // 테스트가 도중에 죽어도 어디까지 돌았는지 보이게 출력을 버퍼에 모으지 않는다
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    try {
        return Run(argc, argv);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "예외: %s\n", e.what());
        return 3;
    }
}
