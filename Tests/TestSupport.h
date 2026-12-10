// 테스트 묶음 파일들이 함께 쓰는 선언. 묶음마다 RunXxxTests(passed, failed) 가 PASS/FAIL 줄을 찍고 집계한다.
// 게임 헤더는 여기서 include 하지 않는다. 공통 테스트 실행 파일은 게임 코드를 링크하지 않는다
#pragma once

#include <filesystem>
#include <string>

#include "Loom/HeadlessTest.h"

namespace fs = std::filesystem;

using loom::test::NoRuntimeErrors;
using loom::test::ReadAll;
using loom::test::RunTest;
using loom::test::RunTestGroup;

// 실행 파일마다 하나씩 정의한다(CommonBundle.cpp, TopViewBundle.cpp, SideviewBundle.cpp, LoomZeroBundle.cpp, SurvivorBundle.cpp, RenderBundle.cpp). update 는 --update 가 주어졌는지다
void RunTestBundle(bool update, int& passed, int& failed);
// Tests/<단계>/*.loom 골든 비교. update 면 기대 파일을 다시 쓴다
void RunGoldenTests(bool update, int& passed, int& failed);

void RunCoreApiTests(int& passed, int& failed);
void RunCoreRuntimeTests(int& passed, int& failed);
void RunGameDungeonTests(int& passed, int& failed);
void RunGameCombatTests(int& passed, int& failed);
void RunGameProgressTests(int& passed, int& failed);
void RunGameFeelTests(int& passed, int& failed);
void RunGameShopTests(int& passed, int& failed);
void RunFrameworkTests(int& passed, int& failed);
void RunJsonTests(int& passed, int& failed);
void RunFrameworkDataTests(int& passed, int& failed);
void RunSpriteAnimTests(int& passed, int& failed);
void RunTileCollisionTests(int& passed, int& failed);
void RunLspTests(int& passed, int& failed);
void RunSideviewTests(int& passed, int& failed);
void RunLoomZeroTests(int& passed, int& failed);
void RunSurvivorTests(int& passed, int& failed);
void RunRenderTests(int& passed, int& failed);
