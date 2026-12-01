// 골든 테스트 러너. Tests/<단계>/*.loom 마다 출력을 만들어 옆의 기대 파일과 글자 그대로 비교한다.
//   Tests/Lexer/foo.loom  →  Tests/Lexer/foo.tokens
// 파일 안에 "---" 만 있는 줄이 있으면 그 줄로 사례를 나눠 따로 돌리고, 출력도 "---" 줄로 이어 붙인다
// 다르면 지금 출력을 foo.actual 로 남긴다. --update 를 주면 기대 파일을 지금 출력으로 다시 쓴다(쓴 뒤 눈으로 확인한다)

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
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

namespace fs = std::filesystem;

namespace {

struct Suite {
    const char* folder;     // Tests 아래 폴더
    const char* extension;  // 기대 파일 확장자
    std::function<std::string(const std::string&)> run;
};

std::string ReadAll(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::ostringstream buffer;
    buffer << file.rdbuf();
    return buffer.str();
}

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

// "---" 줄로 사례를 나눈다. 사례마다 원문 전체 길이를 두고 다른 사례의 줄은 빈 줄로 바꾼다.
// 그래야 오류 메시지의 줄 번호가 파일의 줄 번호와 같다
std::vector<std::string> SplitCases(const std::string& source) {
    std::vector<std::string> lines;
    std::istringstream stream(source);
    for (std::string line; std::getline(stream, line);) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        lines.push_back(line);
    }
    std::vector<size_t> separators;
    for (size_t i = 0; i < lines.size(); i++) {
        if (lines[i] == "---") {
            separators.push_back(i);
        }
    }
    if (separators.empty()) {
        return {source};
    }
    std::vector<std::string> cases;
    size_t begin = 0;
    separators.push_back(lines.size());
    for (size_t end : separators) {
        std::string text;
        for (size_t i = 0; i < lines.size(); i++) {
            text += (i >= begin && i < end ? lines[i] : std::string()) + "\n";
        }
        cases.push_back(text);
        begin = end + 1;
    }
    return cases;
}

std::string RunCases(const Suite& suite, const std::string& source) {
    std::string out;
    std::vector<std::string> cases = SplitCases(source);
    for (size_t i = 0; i < cases.size(); i++) {
        if (i > 0) {
            out += "---\n";
        }
        out += suite.run(cases[i]);
    }
    return out;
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
}

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    bool update = argc > 1 && std::string(argv[1]) == "--update";

    const Suite suites[] = {
        {"Lexer", ".tokens", [](const std::string& source) { return loom::DumpTokens(loom::Lex(source)); }},
        {"Parser", ".ast", [](const std::string& source) { return loom::DumpAst(source); }},
        {"Compiler", ".dis", [](const std::string& source) { return loom::DumpDisassembly(source); }},
        {"Vm", ".out", [](const std::string& source) { return loom::DumpRun(source); }},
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
            std::string actual = RunCases(suite, ReadAll(input));
            fs::path expectedPath = input;
            expectedPath.replace_extension(suite.extension);
            fs::path actualPath = input;
            actualPath.replace_extension(".actual");
            std::string name = std::string(suite.folder) + "/" + input.filename().string();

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
    std::printf("\n%d 통과, %d 실패\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
