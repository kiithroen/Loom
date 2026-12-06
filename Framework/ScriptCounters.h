// 스크립트 스케줄러 통계를 프로파일러 카운터로 남기는 도우미. 게임마다 같은 두 카운터 이름을 쓰게 한다
#pragma once

#include <cstdint>

#include "Framework/Profiler.h"
#include "Loom/Scheduler.h"

namespace framework {

// sched 의 마지막 틱 통계를 "script instances"·"script instructions" 카운터로 남긴다. sched 가 없으면(로드 전) 그대로 둔다
inline void SetScriptCounters(const loom::Scheduler* sched) {
    if (!sched) {
        return;
    }
    Profiler& prof = Profiler::Instance();
    prof.SetCounter("script instances", static_cast<int64_t>(sched->LastTickStats().activeInstances));
    prof.SetCounter("script instructions", static_cast<int64_t>(sched->LastTickStats().instructionsExecuted));
}

}  // namespace framework
