#pragma once

#include <array>
#include <cstdint>
#include <initializer_list>
#include <utility>
#include <vector>

// 칩튠 파형 합성 코어. raylib 에 기대지 않는 순수 함수로, 같은 인자면 늘 같은 샘플을 만든다.
// 효과음은 -1~1 실수 샘플, BGM 은 게인을 곱한 PCM16 루프로 만든다. 재생은 AudioPlayer 가 맡는다
namespace framework::synth {

// 모든 음원의 샘플레이트. 22.05kHz 모노로 합성하고 재생한다
inline constexpr int kSampleRate = 22050;

// -1~1 로 자른 뒤 16bit 정수로 바꾼다
int16_t FloatToPcm16(float sample);

// 듀티비로 폭을 조절하는 펄스파. phase 는 주기 단위(정수부는 무시)
float PulseWave(float phase, float duty);

// -1~1 범위의 삼각파. phase 는 주기 단위
float TriangleWave(float phase);

// 결정적 15-bit LFSR 노이즈. 같은 상태에서 시작하면 늘 같은 열을 낸다
struct LfsrNoise {
    uint16_t state = 0x4001u;

    float Next() {
        uint16_t bit = static_cast<uint16_t>((state ^ (state >> 1)) & 1u);
        state = static_cast<uint16_t>((state >> 1) | (bit << 14));
        return (state & 1u) ? 1.0f : -1.0f;
    }
};

// MIDI 노트 번호를 주파수로 바꾼다(69번 = 440Hz 기준 평균율)
float MidiToHz(int midiNote);

// 버퍼 양끝에 선형 페이드를 걸어 클릭 소음을 막는다. 짧은 버퍼에서는 절반 길이를 넘기지 않는다
void ApplyEdgeFade(std::vector<float>& buf, int fadeInSamples = 32, int fadeOutSamples = 64);

// f0 에서 f1 로 주파수가 흐르는 펄스파. expSweep 면 지수, 아니면 선형으로 흐르고
// 진폭은 (1-t)^decayPow 로 줄어든다. 양끝 페이드까지 건다
std::vector<float> Sweep(float durationSec, float f0, float f1, float duty, bool expSweep, float decayPow);

// (MIDI 노트, 길이 초) 목록을 이어 붙인 펄스파 멜로디. 노트마다 진폭이 (1-t)^decayPow 로 줄어든다. 양끝 페이드까지 건다
std::vector<float> Notes(std::initializer_list<std::pair<int, float>> notes, float duty, float decayPow);

// 끝으로 갈수록 줄어드는 LFSR 노이즈를 섞는다: buf[i] = buf[i]*toneGain + noise*(1-t)*noiseGain. 그 뒤 양끝 페이드를 다시 건다
void MixDecayingNoise(std::vector<float>& buf, float toneGain, float noiseGain);

// 16분음표 16스텝 패턴 한 마디를 8마디 되풀이하는 루프 곡. 음 값은 루트에서 반음 수이고 -1 은 쉼표다.
// 멜로디는 루트+1옥타브 펄스, 베이스는 루트-1옥타브 삼각파, 아르페지오는 루트 옥타브 가는 펄스로 낸다
struct LoopSong {
    float bpm = 120.0f;
    int rootMidi = 60;
    std::array<int, 16> melody{};
    std::array<int, 16> bass{};
    std::array<int, 4> arp{};           // 한 스텝마다 다음 음으로 도는 아르페지오 화음 음정
    std::array<int, 4> barTranspose{};  // 2마디마다 차례로 바뀌는 조옮김(반음)
    bool heavyDrums = false;            // 킥을 4박으로 늘리고 하이햇을 더한다
};

// 곡을 gain 을 곱한 PCM16 루프로 합성한다. 파형 위상이 스텝 사이로 이어지므로 끝과 처음이 끊김 없이 이어진다
std::vector<int16_t> RenderLoop(const LoopSong& song, float gain);

// PCM16 모노 샘플을 kSampleRate 의 WAV 파일 바이트(44바이트 RIFF 머리 + 리틀 엔디언 데이터)로 싼다.
// AudioPlayer 가 BGM 을 메모리 WAV 의 raylib Music 으로 틀 때 쓴다
std::vector<uint8_t> EncodeWavPcm16Mono(const std::vector<int16_t>& pcm);

}  // namespace framework::synth
