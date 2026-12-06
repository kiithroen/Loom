#include "WorldInternal.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace game {
using namespace detail;

bool World::FindCollidingPillar(float cx, float cy, float radius, int& outTx, int& outTy) const {
    int minTx = static_cast<int>(std::floor(cx - radius));
    int maxTx = static_cast<int>(std::floor(cx + radius));
    int minTy = static_cast<int>(std::floor(cy - radius));
    int maxTy = static_cast<int>(std::floor(cy + radius));
    const DungeonRoom& room = CurrentRoom();
    for (int ty = minTy; ty <= maxTy; ++ty) {
        for (int tx = minTx; tx <= maxTx; ++tx) {
            if (room.TileAt(tx, ty) != TileKind::Pillar) {
                continue;
            }
            float closestX = std::clamp(cx, static_cast<float>(tx), static_cast<float>(tx + 1));
            float closestY = std::clamp(cy, static_cast<float>(ty), static_cast<float>(ty + 1));
            float dx = cx - closestX;
            float dy = cy - closestY;
            if (dx * dx + dy * dy < radius * radius) {
                outTx = tx;
                outTy = ty;
                return true;
            }
        }
    }
    return false;
}

void World::SetTile(int tx, int ty, TileKind kind) {
    if (currentRoomIndex_ < 0 || static_cast<size_t>(currentRoomIndex_) >= floor_.rooms.size()) {
        return;
    }
    DungeonRoom& room = floor_.rooms[static_cast<size_t>(currentRoomIndex_)];
    if (tx < 0 || ty < 0 || tx >= room.width || ty >= room.height || room.TileAt(tx, ty) == TileKind::Door ||
        kind == TileKind::Door) {
        return;
    }
    room.tiles[static_cast<size_t>(ty * room.width + tx)] = kind;
    playerDistFieldDirty_ = true;
}

bool World::BreakTile(int tx, int ty) {
    if (currentRoomIndex_ < 0 || static_cast<size_t>(currentRoomIndex_) >= floor_.rooms.size()) {
        return false;
    }
    DungeonRoom& room = floor_.rooms[static_cast<size_t>(currentRoomIndex_)];
    const TileKind kind = room.TileAt(tx, ty);
    if (!IsBreakableTile(kind)) {
        return false;
    }
    room.tiles[static_cast<size_t>(ty * room.width + tx)] = TileKind::Floor;
    playerDistFieldDirty_ = true;
    const float cx = static_cast<float>(tx) + 0.5f;
    const float cy = static_cast<float>(ty) + 0.5f;
    EmitSfx(SfxId::Shatter);
    FxShatter(cx, cy, kind);
    std::array<loom::Value, 1> args = {loom::Value::Vec2({cx, cy})};
    NotifyGameMode("BreakableBroken", args);
    return true;
}

int World::BreakTilesInCircle(float cx, float cy, float radius) {
    const int minTx = static_cast<int>(std::floor(cx - radius));
    const int maxTx = static_cast<int>(std::floor(cx + radius));
    const int minTy = static_cast<int>(std::floor(cy - radius));
    const int maxTy = static_cast<int>(std::floor(cy + radius));
    int broken = 0;
    for (int ty = minTy; ty <= maxTy; ++ty) {
        for (int tx = minTx; tx <= maxTx; ++tx) {
            if (!IsBreakableTile(CurrentRoom().TileAt(tx, ty))) {
                continue;
            }
            const float closestX = std::clamp(cx, static_cast<float>(tx), static_cast<float>(tx + 1));
            const float closestY = std::clamp(cy, static_cast<float>(ty), static_cast<float>(ty + 1));
            const float dx = cx - closestX;
            const float dy = cy - closestY;
            if (dx * dx + dy * dy < radius * radius && BreakTile(tx, ty)) {
                broken++;
            }
        }
    }
    return broken;
}

int World::BreakTilesInBox(const AttackHitbox& box) {
    const int minTx = static_cast<int>(std::floor(box.minX));
    // 경계가 칸 모서리에 딱 닿기만 한 이웃 칸은 넣지 않는다
    const int maxTx = static_cast<int>(std::floor(box.maxX - 1e-4f));
    const int minTy = static_cast<int>(std::floor(box.minY));
    const int maxTy = static_cast<int>(std::floor(box.maxY - 1e-4f));
    int broken = 0;
    for (int ty = minTy; ty <= maxTy; ++ty) {
        for (int tx = minTx; tx <= maxTx; ++tx) {
            if (BreakTile(tx, ty)) {
                broken++;
            }
        }
    }
    return broken;
}

