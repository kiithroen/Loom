// 화면 맨 아래 오류 띠와 스크립트 오류 로그. 세 게임이 로드 오류와 스크립트 런타임 오류를 같은 방식으로 보인다.
// 기본 폰트에 한글 글리프가 없어 띠에서는 한글이 '?' 로 보이므로, 오류 본문은 로그(LogScriptError)로 본다
#pragma once

#include <string>
#include <string_view>

#include "Framework/TextFit.h"
#include "Loom/Diagnostic.h"
#include "Loom/RuntimeTools.h"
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

// 스크립트 런타임 오류 하나를 호출 스택과 함께 raylib 로그(데스크톱 stdout, 안드로이드 logcat, 웹 콘솔)에 남긴다.
// ScriptRuntime::SetRuntimeErrorSink 에 그대로 건다
inline void LogScriptError(const loom::Diagnostic& d) {
    TraceLog(LOG_WARNING, "Script runtime error: %s", loom::FormatRuntimeError(d).c_str());
}

}  // namespace framework
