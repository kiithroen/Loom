// 화면 맨 아래 오류 띠. 세 게임이 로드 오류와 스크립트 런타임 오류를 같은 방식으로 보인다
#pragma once

#include <string>
#include <string_view>

#include "Framework/TextFit.h"
#include "raylib.h"

namespace framework {

// 화면 맨 아래에 높이 stripHeight 인 띠를 깔고 text 의 첫 줄을 raylib 기본 폰트로 그린다.
// 화면 폭을 넘으면 FitToWidth 로 코드 포인트 경계에서 잘라 "..." 를 붙인다. 색과 크기는 게임 화면 스타일이라 부르는 쪽이 정한다
inline void DrawErrorStrip(std::string_view text, int screenWidth, int screenHeight, int stripHeight, int fontSize,
                           Color back, Color fore) {
    constexpr int kPadX = 4;
    const std::string_view firstLine = text.substr(0, text.find('\n'));
    const std::string line = FitToWidth(firstLine, screenWidth - kPadX * 2,
                                        [fontSize](const std::string& s) { return MeasureText(s.c_str(), fontSize); });
    DrawRectangle(0, screenHeight - stripHeight, screenWidth, stripHeight, back);
    DrawText(line.c_str(), kPadX, screenHeight - stripHeight + (stripHeight - fontSize) / 2, fontSize, fore);
}

}  // namespace framework