// 플레이어 타일 기준 BFS 거리장을 갱신한다. 적이 벽·기둥을 우회해 추적할 때 사용한다
void World::UpdatePlayerDistanceField() {
    const DungeonRoom& room = CurrentRoom();
    const int rw = room.width;
    const int rh = room.height;
    playerDistField_.assign(static_cast<size_t>(rw * rh), -1);
    const int ptx = std::clamp(static_cast<int>(std::floor(player_.x)), 0, rw - 1);
    const int pty = std::clamp(static_cast<int>(std::floor(player_.y)), 0, rh - 1);
    const int startIdx = pty * rw + ptx;

    // 큐 버퍼는 멤버로 재사용한다. 각 칸은 한 번만 들어가므로 칸 수만큼이면 넘치지 않는다
    std::vector<int>& queue = playerDistQueue_;
    queue.resize(static_cast<size_t>(rw * rh));
    int head = 0;
    int tail = 0;
    playerDistField_[static_cast<size_t>(startIdx)] = 0;
    queue[static_cast<size_t>(tail++)] = startIdx;

    static constexpr std::array<std::pair<int, int>, 4> kDirs = {{{0, -1}, {0, 1}, {-1, 0}, {1, 0}}};
    while (head < tail) {
        int cur = queue[static_cast<size_t>(head++)];
        int cx = cur % rw;
        int cy = cur / rw;
        int nextDist = playerDistField_[static_cast<size_t>(cur)] + 1;
        for (const auto& [ox, oy] : kDirs) {
            int nx = cx + ox;
            int ny = cy + oy;
            if (nx < 0 || nx >= rw || ny < 0 || ny >= rh) {
                continue;
            }
            int nIdx = ny * rw + nx;
            if (playerDistField_[static_cast<size_t>(nIdx)] >= 0) {
                continue;
            }
            if (IsWall(nx, ny) || room.TileAt(nx, ny) == TileKind::Door) {
                continue;
            }
            playerDistField_[static_cast<size_t>(nIdx)] = nextDist;
            queue[static_cast<size_t>(tail++)] = nIdx;
        }
    }
    playerDistFieldDirty_ = false;
}

bool World::HasLineOfSight(float ax, float ay, float bx, float by, float radius) const {
    float dx = bx - ax;
    float dy = by - ay;
    float dist = std::sqrt(dx * dx + dy * dy);
    if (dist <= 1e-4f) {
        return true;
    }
    int steps = std::max(1, static_cast<int>(std::ceil(dist / 0.25f)));
    float probeRadius = radius * 0.85f;
    for (int i = 1; i < steps; ++i) {
        float t = static_cast<float>(i) / static_cast<float>(steps);
        if (CollidesCircleWithMap(ax + dx * t, ay + dy * t, probeRadius, /*blockDoors=*/true)) {
            return false;
        }
    }
    return true;
}


void World::TryStartRoomTransition() {
    const DungeonRoom& room = CurrentRoom();
    if (room.doorsLocked || player_.hp <= 0 || runState_ != RunState::Playing) {
        return;
    }

    // 2타일 중앙 문 내부로 진입하면 반대편 문 안쪽으로 슬라이드 전환한다
    auto targetFor = [&](Direction dir) -> const DungeonRoom* {
        int idx = room.neighbors[static_cast<size_t>(dir)];
        if (idx < 0 || static_cast<size_t>(idx) >= floor_.rooms.size()) {
            return nullptr;
        }
        return &floor_.rooms[static_cast<size_t>(idx)];
    };

    const float dx0 = static_cast<float>(room.DoorX0());
    const float dx1 = static_cast<float>(room.DoorX1() + 1);
    const float dy0 = static_cast<float>(room.DoorY0());
    const float dy1 = static_cast<float>(room.DoorY1() + 1);

    if (room.HasDoor(Direction::North) && player_.y <= 0.60f && player_.x >= dx0 && player_.x <= dx1) {
        const DungeonRoom* t = targetFor(Direction::North);
        float tx0 = static_cast<float>(t ? t->DoorX0() : 9);
        float tx = std::clamp(tx0 + (player_.x - dx0), tx0 + 0.45f, tx0 + 1.55f);
        float ty = static_cast<float>(t ? t->height : kRoomHeight) - 1.55f;
        StartTransition(Direction::North, tx, ty);
        return;
    }
    if (room.HasDoor(Direction::South) && player_.y >= static_cast<float>(room.height) - 0.60f &&
        player_.x >= dx0 && player_.x <= dx1) {
        const DungeonRoom* t = targetFor(Direction::South);
        float tx0 = static_cast<float>(t ? t->DoorX0() : 9);
        float tx = std::clamp(tx0 + (player_.x - dx0), tx0 + 0.45f, tx0 + 1.55f);
        StartTransition(Direction::South, tx, 1.55f);
        return;
    }
    if (room.HasDoor(Direction::West) && player_.x <= 0.60f && player_.y >= dy0 && player_.y <= dy1) {
        const DungeonRoom* t = targetFor(Direction::West);
        float ty0 = static_cast<float>(t ? t->DoorY0() : 4);
        float ty = std::clamp(ty0 + (player_.y - dy0), ty0 + 0.45f, ty0 + 1.55f);
        float tx = static_cast<float>(t ? t->width : kRoomWidth) - 1.55f;
        StartTransition(Direction::West, tx, ty);
        return;
    }
    if (room.HasDoor(Direction::East) && player_.x >= static_cast<float>(room.width) - 0.60f &&
        player_.y >= dy0 && player_.y <= dy1) {
        const DungeonRoom* t = targetFor(Direction::East);
        float ty0 = static_cast<float>(t ? t->DoorY0() : 4);
        float ty = std::clamp(ty0 + (player_.y - dy0), ty0 + 0.45f, ty0 + 1.55f);
        StartTransition(Direction::East, 1.55f, ty);
        return;
    }
}

