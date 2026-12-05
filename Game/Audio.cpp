#include "Audio.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace game {
namespace {

// 모든 음원은 22.05kHz 모노 16bit PCM 으로 프로시저럴 합성한다. 마스터 게인은 SFX 가 BGM 을 덮지 않게 둘의 비율을 정한다
constexpr int kSampleRate = 22050;
constexpr int kStreamBufferFrames = 1024;
constexpr float kMasterSfxGain = 0.34f;
constexpr float kMasterBgmGain = 0.20f;

int16_t FloatToPcm16(float sample) {
    float clamped = std::clamp(sample, -1.0f, 1.0f);
    return static_cast<int16_t>(std::lround(clamped * 32767.0f));
}

// 듀티비로 폭을 조절하는 펄스파. phase 는 주기 단위(정수부는 무시)
float PulseWave(float phase, float duty) {
    float frac = phase - std::floor(phase);
    return (frac < duty) ? 1.0f : -1.0f;
}

// -1~1 범위로 되도록 만든 삼각파. phase 는 주기 단위
float TriangleWave(float phase) {
    float frac = phase - std::floor(phase);
    return 1.0f - 4.0f * std::abs(frac - 0.5f);
}

// 결정적 15-bit LFSR 노이즈
struct LfsrNoise {
    uint16_t state = 0x4001u;

