#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>

namespace framework {

// 공용 버튼. 이름은 터치 오버레이 자리(A·B·C·S·일시정지)를 따르고, 게임마다의 뜻과 키 배치는 게임이 정한다(Framework/InputBindings.h).
// 비트 하나씩이고 새 버튼은 다음 비트에 더하며 kButtonCount 를 늘린다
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

inline constexpr size_t kButtonCount = 9;

constexpr uint32_t Mask(Button b) { return static_cast<uint32_t>(b); }
// 버튼의 비트 자리(0 ~ kButtonCount - 1). 버튼마다의 표(InputBindings::buttons)가 이 순서로 칸을 둔다
constexpr size_t ButtonIndex(Button b) { return static_cast<size_t>(std::countr_zero(Mask(b))); }
static_assert(ButtonIndex(Button::Skill) + 1 == kButtonCount, "마지막 버튼 비트와 kButtonCount 가 맞아야 한다");

// 키보드·게임패드·터치 입력을 통합한 프레임/틱 단위 입력 상태
struct InputState {
    float moveX = 0.0f;
    float moveY = 0.0f;
    uint32_t down = 0;      // 현재 눌려 있는 버튼 비트마스크
    uint32_t pressed = 0;   // 이번 프레임/틱에 새로 눌린 상승 에지
    uint32_t released = 0;  // 이번 프레임/틱에 떼어진 하강 에지
    // 터치 탭 모드(AppHooks::touchTapMode)에서 이번 프레임/틱에 화면을 새로 탭했는지와 그 자리(가상 해상도 캔버스 좌표).
    // 여러 번 탭했으면 마지막 자리다. 앱 루프가 채운다
    bool tapped = false;
    float tapX = 0.0f;
    float tapY = 0.0f;

    bool IsDown(Button b) const { return (down & Mask(b)) != 0; }
    bool IsPressed(Button b) const { return (pressed & Mask(b)) != 0; }
    bool IsReleased(Button b) const { return (released & Mask(b)) != 0; }

    // 여러 렌더 프레임에 걸친 에지 입력이 틱 사이에서 유실되지 않도록 누적한다
    void Accumulate(const InputState& frame) {
        moveX = frame.moveX;
        moveY = frame.moveY;
        down = frame.down;
        pressed |= frame.pressed;
        released |= frame.released;
        if (frame.tapped) {
            tapped = true;
            tapX = frame.tapX;
            tapY = frame.tapY;
        }
    }

    void ConsumeEdges() {
        pressed = 0;
        released = 0;
        tapped = false;
    }
};

}  // namespace framework
