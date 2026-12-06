// 글줄을 정해진 폭에 맞춰 줄이는 도구. raylib 을 쓰지 않는다(폭 재기는 부르는 쪽이 넘긴다)
#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace framework {

// i 바이트가 UTF-8 코드 포인트의 첫 바이트면 참이다(이어지는 바이트 10xxxxxx 가 아니다). 끝(i == size)도 경계로 본다
inline bool IsCodepointStart(std::string_view text, size_t i) {
    return i >= text.size() || (static_cast<unsigned char>(text[i]) & 0xC0) != 0x80;
}

// measure(std::string) 로 잰 폭이 maxWidth 이하가 되게 text 를 줄인다. 다 들어가면 그대로 돌려주고,
// 아니면 코드 포인트 경계에서 잘라 "..." 를 붙인 가장 긴 앞부분을 돌려준다. 그것도 안 들어가면 "..." 다.
// 앞부분이 길수록 폭이 넓다고 보고(글리프 폭은 음수가 아니다) 자를 자리를 이분 탐색한다
template <class Measure>
std::string FitToWidth(std::string_view text, int maxWidth, Measure&& measure) {
    std::string whole(text);
    if (measure(whole) <= maxWidth) {
        return whole;
    }
    std::vector<size_t> cuts;  // 자를 수 있는 바이트 자리. 0 은 빼고 코드 포인트가 시작하는 곳만이다
    for (size_t i = 1; i < text.size(); ++i) {
        if (IsCodepointStart(text, i)) {
            cuts.push_back(i);
        }
    }
    std::string best = "...";
    size_t lo = 0;
    size_t hi = cuts.size();
    while (lo < hi) {
        const size_t mid = (lo + hi) / 2;
        std::string candidate = std::string(text.substr(0, cuts[mid])) + "...";
        if (measure(candidate) <= maxWidth) {
            best = std::move(candidate);
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return best;
}

}  // namespace framework