    float Next() {
        uint16_t bit = static_cast<uint16_t>((state ^ (state >> 1)) & 1u);
        state = static_cast<uint16_t>((state >> 1) | (bit << 14));
        return (state & 1u) ? 1.0f : -1.0f;
    }
};

// MIDI 노트 번호를 주파수로 바꾼다(69번 = 440Hz 기준 평균율)
float MidiToHz(int midiNote) {
    return 440.0f * std::pow(2.0f, static_cast<float>(midiNote - 69) / 12.0f);
}

// 버퍼 양끝에 선형 페이드를 걸어 클릭 소음을 막는다. 짧은 버퍼에서는 절반 길이를 넘기지 않는다
void ApplyEdgeFade(std::vector<float>& buf, int fadeInSamples = 32, int fadeOutSamples = 64) {
    const int n = static_cast<int>(buf.size());
    if (n <= 0) {
        return;
    }
    const int fi = std::min(fadeInSamples, n / 2);
    for (int i = 0; i < fi; ++i) {
        buf[static_cast<size_t>(i)] *= static_cast<float>(i) / static_cast<float>(fi);
    }
    const int fo = std::min(fadeOutSamples, n / 2);
    for (int i = 0; i < fo; ++i) {
        buf[static_cast<size_t>(n - 1 - i)] *= static_cast<float>(i) / static_cast<float>(fo);
    }
}

// 실수 샘플을 PCM16 으로 바꿔 raylib Sound 로 올린다. LoadSoundFromWave 가 데이터를 복사하므로 pcm 지역 버퍼는 반환 뒤 버려도 된다
Sound BuildSoundFromFloat(const std::vector<float>& samples, float gain) {
    std::vector<int16_t> pcm(samples.size());
    for (size_t i = 0; i < samples.size(); ++i) {
        pcm[i] = FloatToPcm16(samples[i] * gain);
    }
    Wave wave{};
    wave.frameCount = static_cast<unsigned int>(pcm.size());
    wave.sampleRate = static_cast<unsigned int>(kSampleRate);
    wave.sampleSize = 16;
    wave.channels = 1;
    wave.data = pcm.data();
    return LoadSoundFromWave(wave);
}

// f0 에서 f1 로 주파수가 흐르는 펄스파 효과음. expSweep 면 지수, 아니면 선형으로 흐르고
// 진폭은 (1-t)^decayPow 로 줄어든다
std::vector<float> SynthSweep(float durationSec, float f0, float f1, float duty, bool expSweep, float decayPow) {
    const int count = std::max(1, static_cast<int>(std::lround(durationSec * static_cast<float>(kSampleRate))));
    std::vector<float> out(static_cast<size_t>(count), 0.0f);
    float phase = 0.0f;
    for (int i = 0; i < count; ++i) {
        float t = static_cast<float>(i) / static_cast<float>(count);
        float freq = expSweep ? (f0 * std::pow(f1 / std::max(1.0f, f0), t)) : (f0 + (f1 - f0) * t);
        phase += freq / static_cast<float>(kSampleRate);
        float env = std::pow(1.0f - t, decayPow);
        out[static_cast<size_t>(i)] = PulseWave(phase, duty) * env;
    }
    ApplyEdgeFade(out);
    return out;
}

// (MIDI 노트, 길이 초) 목록을 이어 붙인 펄스파 멜로디. 노트마다 진폭이 (1-t)^decayPow 로 줄어든다
std::vector<float> SynthNotes(std::initializer_list<std::pair<int, float>> notes, float duty, float decayPow) {
    std::vector<float> out;
    for (const auto& [midi, durSec] : notes) {
        const int count = std::max(1, static_cast<int>(std::lround(durSec * static_cast<float>(kSampleRate))));
        const float freq = MidiToHz(midi);
        float phase = 0.0f;
        for (int i = 0; i < count; ++i) {
            float t = static_cast<float>(i) / static_cast<float>(count);
            phase += freq / static_cast<float>(kSampleRate);
            float env = std::pow(1.0f - t, decayPow);
            out.push_back(PulseWave(phase, duty) * env);
        }
    }
    ApplyEdgeFade(out);
    return out;
}

std::vector<float> SynthSfxSamples(SfxId sfx) {
    switch (sfx) {
        case SfxId::SwordSwing: {
            std::vector<float> out = SynthSweep(0.085f, 520.0f, 160.0f, 0.25f, true, 1.5f);
            LfsrNoise noise;
            for (size_t i = 0; i < out.size(); ++i) {
                float t = static_cast<float>(i) / static_cast<float>(out.size());
                out[i] = out[i] * 0.55f + noise.Next() * (1.0f - t) * 0.35f;
            }
            ApplyEdgeFade(out);
            return out;
        }
        case SfxId::SwordBeam:
            return SynthSweep(0.18f, 780.0f, 1380.0f, 0.125f, true, 1.2f);
        case SfxId::EnemyHit: {
            std::vector<float> out = SynthSweep(0.09f, 260.0f, 95.0f, 0.5f, true, 1.8f);
            LfsrNoise noise;
            for (size_t i = 0; i < out.size(); ++i) {
                float t = static_cast<float>(i) / static_cast<float>(out.size());
                out[i] = out[i] * 0.65f + noise.Next() * (1.0f - t) * 0.30f;
            }
            ApplyEdgeFade(out);
            return out;
        }
        case SfxId::EnemyDie: {
            std::vector<float> out = SynthSweep(0.24f, 340.0f, 55.0f, 0.5f, true, 1.3f);
            LfsrNoise noise;
            for (size_t i = 0; i < out.size(); ++i) {
                float t = static_cast<float>(i) / static_cast<float>(out.size());
                out[i] = out[i] * 0.5f + noise.Next() * (1.0f - t) * 0.45f;
            }
            ApplyEdgeFade(out);
            return out;
        }
        case SfxId::PlayerHurt:
            return SynthSweep(0.16f, 210.0f, 78.0f, 0.5f, false, 1.1f);
        case SfxId::ShieldGuard:
            return SynthNotes({{64, 0.045f}, {69, 0.065f}}, 0.25f, 1.6f);
        case SfxId::ParrySuccess: {
            // 밝고 날카로운 금속 링 + 2화음 상승
            const float dur = 0.24f;
            const int count = static_cast<int>(std::lround(dur * static_cast<float>(kSampleRate)));
            std::vector<float> out(static_cast<size_t>(count), 0.0f);
            float p1 = 0.0f;
            float p2 = 0.0f;
            for (int i = 0; i < count; ++i) {
                float t = static_cast<float>(i) / static_cast<float>(count);
                float f1 = (t < 0.30f) ? 1046.5f : 1567.98f;  // C6 -> G6
                float f2 = (t < 0.30f) ? 1318.5f : 2093.00f;  // E6 -> C7
                p1 += f1 / static_cast<float>(kSampleRate);
                p2 += f2 / static_cast<float>(kSampleRate);
                float env = std::pow(1.0f - t, 1.35f);
                out[static_cast<size_t>(i)] = (PulseWave(p1, 0.25f) * 0.6f + PulseWave(p2, 0.125f) * 0.4f) * env;
            }
            ApplyEdgeFade(out);
            return out;
        }
        case SfxId::EnemyShoot:
            return SynthSweep(0.11f, 660.0f, 280.0f, 0.125f, true, 1.5f);
        case SfxId::DoorLock:
            return SynthNotes({{50, 0.055f}, {43, 0.09f}}, 0.5f, 1.4f);
        case SfxId::DoorUnlock:
            return SynthNotes({{55, 0.055f}, {62, 0.055f}, {67, 0.10f}}, 0.25f, 1.3f);
        case SfxId::RelicPickup:
            return SynthNotes({{62, 0.07f}, {66, 0.07f}, {69, 0.07f}, {74, 0.18f}}, 0.25f, 1.1f);
        case SfxId::RoomTransition:
            return SynthSweep(0.14f, 220.0f, 392.0f, 0.125f, true, 1.4f);
        case SfxId::BossPhase2:
            return SynthNotes({{40, 0.09f}, {43, 0.09f}, {47, 0.09f}, {52, 0.22f}}, 0.5f, 1.0f);
        case SfxId::Victory:
            return SynthNotes({{62, 0.09f}, {66, 0.09f}, {69, 0.09f}, {74, 0.12f}, {78, 0.28f}}, 0.25f, 0.9f);
        case SfxId::GameOver:
            return SynthNotes({{57, 0.14f}, {55, 0.14f}, {53, 0.14f}, {50, 0.34f}}, 0.5f, 0.9f);
        case SfxId::Roll: {
            std::vector<float> out = SynthSweep(0.11f, 360.0f, 140.0f, 0.25f, true, 1.4f);
            LfsrNoise noise;
            for (size_t i = 0; i < out.size(); ++i) {
                float t = static_cast<float>(i) / static_cast<float>(out.size());
                out[i] = out[i] * 0.6f + noise.Next() * (1.0f - t) * 0.25f;
            }
            ApplyEdgeFade(out);
            return out;
        }
        case SfxId::TelegraphNormal:
            return SynthSweep(0.06f, 880.0f, 1180.0f, 0.125f, true, 1.4f);
        case SfxId::TelegraphUnparryable:
            return SynthNotes({{50, 0.055f}, {44, 0.075f}}, 0.5f, 1.2f);
        case SfxId::GuardBreak: {
            std::vector<float> out = SynthSweep(0.22f, 240.0f, 65.0f, 0.5f, true, 1.2f);
            LfsrNoise noise;
            for (size_t i = 0; i < out.size(); ++i) {
                float t = static_cast<float>(i) / static_cast<float>(out.size());
                out[i] = out[i] * 0.5f + noise.Next() * (1.0f - t) * 0.45f;
            }
            ApplyEdgeFade(out);
            return out;
        }
        case SfxId::WallSlam:
            return SynthSweep(0.09f, 180.0f, 70.0f, 0.5f, true, 1.5f);
        case SfxId::PillarCrash: {
            std::vector<float> out = SynthSweep(0.28f, 160.0f, 45.0f, 0.5f, true, 1.1f);
            LfsrNoise noise;
            for (size_t i = 0; i < out.size(); ++i) {
                float t = static_cast<float>(i) / static_cast<float>(out.size());
                out[i] = out[i] * 0.45f + noise.Next() * (1.0f - t) * 0.55f;
            }
            ApplyEdgeFade(out);
            return out;
        }
        case SfxId::Clank: {
            // 짧고 높은 금속 튕김: 하강하는 가는 펄스 두 개를 겹치고 앞머리에 잡음을 섞는다
            std::vector<float> high = SynthSweep(0.07f, 2600.0f, 1900.0f, 0.125f, true, 2.2f);
            std::vector<float> low = SynthSweep(0.07f, 1750.0f, 1400.0f, 0.25f, true, 2.0f);
            LfsrNoise noise;
            for (size_t i = 0; i < high.size(); ++i) {
                float t = static_cast<float>(i) / static_cast<float>(high.size());
                float l = i < low.size() ? low[i] : 0.0f;
                float burst = t < 0.2f ? noise.Next() * (0.2f - t) * 2.0f : 0.0f;
                high[i] = high[i] * 0.5f + l * 0.35f + burst * 0.3f;
            }
            ApplyEdgeFade(high);
            return high;
        }
        case SfxId::ChargeReady:
            // 차지 완료: 짧게 반짝이는 고음 3연타
            return SynthNotes({{84, 0.035f}, {91, 0.035f}, {96, 0.09f}}, 0.125f, 1.3f);
        case SfxId::SpinSlash: {
            // 회전 베기: 길게 올라갔다 내려오는 휘두름에 잡음을 섞는다
            std::vector<float> rise = SynthSweep(0.12f, 300.0f, 900.0f, 0.25f, true, 0.8f);
            std::vector<float> fall = SynthSweep(0.14f, 900.0f, 220.0f, 0.25f, true, 1.4f);
            rise.insert(rise.end(), fall.begin(), fall.end());
            LfsrNoise noise;
            for (size_t i = 0; i < rise.size(); ++i) {
                float t = static_cast<float>(i) / static_cast<float>(rise.size());
                rise[i] = rise[i] * 0.55f + noise.Next() * (1.0f - t) * 0.3f;
            }
            ApplyEdgeFade(rise);
            return rise;
        }
    }
    return {};
}

// 16분음표 스텝 기반 심리스 루프 BGM 합성기
std::vector<int16_t> SynthBgmLoop(float bpm, const std::array<int, 16>& melodyPattern,
                                  const std::array<int, 16>& bassPattern, const std::array<int, 16>& arpChordOffsets,
                                  int rootMidi, bool bossMode) {
    // 8마디 = 128 스텝 (한 마디 = 16분음표 16개)
    constexpr int kSteps = 128;
    const double stepDurSec = 60.0 / static_cast<double>(bpm) / 4.0;
    const int samplesPerStep = static_cast<int>(std::lround(stepDurSec * static_cast<double>(kSampleRate)));
    const int totalSamples = kSteps * samplesPerStep;

    std::vector<int16_t> pcm(static_cast<size_t>(totalSamples), 0);
    float melPhase = 0.0f;
    float arpPhase = 0.0f;
    float bassPhase = 0.0f;
    LfsrNoise noise;

    // 정수 주기 경계로 맞추지 않아도 위상 연속으로 심리스 루프 유지
    for (int step = 0; step < kSteps; ++step) {
        const int bar = step / 16;
        const int local = step % 16;
        // 2마디마다 루트 변화 (D단조/E단조 진행)
        static constexpr std::array<int, 4> kBarTranspose = {0, -2, -4, -2};
        const int transpose = kBarTranspose[(bar / 2) % 4];

        const int melRel = melodyPattern[static_cast<size_t>(local)];
        const int bassRel = bassPattern[static_cast<size_t>(local)];
        const int arpRel = arpChordOffsets[static_cast<size_t>(local % 4)];

        const float melFreq = (melRel >= 0) ? MidiToHz(rootMidi + 12 + melRel + transpose) : 0.0f;
        const float bassFreq = (bassRel >= 0) ? MidiToHz(rootMidi - 12 + bassRel + transpose) : 0.0f;
        const float arpFreq = MidiToHz(rootMidi + arpRel + transpose);

        const bool kick = (local == 0 || local == 8 || (bossMode && (local == 4 || local == 12)));
        const bool hat = (local % 2 == 1) || (bossMode && local % 4 == 2);

        for (int i = 0; i < samplesPerStep; ++i) {
            float t = static_cast<float>(i) / static_cast<float>(samplesPerStep);
            float mix = 0.0f;

            if (melFreq > 0.0f) {
                melPhase += melFreq / static_cast<float>(kSampleRate);
                float env = std::pow(1.0f - t, 1.15f);
                mix += PulseWave(melPhase, 0.25f) * env * 0.34f;
            }
            if (bassFreq > 0.0f) {
                bassPhase += bassFreq / static_cast<float>(kSampleRate);
                float env = std::pow(1.0f - t, 0.65f);
                mix += TriangleWave(bassPhase) * env * 0.42f;
            }
            arpPhase += arpFreq / static_cast<float>(kSampleRate);
            mix += PulseWave(arpPhase, 0.125f) * std::pow(1.0f - t, 1.5f) * 0.16f;

            if (kick) {
                float kEnv = std::pow(1.0f - t, 2.8f);
                mix += noise.Next() * kEnv * (bossMode ? 0.26f : 0.18f);
            } else if (hat) {
                float hEnv = std::pow(1.0f - t, 4.0f);
                mix += noise.Next() * hEnv * 0.09f;
            }

            pcm[static_cast<size_t>(step * samplesPerStep + i)] = FloatToPcm16(mix * kMasterBgmGain);
        }
    }
    return pcm;
}

}  // namespace

