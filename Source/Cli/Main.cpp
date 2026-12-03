// loom.exe. 단계마다 하위 명령이 는다
//   loom tokens <파일>   토큰을 한 줄에 하나씩 찍는다
//   loom ast <파일>      맨 바깥 문장마다 S-식을 찍는다
//   loom dis <파일>      프로그램을 컴파일한 바이트코드를 찍는다
//   loom run <파일>      프로그램을 돌려 찍은 줄(print·Log)과 돌려준 값을 찍는다
//   loom ticks <파일>    run 과 같되 줄마다 그 줄을 찍은 틱을 붙인다
// dis·run 은 파일 앞에 --no-fold 를 주면 상수 접기를 끈다(접은 것과 안 접은 것을 견줘 볼 때)

#include <algorithm>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "Loom/Compiler.h"
#include "Loom/Debug.h"
#include "Loom/Lexer.h"
#include "Loom/Serializer.h"
#include "Loom/StdLib.h"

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
    std::fputs(
        "사용법: loom tokens|ast|dis|run|ticks [--no-fold] <파일> [파일...]\n"
        "        loom check [--host <manifest.json>] [--test-host] [--tick-rate N] [--no-fold] <파일|디렉터리>...\n"
        "        loom build [--no-fold] [--tick-rate N] [--host <manifest.json>] [--test-host] [--header <심볼>] [--namespace <이름>] -o <출력> <파일> [파일...]\n",
        stderr);
    return 2;
}

bool CollectSourceFiles(const std::vector<const char*>& inputs, std::vector<std::string>& outPaths) {
    for (const char* raw : inputs) {
        std::filesystem::path p(raw);
        std::error_code ec;
        if (std::filesystem::is_directory(p, ec)) {
            std::vector<std::filesystem::path> dirFiles;
            for (const auto& entry : std::filesystem::directory_iterator(p, ec)) {
                if (entry.is_regular_file() && entry.path().extension() == ".loom") {
                    dirFiles.push_back(entry.path());
                }
            }
            if (ec) {
                std::fprintf(stderr, "디렉터리를 열 수 없다: %s\n", raw);
                return false;
            }
            std::sort(dirFiles.begin(), dirFiles.end(),
                      [](const std::filesystem::path& a, const std::filesystem::path& b) {
                          return a.filename().string() < b.filename().string();
                      });
            for (const auto& f : dirFiles) {
                outPaths.push_back(f.string());
            }
        } else {
            outPaths.push_back(raw);
        }
    }
    return true;
}

bool ConfigureHost(loom::Host& host, const std::string& hostManifestPath, bool testHost,
                   std::unique_ptr<loom::FakeWorld>& fakeWorld) {
    if (!hostManifestPath.empty()) {
        std::string json;
        if (!ReadSource(hostManifestPath.c_str(), json)) {
            std::fprintf(stderr, "호스트 매니페스트를 열 수 없다: %s\n", hostManifestPath.c_str());
            return false;
        }
        std::string err;
        if (!host.ImportManifestJson(json, &err)) {
            std::fprintf(stderr, "호스트 매니페스트 오류: %s\n", err.c_str());
            return false;
        }
    } else {
        loom::AddStandardLibrary(host);
    }
    if (testHost) {
        fakeWorld = std::make_unique<loom::FakeWorld>();
        loom::AddTestFunctions(host, nullptr, nullptr, fakeWorld.get());
    }
    return true;
}

void PrintDiagnostics(const std::vector<loom::Diagnostic>& diagnostics) {
    for (const loom::Diagnostic& d : diagnostics) {
        if (!d.file.empty()) {
            std::fprintf(stderr, "%s:%d:%d: %s\n", d.file.c_str(), d.line, d.column, d.message.c_str());
        } else {
            std::fprintf(stderr, "%d:%d: %s\n", d.line, d.column, d.message.c_str());
        }
    }
}

