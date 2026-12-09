#pragma once

// 횡스크롤 샘플의 키보드·마우스·패드 배치. 실행 파일이 AppConfig::bindings 로 넘긴다(Framework/InputBindings.h)

#include "Framework/InputBindings.h"

namespace sideview {

// 이동은 WASD·방향키·패드 방향 버튼·왼쪽 스틱(아래를 누른 채 대시하면 슬라이드)이다. Action 점프, Secondary 샷, Roll 대시,
// Skill 프로파일러 부하 시험, Reset 처음부터, Reload 핫 리로드, Pause 일시정지다. Debug·Mute 는 이 게임이 쓰지 않는다
inline framework::InputBindings ControlBindings() {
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

}  // namespace sideview