void World::ResetPlayerTransientState() {
    bufferedAttack_ = false;
    bufferedGuardPress_ = false;
    bufferedRoll_ = false;
    bufferedSkill_ = false;
    attackBufferTicks_ = 0;
    rollBufferTicks_ = 0;
    guardBufferTicks_ = 0;
    player_.guard.active = false;
    player_.guard.parryTicks = 0;
    player_.roll.ticks = 0;
    player_.roll.cooldownTicks = 0;
    player_.attack.visualTicks = 0;
    player_.attack.lungeTicks = 0;
    player_.sweep = {};
    player_.charge = {};
    player_.knockback.vx = 0.0f;
    player_.knockback.vy = 0.0f;
    player_.knockback.ticks = 0;
    player_.move.scale = 1.0f;
    player_.move.lockFacing = false;
    if (player_.hp > 0 && player_.instance >= 0) {
        if (auto* sched = runtime_.Scheduler(); sched && sched->IsAlive(player_.instance)) {
            sched->SendEvent(player_.instance, "ResetState", {});
        }
    }
}

void World::StartTransition(Direction dir, float toX, float toY) {
    int targetRoom = CurrentRoom().neighbors[static_cast<size_t>(dir)];
    if (targetRoom < 0) {
        return;
    }

    EmitSfx(SfxId::RoomTransition);
    ClearEnemies();
    ResetPlayerTransientState();
    particles_ = {};
    shake_ = {};
    transition_.active = true;
    transition_.fromRoom = currentRoomIndex_;
    transition_.toRoom = targetRoom;
    transition_.direction = dir;
    transition_.tick = 0;
    transition_.durationTicks = kRoomSlideTicks;
    transition_.fromX = player_.x;
    transition_.fromY = player_.y;
    transition_.toX = toX;
    transition_.toY = toY;
    player_.facing = dir;

    currentRoomIndex_ = targetRoom;
    DungeonRoom& nextRoom = floor_.rooms[static_cast<size_t>(targetRoom)];
    nextRoom.visited = true;
    nextRoom.discovered = true;
    for (int neighbor : nextRoom.neighbors) {
        if (neighbor >= 0) {
            floor_.rooms[static_cast<size_t>(neighbor)].discovered = true;
        }
    }
}

void World::EnsurePlayerOutsideWalls() {
    if (!CollidesCircleWithMap(player_.x, player_.y, player_.radius)) {
        return;
    }
    float bestDist = 1e9f;
    float bestX = player_.x;
    float bestY = player_.y;
    bool found = false;
    const DungeonRoom& room = CurrentRoom();
    for (int ty = 1; ty < room.height - 1; ++ty) {
        for (int tx = 1; tx < room.width - 1; ++tx) {
            if (IsWall(tx, ty)) {
                continue;
            }
            float cx = static_cast<float>(tx) + 0.5f;
            float cy = static_cast<float>(ty) + 0.5f;
            if (CollidesCircleWithMap(cx, cy, player_.radius)) {
                continue;
            }
            float d = Distance(player_.x, player_.y, cx, cy);
            if (!found || d < bestDist) {
                found = true;
                bestDist = d;
                bestX = cx;
                bestY = cy;
            }
        }
    }
    if (found) {
        player_.x = bestX;
        player_.y = bestY;
    }
}


bool World::IsWall(int tx, int ty) const { return IsRoomWall(currentRoomIndex_, tx, ty); }

