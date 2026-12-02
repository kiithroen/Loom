#pragma once

#include <cstdint>
#include <vector>

#include "Loom/Host.h"
#include "Loom/Proto.h"
#include "Loom/Vm.h"

namespace loom {

// 트랙들을 틱 단위로 돌린다. 게임은 프레임마다(고정 틱마다) Tick 을 한 번 부른다.
// 한 틱에는 돌 때가 된 트랙을 만든 순서대로 이어 돌린다. 순서가 늘 같으므로 실행이 결정적이다
class Scheduler {
public:
    // host 가 module 을 컴파일한 호스트와 다르면 예외를 던진다(CheckHost)
    Scheduler(const Module& module, const Host& host, StringPool& strings);

    // function 번 함수(인자 없음)를 도는 트랙을 만들고 번호를 돌려준다. 다음 Tick 에 처음 돈다
    int Spawn(int function);

    // 지금 틱을 돈다. 돌 때가 된 트랙(새 트랙, wait 가 끝난 트랙, 띄운 트랙이 다 끝난 트랙)을 Resume 하고, 시계를 한 틱 넘긴다
    void Tick();

    int64_t Now() const { return now_; }  // 다음 Tick 이 돌 틱. 처음은 0 이다
    bool Idle() const;                    // 돌 트랙이 남지 않았다(모두 끝났거나 오류로 멈췄다)
    const Track& At(int index) const { return tracks_[index].track; }
    int Size() const { return static_cast<int>(tracks_.size()); }  // 만든 트랙 수(끝난 것도 센다)

private:
    struct Entry {
        Track track;
        int64_t wakeTick;      // 이 틱이 되면 이어 돈다(wait)
        int parent;            // 이 트랙을 띄운 트랙. 없으면 -1
        int liveChildren = 0;  // 이 트랙이 띄워 아직 안 끝난 트랙 수. 0 이 되면 합류(JOIN)에서 풀린다
    };

    bool Runnable(const Entry& entry) const;
    void Run(int index);

    const Module& module_;
    const Host& host_;
    StringPool& strings_;
    std::vector<Entry> tracks_;  // 만든 순서. 끝난 트랙도 지우지 않는다(번호가 바뀌지 않게)
    int64_t now_ = 0;
};

}  // namespace loom
