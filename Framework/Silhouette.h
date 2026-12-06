#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace framework {

// RGBA8 픽셀(width x height, 위 줄부터) 뒤에 같은 크기의 실루엣 사본을 붙여 높이를 두 배로 만든다.
// 사본 픽셀의 색은 (r, g, b), 알파는 원본 알파 x a / 255 다. 알파가 0 인 픽셀은 (0, 0, 0, 0) 이다.
// 흰 사본에 tint 를 곱해 그리면 원본 모양 그대로 한 색으로 칠한 실루엣이 된다(피격 섬광, 잔상)
inline void AppendSilhouette(std::vector<uint8_t>& rgba, int width, int height, uint8_t r, uint8_t g, uint8_t b,
                             uint8_t a) {
    const size_t bytes = static_cast<size_t>(width) * static_cast<size_t>(height) * 4;
    rgba.resize(bytes * 2);
    for (size_t i = 0; i < bytes; i += 4) {
        const uint8_t alpha = static_cast<uint8_t>(static_cast<unsigned>(rgba[i + 3]) * a / 255u);
        uint8_t* out = &rgba[bytes + i];
        out[0] = alpha ? r : 0;
        out[1] = alpha ? g : 0;
        out[2] = alpha ? b : 0;
        out[3] = alpha;
    }
}

}  // namespace framework