int RunCheck(int argc, char** argv) {
    loom::CompileOptions options;
    bool testHost = false;
    std::string hostManifestPath;
    std::vector<const char*> inputs;

    for (int i = 2; i < argc; i++) {
        std::string_view arg = argv[i];
        if (arg == "--no-fold") {
            options.foldConstants = false;
        } else if (arg == "--test-host") {
            testHost = true;
        } else if (arg == "--host" && i + 1 < argc) {
            hostManifestPath = argv[++i];
        } else if (arg == "--tick-rate" && i + 1 < argc) {
            options.tickRate = std::atoi(argv[++i]);
            if (options.tickRate <= 0) {
                std::fputs("--tick-rate 는 양의 정수여야 한다\n", stderr);
                return 2;
            }
        } else if (arg.starts_with("-")) {
            std::fprintf(stderr, "알 수 없는 옵션: %s\n", argv[i]);
            return Usage();
        } else {
            inputs.push_back(argv[i]);
        }
    }

    if (inputs.empty()) {
        return Usage();
    }

    std::vector<std::string> paths;
    if (!CollectSourceFiles(inputs, paths)) {
        return 1;
    }
    if (paths.empty()) {
        std::fputs("검사할 .loom 파일이 없다\n", stderr);
        return 1;
    }

    std::vector<std::string> contents(paths.size());
    std::vector<loom::SourceUnit> units;
    units.reserve(paths.size());
    for (size_t i = 0; i < paths.size(); i++) {
        if (!ReadSource(paths[i].c_str(), contents[i])) {
            std::fprintf(stderr, "파일을 열 수 없다: %s\n", paths[i].c_str());
            return 1;
        }
        units.push_back({paths[i], contents[i]});
    }

    loom::Host host;
    std::unique_ptr<loom::FakeWorld> fakeWorld;
    if (!ConfigureHost(host, hostManifestPath, testHost, fakeWorld)) {
        return 1;
    }

    loom::StringPool strings;
    loom::CompileResult result = loom::CompileUnits(units, strings, host, options);
    if (!result.module) {
        PrintDiagnostics(result.diagnostics);
        return 1;
    }
    return 0;
}

int RunBuild(int argc, char** argv) {
    loom::CompileOptions options;
    bool testHost = false;
    std::string hostManifestPath;
    std::string headerSymbol;
    std::string headerNamespace;
    std::string outPath;
    std::vector<const char*> paths;

    for (int i = 2; i < argc; i++) {
        std::string_view arg = argv[i];
        if (arg == "--no-fold") {
            options.foldConstants = false;
        } else if (arg == "--test-host") {
            testHost = true;
        } else if (arg == "--host" && i + 1 < argc) {
            hostManifestPath = argv[++i];
        } else if (arg == "--tick-rate" && i + 1 < argc) {
            options.tickRate = std::atoi(argv[++i]);
            if (options.tickRate <= 0) {
                std::fputs("--tick-rate 는 양의 정수여야 한다\n", stderr);
                return 2;
            }
        } else if (arg == "--header" && i + 1 < argc) {
            headerSymbol = argv[++i];
        } else if (arg == "--namespace" && i + 1 < argc) {
            headerNamespace = argv[++i];
        } else if (arg == "-o" && i + 1 < argc) {
            outPath = argv[++i];
        } else if (arg.starts_with("-")) {
            std::fprintf(stderr, "알 수 없는 옵션: %s\n", argv[i]);
            return Usage();
        } else {
            paths.push_back(argv[i]);
        }
    }

    if (outPath.empty() || paths.empty()) {
        return Usage();
    }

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

    loom::Host host;
    std::unique_ptr<loom::FakeWorld> fakeWorld;
    if (!ConfigureHost(host, hostManifestPath, testHost, fakeWorld)) {
        return 1;
    }
    loom::StringPool strings;
    loom::CompileResult result = loom::CompileUnits(units, strings, host, options);
    if (!result.module) {
        PrintDiagnostics(result.diagnostics);
        return 1;
    }

    std::vector<uint8_t> bytes = loom::SerializeModule(*result.module, strings);
    std::ofstream out(outPath, std::ios::binary);
    if (!out) {
        std::fprintf(stderr, "출력 파일을 열 수 없다: %s\n", outPath.c_str());
        return 1;
    }
    if (!headerSymbol.empty()) {
        std::string header = loom::EmitBytecodeHeader(bytes, headerSymbol, headerNamespace);
        out.write(header.data(), static_cast<std::streamsize>(header.size()));
    } else {
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }
    if (!out) {
        std::fprintf(stderr, "출력 파일 쓰기 실패: %s\n", outPath.c_str());
        return 1;
    }
    return 0;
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
    if (command == "build") {
        return RunBuild(argc, argv);
    }
    if (command == "check") {
        return RunCheck(argc, argv);
    }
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

// 호스트를 잘못 걸었을 때처럼 예외가 나면 메시지를 찍고 실패로 끝낸다(잡지 않으면 Debug 빌드는 abort 대화상자에서 멈춘다)
int main(int argc, char** argv) {
    DisableCrashDialogs();
    try {
        return Run(argc, argv);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "예외: %s\n", e.what());
        return 3;
    }
}
