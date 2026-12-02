// loom.exe. 단계마다 하위 명령이 는다
//   loom tokens <파일>   토큰을 한 줄에 하나씩 찍는다
//   loom ast <파일>      맨 바깥 문장마다 S-식을 찍는다
//   loom dis <파일>      프로그램을 컴파일한 바이트코드를 찍는다
//   loom run <파일>      프로그램을 돌려 찍은 줄(print·Log)과 돌려준 값을 찍는다
//   loom ticks <파일>    run 과 같되 줄마다 그 줄을 찍은 틱을 붙인다
// dis·run 은 파일 앞에 --no-fold 를 주면 상수 접기를 끈다(접은 것과 안 접은 것을 견줘 볼 때)

#include <cstdio>
#include <exception>
#include <fstream>
#include <functional>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "Loom/Lexer.h"
#include "Loom/Debug.h"

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace {

bool ReadSource(const char* path, std::string& out) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return false;
    }
    std::ostringstream buffer;
    buffer << file.rdbuf();
    out = buffer.str();
    return true;
}

int Usage() {
    std::fputs("사용법: loom tokens|ast|dis|run|ticks [--no-fold] <파일> [파일...]\n", stderr);
    return 2;
}

}  // namespace

int Run(int argc, char** argv) {
#ifdef _WIN32
    // 콘솔이 한국어 메시지를 UTF-8 로 보이게 한다
    SetConsoleOutputCP(CP_UTF8);
#endif
    if (argc < 3) {
        return Usage();
    }
    std::string command = argv[1];
    loom::CompileOptions options;
    int fileArg = 2;
    if (std::string(argv[2]) == "--no-fold") {
        options.foldConstants = false;
        fileArg = 3;
    }
    if (fileArg >= argc) {
        return Usage();
    }
    std::vector<const char*> paths;
    for (int i = fileArg; i < argc; i++) {
        paths.push_back(argv[i]);
    }
    if (paths.size() > 1) {
        std::vector<std::string> contents(paths.size());
        std::vector<loom::SourceUnit> units;
        units.reserve(paths.size());
        for (size_t i = 0; i < paths.size(); i++) {
            if (!ReadSource(paths[i], contents[i])) {
                std::fprintf(stderr, "파일을 열 수 없다: %s\n", paths[i]);
                return 1;
            }
            units.push_back({paths[i], contents[i]});
        }
        bool error = false;
        std::string out;
        if (command == "dis") {
            out = loom::DumpDisassemblyUnits(units, &error, options);
        } else if (command == "run") {
            out = loom::DumpRunUnits(units, &error, options);
        } else if (command == "ticks") {
            out = loom::DumpTicksUnits(units, &error, options);
        } else {
            return Usage();
        }
        std::cout << out;
        return error ? 1 : 0;
    }

    std::string source;
    if (!ReadSource(paths[0], source)) {
        std::fprintf(stderr, "파일을 열 수 없다: %s\n", paths[0]);
        return 1;
    }

    if (command == "tokens") {
        std::vector<loom::Token> tokens = loom::Lex(source);
        std::cout << loom::DumpTokens(tokens);
        for (const loom::Token& token : tokens) {
            if (token.kind == loom::TokenKind::Error) {
                return 1;
            }
        }
        return 0;
    }
    // 테스트 파일처럼 "---" 줄로 사례를 나눈 파일도 그대로 열 수 있다
    std::function<std::string(std::string_view, bool*)> dump;
    if (command == "ast") {
        dump = [](std::string_view text, bool* error) { return loom::DumpAst(text, error); };
    } else if (command == "dis") {
        dump = [&](std::string_view text, bool* error) { return loom::DumpDisassembly(text, error, options); };
    } else if (command == "run") {
        dump = [&](std::string_view text, bool* error) { return loom::DumpRun(text, error, options); };
    } else if (command == "ticks") {
        dump = [&](std::string_view text, bool* error) { return loom::DumpTicks(text, error, options); };
    } else {
        return Usage();
    }
    bool anyError = false;
    std::cout << loom::ForEachCase(source, [&](const std::string& text) {
        bool error = false;
        std::string out = dump(text, &error);
        anyError |= error;
        return out;
    });
    return anyError ? 1 : 0;
}

// 호스트를 잘못 걸었을 때처럼 예외가 나면 메시지를 찍고 실패로 끝낸다(잡지 않으면 Debug 빌드는 abort 대화상자에서 멈춘다)
int main(int argc, char** argv) {
    try {
        return Run(argc, argv);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "예외: %s\n", e.what());
        return 3;
    }
}
