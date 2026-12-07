#pragma once

// 터치 탭 모드의 손가락 추적(헤더만, raylib 없음). 게임이 대사처럼 화면 터치 조작을 숨기고 화면 아무 데나 탭해서 넘기는 동안
// (AppHooks::touchTapMode) 새로 닿은 손가락을 탭으로 잡는다. 앱 루프(Framework/App.cpp)가 터치 오버레이가 켜진 동안 프레임마다
// 지금 닿아 있는 점을 넘기고, 잡지 않은 점만 이동 스틱과 버튼에 넘긴다. 좌표는 창 픽셀이다

#include <array>
#include <span>

#include "Framework/TouchStick.h"

namespace framework {

class TouchTaps {
public:
    static constexpr int kMaxPoints = TouchStick::kMaxPoints;

    // tapMode 이면 지난 프레임에 없던 손가락 가운데 exclude(일시정지 버튼) 밖에서 닿은 것을 탭으로 잡는다. 탭 모드가 되기 전부터
    // 닿아 있던 손가락은 잡지 않는다. 잡은 손가락은 탭 모드가 끝나도 뗄 때까지 잡아 둔다(대사를 넘긴 손가락이 그대로 스틱·버튼을
    // 누르지 않게 한다). 잡지 않은 점을 플랫폼 순서대로 rest 에 담고 그 수를 돌려준다. 프레임마다 탭 모드가 아니어도 불러야
    // 어느 손가락이 새로 닿았는지 안다
    int Update(std::span<const TouchPoint> points, bool tapMode, TouchRect exclude, std::span<TouchPoint> rest) {
        if (points.size() > static_cast<size_t>(kMaxPoints)) {
            points = points.first(static_cast<size_t>(kMaxPoints));
        }
        tapped_ = false;
        std::array<int, kMaxPoints> seen{};
        std::array<int, kMaxPoints> claimed{};
        int seenCount = 0;
        int claimedCount = 0;
        int restCount = 0;
        for (const TouchPoint& p : points) {
            bool claim = Contains(claimed_, claimedCount_, p.id);
            if (!claim && tapMode && !Contains(seen_, seenCount_, p.id) && !exclude.Contains(p.pos)) {
                claim = true;
                if (!tapped_) {
                    tapped_ = true;
                    tapPos_ = p.pos;
                }
            }
            seen[static_cast<size_t>(seenCount++)] = p.id;
            if (claim) {
                claimed[static_cast<size_t>(claimedCount++)] = p.id;
            } else if (static_cast<size_t>(restCount) < rest.size()) {
                rest[static_cast<size_t>(restCount++)] = p;
            }
        }
        seen_ = seen;
        seenCount_ = seenCount;
        claimed_ = claimed;
        claimedCount_ = claimedCount;
        return restCount;
    }

    void Reset() {
        tapped_ = false;
        seenCount_ = 0;
        claimedCount_ = 0;
    }

    // 마지막 Update 에서 새로 잡은 탭이 있는지와 그 자리(여럿이면 플랫폼 순서로 처음 것)
    bool Tapped() const { return tapped_; }
    TouchVec TapPos() const { return tapPos_; }
    // 탭으로 잡은 손가락이 지금도 닿아 있는지
    bool Holding() const { return claimedCount_ > 0; }

private:
    static bool Contains(const std::array<int, kMaxPoints>& ids, int count, int id) {
        for (int i = 0; i < count; ++i) {
            if (ids[static_cast<size_t>(i)] == id) {
                return true;
            }
        }
        return false;
    }

    bool tapped_ = false;
    TouchVec tapPos_;
    std::array<int, kMaxPoints> seen_{};  // 지난 Update 때 닿아 있던 손가락
    int seenCount_ = 0;
    std::array<int, kMaxPoints> claimed_{};
    int claimedCount_ = 0;
};

}  // namespace framework
