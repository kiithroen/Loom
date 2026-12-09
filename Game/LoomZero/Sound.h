#pragma once

#include <cstdint>
#include <vector>

namespace loomzero {

// 한 번 나는 효과음. 값이 오디오 재생기의 효과음 칸 번호이고, 스크립트에는 같은 이름의 호스트 enum Sfx 로 보인다(멤버 이름은 SfxName).
// 동작에 딸린 소리(점프·대시·샷·적 탄·충전 완료)는 호스트 동사가, 판정으로 생기는 소리(명중·튕김·탄 지우기·저스트 대시·표식 격발·폭발·피격·착지·문)는 World 가 내고,
// 스크립트가 골라야 하는 소리(베기 종류)는 스크립트가 PlaySfx 로 낸다
enum class Sfx : uint8_t {
    Jump,
    Land,
    Dash,
    Slash,
    SlashFinish,
    ChargeSlash,
    Shot,
    ChargedShot,
    ChargeReady,
    ShotHit,
    SaberHit,
    Deflect,
    Cut,
    Dodge,
    MarkBurst,
    Explode,
    BossExplode,
    EnemyShot,
    PlayerHurt,
    PlayerDie,
    Door,
    PoiseBreak,
};
inline constexpr int kSfxCount = static_cast<int>(Sfx::PoiseBreak) + 1;
// 호스트 enum Sfx 의 멤버 이름
const char* SfxName(Sfx sfx);

// 상태가 이어지는 동안 되풀이해 트는 루프 효과음. 한 번에 하나만 난다(World::CurrentLoop). 값이 재생기의 루프 칸 번호다
enum class SfxLoop : uint8_t { None, Charging, Charged };
inline constexpr int kSfxLoopCount = static_cast<int>(SfxLoop::Charged) + 1;

// 효과음 파형(-1~1, framework::synth::kSampleRate 모노). 소리끼리의 크기 비율까지 들어 있고 마스터 게인은 재생 쪽이 곱한다.
// 같은 인자면 늘 같은 샘플이다
std::vector<float> SfxSamples(Sfx sfx);
// 루프 효과음 파형(SfxSamples 와 같은 규약). 끝에서 처음으로 바로 이어 붙여 되풀이한다. None 은 비어 있다
std::vector<float> LoopSamples(SfxLoop loop);

}  // namespace loomzero
