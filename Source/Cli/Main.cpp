// loom.exe. 단계마다 하위 명령이 는다
//   loom tokens <파일>   토큰을 한 줄에 하나씩 찍는다
//   loom ast <파일>      맨 바깥 문장마다 S-식을 찍는다
//   loom dis <파일>      프로그램을 컴파일한 바이트코드를 찍는다
//   loom run <파일>      프로그램을 돌려 찍은 줄(print·Log)과 돌려준 값을 찍는다
//   loom ticks <파일>    run 과 같되 줄마다 그 줄을 찍은 틱을 붙인다
//   loom lsp [--stdio]   stdin/stdout 으로 언어 서버(LSP)를 돌린다(Docs/editor.md)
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
#include "Loom/FolderList.h"
#include "Loom/Serializer.h"
#include "Loom/StdLib.h"
#include "Lsp/Server.h"

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#else
#include <poll.h>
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
        "        loom check [옵션] --mod <모드 Scripts 폴더> [--mod <모드 Scripts 폴더>]... <기본 스크립트 폴더>\n"
        "        loom build [--no-fold] [--tick-rate N] [--host <manifest.json>] [--test-host] [--header <심볼>] [--namespace <이름>] -o <출력> <파일> [파일...]\n"
        "        loom lsp [--stdio]\n",
        stderr);
    return 2;
}

bool CollectSourceFiles(const std::vector<const char*>& inputs, std::vector<std::string>& outPaths) {
    for (const char* raw : inputs) {
        std::filesystem::path p(raw);
        std::error_code ec;
        if (std::filesystem::is_directory(p, ec)) {
            // 게임 런타임(loom::ReadFolderFiles)과 같은 파일 집합·순서로 하위 폴더까지 모은다
            std::vector<loom::FolderEntry> dirFiles;
            std::string error;
            if (!loom::ListFolderFiles(p, ".loom", "스크립트", dirFiles, error)) {
                std::fprintf(stderr, "%s\n", error.c_str());
                return false;
            }
            for (const loom::FolderEntry& f : dirFiles) {
                outPaths.push_back(f.path.string());
            }
        } else {
            outPaths.push_back(raw);
        }
    }
    return true;
}

struct LayeredPath {
    std::string path;
    int layer = 0;
};

// 기본 스크립트 폴더 위에 모드 스크립트 폴더를 차례로 얹은 파일 목록. 게임 런타임(ScriptRuntime::LoadDirectory 의 mods)과 같은
// 규칙이고(같은 상대 경로는 뒤 폴더 것으로 바꾼다), 대소문자 오류(loom::CheckModOverlay)가 있으면 모드 폴더와 함께 찍고 실패한다
bool CollectLayeredFiles(const char* base, const std::vector<const char*>& mods, std::vector<LayeredPath>& outPaths) {
    struct CliLayerEntry {
        std::filesystem::path path;
        std::string name;
        int layer = 0;
    };
    std::vector<std::vector<CliLayerEntry>> layers;
    std::vector<std::vector<std::string>> layerNames;
    for (size_t i = 0; i <= mods.size(); i++) {
        const std::filesystem::path dir(i == 0 ? base : mods[i - 1]);
        std::error_code ec;
        if (!std::filesystem::is_directory(dir, ec)) {
            std::fprintf(stderr, "스크립트 폴더가 아니다: %s\n", dir.string().c_str());
            return false;
        }
        std::vector<loom::FolderEntry> entries;
        std::string error;
        if (!loom::ListFolderFiles(dir, ".loom", "스크립트", entries, error)) {
            std::fprintf(stderr, "%s\n", error.c_str());
            return false;
        }
        std::vector<std::string> names;
        names.reserve(entries.size());
        std::vector<CliLayerEntry>& dst = layers.emplace_back();
        dst.reserve(entries.size());
        for (loom::FolderEntry& e : entries) {
            names.push_back(e.name);
            dst.push_back({std::move(e.path), std::move(e.name), static_cast<int>(i)});
        }
        layerNames.push_back(std::move(names));
    }
    bool overlayOk = true;
    const std::vector<std::vector<loom::ModOverlayIssue>> issues = loom::CheckModOverlay(layerNames);
    for (size_t i = 1; i < issues.size(); i++) {
        for (const loom::ModOverlayIssue& issue : issues[i]) {
            std::fprintf(stderr, "%s: %s\n", mods[i - 1], issue.message.c_str());
            overlayOk = false;
        }
    }
    if (!overlayOk) {
        return false;
    }
    for (const CliLayerEntry& f : loom::OverlayByName(std::move(layers))) {
        outPaths.push_back({f.path.string(), f.layer});
    }
    return true;
}