AudioSystem::~AudioSystem() { Shutdown(); }

void AudioSystem::Init() {
    if (initialized_) {
        return;
    }
    // 장치가 없으면 재생 경로가 모두 IsAudioDeviceReady 로 막히므로 PCM 합성도 하지 않는다
    if (!IsAudioDeviceReady()) {
        return;
    }

    // D단조 던전 테마 (120 BPM)
    static constexpr std::array<int, 16> kDungeonMel = {0, -1, 3, -1, 7, 5, 3, -1, 2, -1, 5, -1, 7, 8, 7, 3};
    static constexpr std::array<int, 16> kDungeonBass = {0, -1, 0, -1, 7, -1, 0, -1, 5, -1, 5, -1, 7, -1, 3, -1};
    static constexpr std::array<int, 16> kDungeonArp = {0, 3, 7, 12, 0, 3, 7, 12, 0, 3, 7, 12, 0, 3, 7, 12};
    dungeonBgmPcm_ = SynthBgmLoop(120.0f, kDungeonMel, kDungeonBass, kDungeonArp, 62 /*D4*/, false);
    dungeon2BgmPcm_ = SynthBgmLoop(112.0f, kDungeonMel, kDungeonBass, kDungeonArp, 60 /*C4*/, false);
    dungeon3BgmPcm_ = SynthBgmLoop(132.0f, kDungeonMel, kDungeonBass, kDungeonArp, 64 /*E4*/, true);

    // E단조/프리지안 보스 테마 (150 BPM)
    static constexpr std::array<int, 16> kBossMel = {0, 1, 4, -1, 7, 8, 7, 4, 5, 4, 1, -1, 7, 10, 8, 7};
    static constexpr std::array<int, 16> kBossBass = {0, 0, 12, 0, 0, 0, 12, 0, 1, 1, 13, 1, 7, 7, 12, 7};
    static constexpr std::array<int, 16> kBossArp = {0, 4, 7, 12, 0, 4, 7, 12, 0, 4, 7, 12, 0, 4, 7, 12};
    bossBgmPcm_ = SynthBgmLoop(150.0f, kBossMel, kBossBass, kBossArp, 64 /*E4*/, true);

    streamChunk_.resize(kStreamBufferFrames, 0);

    for (size_t i = 0; i < kSfxCount; ++i) {
        std::vector<float> samples = SynthSfxSamples(static_cast<SfxId>(i));
        if (!samples.empty()) {
            sfxSounds_[i] = BuildSoundFromFloat(samples, kMasterSfxGain);
            sfxLoaded_[i] = (sfxSounds_[i].frameCount > 0);
        }
    }
    SetAudioStreamBufferSizeDefault(kStreamBufferFrames);
    bgmStream_ = LoadAudioStream(kSampleRate, 16, 1);
    bgmStreamLoaded_ = (bgmStream_.buffer != nullptr);

    initialized_ = true;
    RefreshStreamState();
}

