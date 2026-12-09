#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "Entities.h"
#include "Framework/ScreenFx.h"
#include "Sound.h"

namespace loomzero {

// 잡몹이 쓰러진 자리의 폭발. 그리기 전용이다
struct Explosion {
    float x = 0.0f;  // 가운데(월드 픽셀)
    float y = 0.0f;
    int ticks = 0;   // 남은 틱
};

// 플레이어 움직임이 일으키는 먼지의 종류. 땅 대시, 착지, 벽 미끄럼(벽에 긁히는 불꽃), 벽차기
enum class DustKind : uint8_t { Dash, Land, WallSlide, WallKick };

// 플레이어 움직임이 일으키는 먼지. 그리기 전용이고 맞힌 자리 불꽃과 같은 수명 규칙을 따른다(dustTicks 틱)
struct Dust {
    float x = 0.0f;  // 기준점(월드 픽셀). 대시 먼지는 발 뒤 끝, 착지 먼지는 발밑 가운데, 벽 먼지·불꽃은 몸통이 벽에 닿은 발이다
    float y = 0.0f;
    DustKind kind = DustKind::Land;
    int facing = 1;  // 그때 플레이어가 보는 쪽. 대시 먼지는 그 뒤로, 벽 먼지·불꽃은 벽 반대쪽으로 그린다
    int ticks = 0;   // 남은 틱
};

// 맞힌 자리 불꽃의 종류. 세이버 명중, 일반 샷 명중, 차지샷 명중, 막는 잡몹에 튕긴 샷, 베어 지운 적 탄, 세이버에 터진 표식,
// 보스 샷 간격 안이라 피해 없이 사라진 일반 샷(약한 불꽃)
enum class HitSparkKind : uint8_t { Saber, Shot, ChargedShot, Deflect, Cut, MarkBurst, Fizzle };

// 맞힌 자리에 잠깐 남는 불꽃. 그리기 전용이고 폭발과 같은 수명 규칙을 따른다(효과 틱이 줄이고, 히트스톱 중에는 멈춘다)
struct HitSpark {
    float x = 0.0f;  // 가운데(월드 픽셀). 맞은 잡몹 피격 판정 안의 닿은 자리다
    float y = 0.0f;
    HitSparkKind kind = HitSparkKind::Shot;
    int facing = 1;  // 그림을 뒤집는 쪽. 세이버는 플레이어가 보는 쪽, 샷은 날아가던 쪽이다
    int ticks = 0;   // 남은 틱
};

// 저스트 대시에 성공한 자리에 남는 플레이어 잔상. 그리기 전용이고 맞힌 자리 불꽃과 같은 수명 규칙을 따른다(dodgeGhostTicks 틱).
// 성공한 틱의 몸통과 플레이어 시트 프레임을 그대로 지닌다
struct DodgeGhost {
    Body body;
    int frame = -1;  // 플레이어 시트의 프레임 번호. 시트가 없었으면 -1 이다
    int ticks = 0;   // 남은 틱. 0 이면 없다
};

// 실행 파일이 가져가지 않은 효과음은 이 개수까지만 쌓고 나머지는 버린다(헤드리스 실행이 끝없이 쌓지 않게)
inline constexpr size_t kMaxPendingSfx = 256;

// 그리기·소리 전용 연출 상태: 폭발, 맞힌 자리 불꽃, 움직임 먼지, 저스트 대시 잔상, 쌓인 효과음, 피격 색수차, 화면 흔들림, 히트스톱.
// 판정은 이 상태를 읽지 않는다. 히트스톱 틱만 World::Step 이 시뮬레이션을 멈출지 정하는 데 읽는다
class Feedback {
public:
    const std::vector<Explosion>& Explosions() const { return explosions_; }
    const std::vector<HitSpark>& HitSparks() const { return hitSparks_; }
    const std::vector<Dust>& Dusts() const { return dusts_; }
    const DodgeGhost& Ghost() const { return dodgeGhost_; }
    const std::vector<Sfx>& PendingSfx() const { return sfxEvents_; }
    const framework::FxPulse& Aberration() const { return aberration_; }
    const framework::ScreenShake& Shake() const { return shake_; }
    int HitstopTicks() const { return hitstopTicks_; }

    // 폭발을 explosionTicks 로 남긴다
    void AddExplosion(float x, float y);
    // 맞힌 자리에 불꽃을 남긴다. (x, y) 를 맞은 잡몹의 피격 판정 안으로 당겨 닿은 자리로 쓴다
    void AddHitSpark(const HitBox& target, float x, float y, HitSparkKind kind, int facing);
    // 움직임 먼지를 dustTicks 로 남긴다
    void AddDust(DustKind kind, float x, float y, int facing);
    // 저스트 대시 잔상을 dodgeGhostTicks 로 남긴다(있던 잔상을 갈음한다). frame 은 플레이어 시트 프레임, 시트가 없으면 -1 이다
    void AddGhost(const Body& body, int frame);

    // 효과음을 난 순서로 쌓는다. kMaxPendingSfx 개가 쌓여 있으면 버린다
    void EmitSfx(Sfx sfx);
    // 지난 ConsumeSfxEvents 뒤로 난 효과음을 난 순서로 돌려주고 비운다
    std::vector<Sfx> ConsumeSfxEvents();
    void ClearSfx() { sfxEvents_.clear(); }

    // 피격 색수차·화면 흔들림을 건다(framework::FxPulse::Add 규칙)
    void AddAberration(float px, int ticks) { aberration_.Add(px, ticks); }
    void AddShake(float px, int ticks) { shake_.Add(px, ticks); }
    // 히트스톱을 건다. 남은 틱보다 길 때만 늘린다
    void Hitstop(int ticks);
    // 남은 히트스톱 틱을 하나 줄인다. 남은 틱이 있을 때만 부른다
    void StepHitstop() { --hitstopTicks_; }
    void ClearHitstop() { hitstopTicks_ = 0; }

    // 색수차·흔들림을 한 틱 줄인다. 문 전환·히트스톱과 상관없이 틱 맨 앞에서 부른다
    void StepScreen();
    // 폭발·불꽃·먼지의 남은 틱을 줄여 다 된 것을 지우고 잔상 틱을 줄인다. 효과를 만드는 단계보다 먼저 불러야
    // 이번 틱에 생긴 효과가 온전한 틱 수만큼 남는다
    void StepEffects();
    // 폭발·불꽃·먼지·잔상을 지운다(문 전환 스크롤 시작, 다시 시작)
    void ClearEffects();
    // 색수차·흔들림·히트스톱을 지운다(다시 시작)
    void ClearImpact();

private:
    std::vector<Explosion> explosions_;  // 생긴 순서
    std::vector<HitSpark> hitSparks_;    // 생긴 순서. 폭발과 같은 때 지운다
    std::vector<Dust> dusts_;            // 생긴 순서. 폭발과 같은 때 지운다
    DodgeGhost dodgeGhost_;              // 폭발과 같은 때 지운다
    std::vector<Sfx> sfxEvents_;         // 난 순서. 실행 파일이 ConsumeSfxEvents 로 가져간다
    framework::FxPulse aberration_;      // 문 전환 중에도 줄어든다. Respawn 이 지운다
    framework::ScreenShake shake_;       // 문 전환·히트스톱 중에도 줄어든다. Respawn 이 지운다
    int hitstopTicks_ = 0;               // 문 전환이 시작되거나 Respawn 하면 지운다
};

}  // namespace loomzero
