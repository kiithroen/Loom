#pragma once

// LoomZero 의 키보드·마우스·패드 배치. 실행 파일이 AppConfig::bindings 로 넘긴다(Framework/InputBindings.h).
// 게임패드가 기준 조작이고 키보드·마우스는 같은 동작을 받는다

#include "Framework/InputBindings.h"

namespace loomzero {

// 이동은 WASD·방향키·패드 방향 버튼·왼쪽 스틱(아래는 원웨이 내려가기)이다. Action 점프, Secondary 샷(버스터, 누르고 있으면 충전),
// Roll 대시(RB 는 면 버튼으로 충전을 쥔 채 오른손 엄지를 떼지 않고 대시하는 자리), Skill 베기(세이버, 누르고 있으면 충전),
// Reset 처음부터, Reload 핫 리로드, Pause 일시정지, Mute 음소거다. Debug 는 이 게임이 쓰지 않는다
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
    b[Button::Action] = {{Key::Space, Key::Z}, {}, {Pad::RightFaceDown}};
    b[Button::Secondary] = {{Key::X}, {Mouse::Right}, {Pad::RightFaceRight}};
    b[Button::Roll] = {{Key::LeftShift, Key::C, Key::LeftControl}, {}, {Pad::RightFaceLeft, Pad::RightTrigger1}};
    b[Button::Skill] = {{Key::E, Key::V}, {Mouse::Left}, {Pad::RightFaceUp}};
    b[Button::Reset] = {{Key::R}};
    b[Button::Reload] = {{Key::F5}};
    b[Button::Pause] = {{Key::P, Key::Escape, Key::Back}, {}, {Pad::MiddleRight}};
    b[Button::Debug] = {{Key::F3}};
    b[Button::Mute] = {{Key::M}};
    return b;
}

}  // namespace loomzero
