#include "World.h"

#include <algorithm>
#include <cmath>

#include "Tuning.h"
#include "WorldInternal.h"

// World 의 몸통 물리와 지형 판정(벽·낭떠러지·바닥 높이·벽점프·원웨이 내려가기·가시). 지형은 칸 덮어쓰기를 얹은 격자(Grid)로 본다
namespace loomzero {
using namespace detail;

namespace {

// DropThrough 가 몸통을 내리는 거리. kEdge 보다 커야 다음 틱에 발이 원웨이 윗면 아래에 있다고 본다
constexpr float kDropNudge = 1.0f;
// 기믹 윗면에 내려앉는 판정에서 "움직이기 전 발이 윗면 위였다"로 보는 여유(월드 픽셀). 윗면에 서 있던 발이 부동소수 오차로 윗면보다
// 아주 조금 아래로 잡혀도 계속 서 있게 하되, kDropNudge 보다 훨씬 작아 내려가기로 내린 발은 윗면 아래로 본다
constexpr float kGimmickLandSlack = 0.01f;

}  // namespace

// 좌우 속도는 피격 밀림 → 대시 → 벽점프 밀림 → 서서 베기 → 입력 순으로 하나만 쓴다. 점프·대시·벽 미끄럼·베기는 스크립트 동사가
// vy 와 Player 필드를 바꿔 둔다. 베는 동안은 입력으로 바라보는 쪽을 바꾸지 않는다. 땅·벽에서 시작한 베기는 서서 베고,
// 대시 베기는 대시 틱이 남은 동안 대시로 달리고 대시가 끝나면 서서 벤다(SwingMove). 공중 대시 중에는 세로 속도를 0 으로 두고
// 중력을 더하지 않는다(낙하 한도 0). 벽 미끄럼 중에 벽 반대쪽을 누르면 좌우 속도를 0 으로 두어 스크립트가 미끄럼을 끌 때까지 벽에 붙어 있다.
// 움직임 먼지는 여기서 앞뒤 상태로 잡는다: 땅 대시(시작 틱부터 주기마다), 벽점프(밀림 틱이 막 채워진 틱), 착지(공중에서 땅으로, 낙하 속도 문턱),
// 벽 미끄럼(벽에 붙어 내려가는 동안 주기마다)
void World::MovePlayer() {
    Player& p = player_;
    Body& b = p.body;
    const bool dashing = p.dashTicks > 0;
    const bool airDashing = dashing && p.airDash;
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
        b.vx = static_cast<float>(b.facing) * kTuning.wallKickSpeed;
        --p.kickTicks;
    } else if (swinging && p.swing.move != SwingMove::Free) {
        b.vx = 0.0f;
    } else {
        const float speed = p.dashJump ? kTuning.dashSpeed : kTuning.runSpeed;
        b.vx = static_cast<float>(p.moveX) * speed;
        if (p.wallSliding && p.moveX != 0 && WallAt(b, -p.moveX)) {
            b.vx = 0.0f;
        }
        if (p.moveX != 0 && !swinging) {
            b.facing = p.moveX;
        }
    }
    if (airDashing) {
        b.vy = 0.0f;
    }
    const float fallSpeed = b.vy;
    MovePlayerBody(airDashing ? 0.0f : (p.wallSliding ? kTuning.wallSlideSpeed : kTuning.maxFallSpeed));
    if (!wasGrounded && b.grounded && fallSpeed >= kTuning.landDustSpeed) {
        feedback_.AddDust(DustKind::Land, b.x, Bottom(b), b.facing);
        feedback_.EmitSfx(Sfx::Land);
    }
    // MoveBody 는 막힌 축의 속도를 0 으로 만든다. 벽에 막힌 대시는 남은 틱을 버린다
    if (dashing && b.vx == 0.0f) {
        p.dashTicks = 0;
    }
    // 대시가 끝나면(다 달림·벽·대시 점프) 저스트 대시 창도 닫힌다. 공중 대시는 대시가 끝나거나 땅에 서면 끝난다(남은 대시는 땅 대시로 잇는다)
    if (p.dashTicks == 0) {
        p.dodgeTicks = 0;
    }
    if (p.dashTicks == 0 || b.grounded) {
        p.airDash = false;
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
    const framework::TileMove move = framework::MoveBox(Grid(), body.x, body.y, body.w, body.h,
                                                        framework::PerTick(body.vx), framework::PerTick(body.vy), body.grounded);
    if (move.hitWall) {
        body.vx = 0.0f;
    }
    if (move.hitCeiling || move.grounded) {
        body.vy = 0.0f;
    }
    body.grounded = move.grounded;
}

// 지난 물리 단계 끝에 선 기믹(Player::gimmick)이 아직 살아 있고 원웨이이며 몸통이 땅에 있으면(이번 틱 스크립트가 점프·내려가기로 띄우지
// 않았고 기믹이 충돌을 끄지 않았으면) 그 기믹이 이번 틱에 옮겨진 거리를 몸통 이동에 더한다. 점프로 떠난 틱부터는 더하지 않으므로 발판 속도를 이어 받지 않는다. 바닥에 붙이기(stickToFloor)는
// 타일 바닥에 서 있던 몸통만 한다(기믹 위에서 붙이면 발판 밑 타일로 끌려 내려간다).
// 타일 이동 뒤에는 원웨이 기믹 윗면에 내려앉았는지 본다. 가로로 몸통 폭이 겹치고, 움직이기 전 발이 그 기믹의 움직이기 전 윗면 위(여유 포함)였고,
// 움직인 뒤 발이 지금 윗면 아래면 내려앉는다. 여럿이면 가장 높은 윗면이고, 같은 틱에 타일 바닥에도 섰으면 더 높은 쪽이 이긴다(같으면 타일).
// 내려앉을 자리가 고체와 겹치면(천장에 끼임) 내려앉지 않고 지나간다. 내려앉으면 발을 윗면에 맞추고 vy 를 0 으로, grounded 를 켠다
void World::MovePlayerBody(float maxFallSpeed) {
    Player& p = player_;
    Body& body = p.body;
    float carryX = 0.0f;
    float carryY = 0.0f;
    if (p.gimmick >= 0 && body.grounded && gimmicks_.IsLive(static_cast<size_t>(p.gimmick)) &&
        gimmicks_[static_cast<size_t>(p.gimmick)].shape == GimmickShape::OneWay) {
        const Gimmick& riding = gimmicks_[static_cast<size_t>(p.gimmick)];
        carryX = riding.dx;
        carryY = riding.dy;
    }
    const bool onTileFloor = body.grounded && p.gimmick < 0;
    const float feetBefore = Bottom(body);
    const float wantVx = body.vx;
    body.vy = std::min(body.vy + framework::PerTick(kTuning.gravity), maxFallSpeed);
    const framework::TileMove move =
        framework::MoveBox(Grid(), body.x, body.y, body.w, body.h, framework::PerTick(body.vx) + carryX,
                           framework::PerTick(body.vy) + carryY, onTileFloor);
    if (move.hitWall) {
        body.vx = 0.0f;
    }
    if (move.hitCeiling || move.grounded) {
        body.vy = 0.0f;
    }
    body.grounded = move.grounded;
    p.gimmick = -1;
    const float feetAfter = Bottom(body);
    int landed = -1;
    float landTop = 0.0f;
    for (size_t i = 0; i < gimmicks_.Size(); ++i) {
        if (!gimmicks_.IsLive(i) || gimmicks_[i].shape != GimmickShape::OneWay) {
            continue;
        }
        const Gimmick& g = gimmicks_[i];
        const float top = Top(g);
        if (Right(body) <= Left(g) || Left(body) >= Right(g) || feetBefore > top - g.dy + kGimmickLandSlack || feetAfter < top) {
            continue;
        }
        if (move.grounded && top >= feetAfter) {
            continue;
        }
        if ((landed < 0 || top < landTop) &&
            framework::BoxFits(Grid(), body.x, top - body.h * 0.5f, body.w, body.h)) {
            landed = static_cast<int>(i);
            landTop = top;
        }
    }
    if (landed >= 0) {
        body.y = landTop - body.h * 0.5f;
        body.vy = 0.0f;
        body.grounded = true;
        p.gimmick = landed;
        // 발판 위에 가만히 서 있으면(이번 틱 좌우 속도 0, 막히지 않음) 발판 왼쪽 끝과의 가로 거리를 정수 픽셀로 맞춘다. 발판과 몸통을 따로
        // 반올림해 그려도(ToScreen) 둘의 화면 거리가 틱마다 같아서 가로로 움직이는 발판 위에서 둘 중 하나가 1픽셀씩 떨리지 않는다
        const Gimmick& g = gimmicks_[static_cast<size_t>(landed)];
        const float snappedX = Left(g) + std::round(body.x - Left(g));
        if (wantVx == 0.0f && !move.hitWall && snappedX != body.x && framework::BoxFits(Grid(), snappedX, body.y, body.w, body.h)) {
            body.x = snappedX;
        }
    }
}

// side 쪽(-1 왼쪽, 1 오른쪽)으로 1픽셀 옮기면 막히는지. 원웨이는 벽이 아니고, 경사는 높은 쪽 변으로 들어갈 때만 벽이다
bool World::WallAt(const Body& body, int side) const {
    return framework::BlockedBeside(Grid(), body.x, body.y, body.w, body.h, side);
}

// 레이 하나로 잰다. 세로 면(꽉 찬 칸, 경사 칸의 높이가 있는 옆 변)은 닿은 칸의 경계에서 가운데를 double 로 빼서 반올림 없이 잰다.
// 빗면에 닿으면 레이가 빗면을 지나는 점까지다. 레이는 칸 경계를 스치기만 하면 닿지 않으므로 가운데 높이가 칸 경계선 위면 늘 -1 이다
double World::WallDistance(const Body& body, int side, double reach) const {
    if (!(reach > 0.0) || !std::isfinite(reach)) {
        return -1.0;
    }
    const float dir = side < 0 ? -1.0f : 1.0f;
    const double maxReach = static_cast<double>(CurrentRoom().PixelWidth()) + static_cast<double>(kTileSize);
    const float x1 = body.x + dir * static_cast<float>(std::min(reach, maxReach));
    const framework::TileGrid grid = Grid();
    framework::TileRayHit hit;
    if (!framework::RaycastSolid(grid, body.x, body.y, x1, body.y, hit)) {
        return -1.0;
    }
    if (hit.normalY != 0.0f) {
        return std::fabs(static_cast<double>(hit.x) - static_cast<double>(body.x));
    }
    if (hit.normalX == 0.0f) {
        return 0.0;
    }
    const double face = static_cast<double>(dir > 0.0f ? hit.tx : hit.tx + 1) * static_cast<double>(grid.TileSize());
    return std::max(0.0, static_cast<double>(dir) * (face - static_cast<double>(body.x)));
}

// side 쪽 몸통 끝 앞 1픽셀 기둥 아래, 발 높이에서 위아래 w/2 + 1 안에 디딜 바닥(고체·원웨이 윗면, 경사 빗면)이 없으면 낭떠러지다.
// 45도 경사에서는 앞 모서리 아래 빗면이 발 가운데보다 w/2 만큼 높거나 낮다. 범위는 칸 하나보다 짧아서 위아래 다른 줄의 윗면은 보지 않는다
bool World::LedgeAt(const Body& body, int side) const {
    const float probeX = side > 0 ? Right(body) : Left(body) - 1.0f;
    const float reach = std::min(body.w * 0.5f + 1.0f, static_cast<float>(kTileSize) - 1.0f);
    float floorY = 0.0f;
    return !framework::FindFloorUnder(Grid(), probeX, probeX + 1.0f, Bottom(body) - reach, Bottom(body) + reach,
                                      floorY);
}

bool World::LedgeAhead(const Body& body) const { return LedgeAt(body, body.facing); }

// x 아래, 발 높이에서 위아래 w/2 + 1 안에 있는 가장 높은 바닥(LedgeAt 과 같은 범위). 없으면 발 높이다.
// 경사에서는 몸 가장자리 아래 빗면이 발 가운데보다 높거나 낮아서, 가장자리에 남기는 효과를 바닥에 붙일 때 쓴다
float World::FootFloorY(const Body& body, float x) const {
    const float reach = std::min(body.w * 0.5f + 1.0f, static_cast<float>(kTileSize) - 1.0f);
    float floorY = 0.0f;
    if (!framework::FindFloorUnder(Grid(), x - 0.5f, x + 0.5f, Bottom(body) - reach, Bottom(body) + reach, floorY)) {
        return Bottom(body);
    }
    return floorY;
}

// 좌우 입력 쪽에 벽이 붙어 있으면 그쪽(-1, 1), 아니면 0
int World::PushingWall(const Player& player) const {
    return player.moveX != 0 && WallAt(player.body, player.moveX) ? player.moveX : 0;
}

int World::AdjacentWall(const Player& player) const {
    const int pushing = PushingWall(player);
    if (pushing != 0) {
        return pushing;
    }
    return WallAt(player.body, 1) ? 1 : (WallAt(player.body, -1) ? -1 : 0);
}

// 붙어 있는 벽(AdjacentWall)의 반대쪽으로 차고 오른다. 벽이 없으면 아무것도 하지 않는다
bool World::WallJump(Player& player) const {
    Body& b = player.body;
    const int side = AdjacentWall(player);
    if (side == 0) {
        return false;
    }
    b.facing = -side;
    b.vy = -kTuning.wallJumpSpeed;
    b.grounded = false;
    player.kickTicks = kTuning.wallKickTicks;
    player.dashTicks = 0;
    player.dashJump = false;
    player.airDash = false;
    player.wallSliding = false;
    return true;
}

// 원웨이 기믹 위에 서 있거나, 서 있는 발밑 줄에 고체·경사가 없으면(그러면 발은 원웨이 위에 있다) 몸통을 kDropNudge 만큼 내려 다음 물리 단계에서
// 그 발판을 지나 떨어지게 한다
bool World::DropThrough(Player& player) const {
    Body& body = player.body;
    if (!body.grounded) {
        return false;
    }
    if (player.gimmick >= 0) {
        const size_t idx = static_cast<size_t>(player.gimmick);
        if (idx < gimmicks_.Size() && gimmicks_.IsLive(idx) && gimmicks_[idx].shape == GimmickShape::OneWay) {
            if (!framework::BoxFits(Grid(), body.x, body.y + kDropNudge, body.w, body.h)) {
                return false;
            }
            body.y += kDropNudge;
            body.grounded = false;
            player.gimmick = -1;
            return true;
        }
        player.gimmick = -1;
    }
    const int row = TileOf(Bottom(body) + kEdge);
    const int tx0 = TileOf(Left(body));
    const int tx1 = TileOf(Right(body) - kEdge);
    const framework::TileGrid grid = Grid();
    bool hasOneWay = false;
    for (int tx = tx0; tx <= tx1; ++tx) {
        const framework::TileShape shape = grid.ShapeAt(tx, row);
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

// WaitMoveTo 이동 중이면 목표 쪽으로 speed 만큼, 남은 거리가 한 틱 이동 이하면 목표에 딱 놓고 속도를 0 으로 끈다(넘어가지 않는다).
// 아니면 (vx, vy) 로 옮긴다. 거리는 sqrt 하나로 재서(가로·세로 이동이면 남은 거리가 축 거리와 같다) 실행마다 같은 값이 나온다.
// 그리기 상태의 틱 수(lookTicks)도 여기서 센다. 그래서 문 전환·히트스톱 동안은 흔들림도 멈춘다
void World::MoveGimmicks() {
    for (Gimmick& g : gimmicks_) {
        ++g.lookTicks;
        const float x0 = g.x;
        const float y0 = g.y;
        if (g.move.active) {
            const float dx = g.move.x - g.x;
            const float dy = g.move.y - g.y;
            const float dist = std::sqrt(dx * dx + dy * dy);
            if (dist <= framework::PerTick(g.move.speed)) {
                g.x = g.move.x;
                g.y = g.move.y;
                g.vx = 0.0f;
                g.vy = 0.0f;
                g.move.active = false;
            } else {
                g.vx = dx / dist * g.move.speed;
                g.vy = dy / dist * g.move.speed;
                g.x += framework::PerTick(g.vx);
                g.y += framework::PerTick(g.vy);
            }
        } else {
            g.x += framework::PerTick(g.vx);
            g.y += framework::PerTick(g.vy);
        }
        g.dx = g.x - x0;
        g.dy = g.y - y0;
    }
}

// 비행 잡몹은 중력을 받지 않고 바닥에 붙여 옮기지 않는다(stickToFloor 거짓). grounded 는 이번 틱 이동이 바닥 윗면에서 끝났는지다.
// WaitFlyTo 이동은 기믹 이동(MoveGimmicks)과 같은 식으로 목표 쪽 한 틱 이동을 정하되 MoveBox 로 옮긴다. MoveBox 는 막히지 않은 축을 요청한
// 만큼 그대로 더하므로, 벽·천장에 막혔거나 바닥이 세로 이동을 바꿨으면(세로 위치가 요청과 다르면) 막힌 것으로 보고 그 틱에 끝낸다.
// 막히지 않고 남은 거리가 한 틱 이동 이하였던 틱에는 목표 좌표를 그대로 넣어 부동소수 오차 없이 그 자리에 둔다
void World::MoveFlyingMob(Mob& mob) const {
    // 바닥이 세로 이동을 바꿨는지 보는 여유(월드 픽셀). 막히지 않은 세로 이동은 정확히 더해지므로 부동소수 오차만 넘기면 된다
    constexpr float kFlyBlockSlack = 0.001f;
    Body& b = mob.body;
    Mob::FlyMove& fly = mob.fly;
    float stepX = 0.0f;
    float stepY = 0.0f;
    bool arriving = false;
    if (fly.active) {
        const float dx = fly.x - b.x;
        const float dy = fly.y - b.y;
        const float dist = std::sqrt(dx * dx + dy * dy);
        if (dist <= framework::PerTick(fly.speed)) {
            stepX = dx;
            stepY = dy;
            arriving = true;
        } else {
            b.vx = dx / dist * fly.speed;
            b.vy = dy / dist * fly.speed;
            stepX = framework::PerTick(b.vx);
            stepY = framework::PerTick(b.vy);
        }
    } else {
        b.vx = static_cast<float>(b.facing) * mob.walkSpeed;
        b.vy = 0.0f;
        stepX = framework::PerTick(b.vx);
    }
    const float wantY = b.y + stepY;
    const framework::TileMove move = framework::MoveBox(Grid(), b.x, b.y, b.w, b.h, stepX, stepY, false);
    if (move.hitWall) {
        b.vx = 0.0f;
    }
    if (move.hitCeiling || move.grounded) {
        b.vy = 0.0f;
    }
    b.grounded = move.grounded;
    if (!fly.active) {
        return;
    }
    const bool blocked = move.hitWall || move.hitCeiling || std::fabs(b.y - wantY) > kFlyBlockSlack;
    if (!blocked && arriving) {
        b.x = fly.x;
        b.y = fly.y;
    }
    if (blocked || arriving) {
        fly.active = false;
        b.vx = 0.0f;
        b.vy = 0.0f;
    }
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
