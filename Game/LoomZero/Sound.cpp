#include "Sound.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "Framework/Synth.h"

namespace loomzero {
namespace {

namespace synth = framework::synth;

constexpr float kRate = static_cast<float>(synth::kSampleRate);

size_t SampleCount(float sec) { return static_cast<size_t>(std::lround(sec * kRate)); }

std::vector<float> Scaled(std::vector<float> buf, float gain) {
    for (float& s : buf) {
        s *= gain;
    }
    return buf;
}

// dst 의 offset 샘플부터 src 를 gain 배 해 더한다. src 가 넘치면 dst 를 늘린다
void MixInto(std::vector<float>& dst, const std::vector<float>& src, float gain, size_t offset = 0) {
    if (dst.size() < offset + src.size()) {
        dst.resize(offset + src.size(), 0.0f);
    }
    for (size_t i = 0; i < src.size(); ++i) {
        dst[offset + i] += src[i] * gain;
    }
}

// 낮은 주기 잡음. hold 샘플마다 LFSR 값을 새로 뽑으므로 hold 가 길수록 낮고 둔하다(폭발·대시는 길게, 베기 바람은 짧게).
// 진폭은 (1-t)^decayPow 로 줄고 양끝 페이드를 건다. 부를 때마다 LFSR 을 처음 상태에서 시작해 같은 인자면 같은 잡음이다
std::vector<float> HeldNoise(float sec, int hold, float decayPow) {
    const size_t n = SampleCount(sec);
    const size_t step = static_cast<size_t>(std::max(hold, 1));
    std::vector<float> out(n);
    synth::LfsrNoise noise;
    float value = 0.0f;
    for (size_t i = 0; i < n; ++i) {
        if (i % step == 0) {
            value = noise.Next();
        }
        const float t = static_cast<float>(i) / static_cast<float>(n);
        out[i] = value * std::pow(1.0f - t, decayPow);
    }
    synth::ApplyEdgeFade(out);
    return out;
}

// 짧고 높은 금속 튕김: 내려가는 가는 펄스 두 개를 겹치고 앞머리에 잡음을 섞는다
std::vector<float> Clank() {
    std::vector<float> high = synth::Sweep(0.07f, 2600.0f, 1900.0f, 0.125f, true, 2.2f);
    const std::vector<float> low = synth::Sweep(0.07f, 1750.0f, 1400.0f, 0.25f, true, 2.0f);
    synth::LfsrNoise noise;
    for (size_t i = 0; i < high.size(); ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(high.size());
        const float l = i < low.size() ? low[i] : 0.0f;
        const float burst = t < 0.2f ? noise.Next() * (0.2f - t) * 2.0f : 0.0f;
        high[i] = high[i] * 0.5f + l * 0.35f + burst * 0.3f;
    }
    synth::ApplyEdgeFade(high);
    return high;
}

// 모으는 중: 낮은 데서 riseSec 동안 지수로 오른 뒤 꼭대기 높이를 잇는 펄스. 듀티를 빠르게 바꿔 떨리는 소리를 내고, 오를수록 커진다.
// 끝에서 처음으로 되풀이하면 다시 낮은 데서 오른다(양끝 페이드로 이음매의 딸깍을 막는다)
std::vector<float> ChargingLoop() {
    const size_t n = SampleCount(1.0f);
    const size_t rise = SampleCount(0.75f);
    const size_t flicker = SampleCount(1.0f / 40.0f);
    std::vector<float> out(n);
    float phase = 0.0f;
    for (size_t i = 0; i < n; ++i) {
        const float t = static_cast<float>(std::min(i, rise)) / static_cast<float>(rise);
        phase += 220.0f * std::pow(4.0f, t) / kRate;
        phase -= std::floor(phase);
        const float duty = (i / flicker) % 2 == 0 ? 0.25f : 0.125f;
        out[i] = synth::PulseWave(phase, duty) * (0.25f + 0.25f * t);
    }
    synth::ApplyEdgeFade(out, 64, 256);
    return out;
}

// 두 높이를 segmentSec 마다 번갈아 내는 펄스. 칸마다 주기 수를 정수로 맞춰(주파수를 조금 옮긴다) 칸 끝마다 위상이 0 으로 돌아오므로,
// 칸 쌍을 pairs 번 이어 붙인 파형은 끝에서 처음으로 끊김 없이 이어진다. 페이드를 걸지 않는다
std::vector<float> Warble(float f1, float f2, float segmentSec, int pairs, float duty, float amp) {
    const size_t seg = SampleCount(segmentSec);
    std::vector<float> out;
    out.reserve(seg * 2 * static_cast<size_t>(pairs));
    for (int p = 0; p < pairs * 2; ++p) {
        const float target = p % 2 == 0 ? f1 : f2;
        const float cycles = std::max(1.0f, std::round(target * static_cast<float>(seg) / kRate));
        for (size_t i = 0; i < seg; ++i) {
            out.push_back(synth::PulseWave(cycles * static_cast<float>(i) / static_cast<float>(seg), duty) * amp);
        }
    }
    return out;
}

}  // namespace

const char* SfxName(Sfx sfx) {
    switch (sfx) {
        case Sfx::Jump: return "Jump";
        case Sfx::Land: return "Land";
        case Sfx::Dash: return "Dash";
        case Sfx::Slash: return "Slash";
        case Sfx::SlashFinish: return "SlashFinish";
        case Sfx::ChargeSlash: return "ChargeSlash";
        case Sfx::Shot: return "Shot";
        case Sfx::ChargedShot: return "ChargedShot";
        case Sfx::ChargeReady: return "ChargeReady";
        case Sfx::ShotHit: return "ShotHit";
        case Sfx::SaberHit: return "SaberHit";
        case Sfx::Deflect: return "Deflect";
        case Sfx::Cut: return "Cut";
        case Sfx::Dodge: return "Dodge";
        case Sfx::MarkBurst: return "MarkBurst";
        case Sfx::Explode: return "Explode";
        case Sfx::BossExplode: return "BossExplode";
        case Sfx::EnemyShot: return "EnemyShot";
        case Sfx::PlayerHurt: return "PlayerHurt";
        case Sfx::PlayerDie: return "PlayerDie";
        case Sfx::Door: return "Door";
        case Sfx::PoiseBreak: return "PoiseBreak";
    }
    return "";
}

// 레시피마다 섞는 소리의 게인 합이 1 을 넘지 않게 두고, 끝에 곱하는 값이 소리끼리의 크기 비율이다
std::vector<float> SfxSamples(Sfx sfx) {
    switch (sfx) {
        case Sfx::Jump:
            return Scaled(synth::Sweep(0.10f, 280.0f, 760.0f, 0.25f, true, 1.0f), 0.55f);
        case Sfx::Land: {
            std::vector<float> out = Scaled(synth::Sweep(0.06f, 150.0f, 70.0f, 0.5f, true, 1.6f), 0.6f);
            MixInto(out, HeldNoise(0.06f, 4, 1.6f), 0.4f);
            return Scaled(out, 0.35f);
        }
        case Sfx::Dash: {
            std::vector<float> out = Scaled(HeldNoise(0.18f, 2, 1.2f), 0.6f);
            MixInto(out, synth::Sweep(0.12f, 300.0f, 140.0f, 0.5f, true, 1.5f), 0.4f);
            return Scaled(out, 0.55f);
        }
        case Sfx::Slash: {
            std::vector<float> out = Scaled(synth::Sweep(0.10f, 1500.0f, 520.0f, 0.125f, true, 1.3f), 0.6f);
            MixInto(out, HeldNoise(0.10f, 1, 1.5f), 0.4f);
            return Scaled(out, 0.6f);
        }
        case Sfx::SlashFinish: {
            std::vector<float> out = Scaled(synth::Sweep(0.16f, 1800.0f, 360.0f, 0.125f, true, 1.1f), 0.55f);
            MixInto(out, HeldNoise(0.16f, 1, 1.2f), 0.45f);
            return Scaled(out, 0.7f);
        }
        case Sfx::ChargeSlash: {
            // 짧게 올라갔다가 길게 내려오는 휘두름에 잡음과 낮은 쿵을 섞는다
            std::vector<float> out = synth::Sweep(0.05f, 500.0f, 1700.0f, 0.25f, true, 0.3f);
            const std::vector<float> fall = synth::Sweep(0.24f, 1700.0f, 160.0f, 0.25f, true, 1.0f);
            out.insert(out.end(), fall.begin(), fall.end());
            out = Scaled(out, 0.55f);
            MixInto(out, HeldNoise(0.29f, 2, 1.0f), 0.3f);
            MixInto(out, synth::Sweep(0.16f, 140.0f, 50.0f, 0.5f, true, 1.2f), 0.15f, SampleCount(0.05f));
            return Scaled(out, 0.85f);
        }
        case Sfx::Shot:
            return Scaled(synth::Sweep(0.075f, 1300.0f, 760.0f, 0.25f, true, 1.3f), 0.45f);
        case Sfx::ChargedShot: {
            std::vector<float> out = Scaled(synth::Sweep(0.24f, 900.0f, 140.0f, 0.5f, true, 1.0f), 0.45f);
            MixInto(out, synth::Sweep(0.12f, 1800.0f, 900.0f, 0.125f, true, 1.2f), 0.25f);
            MixInto(out, HeldNoise(0.24f, 3, 1.2f), 0.3f);
            return Scaled(out, 0.8f);
        }
        case Sfx::ChargeReady:
            // 다 모음: 짧게 반짝이는 고음 3연타
            return Scaled(synth::Notes({{86, 0.035f}, {93, 0.035f}, {98, 0.08f}}, 0.125f, 1.2f), 0.5f);
        case Sfx::ShotHit: {
            std::vector<float> out = Scaled(synth::Sweep(0.05f, 600.0f, 260.0f, 0.5f, true, 1.6f), 0.6f);
            MixInto(out, HeldNoise(0.05f, 2, 1.5f), 0.4f);
            return Scaled(out, 0.4f);
        }
        case Sfx::SaberHit: {
            std::vector<float> out = Scaled(HeldNoise(0.12f, 3, 1.4f), 0.55f);
            MixInto(out, synth::Sweep(0.11f, 420.0f, 110.0f, 0.5f, true, 1.4f), 0.45f);
            return Scaled(out, 0.7f);
        }
        case Sfx::Deflect:
            return Scaled(Clank(), 0.5f);
        case Sfx::Cut: {
            // 지움: 짧게 터지는 잡음과 내려가는 펄스
            std::vector<float> out = Scaled(HeldNoise(0.06f, 1, 1.8f), 0.5f);
            MixInto(out, synth::Sweep(0.05f, 900.0f, 380.0f, 0.25f, true, 1.6f), 0.5f);
            return Scaled(out, 0.45f);
        }
        case Sfx::Dodge: {
            // 저스트 대시: 빠르게 올라가는 반짝임 세 음 위에 위로 빠져나가는 쓸림을 얹고, 짧은 잡음 바람을 깐다
            std::vector<float> out = Scaled(synth::Notes({{84, 0.03f}, {91, 0.03f}, {100, 0.14f}}, 0.25f, 1.0f), 0.45f);
            MixInto(out, synth::Sweep(0.12f, 700.0f, 2400.0f, 0.125f, true, 1.0f), 0.3f);
            MixInto(out, HeldNoise(0.10f, 1, 1.4f), 0.25f);
            return Scaled(out, 0.65f);
        }
        case Sfx::MarkBurst: {
            // 표식 격발: 묵직하게 터지는 잡음과 내려가는 쓸림 위에 높은 두 음을 얹어 일반 명중과 갈리게 한다
            std::vector<float> out = Scaled(HeldNoise(0.16f, 3, 1.3f), 0.4f);
            MixInto(out, synth::Sweep(0.18f, 520.0f, 90.0f, 0.5f, true, 1.3f), 0.35f);
            MixInto(out, synth::Notes({{88, 0.04f}, {95, 0.12f}}, 0.25f, 1.0f), 0.25f);
            return Scaled(out, 0.8f);
        }
        case Sfx::Explode: {
            std::vector<float> out = Scaled(HeldNoise(0.38f, 6, 1.0f), 0.65f);
            MixInto(out, synth::Sweep(0.30f, 260.0f, 45.0f, 0.5f, true, 1.2f), 0.35f);
            return Scaled(out, 0.75f);
        }
        case Sfx::BossExplode: {
            // 길게 우르릉거리는 바탕 위에 겹치지 않는 짧은 폭발 셋을 잇는다
            std::vector<float> out = Scaled(HeldNoise(1.1f, 8, 0.8f), 0.45f);
            MixInto(out, synth::Sweep(1.0f, 200.0f, 30.0f, 0.5f, true, 0.9f), 0.25f);
            const std::vector<float> burst = HeldNoise(0.25f, 5, 1.0f);
            for (float at : {0.25f, 0.5f, 0.75f}) {
                MixInto(out, burst, 0.3f, SampleCount(at));
            }
            return Scaled(out, 0.85f);
        }
        case Sfx::EnemyShot:
            return Scaled(synth::Sweep(0.09f, 560.0f, 300.0f, 0.125f, true, 1.4f), 0.35f);
        case Sfx::PlayerHurt: {
            // 5도 위로 겹친 두 펄스가 함께 내려간다
            std::vector<float> out = Scaled(synth::Sweep(0.18f, 820.0f, 220.0f, 0.5f, false, 0.9f), 0.55f);
            MixInto(out, synth::Sweep(0.18f, 1230.0f, 330.0f, 0.25f, false, 0.9f), 0.3f);
            MixInto(out, HeldNoise(0.08f, 2, 1.5f), 0.15f);
            return Scaled(out, 0.7f);
        }
        case Sfx::PlayerDie: {
            std::vector<float> out = Scaled(synth::Sweep(0.7f, 1000.0f, 60.0f, 0.5f, true, 0.8f), 0.5f);
            MixInto(out, HeldNoise(0.7f, 4, 0.9f), 0.5f);
            return Scaled(out, 0.8f);
        }
        case Sfx::Door: {
            // 셔터가 끌리는 낮은 잡음과 웅웅거림
            std::vector<float> out = Scaled(HeldNoise(0.28f, 10, 0.5f), 0.55f);
            MixInto(out, synth::Sweep(0.28f, 95.0f, 75.0f, 0.5f, false, 0.5f), 0.45f);
            return Scaled(out, 0.5f);
        }
        case Sfx::PoiseBreak: {
            // 브레이크: 무겁게 깨지는 잡음과 길게 떨어지는 낮은 쓸림 위에 내려가는 두 음을 이어 표식 격발보다 크고 길게 낸다
            std::vector<float> out = Scaled(HeldNoise(0.30f, 4, 1.1f), 0.45f);
            MixInto(out, synth::Sweep(0.36f, 700.0f, 60.0f, 0.5f, true, 1.0f), 0.3f);
            MixInto(out, synth::Notes({{79, 0.06f}, {67, 0.16f}}, 0.25f, 1.0f), 0.25f, SampleCount(0.04f));
            return Scaled(out, 0.85f);
        }
    }
    return {};
}

std::vector<float> LoopSamples(SfxLoop loop) {
    switch (loop) {
        case SfxLoop::None:
            return {};
        case SfxLoop::Charging:
            return ChargingLoop();
        case SfxLoop::Charged:
            // 다 모음: C6 과 G6 을 빠르게 번갈아 낸다
            return Warble(1046.5f, 1568.0f, 1.0f / 20.0f, 4, 0.25f, 0.4f);
    }
    return {};
}

}  // namespace loomzero
