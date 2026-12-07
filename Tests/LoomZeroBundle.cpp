// loom_tests_loomzero: LoomZero(Game/LoomZero) 테스트. 골든 기대 파일이 없어 update 때는 아무것도 하지 않는다

#include "TestSupport.h"

// TestSupport.h 는 게임마다 선언을 두므로 이 대상의 실행 함수는 여기서 선언한다
void RunLoomZeroTests(int& passed, int& failed);

void RunTestBundle(bool update, int& passed, int& failed) {
    if (update) {
        return;
    }
    RunLoomZeroTests(passed, failed);
}
