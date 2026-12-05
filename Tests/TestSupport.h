// 테스트 묶음 파일들이 함께 쓰는 선언. 묶음마다 RunXxxTests(passed, failed) 가 PASS/FAIL 줄을 찍고 집계한다
#pragma once

#include <cstdio>
#include <filesystem>
#include <string>

#include "World.h"

namespace fs = std::filesystem;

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

// 파일 전체를 바이트 그대로 읽는다
std::string ReadAll(const fs::path& path);

void RunCoreApiTests(int& passed, int& failed);
void RunCoreRuntimeTests(int& passed, int& failed);
void RunGameDungeonTests(int& passed, int& failed);
void RunGameCombatTests(int& passed, int& failed);
void RunGameProgressTests(int& passed, int& failed);
void RunGameFeelTests(int& passed, int& failed);
