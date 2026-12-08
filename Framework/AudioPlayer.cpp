#include "Framework/AudioPlayer.h"

#include <type_traits>

#include "Framework/Synth.h"

namespace framework {
namespace {

// 스트림 하위 버퍼 하나의 프레임 수(synth::kSampleRate 기준). raylib 은 장치 주기가 이보다 크면 주기 크기로 잡지만,
// Music 은 실제 하위 버퍼 크기만큼 채우므로 어느 쪽이든 빈틈이 없다. 틱이 잠깐 밀려도 끊기지 않을 만큼 잡는다
constexpr int kStreamBufferFrames = 4096;

std::vector<int16_t> ToPcm16(const std::vector<float>& samples, float gain) {
    std::vector<int16_t> pcm(samples.size());
    for (size_t i = 0; i < samples.size(); ++i) {
        pcm[i] = synth::FloatToPcm16(samples[i] * gain);
    }
    return pcm;
}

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
        UnloadChannel(bgm_);
        UnloadChannel(loop_);
        for (const Sound& sound : sfx_) {
            if (sound.frameCount > 0) {
                UnloadSound(sound);
            }
        }
    }
    sfx_.clear();
    bgm_ = {};
    loop_ = {};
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
    std::vector<int16_t> pcm = ToPcm16(samples, gain);
    Wave wave{};
    wave.frameCount = static_cast<unsigned int>(pcm.size());
    wave.sampleRate = static_cast<unsigned int>(synth::kSampleRate);
    wave.sampleSize = 16;
    wave.channels = 1;
    wave.data = pcm.data();
    slot = LoadSoundFromWave(wave);
}

void AudioPlayer::LoadBgm(int track, const std::vector<int16_t>& pcm) { LoadStream(bgm_, track, pcm); }

void AudioPlayer::LoadLoop(int id, const std::vector<float>& samples, float gain) { LoadStream(loop_, id, ToPcm16(samples, gain)); }

// raylib 스트림은 넣은 프레임이 하위 버퍼보다 적으면 나머지를 무음으로 채운다. 하위 버퍼는 장치 주기에 따라 커지므로(웹은 수천 프레임)
// 직접 채우면 틈이 생긴다. 그래서 되풀이하는 소리는 Music 으로 틀어 raylib 이 하위 버퍼 크기만큼 읽고, WAV 끝에서 처음으로 돌아가 이어 붙이게 한다
void AudioPlayer::LoadStream(Channel& channel, int id, const std::vector<int16_t>& pcm) {
    // 칸 목록을 늘릴 때 칸을 복사하면 Music 이 가리키던 WAV 바이트가 사라지므로, 옮기기만 하는지 확인한다
    static_assert(std::is_nothrow_move_constructible_v<StreamSlot>);
    if (!initialized_ || id < 0 || !IsAudioDeviceReady()) {
        return;
    }
    if (static_cast<size_t>(id) >= channel.slots.size()) {
        channel.slots.resize(static_cast<size_t>(id) + 1);
    }
    StreamSlot& slot = channel.slots[static_cast<size_t>(id)];
    UnloadSlot(slot);
    if (id == channel.current) {
        channel.started = false;
        channel.playing = false;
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
    RefreshChannel(channel);
}

void AudioPlayer::PlaySfx(int id) {
    if (!initialized_ || !IsAudioDeviceReady()) {
        return;
    }
    if (id >= 0 && static_cast<size_t>(id) < sfx_.size() && sfx_[static_cast<size_t>(id)].frameCount > 0) {
        PlaySound(sfx_[static_cast<size_t>(id)]);
    }
}

void AudioPlayer::SetBgm(int track) { SelectStream(bgm_, track); }

void AudioPlayer::SetLoop(int id) { SelectStream(loop_, id); }

void AudioPlayer::SelectStream(Channel& channel, int id) {
    if (channel.current == id) {
        return;
    }
    if (initialized_ && channel.started && ValidSlot(channel, channel.current) && IsAudioDeviceReady()) {
        StopMusicStream(channel.slots[static_cast<size_t>(channel.current)].music);
    }
    channel.current = id;
    channel.started = false;
    channel.playing = false;
    RefreshChannel(channel);
}

void AudioPlayer::SetPaused(bool paused) {
    if (paused_ == paused) {
        return;
    }
    paused_ = paused;
    RefreshChannel(bgm_);
    RefreshChannel(loop_);
}

bool AudioPlayer::ValidSlot(const Channel& channel, int id) {
    return id >= 0 && static_cast<size_t>(id) < channel.slots.size() && channel.slots[static_cast<size_t>(id)].loaded;
}

void AudioPlayer::UnloadSlot(StreamSlot& slot) {
    if (slot.loaded) {
        StopMusicStream(slot.music);
        UnloadMusicStream(slot.music);
    }
    slot.music = Music{};
    slot.loaded = false;
    slot.wav.clear();
}

void AudioPlayer::UnloadChannel(Channel& channel) {
    for (StreamSlot& slot : channel.slots) {
        UnloadSlot(slot);
    }
}

// 일시정지거나 칸이 없으면 멈추고, 아니면 튼다. 칸을 바꾼 뒤 처음 틀 때는 처음부터, 일시정지에서 돌아올 때는 이어서 튼다
void AudioPlayer::RefreshChannel(Channel& channel) {
    if (!initialized_ || !IsAudioDeviceReady()) {
        return;
    }
    const bool shouldPlay = !paused_ && ValidSlot(channel, channel.current);
    if (shouldPlay && !channel.playing) {
        Music& music = channel.slots[static_cast<size_t>(channel.current)].music;
        if (channel.started) {
            ResumeMusicStream(music);
        } else {
            PlayMusicStream(music);
            channel.started = true;
        }
        channel.playing = true;
    } else if (!shouldPlay && channel.playing) {
        if (ValidSlot(channel, channel.current)) {
            PauseMusicStream(channel.slots[static_cast<size_t>(channel.current)].music);
        }
        channel.playing = false;
    }
}

void AudioPlayer::UpdateChannel(Channel& channel) {
    if (!channel.playing || !ValidSlot(channel, channel.current)) {
        return;
    }
    UpdateMusicStream(channel.slots[static_cast<size_t>(channel.current)].music);
}

void AudioPlayer::Update() {
    if (!initialized_ || !IsAudioDeviceReady()) {
        return;
    }
    UpdateChannel(bgm_);
    UpdateChannel(loop_);
}

}  // namespace framework
