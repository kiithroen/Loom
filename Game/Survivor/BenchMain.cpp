// 적 층 비교 벤치 실행 파일. 사용: loom_survivor_bench [적 수...] (기본 100 300 1000)
// 층·적 수마다 한 줄씩 마크다운 표로 찍는다. 시간은 Release 빌드로 잰 값만 쓴다(bench.bat)
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "Bench.h"

int main(int argc, char** argv) {
    std::vector<int> sizes;
    for (int i = 1; i < argc; ++i) {
        const int n = std::atoi(argv[i]);
        if (n <= 0) {
            std::fprintf(stderr, "사용: loom_survivor_bench [적 수...]\n");
            return 2;
        }
        sizes.push_back(n);
    }
    if (sizes.empty()) {
        sizes = {100, 300, 1000};
    }
#ifndef NDEBUG
    std::printf("Debug 빌드다. 시간은 참고하지 말고 bench.bat(Release)으로 잰다\n\n");
#endif
    const std::filesystem::path scripts = std::filesystem::path(LOOM_SURVIVOR_DIR) / "Bench";
    const survivor::BenchTier tiers[] = {survivor::BenchTier::Swarm, survivor::BenchTier::Squad,
                                         survivor::BenchTier::Scripted};
    survivor::BenchConfig base;
    std::printf("무리 크기 %d, 먼저 %d 틱 뒤 %d 틱을 잰다\n\n", base.squadSize, base.warmupTicks, base.ticks);
    std::printf("| 층 | 적 | 스크립트 | 틱(us) | 스크립트 틱(us) | 틱당 명령 | 적 하나당 스크립트(us) | 평균 거리(시작 -> 끝) |\n");
    std::printf("|---|---|---|---|---|---|---|---|\n");
    for (int n : sizes) {
        for (survivor::BenchTier tier : tiers) {
            survivor::BenchConfig config = base;
            config.tier = tier;
            config.enemies = n;
            survivor::BenchResult r;
            std::string error;
            if (!survivor::RunBench(scripts, config, r, error)) {
                std::fprintf(stderr, "%s %d: %s\n", survivor::BenchTierName(tier), n, error.c_str());
                return 1;
            }
            std::printf("| %s | %d | %d | %.1f | %.1f | %.0f | %.3f | %.1f -> %.1f |\n", survivor::BenchTierName(tier), n,
                        r.scripts, r.stepUs, r.scriptUs, r.instructions, r.scriptUs / n, r.startDistance,
                        r.endDistance);
        }
    }
    return 0;
}
