#include "Framework/AudioPlayer.h"

#include <type_traits>

#include "Framework/Synth.h"

namespace framework {
namespace {

// 스트림 하위 버퍼 하나의 프레임 수(synth::kSampleRate 기준). raylib 은 장치 주기가 이보다 크면 주기 크기로 잡지만,
// Music 은 실제 하위 버퍼 크기만큼 채우므로 어느 쪽이든 빈틈이 없다. 틱이 잠깐 밀려도 끊기지 않을 만큼 잡는다
constexpr int kStreamBufferFrames = 4096;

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
    SetAudioStreamBufferSizeDefault(kStreamBufferFrames);
    initialized_ = true;
    return true;
}

void AudioPlayer::Shutdown() {
    if (!initialized_) {
        return;
    }
    if (IsAudioDeviceReady()) {
        for (BgmSlot& slot : bgm_) {
            UnloadBgm(slot);
        }
        for (const Sound& sound : sfx_) {
            if (sound.frameCount > 0) {
                UnloadSound(sound);
            }
        }
    }
    sfx_.clear();
    bgm_.clear();
    currentBgm_ = kNoBgm;
    bgmStarted_ = false;
    bgmPlaying_ = false;
    paused_ = false;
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

// raylib 스트림은 넣은 프레임이 하위 버퍼보다 적으면 나머지를 무음으로 채운다. 하위 버퍼는 장치 주기에 따라 커지므로(웹은 수천 프레임)
// 직접 채우면 틈이 생긴다. 그래서 BGM 은 Music 으로 틀어 raylib 이 하위 버퍼 크기만큼 읽고, WAV 끝에서 처음으로 돌아가 이어 붙이게 한다
void AudioPlayer::LoadBgm(int track, const std::vector<int16_t>& pcm) {
    // 칸 목록을 늘릴 때 칸을 복사하면 Music 이 가리키던 WAV 바이트가 사라지므로, 옮기기만 하는지 확인한다
    static_assert(std::is_nothrow_move_constructible_v<BgmSlot>);
    if (!initialized_ || track < 0 || !IsAudioDeviceReady()) {
        return;
    }
    if (static_cast<size_t>(track) >= bgm_.size()) {
        bgm_.resize(static_cast<size_t>(track) + 1);
    }
    BgmSlot& slot = bgm_[static_cast<size_t>(track)];
    UnloadBgm(slot);
    if (track == currentBgm_) {
        bgmStarted_ = false;
        bgmPlaying_ = false;
    }
    if (!pcm.empty()) {
        slot.wav = synth::EncodeWavPcm16Mono(pcm);
        if (!slot.wav.empty()) {
            slot.music = LoadMusicStreamFromMemory(".wav", slot.wav.data(), static_cast<int>(slot.wav.size()));
            slot.loaded = slot.music.stream.buffer != nullptr;
            if (slot.loaded) {
                slot.music.looping = true;
            } else {
                if (slot.music.ctxData != nullptr) {
                    UnloadMusicStream(slot.music);
                }
                slot.music = Music{};
                slot.wav.clear();
            }
        }
    }
    RefreshMusicState();
}

void AudioPlayer::PlaySfx(int id) {
    if (!initialized_ || !IsAudioDeviceReady()) {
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
    if (initialized_ && bgmStarted_ && ValidTrack(currentBgm_) && IsAudioDeviceReady()) {
        StopMusicStream(bgm_[static_cast<size_t>(currentBgm_)].music);
    }
    currentBgm_ = track;
    bgmStarted_ = false;
    bgmPlaying_ = false;
    RefreshMusicState();
}

void AudioPlayer::SetPaused(bool paused) {
    if (paused_ == paused) {
        return;
    }
    paused_ = paused;
    RefreshMusicState();
}

bool AudioPlayer::ValidTrack(int track) const {
    return track >= 0 && static_cast<size_t>(track) < bgm_.size() && bgm_[static_cast<size_t>(track)].loaded;
}

void AudioPlayer::UnloadBgm(BgmSlot& slot) {
    if (slot.loaded) {
        StopMusicStream(slot.music);
        UnloadMusicStream(slot.music);
    }
    slot.music = Music{};
    slot.loaded = false;
    slot.wav.clear();
}

// 일시정지거나 트랙이 없으면 멈추고, 아니면 튼다. 트랙을 바꾼 뒤 처음 틀 때는 처음부터, 일시정지에서 돌아올 때는 이어서 튼다
void AudioPlayer::RefreshMusicState() {
    if (!initialized_ || !IsAudioDeviceReady()) {
        return;
    }
    const bool shouldPlay = !paused_ && ValidTrack(currentBgm_);
    if (shouldPlay && !bgmPlaying_) {
        Music& music = bgm_[static_cast<size_t>(currentBgm_)].music;
        if (bgmStarted_) {
            ResumeMusicStream(music);
        } else {
            PlayMusicStream(music);
            bgmStarted_ = true;
        }
        bgmPlaying_ = true;
    } else if (!shouldPlay && bgmPlaying_) {
        if (ValidTrack(currentBgm_)) {
            PauseMusicStream(bgm_[static_cast<size_t>(currentBgm_)].music);
        }
        bgmPlaying_ = false;
    }
}

void AudioPlayer::Update() {
    if (!initialized_ || !bgmPlaying_ || !ValidTrack(currentBgm_) || !IsAudioDeviceReady()) {
        return;
    }
    UpdateMusicStream(bgm_[static_cast<size_t>(currentBgm_)].music);
}

}  // namespace framework
