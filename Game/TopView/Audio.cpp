#include "Audio.h"

#include <array>
#include <cmath>
#include <vector>

#include "Framework/Synth.h"

namespace game {
namespace {

namespace synth = framework::synth;

// 마스터 게인은 SFX 가 BGM 을 덮지 않게 둘의 비율을 정한다
constexpr float kMasterSfxGain = 0.34f;
constexpr float kMasterBgmGain = 0.20f;
constexpr size_t kSfxCount = static_cast<size_t>(SfxId::Shatter) + 1;

std::vector<float> SfxSamples(SfxId sfx) {
    switch (sfx) {
        case SfxId::SwordSwing: {
            std::vector<float> out = synth::Sweep(0.085f, 520.0f, 160.0f, 0.25f, true, 1.5f);
            synth::MixDecayingNoise(out, 0.55f, 0.35f);
            return out;
        }
        case SfxId::SwordBeam:
            return synth::Sweep(0.18f, 780.0f, 1380.0f, 0.125f, true, 1.2f);
        case SfxId::EnemyHit: {
            std::vector<float> out = synth::Sweep(0.09f, 260.0f, 95.0f, 0.5f, true, 1.8f);
            synth::MixDecayingNoise(out, 0.65f, 0.30f);
            return out;
        }
        case SfxId::EnemyDie: {
            std::vector<float> out = synth::Sweep(0.24f, 340.0f, 55.0f, 0.5f, true, 1.3f);
            synth::MixDecayingNoise(out, 0.5f, 0.45f);
            return out;
        }
        case SfxId::PlayerHurt:
            return synth::Sweep(0.16f, 210.0f, 78.0f, 0.5f, false, 1.1f);
        case SfxId::ShieldGuard:
            return synth::Notes({{64, 0.045f}, {69, 0.065f}}, 0.25f, 1.6f);
        case SfxId::ParrySuccess: {
            // 밝고 날카로운 금속 링 + 2화음 상승
            const float dur = 0.24f;
            const int count = static_cast<int>(std::lround(dur * static_cast<float>(synth::kSampleRate)));
            std::vector<float> out(static_cast<size_t>(count), 0.0f);
            float p1 = 0.0f;
            float p2 = 0.0f;
            for (int i = 0; i < count; ++i) {
                float t = static_cast<float>(i) / static_cast<float>(count);
                float f1 = (t < 0.30f) ? 1046.5f : 1567.98f;  // C6 -> G6
                float f2 = (t < 0.30f) ? 1318.5f : 2093.00f;  // E6 -> C7
                p1 += f1 / static_cast<float>(synth::kSampleRate);
                p2 += f2 / static_cast<float>(synth::kSampleRate);
                float env = std::pow(1.0f - t, 1.35f);
                out[static_cast<size_t>(i)] =
                    (synth::PulseWave(p1, 0.25f) * 0.6f + synth::PulseWave(p2, 0.125f) * 0.4f) * env;
            }
            synth::ApplyEdgeFade(out);
            return out;
        }
        case SfxId::EnemyShoot:
            return synth::Sweep(0.11f, 660.0f, 280.0f, 0.125f, true, 1.5f);
        case SfxId::DoorLock:
            return synth::Notes({{50, 0.055f}, {43, 0.09f}}, 0.5f, 1.4f);
        case SfxId::DoorUnlock:
            return synth::Notes({{55, 0.055f}, {62, 0.055f}, {67, 0.10f}}, 0.25f, 1.3f);
        case SfxId::RelicPickup:
            return synth::Notes({{62, 0.07f}, {66, 0.07f}, {69, 0.07f}, {74, 0.18f}}, 0.25f, 1.1f);
        case SfxId::RoomTransition:
            return synth::Sweep(0.14f, 220.0f, 392.0f, 0.125f, true, 1.4f);
        case SfxId::BossPhase2:
            return synth::Notes({{40, 0.09f}, {43, 0.09f}, {47, 0.09f}, {52, 0.22f}}, 0.5f, 1.0f);
        case SfxId::Victory:
            return synth::Notes({{62, 0.09f}, {66, 0.09f}, {69, 0.09f}, {74, 0.12f}, {78, 0.28f}}, 0.25f, 0.9f);
        case SfxId::GameOver:
            return synth::Notes({{57, 0.14f}, {55, 0.14f}, {53, 0.14f}, {50, 0.34f}}, 0.5f, 0.9f);
        case SfxId::Roll: {
            std::vector<float> out = synth::Sweep(0.11f, 360.0f, 140.0f, 0.25f, true, 1.4f);
            synth::MixDecayingNoise(out, 0.6f, 0.25f);
            return out;
        }
        case SfxId::TelegraphNormal:
            return synth::Sweep(0.06f, 880.0f, 1180.0f, 0.125f, true, 1.4f);
        case SfxId::TelegraphUnparryable:
            return synth::Notes({{50, 0.055f}, {44, 0.075f}}, 0.5f, 1.2f);
        case SfxId::GuardBreak: {
            std::vector<float> out = synth::Sweep(0.22f, 240.0f, 65.0f, 0.5f, true, 1.2f);
            synth::MixDecayingNoise(out, 0.5f, 0.45f);
            return out;
        }
        case SfxId::WallSlam:
            return synth::Sweep(0.09f, 180.0f, 70.0f, 0.5f, true, 1.5f);
        case SfxId::PillarCrash: {
            std::vector<float> out = synth::Sweep(0.28f, 160.0f, 45.0f, 0.5f, true, 1.1f);
            synth::MixDecayingNoise(out, 0.45f, 0.55f);
            return out;
        }
        case SfxId::Clank: {
            // 짧고 높은 금속 튕김: 하강하는 가는 펄스 두 개를 겹치고 앞머리에 잡음을 섞는다
            std::vector<float> high = synth::Sweep(0.07f, 2600.0f, 1900.0f, 0.125f, true, 2.2f);
            std::vector<float> low = synth::Sweep(0.07f, 1750.0f, 1400.0f, 0.25f, true, 2.0f);
            synth::LfsrNoise noise;
            for (size_t i = 0; i < high.size(); ++i) {
                float t = static_cast<float>(i) / static_cast<float>(high.size());
                float l = i < low.size() ? low[i] : 0.0f;
                float burst = t < 0.2f ? noise.Next() * (0.2f - t) * 2.0f : 0.0f;
                high[i] = high[i] * 0.5f + l * 0.35f + burst * 0.3f;
            }
            synth::ApplyEdgeFade(high);
            return high;
        }
        case SfxId::ChargeReady:
            // 차지 완료: 짧게 반짝이는 고음 3연타
            return synth::Notes({{84, 0.035f}, {91, 0.035f}, {96, 0.09f}}, 0.125f, 1.3f);
        case SfxId::SpinSlash: {
            // 회전 베기: 길게 올라갔다 내려오는 휘두름에 잡음을 섞는다
            std::vector<float> rise = synth::Sweep(0.12f, 300.0f, 900.0f, 0.25f, true, 0.8f);
            std::vector<float> fall = synth::Sweep(0.14f, 900.0f, 220.0f, 0.25f, true, 1.4f);
            rise.insert(rise.end(), fall.begin(), fall.end());
            synth::MixDecayingNoise(rise, 0.55f, 0.3f);
            return rise;
        }
        case SfxId::CoinPickup:
            // 동전: 짧은 고음 두 번
            return synth::Notes({{88, 0.03f}, {93, 0.06f}}, 0.25f, 1.6f);
        case SfxId::DialogueAdvance:
            // 대사 넘김: 아주 짧고 작은 딸깍
            return synth::Notes({{76, 0.025f}}, 0.5f, 2.0f);
        case SfxId::Shatter: {
            // 항아리·해골 더미 깨짐: 짧게 떨어지는 둔탁한 톡에 잡음을 많이 섞는다
            std::vector<float> out = synth::Sweep(0.12f, 700.0f, 260.0f, 0.5f, true, 1.8f);
            synth::MixDecayingNoise(out, 0.7f, 0.35f);
            return out;
        }
    }
    return {};
}

// D단조 던전 테마. 2마디마다 루트가 내려갔다 돌아온다
constexpr std::array<int, 16> kDungeonMel = {0, -1, 3, -1, 7, 5, 3, -1, 2, -1, 5, -1, 7, 8, 7, 3};
constexpr std::array<int, 16> kDungeonBass = {0, -1, 0, -1, 7, -1, 0, -1, 5, -1, 5, -1, 7, -1, 3, -1};
constexpr std::array<int, 4> kDungeonArp = {0, 3, 7, 12};
// E단조/프리지안 보스 테마
constexpr std::array<int, 16> kBossMel = {0, 1, 4, -1, 7, 8, 7, 4, 5, 4, 1, -1, 7, 10, 8, 7};
constexpr std::array<int, 16> kBossBass = {0, 0, 12, 0, 0, 0, 12, 0, 1, 1, 13, 1, 7, 7, 12, 7};
constexpr std::array<int, 4> kBossArp = {0, 4, 7, 12};
constexpr std::array<int, 4> kBarTranspose = {0, -2, -4, -2};

// BgmTrack 값 순서. None 칸은 비워 둔다
std::vector<int16_t> BgmPcm(BgmTrack track) {
    synth::LoopSong song;
    switch (track) {
        case BgmTrack::None:
            return {};
        case BgmTrack::Dungeon:
            song = {120.0f, 62 /*D4*/, kDungeonMel, kDungeonBass, kDungeonArp, kBarTranspose, false};
            break;
        case BgmTrack::DungeonFloor2:
            song = {112.0f, 60 /*C4*/, kDungeonMel, kDungeonBass, kDungeonArp, kBarTranspose, false};
            break;
        case BgmTrack::DungeonFloor3:
            song = {132.0f, 64 /*E4*/, kDungeonMel, kDungeonBass, kDungeonArp, kBarTranspose, true};
            break;
        case BgmTrack::Boss:
            song = {150.0f, 64 /*E4*/, kBossMel, kBossBass, kBossArp, kBarTranspose, true};
            break;
    }
    return synth::RenderLoop(song, kMasterBgmGain);
}

}  // namespace

void AudioSystem::Init() {
    if (!player_.Init()) {
        return;
    }
    for (size_t i = 0; i < kSfxCount; ++i) {
        player_.LoadSfx(static_cast<int>(i), SfxSamples(static_cast<SfxId>(i)), kMasterSfxGain);
    }
    for (BgmTrack track : {BgmTrack::Dungeon, BgmTrack::DungeonFloor2, BgmTrack::DungeonFloor3, BgmTrack::Boss}) {
        player_.LoadBgm(static_cast<int>(track), BgmPcm(track));
    }
}

void AudioSystem::SetBgm(BgmTrack track) {
    player_.SetBgm(track == BgmTrack::None ? framework::AudioPlayer::kNoBgm : static_cast<int>(track));
}

}  // namespace game
