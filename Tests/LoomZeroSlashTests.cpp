// LoomZero 베기 테스트: 땅 베기 연타·이동 잠금·공중 베기·피격 취소·베기 상자 이벤트·상호작용, 3타·대시 베기·벽 베기·차지 베기

#include "LoomZeroTestSupport.h"

using namespace loomzero_test;

namespace {

// 평지에서 잡몹을 앞에 두고 베면 slash1 이 돌고, 1타 중에 다시 누르면 1타가 끝난 뒤 slash2 가 돈다. 한 베기에 잡몹마다 한 번 맞는다
bool RunSlashComboTest(std::string& reason) {
    loomzero::World world;
    if (!MakeSlashWorld(world, kSlashRoom, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1 || world.PlayerState().body.facing != 1) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 잡몹이 하나 나오지 않았거나 잡몹 쪽을 보지 않는다";
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const framework::SpriteAnimSet& set = *player.anim.animator.Set();
    const int slash1Ticks = ScriptedPlayTicks(set, "slash1");
    if (slash1Ticks < 3 || ScriptedPlayTicks(set, "slash2") < 1) {
        reason = "검사 배치가 틀렸다: 시트에 slash1·slash2 가 없거나 1타가 너무 짧다";
        return false;
    }

    // 한 번 누르면 1타만 돈다
    if (!CheckSingleSlash(world, reason)) {
        return false;
    }

    // 1타 중에 다시 누르면 1타가 끝난 뒤 2타가 돈다. 1타·2타 동안 각각 정확히 한 번씩 맞는다
    std::vector<SlashHit> hits;
    std::vector<std::string> tags;
    StepLogging(world, PressAttack(), hits, tags);
    StepLogging(world, Hold(0), hits, tags);
    if (!world.IsSwinging() || player.swing.tag != "slash1") {
        reason = "검사 배치가 틀렸다: 두 번째 공격을 누를 때 1타가 돌고 있지 않다";
        return false;
    }
    StepLogging(world, PressAttack(), hits, tags);
    int slash2Start = -1;
    int ticks = 3;
    for (int t = 0; t < kTickLimit && (world.IsSwinging() || slash2Start < 0); ++t) {
        StepLogging(world, Hold(0), hits, tags);
        ticks++;
        if (slash2Start < 0 && player.swing.tag == "slash2") {
            slash2Start = ticks;
        }
        if (slash2Start < 0 && ticks > 2 * slash1Ticks + kStayTicks) {
            break;
        }
    }
    for (int t = 0; t < kStayTicks; ++t) {
        StepLogging(world, Hold(0), hits, tags);
    }
    if (tags != std::vector<std::string>{"slash1", "slash2"} || world.IsSwinging()) {
        reason = "1타 중에 누른 공격이 1타 뒤 slash2 로 이어지지 않았거나 베기가 끝나지 않았다";
        return false;
    }
    if (slash2Start < slash1Ticks) {
        reason = "2타가 1타 길이가 지나기 전에 시작했다";
        return false;
    }
    if (hits.size() != 2 || hits[0].tag != "slash1" || hits[1].tag != "slash2") {
        reason = "잡몹 체력이 1타에 한 번, 2타에 한 번 줄지 않았다: " + std::to_string(hits.size()) + " 번";
        return false;
    }
    for (const SlashHit& hit : hits) {
        if (hit.drop != std::min(hit.damage, hit.hpBefore) || hit.drop <= 0) {
            reason = hit.tag + " 에서 줄어든 체력이 그 베기의 피해와 다르다";
            return false;
        }
    }

    // 1타가 남기고 간 체력(1)을 2타가 깎아 쓰러뜨리는 경우. 잡몹이 쓰러지면 칸을 걷어 내고 폭발을 남긴다
    const int damage1 = hits[0].damage;
    const int damage2 = hits[1].damage;
    world.DamageMob(0, FirstMobHp(world) - (damage1 + 1));
    if (damage1 + 1 > damage1 + damage2 || FirstMobHp(world) != damage1 + 1) {
        reason = "검사 배치가 틀렸다: 쓰러뜨릴 만큼 체력을 맞추지 못했다";
        return false;
    }
    hits.clear();
    tags.clear();
    StepLogging(world, PressAttack(), hits, tags);
    StepLogging(world, Hold(0), hits, tags);
    StepLogging(world, PressAttack(), hits, tags);
    for (int t = 0; t < kTickLimit && (world.IsSwinging() || tags.size() < 2); ++t) {
        StepLogging(world, Hold(0), hits, tags);
    }
    if (hits.size() != 2 || hits[0].drop != damage1 || FirstMobHp(world) != -1 || world.Mobs().Size() != 0 ||
        world.Explosions().empty()) {
        reason = "2타가 남은 체력을 깎아 잡몹을 쓰러뜨리지 않았거나 쓰러진 칸이 남았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 땅 베기 중에는 좌우 입력이 몸통도 바라보는 쪽도 바꾸지 못하고, 끝나면 다시 달린다
bool RunSlashLocksMovementTest(std::string& reason) {
    loomzero::World world;
    if (!MakeSlashWorld(world, kFlatRoom, reason)) {
        return false;
    }
    const loomzero::Body& body = world.PlayerState().body;
    PlacePlayer(world, 8.0f * kTileSize, kFloorTop - kTuning.playerHeight);
    for (int t = 0; t < 3; ++t) {
        world.Step(Hold(0));
    }
    if (!body.grounded || body.facing != 1) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 오른쪽을 보지 않는다";
        return false;
    }
    const float x0 = body.x;
    world.Step(PressAttack());
    if (!world.IsSwinging() || world.PlayerState().swing.move != loomzero::SwingMove::Stand) {
        reason = "공격을 누른 틱에 땅 베기가 시작되지 않았다";
        return false;
    }
    // 바라보는 쪽 반대부터 번갈아 누른다
    int swungTicks = 0;
    for (int t = 0; t < kTickLimit && world.IsSwinging(); ++t) {
        world.Step(Hold(t % 2 == 0 ? -1 : 1));
        swungTicks++;
        if (std::fabs(body.x - x0) > kEps || body.vx != 0.0f || body.facing != 1) {
            reason = "땅 베기 중에 좌우 입력으로 몸통이 움직였거나 바라보는 쪽이 바뀌었다";
            return false;
        }
    }
    if (swungTicks < 2 || world.IsSwinging()) {
        reason = "땅 베기가 끝나지 않았거나 한 틱 만에 끝났다";
        return false;
    }
    world.Step(Hold(-1));
    if (std::fabs(body.x - (x0 - PerTick(kTuning.runSpeed))) > kEps || body.facing != -1) {
        reason = "베기가 끝난 뒤 입력대로 다시 달리지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 공중 베기는 좌우로 움직이지만 바라보는 쪽은 그대로이고, 착지하면 그 자리에서 끊긴다
bool RunAirSlashTest(std::string& reason) {
    loomzero::World world;
    if (!MakeSlashWorld(world, kFlatRoom, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const loomzero::Body& body = player.body;
    const framework::SpriteAnimator& anim = player.anim.animator;
    // 오른쪽을 본 채 떨어지다가 착지 몇 틱 앞에서 왼쪽을 누르고 벤다. 베기 태그가 착지까지 남도록 땅 가까이서 시작한다
    PlacePlayer(world, 10.0f * kTileSize, 2.0f * kTileSize);
    for (int t = 0; t < kTickLimit; ++t) {
        world.Step(Hold(0));
        if (kFloorTop - Bottom(body) < PerTick(body.vy) * 4.0f) {
            break;
        }
    }
    if (body.grounded || body.facing != 1) {
        reason = "검사 배치가 틀렸다: 착지했거나 오른쪽을 보지 않는다";
        return false;
    }
    world.Step(PressAttack(-1));
    if (!world.IsSwinging() || player.swing.move != loomzero::SwingMove::Free || anim.Current() != "airslash" || player.swing.damage <= 0) {
        reason = "공중에서 공격을 눌렀는데 airslash 가 시작되지 않았다";
        return false;
    }
    int airTicks = 0;
    for (int t = 0; t < kTickLimit && !body.grounded; ++t) {
        const float xBefore = body.x;
        const bool swingingBefore = world.IsSwinging();
        world.Step(Hold(-1));
        if (!swingingBefore) {
            reason = "착지하기 전에 공중 베기가 끊겼다";
            return false;
        }
        airTicks++;
        if (std::fabs(body.x - (xBefore - PerTick(kTuning.runSpeed))) > kEps || body.facing != 1 || anim.Current() != "airslash") {
            reason = "공중 베기 중에 좌우 입력으로 몸통이 움직이지 않았거나 바라보는 쪽이 바뀌었다";
            return false;
        }
    }
    if (airTicks < 1 || !body.grounded || !world.IsSwinging()) {
        reason = "검사 배치가 틀렸다: 착지 틱까지 공중 베기가 남아 있지 않다";
        return false;
    }
    // 착지한 다음 틱에 스크립트가 땅으로 돌아가며 베기를 끊는다
    world.Step(Hold(-1));
    if (world.IsSwinging() || !player.swing.tag.empty() || anim.Current() == "airslash" ||
        player.anim.scripted != loomzero::AnimOverride::None) {
        reason = "착지했는데 공중 베기가 끊기지 않았다";
        return false;
    }
    loomzero::HitBox box;
    if (world.PlayerAttackBox(box)) {
        reason = "베기가 끊긴 뒤에도 공격 상자가 켜져 있다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 베는 중에 맞으면 베기가 바로 비고, 남은 베기 프레임이 잡몹을 맞히지 않는다
bool RunHurtCancelsSlashTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kShotRoom, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 잡몹이 하나 나오지 않았다";
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const framework::SpriteAnimator& anim = player.anim.animator;
    const loomzero::Mob& mob = *world.Mobs().begin();
    const int slashTicks = ScriptedPlayTicks(*anim.Set(), "slash1");
    world.Step(PressAttack());
    if (!world.IsSwinging() || player.swing.tag.empty()) {
        reason = "검사 배치가 틀렸다: 베기가 시작되지 않았다";
        return false;
    }
    const int hpBefore = player.hp;
    const int mobHp = mob.hp;
    OverlapPlayerWithMob(world);
    world.Step(Hold(0));
    if (player.hp >= hpBefore || player.hurtTicks <= 0) {
        reason = "검사 배치가 틀렸다: 베는 중에 잡몹에 맞지 않았다";
        return false;
    }
    if (world.IsSwinging() || !player.swing.tag.empty() || !player.swing.hitMobs.empty()) {
        reason = "맞은 틱에 swing 이 비지 않았거나 IsSwinging 이 참이다";
        return false;
    }
    // 맞고 밀려나는 동안 베기 태그가 돌지 않고, 남은 베기 프레임이 잡몹을 깎지 않는다
    for (int t = 0; t < 2 * slashTicks; ++t) {
        world.Step(Hold(0));
        if (world.IsSwinging() || anim.Current() == "slash1" || mob.hp != mobHp) {
            reason = "맞은 뒤에도 베기가 이어졌거나 남은 베기 프레임이 잡몹을 맞혔다";
            return false;
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 공격 상자는 베는 중이고 지금 프레임에 attack 이벤트가 있을 때만 켜지고, 그 자리는 시트 슬라이스를 피벗이 몸통 아래 가운데에 오게 옮긴 곳이다.
// 왼쪽을 보면 몸통 가운데를 지나는 축에 좌우 대칭이다
bool RunAttackBoxEventsTest(std::string& reason) {
    loomzero::World world;
    if (!MakeSlashWorld(world, kFlatRoom, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const loomzero::Body& body = player.body;
    const framework::SpriteAnimator& anim = player.anim.animator;
    const framework::SpriteAnimSet& set = *anim.Set();
    const int attackEvent = set.FindEvent(loomzero::kAttackBox);
    const int boxIndex = set.FindBox(loomzero::kAttackBox);
    if (attackEvent < 0 || boxIndex < 0) {
        reason = "플레이어 시트에 attack 이벤트나 상자가 없다";
        return false;
    }
    PlacePlayer(world, 8.0f * kTileSize, kFloorTop - kTuning.playerHeight);
    for (int t = 0; t < 3; ++t) {
        world.Step(Hold(0));
    }
    loomzero::HitBox box;
    if (world.PlayerAttackBox(box)) {
        reason = "베지 않는데 공격 상자가 켜져 있다";
        return false;
    }

    // 한 틱 돌리고 상자가 (베는 중 && 지금 프레임에 attack 이벤트)와 같은지, 켜졌으면 슬라이스 자리인지 본다. 켜진 상자는 on 에 넣는다
    auto stepChecked = [&](const loomzero::Input& input, std::vector<std::pair<std::string, loomzero::HitBox>>& on, bool& sawOff) {
        world.Step(input);
        loomzero::HitBox b;
        const bool swinging = world.IsSwinging();
        const bool armed = world.PlayerAttackBox(b);
        if (armed != (swinging && anim.HasEvent(attackEvent))) {
            reason = "공격 상자 켜짐이 베는 중과 지금 프레임의 attack 이벤트와 다르다";
            return false;
        }
        if (!armed) {
            sawOff = sawOff || swinging;
            return true;
        }
        const framework::AnimRect& slice = set.boxes[static_cast<size_t>(boxIndex)].frames[static_cast<size_t>(anim.Frame())];
        const float dx = static_cast<float>(slice.x - set.pivotX) + static_cast<float>(slice.w) * 0.5f;
        const float expectX = body.x + (body.facing < 0 ? -dx : dx);
        const float expectY = Bottom(body) + static_cast<float>(slice.y - set.pivotY) + static_cast<float>(slice.h) * 0.5f;
        if (std::fabs(b.x - expectX) > kEps || std::fabs(b.y - expectY) > kEps || std::fabs(b.w - static_cast<float>(slice.w)) > kEps ||
            std::fabs(b.h - static_cast<float>(slice.h)) > kEps) {
            reason = "공격 상자 자리가 피벗을 몸통 아래 가운데에 맞춘 슬라이스 자리와 다르다";
            return false;
        }
        on.emplace_back(std::string(anim.Current()), loomzero::HitBox{b.x - body.x, b.y, b.w, b.h});
        return true;
    };

    // 오른쪽을 보고 1타·2타. 두 태그 모두 켜졌다 꺼진다
    std::vector<std::pair<std::string, loomzero::HitBox>> right;
    bool sawOff = false;
    if (body.facing != 1 || !stepChecked(PressAttack(), right, sawOff) || !stepChecked(Hold(0), right, sawOff) ||
        !stepChecked(PressAttack(), right, sawOff)) {
        reason = reason.empty() ? "검사 배치가 틀렸다: 오른쪽을 보지 않는다" : reason;
        return false;
    }
    // 1타와 2타 사이에는 베기가 한 틱 비므로 2타 상자를 본 뒤 베기가 끝날 때까지 돌린다
    for (int t = 0; t < 2 * kStayTicks; ++t) {
        if (!stepChecked(Hold(0), right, sawOff)) {
            return false;
        }
        if (!right.empty() && right.back().first == "slash2" && !world.IsSwinging()) {
            break;
        }
    }
    bool slash1On = false;
    bool slash2On = false;
    for (const auto& [tag, b] : right) {
        slash1On = slash1On || tag == "slash1";
        slash2On = slash2On || tag == "slash2";
    }
    if (!slash1On || !slash2On || !sawOff) {
        reason = "slash1·slash2 모두에서 공격 상자가 켜졌다 꺼지지 않았다";
        return false;
    }

    // 왼쪽을 보고 1타. 같은 프레임의 상자가 몸통 가운데 기준으로 좌우 대칭이다
    for (int t = 0; t < kStayTicks && world.IsSwinging(); ++t) {
        world.Step(Hold(0));
    }
    world.Step(Hold(-1));
    world.Step(Hold(0));
    std::vector<std::pair<std::string, loomzero::HitBox>> left;
    if (body.facing != -1 || !stepChecked(PressAttack(), left, sawOff)) {
        reason = reason.empty() ? "검사 배치가 틀렸다: 왼쪽을 보지 않는다" : reason;
        return false;
    }
    for (int t = 0; t < kTickLimit && (world.IsSwinging() || left.empty()); ++t) {
        if (!stepChecked(Hold(0), left, sawOff)) {
            return false;
        }
    }
    const loomzero::HitBox& r = right.front().second;
    // 저장한 x 는 몸통 가운데로부터의 가로 간격이다. 같은 프레임(1타 첫 상자)끼리 비교한다
    if (left.empty() || left.front().first != "slash1") {
        reason = "왼쪽을 보고 벤 1타에서 공격 상자가 켜지지 않았다";
        return false;
    }
    const loomzero::HitBox& l = left.front().second;
    if (std::fabs(r.x) < kEps || std::fabs(l.x + r.x) > kEps || std::fabs(l.y - r.y) > kEps || l.w != r.w || l.h != r.h) {
        reason = "왼쪽을 볼 때 공격 상자가 몸통 가운데 기준 좌우 대칭이 아니다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunSlashInteractionsTest(std::string& reason) {
    // 1. 대시 중 공격을 누르면 대시를 끊지 않고 대시 베기로 들어간다(자세한 것은 RunDashSlashTest)
    {
        loomzero::World world;
        if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            reason = reason.empty() ? "대시 베기 준비 실패" : reason;
            return false;
        }
        world.Step(PressDash());
        if (world.PlayerState().dashTicks <= 0) {
            reason = "대시가 시작되지 않았다";
            return false;
        }
        world.Step(PressAttack());
        if (world.PlayerState().dashTicks <= 0 || !world.IsSwinging() || world.PlayerState().swing.tag != "dashslash") {
            reason = "대시 중 베기가 대시를 끊었거나 대시 베기가 시작되지 않았다";
            return false;
        }
    }

    // 2. 다수 몹 동시 타격 시 중복 타격 없이 안전하다
    {
        loomzero::World world;
        constexpr std::string_view kTwoMobRoom =
            "####################\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..P.w.w...........#\n"
            "####################\n";
        if (!MakeWorld(world, kTwoMobRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            reason = reason.empty() ? "다수 몹 베기 준비 실패" : reason;
            return false;
        }
        for (int t = 0; t < 16; ++t) {
            world.Step(Hold(1));
            int mobCount = 0;
            float firstX = 0.0f;
            for (const loomzero::Mob& m : world.Mobs()) {
                if (mobCount == 0) {
                    firstX = m.body.x;
                }
                ++mobCount;
            }
            if (mobCount == 2 && world.PlayerState().body.x > firstX - 18.0f) {
                break;
            }
        }
        world.Step(PressAttack());
        for (int t = 0; t < 20; ++t) {
            world.Step(Hold(0));
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }

    // 3. 베기 중 문 진입 차단 및 베기 중 샷 무시
    {
        loomzero::World world;
        std::string err;
        if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) || !world.LoadRooms(DoorRooms(), err) ||
            !world.LoadSprites(fs::path(LOOM_LOOMZERO_DIR) / "Assets", err)) {
            reason = err;
            return false;
        }
        PlacePlayer(world, 19.0f * kTileSize - kTuning.playerWidth, kFloorTop - kTuning.playerHeight);
        if (!StepUntilGrounded(world, Hold(0))) {
            reason = "문 앞 착지 실패";
            return false;
        }
        world.Step(PressAttack());
        loomzero::Input in = Hold(1);
        in.shotPressed = true;
        in.shotHeld = true;
        world.Step(in);
        if (world.CurrentTransition().phase != loomzero::TransitionPhase::None || !world.Shots().empty()) {
            reason = "베기 중 문에 들어가거나 일반 샷이 나갔다";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }

    return true;
}

// 지금 피해 기록에서 베기(DamageSource::Saber) 기록만 센다
int SaberHits(const loomzero::World& world, int* lastDamage = nullptr) {
    int n = 0;
    for (const loomzero::DamageRecord& r : world.DamageLog()) {
        if (r.source == loomzero::DamageSource::Saber) {
            ++n;
            if (lastDamage != nullptr) {
                *lastDamage = r.damage;
            }
        }
    }
    return n;
}

// 2타 중에 다시 누르면 2타가 끝난 뒤 3타(slash3)가 돈다. 잡몹은 타마다 한 번씩 그 타의 피해만큼 맞는다
bool RunSlashThirdHitTest(std::string& reason) {
    loomzero::World world;
    if (!MakeSlashWorld(world, kSlashRoom, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 잡몹이 하나 나오지 않았다";
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    std::vector<SlashHit> hits;
    std::vector<std::string> tags;
    StepLogging(world, PressAttack(), hits, tags);
    StepLogging(world, PressAttack(), hits, tags);
    bool queued3 = false;
    for (int t = 0; t < kTickLimit; ++t) {
        loomzero::Input in = Hold(0);
        if (!queued3 && player.swing.tag == "slash2") {
            in.attackPressed = true;
            queued3 = true;
        }
        StepLogging(world, in, hits, tags);
        if (!world.IsSwinging() && tags.size() >= 3) {
            break;
        }
    }
    for (int t = 0; t < kStayTicks; ++t) {
        StepLogging(world, Hold(0), hits, tags);
    }
    if (tags != std::vector<std::string>{"slash1", "slash2", "slash3"} || world.IsSwinging()) {
        reason = "2타 중에 누른 공격이 2타 뒤 slash3 로 이어지지 않았거나 베기가 끝나지 않았다";
        return false;
    }
    if (hits.size() != 3 || hits[0].tag != "slash1" || hits[1].tag != "slash2" || hits[2].tag != "slash3") {
        reason = "잡몹 체력이 타마다 한 번씩 줄지 않았다: " + std::to_string(hits.size()) + " 번";
        return false;
    }
    for (const SlashHit& hit : hits) {
        if (hit.drop <= 0 || hit.drop != std::min(hit.damage, hit.hpBefore)) {
            reason = hit.tag + " 에서 줄어든 체력이 그 베기의 피해와 다르다";
            return false;
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 땅에서 대시하다 베면 대시 베기(dashslash)가 대시를 끊지 않는다. 대시가 남은 틱에는 dashSpeed 로 달리고, 대시가 먼저 끝나면 그 자리에 서서
// 마저 벤다. 바라보는 쪽은 그대로이고, 끝났을 때 대시가 남았으면 대시로 돌아가 마저 달린다. 앞의 잡몹은 한 번, 그 베기의 피해만큼 맞는다
bool RunDashSlashTest(std::string& reason) {
    // 한 틱 돌리고, 베는 중이었으면 대시가 남았던 틱은 dashSpeed 만큼, 아니면 제자리였는지와 바라보는 쪽이 오른쪽 그대로인지 본다
    const auto stepChecked = [](loomzero::World& world, const loomzero::Input& in, bool& stood, std::string& why) {
        const loomzero::Player& p = world.PlayerState();
        const bool swinging = world.IsSwinging();
        const bool dashing = p.dashTicks > 0;
        const float x0 = p.body.x;
        world.Step(in);
        if (!swinging) {
            return true;
        }
        const float expected = dashing ? PerTick(kTuning.dashSpeed) : 0.0f;
        if (std::fabs(p.body.x - x0 - expected) > kEps || p.body.facing != 1) {
            why = dashing ? "대시가 남았는데 대시 베기가 대시 속도로 달리지 않았거나 바라보는 쪽이 바뀌었다"
                          : "대시가 끝난 뒤 대시 베기가 서서 베지 않았거나 바라보는 쪽이 바뀌었다";
            return false;
        }
        stood = stood || !dashing;
        return true;
    };

    // (가) 대시를 시작하자마자 벤다. 왼쪽을 눌러도 바라보는 쪽은 그대로다
    {
        loomzero::World world;
        if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        const int slashTicks = ScriptedPlayTicks(*player.anim.animator.Set(), "dashslash");
        world.Step(PressDash(1));
        world.Step(PressAttack(-1));
        if (!world.IsSwinging() || player.swing.tag != "dashslash" || player.swing.move != loomzero::SwingMove::Dash ||
            player.dashTicks <= 0 || player.swing.damage <= 0) {
            reason = "대시 중에 공격을 눌렀는데 대시를 이어 가는 대시 베기가 시작되지 않았다";
            return false;
        }
        bool stood = false;
        for (int t = 0; t < kTickLimit && world.IsSwinging(); ++t) {
            if (!stepChecked(world, Hold(-1), stood, reason)) {
                return false;
            }
        }
        if (world.IsSwinging()) {
            reason = "대시 베기가 끝나지 않았다";
            return false;
        }
        // 대시가 베기보다 길면 남은 대시를 마저 달린다(스크립트가 대시로 돌아간다)
        if (player.dashTicks > 0) {
            const float x0 = player.body.x;
            world.Step(Hold(0));
            if (std::fabs(player.body.x - x0 - PerTick(kTuning.dashSpeed)) > kEps) {
                reason = "대시 베기가 끝난 뒤 남은 대시를 마저 달리지 않았다";
                return false;
            }
        } else if (slashTicks < kTuning.dashTicks - 2) {
            reason = "대시 베기가 대시보다 짧은데 대시가 남지 않았다";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }

    // (나) 대시가 거의 끝났을 때 벤다. 대시가 끝난 뒤에는 그 자리에 서서 마저 벤다
    {
        loomzero::World world;
        if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        if (ScriptedPlayTicks(*player.anim.animator.Set(), "dashslash") < 4) {
            reason = "검사 배치가 틀렸다: 대시 베기가 너무 짧다";
            return false;
        }
        world.Step(PressDash(1));
        for (int t = 0; t < kTickLimit && player.dashTicks > 2; ++t) {
            world.Step(Hold(1));
        }
        world.Step(PressAttack(1));
        if (!world.IsSwinging() || player.swing.move != loomzero::SwingMove::Dash) {
            reason = "검사 배치가 틀렸다: 대시 끝 무렵에 대시 베기가 시작되지 않았다";
            return false;
        }
        bool stood = false;
        for (int t = 0; t < kTickLimit && world.IsSwinging(); ++t) {
            if (!stepChecked(world, Hold(1), stood, reason)) {
                return false;
            }
        }
        if (!stood || player.dashTicks != 0) {
            reason = "대시가 먼저 끝났는데 서서 베는 틱이 없었다";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }

    // (다) 앞에 선 잡몹 쪽으로 대시하다 가까워지면 벤다. 잡몹은 한 번, 그 베기의 피해만큼 맞는다
    {
        constexpr std::string_view kDashSlashRoom =
            "####################\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#..................#\n"
            "#.P...w............#\n"
            "####################\n";
        loomzero::World world;
        if (!MakeSlashWorld(world, kDashSlashRoom, reason) || !StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
            reason = reason.empty() ? "검사 배치가 틀렸다: 잡몹이 하나 나오지 않았다" : reason;
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        const loomzero::Mob& mob = *world.Mobs().begin();
        world.ClearDamageLog();
        world.Step(PressDash(1));
        for (int t = 0; t < kTickLimit && Left(mob.body) - Right(player.body) > 12.0f && player.dashTicks > 0; ++t) {
            world.Step(Hold(1));
        }
        world.Step(PressAttack(1));
        const int damage = player.swing.damage;
        if (player.swing.tag != "dashslash" || damage <= 0) {
            reason = "검사 배치가 틀렸다: 잡몹 앞에서 대시 베기가 시작되지 않았다";
            return false;
        }
        for (int t = 0; t < kTickLimit && world.IsSwinging(); ++t) {
            world.Step(Hold(1));
        }
        int last = 0;
        if (SaberHits(world, &last) != 1 || last != damage) {
            reason = "대시 베기가 잡몹을 정확히 한 번, 그 베기의 피해로 맞히지 않았다: " + std::to_string(SaberHits(world)) + " 번";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    return true;
}

// 벽 미끄럼 중에 베면 벽 베기(wallslash)가 벽에 붙은 채 벽 반대쪽을 벤다. 베는 동안 좌우로 움직이지 않고 벽 미끄럼 속도로 미끄러지며,
// 켜진 상자는 벽 반대쪽에 있다. 끝났을 때 벽 쪽으로 누르고 있으면 벽 미끄럼으로 돌아간다
bool RunWallSlashTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kLedgeRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const loomzero::Body& body = player.body;
    PlacePlayer(world, 14.0f * kTileSize - kTuning.playerWidth, 4.0f * kTileSize);
    for (int t = 0; t < 10 && !player.wallSliding; ++t) {
        world.Step(Hold(1));
    }
    if (!player.wallSliding || body.grounded || body.facing != -1) {
        reason = "검사 배치가 틀렸다: 오른쪽 벽에서 벽 미끄럼에 들어가지 않았다";
        return false;
    }
    world.Step(PressAttack(1));
    if (!world.IsSwinging() || player.swing.tag != "wallslash" || player.swing.move != loomzero::SwingMove::Stand ||
        player.swing.damage <= 0) {
        reason = "벽 미끄럼 중에 공격을 눌렀는데 벽 베기가 시작되지 않았다";
        return false;
    }
    const float x0 = body.x;
    bool armed = false;
    for (int t = 0; t < kTickLimit && world.IsSwinging(); ++t) {
        world.Step(Hold(1));
        if (body.grounded) {
            reason = "검사 배치가 틀렸다: 벽 베기 중에 땅에 닿았다";
            return false;
        }
        if (std::fabs(body.x - x0) > kEps || body.facing != -1 || !player.wallSliding || body.vy > kTuning.wallSlideSpeed + kEps) {
            reason = "벽 베기 중에 벽에서 떨어졌거나 바라보는 쪽이 바뀌었거나 벽 미끄럼 속도보다 빨리 떨어졌다";
            return false;
        }
        loomzero::HitBox box;
        if (world.PlayerAttackBox(box)) {
            armed = true;
            if (box.x >= body.x) {
                reason = "벽 베기의 공격 상자가 벽 반대쪽(왼쪽)에 있지 않다";
                return false;
            }
        }
    }
    if (!armed || world.IsSwinging()) {
        reason = "벽 베기 중에 공격 상자가 켜지지 않았거나 베기가 끝나지 않았다";
        return false;
    }
    world.Step(Hold(1));
    if (!player.wallSliding || world.IsSwinging()) {
        reason = "벽 베기가 끝난 뒤 벽 쪽으로 누르고 있는데 벽 미끄럼으로 돌아가지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 베기 키를 눌러 1타가 나간 뒤 누르고 있으면 세이버 충전 단계가 1, 2 로 오른다. 다 모은 채 떼면 차지 베기(chargeslash)가 나가 앞의 잡몹을
// 한 번, 1타보다 큰 피해로 맞히고, 다 모으기 전에 떼면 나가지 않는다. 차지 세이버 어빌리티를 끄면 모으지 않는다
bool RunChargeSaberTest(std::string& reason) {
    // (가) 누르고 있으면 0 → 1 → 2 로 오르고, 다 모은 채 떼면 차지 베기
    {
        loomzero::World world;
        if (!MakeSlashWorld(world, kSlashRoom, reason) || !StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
            reason = reason.empty() ? "검사 배치가 틀렸다: 잡몹이 하나 나오지 않았다" : reason;
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        world.Step(PressHoldAttack());
        const int slash1Damage = player.swing.damage;
        if (player.swing.tag != "slash1" || slash1Damage <= 0) {
            reason = "누르는 순간 평소 베기(slash1)가 나가지 않았다";
            return false;
        }
        int level = player.saberCharge;
        int reached1 = -1;
        int reached2 = -1;
        for (int t = 1; t < kTickLimit && reached2 < 0; ++t) {
            world.Step(HoldAttack());
            if (player.saberCharge < level) {
                reason = "누르고 있는 동안 세이버 충전 단계가 내려갔다";
                return false;
            }
            level = player.saberCharge;
            reached1 = reached1 < 0 && level >= 1 ? t : reached1;
            reached2 = level >= 2 ? t : -1;
        }
        if (reached1 < 0 || reached2 <= reached1 || player.charge != 0) {
            reason = "세이버 충전 단계가 1 을 거쳐 2 로 오르지 않았거나 버스터 충전이 함께 올랐다";
            return false;
        }
        for (int t = 0; t < 5; ++t) {
            world.Step(HoldAttack());
        }
        if (player.saberCharge != 2 || world.IsSwinging()) {
            reason = "다 모은 뒤 누르고 있는데 충전 단계가 2 에 머물지 않았거나 베기가 나갔다";
            return false;
        }
        world.ClearDamageLog();
        world.Step(Hold(0));
        const int chargeDamage = player.swing.damage;
        if (!world.IsSwinging() || player.swing.tag != "chargeslash" || player.swing.move != loomzero::SwingMove::Stand ||
            player.saberCharge != 0) {
            reason = "다 모은 채 뗐는데 땅에서 서서 베는 차지 베기가 나가지 않았거나 충전 단계가 남았다";
            return false;
        }
        for (int t = 0; t < kTickLimit && world.IsSwinging(); ++t) {
            world.Step(Hold(0));
        }
        int last = 0;
        if (SaberHits(world, &last) != 1 || last != chargeDamage || chargeDamage <= slash1Damage) {
            reason = "차지 베기가 잡몹을 정확히 한 번, 1타보다 큰 그 베기의 피해로 맞히지 않았다";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }

    // (나) 다 모으기 전에 떼면 차지 베기가 나가지 않는다
    {
        loomzero::World world;
        if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        world.Step(PressHoldAttack());
        for (int t = 0; t < kTickLimit && player.saberCharge < 1; ++t) {
            world.Step(HoldAttack());
        }
        if (player.saberCharge != 1) {
            reason = "검사 배치가 틀렸다: 세이버 충전 단계가 1 이 되지 않았다";
            return false;
        }
        for (int t = 0; t < kStayTicks; ++t) {
            world.Step(Hold(0));
            if (player.swing.tag == "chargeslash" || player.saberCharge != 0) {
                reason = "다 모으기 전에 뗐는데 차지 베기가 나갔거나 충전 단계가 남았다";
                return false;
            }
        }
    }

    // (다) 차지 세이버 어빌리티를 끄면 모으지 않고 떼도 차지 베기가 없다
    {
        loomzero::World world;
        if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        world.SetAbility(loomzero::Ability::ChargeSaber, false);
        world.Step(PressHoldAttack());
        for (int t = 0; t < kStayTicks; ++t) {
            world.Step(HoldAttack());
            if (player.saberCharge != 0) {
                reason = "차지 세이버가 꺼져 있는데 세이버를 모았다";
                return false;
            }
        }
        world.Step(Hold(0));
        if (player.swing.tag == "chargeslash") {
            reason = "차지 세이버가 꺼져 있는데 차지 베기가 나갔다";
            return false;
        }
    }

    // (라) 연타로 2타를 이은 뒤에도 누르고 있으면 차서 차지 베기가 나간다
    {
        loomzero::World world;
        if (!MakeSlashWorld(world, kSlashRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        std::vector<SlashHit> hits;
        std::vector<std::string> tags;
        StepLogging(world, PressHoldAttack(), hits, tags);
        StepLogging(world, Hold(0), hits, tags);
        StepLogging(world, PressHoldAttack(), hits, tags);
        bool sawCombo = false;
        for (int t = 0; t < kTickLimit && player.saberCharge < 2; ++t) {
            StepLogging(world, HoldAttack(), hits, tags);
            sawCombo = sawCombo || player.swing.tag == "slash2";
        }
        world.Step(Hold(0));
        if (!sawCombo || tags.size() < 2 || tags[1] != "slash2" || player.swing.tag != "chargeslash") {
            reason = "2타로 이은 뒤 누르고 있던 세이버가 차지 베기로 나가지 않았다";
            return false;
        }
    }

    // (마) 공중에서 떼면 좌우로 움직이는 차지 베기다. 버스터와 함께 모아 둘 다 떼면 차지샷과 차지 베기가 함께 나간다
    {
        loomzero::World world;
        if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        loomzero::Input both = PressHoldAttack();
        both.shotPressed = true;
        both.shotHeld = true;
        world.Step(both);
        both.attackPressed = false;
        both.shotPressed = false;
        for (int t = 0; t < kTickLimit && (player.saberCharge < 2 || player.charge < 2); ++t) {
            world.Step(both);
        }
        if (player.saberCharge != 2 || player.charge != 2) {
            reason = "버스터와 세이버를 함께 누르고 있는데 둘 다 다 모이지 않았다";
            return false;
        }
        loomzero::Input jump = both;
        jump.jumpPressed = true;
        jump.jumpHeld = true;
        world.Step(jump);
        jump.jumpPressed = false;
        for (int t = 0; t < 4; ++t) {
            world.Step(jump);
        }
        if (player.body.grounded) {
            reason = "검사 배치가 틀렸다: 뛰어오르지 않았다";
            return false;
        }
        const size_t chargedBefore = ChargedShots(world);
        loomzero::Input release = Hold(0, true);
        world.Step(release);
        if (player.swing.tag != "chargeslash" || player.swing.move != loomzero::SwingMove::Free ||
            ChargedShots(world) != chargedBefore + 1) {
            reason = "공중에서 둘 다 뗐는데 공중 차지 베기와 차지샷이 함께 나가지 않았다";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    return true;
}

}  // namespace

void RunLoomZeroSlashTests(int& passed, int& failed) {
    RunTest("LoomZero/slash_combo", RunSlashComboTest, passed, failed);
    RunTest("LoomZero/slash_locks_movement", RunSlashLocksMovementTest, passed, failed);
    RunTest("LoomZero/air_slash", RunAirSlashTest, passed, failed);
    RunTest("LoomZero/hurt_cancels_slash", RunHurtCancelsSlashTest, passed, failed);
    RunTest("LoomZero/attack_box_events", RunAttackBoxEventsTest, passed, failed);
    RunTest("LoomZero/slash_interactions", RunSlashInteractionsTest, passed, failed);
    RunTest("LoomZero/slash_third_hit", RunSlashThirdHitTest, passed, failed);
    RunTest("LoomZero/dash_slash", RunDashSlashTest, passed, failed);
    RunTest("LoomZero/wall_slash", RunWallSlashTest, passed, failed);
    RunTest("LoomZero/charge_saber", RunChargeSaberTest, passed, failed);
}
