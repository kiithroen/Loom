#pragma once

#include <string>
#include <string_view>

namespace loom {

// loom CLI 와 골든 테스트가 쓰는 덤프. 원문을 프로그램(맨 바깥 문장들) 하나로 읽는다.
// 오류는 "오류 줄:열 메시지" 로 찍는다. hadError 에 오류가 있었는지 남긴다

// loom ast: 맨 바깥 문장마다 S-식. 파싱 오류는 그 자리에 끼워 찍는다
std::string DumpAst(std::string_view source, bool* hadError = nullptr);

// loom dis: 프로그램 하나를 컴파일한 디스어셈블
std::string DumpDisassembly(std::string_view source, bool* hadError = nullptr);

// loom run: 프로그램을 돌려 print 한 값("int 7")과, nil 이 아니면 돌려준 값("반환 int 7")
std::string DumpRun(std::string_view source, bool* hadError = nullptr);

}  // namespace loom
