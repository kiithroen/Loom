#pragma once

#include <cstdint>

namespace framework {

enum class Button : uint32_t {
    Action = 1u << 0,
    Secondary = 1u << 1,
    Reset = 1u << 2,
    Reload = 1u << 3,
    Pause = 1u << 4,
    Debug = 1u << 5,
    Mute = 1u << 6,
    Roll = 1u << 7,
    Skill = 1u << 8,
};

constexpr uint32_t Mask(Button b) { return static_cast<uint32_t>(b); }

struct InputState {
    float moveX = 0.0f;
    float moveY = 0.0f;
    uint32_t down = 0;
    uint32_t pressed = 0;
    uint32_t released = 0;
    bool hasPointer = false;
    float pointerCanvasX = 0.0f;
    float pointerCanvasY = 0.0f;
    bool pointerAction = false;
    bool pointerSecondary = false;

    bool IsDown(Button b) const { return (down & Mask(b)) != 0; }
    bool IsPressed(Button b) const { return (pressed & Mask(b)) != 0; }
    bool IsReleased(Button b) const { return (released & Mask(b)) != 0; }

    void Accumulate(const InputState& frame) {
        moveX = frame.moveX;
        moveY = frame.moveY;
        down = frame.down;
        pressed |= frame.pressed;
        released |= frame.released;
        hasPointer = frame.hasPointer;
        pointerCanvasX = frame.pointerCanvasX;
        pointerCanvasY = frame.pointerCanvasY;
        pointerAction |= frame.pointerAction;
        pointerSecondary |= frame.pointerSecondary;
    }

    void ConsumeEdges() {
        pressed = 0;
        released = 0;
        pointerAction = false;
        pointerSecondary = false;
    }
};

}  // namespace framework
