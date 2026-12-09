#pragma once

// 키보드·마우스·패드 바인딩 표와, 표대로 장치를 읽어 InputState 를 만드는 순수 함수(헤더만, raylib 없음).
// 어떤 키가 무슨 뜻인지는 게임이 정해 AppConfig::bindings 로 넘긴다. 프레임워크는 표의 형식과 읽기만 맡고 기본 배치를 두지 않는다.
// 장치 코드 값은 raylib 의 KeyboardKey·MouseButton·GamepadButton 과 같고 App.cpp 가 static_assert 로 맞춘다

#include <array>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <vector>

#include "Framework/Input.h"

namespace framework {

// 키보드 키 목록. ENTRY(이름, raylib 의 KEY_ 뒤 이름, 값)
#define LOOM_INPUT_KEYS(ENTRY)              \
    ENTRY(Apostrophe, APOSTROPHE, 39)       \
    ENTRY(Comma, COMMA, 44)                 \
    ENTRY(Minus, MINUS, 45)                 \
    ENTRY(Period, PERIOD, 46)               \
    ENTRY(Slash, SLASH, 47)                 \
    ENTRY(Zero, ZERO, 48)                   \
    ENTRY(One, ONE, 49)                     \
    ENTRY(Two, TWO, 50)                     \
    ENTRY(Three, THREE, 51)                 \
    ENTRY(Four, FOUR, 52)                   \
    ENTRY(Five, FIVE, 53)                   \
    ENTRY(Six, SIX, 54)                     \
    ENTRY(Seven, SEVEN, 55)                 \
    ENTRY(Eight, EIGHT, 56)                 \
    ENTRY(Nine, NINE, 57)                   \
    ENTRY(Semicolon, SEMICOLON, 59)         \
    ENTRY(Equal, EQUAL, 61)                 \
    ENTRY(A, A, 65)                         \
    ENTRY(B, B, 66)                         \
    ENTRY(C, C, 67)                         \
    ENTRY(D, D, 68)                         \
    ENTRY(E, E, 69)                         \
    ENTRY(F, F, 70)                         \
    ENTRY(G, G, 71)                         \
    ENTRY(H, H, 72)                         \
    ENTRY(I, I, 73)                         \
    ENTRY(J, J, 74)                         \
    ENTRY(K, K, 75)                         \
    ENTRY(L, L, 76)                         \
    ENTRY(M, M, 77)                         \
    ENTRY(N, N, 78)                         \
    ENTRY(O, O, 79)                         \
    ENTRY(P, P, 80)                         \
    ENTRY(Q, Q, 81)                         \
    ENTRY(R, R, 82)                         \
    ENTRY(S, S, 83)                         \
    ENTRY(T, T, 84)                         \
    ENTRY(U, U, 85)                         \
    ENTRY(V, V, 86)                         \
    ENTRY(W, W, 87)                         \
    ENTRY(X, X, 88)                         \
    ENTRY(Y, Y, 89)                         \
    ENTRY(Z, Z, 90)                         \
    ENTRY(LeftBracket, LEFT_BRACKET, 91)    \
    ENTRY(Backslash, BACKSLASH, 92)         \
    ENTRY(RightBracket, RIGHT_BRACKET, 93)  \
    ENTRY(Grave, GRAVE, 96)                 \
    ENTRY(Space, SPACE, 32)                 \
    ENTRY(Escape, ESCAPE, 256)              \
    ENTRY(Enter, ENTER, 257)                \
    ENTRY(Tab, TAB, 258)                    \
    ENTRY(Backspace, BACKSPACE, 259)        \
    ENTRY(Insert, INSERT, 260)              \
    ENTRY(Delete, DELETE, 261)              \
    ENTRY(Right, RIGHT, 262)                \
    ENTRY(Left, LEFT, 263)                  \
    ENTRY(Down, DOWN, 264)                  \
    ENTRY(Up, UP, 265)                      \
    ENTRY(PageUp, PAGE_UP, 266)             \
    ENTRY(PageDown, PAGE_DOWN, 267)         \
    ENTRY(Home, HOME, 268)                  \
    ENTRY(End, END, 269)                    \
    ENTRY(CapsLock, CAPS_LOCK, 280)         \
    ENTRY(ScrollLock, SCROLL_LOCK, 281)     \
    ENTRY(NumLock, NUM_LOCK, 282)           \
    ENTRY(PrintScreen, PRINT_SCREEN, 283)   \
    ENTRY(Pause, PAUSE, 284)                \
    ENTRY(F1, F1, 290)                      \
    ENTRY(F2, F2, 291)                      \
    ENTRY(F3, F3, 292)                      \
    ENTRY(F4, F4, 293)                      \
    ENTRY(F5, F5, 294)                      \
    ENTRY(F6, F6, 295)                      \
    ENTRY(F7, F7, 296)                      \
    ENTRY(F8, F8, 297)                      \
    ENTRY(F9, F9, 298)                      \
    ENTRY(F10, F10, 299)                    \
    ENTRY(F11, F11, 300)                    \
    ENTRY(F12, F12, 301)                    \
    ENTRY(LeftShift, LEFT_SHIFT, 340)       \
    ENTRY(LeftControl, LEFT_CONTROL, 341)   \
    ENTRY(LeftAlt, LEFT_ALT, 342)           \
    ENTRY(LeftSuper, LEFT_SUPER, 343)       \
    ENTRY(RightShift, RIGHT_SHIFT, 344)     \
    ENTRY(RightControl, RIGHT_CONTROL, 345) \
    ENTRY(RightAlt, RIGHT_ALT, 346)         \
    ENTRY(RightSuper, RIGHT_SUPER, 347)     \
    ENTRY(KbMenu, KB_MENU, 348)             \
    ENTRY(Kp0, KP_0, 320)                   \
    ENTRY(Kp1, KP_1, 321)                   \
    ENTRY(Kp2, KP_2, 322)                   \
    ENTRY(Kp3, KP_3, 323)                   \
    ENTRY(Kp4, KP_4, 324)                   \
    ENTRY(Kp5, KP_5, 325)                   \
    ENTRY(Kp6, KP_6, 326)                   \
    ENTRY(Kp7, KP_7, 327)                   \
    ENTRY(Kp8, KP_8, 328)                   \
    ENTRY(Kp9, KP_9, 329)                   \
    ENTRY(KpDecimal, KP_DECIMAL, 330)       \
    ENTRY(KpDivide, KP_DIVIDE, 331)         \
    ENTRY(KpMultiply, KP_MULTIPLY, 332)     \
    ENTRY(KpSubtract, KP_SUBTRACT, 333)     \
    ENTRY(KpAdd, KP_ADD, 334)               \
    ENTRY(KpEnter, KP_ENTER, 335)           \
    ENTRY(KpEqual, KP_EQUAL, 336)           \
    ENTRY(Back, BACK, 4)                    \
    ENTRY(Menu, MENU, 5)                    \
    ENTRY(VolumeUp, VOLUME_UP, 24)          \
    ENTRY(VolumeDown, VOLUME_DOWN, 25)

// 마우스 버튼 목록. ENTRY(이름, raylib 의 MOUSE_BUTTON_ 뒤 이름, 값)
#define LOOM_INPUT_MOUSE_BUTTONS(ENTRY) \
    ENTRY(Left, LEFT, 0)                \
    ENTRY(Right, RIGHT, 1)              \
    ENTRY(Middle, MIDDLE, 2)            \
    ENTRY(Side, SIDE, 3)                \
    ENTRY(Extra, EXTRA, 4)              \
    ENTRY(Forward, FORWARD, 5)          \
    ENTRY(Back, BACK, 6)

// 패드 버튼 목록. ENTRY(이름, raylib 의 GAMEPAD_BUTTON_ 뒤 이름, 값). 오른쪽 면 버튼은 Xbox 배치로 아래 A, 오른쪽 B, 왼쪽 X, 위 Y 이고
// RightTrigger1 은 RB, MiddleRight 는 Start 다
#define LOOM_INPUT_PAD_BUTTONS(ENTRY)          \
    ENTRY(LeftFaceUp, LEFT_FACE_UP, 1)         \
    ENTRY(LeftFaceRight, LEFT_FACE_RIGHT, 2)   \
    ENTRY(LeftFaceDown, LEFT_FACE_DOWN, 3)     \
    ENTRY(LeftFaceLeft, LEFT_FACE_LEFT, 4)     \
    ENTRY(RightFaceUp, RIGHT_FACE_UP, 5)       \
    ENTRY(RightFaceRight, RIGHT_FACE_RIGHT, 6) \
    ENTRY(RightFaceDown, RIGHT_FACE_DOWN, 7)   \
    ENTRY(RightFaceLeft, RIGHT_FACE_LEFT, 8)   \
    ENTRY(LeftTrigger1, LEFT_TRIGGER_1, 9)     \
    ENTRY(LeftTrigger2, LEFT_TRIGGER_2, 10)    \
    ENTRY(RightTrigger1, RIGHT_TRIGGER_1, 11)  \
    ENTRY(RightTrigger2, RIGHT_TRIGGER_2, 12)  \
    ENTRY(MiddleLeft, MIDDLE_LEFT, 13)         \
    ENTRY(Middle, MIDDLE, 14)                  \
    ENTRY(MiddleRight, MIDDLE_RIGHT, 15)       \
    ENTRY(LeftThumb, LEFT_THUMB, 16)           \
    ENTRY(RightThumb, RIGHT_THUMB, 17)

#define LOOM_INPUT_ENUM_VALUE(name, raylibName, value) name = value,

// 키보드 키. Back 은 안드로이드 뒤로 가기다(raylib 이 OS 에 넘기지 않고 키로만 남기므로 게임이 묶지 않으면 아무 일도 하지 않는다)
enum class Key : int { LOOM_INPUT_KEYS(LOOM_INPUT_ENUM_VALUE) };
enum class Mouse : int { LOOM_INPUT_MOUSE_BUTTONS(LOOM_INPUT_ENUM_VALUE) };
// 패드 버튼. 패드는 0번 하나만 읽는다
enum class Pad : int { LOOM_INPUT_PAD_BUTTONS(LOOM_INPUT_ENUM_VALUE) };

#undef LOOM_INPUT_ENUM_VALUE

// 이동 축에 더할 패드 아날로그 스틱
enum class PadStick { None, Left, Right };

// 패드 아날로그 스틱이 축마다 절댓값으로 이 값을 넘어야 그 축 값을 이동 축에 더한다
inline constexpr float kPadStickDeadZone = 0.25f;

// 이동 축 한 방향에 묶인 입력. 키보드에서 하나라도 눌려 있으면 1, 패드 버튼에서 하나라도 눌려 있으면 1 을 따로 더한다
struct AxisBinding {
    std::vector<Key> keys;
    std::vector<Pad> pad;

