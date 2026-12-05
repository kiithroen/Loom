#pragma once

#include <cstdint>

#include "Framework/AudioPlayer.h"
#include "World.h"

namespace game {

enum class BgmTrack : uint8_t { None, Dungeon, DungeonFloor2, DungeonFloor3, Boss };

// 게임의 효과음·BGM 곡 데이터를 합성해 framework::AudioPlayer 로 튼다. SfxId·BgmTrack 값이 플레이어 칸 번호다
class AudioSystem {
public:
    // 오디오 장치가 없으면 합성하지 않고 이후 호출은 아무 일도 하지 않는다
    void Init();
    void Shutdown() { player_.Shutdown(); }

    void PlaySfx(SfxId sfx) { player_.PlaySfx(static_cast<int>(sfx)); }
    void SetBgm(BgmTrack track);
    void SetPaused(bool paused) { player_.SetPaused(paused); }
    void ToggleMute() { player_.ToggleMute(); }
    void SetMuted(bool muted) { player_.SetMuted(muted); }
    bool IsMuted() const { return player_.IsMuted(); }

    // 매 프레임 불러 BGM 스트림 버퍼를 채운다
    void Update() { player_.Update(); }

private:
    framework::AudioPlayer player_;
};

}  // namespace game
