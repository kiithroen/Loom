// 테스트 묶음 파일들이 함께 쓰는 선언. 묶음마다 RunXxxTests(passed, failed) 가 PASS/FAIL 줄을 찍고 집계한다
#pragma once

#include <filesystem>
#include <string>

#include "Loom/HeadlessTest.h"
#include "World.h"

namespace fs = std::filesystem;

using loom::test::ReadAll;
using loom::test::RunTest;

void RunCoreApiTests(int& passed, int& failed);
void RunCoreRuntimeTests(int& passed, int& failed);
void RunGameDungeonTests(int& passed, int& failed);
void RunGameCombatTests(int& passed, int& failed);
void RunGameProgressTests(int& passed, int& failed);
void RunGameFeelTests(int& passed, int& failed);
void RunGameShopTests(int& passed, int& failed);
void RunFrameworkTests(int& passed, int& failed);
void RunSideviewTests(int& passed, int& failed);
