#pragma once

// 공통 옵션(Framework/Options.h)을 바꾸는 설정 화면의 줄 목록, 커서, 값 바꾸기 규칙. 그리기와 글꼴은 게임이 한다.
// raylib 이 없어 헤드리스 테스트가 같이 쓴다

#include <algorithm>
#include <vector>

#include "Framework/Options.h"

namespace framework {

// 설정 화면의 줄 하나가 바꾸는 옵션. Sound 는 GameOptions::muted 의 반대(켜짐이 소리 남)다
enum class OptionRow { Volume, Sound, Fullscreen, IntegerScaling, Bloom, Crt };

// 보일 줄. 음량·소리·정수 배율은 늘 있고, 전체 화면·블룸·CRT 는 support 가 켠 것만 있다. 순서는 음량, 소리, 전체 화면,
// 정수 배율, 블룸, CRT 다
inline std::vector<OptionRow> OptionRows(const OptionsSupport& support) {
    std::vector<OptionRow> rows = {OptionRow::Volume, OptionRow::Sound};
    if (support.fullscreen) {
        rows.push_back(OptionRow::Fullscreen);
    }
    rows.push_back(OptionRow::IntegerScaling);
    if (support.bloom) {
        rows.push_back(OptionRow::Bloom);
    }
    if (support.crt) {
        rows.push_back(OptionRow::Crt);
    }
    return rows;
}

// 켜고 끄는 줄의 지금 값. Volume 이면 음량이 0 보다 큰지다
inline bool OptionRowOn(OptionRow row, const GameOptions& options) {
    switch (row) {
        case OptionRow::Volume: return options.volume > 0;
        case OptionRow::Sound: return !options.muted;
        case OptionRow::Fullscreen: return options.fullscreen;
        case OptionRow::IntegerScaling: return options.integerScaling;
        case OptionRow::Bloom: return options.bloom;
        case OptionRow::Crt: return options.crt;
    }
    return false;
}

// 설정 화면 하나의 상태(값 구조체). 방향 입력은 아날로그 축이라 문턱(kMenuAxisThreshold)을 넘는 순간에만 한 칸 움직인다.
// 누른 채로 두면 반복하지 않는다
struct OptionsMenu {
    static constexpr float kMenuAxisThreshold = 0.5f;

    std::vector<OptionRow> rows;
    int cursor = 0;
    int heldX = 0;  // 지난 틱의 가로 방향(-1, 0, 1). 같은 쪽을 누르고 있으면 다시 움직이지 않는다
    int heldY = 0;

    // 줄을 다시 고르고 커서를 맨 위에 둔다. 연 순간 누르고 있던 방향은 뗄 때까지 무시한다
    void Open(const OptionsSupport& support, float moveX = 0.0f, float moveY = 0.0f) {
        rows = OptionRows(support);
        cursor = 0;
        heldX = AxisDirection(moveX);
        heldY = AxisDirection(moveY);
    }

    OptionRow Current() const { return rows.empty() ? OptionRow::Volume : rows[static_cast<size_t>(cursor)]; }

    // 한 틱의 입력. 위아래는 커서를 옮기고(끝에서 반대쪽으로 돈다), 좌우는 지금 줄의 값을 바꾼다: 음량은 한 단계씩
    // [0, kVolumeSteps] 안에서, 켜고 끄는 줄은 어느 쪽이든 뒤집는다. confirm(누름 에지)은 켜고 끄는 줄을 뒤집는다.
    // 위아래와 좌우가 같은 틱에 들어오면 위아래만 본다. options 를 바꿨으면 참이다
    bool Step(float moveX, float moveY, bool confirm, GameOptions& options) {
        const int dirX = AxisDirection(moveX);
        const int dirY = AxisDirection(moveY);
        const int stepX = dirX != heldX ? dirX : 0;
        const int stepY = dirY != heldY ? dirY : 0;
        heldX = dirX;
        heldY = dirY;
        if (rows.empty()) {
            return false;
        }
        const int n = static_cast<int>(rows.size());
        if (stepY != 0) {
            cursor = ((cursor + stepY) % n + n) % n;
            return false;
        }
        const OptionRow row = rows[static_cast<size_t>(cursor)];
        if (row == OptionRow::Volume) {
            if (stepX == 0) {
                return false;
            }
            const int next = std::clamp(options.volume + stepX, 0, kVolumeSteps);
            if (next == options.volume) {
                return false;
            }
            options.volume = next;
            return true;
        }
        if (stepX == 0 && !confirm) {
            return false;
        }
        switch (row) {
            case OptionRow::Sound: options.muted = !options.muted; break;
            case OptionRow::Fullscreen: options.fullscreen = !options.fullscreen; break;
            case OptionRow::IntegerScaling: options.integerScaling = !options.integerScaling; break;
            case OptionRow::Bloom: options.bloom = !options.bloom; break;
            case OptionRow::Crt: options.crt = !options.crt; break;
            case OptionRow::Volume: break;
        }
        return true;
    }

    static int AxisDirection(float value) {
        if (value > kMenuAxisThreshold) {
            return 1;
        }
        if (value < -kMenuAxisThreshold) {
            return -1;
        }
        return 0;
    }
};

}  // namespace framework
