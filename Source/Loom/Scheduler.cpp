#include "Loom/Scheduler.h"

namespace loom {

Scheduler::Scheduler(const Module& module, const Host& host, StringPool& strings)
    : module_(module), host_(host), strings_(strings) {
    CheckHost(module, host);
}

int Scheduler::Spawn(int function) {
    tracks_.push_back({Track(module_, function), now_});
    return static_cast<int>(tracks_.size() - 1);
}

void Scheduler::Tick() {
    // 번호로 돈다. 돌다가 트랙이 늘어도(나중에 트랙 블록이 트랙을 만든다) 순서가 정해져 있다
    for (size_t i = 0; i < tracks_.size(); i++) {
        TrackState state = tracks_[i].track.State();
        if (state == TrackState::Finished || state == TrackState::Failed || tracks_[i].wakeTick > now_) {
            continue;
        }
        // wait n 은 n 틱 뒤에 깬다. wait 1 이면 다음 틱이다
        if (tracks_[i].track.Resume(host_, strings_) == TrackState::Waiting) {
            tracks_[i].wakeTick = now_ + tracks_[i].track.WaitTicks();
        }
    }
    now_++;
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