    bool operator==(const AxisBinding&) const = default;
};

// 공용 버튼 하나에 묶인 입력. 묶인 것 가운데 하나라도 눌리면 버튼이 눌린다(down·pressed·released 를 각각 OR 한다)
struct ButtonBinding {
    std::vector<Key> keys;
    std::vector<Mouse> mouse;
    std::vector<Pad> pad;

    bool operator==(const ButtonBinding&) const = default;
};

// 게임 하나의 바인딩 표. 비어 있으면(기본값) 키보드·마우스·패드는 아무 입력도 내지 않는다. 같은 키를 여러 버튼에 묶으면 모두 눌린다
// (겹침을 막지 않는다). 플레이어 리매핑은 게임이 이 표를 바꿔 넘기는 식으로 얹는다
struct InputBindings {
    AxisBinding left;
    AxisBinding right;
    AxisBinding up;
    AxisBinding down;
    // 이동 축에 더할 패드 스틱. None 이면 스틱을 읽지 않는다
    PadStick moveStick = PadStick::None;
    // ButtonIndex 순서로 버튼마다 한 칸
    std::array<ButtonBinding, kButtonCount> buttons{};

    ButtonBinding& operator[](Button b) { return buttons[ButtonIndex(b)]; }
    const ButtonBinding& operator[](Button b) const { return buttons[ButtonIndex(b)]; }

