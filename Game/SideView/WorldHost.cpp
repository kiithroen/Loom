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

    // 플레이어 점프. 점프할 수 있는지는 스크립트가 정한다
    framework::BindSelf(host, "Jump", players, [](Player& p) {
        p.body.vy = -kTuning.jumpSpeed;
        p.body.grounded = false;
    });
    framework::BindSelf(host, "CutJump", players, [](Player& p) {
        p.body.vy = std::max(p.body.vy, -kTuning.jumpCutSpeed);
    });

    // 잡몹 순찰
    framework::BindSelf(host, "Walk", mobs_, [](Mob& m, double speed) { m.walkSpeed = static_cast<float>(speed); });
    framework::BindSelf(host, "Turn", mobs_, [](Mob& m) { m.body.facing = -m.body.facing; });
    framework::BindSelf(host, "BlockedAhead", mobs_, [this](const Mob& m) { return BlockedAhead(m.body); });
    framework::BindSelf(host, "LedgeAhead", mobs_, [this](const Mob& m) { return LedgeAhead(m.body); });
}

}  // namespace sideview
