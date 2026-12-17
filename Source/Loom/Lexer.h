#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "Loom/Token.h"

namespace loom {

// 원문 전체를 토큰 배열로 자른다. 마지막 토큰은 늘 Eof 다.
// 오류가 나도 멈추지 않는다. 그 자리에 Error 토큰을 넣고 다음 글자부터 이어 간다.
// 토큰의 text 는 source 를 가리키므로 source 가 토큰보다 오래 살아야 한다
std::vector<Token> Lex(std::string_view source, int file = -1);

// text 가 Lex 의 키워드 표에 있는 철자인가(이름으로 쓸 수 없다). 언어 서버의 이름 바꾸기 검사가 같은 표를 쓴다
bool IsKeyword(std::string_view text);

// 토큰을 한 줄에 하나씩 "줄:열 종류 원문" 으로 찍는다(loom tokens, 골든 테스트)
std::string DumpTokens(const std::vector<Token>& tokens);

}  // namespace loom
