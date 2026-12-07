// loom_tests_common: 1계층(Loom 언어·VM)과 2계층(공통 런타임·프레임워크) 테스트. 게임 코드를 링크하지 않는다

#include "TestSupport.h"

void RunTestBundle(bool update, int& passed, int& failed) {
    RunGoldenTests(update, passed, failed);
    if (update) {
        return;
    }
    RunCoreApiTests(passed, failed);
    RunCoreRuntimeTests(passed, failed);
    RunJsonTests(passed, failed);
    RunFrameworkTests(passed, failed);
    RunFrameworkDataTests(passed, failed);
    RunSpriteAnimTests(passed, failed);
    RunTileCollisionTests(passed, failed);
    RunLspTests(passed, failed);
}
