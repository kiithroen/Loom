#pragma once

// 스크립트가 대기 호스트 함수로 띄우고 플레이어의 답을 기다리는 질문(대사 넘기기, 선택지)과 그 선택지 대기 호스트 함수.
// 입력을 어떻게 읽어 커서를 옮기고 답할지와 화면은 게임이 정한다. 엔진과 상관없는 임베딩 도구다(Docs/host.md "호스트 쪽 도구")

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Loom/Host.h"
#include "Loom/Value.h"

namespace loom {

// 보이는(빈 문자열이 아닌) 선택지 가운데 from 에서 step 쪽(+1 아래, -1 위)으로 처음 만나는 것의 인덱스. 끝에서 반대쪽으로 돈다.
// 보이는 선택지가 없으면 from 을 그대로 돌려준다
inline int StepVisibleOption(const std::vector<std::string>& options, int from, int step) {
    const int n = static_cast<int>(options.size());
    for (int i = 1; i <= n; ++i) {
        const int index = ((from + step * i) % n + n) % n;
        if (!options[static_cast<size_t>(index)].empty()) {
            return index;
        }
    }
    return from;
}

// 질문 하나의 상태(값 구조체).
// - options 가 비면 대사(넘기기만 받는다)다. 빈 문자열은 숨긴 선택지라 번호(스크립트 인자 자리)는 숨겨도 바뀌지 않는다
// - serial 은 질문마다 는다. 기다리는 쪽은 자기 질문의 답만 받고, 다른 질문에 밀리거나 닫히면(serial 이 바뀌면) 답을 못 받는다
struct ChoicePrompt {
    bool open = false;                 // 떠 있고 아직 답하지 않았다
    uint64_t serial = 0;
    std::vector<std::string> options;
    int cursor = 0;                    // 선택지면 커서가 가리키는 인자 자리(늘 보이는 선택지다)
    bool answered = false;

    // 새 질문을 띄우고 그 serial 을 돌려준다. 커서는 처음 보이는 선택지다
    uint64_t Ask(std::vector<std::string> next) {
        options = std::move(next);
        cursor = options.empty() ? 0 : StepVisibleOption(options, -1, 1);
        open = true;
        answered = false;
        return ++serial;
    }

    // 커서를 보이는 선택지 사이에서 step 쪽으로 옮긴다
    void MoveCursor(int step) {
        if (!options.empty()) {
            cursor = StepVisibleOption(options, cursor, step);
        }
    }

    // 떠 있는 질문에 지금 커서로 답한다
    void Answer() {
        if (!open) {
            return;
        }
        if (options.empty() ||
            (cursor >= 0 && static_cast<size_t>(cursor) < options.size() && !options[static_cast<size_t>(cursor)].empty())) {
            answered = true;
            open = false;
        }
    }

    // 떠 있는 선택지에 인자 자리 index 로 답한다(터치로 줄을 골랐을 때). 커서도 거기로 옮긴다.
    // 대사이거나 범위 밖·숨긴 선택지면 아무것도 하지 않는다
    void AnswerAt(int index) {
        if (!open || index < 0 || static_cast<size_t>(index) >= options.size() || options[static_cast<size_t>(index)].empty()) {
            return;
        }
        cursor = index;
        Answer();
    }

    // 답하지 않은 채 닫는다. serial 이 늘어 기다리던 쪽은 밀려난 것으로 본다
    void Close() {
        open = false;
        answered = false;
        ++serial;
    }
};

// name(string...) -> int 대기 호스트 함수. 선택지를 open 으로 띄우고(게임이 prompt.Ask 를 부르고 대화창 같은 제 상태를 함께 바꾼 뒤
// 그 serial 을 돌려준다) 플레이어가 답할 때까지 멈춘 다음 고른 인자 자리(0 부터)를 돌려준다. 다른 질문에 밀리면 -1,
// 모두 숨기면 런타임 오류다. 대기가 끊기면(인스턴스가 지워지는 등) 그 질문이 아직 떠 있을 때만 close 를 부른다.
// prompt 는 호스트(스크립트 런타임)보다 오래 살아야 한다
inline loom::HostFunction MakeWaitChoose(std::string name, const ChoicePrompt& prompt,
                                         std::function<uint64_t(std::vector<std::string>)> open,
                                         std::function<void()> close) {
    loom::HostFunction function{
        std::move(name),
        {loom::HostType::String},
        true,
        loom::HostType::Int,
        {},
    };
    function.paramNames = {"options"};
    function.waits = true;
    function.waitCallback = [&prompt, open = std::move(open),
                             close = std::move(close)](loom::HostWaitCall& call) -> std::optional<std::string> {
            std::vector<std::string> options;
            bool anyVisible = false;
            for (const loom::Value& option : call.args) {
                options.push_back(std::string(call.strings.GetString(option.stringId)));
                anyVisible = anyVisible || !options.back().empty();
            }
            if (!anyVisible) {
                return "보여 줄 선택지가 없다(모두 숨겼다)";
            }
            const uint64_t serial = open(std::move(options));
            call.waitUntil = [&prompt, serial](loom::Value& result) {
                if (prompt.serial != serial) {
                    result = loom::Value::Int(-1);
                    return true;
                }
                if (!prompt.answered) {
                    return false;
                }
                result = loom::Value::Int(prompt.cursor);
                return true;
            };
            call.onCancel = [&prompt, serial, close]() {
                if (prompt.serial == serial && prompt.open && close) {
                    close();
                }
            };
            return std::nullopt;
    };
    return function;
}

}  // namespace loom
