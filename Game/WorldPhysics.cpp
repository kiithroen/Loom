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

void World::UpdatePlayerDistanceField() {
    playerDistField_.fill(-1);
    const DungeonRoom& room = CurrentRoom();
    const int ptx = std::clamp(static_cast<int>(std::floor(player_.x)), 0, kRoomWidth - 1);
    const int pty = std::clamp(static_cast<int>(std::floor(player_.y)), 0, kRoomHeight - 1);
    const int startIdx = pty * kRoomWidth + ptx;

    std::array<int, kRoomWidth * kRoomHeight> queue{};
    int head = 0;
    int tail = 0;
    playerDistField_[static_cast<size_t>(startIdx)] = 0;
    queue[static_cast<size_t>(tail++)] = startIdx;

    static constexpr std::array<std::pair<int, int>, 4> kDirs = {{{0, -1}, {0, 1}, {-1, 0}, {1, 0}}};
    while (head < tail) {
        int cur = queue[static_cast<size_t>(head++)];
        int cx = cur % kRoomWidth;
        int cy = cur / kRoomWidth;
        int nextDist = playerDistField_[static_cast<size_t>(cur)] + 1;
        for (const auto& [ox, oy] : kDirs) {
            int nx = cx + ox;
            int ny = cy + oy;
            if (nx < 0 || nx >= kRoomWidth || ny < 0 || ny >= kRoomHeight) {
                continue;
            }
            int nIdx = ny * kRoomWidth + nx;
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
    if (room.doorsLocked) {
        return;
    }

    // 2타일 중앙 문 내부로 진입하면 반대편 문 안쪽으로 슬라이드 전환한다
    if (room.HasDoor(Direction::North) && player_.y <= 0.60f && player_.x >= 9.0f && player_.x <= 11.0f) {
        StartTransition(Direction::North, std::clamp(player_.x, 9.45f, 10.55f), 8.45f);
        return;
    }
    if (room.HasDoor(Direction::South) && player_.y >= 9.40f && player_.x >= 9.0f && player_.x <= 11.0f) {
        StartTransition(Direction::South, std::clamp(player_.x, 9.45f, 10.55f), 1.55f);
        return;
    }
    if (room.HasDoor(Direction::West) && player_.x <= 0.60f && player_.y >= 4.0f && player_.y <= 6.0f) {
        StartTransition(Direction::West, 18.45f, std::clamp(player_.y, 4.45f, 5.55f));
        return;
    }
    if (room.HasDoor(Direction::East) && player_.x >= 19.40f && player_.y >= 4.0f && player_.y <= 6.0f) {
        StartTransition(Direction::East, 1.55f, std::clamp(player_.y, 4.45f, 5.55f));
        return;
    }
}

void World::StartTransition(Direction dir, float toX, float toY) {
    int targetRoom = CurrentRoom().neighbors[static_cast<size_t>(dir)];
    if (targetRoom < 0) {
        return;
    }

    EmitSfx(SfxId::RoomTransition);
    ClearEnemies();
    bufferedAttack_ = false;
    bufferedGuardPress_ = false;
    bufferedRoll_ = false;
    player_.guarding = false;
    player_.parryTicks = 0;
    player_.rollTicks = 0;
    player_.rollCooldownTicks = 0;
    player_.attackVisualTicks = 0;
    player_.knockbackVx = 0.0f;
    player_.knockbackVy = 0.0f;
    player_.knockbackTicks = 0;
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
    for (int ty = 1; ty < kMapHeight - 1; ++ty) {
        for (int tx = 1; tx < kMapWidth - 1; ++tx) {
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

void World::TryMove(float& x, float& y, float radius, float dx, float dy, bool blockDoors) const {
    if (dx != 0.0f && !CollidesCircleWithMap(x + dx, y, radius, blockDoors)) {
        x += dx;
    }
    if (dy != 0.0f && !CollidesCircleWithMap(x, y + dy, radius, blockDoors)) {
        y += dy;
    }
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
