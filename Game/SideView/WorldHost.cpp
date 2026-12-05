// 횡스크롤 호스트 바인딩. 등록 순서가 호스트 시그니처 순서라서 바꾸면 컴파일된 바이트코드와 호스트가 어긋난다.
// 순서를 바꾸지 않고 새 함수는 끝에 더한다

#include <algorithm>

#include "Loom/StdLib.h"
#include "Tuning.h"
#include "World.h"

namespace sideview {

void World::RegisterHost() {
    auto& host = runtime_.Host();
    loom::AddStandardLibrary(host);

    auto bodies = [this](int instance) { return FindBody(instance); };
    auto players = [this](int instance) { return FindPlayer(instance); };

    // 플레이어·잡몹 몸통 공통. Pos 는 몸통 가운데(픽셀), Facing 은 -1 왼쪽, 1 오른쪽
    framework::BindObjectProperty(runtime_, "Pos", bodies, [](const Body& b) {
        return loom::Vec2{b.x + b.w * 0.5f, b.y + b.h * 0.5f};
    });
    framework::BindObjectProperty(runtime_, "Facing", bodies, [](const Body& b) -> int64_t { return b.facing; });
    framework::BindSelf(host, "IsGrounded", bodies, [](const Body& b) { return b.grounded; });

    // 플레이어 점프. 점프할 수 있는지는 스크립트가 정한다. 대시 중에 뛰면 대시를 끝내고 착지할 때까지 대시 속도로 난다
    framework::BindSelf(host, "Jump", players, [](Player& p) {
        p.body.vy = -kTuning.jumpSpeed;
        p.body.grounded = false;
        if (p.dashTicks > 0) {
            p.dashTicks = 0;
            p.dashJump = true;
        }
    });
    framework::BindSelf(host, "CutJump", players, [](Player& p) {
        p.body.vy = std::max(p.body.vy, -kTuning.jumpCutSpeed);
    });

    // 잡몹 순찰
    framework::BindSelf(host, "Walk", mobs_, [](Mob& m, double speed) { m.walkSpeed = static_cast<float>(speed); });
    framework::BindSelf(host, "Turn", mobs_, [](Mob& m) { m.body.facing = -m.body.facing; });
    framework::BindSelf(host, "BlockedAhead", mobs_, [this](const Mob& m) { return WallAt(m.body, m.body.facing); });
    framework::BindSelf(host, "LedgeAhead", mobs_, [this](const Mob& m) { return LedgeAhead(m.body); });

    // 플레이어 원웨이 내려가기·대시·벽 미끄럼·벽점프. 언제 쓸지는 스크립트가 정한다
    framework::BindSelf(host, "HoldingDown", players, [](const Player& p) { return p.downHeld; });
    framework::BindSelf(host, "DropThrough", players, [this](Player& p) { return DropThrough(p.body); });
    // 이번 틱에 누른 좌우 쪽으로, 누르지 않았으면 바라보는 쪽으로 대시한다
    framework::BindSelf(host, "Dash", players, [](Player& p) {
        if (p.moveX != 0) {
            p.body.facing = p.moveX;
        }
        p.dashTicks = kTuning.dashTicks;
        p.kickTicks = 0;
    });
    framework::BindSelf(host, "IsDashing", players, [](const Player& p) { return p.dashTicks > 0; });
    framework::BindSelf(host, "PushingWall", players, [this](const Player& p) -> int64_t { return PushingWall(p); });
    framework::BindSelf(host, "SetWallSlide", players, [](Player& p, bool on) {
        p.wallSliding = on;
        if (on) {
            p.dashJump = false;
        }
    });
    framework::BindSelf(host, "WallJump", players, [this](Player& p) { return WallJump(p); });
}

}  // namespace sideview
