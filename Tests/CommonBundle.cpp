// loom_tests_common: 1계층(Loom 언어·VM)과 2계층(공통 런타임·프레임워크) 테스트. 게임 코드를 링크하지 않는다

#include "TestSupport.h"

void RunTestBundle(bool update, int& passed, int& failed) {
    RunTestGroup("golden", [&] { RunGoldenTests(update, passed, failed); });
    if (update) {
        return;
    }
    RunTestGroup("core_api", RunCoreApiTests, passed, failed);
    RunTestGroup("core_runtime", RunCoreRuntimeTests, passed, failed);
    RunTestGroup("json", RunJsonTests, passed, failed);
    RunTestGroup("framework", RunFrameworkTests, passed, failed);
    RunTestGroup("framework_data", RunFrameworkDataTests, passed, failed);
    RunTestGroup("sprite_anim", RunSpriteAnimTests, passed, failed);
    RunTestGroup("tile_collision", RunTileCollisionTests, passed, failed);
    RunTestGroup("lsp", RunLspTests, passed, failed);
}