bool World::IsRoomWall(int roomIndex, int tx, int ty) const {
    if (roomIndex < 0 || static_cast<size_t>(roomIndex) >= floor_.rooms.size()) {
        return true;
    }
    const DungeonRoom& room = floor_.rooms[static_cast<size_t>(roomIndex)];
    if (room.TileAt(tx, ty) == TileKind::Door) {
        return room.doorsLocked;
    }
    return room.IsWall(tx, ty);
}

int World::MoveSubsteps(float dx, float dy, float radius) {
    constexpr int kMaxSubsteps = 16;
    const float maxStep = std::max(radius * 0.5f, 0.05f);
    const float dist = std::max(std::fabs(dx), std::fabs(dy));
    return std::clamp(static_cast<int>(std::ceil(dist / maxStep)), 1, kMaxSubsteps);
}

void World::TryMove(float& x, float& y, float radius, float dx, float dy, bool blockDoors) const {
    // 조각마다 두 축을 다시 시도한다. 한 축이 막혀도 다른 축으로 모서리를 지나면 다음 조각에서 다시 열린다
    const int steps = MoveSubsteps(dx, dy, radius);
    const float sx = dx / static_cast<float>(steps);
    const float sy = dy / static_cast<float>(steps);
    for (int i = 0; i < steps; ++i) {
        if (sx != 0.0f && !CollidesCircleWithMap(x + sx, y, radius, blockDoors)) {
            x += sx;
        }
        if (sy != 0.0f && !CollidesCircleWithMap(x, y + sy, radius, blockDoors)) {
            y += sy;
        }
    }
}

void World::MovePlayer(float dx, float dy) {
    const float startX = player_.x;
    const float startY = player_.y;
    TryMove(player_.x, player_.y, player_.radius, dx, dy);

    const bool horizontal = std::abs(dx) >= std::abs(dy);
    const float primary = horizontal ? dx : dy;
    const float secondary = horizontal ? dy : dx;
    if (std::abs(primary) < 1e-6f || std::abs(secondary) > std::abs(primary) * 0.35f) {
        return;
    }
    const float moved = horizontal ? player_.x - startX : player_.y - startY;
    if (std::abs(moved) >= std::abs(primary) * 0.5f) {
        return;
    }
    // 수직으로 조금씩 비켜 서 보며 주축으로 나아갈 수 있는 쪽을 찾는다. 양쪽이 같으면(기둥 한가운데) 비키지 않는다
    constexpr float kProbeStep = 0.05f;
    const float probe = primary > 0.0f ? kProbeStep : -kProbeStep;
    auto freeAt = [&](float offset) {
        const float ox = horizontal ? player_.x : player_.x + offset;
        const float oy = horizontal ? player_.y + offset : player_.y;
        const float ax = horizontal ? ox + probe : ox;
        const float ay = horizontal ? oy : oy + probe;
        return !CollidesCircleWithMap(ox, oy, player_.radius) && !CollidesCircleWithMap(ax, ay, player_.radius);
    };
    int side = 0;
    for (float o = kProbeStep; o <= kCornerNudgeMax + 1e-4f && side == 0; o += kProbeStep) {
        const bool neg = freeAt(-o);
        const bool pos = freeAt(o);
        if (neg != pos) {
            side = neg ? -1 : 1;
        } else if (neg) {
            break;
        }
    }
    if (side == 0) {
        return;
    }
    const float slide = static_cast<float>(side) * std::abs(primary);
    TryMove(player_.x, player_.y, player_.radius, horizontal ? 0.0f : slide, horizontal ? slide : 0.0f);
}

bool World::CollidesCircleWithMap(float cx, float cy, float radius, bool blockDoors) const {
    int minTx = static_cast<int>(std::floor(cx - radius));
    int maxTx = static_cast<int>(std::floor(cx + radius));
    int minTy = static_cast<int>(std::floor(cy - radius));
    int maxTy = static_cast<int>(std::floor(cy + radius));

    const DungeonRoom& room = CurrentRoom();
    for (int ty = minTy; ty <= maxTy; ++ty) {
        for (int tx = minTx; tx <= maxTx; ++tx) {
            bool blocked = IsWall(tx, ty) || (blockDoors && room.TileAt(tx, ty) == TileKind::Door);
            if (!blocked) {
                continue;
            }
            float closestX = std::clamp(cx, static_cast<float>(tx), static_cast<float>(tx + 1));
            float closestY = std::clamp(cy, static_cast<float>(ty), static_cast<float>(ty + 1));
            float dx = cx - closestX;
            float dy = cy - closestY;
            if (dx * dx + dy * dy < radius * radius) {
                return true;
            }
        }
    }
    return false;
}


}  // namespace game
