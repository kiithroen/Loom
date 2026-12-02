#pragma once

#include "Loom/Diagnostic.h"
#include "Loom/Host.h"
#include "Loom/Proto.h"
#include "Loom/Value.h"

namespace loom {

struct RunResult {
    bool ok = false;
    Value value;       // ok 면 RETURN 이 돌려준 값
    Diagnostic error;  // ok 가 아니면 런타임 오류와 그 명령의 소스 자리
};

// 호출이 이만큼 겹치면(끝나지 않는 재귀) 멈춘다
constexpr int kMaxCallDepth = 256;

// 모듈의 main(0 번 함수)을 처음부터 그 RETURN 까지 돌린다. host 는 컴파일할 때 쓴 호스트와 같아야 한다(이름을 맞춰 본다).
// 호스트 함수가 돌려주는 문자열은 strings 에 인터닝한다(컴파일할 때 쓴 것과 같은 StringPool 이어야 한다)
RunResult Execute(const Module& module, const Host& host, StringPool& strings);

}  // namespace loom
