#include "World.h"

// 개발 구성 전용이다. 출시 구성에는 World.h 의 개발용 선언이 없다
#ifdef LOOM_DEV

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "Tuning.h"
#include "WorldInternal.h"

// World 의 개발용 API(테스트·디버그 패널·연습 방). 틱 진행과 호스트 바인딩은 이 함수들을 부르지 않는다
namespace loomzero {
using namespace detail;

namespace {

// 부하 시험 잡몹의 스크립트(시트 이름)
constexpr std::string_view kStressScript = "Walker";

}  // namespace

void World::TeleportPlayer(float x, float y) {
    player_.body.x = x;
    player_.body.y = y;
    player_.body.vx = 0.0f;
    player_.body.vy = 0.0f;
    player_.gimmick = -1;
}

void World::WarpTo(int roomIndex, float x, float y) {
    respawn_ = {roomIndex, x, y + kTuning.playerHeight * 0.5f, 1, -1};
    Respawn();
}

void World::WarpToRoom(int roomIndex) {
    if (roomIndex < 0 || roomIndex >= static_cast<int>(rooms_.size())) {
        return;
    }
    const Room& room = rooms_[static_cast<size_t>(roomIndex)];
    const float bodyW = kTuning.playerWidth;
    float x = framework::TileCenter(room.width / 2, kTileSize);
    float feetY = TileOrigin(room.height - 1);
    if (room.entryTx >= 0) {
        x = framework::TileCenter(room.entryTx, kTileSize);
        feetY = TileOrigin(room.entryTy + 1);
    } else if (room.hasStart) {
        x = framework::TileCenter(room.playerTx, kTileSize);
        feetY = TileOrigin(room.playerTy + 1);
    } else if (const Door* door = room.DoorOn(-1)) {
        x = room.DoorEntryX(-1, bodyW);
        feetY = TileOrigin(door->ty1 + 1);
    } else if (const Door* door = room.DoorOn(1)) {
        x = room.DoorEntryX(1, bodyW);
        feetY = TileOrigin(door->ty1 + 1);
    }
    WarpTo(roomIndex, x, feetY - kTuning.playerHeight * 0.5f);
}

void World::DamageMob(size_t index, int damage) {
    if (index < mobs_.Size() && mobs_.IsLive(index) && HitMob(index, damage, DamageSource::Debug)) {
        mobs_.Compact();
    }
}

void World::BreakMob(size_t index) {
    if (index < mobs_.Size() && mobs_.IsLive(index)) {
        DamagePoise(mobs_[index], mobs_[index].poise);
    }
}

bool World::SpawnDebugMob(std::string_view script, float x, float feetY) {
    loom::Scheduler* sched = runtime_.Scheduler();
    const SpawnGlyph* entry = FindSpawnScript(script);
    if (!sched || entry == nullptr) {
        return false;
    }
    Mob mob;
    mob.debug = true;
    mob.boss = entry->boss;
    mob.script = entry->script;
    mob.body.w = kTuning.mobWidth;
    mob.body.h = kTuning.mobHeight;
    mob.body.x = x;
    mob.body.y = feetY - mob.body.h * 0.5f;
    mob.body.facing = player_.body.x < mob.body.x ? -1 : 1;
    mob.anim.animator.Bind(SheetFor(mob.script));
    return mobs_.Spawn(*sched, mob.script, {}, std::move(mob)) >= 0;
}

int World::SpawnStressMobs(int count) {
    loom::Scheduler* sched = runtime_.Scheduler();
    if (!sched || count <= 0 || transition_.phase != TransitionPhase::None) {
        return 0;
    }
    // 화면 안에 몸통 전체가 드는 자리 중에서, 몸통 너비·높이만큼(cols x rows 칸) 빈칸이고 그 열마다 바로 아래가 방 안의 고체·원웨이
    // (경사는 뺀다)인 자리를 왼쪽 열 (tx, 발 칸 ty)로 모은다. 양 끝 열(벽·문)은 뺀다
    const Room& room = CurrentRoom();
    const framework::TileGrid grid = Grid();
    const auto tileF = static_cast<float>(kTileSize);
    const int cols = std::max(1, static_cast<int>(std::ceil(kTuning.mobWidth / tileF)));
    const int rows = static_cast<int>(std::ceil(kTuning.mobHeight / tileF));
    const int firstTx = std::max(1, static_cast<int>(std::ceil(static_cast<float>(CameraX()) / tileF)));
    const int lastTx = std::min(room.width - 2, TileOf(static_cast<float>(CameraX() + kVirtualWidth)) - 1) - (cols - 1);
    const int firstTy = std::max(rows - 1, static_cast<int>(std::ceil(static_cast<float>(CameraY()) / tileF)) + rows - 1);
    const int lastTy = std::min(room.height - 2, TileOf(static_cast<float>(CameraY() + kViewHeight)) - 1);
    std::vector<std::pair<int, int>> cells;
    for (int ty = firstTy; ty <= lastTy; ++ty) {
        for (int tx = firstTx; tx <= lastTx; ++tx) {
            bool clear = true;
            for (int c = 0; c < cols && clear; ++c) {
                const framework::TileShape floor = grid.ShapeAt(tx + c, ty + 1);
                clear = floor == framework::TileShape::Solid || floor == framework::TileShape::OneWay;
                for (int r = 0; r < rows && clear; ++r) {
                    clear = grid.ShapeAt(tx + c, ty - r) == framework::TileShape::Empty;
                }
            }
            if (clear) {
                cells.emplace_back(tx, ty);
            }
        }
    }
    if (cells.empty()) {
        return 0;
    }
    // 자리를 한 바퀴 돌 때마다 cols 칸 안에서 황금비 간격만큼 비켜 세운다
    const float slack = std::max(0.0f, static_cast<float>(cols * kTileSize) - kTuning.mobWidth);
    int spawned = 0;
    for (int i = 0; i < count; ++i) {
        const auto [tx, ty] = cells[static_cast<size_t>(i) % cells.size()];
        const size_t lap = static_cast<size_t>(i) / cells.size();
        const float frac = std::fmod(static_cast<float>(lap) * 0.618034f, 1.0f);
        Mob mob;
        mob.stress = true;
        mob.script = kStressScript;
        mob.body.w = kTuning.mobWidth;
        mob.body.h = kTuning.mobHeight;
        mob.body.x = framework::CenterFromMinEdge(TileOrigin(tx) + slack * frac, mob.body.w);
        mob.body.y = TileOrigin(ty + 1) - mob.body.h * 0.5f;
        mob.body.facing = i % 2 == 0 ? 1 : -1;
        mob.anim.animator.Bind(SheetFor(kStressScript));
        if (mobs_.Spawn(*sched, kStressScript, {}, std::move(mob)) < 0) {
            break;
        }
        ++spawned;
    }
    return spawned;
}

void World::DespawnAllMobs() {
    for (SpawnState& state : spawnStates_) {
        state.instance = -1;
    }
    mobs_.DespawnAll(runtime_.Scheduler());
}

void World::KillAllMobs() {
    for (size_t i = 0; i < mobs_.Size(); ++i) {
        if (mobs_.IsLive(i)) {
            KillMob(i);
        }
    }
    mobs_.Compact();
}

void World::KillMobAt(size_t index) {
    if (index < mobs_.Size() && mobs_.IsLive(index)) {
        KillMob(index);
        mobs_.Compact();
    }
}

bool World::KillBoss() {
    for (size_t i = 0; i < mobs_.Size(); ++i) {
        if (mobs_.IsLive(i) && mobs_[i].boss) {
            KillMobAt(i);
            return true;
        }
    }
    return false;
}

void World::SetMobHp(size_t index, int hp) {
    if (index >= mobs_.Size() || !mobs_.IsLive(index)) {
        return;
    }
    Mob& mob = mobs_[index];
    mob.hp = std::max(hp, 1);
    mob.maxHp = std::max(mob.maxHp, mob.hp);
}

void World::SetPlayerHp(int hp) {
    if (player_.deadTicks == 0) {
        player_.hp = std::clamp(hp, 1, kTuning.playerMaxHp);
    }
}

void World::RespawnPlayer() { Respawn(); }

void World::SetRespawnHere() {
    if (transition_.phase != TransitionPhase::None) {
        return;
    }
    respawn_ = {current_, player_.body.x, Bottom(player_.body), player_.body.facing, -1};
}

void World::SetChipUnlocked(Element element, bool unlocked) {
    const int idx = static_cast<int>(element);
    if (element == Element::None || idx <= 0 || idx >= static_cast<int>(Element::Count)) {
        return;
    }
    const uint32_t bit = 1u << static_cast<uint32_t>(element);
    chipsUnlocked_ = unlocked ? (chipsUnlocked_ | bit) : (chipsUnlocked_ & ~bit);
    if (!unlocked && equippedChip_ == element) {
        equippedChip_ = Element::None;
    }
}

}  // namespace loomzero

#endif  // LOOM_DEV
