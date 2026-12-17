#pragma once

#include "Loom/Api.h"

#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Loom/Diagnostic.h"
#include "Loom/Host.h"
#include "Loom/Proto.h"
#include "Loom/Value.h"

namespace loom {

struct CompileOptions {
    int tickRate = kDefaultTickRate;  // 초 리터럴(0.5s)을 틱으로 바꿀 때 곱한다
    bool foldConstants = true;  // 상수 식을 컴파일 타임에 계산한다. 끄면 VM 이 계산한다(loom dis --no-fold, 테스트)
    // private 맨 바깥 상수·상수 배열도 내부 이름(__private#<파일 번호>#이름)으로 Module::constants 에 남긴다(언어 서버가 값을 보인다)
    bool exportPrivateConstants = false;
};

struct CompileResult {
    std::unique_ptr<Module> module;  // 오류가 있으면 비었다
    std::vector<Diagnostic> diagnostics;
};

struct SourceUnit {
    std::string name;         // 오류·스택 트레이스에 보일 파일 이름
    std::string_view source;  // 원문. CompileUnits 가 끝날 때까지 살아 있어야 한다
    // 레이어 번호(0: 기본 스크립트, 1 이상: 모드 레이어 순서). 선언은 낮은 레이어부터 모으므로 이름이 겹치면
    // 높은 레이어(모드) 쪽 선언이 중복 오류를 받는다
    int layer = 0;
};

// 단일 소스 문자열을 Lex → Parse → Compile 하여 Module 하나로 컴파일한다.
LOOM_API CompileResult CompileSource(std::string_view source, StringPool& strings, const Host& host,
                            const CompileOptions& options = {});

// 여러 소스 파일을 Lex → Parse → Compile 하여 Module 하나로 합친다.
// 모든 파일의 맨 바깥 함수와 스크립트는 하나의 이름 공간을 공유한다.
// 맨 바깥 문장들은 파일 순서대로 main(0 번)에 이어 붙는다.
// 파싱 오류가 있으면 컴파일을 건너뛰고 모든 파일의 파싱 오류를 파일 순서대로 돌려준다.
LOOM_API CompileResult CompileUnits(std::span<const SourceUnit> units, StringPool& strings, const Host& host,
                           const CompileOptions& options = {});

}  // namespace loom
