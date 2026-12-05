#pragma once

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

// 헤드리스 테스트 러너가 함께 쓰는 도우미. 테스트 함수는 실패하면 reason 에 사유를 적고 false 를 돌려준다
namespace loom::test {

// 테스트 하나를 돌려 "PASS   이름" 또는 "FAIL   이름 (사유)" 줄을 찍고 passed/failed 를 센다
inline void RunTest(const char* name, bool (*test)(std::string&), int& passed, int& failed) {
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

}  // namespace loom::test