void AudioSystem::Shutdown() {
    if (!initialized_) {
        return;
    }
    if (IsAudioDeviceReady()) {
        if (bgmStreamLoaded_) {
            StopAudioStream(bgmStream_);
            UnloadAudioStream(bgmStream_);
        }
        for (size_t i = 0; i < kSfxCount; ++i) {
            if (sfxLoaded_[i]) {
                UnloadSound(sfxSounds_[i]);
            }
        }
    }
    sfxLoaded_.fill(false);
    sfxSounds_.fill(Sound{});
    bgmStream_ = AudioStream{};
    bgmStreamLoaded_ = false;
    bgmPlaying_ = false;
    dungeonBgmPcm_.clear();
    dungeon2BgmPcm_.clear();
    dungeon3BgmPcm_.clear();
    bossBgmPcm_.clear();
    streamChunk_.clear();
    currentBgm_ = BgmTrack::None;
    bgmCursor_ = 0;
    initialized_ = false;
}

void AudioSystem::PlaySfx(SfxId sfx) {
    if (!initialized_ || muted_ || !IsAudioDeviceReady()) {
        return;
    }
    size_t idx = static_cast<size_t>(sfx);
    if (idx < kSfxCount && sfxLoaded_[idx]) {
        PlaySound(sfxSounds_[idx]);
    }
}

