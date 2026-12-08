// LoomZero 헤드리스 테스트의 진입점. 시스템별 테스트 파일의 묶음 함수를 순서대로 부른다

#include "LoomZeroTestSupport.h"

void RunLoomZeroTests(int& passed, int& failed) {
    RunLoomZeroMoveTests(passed, failed);
    RunLoomZeroShotTests(passed, failed);
    RunLoomZeroDataTests(passed, failed);
    RunLoomZeroSlashTests(passed, failed);
    RunLoomZeroEnemyTests(passed, failed);
    RunLoomZeroBossTests(passed, failed);
    RunLoomZeroPracticeTests(passed, failed);
    RunLoomZeroPresentationTests(passed, failed);
    RunLoomZeroDodgeTests(passed, failed);
    RunLoomZeroMarkTests(passed, failed);
}
