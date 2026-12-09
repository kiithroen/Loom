#include "World.h"

#include <algorithm>
#include <cmath>

#include "Framework/HitShapes.h"
#include "Tuning.h"
#include "WorldInternal.h"

// World 의 전투: 플레이어 샷·적 탄 이동, 베기, 잡몹 피해와 처치, 플레이어 피격·저스트 대시·쓰러짐
namespace loomzero {
using namespace detail;

// 발사 간격(fireCooldownTicks)이 남았으면 샷을 내지 않고 기억해 둔다. 기억은 한 발이라 이미 있으면 차지샷 쪽을 남기고,
// 간격이 끝나는 틱에 FireQueuedShot 이 낸다. 간격이 끝났으면 FireNow 로 바로 낸다
bool World::Fire(Player& player, bool charged) {
    if (player.deadTicks > 0 || player.hurtTicks > 0 || IsSwinging()) {
        return false;
    }
    if (player.fireCooldownTicks > 0) {
        if (charged || player.queuedShot == QueuedShot::None) {
            player.queuedShot = charged ? QueuedShot::Charged : QueuedShot::Normal;
        }
        return false;
    }
    return FireNow(player, charged);
}

// 기억한 샷은 발사 간격이 끝난 틱에 낸다. 스크립트가 샷 누름을 받지 않는 동안(베기·맞음)이나 쓰러져 있으면 내지 않고 버린다
void World::FireQueuedShot() {
    Player& p = player_;
    if (p.queuedShot == QueuedShot::None || p.fireCooldownTicks > 0) {
        return;
    }
    const bool charged = p.queuedShot == QueuedShot::Charged;
    p.queuedShot = QueuedShot::None;
    if (p.deadTicks == 0 && p.hurtTicks == 0 && !IsSwinging()) {
        FireNow(p, charged);
    }
}

// 바라보는 쪽 몸통 바로 옆, 버스터 높이(BusterY)에 샷을 낸다. 일반 샷은 화면에 maxShots 발이 있으면 나가지 않고(간격도 채우지 않는다),
// 차지샷은 모은 것을 잃지 않게 그 제한을 받지 않는다. 나가면 발사 간격을 shotFireInterval 로 채운다. 머즐 플래시는 낸 틱을 적어 두고
// 렌더러가 지난 틱 수로 그린다(효과 틱보다 먼저 쏘아도 정한 틱 수만큼 그려진다)
bool World::FireNow(Player& player, bool charged) {
    if (!charged) {
        const auto normal = std::count_if(shots_.begin(), shots_.end(), [](const Shot& s) { return !s.charged; });
        if (normal >= kTuning.maxShots) {
            return false;
        }
    }
    const Body& b = player.body;
    Shot shot;
    shot.radius = charged ? kTuning.chargedShotRadius : kTuning.shotRadius;
    shot.x = b.facing > 0 ? Right(b) + shot.radius : Left(b) - shot.radius;
    shot.y = BusterY(b);
    shot.vx = static_cast<float>(b.facing) * kTuning.shotSpeed;
    shot.damage = charged ? kTuning.chargedShotDamage : kTuning.shotDamage;
    shot.charged = charged;
    shot.startX = shot.x;
    shots_.push_back(shot);
    player.fireCooldownTicks = kTuning.shotFireInterval;
    player.muzzleTick = tick_;
    player.muzzleCharged = charged;
    feedback_.EmitSfx(charged ? Sfx::ChargedShot : Sfx::Shot);
    return true;
}

// 가운데 (x, y), 반지름 radius 인 원이 카메라 화면(HUD 아래 방 영역)을 벗어났는지
bool World::OutOfView(float x, float y, float radius) const {
    const float left = static_cast<float>(CameraX());
    const float right = static_cast<float>(CameraX() + kVirtualWidth);
    const float top = static_cast<float>(CameraY());
    const float bottom = static_cast<float>(CameraY() + kViewHeight);
    return x + radius < left || x - radius > right || y + radius < top || y - radius > bottom;
}

// 샷을 옮기고 화면 밖으로 나간 샷을 지운다. 플레이어 샷은 지형을 모두 지나가므로 벽 너머의 잡몹도 맞는다. 다만 Solid 기믹(부서지는 벽)
// 사각형에 닿으면 잡몹보다 먼저 막혀 사라지고(기믹 표 순서로 처음 닿은 하나) 그 기믹에 Struck(Shot·ChargedShot)을 보낸다. 일반 샷은 튕김 불꽃과
// 소리로 막힌 것을 보이고, 차지샷은 차지샷 불꽃과 명중 소리를 낸다. 튕겨 나간 샷은 기믹에도 닿지 않는다. 남은 샷은 잡몹 표 순서로
// 피격 판정(MobHurtBox)과 처음 겹친 살아 있는 잡몹 하나를 맞히고 사라진다. 그 잡몹의 막기가 막으면(GuardBlocksShot) 피해 없이 뒤쪽 위로 튕겨 나가고
// 잡몹 스크립트에 Guarded(Shot·ChargedShot)를 보낸다. 튕김 불꽃은 All 막기면 닿은 자리, Front 막기면 방패 면(보는 쪽 피격 판정 끝)에 둔다. 튕긴 샷은 잡몹을 더 맞히지 않는다.
// Front 막기로 튕기면 땅의 그 잡몹을 샷이 날아가던 쪽으로 민다(Mob::pushTicks, 차지샷은 더 오래). 미는 동안에도 막기는 그대로다.
// 맞히거나 튕기면 닿은 자리에 불꽃을 남기고, 차지샷이 맞히면 히트스톱과 약한 흔들림을 건다(일반 샷은 걸지 않는다). 보스도 잡몹과 같이 맞는다.
// 차지샷에 맞고 살아남은 잡몹에는 표식을 건다(기능 토글 markBurst).
// 장갑 잡몹은 맞는 부위(MobHurtRegion)가 피격 판정을 갈음하고, 맞는 부위와 겹치지 않은 채 몸통에 닿은 샷은 피해 없이 닿은 자리에 튕김 불꽃을 남기고
// 튕겨 나간다(막기처럼 뒤쪽 위로, Guarded 이벤트는 없다). 맞는 부위가 몸통과 겹치면 맞는 부위가 먼저다.
// 쓰러진 잡몹 칸은 샷을 다 돈 뒤 Compact 로 걷어 낸다
void World::MoveShots() {
    bool killed = false;
    size_t write = 0;
    for (size_t i = 0; i < shots_.size(); ++i) {
        Shot shot = shots_[i];
        shot.x += framework::PerTick(shot.vx);
        shot.y += framework::PerTick(shot.vy);
        bool gone = OutOfView(shot.x, shot.y, shot.radius);
        for (const Gimmick& g : gimmicks_) {
            if (gone || shot.deflected) {
                break;
            }
            if (g.shape == GimmickShape::Solid && framework::CircleBoxOverlap(shot, g)) {
                const HitBox box{g.x, g.y, g.w, g.h};
                const int dir = shot.vx < 0.0f ? -1 : 1;
                feedback_.AddHitSpark(box, shot.x, shot.y, shot.charged ? HitSparkKind::ChargedShot : HitSparkKind::Deflect, dir);
                feedback_.EmitSfx(shot.charged ? Sfx::ShotHit : Sfx::Deflect);
                StrikeGimmick(g, shot.charged ? StrikeKind::ChargedShot : StrikeKind::Shot);
                gone = true;
            }
        }
        for (size_t m = 0; !gone && !shot.deflected && m < mobs_.Size(); ++m) {
            if (!mobs_.IsLive(m)) {
                continue;
            }
            if (HitBox hurt; MobHurtRegion(mobs_[m], hurt) && framework::CircleBoxOverlap(shot, hurt)) {
                const int dir = shot.vx < 0.0f ? -1 : 1;
                if (Mob& mob = mobs_[m]; GuardBlocksShot(mob, shot)) {
                    const float sparkX = mob.guardSide == GuardSide::Front ? (mob.body.facing > 0 ? Right(hurt) : Left(hurt)) : shot.x;
                    feedback_.AddHitSpark(hurt, sparkX, shot.y, HitSparkKind::Deflect, dir);
                    feedback_.EmitSfx(Sfx::Deflect);
                    GuardHit(mob, shot.charged ? StrikeKind::ChargedShot : StrikeKind::Shot);
                    if (mob.guardSide == GuardSide::Front && !mob.flying) {
                        mob.pushTicks = shot.charged ? kTuning.chargedGuardPushTicks : kTuning.guardPushTicks;
                        mob.pushVx = static_cast<float>(dir) * kTuning.guardPushSpeed;
                    }
                    shot.vx = -shot.vx;
                    shot.vy = -std::fabs(shot.vx);
                    shot.deflected = true;
                } else {
                    if (shot.charged) {
                        feedback_.Hitstop(kTuning.chargedShotHitstopTicks);
                        feedback_.AddShake(kTuning.shakeLightPx, kTuning.shakeLightTicks);
                    }
                    feedback_.AddHitSpark(hurt, shot.x, shot.y, shot.charged ? HitSparkKind::ChargedShot : HitSparkKind::Shot, dir);
                    const bool died = HitMob(m, shot.damage, shot.charged ? DamageSource::ChargedShot : DamageSource::Shot);
                    if (!died && shot.charged && kTuning.markBurst) {
                        mobs_[m].markTicks = kTuning.markTicks;
                    }
                    killed = died || killed;
                    gone = true;
                }
                break;
            }
            if (Mob& mob = mobs_[m]; mob.armored && framework::CircleBoxOverlap(shot, mob.body)) {
                const HitBox body{mob.body.x, mob.body.y, mob.body.w, mob.body.h};
                feedback_.AddHitSpark(body, shot.x, shot.y, HitSparkKind::Deflect, shot.vx < 0.0f ? -1 : 1);
                feedback_.EmitSfx(Sfx::Deflect);
                shot.vx = -shot.vx;
                shot.vy = -std::fabs(shot.vx);
                shot.deflected = true;
                break;
            }
        }
        if (!gone) {
            shots_[write++] = shot;
        }
    }
    shots_.resize(write);
    if (killed) {
        mobs_.Compact();
    }
}

// 적 탄을 곧게 옮기고, 화면(카메라 가로·세로) 밖으로 나가거나 고체 타일에 닿으면 지운다(원웨이는 지나간다).
// 플레이어를 맞히는 것은 CheckPlayerHits 가 한다
void World::MoveEnemyShots() {
    std::erase_if(enemyShots_, [this](EnemyShot& shot) {
        shot.x += framework::PerTick(shot.vx);
        shot.y += framework::PerTick(shot.vy);
        return OutOfView(shot.x, shot.y, shot.radius) ||
               framework::OverlapsSolidCircle(Grid(), shot.x, shot.y, shot.radius);
    });
}

// 베기 상자와 잡몹 피격 판정(MobHurtBox)이 겹치면 맞는다. 상자들은 지난 틱 끝에 그린 프레임으로 잰다(자리는 이번 틱 물리 뒤 몸통 기준). 쓰러진 잡몹 칸은 다 돈 뒤 Compact 로 걷어 낸다.
// 맞은 잡몹은 인스턴스 번호로 적어 두어 같은 베기의 다음 프레임에서 다시 맞지 않는다. 맞힐 때마다 불꽃을 남기고 베기 피해에 비례한
// 히트스톱을 건다. 표식이 남은 잡몹은 땅 콤보 3타(kComboFinishTag)면 베기 피해 뒤 표식을 터뜨리고(MarkBurst), 1·2타(kComboLeadTags)면
// 살아남았을 때 남은 틱을 markHoldTicks 까지 늘리며, 공중·대시·벽 베기는 건드리지 않는다. 잡몹보다 먼저 상자에 닿은 적 탄을 지운다.
// 피해가 있는 베기는 잡몹보다 먼저 상자에 닿은 Solid 기믹에 기믹 표 순서로 Struck(Slash)을 보낸다. 같은 베기는 기믹마다 한 번(인스턴스 번호로 적는다)이고,
// 닿은 자리에 세이버 불꽃과 세이버 명중 소리를 낸다(히트스톱은 걸지 않는다).
// 잡몹의 Front 막기가 막는 베기(GuardBlocksSlash)는 피해·히트스톱·표식 격발 없이 방패 면(보는 쪽 피격 판정 끝)에 튕김 불꽃과 튕김 소리를 내고
// 잡몹 스크립트에 Guarded(Slash)를 보낸다. 맞은 잡몹과 같이 인스턴스 번호를 적으므로 한 베기는 한 번만 막히고 이벤트도 한 번 간다.
// 땅 콤보 마지막 타(kComboFinishTag)는 맞고 살아남은 잡몹의 브레이크 게이지를 깎는다(표식 격발이 깎는 것은 MarkBurst 가 한다).
// 장갑 잡몹은 맞는 부위(MobHurtRegion)와 겹칠 때만 맞고, 맞는 부위가 없거나 겹치지 않으면 막지도 적어 두지도 않고 지나간다(피해·불꽃 없음)
void World::PlayerAttack() {
    Player& p = player_;
    HitBox box;
    if (!PlayerAttackBox(box)) {
        return;
    }
    CutShots(box);
    if (p.swing.damage <= 0) {
        return;
    }
    for (const Gimmick& g : gimmicks_) {
        if (g.shape != GimmickShape::Solid || !BoxesOverlap(box, g) ||
            std::find(p.swing.hitGimmicks.begin(), p.swing.hitGimmicks.end(), g.instance) != p.swing.hitGimmicks.end()) {
            continue;
        }
        p.swing.hitGimmicks.push_back(g.instance);
        const HitBox wall{g.x, g.y, g.w, g.h};
        feedback_.AddHitSpark(wall, (std::max(Left(box), Left(wall)) + std::min(Right(box), Right(wall))) * 0.5f,
                              (std::max(Top(box), Top(wall)) + std::min(Bottom(box), Bottom(wall))) * 0.5f, HitSparkKind::Saber, p.body.facing);
        feedback_.EmitSfx(Sfx::SaberHit);
        StrikeGimmick(g, StrikeKind::Slash);
    }
    bool killed = false;
    for (size_t i = 0; i < mobs_.Size(); ++i) {
        if (!mobs_.IsLive(i)) {
            continue;
        }
        const int instance = mobs_[i].instance;
        HitBox hurt;
        if (!MobHurtRegion(mobs_[i], hurt) ||
            std::find(p.swing.hitMobs.begin(), p.swing.hitMobs.end(), instance) != p.swing.hitMobs.end() || !BoxesOverlap(box, hurt)) {
            continue;
        }
        p.swing.hitMobs.push_back(instance);
        const float overlapY = (std::max(Top(box), Top(hurt)) + std::min(Bottom(box), Bottom(hurt))) * 0.5f;
        if (GuardBlocksSlash(mobs_[i])) {
            const float faceX = mobs_[i].body.facing > 0 ? Right(hurt) : Left(hurt);
            feedback_.AddHitSpark(hurt, faceX, overlapY, HitSparkKind::Deflect, p.body.facing);
            feedback_.EmitSfx(Sfx::Deflect);
            GuardHit(mobs_[i], StrikeKind::Slash);
            continue;
        }
        // 불꽃은 베기 상자와 피격 판정이 겹친 사각형 가운데에 둔다
        feedback_.AddHitSpark(hurt, (std::max(Left(box), Left(hurt)) + std::min(Right(box), Right(hurt))) * 0.5f, overlapY,
                              HitSparkKind::Saber, p.body.facing);
        feedback_.Hitstop(kTuning.saberHitstopTicks + p.swing.damage / kTuning.saberHitstopDamagePerTick);
        const bool marked = mobs_[i].markTicks > 0;
        const bool finish = p.swing.tag == kComboFinishTag;
        bool died = HitMob(i, p.swing.damage, DamageSource::Saber);
        if (!died && finish) {
            DamagePoise(mobs_[i], kTuning.poiseComboFinish);
        }
        if (marked && finish) {
            died = MarkBurst(i, hurt, died);
        } else if (marked && !died && IsComboLeadTag(p.swing.tag)) {
            mobs_[i].markTicks = std::max(mobs_[i].markTicks, kTuning.markHoldTicks);
        }
        killed = died || killed;
    }
    if (killed) {
        mobs_.Compact();
    }
}

bool World::GuardBlocksShot(const Mob& mob, const Shot& shot) {
    if (!mob.guarded) {
        return false;
    }
    return mob.guardSide != GuardSide::Front || shot.vx * static_cast<float>(mob.body.facing) < 0.0f;
}

bool World::GuardBlocksSlash(const Mob& mob) const {
    return mob.guarded && mob.guardSide == GuardSide::Front &&
           (player_.body.x - mob.body.x) * static_cast<float>(mob.body.facing) > 0.0f;
}

// 불꽃은 피격 판정 가운데에 플레이어가 보는 쪽을 보고 남는다. 쓰러진 잡몹 칸(died)은 걷기 전이라도 건드리지 않는다.
// 격발 피해에도 살아남으면 브레이크 게이지를 poiseMarkBurst 만큼 깎는다
bool World::MarkBurst(size_t index, const HitBox& hurt, bool died) {
    feedback_.AddHitSpark(hurt, hurt.x, hurt.y, HitSparkKind::MarkBurst, player_.body.facing);
    feedback_.EmitSfx(Sfx::MarkBurst);
    feedback_.Hitstop(kTuning.markBurstHitstopTicks);
    feedback_.AddShake(kTuning.shakeLightPx, kTuning.shakeLightTicks);
    if (died) {
        return true;
    }
    mobs_[index].markTicks = 0;
    if (HitMob(index, kTuning.markBurstDamage, DamageSource::Mark)) {
        return true;
    }
    DamagePoise(mobs_[index], kTuning.poiseMarkBurst);
    return false;
}

void World::DamagePoise(Mob& mob, int amount) {
    if (mob.poiseMax <= 0 || mob.breakTicks > 0 || amount <= 0) {
        return;
    }
    mob.poise = std::max(0, mob.poise - amount);
    if (mob.poise > 0) {
        return;
    }
    mob.breakTicks = kTuning.breakTicks;
    mob.contactHeld = false;
    mob.punishTicks = 0;
    feedback_.EmitSfx(Sfx::PoiseBreak);
    Send(mob.instance, "Broken");
}

// 불꽃은 탄 가운데를 베기 상자 안으로 당긴 자리에 플레이어가 보는 쪽을 보고 남는다. 남는 탄의 순서는 그대로 둔다
void World::CutShots(const HitBox& box) {
    const int facing = player_.body.facing;
    size_t kept = 0;
    for (size_t i = 0; i < enemyShots_.size(); ++i) {
        EnemyShot& shot = enemyShots_[i];
        if (framework::CircleBoxOverlap(shot, box)) {
            if (shot.kind != ShotKind::Hard) {
                feedback_.AddHitSpark(box, shot.x, shot.y, HitSparkKind::Cut, facing);
                feedback_.EmitSfx(Sfx::Cut);
                continue;
            }
            if (!shot.clanged) {
                shot.clanged = true;
                feedback_.AddHitSpark(box, shot.x, shot.y, HitSparkKind::Deflect, facing);
                feedback_.EmitSfx(Sfx::Deflect);
            }
        }
        if (kept != i) {
            enemyShots_[kept] = shot;
        }
        ++kept;
    }
    enemyShots_.resize(kept);
}

#ifdef LOOM_DEV
void World::LogDamage(int damage, DamageSource source, int mobInstance) {
    damageLog_.push_back({tick_, damage, source, mobInstance});
    // 기록은 틱 순서로 쌓이므로 오래된 것이 앞에 몰려 있다
    const auto stale = std::find_if(damageLog_.begin(), damageLog_.end(),
                                    [this](const DamageRecord& r) { return r.tick > tick_ - kDamageLogTicks; });
    damageLog_.erase(damageLog_.begin(), stale);
}
#endif

// 잡몹 체력을 깎고 번쩍이게 하며 피해 기록에 남긴다(무적 연습 설정이면 체력만 그대로다). 체력이 다하면 KillMob 하고,
// 남으면 출처에 맞는 명중 소리를 낸다(샷·되돌린 탄은 ShotHit, 베기·디버그는 SaberHit)
bool World::HitMob(size_t index, int damage, DamageSource source) {
    Mob& mob = mobs_[index];
    LogDamage(damage, source, mob.instance);
    if (!Practice().mobsInvincible) {
        mob.hp -= damage;
    }
    mob.flashTicks = kTuning.hitFlashTicks;
    if (mob.hp > 0) {
        // 표식 격발은 MarkBurst 소리를 따로 내므로 명중 소리를 더하지 않는다
        if (source != DamageSource::Mark) {
            feedback_.EmitSfx(source == DamageSource::Saber || source == DamageSource::Debug ? Sfx::SaberHit : Sfx::ShotHit);
        }
        return false;
    }
    KillMob(index);
    return true;
}

// 가운데에 폭발을 남기고 지운다. 그 스폰 지점은 비지만 wasInView 는 그대로라서
// 지점이 범위를 벗어났다가 다시 들어와야 잡몹이 다시 나온다. 보스가 쓰러지면 몸통 가운데와 네 귀퉁이에 폭발을 남기고, 그 방의 보스를
// 쓰러뜨린 것으로 적어(문이 열리고 다시 나오지 않는다. 디버그로 띄운 보스는 적지 않는다) 남은 적 탄을 지우며, 긴 히트스톱과 강한 흔들림을 건다
void World::KillMob(size_t index) {
    Mob& mob = mobs_[index];
    const Body& mb = mob.body;
    feedback_.AddExplosion(mb.x, mb.y);
    feedback_.EmitSfx(mob.boss ? Sfx::BossExplode : Sfx::Explode);
    if (mob.boss) {
        for (int corner = 0; corner < 4; ++corner) {
            feedback_.AddExplosion(corner % 2 == 0 ? Left(mb) : Right(mb), corner < 2 ? Top(mb) : Bottom(mb));
        }
        if (!mob.debug) {
            bossDefeated_[static_cast<size_t>(current_)] = 1;
        }
        enemyShots_.clear();
        camera_.ResetZoomFocus();
        feedback_.Hitstop(kTuning.bossDefeatHitstopTicks);
        feedback_.AddShake(kTuning.shakeHeavyPx, kTuning.shakeHeavyTicks);
    }
    if (mob.spawnPoint >= 0) {
        spawnStates_[static_cast<size_t>(mob.spawnPoint)].instance = -1;
    }
    mobs_.Despawn(runtime_.Scheduler(), index);
}

// 살아 있는 플레이어의 피격 판정(PlayerHurtBox)이 피해를 주는 잡몹(몸통이나 켜진 공격 상자, 지난 틱 끝 프레임 기준)이나 적 탄과 겹치면 맞는다.
// 잡몹 테이블 순서로 처음 겹친 잡몹 하나, 없으면 쏜 순서로 처음 겹친 적 탄 하나에만 맞고 맞힌 탄은 사라진다.
// 브레이크 중이거나 확정 딜 타임(punishTicks)인 잡몹과 그것이 끝난 뒤 아직 겹쳐 있는 잡몹(contactHeld)은 접촉 피해를 주지 않는다. contactHeld 는 무적 틱과 상관없이
// 판정마다 보고 겹침이 풀린 판정에서 지운다. 그래서 떨어졌다가 다시 닿으면 맞는다.
// 무적 틱(피격 무적, 저스트 대시의 창과 성공 무적)은 여기서 함께 줄여서, 건 틱 뒤 그 수만큼의 판정을 건너뛴다(그동안 탄은 지나간다).
// 저스트 대시 창이 열린 판정에서는 겹친 적이 있으면 맞는 대신 성공한다
void World::CheckPlayerHits() {
    Player& p = player_;
    if (p.deadTicks > 0) {
        return;
    }
    const bool hurtInvuln = p.invulnTicks > 0;
    const bool dodgeInvuln = p.dodgeInvulnTicks > 0;
    const bool dodging = p.dodgeTicks > 0;
    p.invulnTicks -= hurtInvuln ? 1 : 0;
    p.dodgeInvulnTicks -= dodgeInvuln ? 1 : 0;
    p.dodgeTicks -= dodging ? 1 : 0;
    const HitBox hurt = PlayerHurtBox();
    const auto touches = [this, &hurt](const Mob& mob) {
        HitBox attack;
        return BoxesOverlap(hurt, mob.body) || (MobAttackBox(mob, attack) && BoxesOverlap(hurt, attack));
    };
    for (Mob& mob : mobs_) {
        if (mob.contactHeld && !touches(mob)) {
            mob.contactHeld = false;
        }
    }
    if (hurtInvuln || dodgeInvuln) {
        return;
    }
    for (const Mob& mob : mobs_) {
        if (mob.contactDamage <= 0 || mob.breakTicks > 0 || mob.punishTicks > 0 || mob.contactHeld) {
            continue;
        }
        if (touches(mob)) {
            if (dodging) {
                JustDodge();
            } else {
                HurtPlayer(mob.contactDamage, mob.body.x);
            }
            return;
        }
    }
    for (size_t i = 0; i < enemyShots_.size(); ++i) {
        const EnemyShot shot = enemyShots_[i];
        if (framework::CircleBoxOverlap(shot, hurt)) {
            if (dodging) {
                JustDodge();
                return;
            }
            enemyShots_.erase(enemyShots_.begin() + static_cast<std::ptrdiff_t>(i));
            HurtPlayer(shot.damage, shot.x);
            return;
        }
    }
}

// 겹친 적 탄은 지우지 않고 지나가게 둔다. 잔상은 이번 틱 물리 뒤 몸통과 지난 틱 끝에 그려진 프레임으로 남긴다
void World::JustDodge() {
    Player& p = player_;
    p.dodgeTicks = 0;
    p.dodgeInvulnTicks = kTuning.justDashInvulnTicks;
    feedback_.AddGhost(p.body, p.anim.animator.Set() != nullptr ? p.anim.animator.Frame() : -1);
    feedback_.EmitSfx(Sfx::Dodge);
    feedback_.Hitstop(kTuning.justDashHitstopTicks);
}

void World::HurtFeedback() {
    feedback_.AddAberration(kTuning.hurtAberrationPx, kTuning.hurtAberrationTicks);
    feedback_.AddShake(kTuning.shakeMediumPx, kTuning.shakeMediumTicks);
    feedback_.Hitstop(kTuning.hurtHitstopTicks);
}

// 체력을 깎고 무적을 건다. 체력이 다하면 쓰러진다(쓰러지는 소리만 난다). 아니면 피격 소리를 내고 맞은 쪽을 보고 위로 튀며 hurtTicks 동안 뒤로 밀리고,
// 대시·벽점프 밀림·벽 미끄럼·베기를 버린 뒤 스크립트에 Hurt 를 보낸다(다음 틱 스크립트가 받는다)
void World::HurtPlayer(int damage, float sourceCenterX) {
    if (Practice().godMode) {
        return;
    }
    Player& p = player_;
    p.hp -= damage;
    p.invulnTicks = kTuning.invulnTicks;
    HurtFeedback();
    if (p.hp <= 0) {
        KillPlayer(p.body.x, p.body.y);
        return;
    }
    feedback_.EmitSfx(Sfx::PlayerHurt);
    Body& b = p.body;
    b.facing = sourceCenterX < b.x ? -1 : 1;
    b.vy = -kTuning.hurtLiftSpeed;
    b.grounded = false;
    p.hurtTicks = kTuning.hurtTicks;
    p.dashTicks = 0;
    p.dodgeTicks = 0;
    p.kickTicks = 0;
    p.dashJump = false;
    p.wallSliding = false;
    p.swing = {};
    p.anim.scripted = AnimOverride::None;
    Send(p.instance, "Hurt");
}

// 폭발을 남기고 스크립트 인스턴스를 지운다. 몸통은 그 자리에 둔 채 respawnTicks 뒤 Respawn 한다(체력이 다한 것과 구덩이가 같은 흐름이다).
// 쓰러질 때마다 재도전 횟수(RetryCount)를 하나 센다
void World::KillPlayer(float explosionX, float explosionY) {
    Player& p = player_;
    ++retryCount_;
    feedback_.AddExplosion(explosionX, explosionY);
    feedback_.EmitSfx(Sfx::PlayerDie);
    if (loom::Scheduler* sched = runtime_.Scheduler(); sched && p.instance >= 0) {
        sched->Despawn(p.instance);
    }
    p.instance = -1;
    p.hp = 0;
    p.hurtTicks = 0;
    p.invulnTicks = 0;
    p.dodgeTicks = 0;
    p.dodgeInvulnTicks = 0;
    p.dashTicks = 0;
    p.kickTicks = 0;
    p.dashJump = false;
    p.wallSliding = false;
    p.charge = 0;
    p.fireCooldownTicks = 0;
    p.queuedShot = QueuedShot::None;
    p.swing = {};
    p.anim.scripted = AnimOverride::None;
    p.deadTicks = kTuning.respawnTicks;
}

}  // namespace loomzero
