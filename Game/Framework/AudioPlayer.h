#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "raylib.h"

namespace framework {

// 미리 합성한 효과음(raylib Sound)과 루프 BGM(AudioStream 하나)을 재생한다.
// 효과음·BGM 은 게임이 정한 정수 번호로 부른다. 오디오 장치가 없으면 모든 호출이 아무 일도 하지 않는다
class AudioPlayer {
public:
    static constexpr int kNoBgm = -1;

    AudioPlayer() = default;
    ~AudioPlayer();

    // raylib Sound·AudioStream 핸들을 소유하므로 복사하면 이중 해제된다
    AudioPlayer(const AudioPlayer&) = delete;
    AudioPlayer& operator=(const AudioPlayer&) = delete;

    // 오디오 장치가 준비됐으면 BGM 스트림을 열고 true 를 돌려준다. false 면 음원을 합성할 필요가 없다
    bool Init();
    void Shutdown();

    // id 번 효과음 칸에 -1~1 실수 샘플을 gain 을 곱한 PCM16 Sound 로 올린다. 빈 샘플이면 칸을 비워 둔다
    void LoadSfx(int id, const std::vector<float>& samples, float gain);
    // track 번 BGM 칸에 PCM16 루프를 넣는다(synth::kSampleRate 모노)
    void LoadBgm(int track, std::vector<int16_t> pcm);

    void PlaySfx(int id);
    // 다른 트랙으로 바꾸면 처음부터 튼다. kNoBgm 이면 멈춘다
    void SetBgm(int track);
    void SetPaused(bool paused);
    void SetMuted(bool muted);
    void ToggleMute() { SetMuted(!muted_); }

    bool IsMuted() const { return muted_; }
    int CurrentBgm() const { return currentBgm_; }

    // 매 프레임 불러 BGM 스트림 버퍼를 채운다
    void Update();

private:
    void RefreshStreamState();

    std::vector<Sound> sfx_;
    std::vector<std::vector<int16_t>> bgm_;
    std::vector<int16_t> streamChunk_;

    AudioStream stream_{};
    bool streamLoaded_ = false;
    bool streamPlaying_ = false;

    int currentBgm_ = kNoBgm;
    size_t cursor_ = 0;

    bool initialized_ = false;
    bool paused_ = false;
    bool muted_ = false;
};

}  // namespace framework