// 매니페스트가 있으면 그 시그니처를 들이고, --tick-rate 를 주지 않았으면(tickRateGiven 거짓) 매니페스트의 틱 레이트를 options 에 넣는다
bool ConfigureHost(loom::Host& host, const std::string& hostManifestPath, bool testHost,
                   std::unique_ptr<loom::FakeWorld>& fakeWorld, loom::CompileOptions& options, bool tickRateGiven) {
    if (!hostManifestPath.empty()) {
        std::string json;
        if (!ReadSource(hostManifestPath.c_str(), json)) {
            std::fprintf(stderr, "호스트 매니페스트를 열 수 없다: %s\n", hostManifestPath.c_str());
            return false;
        }
        std::string err;
        int manifestTickRate = loom::kDefaultTickRate;
        if (!host.ImportManifestJson(json, &err, &manifestTickRate)) {
            std::fprintf(stderr, "호스트 매니페스트 오류: %s\n", err.c_str());
            return false;
        }
        if (!tickRateGiven) {
            options.tickRate = manifestTickRate;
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
        std::fprintf(stderr, "%s\n", loom::FormatDiagnostic(d).c_str());
    }
}

int RunCheck(int argc, char** argv) {
    loom::CompileOptions options;
    bool tickRateGiven = false;
    bool testHost = false;
    std::string hostManifestPath;
    std::vector<const char*> inputs;
    std::vector<const char*> mods;

    for (int i = 2; i < argc; i++) {
        std::string_view arg = argv[i];
        if (arg == "--no-fold") {
            options.foldConstants = false;
        } else if (arg == "--test-host") {
            testHost = true;
        } else if (arg == "--host" && i + 1 < argc) {
            hostManifestPath = argv[++i];
        } else if (arg == "--mod" && i + 1 < argc) {
            mods.push_back(argv[++i]);
        } else if (arg == "--tick-rate" && i + 1 < argc) {
            tickRateGiven = true;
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

    std::vector<LayeredPath> paths;
    if (!mods.empty()) {
        if (inputs.size() != 1) {
            std::fputs("--mod 는 기본 스크립트 폴더 하나와 함께 쓴다\n", stderr);
            return 2;
        }
        if (!CollectLayeredFiles(inputs[0], mods, paths)) {
            return 1;
        }
    } else {
        std::vector<std::string> plainPaths;
        if (!CollectSourceFiles(inputs, plainPaths)) {
            return 1;
        }
        for (std::string& p : plainPaths) {
            paths.push_back({std::move(p), 0});
        }
    }
    if (paths.empty()) {
        std::fputs("검사할 .loom 파일이 없다\n", stderr);
        return 1;
    }

    std::vector<std::string> contents(paths.size());
    std::vector<loom::SourceUnit> units;
    units.reserve(paths.size());
    for (size_t i = 0; i < paths.size(); i++) {
        if (!ReadSource(paths[i].path.c_str(), contents[i])) {
            std::fprintf(stderr, "파일을 열 수 없다: %s\n", paths[i].path.c_str());
            return 1;
        }
        units.push_back({paths[i].path, contents[i], paths[i].layer});
    }

    loom::Host host;
    std::unique_ptr<loom::FakeWorld> fakeWorld;
    if (!ConfigureHost(host, hostManifestPath, testHost, fakeWorld, options, tickRateGiven)) {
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
    bool tickRateGiven = false;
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
            tickRateGiven = true;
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
    if (!ConfigureHost(host, hostManifestPath, testHost, fakeWorld, options, tickRateGiven)) {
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

// stdin 에 읽지 않은 바이트가 있는가. cin 버퍼에 남은 것과 파이프에 쌓인 것을 함께 본다
bool StdinPending() {
    if (std::cin.rdbuf()->in_avail() > 0) {
        return true;
    }
#ifdef _WIN32
    DWORD available = 0;
    if (PeekNamedPipe(GetStdHandle(STD_INPUT_HANDLE), nullptr, 0, nullptr, &available, nullptr)) {
        return available > 0;
    }
    return false;  // 파이프가 아니면(콘솔 등) 쌓인 입력을 알 수 없으니 없다고 본다
#else
    pollfd fd{0, POLLIN, 0};
    return poll(&fd, 1, 0) > 0;
#endif
}

// 언어 서버. 편집기가 띄워 stdin/stdout 파이프로 JSON-RPC 를 주고받는다. 스레드 없이 입력을 엿보며 기다린다
int RunLsp() {
#ifdef _WIN32
    // Content-Length 는 바이트 수라 줄바꿈 변환을 끈다
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    std::ios::sync_with_stdio(false);  // cin 이 제 버퍼를 갖게 해서 in_avail 이 쌓인 입력을 보이게 한다
    loom::lsp::ServerOptions options;
    options.inputPending = StdinPending;
    options.waitForInput = [](int ms) {
        for (int waited = 0; waited < ms; waited += 10) {
            if (StdinPending()) {
                return true;
            }
#ifdef _WIN32
            Sleep(10);
#else
            pollfd fd{0, POLLIN, 0};
            if (poll(&fd, 1, 10) > 0) {
                return true;
            }
#endif
        }
        return StdinPending();
    };
    return loom::lsp::RunServer(std::cin, std::cout, options);
}

}  // namespace

int Run(int argc, char** argv) {
#ifdef _WIN32
    // 콘솔이 한국어 메시지를 UTF-8 로 보이게 한다
    SetConsoleOutputCP(CP_UTF8);
#endif
    if (argc >= 2 && std::string_view(argv[1]) == "lsp") {
        // 편집기 클라이언트가 붙이는 표준 옵션(--stdio, --clientProcessId=N)은 받고 무시한다. 통신은 늘 stdin/stdout 이다
        for (int i = 2; i < argc; i++) {
            if (!std::string_view(argv[i]).starts_with("--")) {
                return Usage();
            }
        }
        return RunLsp();
    }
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
