#include "World.h"

#include <algorithm>
#include <cmath>

#include "Tuning.h"
#include "WorldInternal.h"

// World 의 몸통 물리와 지형 판정(벽·낭떠러지·바닥 높이·벽점프·원웨이 내려가기·가시)
namespace loomzero {
using namespace detail;

namespace {

// DropThrough 가 몸통을 내리는 거리. kEdge 보다 커야 다음 틱에 발이 원웨이 윗면 아래에 있다고 본다
constexpr float kDropNudge = 1.0f;

}  // namespace

// 좌우 속도는 피격 밀림 → 대시 → 벽점프 밀림 → 서서 베기 → 입력 순으로 하나만 쓴다. 점프·대시·벽 미끄럼·베기는 스크립트 동사가
// vy 와 Player 필드를 바꿔 둔다. 베는 동안은 입력으로 바라보는 쪽을 바꾸지 않는다. 땅·벽에서 시작한 베기는 서서 베고,
// 대시 베기는 대시 틱이 남은 동안 대시로 달리고 대시가 끝나면 서서 벤다(SwingMove).
// 움직임 먼지는 여기서 앞뒤 상태로 잡는다: 땅 대시(시작 틱부터 주기마다), 벽점프(밀림 틱이 막 채워진 틱), 착지(공중에서 땅으로, 낙하 속도 문턱),
// 벽 미끄럼(벽에 붙어 내려가는 동안 주기마다)
void World::MovePlayer() {
    Player& p = player_;
    Body& b = p.body;
    const bool dashing = p.dashTicks > 0;
    const bool swinging = IsSwinging();
    const bool wasGrounded = b.grounded;
    // 저스트 대시 창은 앞 대시가 끝난 뒤 justDashCooldownTicks 틱이 지나야 다시 열린다(Dash 동사가 본다). 대시하는 동안은 간격을 채워 두고,
    // 성공 무적 동안은 줄이지 않는다. 그래서 대시를 일찍 끊어도 성공 무적이 끝난 뒤 적어도 간격만큼은 창이 없어 무적을 이어 붙이지 못한다
    if (dashing) {
        p.dodgeCooldownTicks = kTuning.justDashCooldownTicks;
    } else if (p.dodgeCooldownTicks > 0 && p.dodgeInvulnTicks == 0) {
        --p.dodgeCooldownTicks;
    }
    // 대시·벽점프 먼지는 움직이기 전 자리에 남긴다. 대시는 스크립트가 dashTicks 를 채운 틱이 0 번째고, 경사에서는 발 뒤 끝 아래 빗면에 붙인다
    if (dashing && wasGrounded && (kTuning.dashTicks - p.dashTicks) % std::max(1, kTuning.dashDustInterval) == 0) {
        const float backX = b.facing > 0 ? Left(b) : Right(b);
        feedback_.AddDust(DustKind::Dash, backX, FootFloorY(b, backX), b.facing);
    }
    if (p.kickTicks > 0 && p.kickTicks == kTuning.wallKickTicks) {
        feedback_.AddDust(DustKind::WallKick, b.facing > 0 ? Left(b) : Right(b), Bottom(b), b.facing);
    }
    if (p.hurtTicks > 0) {
        // 맞은 쪽을 본 채 뒤로 밀린다
        b.vx = static_cast<float>(-b.facing) * kTuning.hurtKnockSpeed;
        --p.hurtTicks;
    } else if (dashing) {
        b.vx = static_cast<float>(b.facing) * kTuning.dashSpeed;
        --p.dashTicks;
    } else if (p.kickTicks > 0) {
        b.vx = static_cast<float>(b.facing) * kTuning.runSpeed;
        --p.kickTicks;
    } else if (swinging && p.swing.move != SwingMove::Free) {
        b.vx = 0.0f;
    } else {
        const float speed = p.dashJump ? kTuning.dashSpeed : kTuning.runSpeed;
        b.vx = static_cast<float>(p.moveX) * speed;
        if (p.moveX != 0 && !swinging) {
            b.facing = p.moveX;
        }
    }
    const float fallSpeed = b.vy;
    MoveBody(b, p.wallSliding ? kTuning.wallSlideSpeed : kTuning.maxFallSpeed);
    if (!wasGrounded && b.grounded && fallSpeed >= kTuning.landDustSpeed) {
        feedback_.AddDust(DustKind::Land, b.x, Bottom(b), b.facing);
        feedback_.EmitSfx(Sfx::Land);
    }
    // MoveBody 는 막힌 축의 속도를 0 으로 만든다. 벽에 막힌 대시는 남은 틱을 버린다
    if (dashing && b.vx == 0.0f) {
        p.dashTicks = 0;
    }
    // 대시가 끝나면(다 달림·벽·대시 점프) 저스트 대시 창도 닫힌다
    if (p.dashTicks == 0) {
        p.dodgeTicks = 0;
    }
    if (b.grounded) {
        p.dashJump = false;
    }
    // 벽 미끄럼 중에는 벽 반대쪽을 본다. 벽에 붙어 내려가는 동안은 첫 틱부터 주기마다 벽에 닿은 발에 불꽃을 남긴다
    if (p.wallSliding) {
        const int wall = PushingWall(p);
        if (wall != 0) {
            b.facing = -wall;
        }
    }
    if (p.wallSliding && !b.grounded && b.vy > 0.0f && WallAt(b, -b.facing)) {
        if (p.wallSlideTicks++ % std::max(1, kTuning.wallSlideDustInterval) == 0) {
            feedback_.AddDust(DustKind::WallSlide, b.facing > 0 ? Left(b) : Right(b), Bottom(b), b.facing);
        }
    } else {
        p.wallSlideTicks = 0;
    }
}

// 중력을 더한 뒤 충돌 모듈(MoveBox)로 x 축, y 축 순서로 옮긴다. 막힌 축의 속도는 0 이 되고, grounded 는 이번 틱에 바닥에 섰는지다.
// 직전 틱에 서 있던 몸통은 바닥에 붙여(stickToFloor) 내리막 경사에서 뜨지 않게 한다.
// 한 틱 이동이 타일 한 칸보다 짧다고 가정한다(속도 튜닝이 지킨다). 튜닝 속도는 틱당 값이 정확히 나오는 수라서(PerTick) 평지에 선 몸통의 모서리는
// 타일 경계에 딱 붙는다
void World::MoveBody(Body& body, float maxFallSpeed) const {
    body.vy = std::min(body.vy + framework::PerTick(kTuning.gravity), maxFallSpeed);
    const framework::TileMove move = framework::MoveBox(CurrentRoom().Grid(), body.x, body.y, body.w, body.h,
                                                        framework::PerTick(body.vx), framework::PerTick(body.vy), body.grounded);
    if (move.hitWall) {
        body.vx = 0.0f;
    }
    if (move.hitCeiling || move.grounded) {
        body.vy = 0.0f;
    }
    body.grounded = move.grounded;
}

// side 쪽(-1 왼쪽, 1 오른쪽)으로 1픽셀 옮기면 막히는지. 원웨이는 벽이 아니고, 경사는 높은 쪽 변으로 들어갈 때만 벽이다
bool World::WallAt(const Body& body, int side) const {
    return framework::BlockedBeside(CurrentRoom().Grid(), body.x, body.y, body.w, body.h, side);
}

// 바라보는 쪽 앞 1픽셀 기둥 아래, 발 높이에서 위아래 w/2 + 1 안에 디딜 바닥(고체·원웨이 윗면, 경사 빗면)이 없으면 낭떠러지다.
// 45도 경사에서는 앞 모서리 아래 빗면이 발 가운데보다 w/2 만큼 높거나 낮다. 범위는 칸 하나보다 짧아서 위아래 다른 줄의 윗면은 보지 않는다
bool World::LedgeAhead(const Body& body) const {
    const float probeX = body.facing > 0 ? Right(body) : Left(body) - 1.0f;
    const float reach = std::min(body.w * 0.5f + 1.0f, static_cast<float>(kTileSize) - 1.0f);
    float floorY = 0.0f;
    return !framework::FindFloorUnder(CurrentRoom().Grid(), probeX, probeX + 1.0f, Bottom(body) - reach, Bottom(body) + reach,
                                      floorY);
}

// x 아래, 발 높이에서 위아래 w/2 + 1 안에 있는 가장 높은 바닥(LedgeAhead 와 같은 범위). 없으면 발 높이다.
// 경사에서는 몸 가장자리 아래 빗면이 발 가운데보다 높거나 낮아서, 가장자리에 남기는 효과를 바닥에 붙일 때 쓴다
float World::FootFloorY(const Body& body, float x) const {
    const float reach = std::min(body.w * 0.5f + 1.0f, static_cast<float>(kTileSize) - 1.0f);
    float floorY = 0.0f;
    if (!framework::FindFloorUnder(CurrentRoom().Grid(), x - 0.5f, x + 0.5f, Bottom(body) - reach, Bottom(body) + reach, floorY)) {
        return Bottom(body);
    }
    return floorY;
}

// 좌우 입력 쪽에 벽이 붙어 있으면 그쪽(-1, 1), 아니면 0
int World::PushingWall(const Player& player) const {
    return player.moveX != 0 && WallAt(player.body, player.moveX) ? player.moveX : 0;
}

// 붙어 있는 벽의 반대쪽으로 차고 오른다. 누르는 쪽 벽을 먼저 보고, 없으면 양옆에서 찾는다. 벽이 없으면 아무것도 하지 않는다
bool World::WallJump(Player& player) const {
    Body& b = player.body;
    int side = PushingWall(player);
    if (side == 0) {
        side = WallAt(b, 1) ? 1 : (WallAt(b, -1) ? -1 : 0);
    }
    if (side == 0) {
        return false;
    }
    b.facing = -side;
    b.vy = -kTuning.wallJumpSpeed;
    b.grounded = false;
    player.kickTicks = kTuning.wallKickTicks;
    player.dashTicks = 0;
    player.dashJump = false;
    player.wallSliding = false;
    return true;
}

// 서 있는 발밑 줄에 고체·경사가 없으면(그러면 발은 원웨이 위에 있다) 몸통을 kDropNudge 만큼 내려 다음 물리 단계에서 그 발판을 지나 떨어지게 한다
bool World::DropThrough(Body& body) const {
    if (!body.grounded) {
        return false;
    }
    const int row = TileOf(Bottom(body) + kEdge);
    const int tx0 = TileOf(Left(body));
    const int tx1 = TileOf(Right(body) - kEdge);
    bool hasOneWay = false;
    for (int tx = tx0; tx <= tx1; ++tx) {
        const framework::TileShape shape = CurrentRoom().ShapeAt(tx, row);
        if (shape == framework::TileShape::Solid || framework::IsSlope(shape)) {
            return false;
        }
        if (shape == framework::TileShape::OneWay) {
            hasOneWay = true;
        }
    }
    if (!hasOneWay) {
        return false;
    }
    body.y += kDropNudge;
    body.grounded = false;
    return true;
}

bool World::TouchesSpike() const {
    const Room& room = CurrentRoom();
    const auto tile = static_cast<float>(kTileSize);
    // 열린 구간 (a, b) 와 겹치는 칸 범위
    const auto first = [&](float a) { return TileOf(a); };
    const auto last = [&](float b) { return static_cast<int>(std::ceil(b / tile)) - 1; };
    const Body& b = player_.body;
    const auto touches = [&](float x0, float x1, float y0, float y1) {
        for (int ty = first(y0); ty <= last(y1); ++ty) {
            for (int tx = first(x0); tx <= last(x1); ++tx) {
                if (room.IsSpike(tx, ty)) {
                    return true;
                }
            }
        }
        return false;
    };
    return touches(Left(b), Right(b), Top(b) - 1.0f, Bottom(b) + 1.0f) ||
           touches(Left(b) - 1.0f, Right(b) + 1.0f, Top(b), Bottom(b));
}

}  // namespace loomzero
