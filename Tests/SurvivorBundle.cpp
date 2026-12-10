// loom_tests_survivor: 서바이버 샘플(Game/Survivor) 테스트. 골든 기대 파일이 없어 update 때는 아무것도 하지 않는다

#include "TestSupport.h"

void RunTestBundle(bool update, int& passed, int& failed) {
    if (update) {
        return;
    }
    RunTestGroup("survivor", RunSurvivorTests, passed, failed);
}
