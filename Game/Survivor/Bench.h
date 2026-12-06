#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace survivor {

class World;

// 적 층 비교 벤치. 같은 "플레이어 쫓기" 행동을 군체·무리·개체 층으로 같은 자리에 띄우고, 원을 그리며 걷는 플레이어를
// 정해진 틱 동안 쫓게 해 틱 비용을 잰다. 테스트도 이 시나리오를 돌려 세 층이 비슷하게 쫓는지와 명령 수가 결정적인지 본다
// (테스트는 시간 값을 보지 않는다)
enum class BenchTier { Swarm, Squad, Scripted };

struct BenchConfig {
    BenchTier tier = BenchTier::Swarm;
    int enemies = 100;
    int squadSize = 25;    // 무리 층에서 무리 하나의 구성원 수
    int warmupTicks = 60;  // 재지 않고 먼저 도는 틱
    int ticks = 600;       // 재는 틱
};

struct BenchResult {
    double stepUs = 0.0;      // World::Step 한 번의 평균 벽시계 시간(마이크로초)
    double scriptUs = 0.0;    // 그중 스크립트 틱(ScriptRuntime::Tick)의 평균
    double instructions = 0.0;  // 틱당 평균 VM 명령 수
    int64_t totalInstructions = 0;  // 재는 틱 동안의 VM 명령 수 합
    int scripts = 0;          // 재기 끝의 살아 있는 스크립트 인스턴스 수
    float startDistance = 0.0f;  // 재기 시작 때 적과 플레이어의 평균 거리
    float endDistance = 0.0f;    // 재기 끝
};

const char* BenchTierName(BenchTier tier);

// benchScripts 폴더(Game/Survivor/Bench)의 스크립트로 시나리오 하나를 돈다. 컴파일·스폰·런타임 오류면 false 와 error
bool RunBench(const std::filesystem::path& benchScripts, const BenchConfig& config, BenchResult& result, std::string& error);

// 부하 시험: 플레이어 둘레 고리에 좀비 count 마리를 황금각 나선으로 고르게 깐다. 적 상한을 보지 않으므로
// 부하를 재는 곳(프로파일러를 켠 게임, 캡처 도구의 stress 장면)에만 쓴다. 띄운 수를 돌려준다
int SpawnStressRing(World& world, int count);

}  // namespace survivor
