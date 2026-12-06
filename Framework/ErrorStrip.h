// 화면 맨 아래 오류 띠와 스크립트 오류 로그. 세 게임이 로드 오류와 스크립트 런타임 오류를 같은 방식으로 보인다.
// 띠는 한글 디버그 글꼴(DebugFont.h)로 첫 줄만 보이므로, 호출 스택까지 담긴 오류 전문은 로그(LogScriptError)로 본다
#pragma once

#include <string>
#include <string_view>

#include "Framework/DebugFont.h"
#include "Framework/TextFit.h"
#include "Loom/Diagnostic.h"
#include "Loom/RuntimeTools.h"
#include "raylib.h"

namespace framework {

// 오류 띠의 높이(픽셀). 디버그 글꼴 한 줄 위아래에 2픽셀씩 둔다
inline int ErrorStripHeight() { return DebugTextHeight() + 4; }

// 화면 맨 아래에 높이 ErrorStripHeight() 인 띠를 깔고 text 의 첫 줄을 디버그 글꼴로 그린다.
// 화면 폭을 넘으면 FitToWidth 로 코드 포인트 경계에서 잘라 "..." 를 붙인다. 색은 게임 화면 스타일이라 부르는 쪽이 정한다
inline void DrawErrorStrip(std::string_view text, int screenWidth, int screenHeight, Color back, Color fore) {
    constexpr int kPadX = 4;
    const int stripHeight = ErrorStripHeight();
    const std::string_view firstLine = text.substr(0, text.find('\n'));
    const std::string line =
        FitToWidth(firstLine, screenWidth - kPadX * 2, [](const std::string& s) { return MeasureDebugText(s.c_str()); });
    DrawRectangle(0, screenHeight - stripHeight, screenWidth, stripHeight, back);
    DrawDebugText(line.c_str(), kPadX, screenHeight - stripHeight + (stripHeight - DebugTextHeight()) / 2, fore);
}

// 스크립트 런타임 오류 하나를 호출 스택과 함께 raylib 로그(데스크톱 stdout, 안드로이드 logcat, 웹 콘솔)에 남긴다.
// ScriptRuntime::SetRuntimeErrorSink 에 그대로 건다
inline void LogScriptError(const loom::Diagnostic& d) {
    TraceLog(LOG_WARNING, "Script runtime error: %s", loom::FormatRuntimeError(d).c_str());
}

}  // namespace framework
