#pragma once

#include <functional>
#include <string>
#include <string_view>

#include "Loom/Compiler.h"

namespace loom {

// loom CLI 와 골든 테스트가 쓰는 덤프. 원문을 프로그램(맨 바깥 문장들) 하나로 읽는다.
// 오류는 "오류 줄:열 메시지" 로 찍는다. hadError 에 오류가 있었는지 남긴다

// loom ast: 맨 바깥 문장마다 S-식. 파싱 오류는 그 자리에 끼워 찍는다
std::string DumpAst(std::string_view source, bool* hadError = nullptr);

// loom dis: 프로그램 하나를 컴파일한 디스어셈블
std::string DumpDisassembly(std::string_view source, bool* hadError = nullptr, const CompileOptions& options = {});

// loom run: 프로그램을 돌려 print 한 값("int 7")과, nil 이 아니면 돌려준 값("반환 int 7")
std::string DumpRun(std::string_view source, bool* hadError = nullptr, const CompileOptions& options = {});

// 원문에 "---" 만 있는 줄이 있으면 그 줄로 사례를 나눠 사례마다 dump 를 부르고, 출력을 "---" 줄로 이어 붙인다.
// 사례마다 원문 전체 줄 수를 두고 다른 사례의 줄은 빈 줄로 바꾼다. 그래야 오류의 줄 번호가 파일의 줄 번호와 같다.
// 테스트 파일 하나에 사례를 여러 개 담는 데 쓴다(골든 테스트와 CLI 가 같이 쓴다)
std::string ForEachCase(std::string_view source, const std::function<std::string(const std::string&)>& dump);

}  // namespace loom