void AudioSystem::SetBgm(BgmTrack track) {
    if (currentBgm_ == track) {
        return;
    }
    currentBgm_ = track;
    bgmCursor_ = 0;
    RefreshStreamState();
}

void AudioSystem::SetPaused(bool paused) {
    if (paused_ == paused) {
        return;
    }
    paused_ = paused;
    RefreshStreamState();
}

void AudioSystem::ToggleMute() { SetMuted(!muted_); }

void AudioSystem::SetMuted(bool muted) {
    muted_ = muted;
    RefreshStreamState();
}

// 음소거·일시정지·트랙 없음 중 하나라도 해당하면 스트림을 멈추고, 아니면 재생한다
void AudioSystem::RefreshStreamState() {
    if (!initialized_ || !bgmStreamLoaded_ || !IsAudioDeviceReady()) {
        return;
    }
    const bool shouldPlay = !muted_ && !paused_ && currentBgm_ != BgmTrack::None;
    if (shouldPlay && !bgmPlaying_) {
        PlayAudioStream(bgmStream_);
        bgmPlaying_ = true;
    } else if (!shouldPlay && bgmPlaying_) {
        PauseAudioStream(bgmStream_);
        bgmPlaying_ = false;
    }
}

// BGM 은 PCM 전체를 미리 합성해 두고 스트림 버퍼가 비는 대로 조각을 이어 채운다. 끝에 닿으면 처음으로 돌아가 루프한다
void AudioSystem::Update() {
    if (!initialized_ || !bgmStreamLoaded_ || !bgmPlaying_ || !IsAudioDeviceReady()) {
        return;
    }
    const std::vector<int16_t>* src = nullptr;
    if (currentBgm_ == BgmTrack::Dungeon) {
        src = &dungeonBgmPcm_;
    } else if (currentBgm_ == BgmTrack::DungeonFloor2) {
        src = &dungeon2BgmPcm_;
    } else if (currentBgm_ == BgmTrack::DungeonFloor3) {
        src = &dungeon3BgmPcm_;
    } else if (currentBgm_ == BgmTrack::Boss) {
        src = &bossBgmPcm_;
    }
    if (!src || src->empty()) {
        return;
    }

    while (IsAudioStreamProcessed(bgmStream_)) {
        const size_t total = src->size();
        for (int i = 0; i < kStreamBufferFrames; ++i) {
            streamChunk_[static_cast<size_t>(i)] = (*src)[bgmCursor_];
            bgmCursor_++;
            if (bgmCursor_ >= total) {
                bgmCursor_ = 0;
            }
        }
        UpdateAudioStream(bgmStream_, streamChunk_.data(), kStreamBufferFrames);
    }
}

}  // namespace game
