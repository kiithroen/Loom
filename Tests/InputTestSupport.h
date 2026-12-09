// 입력 바인딩 테스트가 같이 쓰는 가짜 장치(framework::InputDevices), 표 비교 도우미와 샘플 게임 배치. 게임 헤더는 include 하지 않는다
#pragma once

#include <cstddef>
#include <map>
#include <string>

#include "Framework/InputBindings.h"

namespace input_test {

// 정한 키·버튼만 그 상태이고 나머지는 떼어 있는 장치. pad 가 거짓이면 패드가 없다
struct FakeDevices {
    std::map<framework::Key, framework::ButtonEdges> keys;
    std::map<framework::Mouse, framework::ButtonEdges> mouse;
    std::map<framework::Pad, framework::ButtonEdges> padButtons;
    bool pad = false;
    framework::StickTilt leftStick;
    framework::StickTilt rightStick;

    framework::ButtonEdges KeyState(framework::Key key) const { return Find(keys, key); }
    framework::ButtonEdges MouseState(framework::Mouse button) const { return Find(mouse, button); }
    bool PadAvailable() const { return pad; }
    framework::ButtonEdges PadState(framework::Pad button) const { return Find(padButtons, button); }
    framework::StickTilt PadStickTilt(framework::PadStick stick) const {
        switch (stick) {
            case framework::PadStick::Left:
                return leftStick;
            case framework::PadStick::Right:
                return rightStick;
            case framework::PadStick::None:
                break;
        }
        return {};
    }

private:
    template <typename Code>
    static framework::ButtonEdges Find(const std::map<Code, framework::ButtonEdges>& states, Code code) {
        const auto it = states.find(code);
        return it == states.end() ? framework::ButtonEdges{} : it->second;
    }
};
static_assert(framework::InputDevices<FakeDevices>);

inline constexpr framework::ButtonEdges kHeld{true, false, false};
inline constexpr framework::ButtonEdges kPressed{true, true, false};
inline constexpr framework::ButtonEdges kReleased{false, false, true};

// 실패 까닭에 쓰는 버튼 이름(ButtonIndex 순서)
inline const char* ButtonName(size_t index) {
    constexpr const char* kNames[framework::kButtonCount] = {"Action", "Secondary", "Reset", "Reload", "Pause",
                                                             "Debug",  "Mute",      "Roll",  "Skill"};
    return index < framework::kButtonCount ? kNames[index] : "?";
}

// 두 표에서 처음 다른 칸의 이름(예: "Action.mouse"). 같으면 빈 문자열이다
inline std::string FirstDifference(const framework::InputBindings& got, const framework::InputBindings& want) {
    const struct {
        const char* name;
        const framework::AxisBinding& got;
        const framework::AxisBinding& want;
    } axes[] = {{"left", got.left, want.left}, {"right", got.right, want.right}, {"up", got.up, want.up}, {"down", got.down, want.down}};
    for (const auto& axis : axes) {
        if (axis.got.keys != axis.want.keys) return std::string(axis.name) + ".keys";
        if (axis.got.pad != axis.want.pad) return std::string(axis.name) + ".pad";
    }
    if (got.moveStick != want.moveStick) return "moveStick";
    for (size_t i = 0; i < framework::kButtonCount; ++i) {
        const framework::ButtonBinding& g = got.buttons[i];
        const framework::ButtonBinding& w = want.buttons[i];
        if (g.keys != w.keys) return std::string(ButtonName(i)) + ".keys";
        if (g.mouse != w.mouse) return std::string(ButtonName(i)) + ".mouse";
        if (g.pad != w.pad) return std::string(ButtonName(i)) + ".pad";
    }
    return got == want ? std::string() : std::string("?");
}

// 샘플 게임 셋(탑다운·횡스크롤·서바이버)의 배치. 각 게임 테스트가 그 게임의 ControlBindings 와 맞춰 본다
inline framework::InputBindings SampleLayout() {
    using framework::Button;
    using framework::Key;
    using framework::Mouse;
    using framework::Pad;
    framework::InputBindings b;
    b.left = {{Key::A, Key::Left}, {Pad::LeftFaceLeft}};
    b.right = {{Key::D, Key::Right}, {Pad::LeftFaceRight}};
    b.up = {{Key::W, Key::Up}, {Pad::LeftFaceUp}};
    b.down = {{Key::S, Key::Down}, {Pad::LeftFaceDown}};
    b.moveStick = framework::PadStick::Left;
    b[Button::Action] = {{Key::Space, Key::Z}, {Mouse::Left}, {Pad::RightFaceDown}};
    b[Button::Secondary] = {{Key::X}, {Mouse::Right}, {Pad::RightFaceRight}};
    b[Button::Roll] = {{Key::LeftShift, Key::C, Key::LeftControl}, {}, {Pad::RightFaceLeft, Pad::RightTrigger1}};
    b[Button::Skill] = {{Key::E, Key::V}, {}, {Pad::RightFaceUp}};
    b[Button::Reset] = {{Key::R}};
    b[Button::Reload] = {{Key::F5}};
    b[Button::Pause] = {{Key::P, Key::Escape, Key::Back}, {}, {Pad::MiddleRight}};
    b[Button::Debug] = {{Key::F3}};
    b[Button::Mute] = {{Key::M}};
    return b;
}

}  // namespace input_test
