#pragma once

// 대화창 자리(가상 해상도 캔버스 픽셀)와 터치로 선택지 고르기. 그리기(Renderer)와 앱(Main)이 같이 쓴다.
// 글자 폭은 measure(text, fontSize) 로 받는다(앱은 raylib MeasureText 를 넘기고, 테스트는 raylib 없이 돈다)

#include <algorithm>
#include <cmath>
#include <string>

#include "Framework/Input.h"
#include "World.h"

namespace game {

struct DialogueLayout {
    static constexpr int kFont = 10;
    static constexpr int kLineH = 11;
    static constexpr int kMaxLines = 3;
    static constexpr int kChoicePadTop = 4;  // 선택지 상자 위 끝에서 첫 줄 글자까지
    // 대사 상자(대사가 있을 때만 그린다)
    int boxX = 0;
    int boxY = 0;
    int boxW = 0;
    int boxH = 0;
    // 선택지 상자. 선택지가 아니면 visibleChoices 가 0 이고 크기도 0 이다
    int choiceX = 0;
    int choiceY = 0;
    int choiceW = 0;
    int choiceH = 0;
    int visibleChoices = 0;
};

// 대사 상자는 화면 아래에 가로로 길게, 선택지 상자는 그 위 오른쪽(대사가 없으면 화면 오른쪽 아래)에 보이는 선택지 수만큼 둔다
template <typename Measure>
DialogueLayout ComputeDialogueLayout(const DialogueState& dialogue, int width, int height, Measure&& measure) {
    DialogueLayout layout;
    layout.boxX = 6;
    layout.boxW = width - 12;
    layout.boxH = 12 + DialogueLayout::kLineH * DialogueLayout::kMaxLines - 4;
    layout.boxY = height - layout.boxH - 4;
    if (!dialogue.choosing) {
        return layout;
    }
    int widest = 0;
    for (const std::string& option : dialogue.prompt.options) {
        if (!option.empty()) {
            layout.visibleChoices++;
            widest = std::max(widest, static_cast<int>(measure(option.c_str(), DialogueLayout::kFont)));
        }
    }
    layout.choiceW = widest + 20;
    layout.choiceH = layout.visibleChoices * DialogueLayout::kLineH + 7;
    layout.choiceX = width - 6 - layout.choiceW;
    layout.choiceY = (dialogue.text.empty() ? height - 4 : layout.boxY - 4) - layout.choiceH;
    return layout;
}

// 선택지 상자 안의 (x, y) 가 가리키는 보이는 선택지의 인자 자리. 상자 위아래 여백은 가까운 줄에 붙인다.
// 상자 밖이거나 선택지가 아니면 -1 이다
template <typename Measure>
int DialogueChoiceAt(const DialogueState& dialogue, int width, int height, float x, float y, Measure&& measure) {
    const DialogueLayout layout = ComputeDialogueLayout(dialogue, width, height, measure);
    if (layout.visibleChoices == 0 ||
        !(x >= static_cast<float>(layout.choiceX) && x < static_cast<float>(layout.choiceX + layout.choiceW) &&
          y >= static_cast<float>(layout.choiceY) && y < static_cast<float>(layout.choiceY + layout.choiceH))) {
        return -1;
    }
    const float fromFirst = y - static_cast<float>(layout.choiceY + DialogueLayout::kChoicePadTop);
    int row = std::clamp(static_cast<int>(std::floor(fromFirst / static_cast<float>(DialogueLayout::kLineH))), 0,
                         layout.visibleChoices - 1);
    const std::vector<std::string>& options = dialogue.prompt.options;
    for (size_t i = 0; i < options.size(); ++i) {
        if (!options[i].empty() && row-- == 0) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

// 터치 탭 모드의 탭(framework::InputState::tapped)을 대화 입력에 반영한다. 선택지가 떠 있으면 탭한 줄로 답하고(Input::choice),
// 상자 밖 탭은 버린다(아무 데나 탭해서 지금 커서로 답하면 잘못 고르기 쉽다). 대사는 탭이 이미 Action 누름(attack)으로 들어와 있다
template <typename Measure>
void ApplyDialogueTap(const DialogueState& dialogue, int width, int height, const framework::InputState& input, Input& out,
                      Measure&& measure) {
    if (!input.tapped || !dialogue.active || !dialogue.choosing) {
        return;
    }
    out.attack = false;
    out.choice = DialogueChoiceAt(dialogue, width, height, input.tapX, input.tapY, measure);
}

}  // namespace game
