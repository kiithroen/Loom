#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "World.h"
#include "raylib.h"

namespace game {

enum class BgmTrack : uint8_t { None, Dungeon, DungeonFloor2, DungeonFloor3, Boss };

// raylib Wave/Sound/AudioStream 기반 프로시저럴 칩튠 신디사이저
class AudioSystem {
public:
    AudioSystem() = default;
    ~AudioSystem();

    // raylib Sound·AudioStream 핸들을 소유하므로 복사하면 이중 해제된다
    AudioSystem(const AudioSystem&) = delete;
    AudioSystem& operator=(const AudioSystem&) = delete;

    void Init();
    void Shutdown();

    void PlaySfx(SfxId sfx);
    void SetBgm(BgmTrack track);
    void SetPaused(bool paused);
    void ToggleMute();
    void SetMuted(bool muted);

    bool IsMuted() const { return muted_; }
    BgmTrack CurrentBgm() const { return currentBgm_; }

    // 매 프레임 호출해 BGM AudioStream 버퍼를 채운다
    void Update();

private:
    static constexpr size_t kSfxCount = static_cast<size_t>(SfxId::SpinSlash) + 1;

    void RefreshStreamState();

    std::array<Sound, kSfxCount> sfxSounds_{};
    std::array<bool, kSfxCount> sfxLoaded_{};

    std::vector<int16_t> dungeonBgmPcm_;
    std::vector<int16_t> dungeon2BgmPcm_;
    std::vector<int16_t> dungeon3BgmPcm_;
    std::vector<int16_t> bossBgmPcm_;
    std::vector<int16_t> streamChunk_;

    AudioStream bgmStream_{};
    bool bgmStreamLoaded_ = false;
    bool bgmPlaying_ = false;

    BgmTrack currentBgm_ = BgmTrack::None;
    size_t bgmCursor_ = 0;

    bool initialized_ = false;
    bool paused_ = false;
    bool muted_ = false;
};

}  // namespace game
