#pragma once

#include "Loom/Diagnostic.h"
#include "Loom/Proto.h"
#include "Loom/Value.h"

namespace loom {

struct RunResult {
    bool ok = false;
    Value value;       // ok 면 RETURN 이 돌려준 값
    Diagnostic error;  // ok 가 아니면 런타임 오류와 그 명령의 소스 자리
};

// Proto 하나를 처음부터 RETURN 까지 돌린다. 문자열 잇기의 결과는 strings 에 인터닝한다
RunResult Execute(const Proto& proto, StringPool& strings);

}  // namespace loom
