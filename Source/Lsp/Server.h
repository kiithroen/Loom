#pragma once

// Loom 언어 서버(LSP)의 프로토콜 계층. stdin/stdout 의 JSON-RPC 메시지를 읽어 분석 계층(Analysis.h)에 묻고 답한다.
// 스레드 없이 메인 루프 하나로 돈다: 메시지를 처리하고, 쌓인 입력이 없을 때만 컴파일해서 진단을 보낸다(Docs/editor.md)

#include <functional>
#include <iosfwd>

namespace loom::lsp {

struct ServerOptions {
    // 읽지 않은 입력이 더 있는가. 있으면 진단 컴파일을 미루고 메시지부터 처리한다. 비면 늘 없다고 본다
    std::function<bool()> inputPending;
    // 최대 ms 동안 입력을 기다리고, 오면 true. 타자 중의 매 글자마다 컴파일하지 않게 한다. 비면 기다리지 않는다
    std::function<bool(int ms)> waitForInput;
};

// exit 알림을 받으면 끝낸다. shutdown 을 먼저 받았으면 0, 아니면 1 을 돌려준다(LSP 규약). 입력이 끝나도 1 이다
int RunServer(std::istream& in, std::ostream& out, const ServerOptions& options = {});

}  // namespace loom::lsp
