#pragma once

#include <string>
#include <string_view>

namespace loom {

// loom CLI 와 골든 테스트가 쓰는 덤프. 모두 원문을 "식; 식; …" 으로 읽어 식마다 결과를 찍고,
// 오류는 그 자리에 "오류 줄:열 메시지" 로 찍는다. hadError 에 오류가 있었는지 남긴다

// loom ast: 식마다 S-식
std::string DumpExpressions(std::string_view source, bool* hadError = nullptr);

// loom dis: 식마다 S-식 머리줄과 디스어셈블
std::string DumpDisassembly(std::string_view source, bool* hadError = nullptr);

// loom run: 식마다 컴파일해 돌린 값("int 7")
std::string DumpRun(std::string_view source, bool* hadError = nullptr);

}  // namespace loom
