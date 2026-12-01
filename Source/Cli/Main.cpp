// loom.exe. 단계마다 하위 명령이 는다
//   loom tokens <파일>   토큰을 한 줄에 하나씩 찍는다
//   loom ast <파일>      "식; 식; …" 을 읽어 식마다 S-식을 찍는다
//   loom dis <파일>      식마다 컴파일한 바이트코드를 찍는다
//   loom run <파일>      식마다 컴파일해 돌린 값을 찍는다

#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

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
    std::fputs("사용법: loom tokens <파일>\n", stderr);
    return 2;
}

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    // 콘솔이 한국어 메시지를 UTF-8 로 보이게 한다
    SetConsoleOutputCP(CP_UTF8);
#endif
    if (argc != 3) {
        return Usage();
    }
    std::string command = argv[1];
    std::string source;
    if (!ReadSource(argv[2], source)) {
        std::fprintf(stderr, "파일을 열 수 없다: %s\n", argv[2]);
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
    bool hadError = false;
    if (command == "ast") {
        std::cout << loom::DumpExpressions(source, &hadError);
    } else if (command == "dis") {
        std::cout << loom::DumpDisassembly(source, &hadError);
    } else if (command == "run") {
        std::cout << loom::DumpRun(source, &hadError);
    } else {
        return Usage();
    }
    return hadError ? 1 : 0;
}
