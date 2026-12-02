#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

#include "Loom/Compiler.h"
#include "Loom/Host.h"

namespace loom {

// loom CLI 와 골든 테스트가 쓰는 호스트. 표준 함수(StdLib)에 테스트용 함수를 더한다.
//   print(any)               값을 "종류 값" 으로 한 줄 찍는다("int 7", "string \"hi\"")
//   Log(string, any...)      "{0}" 자리에 인자를 넣어 한 줄 찍는다
//   Assert(bool, string)     거짓이면 그 메시지로 런타임 오류를 낸다
// 찍는 것은 out 에 쌓는다. out 이 nullptr 이면 버린다(컴파일만 할 때). clock 이 있으면 줄 앞에 그 틱을 "[30] " 처럼 붙인다
void AddTestFunctions(Host& host, std::string* out, const int64_t* clock = nullptr);

// loom CLI 와 골든 테스트가 쓰는 덤프. 원문을 프로그램(맨 바깥 문장들) 하나로 읽는다.
// 오류는 "오류 줄:열 메시지" 로 찍는다. hadError 에 오류가 있었는지 남긴다

// loom ast: 맨 바깥 문장마다 S-식. 파싱 오류는 그 자리에 끼워 찍는다
std::string DumpAst(std::string_view source, bool* hadError = nullptr);

// loom dis: 프로그램 하나를 컴파일한 디스어셈블
std::string DumpDisassembly(std::string_view source, bool* hadError = nullptr, const CompileOptions& options = {});

// loom run: 프로그램을 돌려 찍은 줄(print·Log)과, nil 이 아니면 돌려준 값("반환 int 7")
// 프로그램은 트랙 하나로 돈다. wait 가 있으면 끝날 때까지 틱을 넘기며 돌린다
std::string DumpRun(std::string_view source, bool* hadError = nullptr, const CompileOptions& options = {});

// loom ticks: DumpRun 과 같되 줄마다 그 줄을 찍은 틱을 붙이고("[30] int 1"), 끝난 틱을 "[n] 끝" 으로 찍는다
std::string DumpTicks(std::string_view source, bool* hadError = nullptr, const CompileOptions& options = {});

// 원문에 "---" 만 있는 줄이 있으면 그 줄로 사례를 나눠 사례마다 dump 를 부르고, 출력을 "---" 줄로 이어 붙인다.
// 사례마다 원문 전체 줄 수를 두고 다른 사례의 줄은 빈 줄로 바꾼다. 그래야 오류의 줄 번호가 파일의 줄 번호와 같다.
// 테스트 파일 하나에 사례를 여러 개 담는 데 쓴다(골든 테스트와 CLI 가 같이 쓴다)
std::string ForEachCase(std::string_view source, const std::function<std::string(const std::string&)>& dump);

}  // namespace loom
