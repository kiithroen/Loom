#include "Bench.h"

#include <chrono>
#include <cmath>
#include <string_view>

#include "Tuning.h"
#include "World.h"

namespace survivor {

namespace {

constexpr std::string_view kBenchKind = "Zombie";
constexpr std::string_view kSquadScript = "BenchSquad";
constexpr std::string_view kChaserScript = "BenchChaser";
// 적을 까는 원판. 플레이어가 도는 원과 합쳐도 relocateDistance 안이라 멀어진 적 옮기기가 일어나지 않는다
constexpr float kInnerRadius = 40.0f;
constexpr float kOuterRadius = 180.0f;
constexpr float kGoldenAngle = 2.39996323f;
// 플레이어가 한 바퀴 도는 틱
constexpr float kLoopTicks = 240.0f;
// 부하 시험 좀비를 까는 고리의 안쪽·바깥 반지름(플레이어에서)
constexpr float kStressInner = 60.0f;
constexpr float kStressOuter = 160.0f;

int BenchKind() {
    for (size_t i = 0; i < kEnemyKinds.size(); ++i) {
        if (kEnemyKinds[i].name == kBenchKind) {
            return static_cast<int>(i);
        }
    }
    return 0;
}

float MeanDistance(const World& world) {
    double sum = 0.0;
    int count = 0;
    const Player& p = world.PlayerState();
    for (const Enemy& e : world.Enemies()) {
        sum += std::sqrt((e.x - p.x) * (e.x - p.x) + (e.y - p.y) * (e.y - p.y));
        count++;
    }
    return count > 0 ? static_cast<float>(sum / count) : 0.0f;
}

// 층마다 같은 자리(황금각 나선으로 원판을 고르게 채운다)에 같은 종류를 띄운다. 무리 층은 나선 순서로 squadSize 씩 묶는다
bool SpawnTier(World& world, const BenchConfig& config, std::string& error) {
    const int kind = BenchKind();
    int squad = -1;
    for (int i = 0; i < config.enemies; ++i) {
        const float t = std::sqrt((static_cast<float>(i) + 0.5f) / static_cast<float>(config.enemies));
        const float r = kInnerRadius + (kOuterRadius - kInnerRadius) * t;
        const float a = kGoldenAngle * static_cast<float>(i);
        const float x = std::cos(a) * r;
        const float y = std::sin(a) * r;
        int index = -1;
        switch (config.tier) {
            case BenchTier::Swarm:
                index = world.SpawnEnemy(kind, x, y);
                break;
            case BenchTier::Squad:
                if (i % config.squadSize == 0) {
                    squad = world.CreateSquad(kSquadScript, kind);
                }
                index = world.SpawnSquadMember(squad, x, y, a);
                break;
            case BenchTier::Scripted:
                index = world.SpawnScriptedEnemy(kChaserScript, kind, x, y);
                break;
        }
        if (index < 0) {
            error = std::string("적을 띄우지 못했다: ") + BenchTierName(config.tier);
            return false;
        }
    }
    return true;
}

}  // namespace

const char* BenchTierName(BenchTier tier) {
    switch (tier) {
        case BenchTier::Swarm:
            return "군체";
        case BenchTier::Squad:
            return "무리";
        case BenchTier::Scripted:
            return "개체";
    }
    return "?";
}

bool RunBench(const std::filesystem::path& benchScripts, const BenchConfig& config, BenchResult& result, std::string& error) {
    result = {};
    if (config.enemies <= 0 || config.squadSize <= 0 || config.ticks <= 0) {
        error = "적 수·무리 크기·재는 틱은 1 이상이어야 한다";
        return false;
    }
    World world;
    world.SetSeed(1);
    if (!world.LoadScripts(benchScripts, error)) {
        return false;
    }
    world.SetGodMode(true);
    if (!SpawnTier(world, config, error)) {
        return false;
    }

    const float omega = 6.2831853f / kLoopTicks;
    int tick = 0;
    auto step = [&]() {
        Input in;
        in.moveX = std::cos(static_cast<float>(tick) * omega);
        in.moveY = std::sin(static_cast<float>(tick) * omega);
        ++tick;
        world.Step(in);
    };
    for (int i = 0; i < config.warmupTicks; ++i) {
        step();
    }
    result.startDistance = MeanDistance(world);
    int64_t stepNs = 0;
    int64_t scriptNs = 0;
    for (int i = 0; i < config.ticks; ++i) {
        const auto start = std::chrono::steady_clock::now();
        step();
        stepNs += std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count();
        scriptNs += world.LastScriptTickNs();
        result.totalInstructions += world.ScriptScheduler()->LastTickStats().instructionsExecuted;
    }
    if (!world.RuntimeErrors().empty()) {
        error = "런타임 오류: " + loom::FormatDiagnostic(world.RuntimeErrors().front());
        return false;
    }
    const double ticks = static_cast<double>(config.ticks);
    result.stepUs = static_cast<double>(stepNs) / ticks / 1000.0;
    result.scriptUs = static_cast<double>(scriptNs) / ticks / 1000.0;
    result.instructions = static_cast<double>(result.totalInstructions) / ticks;
    result.scripts = world.ScriptScheduler()->LastTickStats().activeInstances;
    result.endDistance = MeanDistance(world);
    return true;
}

int SpawnStressRing(World& world, int count) {
    const int kind = BenchKind();
    const Player& p = world.PlayerState();
    const float px = p.x;
    const float py = p.y;
    int spawned = 0;
    for (int i = 0; i < count; ++i) {
        const float t = (static_cast<float>(i) + 0.5f) / static_cast<float>(count);
        const float r = kStressInner + (kStressOuter - kStressInner) * t;
        const float a = kGoldenAngle * static_cast<float>(i);
        if (world.SpawnEnemy(kind, px + std::cos(a) * r, py + std::sin(a) * r) >= 0) {
            ++spawned;
        }
    }
    return spawned;
}

}  // namespace survivor
