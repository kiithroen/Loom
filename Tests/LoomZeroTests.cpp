// LoomZero 헤드리스 테스트의 진입점. 튜닝 원본을 읽은 뒤 시스템별 테스트 파일의 묶음 함수를 순서대로 부른다.
// 테스트가 World 의 개발 API 를 쓰므로 개발 구성 전용이다
#ifndef LOOM_DEV
#error "개발 구성(Debug·RelWithDebInfo)에서만 빌드한다"
#endif

#include <cstdio>

#include "LoomZeroTestSupport.h"

void RunLoomZeroTests(int& passed, int& failed) {
    // 기대값을 튜닝 값으로 계산하므로 Data/tuning.json 을 먼저 읽는다. 못 읽으면 실패 하나로 세고 나머지를 건너뛴다
    std::string error;
    if (!loomzero::LoadTuning(fs::path(LOOM_LOOMZERO_DIR) / "Data", error)) {
        std::printf("FAIL   LoomZero/load_tuning (%s)\n", error.c_str());
        ++failed;
        return;
    }
    RunLoomZeroMoveTests(passed, failed);
    RunLoomZeroShotTests(passed, failed);
    RunLoomZeroDataTests(passed, failed);
    RunLoomZeroSlashTests(passed, failed);
    RunLoomZeroEnemyTests(passed, failed);
    RunLoomZeroBossTests(passed, failed);
    RunLoomZeroPracticeTests(passed, failed);
    RunLoomZeroPresentationTests(passed, failed);
    RunLoomZeroDodgeTests(passed, failed);
    RunLoomZeroGimmickTests(passed, failed);
    RunLoomZeroBreakTests(passed, failed);
    RunLoomZeroMidBossTests(passed, failed);
    RunLoomZeroVoltHunterTests(passed, failed);
    RunLoomZeroChipTests(passed, failed);
    RunLoomZeroCaptureTests(passed, failed);
}
