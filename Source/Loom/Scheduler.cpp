#include "Loom/Scheduler.h"

#include <vector>

namespace loom {

Scheduler::Scheduler(const Module& module, const Host& host, StringPool& strings)
    : module_(module), host_(host), strings_(strings) {
    CheckHost(module, host);
}

int Scheduler::Spawn(int function) {
    tracks_.push_back({Track(module_, function), now_, -1});
    return static_cast<int>(tracks_.size() - 1);
}

// 지금 틱에 돌 때가 됐나. 멈춘 호스트 함수는 끝났는지 물어본다(끝났으면 결과가 들어간다)
bool Scheduler::Runnable(Entry& entry) {
    switch (entry.track.State()) {
        case TrackState::Ready:
        case TrackState::Waiting: return entry.wakeTick <= now_;
        case TrackState::Joining: return entry.liveChildren == 0;
        case TrackState::HostWaiting: return entry.track.PollHostWait();
        default: return false;
    }
}

void Scheduler::Tick() {
    // 돌 트랙이 없을 때까지 만든 순서대로 몇 바퀴 돈다. 자식 트랙이 이 틱에 끝나면 앞 번호인 부모가 다음 바퀴에 합류에서 풀려
    // 같은 틱에 이어 돈다. 한 번 돈 트랙은 wait(다음 틱 이후)나 합류에서 멈추므로, 합류가 풀릴 때 말고는 같은 틱에 다시 돌지 않는다
    bool progress = true;
    while (progress) {
        progress = false;
        // 번호로 돈다. 돌다가 트랙이 늘어도(트랙 블록) 새 트랙은 뒤에 붙어 이번 바퀴에 돈다
        for (size_t i = 0; i < tracks_.size(); i++) {
            if (Runnable(tracks_[i])) {
                Run(static_cast<int>(i));
                progress = true;
            }
        }
    }
    now_++;
}

// 트랙 하나를 멈출 때까지 돌린다. 트랙 블록을 띄우면(Spawning) 새 트랙을 만들고 바로 이어 돌린다.
// tracks_ 에 새 트랙을 붙이면 원소가 옮겨질 수 있으니 참조를 들고 있지 않고 번호로 찾는다
void Scheduler::Run(int index) {
    for (;;) {
        TrackState state = tracks_[index].track.Resume(host_, strings_);
        switch (state) {
            case TrackState::Waiting:
                // wait n 은 n 틱 뒤에 깬다. wait 1 이면 다음 틱이다
                tracks_[index].wakeTick = now_ + tracks_[index].track.WaitTicks();
                return;
            case TrackState::Spawning: {
                const Track& parent = tracks_[index].track;
                Track child(module_, parent.SpawnFunction(), parent.Captured());
                tracks_.push_back({std::move(child), now_, index});
                tracks_[index].liveChildren++;
                continue;
            }
            case TrackState::Joining:
                if (tracks_[index].liveChildren == 0) {
                    continue;
                }
                return;
            case TrackState::Finished:
            case TrackState::Failed:
                // 오류로 멈춘 트랙도 끝난 것으로 친다. 부모는 합류에서 풀려 이어 돈다
                if (int parent = tracks_[index].parent; parent >= 0) {
                    tracks_[parent].liveChildren--;
                }
                return;
            case TrackState::HostWaiting:
            case TrackState::Ready: return;
        }
    }
}

bool Scheduler::Idle() const {
    for (const Entry& entry : tracks_) {
        TrackState state = entry.track.State();
        if (state != TrackState::Finished && state != TrackState::Failed) {
            return false;
        }
    }
    return true;
}

}  // namespace loom