    bool operator==(const InputBindings&) const = default;
};

// 장치 버튼 하나의 이번 프레임 상태. pressed·released 는 이번 프레임에 바뀐 에지다
struct ButtonEdges {
    bool down = false;
    bool pressed = false;
    bool released = false;
};

// 패드 아날로그 스틱의 기울기(축마다 -1 ~ 1, y 는 아래가 +)
struct StickTilt {
    float x = 0.0f;
    float y = 0.0f;
};

// ReadBindings 가 장치를 묻는 방식. 실행 파일은 raylib 을 읽고(App.cpp), 테스트는 가짜 장치를 넘긴다
template <typename T>
concept InputDevices = requires(const T& d, Key key, Mouse mouse, Pad pad, PadStick stick) {
    { d.KeyState(key) } -> std::same_as<ButtonEdges>;
    { d.MouseState(mouse) } -> std::same_as<ButtonEdges>;
    { d.PadAvailable() } -> std::same_as<bool>;
    { d.PadState(pad) } -> std::same_as<ButtonEdges>;
    { d.PadStickTilt(stick) } -> std::same_as<StickTilt>;
};

// 표대로 장치를 읽어 InputState 를 만든다. readKeyboard·readMouse 가 거짓이면 그 장치를 보지 않고(디버그 UI 가 잡았거나 터치 오버레이가
// 켜져 마우스 왼쪽이 터치 점일 때), 패드는 있으면 늘 읽는다. 이동 축은 키보드 방향 키, 스틱(데드존을 넘은 축 값), 패드 방향 버튼 순으로
// 더한 합이고 자르지 않는다(호출자가 터치 스틱까지 더한 뒤 [-1, 1] 로 자른다). 탭과 터치 버튼은 채우지 않는다
template <InputDevices Devices>
InputState ReadBindings(const InputBindings& bindings, const Devices& devices, bool readKeyboard, bool readMouse) {
    InputState state{};
    const bool pad = devices.PadAvailable();
    auto anyKeyDown = [&](const std::vector<Key>& keys) {
        for (const Key key : keys) {
            if (devices.KeyState(key).down) {
                return true;
            }
        }
        return false;
    };
    auto anyPadDown = [&](const std::vector<Pad>& buttons) {
        for (const Pad button : buttons) {
            if (devices.PadState(button).down) {
                return true;
            }
        }
        return false;
    };

    if (readKeyboard) {
        if (anyKeyDown(bindings.left.keys)) state.moveX -= 1.0f;
        if (anyKeyDown(bindings.right.keys)) state.moveX += 1.0f;
        if (anyKeyDown(bindings.up.keys)) state.moveY -= 1.0f;
        if (anyKeyDown(bindings.down.keys)) state.moveY += 1.0f;
    }
    if (pad) {
        if (bindings.moveStick != PadStick::None) {
            const StickTilt tilt = devices.PadStickTilt(bindings.moveStick);
            if (std::abs(tilt.x) > kPadStickDeadZone) state.moveX += tilt.x;
            if (std::abs(tilt.y) > kPadStickDeadZone) state.moveY += tilt.y;
        }
        if (anyPadDown(bindings.left.pad)) state.moveX -= 1.0f;
        if (anyPadDown(bindings.right.pad)) state.moveX += 1.0f;
        if (anyPadDown(bindings.up.pad)) state.moveY -= 1.0f;
        if (anyPadDown(bindings.down.pad)) state.moveY += 1.0f;
    }

    auto add = [&](uint32_t mask, ButtonEdges edges) {
        if (edges.down) state.down |= mask;
        if (edges.pressed) state.pressed |= mask;
        if (edges.released) state.released |= mask;
    };
    for (size_t i = 0; i < kButtonCount; ++i) {
        const ButtonBinding& binding = bindings.buttons[i];
        const uint32_t mask = 1u << i;
        if (readKeyboard) {
            for (const Key key : binding.keys) add(mask, devices.KeyState(key));
        }
        if (readMouse) {
            for (const Mouse button : binding.mouse) add(mask, devices.MouseState(button));
        }
        if (pad) {
            for (const Pad button : binding.pad) add(mask, devices.PadState(button));
        }
    }
    return state;
}

}  // namespace framework
