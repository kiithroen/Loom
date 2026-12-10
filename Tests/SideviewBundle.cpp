// loom_tests_sideview: 횡스크롤 샘플(Game/SideView) 테스트. 골든 기대 파일이 없어 update 때는 아무것도 하지 않는다

#include "TestSupport.h"

void RunTestBundle(bool update, int& passed, int& failed) {
    if (update) {
        return;
    }
    RunTestGroup("sideview", RunSideviewTests, passed, failed);
}
