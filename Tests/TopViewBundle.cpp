// loom_tests_topview: 탑다운 샘플(Game/TopView) 테스트. 골든 기대 파일이 없어 update 때는 아무것도 하지 않는다

#include "TestSupport.h"

void RunTestBundle(bool update, int& passed, int& failed) {
    if (update) {
        return;
    }
    RunTestGroup("dungeon", RunGameDungeonTests, passed, failed);
    RunTestGroup("combat", RunGameCombatTests, passed, failed);
    RunTestGroup("progress", RunGameProgressTests, passed, failed);
    RunTestGroup("feel", RunGameFeelTests, passed, failed);
    RunTestGroup("shop", RunGameShopTests, passed, failed);
}
