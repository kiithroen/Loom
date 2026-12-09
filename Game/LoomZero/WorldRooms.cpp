#include "World.h"

#include <algorithm>

#include "Tuning.h"
#include "WorldInternal.h"

// World 의 방: 문 전환(열림·스크롤·닫힘)과 범위 밖 잡몹 정리·스폰
namespace loomzero {
using namespace detail;

// 몸통 전체가 문 높이 안에 든 채로 문에 붙어 그쪽으로 밀고 있으면 전환을 시작한다. 보스가 살아 있는 방은 문이 잠겨 시작하지 않는다
void World::TryEnterDoor() {
    if (DoorsLocked() || player_.hurtTicks > 0 || player_.deadTicks > 0 || IsSwinging()) {
        return;
    }
    const int side = player_.moveX;
    const Room& room = CurrentRoom();
    const Door* door = side != 0 ? room.DoorOn(side) : nullptr;
    if (!door) {
        return;
    }
    const Body& b = player_.body;
    const bool touching = side > 0 ? Right(b) >= TileOrigin(room.width - 1) - kEdge : Left(b) <= TileOrigin(1) + kEdge;
    const bool inside = Top(b) >= TileOrigin(door->ty0) - kEdge && Bottom(b) <= TileOrigin(door->ty1 + 1) + kEdge;
    if (!touching || !inside) {
        return;
    }
    transition_ = {};
    transition_.phase = TransitionPhase::Opening;
    feedback_.EmitSfx(Sfx::Door);
    transition_.side = side;
    transition_.fromRoom = current_;
    transition_.toRoom = door->targetRoom;
}

void World::StepTransition() {
    Transition& t = transition_;
    ++t.tick;
    switch (t.phase) {
        case TransitionPhase::Opening:
            if (t.tick >= kTuning.doorTicks) {
                BeginScroll();
            }
            break;
        case TransitionPhase::Scrolling: {
            const float progress = std::min(1.0f, static_cast<float>(t.tick) / static_cast<float>(kTuning.scrollTicks));
            player_.body.x = t.startX + (t.endX - t.startX) * progress;
            camera_.SetPosition(framework::SnapToPixel(t.startCameraX + (t.endCameraX - t.startCameraX) * progress),
                                framework::SnapToPixel(t.startCameraY + (t.endCameraY - t.startCameraY) * progress));
            if (t.tick >= kTuning.scrollTicks) {
                t.phase = TransitionPhase::Closing;
                t.tick = 0;
            }
            break;
        }
        case TransitionPhase::Closing:
            if (t.tick >= kTuning.doorTicks) {
                transition_ = {};
                respawn_ = {current_, player_.body.x, Bottom(player_.body), player_.body.facing, -1};
                UpdateCamera();
                CullAndSpawnMobs();
            }
            break;
        case TransitionPhase::None:
            break;
    }
}

// 방을 바꾸고 플레이어·카메라 좌표를 새 방 기준으로 옮긴다. 오른쪽 문으로 나가면 옛 방이 새 방 왼쪽에, 왼쪽 문이면 오른쪽에 붙어 있고,
// 세로로는 두 문 아래끝이 같은 높이에 오게 붙어 있다고 본다. 플레이어 y 는 그 차이만큼 옮긴다(LinkRooms 가 두 문의 칸 수가 같음을 보장하므로
// 몸통은 새 문 높이 안에 든다). 카메라는 이 이어 붙인 좌표에서 옛 방 화면부터, 플레이어가 걸어 들어가 멈출 자리에서 UpdateCamera 와 같은 규칙
// (선행 오프셋·고정 구역)으로 섞지 않고 정한 새 방 화면까지 두 축을 같은 비율로 옮긴다. 문 앞에 고정 구역이 없으면 두 화면 모두 방 끝에서
// 잘려 있어 가로로 정확히 한 화면 흐른다
void World::BeginScroll() {
    Transition& t = transition_;
    const Room& from = rooms_[static_cast<size_t>(t.fromRoom)];
    const Room& to = rooms_[static_cast<size_t>(t.toRoom)];
    mobs_.DespawnAll(runtime_.Scheduler());
    // 옛 방 기믹은 지우되 마지막 모습을 남겨 스크롤 동안 옛 방과 함께 그린다
    t.prevGimmicks.clear();
    for (Gimmick g : gimmicks_) {
        g.instance = -1;
        t.prevGimmicks.push_back(g);
    }
    DespawnGimmicks();
    shots_.clear();
    enemyShots_.clear();
    feedback_.ClearEffects();
    Player& p = player_;
    Body& b = p.body;
    const Door* exitDoor = from.DoorOn(t.side);
    const Door* entryDoor = to.DoorOn(-t.side);
    t.prevOffsetX = t.side > 0 ? -from.PixelWidth() : to.PixelWidth();
    t.prevOffsetY = exitDoor && entryDoor ? TileOrigin(entryDoor->ty1 - exitDoor->ty1) : 0.0f;
    b.x += t.prevOffsetX;
    b.y += t.prevOffsetY;
    t.startX = b.x;
    // 들어온 문 바로 안쪽: 몸통 왼쪽이 왼쪽 문 칸의 오른쪽 면에, 또는 몸통 오른쪽이 오른쪽 문 칸의 왼쪽 면에 닿는 자리
    t.endX = t.side > 0 ? framework::CenterFromMinEdge(TileOrigin(1), b.w)
                        : framework::CenterFromMaxEdge(TileOrigin(to.width - 1), b.w);
    t.startCameraX = static_cast<float>(CameraX()) + t.prevOffsetX;
    t.startCameraY = static_cast<float>(CameraY()) + t.prevOffsetY;
    // 끝 화면을 정하며 고정 구역 상태도 들어와 멈출 자리로 맞춰 둔다. 전환 중에는 선행 오프셋이 그대로이므로 닫힘 끝의 UpdateCamera 와
    // 그다음 틱이 이 화면에서 튀지 않는다. 그 뒤 카메라를 옛 방 화면에 둔다(SetPosition 은 고정 구역 상태를 건드리지 않는다)
    camera_.Snap(to, t.endX, b.y);
    t.endCameraX = static_cast<float>(camera_.X());
    t.endCameraY = static_cast<float>(camera_.Y());
    camera_.SetPosition(framework::SnapToPixel(t.startCameraX), framework::SnapToPixel(t.startCameraY));
    b.vx = 0.0f;
    b.vy = 0.0f;
    b.facing = t.side;
    p.dashTicks = 0;
    p.dodgeTicks = 0;
    p.kickTicks = 0;
    p.hurtTicks = 0;
    p.wallSliding = false;
    p.dashJump = false;
    p.swing = {};
    p.anim.scripted = AnimOverride::None;
    current_ = t.toRoom;
    spawnStates_.assign(to.spawns.size(), {});
    // 새 방 기믹은 스크롤이 시작될 때 처음 자리에 띄운다. 전환 동안은 스크립트·물리가 멈춰 있어 제자리에 있다
    SpawnGimmicks();
    t.phase = TransitionPhase::Scrolling;
    t.tick = 0;
}

float World::DoorOpenAmount(int roomIndex, int side) const {
    const Transition& t = transition_;
    const bool exitDoor = roomIndex == t.fromRoom && side == t.side;
    const bool entryDoor = roomIndex == t.toRoom && side == -t.side;
    const float doorProgress = std::min(1.0f, static_cast<float>(t.tick) / static_cast<float>(kTuning.doorTicks));
    switch (t.phase) {
        case TransitionPhase::Opening:
            return exitDoor ? doorProgress : 0.0f;
        case TransitionPhase::Scrolling:
            return exitDoor || entryDoor ? 1.0f : 0.0f;
        case TransitionPhase::Closing:
            return entryDoor ? 1.0f - doorProgress : 0.0f;
        case TransitionPhase::None:
            break;
    }
    return 0.0f;
}

// 카메라를 좌우로 cullMargin, 위아래로 cullMarginY 만큼 넓힌 범위를 벗어났거나 방 아래로 다 빠진(구덩이) 잡몹을 폭발 없이 지우고,
// 범위 밖에서 안으로 들어온 빈 스폰 지점에서 잡몹을 띄운다. 그래서 띄운 지점이 범위 안에 머무는 동안에는 잡몹이 사라져도 다시 나오지 않는다.
// 지운 칸은 순회를 마친 뒤 Compact 로 걷어 내고, Compact 가 인덱스를 바꾸므로 스폰 지점은 인스턴스 번호로 잡몹을 가리킨다
void World::CullAndSpawnMobs() {
    const float left = static_cast<float>(CameraX()) - kTuning.cullMargin;
    const float right = static_cast<float>(CameraX() + kVirtualWidth) + kTuning.cullMargin;
    const float top = static_cast<float>(CameraY()) - kTuning.cullMarginY;
    const float bottom = static_cast<float>(CameraY() + kViewHeight) + kTuning.cullMarginY;
    const float roomBottom = CurrentRoom().PixelHeight();
    bool culled = false;
    for (size_t i = 0; i < mobs_.Size(); ++i) {
        if (!mobs_.IsLive(i)) {
            continue;
        }
        const Body& body = mobs_[i].body;
        const bool outside = Right(body) < left || Left(body) > right || Bottom(body) < top || Top(body) > bottom;
        // 보스는 화면 밖으로 나가도 지우지 않는다(보스 방에는 구덩이가 없다). 디버그 잡몹은 화면 밖에서는 남기고 방 아래로 빠지면 지운다
        const Mob& m = mobs_[i];
        if (!m.boss && ((outside && !m.debug) || Top(body) >= roomBottom)) {
            const int spawnPoint = mobs_[i].spawnPoint;
            if (spawnPoint >= 0) {
                spawnStates_[static_cast<size_t>(spawnPoint)].instance = -1;
            }
            mobs_.Despawn(runtime_.Scheduler(), i);
            culled = true;
        }
    }
    if (culled) {
        mobs_.Compact();
    }
    for (size_t s = 0; s < CurrentRoom().spawns.size(); ++s) {
        const float sx = framework::TileCenter(CurrentRoom().spawns[s].tx, kTileSize);
        const float sy = framework::TileCenter(CurrentRoom().spawns[s].ty, kTileSize);
        const bool inView = sx >= left && sx <= right && sy >= top && sy <= bottom;
        SpawnState& state = spawnStates_[s];
        const bool defeated = CurrentRoom().spawns[s].boss && BossDefeated(current_);
        if (inView && !state.wasInView && state.instance < 0 && !defeated) {
            SpawnMob(s);
        }
        state.wasInView = inView;
    }
}

void World::SpawnGimmicks() {
    loom::Scheduler* sched = runtime_.Scheduler();
    const Room& room = CurrentRoom();
    for (size_t i = 0; i < room.gimmicks.size(); ++i) {
        const GimmickSpot& spot = room.gimmicks[i];
        const GimmickKind* kind = FindGimmickKind(spot.script);
        Gimmick g;
        g.w = static_cast<float>(spot.w * kTileSize);
        g.h = static_cast<float>(spot.h * kTileSize);
        g.homeX = spot.HomeX();
        g.homeY = spot.HomeY();
        g.targetX = spot.TargetX();
        g.targetY = spot.TargetY();
        g.x = g.homeX;
        g.y = g.homeY;
        g.shape = kind != nullptr ? kind->shape : GimmickShape::None;
        g.art = kind != nullptr ? kind->art : GimmickArt::Platform;
        g.spot = static_cast<int>(i);
        g.script = kind != nullptr ? std::string_view(kind->script) : std::string_view{};
        // 모듈 검사가 기믹 스크립트를 보장하므로 띄우기가 실패하는 것은 모듈을 읽기 전뿐이다. 그때는 스크립트 없이 넣어 발판만 둔다
        if (sched == nullptr || gimmicks_.Spawn(*sched, spot.script, {}, g) < 0) {
            gimmicks_.Add(std::move(g));
        }
    }
    RebuildTileOverrides();
}

void World::DespawnGimmicks() {
    gimmicks_.DespawnAll(runtime_.Scheduler());
    RebuildTileOverrides();
    player_.gimmick = -1;
}

void World::SpawnMob(size_t spawnIndex) {
    loom::Scheduler* sched = runtime_.Scheduler();
    if (!sched) {
        return;
    }
    const SpawnPoint& point = CurrentRoom().spawns[spawnIndex];
    Mob mob;
    mob.spawnPoint = static_cast<int>(spawnIndex);
    mob.boss = point.boss;
    mob.script = FindSpawnScript(point.script)->script;
    mob.body.w = kTuning.mobWidth;
    mob.body.h = kTuning.mobHeight;
    // 스폰 칸 가운데 바닥에 발을 둔다
    mob.body.x = framework::TileCenter(point.tx, kTileSize);
    mob.body.y = TileOrigin(point.ty + 1) - mob.body.h * 0.5f;
    // 나타날 때 플레이어 쪽을 본다
    mob.body.facing = player_.body.x < mob.body.x ? -1 : 1;
    mob.anim.animator.Bind(SheetFor(mob.script));
    const int index = mobs_.Spawn(*sched, point.script, {}, std::move(mob));
    if (index >= 0) {
        spawnStates_[spawnIndex].instance = mobs_[static_cast<size_t>(index)].instance;
    }
}

}  // namespace loomzero
