#pragma once

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "Loom/Diagnostic.h"

// 헤드리스 테스트 러너가 함께 쓰는 도우미. 테스트 함수는 실패하면 reason 에 사유를 적고 false 를 돌려준다
namespace loom::test {

// 돌릴 테스트 고르기. 실행 파일 인자(words)가 없으면 모두 돈다. 말 하나가 지금 묶음 이름(RunTestGroup)과 같거나 테스트 이름에
// 들어 있으면 그 테스트가 돈다. 고르지 않은 테스트는 줄을 찍지 않고 세지도 않는다
struct TestSelection {
    std::vector<std::string> words;
    std::string group;                // 지금 도는 묶음 이름
    std::vector<std::string> groups;  // 지나온 묶음 이름(고른 말에 맞는 테스트가 없을 때 알려 준다)
    int ran = 0;                      // 고른 테스트 수
};

inline TestSelection& Selection() {
    static TestSelection selection;
    return selection;
}

// name 테스트를 고르면 고른 수를 세고 true 다
inline bool Select(std::string_view name) {
    TestSelection& s = Selection();
    bool picked = s.words.empty();
    for (const std::string& word : s.words) {
        if (word == s.group || name.find(word) != std::string_view::npos) {
            picked = true;
            break;
        }
    }
    if (picked) {
        ++s.ran;
    }
    return picked;
}

// 묶음 하나를 돌린다. 도는 동안 group 이 지금 묶음 이름이라서 실행 파일 인자로 묶음째 고를 수 있다
template <typename Run>
void RunTestGroup(const char* group, Run&& run) {
    TestSelection& s = Selection();
    s.group = group;
    s.groups.emplace_back(group);
    run();
    s.group.clear();
}

inline void RunTestGroup(const char* group, void (*run)(int&, int&), int& passed, int& failed) {
    RunTestGroup(group, [&] { run(passed, failed); });
}

// 테스트 하나를 돌려 "PASS   이름" 또는 "FAIL   이름 (사유)" 줄을 찍고 passed/failed 를 센다. 고르지 않은 테스트(Select)는 건너뛴다
inline void RunTest(const char* name, bool (*test)(std::string&), int& passed, int& failed) {
    if (!Select(name)) {
        return;
    }
    std::string reason;
    if (test(reason)) {
        std::printf("PASS   %s\n", name);
        passed++;
    } else {
        std::printf("FAIL   %s (%s)\n", name, reason.c_str());
        failed++;
    }
}

// 파일 전체를 바이트 그대로 읽는다. 열 수 없으면 빈 문자열이다
inline std::string ReadAll(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::ostringstream buffer;
    buffer << file.rdbuf();
    return buffer.str();
}

// 런타임 오류가 없으면 참이다. 있으면 reason 에 "런타임 오류: " 뒤로 첫 오류를 "파일:줄:칸: 메시지" 로 적는다
inline bool NoRuntimeErrors(const std::vector<Diagnostic>& errors, std::string& reason) {
    if (errors.empty()) {
        return true;
    }
    reason = "런타임 오류: " + FormatDiagnostic(errors.front());
    return false;
}

}  // namespace loom::test
