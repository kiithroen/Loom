#include "Feedback.h"

#include <algorithm>

#include "Tuning.h"

namespace loomzero {

void Feedback::AddExplosion(float x, float y) { explosions_.push_back({x, y, kTuning.explosionTicks}); }

void Feedback::AddHitSpark(const HitBox& target, float x, float y, HitSparkKind kind, int facing) {
    hitSparks_.push_back({std::clamp(x, Left(target), Right(target)), std::clamp(y, Top(target), Bottom(target)), kind, facing,
                          kTuning.hitSparkTicks});
}

void Feedback::AddDust(DustKind kind, float x, float y, int facing) { dusts_.push_back({x, y, kind, facing, kTuning.dustTicks}); }

void Feedback::AddGhost(const Body& body, int frame) { dodgeGhost_ = {body, frame, kTuning.dodgeGhostTicks}; }

void Feedback::EmitSfx(Sfx sfx) {
    if (sfxEvents_.size() < kMaxPendingSfx) {
        sfxEvents_.push_back(sfx);
    }
}

std::vector<Sfx> Feedback::ConsumeSfxEvents() {
    std::vector<Sfx> out;
    out.swap(sfxEvents_);
    return out;
}

void Feedback::Hitstop(int ticks) { hitstopTicks_ = std::max(hitstopTicks_, ticks); }

void Feedback::StepScreen() {
    aberration_.Step();
    shake_.Step();
}

void Feedback::StepEffects() {
    std::erase_if(explosions_, [](Explosion& e) { return --e.ticks <= 0; });
    std::erase_if(hitSparks_, [](HitSpark& s) { return --s.ticks <= 0; });
    std::erase_if(dusts_, [](Dust& d) { return --d.ticks <= 0; });
    if (dodgeGhost_.ticks > 0) {
        --dodgeGhost_.ticks;
    }
}

void Feedback::ClearEffects() {
    explosions_.clear();
    hitSparks_.clear();
    dusts_.clear();
    dodgeGhost_ = {};
}

void Feedback::ClearImpact() {
    aberration_.Clear();
    shake_.Clear();
    hitstopTicks_ = 0;
}

}  // namespace loomzero
