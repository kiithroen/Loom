#include "Framework/AudioPlayer.h"

#include <utility>

#include "Framework/Synth.h"

namespace framework {
namespace {

// 스트림 버퍼 한 조각의 프레임 수. 작을수록 지연이 짧고 Update 를 자주 불러야 한다
constexpr int kStreamBufferFrames = 1024;

}  // namespace

AudioPlayer::~AudioPlayer() { Shutdown(); }

bool AudioPlayer::Init() {
    if (initialized_) {
        return true;
    }
    // 장치가 없으면 재생 경로가 모두 IsAudioDeviceReady 로 막히므로 초기화하지 않는다
    if (!IsAudioDeviceReady()) {
        return false;
    }
    streamChunk_.assign(kStreamBufferFrames, 0);
    SetAudioStreamBufferSizeDefault(kStreamBufferFrames);
    stream_ = LoadAudioStream(synth::kSampleRate, 16, 1);
    streamLoaded_ = (stream_.buffer != nullptr);
    initialized_ = true;
    RefreshStreamState();
    return true;
}

void AudioPlayer::Shutdown() {
    if (!initialized_) {
        return;
    }
    if (IsAudioDeviceReady()) {
        if (streamLoaded_) {
            StopAudioStream(stream_);
            UnloadAudioStream(stream_);
        }
        for (const Sound& sound : sfx_) {
            if (sound.frameCount > 0) {
                UnloadSound(sound);
            }
        }
    }
    sfx_.clear();
    bgm_.clear();
    streamChunk_.clear();
    stream_ = AudioStream{};
    streamLoaded_ = false;
    streamPlaying_ = false;
    currentBgm_ = kNoBgm;
    cursor_ = 0;
    initialized_ = false;
}

// LoadSoundFromWave 가 데이터를 복사하므로 pcm 지역 버퍼는 반환 뒤 버려도 된다
void AudioPlayer::LoadSfx(int id, const std::vector<float>& samples, float gain) {
    if (!initialized_ || id < 0 || !IsAudioDeviceReady()) {
        return;
    }
    if (static_cast<size_t>(id) >= sfx_.size()) {
        sfx_.resize(static_cast<size_t>(id) + 1, Sound{});
    }
    Sound& slot = sfx_[static_cast<size_t>(id)];
    if (slot.frameCount > 0) {
        UnloadSound(slot);
        slot = Sound{};
    }
    if (samples.empty()) {
        return;
    }
    std::vector<int16_t> pcm(samples.size());
    for (size_t i = 0; i < samples.size(); ++i) {
        pcm[i] = synth::FloatToPcm16(samples[i] * gain);
    }
    Wave wave{};
    wave.frameCount = static_cast<unsigned int>(pcm.size());
    wave.sampleRate = static_cast<unsigned int>(synth::kSampleRate);
    wave.sampleSize = 16;
    wave.channels = 1;
    wave.data = pcm.data();
    slot = LoadSoundFromWave(wave);
}

void AudioPlayer::LoadBgm(int track, std::vector<int16_t> pcm) {
    if (!initialized_ || track < 0) {
        return;
    }
    if (static_cast<size_t>(track) >= bgm_.size()) {
        bgm_.resize(static_cast<size_t>(track) + 1);
    }
    bgm_[static_cast<size_t>(track)] = std::move(pcm);
    if (track == currentBgm_) {
        cursor_ = 0;
    }
}

void AudioPlayer::PlaySfx(int id) {
    if (!initialized_ || muted_ || !IsAudioDeviceReady()) {
        return;
    }
    if (id >= 0 && static_cast<size_t>(id) < sfx_.size() && sfx_[static_cast<size_t>(id)].frameCount > 0) {
        PlaySound(sfx_[static_cast<size_t>(id)]);
    }
}

void AudioPlayer::SetBgm(int track) {
    if (currentBgm_ == track) {
        return;
    }
    currentBgm_ = track;
    cursor_ = 0;
    RefreshStreamState();
}

void AudioPlayer::SetPaused(bool paused) {
    if (paused_ == paused) {
        return;
    }
    paused_ = paused;
    RefreshStreamState();
}

void AudioPlayer::SetMuted(bool muted) {
    muted_ = muted;
    RefreshStreamState();
}

// 음소거·일시정지·트랙 없음 중 하나라도 해당하면 스트림을 멈추고, 아니면 재생한다
void AudioPlayer::RefreshStreamState() {
    if (!initialized_ || !streamLoaded_ || !IsAudioDeviceReady()) {
        return;
    }
    const bool validTrack =
        currentBgm_ >= 0 && static_cast<size_t>(currentBgm_) < bgms_.size() && !bgms_[static_cast<size_t>(currentBgm_)].empty();
    const bool shouldPlay = !muted_ && !paused_ && validTrack;
    if (shouldPlay && !streamPlaying_) {
        PlayAudioStream(stream_);
        streamPlaying_ = true;
    } else if (!shouldPlay && streamPlaying_) {
        PauseAudioStream(stream_);
        streamPlaying_ = false;
    }
}

// BGM 은 PCM 전체를 미리 합성해 두고 스트림 버퍼가 비는 대로 조각을 이어 채운다. 끝에 닿으면 처음으로 돌아가 루프한다
void AudioPlayer::Update() {
    if (!initialized_ || !streamLoaded_ || !streamPlaying_ || !IsAudioDeviceReady()) {
        return;
    }
    if (currentBgm_ < 0 || static_cast<size_t>(currentBgm_) >= bgm_.size()) {
        return;
    }
    const std::vector<int16_t>& src = bgm_[static_cast<size_t>(currentBgm_)];
    if (src.empty()) {
        return;
    }
    while (IsAudioStreamProcessed(stream_)) {
        const size_t total = src.size();
        for (int i = 0; i < kStreamBufferFrames; ++i) {
            streamChunk_[static_cast<size_t>(i)] = src[cursor_];
            cursor_++;
            if (cursor_ >= total) {
                cursor_ = 0;
            }
        }
        UpdateAudioStream(stream_, streamChunk_.data(), kStreamBufferFrames);
    }
}

}  // namespace framework
