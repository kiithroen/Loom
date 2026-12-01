#pragma once

#include <functional>

#include "Loom/Diagnostic.h"
#include "Loom/Proto.h"
#include "Loom/Value.h"

namespace loom {

struct RunResult {
    bool ok = false;
    Value value;       // ok 면 RETURN 이 돌려준 값
    Diagnostic error;  // ok 가 아니면 런타임 오류와 그 명령의 소스 자리
};

// PRINT 명령이 값을 넘기는 곳. 호스트 함수 단계에서 PRINT 와 함께 없앤다
using PrintSink = std::function<void(const Value&)>;

// Proto 하나를 처음부터 RETURN 까지 돌린다
RunResult Execute(const Proto& proto, const PrintSink& print = {});

}  // namespace loom
