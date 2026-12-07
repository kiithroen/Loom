#include "Framework/Synth.h"

#include <algorithm>
#include <cmath>

namespace framework::synth {

int16_t FloatToPcm16(float sample) {
    if (!std::isfinite(sample)) {
        return 0;
    }
    float clamped = std::clamp(sample, -1.0f, 1.0f);
    return static_cast<int16_t>(std::lround(clamped * 32767.0f));
}

float PulseWave(float phase, float duty) {
    float frac = phase - std::floor(phase);
    return (frac < duty) ? 1.0f : -1.0f;
}

float TriangleWave(float phase) {
    float frac = phase - std::floor(phase);
    return 1.0f - 4.0f * std::abs(frac - 0.5f);
}

float MidiToHz(int midiNote) {
    return 440.0f * std::pow(2.0f, static_cast<float>(midiNote - 69) / 12.0f);
}

void ApplyEdgeFade(std::vector<float>& buf, int fadeInSamples, int fadeOutSamples) {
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

std::vector<float> Sweep(float durationSec, float f0, float f1, float duty, bool expSweep, float decayPow) {
    const int count = std::max(1, static_cast<int>(std::lround(durationSec * static_cast<float>(kSampleRate))));
    std::vector<float> out(static_cast<size_t>(count), 0.0f);
    float phase = 0.0f;
    for (int i = 0; i < count; ++i) {
        float t = static_cast<float>(i) / static_cast<float>(count);
        float freq = expSweep ? (std::max(1.0f, f0) * std::pow(std::max(1.0f, f1) / std::max(1.0f, f0), t))
                              : (f0 + (f1 - f0) * t);
        phase += freq / static_cast<float>(kSampleRate);
        float env = std::pow(1.0f - t, decayPow);
        out[static_cast<size_t>(i)] = PulseWave(phase, duty) * env;
    }
    ApplyEdgeFade(out);
    return out;
}

std::vector<float> Notes(std::initializer_list<std::pair<int, float>> notes, float duty, float decayPow) {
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

void MixDecayingNoise(std::vector<float>& buf, float toneGain, float noiseGain) {
    LfsrNoise noise;
    for (size_t i = 0; i < buf.size(); ++i) {
        float t = static_cast<float>(i) / static_cast<float>(buf.size());
        buf[i] = buf[i] * toneGain + noise.Next() * (1.0f - t) * noiseGain;
    }
    ApplyEdgeFade(buf);
}

std::vector<int16_t> RenderLoop(const LoopSong& song, float gain) {
    if (song.bpm <= 0) {
        return {};
    }
    // 8마디 = 128 스텝 (한 마디 = 16분음표 16개)
    constexpr int kSteps = 128;
    const double stepDurSec = 60.0 / static_cast<double>(song.bpm) / 4.0;
    const int samplesPerStep = std::max(1, static_cast<int>(std::lround(stepDurSec * static_cast<double>(kSampleRate))));
    const int totalSamples = kSteps * samplesPerStep;

    std::vector<int16_t> pcm(static_cast<size_t>(totalSamples), 0);
    float melPhase = 0.0f;
    float arpPhase = 0.0f;
    float bassPhase = 0.0f;
    LfsrNoise noise;

    for (int step = 0; step < kSteps; ++step) {
        const int bar = step / 16;
        const int local = step % 16;
        const int transpose = song.barTranspose[static_cast<size_t>((bar / 2) % 4)];

        const int melRel = song.melody[static_cast<size_t>(local)];
        const int bassRel = song.bass[static_cast<size_t>(local)];
        const int arpRel = song.arp[static_cast<size_t>(local % 4)];

        const float melFreq = (melRel >= 0) ? MidiToHz(song.rootMidi + 12 + melRel + transpose) : 0.0f;
        const float bassFreq = (bassRel >= 0) ? MidiToHz(song.rootMidi - 12 + bassRel + transpose) : 0.0f;
        const float arpFreq = MidiToHz(song.rootMidi + arpRel + transpose);

        const bool kick = (local == 0 || local == 8 || (song.heavyDrums && (local == 4 || local == 12)));
        const bool hat = (local % 2 == 1) || (song.heavyDrums && local % 4 == 2);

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
                mix += noise.Next() * kEnv * (song.heavyDrums ? 0.26f : 0.18f);
            } else if (hat) {
                float hEnv = std::pow(1.0f - t, 4.0f);
                mix += noise.Next() * hEnv * 0.09f;
            }

            pcm[static_cast<size_t>(step * samplesPerStep + i)] = FloatToPcm16(mix * gain);
        }
    }
    return pcm;
}

std::vector<uint8_t> EncodeWavPcm16Mono(const std::vector<int16_t>& pcm) {
    constexpr size_t kMaxSamples = (static_cast<size_t>(std::numeric_limits<int>::max()) - 44u) / 2u;
    if (pcm.size() > kMaxSamples) {
        return {};
    }
    const uint32_t dataBytes = static_cast<uint32_t>(pcm.size() * 2);
    std::vector<uint8_t> out;
    out.reserve(44 + dataBytes);
    auto tag = [&](const char* fourCC) { out.insert(out.end(), fourCC, fourCC + 4); };
    auto u16 = [&](uint32_t v) {
        out.push_back(static_cast<uint8_t>(v & 0xffu));
        out.push_back(static_cast<uint8_t>((v >> 8) & 0xffu));
    };
    auto u32 = [&](uint32_t v) {
        u16(v & 0xffffu);
        u16(v >> 16);
    };
    constexpr uint32_t kChannels = 1;
    constexpr uint32_t kBytesPerSample = 2;
    tag("RIFF");
    u32(36 + dataBytes);
    tag("WAVE");
    tag("fmt ");
    u32(16);  // PCM fmt 덩어리 크기
    u16(1);   // PCM
    u16(kChannels);
    u32(static_cast<uint32_t>(kSampleRate));
    u32(static_cast<uint32_t>(kSampleRate) * kChannels * kBytesPerSample);
    u16(kChannels * kBytesPerSample);
    u16(16);
    tag("data");
    u32(dataBytes);
    for (const int16_t sample : pcm) {
        u16(static_cast<uint16_t>(sample));
    }
    return out;
}

}  // namespace framework::synth
