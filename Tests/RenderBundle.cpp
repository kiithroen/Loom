// loom_tests_render: 2계층 그리기 GPU 테스트. 데스크톱에서 숨긴 창을 띄워 실제 GL 컨텍스트로 그린다(골든 파일 없음)

#include "TestSupport.h"

void RunTestBundle(bool update, int& passed, int& failed) {
    if (update) {
        return;
    }
    RunTestGroup("render", RunRenderTests, passed, failed);
}
