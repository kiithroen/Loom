// LoomZero 지우기·저스트 대시 테스트: 세이버로 적 탄 지우기와 Hard 탄 튕김, 탄 종류, 저스트 대시의 창·쿨다운·연쇄·토글과 성공 뒤 충전 없음

#include "LoomZeroTestSupport.h"

using namespace loomzero_test;

namespace {

// --- 세이버 탄 지우기 ---

// 탄 지우기 시험의 날아오는 적 탄 속도(px/s). 플레이어 쪽으로 느리게 오르며 날아가 베기를 누른 뒤 상자가 켜질 때까지 상자 자리 안에 머무는
// 자리 잡기 값이다
constexpr loom::Vec2 kCutBaitVelocity{-30.0f, -6.0f};
// 둘째 탄을 쏘기 전에 잡몹이 걸어갈 거리(칸)와 속도(px/s). 둘째 탄이 첫 탄 자리의 베기 상자에 닿지 않게 떨어뜨리는 자리 잡기 값이다
constexpr float kCutApartTiles = 4.0f;
constexpr float kCutApartWalk = 60.0f;

// 베기 상자가 처음 켜진 프레임의 상자 자리. 몸통 가운데·발 기준으로 적어 두고 지금 몸통으로 월드 사각형을 만든다
struct SlashReach {
    float offsetX = 0.0f;
    float offsetY = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
    loomzero::HitBox At(const loomzero::Body& b) const { return {b.x + offsetX, Bottom(b) + offsetY, w, h}; }
};

// 탄 지우기 시험 배치. 실제 Player 스크립트와 시트에 ShooterOrder 로 쏘는 Walker(kShotRoom 오른쪽)를 붙여 띄우고, 빈자리에서 한 번 베어
// 상자가 처음 켜진 프레임의 자리를 reach 에 잰다. 끝나면 플레이어는 오른쪽을 보고 서 있고 베기는 끝나 있다
bool SetUpSaberCut(loomzero::World& world, ShooterOrder& order, SlashReach& reach, std::string& reason) {
    if (!LoadShooterModule(world, order, reason) || !world.LoadSprites(LoomZeroAssets(), reason) ||
        !world.LoadRoomText("test", kShotRoom, reason)) {
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || LiveMobs(world) != 1) {
        reason = "검사 배치가 틀렸다: 바닥에 서지 않았거나 잡몹이 하나가 아니다";
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    world.Step(PressAttack());
    loomzero::HitBox box;
    for (int t = 0; !world.PlayerAttackBox(box) && t < kTickLimit; ++t) {
        world.Step(Hold(0));
    }
    if (!world.PlayerAttackBox(box)) {
        reason = "빈자리에서 벤 베기의 공격 상자가 켜지지 않았다";
        return false;
    }
    reach = {box.x - player.body.x, box.y - Bottom(player.body), box.w, box.h};
    for (int t = 0; world.IsSwinging() && t < kTickLimit; ++t) {
        world.Step(Hold(0));
    }
    world.Step(Hold(0));
    if (world.IsSwinging() || player.body.facing != 1) {
        reason = "검사 배치가 틀렸다: 빈자리 베기가 끝나지 않았거나 오른쪽을 보지 않는다";
        return false;
    }
    return true;
}

// 플레이어를 서 있는 높이 그대로 옮겨 처음 켜질 상자의 가로 가운데가 x 에 오게 한다
void PlaceReachAt(loomzero::World& world, const SlashReach& reach, float x) {
    world.TeleportPlayer(x - reach.offsetX, world.PlayerState().body.y);
}

// 탄 지우기 시험에서 적 탄이 처음 줄어든 틱의 모습
struct CutContact {
    loomzero::HitBox box;                     // 그 틱 판정에 쓴 베기 상자(틱 전 PlayerAttackBox. 서서 베는 동안 몸통은 그대로다)
    int onSteps = 0;                          // 베기를 누른 틱부터 그 틱까지 상자가 켜진 채 돈 틱 수
    int hitstop = 0;                          // 그 틱 뒤 남은 히트스톱
    int hp = 0;                               // 그 틱 뒤 플레이어 체력
    int facing = 0;                           // 그 틱 뒤 플레이어가 보는 쪽
    size_t left = 0;                          // 그 틱 뒤 남은 적 탄 수
    std::vector<loomzero::Sfx> sfx;           // 그 틱에 난 효과음
    std::vector<loomzero::Shot> shots;        // 그 틱 뒤 플레이어 샷
    std::vector<loomzero::EnemyShot> before;  // 그 틱 전 적 탄(쏜 순서)
    std::vector<loomzero::HitSpark> sparks;   // 그 틱에 생긴 지움 불꽃(생긴 순서)
};

// 베기를 누르고 적 탄 수가 줄 때까지 돌린다. 한계 틱 안에 상자가 켜진 틱에 줄면 true
bool SlashUntilCut(loomzero::World& world, CutContact& out, std::string& reason) {
    const loomzero::Player& p = world.PlayerState();
    loomzero::Input input = PressAttack();
    out.onSteps = 0;
    for (int t = 0; t < kTickLimit && !world.EnemyShots().empty(); ++t) {
        loomzero::HitBox box;
        const bool on = world.PlayerAttackBox(box);
        out.onSteps += on ? 1 : 0;
        out.before = world.EnemyShots();
        const float x0 = p.body.x;
        const float y0 = p.body.y;
        out.sfx = StepSfx(world, input);
        input = Hold(0);
        if (world.EnemyShots().size() == out.before.size()) {
            continue;
        }
        if (!on) {
            reason = "상자가 꺼진 틱에 적 탄이 지워졌다";
            return false;
        }
        if (std::fabs(p.body.x - x0) > kEps || std::fabs(p.body.y - y0) > kEps) {
            reason = "검사 배치가 틀렸다: 서서 베는 동안 몸통이 움직였다";
            return false;
        }
        out.box = box;
        out.hitstop = world.HitstopTicks();
        out.hp = p.hp;
        out.facing = p.body.facing;
        out.left = world.EnemyShots().size();
        out.shots = world.Shots();
        out.sparks = NewSparks(world, loomzero::HitSparkKind::Cut);
        return true;
    }
    reason = "베기를 눌렀는데 적 탄이 지워지지 않았다";
    return false;
}

// 그 틱 전 적 탄이 모두 지워졌고 Cut 소리가 탄 수만큼 났으며, 탄마다 이번 틱 자리(옮긴 뒤)를 그 틱 상자 안으로 당긴 자리에 플레이어가 보는 쪽
// 지움 불꽃이 쏜 순서로 하나씩 있고, 히트스톱·플레이어 샷·피해가 없는지
bool CheckCut(const CutContact& c, const std::string& what, std::string& reason) {
    const size_t n = c.before.size();
    if (c.left != 0 || CountSfx(c.sfx, loomzero::Sfx::Cut) != static_cast<int>(n) || c.sparks.size() != n || c.hitstop != 0 ||
        !c.shots.empty() || c.hp != kTuning.playerMaxHp) {
        reason = what + ": 닿은 적 탄이 모두 Cut 소리·지움 불꽃과 함께 지워지지 않았거나 히트스톱·플레이어 샷·피해가 생겼다: " + SfxList(c.sfx);
        return false;
    }
    for (size_t i = 0; i < n; ++i) {
        const loomzero::EnemyShot& s = c.before[i];
        const float x = std::clamp(s.x + PerTick(s.vx), Left(c.box), Right(c.box));
        const float y = std::clamp(s.y + PerTick(s.vy), Top(c.box), Bottom(c.box));
        const loomzero::HitSpark& spark = c.sparks[i];
        if (std::fabs(spark.x - x) > kEps || std::fabs(spark.y - y) > kEps || spark.facing != c.facing) {
            reason = what + ": 지움 불꽃이 탄 가운데를 상자 안으로 당긴 자리에 플레이어가 보는 쪽으로 남지 않았다";
            return false;
        }
    }
    return true;
}

// 켜진 베기 상자에 닿은 적 탄은 그 틱에 지워진다. 탄마다 Cut 소리와 지움 불꽃(탄 가운데를 그 틱 상자 안으로 당긴 자리, 플레이어가 보는 쪽)이
// 하나씩 나고, 히트스톱도 플레이어 샷도 없으며 플레이어는 맞지 않는다. 한 틱에 여러 발이 닿으면 모두 지운다
bool RunSaberCutTest(std::string& reason) {
    // (가) 날아오는 탄 한 발. 베기를 누를 때부터 상자 자리 안에 있으므로 상자가 처음 켜진 판정에 지운다. 탄은 플레이어 쪽으로 날아오므로
    // 불꽃이 탄의 쪽이 아니라 플레이어가 보는 쪽을 따르는지 가려진다
    {
        ShooterOrder order;
        loomzero::World world;
        SlashReach reach;
        if (!SetUpSaberCut(world, order, reach, reason)) {
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        order.velocity = kCutBaitVelocity;
        FireStep(world, order);
        if (world.EnemyShots().size() != 1) {
            reason = "잡몹이 적 탄을 한 발 쏘지 않았다";
            return false;
        }
        const float startX = world.EnemyShots().front().x;
        for (int t = 0; world.EnemyShots().size() == 1 &&
                        world.EnemyShots().front().x > startX - 3.0f * static_cast<float>(kTileSize) && t < kTickLimit;
             ++t) {
            world.Step(Hold(0));
        }
        if (world.EnemyShots().size() != 1) {
            reason = "검사 배치가 틀렸다: 적 탄이 기다리는 동안 사라졌다";
            return false;
        }
        PlaceReachAt(world, reach, world.EnemyShots().front().x);
        world.Step(Hold(0));
        if (world.EnemyShots().size() != 1 || player.body.facing != 1 || world.EnemyShots().front().vx >= 0.0f ||
            !framework::CircleBoxOverlap(world.EnemyShots().front(), reach.At(player.body)) ||
            framework::CircleBoxOverlap(world.EnemyShots().front(), world.PlayerHurtBox())) {
            reason = "검사 배치가 틀렸다: 플레이어 쪽으로 오는 적 탄이 베기 상자 자리에 오지 않았거나 피격 판정에 닿는다";
            return false;
        }
        CutContact c;
        if (!SlashUntilCut(world, c, reason) || !CheckCut(c, "날아오는 탄 한 발", reason)) {
            return false;
        }
        if (c.onSteps != 1) {
            reason = "상자 자리 안에 있던 적 탄이 상자가 처음 켜진 판정에 지워지지 않았다 (" + std::to_string(c.onSteps) + " 번째)";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    // (나) 같은 틱에 쏜 정지한 탄 두 발. 가운데가 상자 먼 끝 바로 바깥(반지름의 절반)에 있어도 상자에 닿으므로 둘 다 한 틱에 지우고,
    // 불꽃은 상자 끝으로 당긴 자리에 둘 남는다. 쏜 잡몹은 상자에 걸리지 않게 쏘자마자 쓰러뜨린다
    ShooterOrder order;
    loomzero::World world;
    SlashReach reach;
    if (!SetUpSaberCut(world, order, reach, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    order.velocity = {0.0f, 0.0f};
    order.damage2 = 1;
    FireStep(world, order);
    if (world.EnemyShots().size() != 2) {
        reason = "잡몹이 같은 틱에 적 탄을 두 발 쏘지 않았다";
        return false;
    }
    world.KillMobAt(FirstLiveMob(world));
    const loomzero::EnemyShot shot = world.EnemyShots().front();
    PlaceReachAt(world, reach, shot.x - shot.radius * 0.5f - reach.w * 0.5f);
    world.Step(Hold(0));
    const loomzero::HitBox at = reach.At(player.body);
    bool placed = world.EnemyShots().size() == 2;
    for (const loomzero::EnemyShot& s : world.EnemyShots()) {
        placed = placed && s.x > Right(at) && framework::CircleBoxOverlap(s, at) && !framework::CircleBoxOverlap(s, world.PlayerHurtBox());
    }
    if (!placed) {
        reason = "검사 배치가 틀렸다: 두 탄의 가운데가 상자 먼 끝 바깥에서 상자에 닿지 않거나 피격 판정에 닿는다";
        return false;
    }
    CutContact c;
    if (!SlashUntilCut(world, c, reason) || !CheckCut(c, "같은 틱에 닿은 두 발", reason)) {
        return false;
    }
    if (c.before.size() != 2) {
        reason = "같은 틱에 상자에 닿은 적 탄 두 발을 한 틱에 모두 지우지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 상자가 꺼진 프레임에는 상자 자리의 적 탄도 지우지 않는다. 정지한 탄 A 를 처음 켜질 상자 가운데에 두면 베기 전 서 있는 동안과 베기를 누른 뒤
// 상자가 켜지기 전 프레임에는 남고, 상자가 켜진 첫 판정에 지워진다. 상자가 꺼진 뒤 남은 베기 프레임에는 상자 자리로 옮겨 둔 다른 정지한 탄 B 가 남는다
bool RunSaberCutBoxOffTest(std::string& reason) {
    ShooterOrder order;
    loomzero::World world;
    SlashReach reach;
    if (!SetUpSaberCut(world, order, reach, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    // A 를 쏘고, 잡몹을 kCutApartTiles 칸 걸린 자리에서 B 를 쏘게 한 뒤 쓰러뜨린다(잡몹이 상자에 걸리지 않게)
    order.velocity = {0.0f, 0.0f};
    FireStep(world, order);
    if (world.EnemyShots().size() != 1) {
        reason = "잡몹이 적 탄을 한 발 쏘지 않았다";
        return false;
    }
    const float firstX = world.EnemyShots().front().x;
    order.walk = kCutApartWalk;
    for (int t = 0; LiveMobs(world) == 1 && std::fabs((*world.Mobs().begin()).body.x - firstX) < kCutApartTiles * kTileSize && t < kTickLimit;
         ++t) {
        world.Step(Hold(0));
    }
    order.walk = 0.0f;
    FireStep(world, order);
    if (LiveMobs(world) != 1 || world.EnemyShots().size() != 2) {
        reason = "검사 배치가 틀렸다: 잡몹이 걸어간 자리에서 둘째 탄을 쏘지 않았다";
        return false;
    }
    world.KillMobAt(FirstLiveMob(world));
    const loomzero::EnemyShot a = world.EnemyShots()[0];
    const loomzero::EnemyShot b = world.EnemyShots()[1];
    const auto has = [&world](const loomzero::EnemyShot& s) {
        return std::any_of(world.EnemyShots().begin(), world.EnemyShots().end(), [&s](const loomzero::EnemyShot& e) {
            return std::fabs(e.x - s.x) <= kEps && std::fabs(e.y - s.y) <= kEps;
        });
    };
    PlaceReachAt(world, reach, a.x);
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
        if (!has(a) || !has(b)) {
            reason = "베기 전 서 있는데(상자가 꺼져 있다) 적 탄이 지워졌다";
            return false;
        }
    }
    const loomzero::HitBox at = reach.At(player.body);
    const loomzero::HitBox hurt = world.PlayerHurtBox();
    if (!framework::CircleBoxOverlap(a, at) || framework::CircleBoxOverlap(b, at) || framework::CircleBoxOverlap(a, hurt) ||
        framework::CircleBoxOverlap(b, hurt)) {
        reason = "검사 배치가 틀렸다: A 만 상자 자리에 있지 않거나 탄이 피격 판정에 닿는다";
        return false;
    }
    // 베기를 누른다. 상자가 켜지기 전 프레임에는 A 가 남고 상자가 켜진 첫 판정에 지워진다
    loomzero::Input input = PressAttack();
    int windup = 0;
    int onSteps = 0;
    for (int t = 0; t < kTickLimit && has(a); ++t) {
        loomzero::HitBox box;
        const bool on = world.PlayerAttackBox(box);
        onSteps += on ? 1 : 0;
        world.Step(input);
        input = Hold(0);
        if (!has(b)) {
            reason = "상자에 닿지 않은 적 탄 B 가 지워졌다";
            return false;
        }
        if (!has(a) && (!on || onSteps != 1)) {
            reason = "상자 자리의 적 탄이 상자가 켜진 첫 판정이 아닌 틱에 지워졌다 (상자 " + std::string(on ? "켜짐" : "꺼짐") + ", 켜진 틱 " +
                     std::to_string(onSteps) + ")";
            return false;
        }
        windup += has(a) && !on && world.IsSwinging() ? 1 : 0;
    }
    if (has(a)) {
        reason = "상자가 켜졌는데 상자 자리의 적 탄을 지우지 않았다";
        return false;
    }
    if (windup == 0) {
        reason = "검사 배치가 틀렸다: 베기 첫 판정부터 상자가 켜져 있어 꺼진 프레임을 보지 못했다";
        return false;
    }
    // 상자가 꺼질 때까지 마저 돌리고, 꺼진 뒤 남은 베기 프레임 동안 B 를 상자 자리에 둔다
    loomzero::HitBox box;
    for (int t = 0; world.PlayerAttackBox(box) && t < kTickLimit; ++t) {
        world.Step(Hold(0));
        if (!has(b)) {
            reason = "상자에 닿지 않은 적 탄 B 가 지워졌다";
            return false;
        }
    }
    if (!world.IsSwinging()) {
        reason = "검사 배치가 틀렸다: 상자가 꺼진 뒤 남은 베기 프레임이 없다";
        return false;
    }
    PlaceReachAt(world, reach, b.x);
    if (!framework::CircleBoxOverlap(b, reach.At(player.body)) || framework::CircleBoxOverlap(b, world.PlayerHurtBox())) {
        reason = "검사 배치가 틀렸다: B 를 상자 자리에 두지 못했거나 피격 판정에 닿는다";
        return false;
    }
    int recovery = 0;
    for (int t = 0; world.IsSwinging() && t < kTickLimit; ++t) {
        if (world.PlayerAttackBox(box)) {
            reason = "검사 배치가 틀렸다: 꺼진 상자가 같은 베기에서 다시 켜졌다";
            return false;
        }
        world.Step(Hold(0));
        ++recovery;
        if (!has(b)) {
            reason = "상자가 꺼진 베기 프레임에 상자 자리의 적 탄이 지워졌다";
            return false;
        }
    }
    if (recovery == 0 || world.IsSwinging()) {
        reason = "검사 배치가 틀렸다: 상자가 꺼진 뒤 베기가 끝나지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// --- 못 베는 적 탄(ShotKind::Hard) ---

// Hard 탄 시험에서 한 틱 돌린 모습. 그 틱 전 베기 상자·적 탄과 그 틱에 난 효과음·불꽃, 그 틱 뒤 상태를 남긴다
struct ClangStep {
    loomzero::HitBox box;                          // 그 틱 판정에 쓴 베기 상자(틱 전 PlayerAttackBox)
    bool on = false;                               // 그 틱 판정에 베기 상자가 켜져 있었는지
    int hitstop = 0;                               // 그 틱 뒤 남은 히트스톱
    int hp = 0;                                    // 그 틱 뒤 플레이어 체력
    int facing = 0;                                // 그 틱 뒤 플레이어가 보는 쪽
    std::vector<loomzero::Sfx> sfx;                // 그 틱에 난 효과음
    std::vector<loomzero::Shot> shots;             // 그 틱 뒤 플레이어 샷
    std::vector<loomzero::EnemyShot> before;       // 그 틱 전 적 탄(쏜 순서)
    std::vector<loomzero::EnemyShot> after;        // 그 틱 뒤 적 탄(남은 순서)
    std::vector<loomzero::HitSpark> cutSparks;     // 그 틱에 생긴 지움 불꽃(생긴 순서)
    std::vector<loomzero::HitSpark> deflectSparks; // 그 틱에 생긴 튕김 불꽃(생긴 순서)
};

ClangStep StepClang(loomzero::World& world, const loomzero::Input& input) {
    ClangStep s;
    s.on = world.PlayerAttackBox(s.box);
    s.before = world.EnemyShots();
    s.sfx = StepSfx(world, input);
    const loomzero::Player& p = world.PlayerState();
    s.hitstop = world.HitstopTicks();
    s.hp = p.hp;
    s.facing = p.body.facing;
    s.shots = world.Shots();
    s.after = world.EnemyShots();
    s.cutSparks = NewSparks(world, loomzero::HitSparkKind::Cut);
    s.deflectSparks = NewSparks(world, loomzero::HitSparkKind::Deflect);
    return s;
}

// 그 틱에 적 탄이 줄지 않았고 지움·튕김 불꽃도 Cut·Deflect 소리도 나지 않았는지
bool QuietClang(const ClangStep& s) {
    return s.after.size() == s.before.size() && s.cutSparks.empty() && s.deflectSparks.empty() &&
           CountSfx(s.sfx, loomzero::Sfx::Cut) == 0 && CountSfx(s.sfx, loomzero::Sfx::Deflect) == 0;
}

// 베기를 누르고 상자가 처음 켜진 판정의 틱까지 돌려 그 틱 모습을 out 에 남긴다. 상자가 켜지기 전 틱에는 적 탄이 그대로여야 하고,
// 서서 베는 동안 몸통은 움직이지 않아야 한다
bool SlashUntilBoxOn(loomzero::World& world, ClangStep& out, std::string& reason) {
    const loomzero::Player& p = world.PlayerState();
    loomzero::Input input = PressAttack();
    for (int t = 0; t < kTickLimit; ++t) {
        const float x0 = p.body.x;
        const float y0 = p.body.y;
        ClangStep s = StepClang(world, input);
        input = Hold(0);
        if (std::fabs(p.body.x - x0) > kEps || std::fabs(p.body.y - y0) > kEps) {
            reason = "검사 배치가 틀렸다: 서서 베는 동안 몸통이 움직였다";
            return false;
        }
        if (s.on) {
            out = std::move(s);
            return true;
        }
        if (!QuietClang(s)) {
            reason = "베기 상자가 꺼진 틱에 적 탄이 지워지거나 불꽃·Cut·Deflect 소리가 났다: " + SfxList(s.sfx);
            return false;
        }
    }
    reason = "베기를 눌렀는데 공격 상자가 켜지지 않았다";
    return false;
}

// 베기가 끝날 때까지 돌리며 틱마다 적 탄이 줄지 않고 불꽃·Cut·Deflect 소리가 나지 않는지 본다. 상자가 켜진 판정에 남은 탄이 상자에 닿은
// 수를 touches 에 더한다(그 판정은 탄을 옮긴 뒤에 하므로 틱 뒤 자리로 잰다)
bool SlashRestQuiet(loomzero::World& world, int& touches, const std::string& what, std::string& reason) {
    for (int t = 0; world.IsSwinging() && t < kTickLimit; ++t) {
        const int hp = world.PlayerState().hp;
        const ClangStep s = StepClang(world, Hold(0));
        if (s.hp != hp) {
            reason = what + ": 검사 배치가 틀렸다: 베는 동안 플레이어가 맞았다";
            return false;
        }
        if (!QuietClang(s)) {
            reason = what + ": 이미 튕김 불꽃을 낸 Hard 탄에 베기 상자가 다시 닿았는데 탄이 지워지거나 불꽃·소리가 또 났다: " + SfxList(s.sfx);
            return false;
        }
        for (const loomzero::EnemyShot& shot : s.after) {
            touches += s.on && framework::CircleBoxOverlap(shot, s.box) ? 1 : 0;
        }
    }
    if (world.IsSwinging()) {
        reason = "검사 배치가 틀렸다: 베기가 끝나지 않았다";
        return false;
    }
    return true;
}

// 같은 탄인지(쏜 뒤 바뀌지 않는 종류·피해와 자리로 가린다)
bool SameEnemyShot(const loomzero::EnemyShot& a, const loomzero::EnemyShot& b) {
    return a.kind == b.kind && a.damage == b.damage && std::fabs(a.x - b.x) <= kEps && std::fabs(a.y - b.y) <= kEps;
}

// Hard 탄 시험의 탄 피해. 맞았을 때 체력이 탄 피해만큼 주는지 1 과 가려지게 고른 자리 잡기 값이다
constexpr int kHardShotDamage = 2;

// 켜진 베기 상자에 닿은 Hard 탄은 지워지지 않는다. 처음 닿은 판정에만 Deflect 소리와 튕김 불꽃(탄 가운데를 상자 안으로 당긴 자리, 플레이어가
// 보는 쪽)이 한 번 나고 Cut 은 없다. 같은 베기에서 계속 겹쳐도, 다음 베기에 다시 닿아도 더 나지 않으며, 탄은 그대로 날아가 플레이어를 맞힌다
bool RunSaberCutHardTest(std::string& reason) {
    ShooterOrder order;
    loomzero::World world;
    SlashReach reach;
    if (!SetUpSaberCut(world, order, reach, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    order.velocity = kCutBaitVelocity;
    order.damage = kHardShotDamage;
    order.kind = static_cast<int64_t>(loomzero::ShotKind::Hard);
    FireStep(world, order);
    if (world.EnemyShots().size() != 1 || world.EnemyShots().front().kind != loomzero::ShotKind::Hard) {
        reason = "잡몹이 Hard 탄을 한 발 쏘지 않았다";
        return false;
    }
    // 플레이어 쪽으로 날아오는 탄의 가운데를 처음 켜질 상자 먼 끝 바로 안(반지름의 절반)에 둔다. 베기가 끝날 때까지 상자 안을 지나며
    // 피격 판정에는 닿지 않게 하는 배치다
    const float startX = world.EnemyShots().front().x;
    for (int t = 0; world.EnemyShots().size() == 1 && world.EnemyShots().front().x > startX - 3.0f * static_cast<float>(kTileSize) &&
                    t < kTickLimit;
         ++t) {
        world.Step(Hold(0));
    }
    // 쏜 잡몹은 베기에 걸려 히트스톱을 내지 않게 쓰러뜨린다
    world.KillMobAt(FirstLiveMob(world));
    const auto placeAtShot = [&]() {
        if (world.EnemyShots().size() != 1) {
            return false;
        }
        const loomzero::EnemyShot& shot = world.EnemyShots().front();
        PlaceReachAt(world, reach, shot.x + shot.radius * 0.5f - reach.w * 0.5f);
        world.Step(Hold(0));
        return world.EnemyShots().size() == 1 && player.body.facing == 1 && world.EnemyShots().front().vx < 0.0f &&
               framework::CircleBoxOverlap(world.EnemyShots().front(), reach.At(player.body)) &&
               !framework::CircleBoxOverlap(world.EnemyShots().front(), world.PlayerHurtBox());
    };
    if (!placeAtShot()) {
        reason = "검사 배치가 틀렸다: 플레이어 쪽으로 오는 Hard 탄이 베기 상자 자리에 오지 않았거나 피격 판정에 닿는다";
        return false;
    }
    // 첫 베기: 상자가 처음 켜진 판정에 튕김 불꽃과 Deflect 가 한 번만 나고 탄은 남는다
    ClangStep first;
    if (!SlashUntilBoxOn(world, first, reason)) {
        return false;
    }
    if (first.after.size() != 1 || first.after[0].kind != loomzero::ShotKind::Hard) {
        reason = "켜진 베기 상자에 닿은 Hard 탄이 지워졌다";
        return false;
    }
    const loomzero::EnemyShot& hit = first.after[0];
    if (!framework::CircleBoxOverlap(hit, first.box)) {
        reason = "검사 배치가 틀렸다: 상자가 처음 켜진 판정에 Hard 탄이 상자에 닿지 않았다";
        return false;
    }
    if (CountSfx(first.sfx, loomzero::Sfx::Deflect) != 1 || CountSfx(first.sfx, loomzero::Sfx::Cut) != 0 || !first.cutSparks.empty() ||
        first.deflectSparks.size() != 1 || first.hitstop != 0 || !first.shots.empty() || first.hp != kTuning.playerMaxHp) {
        reason = "Hard 탄이 베기 상자에 처음 닿은 틱에 Deflect 소리와 튕김 불꽃만 한 번 나지 않았거나 히트스톱·플레이어 샷·피해가 생겼다: " +
                 SfxList(first.sfx) + " (튕김 불꽃 " + std::to_string(first.deflectSparks.size()) + ", 지움 불꽃 " +
                 std::to_string(first.cutSparks.size()) + ")";
        return false;
    }
    if (first.facing != 1 || !SparkAt(first.deflectSparks[0], first.box, hit.x, hit.y, first.facing)) {
        reason = "튕김 불꽃이 탄 가운데를 상자 안으로 당긴 자리에 플레이어가 보는 쪽으로 남지 않았다";
        return false;
    }
    // 같은 베기의 남은 판정: 계속 겹쳐도 더 나지 않는다
    int touches = 0;
    if (!SlashRestQuiet(world, touches, "첫 베기의 남은 판정", reason)) {
        return false;
    }
    if (touches == 0) {
        reason = "검사 배치가 틀렸다: 첫 판정 뒤 켜진 베기 상자가 Hard 탄에 다시 닿은 판정이 없다";
        return false;
    }
    // 다음 베기: 다시 상자 자리에 맞춰 베어도 불꽃·소리가 없고 탄은 남는다
    if (!placeAtShot()) {
        reason = "검사 배치가 틀렸다: 다음 베기 전에 Hard 탄을 베기 상자 자리에 다시 두지 못했다";
        return false;
    }
    ClangStep second;
    if (!SlashUntilBoxOn(world, second, reason)) {
        return false;
    }
    if (second.after.size() != 1 || !framework::CircleBoxOverlap(second.after[0], second.box)) {
        reason = "검사 배치가 틀렸다: 다음 베기의 첫 판정에 Hard 탄이 남아 상자에 닿지 않았다";
        return false;
    }
    if (!QuietClang(second)) {
        reason = "이미 튕김 불꽃을 낸 Hard 탄이 다음 베기에 닿자 불꽃·소리가 또 났다: " + SfxList(second.sfx);
        return false;
    }
    if (!SlashRestQuiet(world, touches, "다음 베기의 남은 판정", reason)) {
        return false;
    }
    // 탄은 계속 날아가 플레이어를 맞히고, 체력은 탄 피해만큼 준다
    const int damage = world.EnemyShots().front().damage;
    for (int t = 0; t < kTickLimit && !world.EnemyShots().empty() && player.hp == kTuning.playerMaxHp; ++t) {
        world.Step(Hold(0));
    }
    if (damage != kHardShotDamage || player.hp != kTuning.playerMaxHp - damage || !world.EnemyShots().empty()) {
        reason = "베기에 튕긴 Hard 탄이 날아가 플레이어를 탄 피해만큼 맞히지 않았다 (체력 " + std::to_string(player.hp) + ", 남은 적 탄 " +
                 std::to_string(world.EnemyShots().size()) + ")";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 같은 틱에 Normal 과 Hard 가 함께 베기 상자에 닿으면 Normal 만 지우고 남은 Hard 는 쏜 순서 그대로다. 탄마다 Cut·지움 불꽃이나
// Deflect·튕김 불꽃이 쏜 순서로 하나씩 나고, 불꽃은 탄 가운데를 상자 안으로 당긴 자리에 남는다. 다음 베기에 다시 닿아도 Hard 는 더 나지 않는다.
// 탄 셋은 피해로 가리고, 지운 탄의 앞뒤에 남는 순서(Hard·Normal·Hard)와 지운 탄 자리를 뒤에서 메우면 뒤집히는 순서(Normal·Hard·Hard)를 둘 다 본다
bool RunSaberCutMixedTest(std::string& reason) {
    using loomzero::ShotKind;
    const std::vector<std::vector<ShotKind>> patterns{{ShotKind::Hard, ShotKind::Normal, ShotKind::Hard},
                                                      {ShotKind::Normal, ShotKind::Hard, ShotKind::Hard}};
    for (const std::vector<ShotKind>& kinds : patterns) {
        std::string what;
        for (const ShotKind k : kinds) {
            what += std::string(what.empty() ? "" : "·") + loomzero::ShotKindName(k);
        }
        ShooterOrder order;
        loomzero::World world;
        SlashReach reach;
        if (!SetUpSaberCut(world, order, reach, reason)) {
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        // 정지한 탄 셋을 같은 틱에 쏘고, 쏜 잡몹은 상자에 걸리지 않게 쓰러뜨린다
        order.velocity = {0.0f, 0.0f};
        order.damage = 1;
        order.damage2 = 2;
        order.damage3 = 3;
        order.kind = static_cast<int64_t>(kinds[0]);
        order.kind2 = static_cast<int64_t>(kinds[1]);
        order.kind3 = static_cast<int64_t>(kinds[2]);
        FireStep(world, order);
        const std::vector<loomzero::EnemyShot> fired = world.EnemyShots();
        bool firedOk = fired.size() == kinds.size();
        for (size_t i = 0; firedOk && i < fired.size(); ++i) {
            firedOk = fired[i].kind == kinds[i] && fired[i].damage == static_cast<int>(i) + 1;
        }
        if (!firedOk) {
            reason = what + ": 잡몹이 같은 틱에 고른 종류의 탄 셋을 쏜 순서대로 내지 않았다";
            return false;
        }
        world.KillMobAt(FirstLiveMob(world));
        // 가운데가 상자 먼 끝 바로 바깥(반지름의 절반)에 오게 두어 불꽃이 상자 끝으로 당겨지는지 가린다
        const loomzero::EnemyShot& shot = fired.front();
        PlaceReachAt(world, reach, shot.x - shot.radius * 0.5f - reach.w * 0.5f);
        world.Step(Hold(0));
        const loomzero::HitBox at = reach.At(player.body);
        bool placed = world.EnemyShots().size() == kinds.size();
        for (const loomzero::EnemyShot& s : world.EnemyShots()) {
            placed = placed && s.x > Right(at) && framework::CircleBoxOverlap(s, at) && !framework::CircleBoxOverlap(s, world.PlayerHurtBox());
        }
        if (!placed) {
            reason = what + ": 검사 배치가 틀렸다: 탄의 가운데가 상자 먼 끝 바깥에서 상자에 닿지 않거나 피격 판정에 닿는다";
            return false;
        }
        ClangStep first;
        if (!SlashUntilBoxOn(world, first, reason)) {
            return false;
        }
        std::vector<loomzero::EnemyShot> hard;
        std::vector<loomzero::EnemyShot> normal;
        for (const loomzero::EnemyShot& s : first.before) {
            (s.kind == ShotKind::Hard ? hard : normal).push_back(s);
        }
        bool kept = first.after.size() == hard.size();
        for (size_t i = 0; kept && i < hard.size(); ++i) {
            kept = SameEnemyShot(first.after[i], hard[i]);
        }
        if (!kept) {
            std::string left;
            for (const loomzero::EnemyShot& s : first.after) {
                left += std::string(left.empty() ? "" : ", ") + loomzero::ShotKindName(s.kind) + "(피해 " + std::to_string(s.damage) + ")";
            }
            reason = what + ": 같은 틱에 상자에 닿은 탄 가운데 Normal 만 지워지고 Hard 가 쏜 순서대로 남지 않았다 (남은 탄: " + left + ")";
            return false;
        }
        if (CountSfx(first.sfx, loomzero::Sfx::Cut) != static_cast<int>(normal.size()) ||
            CountSfx(first.sfx, loomzero::Sfx::Deflect) != static_cast<int>(hard.size()) || first.cutSparks.size() != normal.size() ||
            first.deflectSparks.size() != hard.size() || first.hitstop != 0 || !first.shots.empty() || first.hp != kTuning.playerMaxHp) {
            reason = what + ": 탄마다 Cut 소리·지움 불꽃이나 Deflect 소리·튕김 불꽃이 하나씩 나지 않았거나 히트스톱·플레이어 샷·피해가 생겼다: " +
                     SfxList(first.sfx);
            return false;
        }
        // 정지한 탄이라 판정 때 자리는 쏜 자리 그대로다
        for (size_t i = 0; i < normal.size(); ++i) {
            if (!SparkAt(first.cutSparks[i], first.box, normal[i].x, normal[i].y, first.facing)) {
                reason = what + ": 지움 불꽃이 탄 가운데를 상자 안으로 당긴 자리에 플레이어가 보는 쪽으로 남지 않았다";
                return false;
            }
        }
        for (size_t i = 0; i < hard.size(); ++i) {
            if (!SparkAt(first.deflectSparks[i], first.box, hard[i].x, hard[i].y, first.facing)) {
                reason = what + ": 튕김 불꽃이 탄 가운데를 상자 안으로 당긴 자리에 플레이어가 보는 쪽으로 남지 않았다";
                return false;
            }
        }
        int touches = 0;
        if (!SlashRestQuiet(world, touches, what + " 첫 베기의 남은 판정", reason)) {
            return false;
        }
        // 다음 베기: 남은 Hard 둘의 가운데를 처음 켜질 상자 먼 끝 바로 안(반지름의 절반)에 다시 두고 벤다. 처음 켜진 상자에 다시 닿아도
        // 불꽃·소리가 없고 순서도 그대로다
        if (world.EnemyShots().size() != hard.size()) {
            reason = what + ": 검사 배치가 틀렸다: 첫 베기 뒤 남은 Hard 탄 수가 다르다";
            return false;
        }
        const float restX = world.EnemyShots().front().x + world.EnemyShots().front().radius * 0.5f;
        PlaceReachAt(world, reach, restX - reach.w * 0.5f);
        world.Step(Hold(0));
        bool replaced = world.EnemyShots().size() == hard.size() && player.body.facing == 1;
        for (const loomzero::EnemyShot& s : world.EnemyShots()) {
            replaced = replaced && framework::CircleBoxOverlap(s, reach.At(player.body)) &&
                       !framework::CircleBoxOverlap(s, world.PlayerHurtBox());
        }
        if (!replaced) {
            reason = what + ": 검사 배치가 틀렸다: 다음 베기 전에 남은 Hard 탄을 베기 상자 자리에 다시 두지 못했거나 피격 판정에 닿는다";
            return false;
        }
        ClangStep second;
        if (!SlashUntilBoxOn(world, second, reason)) {
            return false;
        }
        bool touching = second.after.size() == hard.size();
        for (const loomzero::EnemyShot& s : second.after) {
            touching = touching && framework::CircleBoxOverlap(s, second.box);
        }
        if (!touching) {
            reason = what + ": 검사 배치가 틀렸다: 다음 베기의 첫 판정에 남은 Hard 탄이 상자에 닿지 않았다";
            return false;
        }
        if (!QuietClang(second)) {
            reason = what + ": 이미 튕김 불꽃을 낸 Hard 탄이 다음 베기에 닿자 불꽃·소리가 또 났다: " + SfxList(second.sfx);
            return false;
        }
        if (!SlashRestQuiet(world, touches, what + " 다음 베기의 남은 판정", reason)) {
            return false;
        }
        kept = world.EnemyShots().size() == hard.size();
        for (size_t i = 0; kept && i < hard.size(); ++i) {
            kept = SameEnemyShot(world.EnemyShots()[i], hard[i]);
        }
        if (!kept) {
            reason = what + ": 다음 베기 뒤 남은 Hard 탄이 쏜 순서 그대로가 아니다";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    return true;
}

// 잡몹을 띄우자마자 enum 리터럴로 종류를 골라 Hard·Normal 탄을 차례로 쏘는 Walker. 탄은 피해(1, 2)로 가린다
constexpr std::string_view kKindLiteralWalkerScript = R"(
script Walker
{
    initial state Idle
    {
        enter
        {
            SetHp(100000);
            Shoot(vec2(-60.0, 0.0), 1, ShotKind.Hard);
            Shoot(vec2(-60.0, 0.0), 2, ShotKind.Normal);
        }
    }
}
)";

// 스크립트 Shoot 의 kind 가 EnemyShot::kind 로 들어가고 ShotKind 멤버 값이 아닌 정수(음수·멤버 수 이상)는 Normal 이 된다. enum 리터럴
// ShotKind.Hard·Normal 도 그 종류로 들어간다. 실제 Dummy 스크립트는 연습 설정 dummyShotKind 대로 쏜다(곧은 탄은 Shoot 으로, 조준·부채꼴은
// FireSpread 로 넘긴다)
bool RunShotKindTest(std::string& reason) {
    using loomzero::ShotKind;
    // (가) 호스트에서 넘긴 정수 kind
    {
        ShooterOrder order;
        loomzero::World world;
        if (!MakeShooterWorld(world, order, kShotRoom, reason)) {
            return false;
        }
        struct Case {
            int64_t kind;
            ShotKind expect;
        };
        const std::vector<Case> cases{{static_cast<int64_t>(ShotKind::Normal), ShotKind::Normal},
                                      {static_cast<int64_t>(ShotKind::Hard), ShotKind::Hard},
                                      {-1, ShotKind::Normal},
                                      {INT64_MIN, ShotKind::Normal},
                                      {loomzero::kShotKindCount, ShotKind::Normal},
                                      {INT64_MAX, ShotKind::Normal}};
        for (const Case& c : cases) {
            const size_t before = world.EnemyShots().size();
            order.kind = c.kind;
            FireStep(world, order);
            if (world.EnemyShots().size() != before + 1) {
                reason = "검사 배치가 틀렸다: kind " + std::to_string(c.kind) + " 로 쏜 탄이 한 발 생기지 않았다";
                return false;
            }
            if (world.EnemyShots().back().kind != c.expect) {
                reason = "Shoot 에 kind " + std::to_string(c.kind) + " 를 넘긴 탄이 " + loomzero::ShotKindName(c.expect) + " 가 아니다";
                return false;
            }
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    // (나) enum 리터럴
    {
        loomzero::World world;
        if (!MakeSlashWorld(world, kShotRoom, reason, kKindLiteralWalkerScript)) {
            return false;
        }
        for (int t = 0; t < kTickLimit && world.EnemyShots().empty(); ++t) {
            world.Step(Hold(0));
        }
        const std::vector<loomzero::EnemyShot>& shots = world.EnemyShots();
        if (shots.size() != 2 || shots[0].damage != 1 || shots[1].damage != 2) {
            reason = "검사 배치가 틀렸다: 잡몹이 띄워지자마자 탄 두 발을 쏜 순서대로 내지 않았다";
            return false;
        }
        if (shots[0].kind != ShotKind::Hard || shots[1].kind != ShotKind::Normal) {
            reason = "Shoot 에 enum 리터럴 ShotKind.Hard·ShotKind.Normal 을 넘긴 탄의 종류가 그와 다르다";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    // (다) 실제 Dummy 스크립트. 발사 방식마다 연습 설정 dummyShotKind 를 바꿔 가며 쏜 탄이 모두 그 종류인지 본다
    constexpr int kInterval = 12;
    for (const DummyFire mode : {DummyFire::Straight, DummyFire::Aimed, DummyFire::Spread}) {
        for (const ShotKind kind : {ShotKind::Hard, ShotKind::Normal}) {
            loomzero::World world;
            if (!MakeDummyWorld(world, mode, kInterval, reason)) {
                return false;
            }
            world.MutablePractice().dummyShotKind = kind;
            std::vector<FireEvent> events;
            CollectFires(world, kInterval * 2, events);
            const std::string what = std::string(loomzero::DummyFireName(mode)) + "·" + loomzero::ShotKindName(kind);
            if (events.empty()) {
                reason = what + ": 검사 배치가 틀렸다: 표적이 쏘지 않았다";
                return false;
            }
            for (const FireEvent& event : events) {
                for (const loomzero::EnemyShot& shot : event.shots) {
                    if (shot.kind != kind) {
                        reason = what + ": 표적이 연습 설정의 탄 종류와 다른 " + loomzero::ShotKindName(shot.kind) + " 탄을 쐈다";
                        return false;
                    }
                }
            }
            if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
                return false;
            }
        }
    }
    return true;
}

// 회피 창 안에 적 탄이 피격 판정에 겹치면 맞지 않고 저스트 대시에 성공한다. 그 틱에 창이 닫히고 Dodge 소리와 justDashInvulnTicks 성공 무적,
// justDashHitstopTicks 히트스톱, dodgeGhostTicks 잔상(그 틱 몸통과 지난 틱 끝 프레임)이 걸린다. 탄은 지워지지 않고 히트스톱 동안 멈췄다가
// 맞히지 않고 플레이어 뒤로 지나간다
bool RunJustDashShotTest(std::string& reason) {
    using loomzero::Sfx;
    // 성공 값이 다른 튜닝 값(피격 무적·피격 히트스톱 등)과 우연히 같아도 가려내도록 파일 값에서 비튼다
    TuningGuard guard;
    loomzero::MutableTuning().justDashInvulnTicks = loomzero::LoadedTuning().justDashInvulnTicks + 1;
    loomzero::MutableTuning().justDashHitstopTicks = loomzero::LoadedTuning().justDashHitstopTicks + 1;
    loomzero::MutableTuning().dodgeGhostTicks = loomzero::LoadedTuning().dodgeGhostTicks + 1;
    ShooterOrder order;
    loomzero::World world;
    if (!SetUpJustDash(world, order, 0, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    order.velocity = kDodgeShotVelocity;
    order.damage = 1;
    FireStep(world, order);
    if (world.EnemyShots().size() != 1) {
        reason = "잡몹이 적 탄을 한 발 쏘지 않았다";
        return false;
    }
    const loomzero::EnemyShot fired = world.EnemyShots().front();
    PlaceHurtBoxLeftOf(world, fired.x - fired.radius, DodgeApproachGap());
    DodgeContact c;
    if (!DashUntilContact(world, c, reason)) {
        return false;
    }
    if (c.hp != kTuning.playerMaxHp || CountSfx(c.sfx, Sfx::Dodge) != 1 || CountSfx(c.sfx, Sfx::PlayerHurt) != 0 ||
        c.judgement > kTuning.justDashWindowTicks) {
        reason = "회피 창 안에 겹친 적 탄에 맞지 않고 Dodge 소리와 함께 성공하지 않았다 (판정 " + std::to_string(c.judgement) + "): " +
                 SfxList(c.sfx);
        return false;
    }
    if (player.dodgeTicks != 0 || player.dodgeInvulnTicks != kTuning.justDashInvulnTicks || player.invulnTicks != 0 ||
        world.HitstopTicks() != kTuning.justDashHitstopTicks) {
        reason = "성공한 틱에 창이 닫히고 justDashInvulnTicks 성공 무적과 justDashHitstopTicks 히트스톱만 걸리지 않았다";
        return false;
    }
    const loomzero::DodgeGhost& ghost = world.Ghost();
    if (ghost.ticks != kTuning.dodgeGhostTicks || !SameBody(ghost.body, player.body) || ghost.frame < 0 || ghost.frame != c.frameBefore) {
        reason = "성공한 자리에 그 틱 몸통과 지난 틱 끝 프레임으로 dodgeGhostTicks 잔상이 남지 않았다";
        return false;
    }
    if (world.EnemyShots().size() != 1) {
        reason = "성공한 틱에 겹친 적 탄이 지워졌다";
        return false;
    }
    // 히트스톱 동안은 탄·플레이어·성공 무적 판정 수·잔상이 모두 멈춰 있다
    const loomzero::EnemyShot frozen = world.EnemyShots().front();
    const loomzero::Body body = player.body;
    for (int i = 0; i < kTuning.justDashHitstopTicks; ++i) {
        world.Step(Hold(0));
        if (world.EnemyShots().size() != 1 || world.EnemyShots().front().x != frozen.x || !SameBody(player.body, body) ||
            player.dodgeInvulnTicks != kTuning.justDashInvulnTicks || world.Ghost().ticks != kTuning.dodgeGhostTicks) {
            reason = "성공 히트스톱 동안 적 탄·플레이어·성공 무적·잔상이 멈춰 있지 않았다";
            return false;
        }
    }
    // 히트스톱이 끝나면 대시가 이어지고 탄은 맞히지 않고 플레이어 뒤로 지나간다
    const auto behind = [&world] {
        const loomzero::EnemyShot& s = world.EnemyShots().front();
        return s.x + s.radius < Left(world.PlayerHurtBox());
    };
    for (int t = 0; t < kTickLimit && world.EnemyShots().size() == 1 && !behind(); ++t) {
        world.Step(Hold(0));
        if (player.hp != kTuning.playerMaxHp) {
            reason = "성공한 뒤 지나가는 적 탄에 맞았다";
            return false;
        }
    }
    if (world.EnemyShots().size() != 1 || !behind()) {
        reason = "성공한 뒤 적 탄이 사라지지 않은 채 플레이어 뒤로 지나가지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 회피 창은 Dash 를 부른 틱의 판정부터 justDashWindowTicks 번이다. 서 있는 접촉 피해 잡몹 쪽으로 대시하는 배치를 저스트 대시 없이 돌려
// 처음 겹치는 판정 k 를 재고, 같은 배치를 창 길이만 바꿔 다시 돌린다. 창이 k 이면 그 판정(창의 마지막)에 성공하고, k - 1 이면 창이 지난
// 뒤라 아직 대시 중이어도 보통대로 맞는다
bool RunJustDashWindowTest(std::string& reason) {
    using loomzero::Sfx;
    TuningGuard guard;
    // 창 길이를 바꿔도 배치는 같아야 하므로 거리는 기본 창으로 한 번만 잰다
    const float gap = DodgeApproachGap();
    const auto run = [&reason, gap](bool justDash, DodgeContact& c) {
        ShooterOrder order;
        loomzero::World world;
        if (!SetUpJustDash(world, order, 1, reason)) {
            return false;
        }
        loomzero::MutableTuning().justDash = justDash;
        PlaceHurtBoxLeftOf(world, Left((*world.Mobs().begin()).body), gap);
        return DashUntilContact(world, c, reason) && NoRuntimeErrors(world.RuntimeErrors(), reason);
    };
    DodgeContact probe;
    if (!run(false, probe)) {
        return false;
    }
    if (probe.hp >= kTuning.playerMaxHp) {
        reason = "저스트 대시를 껐는데 대시 중에 겹친 잡몹에 맞지 않았다: " + SfxList(probe.sfx);
        return false;
    }
    // 창을 k - 1 로 줄여도 한 판정은 남고, 그 판정 뒤에도 대시가 이어져야 창이 지나서 맞은 것이다
    if (probe.judgement < 2 || probe.dashBefore < 2) {
        reason = "검사 배치가 틀렸다: 대시 둘째 판정 뒤, 대시가 끝나기 전에 잡몹에 처음 겹치지 않았다 (판정 " +
                 std::to_string(probe.judgement) + ")";
        return false;
    }
    loomzero::MutableTuning().justDashWindowTicks = probe.judgement;
    DodgeContact last;
    if (!run(true, last)) {
        return false;
    }
    if (last.judgement != probe.judgement || last.hp != kTuning.playerMaxHp || CountSfx(last.sfx, Sfx::Dodge) != 1) {
        reason = "창의 마지막 판정에 처음 겹친 잡몹에 맞지 않고 성공하지 않았다 (판정 " + std::to_string(last.judgement) + "): " +
                 SfxList(last.sfx);
        return false;
    }
    loomzero::MutableTuning().justDashWindowTicks = probe.judgement - 1;
    DodgeContact late;
    if (!run(true, late)) {
        return false;
    }
    if (late.judgement != probe.judgement || late.hp != probe.hp || CountSfx(late.sfx, Sfx::Dodge) != 0 ||
        CountSfx(late.sfx, Sfx::PlayerHurt) != 1) {
        reason = "창이 지난 뒤(아직 대시 중) 처음 겹친 잡몹에 보통대로 맞지 않았다 (판정 " + std::to_string(late.judgement) + "): " +
                 SfxList(late.sfx);
        return false;
    }
    return true;
}

// 접촉 피해 잡몹 몸통도 회피 창 안에 겹치면 맞지 않고 성공하며, 대시는 이어져 잡몹을 지나간다. 성공 무적은 히트스톱 틱을 빼고
// justDashInvulnTicks 번의 판정이라, 겹친 채 두면 그다음 판정에 접촉 피해를 받는다
bool RunJustDashMobTest(std::string& reason) {
    using loomzero::Sfx;
    // (가) 성공한 대시가 잡몹을 지나간다
    {
        ShooterOrder order;
        loomzero::World world;
        if (!SetUpJustDash(world, order, 1, reason)) {
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        PlaceHurtBoxLeftOf(world, Left((*world.Mobs().begin()).body), DodgeApproachGap());
        DodgeContact c;
        if (!DashUntilContact(world, c, reason)) {
            return false;
        }
        if (c.hp != kTuning.playerMaxHp || CountSfx(c.sfx, Sfx::Dodge) != 1 || c.judgement > kTuning.justDashWindowTicks ||
            player.dodgeInvulnTicks != kTuning.justDashInvulnTicks || world.HitstopTicks() != kTuning.justDashHitstopTicks) {
            reason = "회피 창 안에 겹친 잡몹 몸통에 맞지 않고 성공하지 않았다 (판정 " + std::to_string(c.judgement) + "): " + SfxList(c.sfx);
            return false;
        }
        for (int t = 0; t < kTickLimit && (world.HitstopTicks() > 0 || player.dashTicks > 0 || player.dodgeInvulnTicks > 0); ++t) {
            world.Step(Hold(0));
        }
        world.Step(Hold(0));
        if (player.hp != kTuning.playerMaxHp || Left(world.PlayerHurtBox()) <= Right((*world.Mobs().begin()).body)) {
            reason = "성공한 대시가 맞지 않고 잡몹을 지나가지 않았다";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    // (나) 성공한 뒤 잡몹에 겹친 채 두면 히트스톱 뒤 justDashInvulnTicks 번의 판정 동안 맞지 않고 그다음 판정에 맞는다
    ShooterOrder order;
    loomzero::World world;
    if (!SetUpJustDash(world, order, 1, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    PlaceHurtBoxLeftOf(world, Left((*world.Mobs().begin()).body), DodgeApproachGap());
    DodgeContact c;
    if (!DashUntilContact(world, c, reason)) {
        return false;
    }
    if (CountSfx(c.sfx, Sfx::Dodge) != 1) {
        reason = "검사 배치가 틀렸다: 잡몹에 성공하지 않았다";
        return false;
    }
    for (int i = 0; i < kTuning.justDashHitstopTicks; ++i) {
        OverlapPlayerWithMob(world);
        world.Step(Hold(0));
    }
    if (world.HitstopTicks() != 0 || player.dodgeInvulnTicks != kTuning.justDashInvulnTicks) {
        reason = "성공 히트스톱이 justDashHitstopTicks 틱이 아니거나 그동안 성공 무적 판정 수가 줄었다";
        return false;
    }
    for (int i = 0; i < kTuning.justDashInvulnTicks; ++i) {
        OverlapPlayerWithMob(world);
        world.Step(Hold(0));
        if (player.hp != kTuning.playerMaxHp) {
            reason = "성공 무적 " + std::to_string(i + 1) + " 번째 판정에 겹친 잡몹에 맞았다";
            return false;
        }
    }
    OverlapPlayerWithMob(world);
    const std::vector<Sfx> ev = StepSfx(world, Hold(0));
    if (player.hp != kTuning.playerMaxHp - order.contact || CountSfx(ev, Sfx::PlayerHurt) != 1 || CountSfx(ev, Sfx::Dodge) != 0) {
        reason = "성공 무적이 끝난 다음 판정에 겹친 잡몹의 접촉 피해를 받지 않았다: " + SfxList(ev);
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 회피 창은 앞 대시가 끝난 틱 뒤 justDashCooldownTicks 틱이 지나야 다시 열린다. 그보다 한 틱 이르게 다시 대시하면 대시는 나가도 창이 없고,
// 그 대시가 끝난 뒤 간격을 다 채우고 대시하면 창이 열린다
bool RunJustDashCooldownTest(std::string& reason) {
    // 창은 누른 틱의 판정에서 하나 줄어도 남아야 보이고, 간격은 대시가 끝난 뒤 서 있는 상태로 돌아올 틱이 있어야 다시 누를 수 있다
    if (kTuning.justDashWindowTicks < 2 || kTuning.justDashCooldownTicks < 2) {
        reason = "검사가 의미 없다: 회피 창이나 간격이 두 틱보다 짧다";
        return false;
    }
    loomzero::World world;
    if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
        return false;
    }
    world.Step(Hold(0));
    const loomzero::Player& player = world.PlayerState();
    // dir 쪽으로 대시를 누르고 끝날 때까지 돌린다. 누른 틱 뒤 창이 열렸는지 opened 에 남긴다
    const auto dash = [&world, &player, &reason](int dir, bool& opened) {
        world.Step(PressDash(dir));
        if (player.dashTicks != kTuning.dashTicks - 1) {
            reason = "검사 배치가 틀렸다: 대시가 나가지 않았다";
            return false;
        }
        opened = player.dodgeTicks > 0;
        if (opened && player.dodgeTicks != kTuning.justDashWindowTicks - 1) {
            reason = "대시를 누른 틱에 창이 justDashWindowTicks 로 열리지 않았다";
            return false;
        }
        for (int t = 0; t < kTickLimit && player.dashTicks > 0; ++t) {
            world.Step(Hold(0));
        }
        if (player.dashTicks != 0 || player.dodgeTicks != 0) {
            reason = "대시가 끝났는데 창이 닫히지 않았다";
            return false;
        }
        return true;
    };
    bool opened = false;
    if (!dash(1, opened)) {
        return false;
    }
    if (!opened) {
        reason = "앞 대시가 없는 첫 대시에 창이 열리지 않았다";
        return false;
    }
    // 대시가 끝난 틱 뒤 justDashCooldownTicks - 1 틱을 서 있다가 다음 틱에 누르면 아직 간격이 남았다
    for (int t = 1; t < kTuning.justDashCooldownTicks; ++t) {
        world.Step(Hold(0));
    }
    if (!dash(-1, opened)) {
        return false;
    }
    if (opened) {
        reason = "앞 대시가 끝난 뒤 justDashCooldownTicks 틱이 지나기 전에 다시 대시했는데 창이 열렸다";
        return false;
    }
    for (int t = 0; t < kTuning.justDashCooldownTicks; ++t) {
        world.Step(Hold(0));
    }
    if (!dash(1, opened)) {
        return false;
    }
    if (!opened) {
        reason = "앞 대시가 끝난 뒤 justDashCooldownTicks 틱이 지나고 대시했는데 창이 열리지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 이어 붙이기 시험 한 번. 적 탄에 창 안에서 성공하고 히트스톱이 끝난 첫 틱(성공 무적의 첫 판정, 틱 1)에 제자리 대시 점프로 대시를 끊은 뒤
// 바로 떼어 낮게 뛴다. 틱 pressTick 에 오른쪽으로 다시 대시를 누르고 누른 틱 뒤 창이 열렸는지 opened 에, 처음 땅에 내려선 틱을 landed 에 남긴다
bool RedashAfterDodge(int pressTick, bool& opened, int& landed, std::string& reason) {
    ShooterOrder order;
    loomzero::World world;
    if (!SetUpJustDash(world, order, 0, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    order.velocity = kDodgeShotVelocity;
    order.damage = 1;
    FireStep(world, order);
    if (world.EnemyShots().size() != 1) {
        reason = "잡몹이 적 탄을 한 발 쏘지 않았다";
        return false;
    }
    const loomzero::EnemyShot fired = world.EnemyShots().front();
    PlaceHurtBoxLeftOf(world, fired.x - fired.radius, DodgeApproachGap());
    DodgeContact c;
    if (!DashUntilContact(world, c, reason)) {
        return false;
    }
    if (CountSfx(c.sfx, loomzero::Sfx::Dodge) != 1) {
        reason = "검사 배치가 틀렸다: 적 탄에 성공하지 않았다: " + SfxList(c.sfx);
        return false;
    }
    for (int t = 0; t < kTickLimit && world.HitstopTicks() > 0; ++t) {
        world.Step(Hold(0));
    }
    world.Step(PressJump(0));
    if (player.dashTicks != 0 || !player.dashJump || player.body.grounded || player.dodgeInvulnTicks <= 0) {
        reason = "검사 배치가 틀렸다: 성공 무적 첫 판정에 대시 점프로 대시를 끊지 못했다";
        return false;
    }
    landed = 0;
    for (int tick = 2; tick < pressTick; ++tick) {
        world.Step(Hold(0));
        if (landed == 0 && player.body.grounded) {
            landed = tick;
        }
        if (player.hp != kTuning.playerMaxHp) {
            reason = "검사 배치가 틀렸다: 다시 대시하기 전에 맞았다";
            return false;
        }
    }
    world.Step(PressDash(1));
    if (player.dashTicks != kTuning.dashTicks - 1) {
        reason = "검사 배치가 틀렸다: 틱 " + std::to_string(pressTick) + " 에 다시 누른 대시가 나가지 않았다(땅에 내려서 서 있지 않다)";
        return false;
    }
    opened = player.dodgeTicks > 0;
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 간격은 성공 무적 동안 줄지 않아 대시를 일찍 끊어도 무적을 이어 붙이지 못한다. 성공 무적 판정 수를 I, 간격을 C 로 두고 성공 무적 첫 판정을
// 틱 1 로 세면, 대시 점프로 대시를 끊고 내려선 뒤 다시 대시할 때 창은 틱 I + C + 1 에 처음 열린다. 간격을 대시가 끝난 틱부터 세는 규칙에서
// 가장 이른 때, 성공 무적의 마지막 판정(I), 무적이 끝난 직후(I + 1), 한 틱 이른 I + C 에는 대시가 나가도 창이 없다. 누르는 틱마다 같은 배치를
// 새로 돌린다(앞서 누른 대시가 간격을 다시 채우므로)
bool RunJustDashChainTest(std::string& reason) {
    if (kTuning.justDashWindowTicks < 2) {
        reason = "검사가 의미 없다: 회피 창이 누른 틱의 판정 뒤에 남지 않는다";
        return false;
    }
    const int invuln = kTuning.justDashInvulnTicks;
    const int cooldown = kTuning.justDashCooldownTicks;
    bool opened = false;
    int landed = 0;
    if (!RedashAfterDodge(invuln + cooldown + 1, opened, landed, reason)) {
        return false;
    }
    if (!opened) {
        reason = "성공 무적이 끝난 판정 뒤 justDashCooldownTicks 틱이 지나고 다시 대시했는데 창이 열리지 않았다";
        return false;
    }
    if (landed == 0) {
        reason = "검사 배치가 틀렸다: 다시 대시하기 전에 땅에 내려서지 않았다";
        return false;
    }
    struct Press {
        int tick;
        const char* what;
    };
    std::vector<Press> closed = {{invuln, "성공 무적의 마지막 판정"}, {invuln + 1, "성공 무적이 끝난 직후"}, {invuln + cooldown, "간격이 한 틱 남은 때"}};
    // 대시가 끝난 틱(틱 1)부터 간격을 세면 틱 cooldown + 1 에 열린다. 내려선 틱에는 스크립트가 아직 공중 상태라 그다음 틱부터 누를 수 있다
    const int oldEarliest = std::max(cooldown + 1, landed + 2);
    if (oldEarliest < invuln) {
        closed.insert(closed.begin(), {oldEarliest, "간격을 대시가 끝난 틱부터 세면 가장 이른 때"});
    }
    for (const Press& press : closed) {
        if (!RedashAfterDodge(press.tick, opened, landed, reason)) {
            return false;
        }
        if (opened) {
            reason = std::string(press.what) + "(틱 " + std::to_string(press.tick) + ")에 다시 대시했는데 창이 열렸다";
            return false;
        }
    }
    return true;
}

// 회피 창은 대시가 이어지는 동안만 열려 있다. 대시 중에 베어 대시 베기로 바꾸면 대시는 이어져도 창이 닫히고, 대시 점프하거나 벽에 막혀
// 대시가 끝나면 창도 닫힌다
bool RunJustDashCloseTest(std::string& reason) {
    // 누른 틱과 다음 틱의 판정에서 하나씩 줄어도 남아야 닫힌 것을 가려낸다
    if (kTuning.justDashWindowTicks < 3) {
        reason = "검사가 의미 없다: 회피 창이 대시 둘째 판정 뒤까지 남지 않는다";
        return false;
    }
    // 평지 바닥 left 에 서서 오른쪽으로 대시를 누르고 창이 열렸는지 본다
    const auto startDash = [&reason](loomzero::World& world, float left) {
        if (!MakeWorld(world, kFlatRoom, reason)) {
            return false;
        }
        PlacePlayer(world, left, kFloorTop - kTuning.playerHeight);
        for (int t = 0; t < 3; ++t) {
            world.Step(Hold(0));
        }
        world.Step(PressDash(1));
        const loomzero::Player& p = world.PlayerState();
        if (p.dashTicks <= 0 || p.dodgeTicks != kTuning.justDashWindowTicks - 1) {
            reason = "검사 배치가 틀렸다: 대시를 누른 틱 뒤 창이 열린 대시가 이어지지 않았다";
            return false;
        }
        return true;
    };
    // (가) 대시 베기: 대시는 이어지고 창은 닫혀 다시 열리지 않는다
    {
        loomzero::World world;
        if (!startDash(world, 2.0f * kTileSize)) {
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        world.Step(PressAttack(1));
        if (player.swing.tag != "dashslash" || player.dashTicks <= 0 || player.dodgeTicks != 0) {
            reason = "대시 중에 대시 베기로 바꿨는데 대시가 이어지며 창이 닫히지 않았다";
            return false;
        }
        for (int t = 0; t < kTickLimit && (world.IsSwinging() || player.dashTicks > 0); ++t) {
            world.Step(Hold(0));
            if (player.dodgeTicks != 0) {
                reason = "대시 베기로 닫힌 창이 대시가 이어지는 동안 다시 열렸다";
                return false;
            }
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    // (나) 대시 점프
    {
        loomzero::World world;
        if (!startDash(world, 2.0f * kTileSize)) {
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        world.Step(PressJump(1));
        if (!player.dashJump || player.body.grounded || player.dashTicks != 0 || player.dodgeTicks != 0) {
            reason = "대시 점프로 대시를 끝냈는데 창이 닫히지 않았다";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    // (다) 벽: 대시 한 판정 반 거리에서 벽 쪽으로 대시하면 둘째 판정에 막혀 대시와 창이 함께 끝난다
    loomzero::World world;
    if (!startDash(world, kRightWallLeft - kTuning.playerWidth - PerTick(kTuning.dashSpeed) * 1.5f)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    world.Step(Hold(0));
    if (player.dashTicks != 0 || player.dodgeTicks != 0 || std::fabs(Right(player.body) - kRightWallLeft) > kEps) {
        reason = "벽에 막혀 대시가 끝났는데 창이 닫히지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 기능 토글 justDash 를 끄면 대시를 시작해도 회피 창이 없어, 창 길이 안의 판정에 겹친 적 탄에 보통대로 맞고 탄은 사라진다
bool RunJustDashToggleTest(std::string& reason) {
    using loomzero::Sfx;
    TuningGuard guard;
    ShooterOrder order;
    loomzero::World world;
    if (!SetUpJustDash(world, order, 0, reason)) {
        return false;
    }
    loomzero::MutableTuning().justDash = false;
    const loomzero::Player& player = world.PlayerState();
    order.velocity = kDodgeShotVelocity;
    order.damage = 1;
    FireStep(world, order);
    if (world.EnemyShots().size() != 1) {
        reason = "잡몹이 적 탄을 한 발 쏘지 않았다";
        return false;
    }
    const loomzero::EnemyShot fired = world.EnemyShots().front();
    PlaceHurtBoxLeftOf(world, fired.x - fired.radius, DodgeApproachGap());
    DodgeContact c;
    if (!DashUntilContact(world, c, reason)) {
        return false;
    }
    if (c.judgement > kTuning.justDashWindowTicks) {
        reason = "검사 배치가 틀렸다: 회피 창 길이 안의 판정에 겹치지 않았다 (판정 " + std::to_string(c.judgement) + ")";
        return false;
    }
    if (c.hp != kTuning.playerMaxHp - order.damage || !world.EnemyShots().empty() || CountSfx(c.sfx, Sfx::Dodge) != 0 ||
        player.dodgeInvulnTicks != 0 || world.Ghost().ticks != 0) {
        reason = "저스트 대시를 껐는데 대시 중에 겹친 적 탄을 피했다: " + SfxList(c.sfx);
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 회피 창은 적에게만 듣는다. 가시 띠 오른쪽 돌 바닥에서 대시 한 판정 반 거리를 두고 가시 쪽으로 대시하면, 누른 틱 뒤에는 창이 열린 채
// 살아 있고 둘째 판정에 가시에 닿아 보통대로 쓰러진다
bool RunJustDashSpikeTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kSpikeRoom, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const float spikeRight = framework::TileOrigin(kSpikeLastTx + 1, kTileSize);
    PlacePlayer(world, spikeRight + PerTick(kTuning.dashSpeed) * 1.5f, kFloorTop - kTuning.playerHeight);
    for (int t = 0; t < 3; ++t) {
        world.Step(Hold(0));
    }
    if (player.deadTicks != 0 || !player.body.grounded) {
        reason = "검사 배치가 틀렸다: 가시 옆 돌 바닥에 살아서 서지 못했다";
        return false;
    }
    world.Step(PressDash(-1));
    if (player.deadTicks != 0 || player.dashTicks <= 0 || player.dodgeTicks <= 0) {
        reason = "검사 배치가 틀렸다: 가시에 닿기 전 판정에 창이 열린 대시가 이어지지 않았다";
        return false;
    }
    world.Step(Hold(0));
    if (player.deadTicks != kTuning.respawnTicks || player.hp != 0) {
        reason = "회피 창이 열린 대시로 가시에 닿았는데 쓰러지지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// --- 저스트 대시와 충전 ---

// 샷 키를 누르거나 뗀 틱에 나간 샷. 앞에 잡몹이 있으면 샷이 낸 틱에 맞고 사라질 수 있으므로 샷 수 대신 소리로 센다
struct ShotSfxCount {
    int normal = 0;   // Shot 소리(일반 샷)
    int charged = 0;  // ChargedShot 소리(차지샷)
};

ShotSfxCount StepShotSfx(loomzero::World& world, const loomzero::Input& input) {
    const std::vector<loomzero::Sfx> ev = StepSfx(world, input);
    return {CountSfx(ev, loomzero::Sfx::Shot), CountSfx(ev, loomzero::Sfx::ChargedShot)};
}

// 저스트 대시 성공 뒤 충전을 보는 시험의 모습
struct DodgeCharge {
    loomzero::ChargeLevel chargeBefore = loomzero::ChargeLevel::None;  // 성공 직전 버스터 충전 단계
    std::vector<loomzero::Sfx> eventSfx;  // 성공 히트스톱이 끝난 첫 틱에 난 효과음
};

// 저스트 대시 시험 배치에서 적 탄을 한 발 쏘게 하고 샷 키를 누르지 않은 채 대시로 맞서 저스트 대시에 성공한 뒤, 성공 히트스톱 동안
// 충전이 그대로이고 샷이 나가지 않는지 보며 히트스톱이 끝난 첫 틱까지 돌린다
bool DodgeForCharge(loomzero::World& world, ShooterOrder& order, DodgeCharge& out, std::string& reason) {
    order.velocity = kDodgeShotVelocity;
    order.damage = 1;
    FireStep(world, order);
    if (world.EnemyShots().size() != 1) {
        reason = "검사 배치가 틀렸다: 잡몹이 적 탄을 한 발 쏘지 않았다";
        return false;
    }
    const loomzero::EnemyShot fired = world.EnemyShots().front();
    PlaceHurtBoxLeftOf(world, fired.x - fired.radius, DodgeApproachGap());
    DodgeContact c;
    if (!DashUntilContact(world, c, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    if (CountSfx(c.sfx, loomzero::Sfx::Dodge) != 1 || c.hp != kTuning.playerMaxHp || world.HitstopTicks() == 0) {
        reason = "검사 배치가 틀렸다: 대시가 적 탄에 닿아 저스트 대시에 성공하지 않았다: " + SfxList(c.sfx);
        return false;
    }
    out.chargeBefore = c.chargeBefore;
    const loomzero::ChargeLevel frozen = player.charge;
    for (int t = 0; t < kTickLimit && world.HitstopTicks() > 0; ++t) {
        const ShotSfxCount frozenShots = StepShotSfx(world, Hold(0));
        if (player.charge != frozen || frozenShots.normal != 0 || frozenShots.charged != 0) {
            reason = "저스트 대시 성공 히트스톱 동안 충전 단계가 바뀌었거나 샷이 나갔다";
            return false;
        }
    }
    out.eventSfx = StepSfx(world, Hold(0));
    return true;
}

// 충전이 없을 때의 모습: 히트스톱이 끝난 첫 틱에 충전 완료 소리가 없고(한 틱 안에 쥐었다 버리지도 않았다), 기다려도 충전이 0 이며,
// 누른 샷 키는 일반 샷 한 발이다
bool NoBankedCharge(loomzero::World& world, const DodgeCharge& dc, const std::string& what, std::string& reason) {
    const loomzero::Player& player = world.PlayerState();
    if (CountSfx(dc.eventSfx, loomzero::Sfx::ChargeReady) != 0) {
        reason = what + ": 저스트 대시에 성공한 뒤 히트스톱이 끝난 첫 틱에 충전 완료 소리가 났다: " + SfxList(dc.eventSfx);
        return false;
    }
    for (int t = 0; t <= kStayTicks; ++t) {
        if (player.charge != loomzero::ChargeLevel::None || !world.Shots().empty()) {
            reason = what + ": 저스트 대시에 성공한 뒤 충전을 쥐었거나 샷이 나갔다 (충전 " + ChargeName(player.charge) + ")";
            return false;
        }
        world.Step(Hold(0));
    }
    const ShotSfxCount press = StepShotSfx(world, PressShot());
    if (press.normal != 1 || press.charged != 0 || player.muzzleCharged) {
        reason = what + ": 누른 샷 키가 일반 샷 한 발이 아니다 (차지샷 " + std::to_string(press.charged) + ")";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 저스트 대시 성공은 무적·히트스톱·연출만 주고 버스터 충전은 주지 않는다. 샷 키를 누르지 않은 채 성공하면 히트스톱이 끝난 뒤에도
// 충전 완료 소리와 충전이 없고, 다음에 누른 샷 키는 일반 샷 한 발이다
bool RunJustDashNoChargeTest(std::string& reason) {
    ShooterOrder order;
    loomzero::World world;
    if (!SetUpJustDash(world, order, 0, reason)) {
        return false;
    }
    DodgeCharge dc;
    if (!DodgeForCharge(world, order, dc, reason)) {
        return false;
    }
    if (dc.chargeBefore != loomzero::ChargeLevel::None) {
        reason = "검사 배치가 틀렸다: 샷 키를 누르지 않았는데 성공 직전 충전이 있다";
        return false;
    }
    return NoBankedCharge(world, dc, "저스트 대시 성공", reason);
}

}  // namespace

void RunLoomZeroDodgeTests(int& passed, int& failed) {
    RunTest("LoomZero/saber_cut", RunSaberCutTest, passed, failed);
    RunTest("LoomZero/saber_cut_box_off", RunSaberCutBoxOffTest, passed, failed);
    RunTest("LoomZero/saber_cut_hard", RunSaberCutHardTest, passed, failed);
    RunTest("LoomZero/saber_cut_mixed", RunSaberCutMixedTest, passed, failed);
    RunTest("LoomZero/shot_kind", RunShotKindTest, passed, failed);
    RunTest("LoomZero/just_dash_shot", RunJustDashShotTest, passed, failed);
    RunTest("LoomZero/just_dash_window", RunJustDashWindowTest, passed, failed);
    RunTest("LoomZero/just_dash_mob", RunJustDashMobTest, passed, failed);
    RunTest("LoomZero/just_dash_cooldown", RunJustDashCooldownTest, passed, failed);
    RunTest("LoomZero/just_dash_chain", RunJustDashChainTest, passed, failed);
    RunTest("LoomZero/just_dash_close", RunJustDashCloseTest, passed, failed);
    RunTest("LoomZero/just_dash_toggle", RunJustDashToggleTest, passed, failed);
    RunTest("LoomZero/just_dash_spike", RunJustDashSpikeTest, passed, failed);
    RunTest("LoomZero/just_dash_no_charge", RunJustDashNoChargeTest, passed, failed);
}
