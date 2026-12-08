// LoomZero 캡처 도구의 적 탄·표적 장면: turret(포대), practice(연습 방 표적), cut(탄 지우기), boss(보스 방)
#include "CaptureCommon.h"

namespace capture {
namespace {

// turret 장면: 시작점은 포대가 여는 거리 밖이다. kTurretShotTicks 에 일반 샷을 쏘고(포대가 닫혀 있어 튕긴다), kTurretWalkTick 부터 포대가
// 열릴 때까지 오른쪽으로 걷는다. 샷이 처음 튕긴 틱과 그 kTurretBounceAfter 틱 뒤, 포대가 열린 kTurretOpenAfter 틱 뒤, 적 탄이 처음 나온 틱과
// kTurretShotAfter 틱 뒤, 처음 맞은 틱을 찍고 kTurretHitSettle 틱 뒤에 끝낸다
constexpr std::string_view kTurretRoomText =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.P..........t.....#\n"
    "####################\n";
constexpr std::array<int, 3> kTurretShotTicks{20, 36, 52};
constexpr int kTurretWalkTick = 90;
constexpr int kTurretBounceAfter = 8;
constexpr int kTurretOpenAfter = 4;
constexpr int kTurretShotAfter = 25;
constexpr int kTurretHitSettle = 16;
constexpr int kTurretTickLimit = 900;

// practice 장면: Practice 방의 표적(Dummy)은 kPracticeFireInterval 틱마다 플레이어를 겨냥해 쏜다. 플레이어는 Walker 몸통 왼쪽 kPracticeReach 안까지
// 다가가 kPracticeShotPeriod 틱마다 샷을, kPracticeAttackPeriod 틱마다 베기를 누른다. 첫 틱, 적 탄이 처음 나온 kPracticeShotAfter 틱 뒤,
// 잡몹이 처음 맞은 틱과 kPracticeHitAfter 틱 뒤를 찍고 kPracticeTickLimit 안에 적 탄이 나가지 않으면 실패다
constexpr std::string_view kPracticeRoom = "Practice";
constexpr int kPracticeFireInterval = 30;
constexpr float kPracticeReach = 4.0f;
constexpr int kPracticeShotPeriod = 20;
constexpr int kPracticeAttackPeriod = 14;
constexpr int kPracticeShotAfter = 14;
constexpr int kPracticeHitAfter = 8;
constexpr int kPracticeTickLimit = 600;
// 디버그로 띄우는 잡몹의 칸 열(Walker 는 플레이어 진입점 가까이, Turret 은 오른쪽 끝 바닥)
constexpr int kPracticeWalkerTx = 13;
constexpr int kPracticeTurretTx = 33;

// cut 장면: kCutRoomText 의 표적(Dummy)이 kCutFireInterval 틱마다 플레이어 쪽으로 곧은 탄(샷 속도의 절반)을 쏜다. 베지 않는 동안
// 적 탄 앞끝과 몸통 앞끝 사이가 kCutReach 안에 오면 베기를 눌러 켜진 베기 상자에 닿게 한다. 처음 kCutCount 발은 Normal 탄이라 지워지고,
// 그 뒤로는 Hard 탄이라 상자에 튕긴 뒤 지나가 플레이어를 맞힌다(Hard 구간에서는 맞는 것이 정상이다). 처음 지운 틱부터 kCutOffsets 틱 뒤,
// 나머지 지운 틱, Hard 탄이 처음 튕긴 틱부터 kDeflectOffsets 틱 뒤, 튕긴 뒤 처음 맞은 틱을 찍는다(지운 틱·튕긴 틱·맞은 틱은 판정 테두리와 함께).
// kCutTickLimit 안에 Normal 탄을 kCutCount 번 지우지 못하거나 그 사이 맞거나, Hard 탄이 지워지거나 튕기지 않거나 튕긴 뒤 맞히지 않으면 실패다
constexpr std::string_view kCutRoomText =
    "####################\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#..................#\n"
    "#.P..........d.....#\n"
    "####################\n";
constexpr int kCutFireInterval = 50;
constexpr float kCutReach = 20.0f;
constexpr std::array<int, 3> kCutOffsets{0, 3, 6};
constexpr size_t kCutCount = 3;
constexpr std::array<int, 3> kDeflectOffsets{0, 2, 4};
constexpr int kCutTickLimit = 600;
// boss 장면: Boss 방 왼쪽 문 앞에서 시작해 kBossShotPeriod 틱마다 샷을 쏘고, 보스가 가까우면 뛴다. 걷는 보스 앞에 플레이어를 세워 뿔 찌르기를
// 끌어내고, 공격 상자가 처음 켜진 뒤 kBossFinishAfterArmed 틱(또는 kBossFinishTick)에 보스의 남은 체력만큼 피해를 준다. 그 전에 플레이어가 쓰러지면 실패다. 등장(kBossIntroTick)과 등장 줌(kBossIntroZoomTicks), 적 탄이 처음 나온 틱과 kBossShotAfter 틱 뒤, 뿔 찌르기가 시작된 틱과
// 공격 상자가 처음 켜진 틱(둘 다 판정 테두리를 덧그린다), 쓰러진 틱의 kBossDefeatOffsets 뒤, kBossOpenAfter 틱 뒤(폭발이 끝나고 문이 열린 뒤)를 찍는다
constexpr std::string_view kBossRoom = "Boss";
constexpr int kBossTickLimit = 1200;
constexpr int kBossShotPeriod = 24;
constexpr float kBossJumpDistance = 40.0f;
constexpr int kBossFinishTick = 700;
constexpr int kBossIntroTick = 2;
// 보스 등장 연출(Boss 스크립트의 카메라 줌)이 다 당겨진 틱과 되돌아오는 중인 틱
constexpr std::array<int, 2> kBossIntroZoomTicks{20, 48};
constexpr int kBossShotAfter = 20;
constexpr std::array<int, 3> kBossDefeatOffsets{0, 6, 14};
constexpr int kBossOpenAfter = 90;
constexpr std::string_view kBossRamTag = "ram";
// 보스가 걷는 동안 플레이어를 보스가 보는 쪽 몸통 끝에서 이 거리(픽셀) 앞에 세워 걷기를 멈출 때 사거리 안이 되게 한다
constexpr float kBossRamGap = 6.0f;
// 공격 상자가 처음 켜진 틱에서 이만큼 지나면 보스를 쓰러뜨려 플레이어가 맞아 쓰러지기 전에 장면을 끝낸다
constexpr int kBossFinishAfterArmed = 30;

// turret 장면의 입력. 정해진 틱에 일반 샷을 한 발씩 쏘고(누른 틱에만 누른다), 정해진 틱부터 포대가 열릴 때까지 오른쪽으로 걷는다
loomzero::Input TurretBot(const loomzero::World& world, int tick) {
    loomzero::Input in;
    for (int at : kTurretShotTicks) {
        in.shotPressed = in.shotPressed || tick == at;
    }
    in.shotHeld = in.shotPressed;
    const bool closed = world.Mobs().Size() > 0 && (*world.Mobs().begin()).guarded;
    in.moveX = tick >= kTurretWalkTick && closed ? 1 : 0;
    return in;
}

// cut 장면의 입력. 베지 않는 동안 적 탄 앞끝이 몸통 오른쪽 끝 앞 reach 안에 오면 베기를 한 틱 누른다
loomzero::Input CutBot(const loomzero::World& world, float reach) {
    loomzero::Input in;
    if (world.IsSwinging()) {
        return in;
    }
    const loomzero::Body& p = world.PlayerState().body;
    for (const loomzero::EnemyShot& s : world.EnemyShots()) {
        const float gap = s.x - s.radius - loomzero::Right(p);
        in.attackPressed = in.attackPressed || (gap >= 0.0f && gap <= reach);
    }
    in.attackHeld = in.attackPressed;
    return in;
}

// practice 장면의 입력. Walker 몸통 왼쪽까지 걸어가 서고, 주기마다 샷과 베기를 누른다
loomzero::Input PracticeBot(const loomzero::World& world, int tick) {
    loomzero::Input in;
    const loomzero::Body& p = world.PlayerState().body;
    for (const loomzero::Mob& mob : world.Mobs()) {
        if (world.MobScript(mob) == "Walker") {
            in.moveX = loomzero::Right(p) < loomzero::Left(mob.body) - kPracticeReach ? 1 : 0;
        }
    }
    in.shotPressed = tick % kPracticeShotPeriod == 0;
    in.shotHeld = in.shotPressed;
    in.attackPressed = in.moveX == 0 && tick % kPracticeAttackPeriod == 0;
    return in;
}

// boss 장면의 입력. 제자리에서 kBossShotPeriod 틱마다 샷을 쏘고, 보스가 가까이 오면 점프로 피한다
loomzero::Input BossBot(const loomzero::World& world, int tick) {
    const loomzero::Body& body = world.PlayerState().body;
    loomzero::Input in;
    in.shotPressed = tick % kBossShotPeriod == 0;
    in.shotHeld = in.shotPressed;
    in.jumpHeld = true;
    if (const loomzero::Mob* boss = world.FindBoss()) {
        const float gap = boss->body.x - body.x;
        in.jumpPressed = gap < kBossJumpDistance && gap > -kBossJumpDistance;
    }
    return in;
}

// 살아 있는 보스의 남은 체력만큼 피해를 준다
void FinishBoss(loomzero::World& world) {
    const auto& mobs = world.Mobs();
    for (size_t i = 0; i < mobs.Size(); ++i) {
        if (mobs.IsLive(i) && mobs[i].boss) {
            world.DamageMob(i, mobs[i].hp);
            return;
        }
    }
}

class TurretScene final : public Scene {
public:
    int TickLimit() const override { return kTurretTickLimit; }
    std::string_view FixedRoomName() const override { return "Turret"; }
    std::string_view FixedRoomText() const override { return kTurretRoomText; }
    loomzero::Input Bot(loomzero::World& world, int tick, float /*lastX*/) override { return TurretBot(world, tick); }
    void AfterStep(const TickView& v, TickResult& r) override {
        loomzero::World& world = v.world;
        const int tick = v.tick;
        const int hpBefore = v.hpBefore;
        const loomzero::Player& player = v.player;
        bool& capture = r.capture;
        bool& showBoxes = r.showBoxes;
        bool& sceneDone = r.sceneDone;
                const bool open = world.Mobs().Size() > 0 && !(*world.Mobs().begin()).guarded;
                const bool bounced = std::any_of(world.Shots().begin(), world.Shots().end(), [](const loomzero::Shot& s) { return s.deflected; });
                if (bounced && turretBounceTick < 0) {
                    turretBounceTick = tick;
                }
                if (open && turretOpenTick < 0) {
                    turretOpenTick = tick;
                }
                if (!world.EnemyShots().empty() && turretShotTick < 0) {
                    turretShotTick = tick;
                }
                if (player.hp < hpBefore && turretHitTick < 0) {
                    turretHitTick = tick;
                }
                auto at = [tick](int from, int after) { return from >= 0 && tick == from + after; };
                capture = tick == 1 || at(turretBounceTick, 0) || at(turretBounceTick, kTurretBounceAfter) ||
                          at(turretOpenTick, kTurretOpenAfter) || at(turretShotTick, 0) || at(turretShotTick, kTurretShotAfter) ||
                          at(turretHitTick, 0);
                // 적 탄이 날아오는 두 장과 맞은 장에는 판정을 덧그려 피격 판정과 탄 판정 원을 보인다
                showBoxes = at(turretShotTick, 0) || at(turretShotTick, kTurretShotAfter) || at(turretHitTick, 0);
                sceneDone = turretHitTick >= 0 && tick >= turretHitTick + kTurretHitSettle;
    }
    void Label(const TickView& v, char* out, std::size_t size) const override {
        loomzero::World& world = v.world;
        const int tick = v.tick;
        const loomzero::Player& player = v.player;
        // 포대 장면: 플레이어 샷 수(튕긴 샷 수), 적 탄 수, 체력. 포대가 닫혀 있으면 G
        const bool bouncedNow = std::count_if(world.Shots().begin(), world.Shots().end(),
                                              [](const loomzero::Shot& s) { return s.deflected; }) > 0;
        const bool closed = world.Mobs().Size() > 0 && (*world.Mobs().begin()).guarded;
        std::snprintf(out, size, "t%d shots %zu%s enemy %zu hp %d%s", tick, world.Shots().size(),
                      bouncedNow ? " B" : "", world.EnemyShots().size(), player.hp, closed ? " G" : "");
    }
    bool Check(loomzero::World& /*world*/, bool /*sceneDone*/) override {
        bool ok = true;
        if ((turretBounceTick < 0 || turretShotTick < 0)) {
            std::fprintf(stderr, "turret 장면: 닫힌 포대가 샷을 튕기고(%s) 열려 탄을 쏘지(%s) 못했다\n", turretBounceTick >= 0 ? "튕김" : "안 튕김",
                         turretShotTick >= 0 ? "쏨" : "안 쏨");
            ok = false;
        }
        return ok;
    }

private:
    int turretBounceTick = -1;  // 샷이 처음 튕긴 틱
    int turretOpenTick = -1;    // 포대가 처음 열린 틱
    int turretShotTick = -1;    // 적 탄이 처음 나온 틱
    int turretHitTick = -1;     // 플레이어가 처음 맞은 틱
};

class PracticeScene final : public Scene {
public:
    int TickLimit() const override { return kPracticeTickLimit; }
    bool Setup(loomzero::World& world) override {
        // 표적이 플레이어를 겨냥해 쏘게 하고, 플레이어가 쓰러지거나 잡몹이 쓰러져 장면이 끊기지 않게 godMode 와 무적을 켠다
        const int practiceIndex = world.FindRoomIndex(kPracticeRoom);
        if (practiceIndex >= 0) {
            world.WarpToRoom(practiceIndex);
        }
        loomzero::PracticeSettings& settings = world.MutablePractice();
        settings.godMode = true;
        settings.mobsInvincible = true;
        settings.dummyFire = loomzero::DummyFire::Aimed;
        settings.dummyFireIntervalTicks = kPracticeFireInterval;
        settings.dummyShotSpeed = loomzero::kTuning.shotSpeed * 0.5f;
        const float feet = framework::TileOrigin(world.CurrentRoom().height - 1, loomzero::kTileSize);
        const bool spawned =
            practiceIndex >= 0 && world.CurrentRoomIndex() == practiceIndex &&
            world.SpawnDebugMob("Walker", framework::TileCenter(kPracticeWalkerTx, loomzero::kTileSize), feet) &&
            world.SpawnDebugMob("Turret", framework::TileCenter(kPracticeTurretTx, loomzero::kTileSize), feet);
        if (!spawned) {
            std::fprintf(stderr, "practice 장면: %s 방으로 워프하거나 디버그 잡몹을 띄우지 못했다\n", std::string(kPracticeRoom).c_str());
            return false;
        }
        return true;
    }
    loomzero::Input Bot(loomzero::World& world, int tick, float /*lastX*/) override { return PracticeBot(world, tick); }
    void AfterStep(const TickView& v, TickResult& r) override {
        loomzero::World& world = v.world;
        const int tick = v.tick;
        const bool hit = v.hit;
        bool& capture = r.capture;
        bool& sceneDone = r.sceneDone;
                if (!world.EnemyShots().empty() && practiceShotTick < 0) {
                    practiceShotTick = tick;
                }
                if (hit && practiceHitTick < 0) {
                    practiceHitTick = tick;
                }
                auto at = [tick](int from, int after) { return from >= 0 && tick == from + after; };
                capture = tick == 1 || at(practiceShotTick, kPracticeShotAfter) || at(practiceHitTick, 0) || at(practiceHitTick, kPracticeHitAfter);
                sceneDone = practiceHitTick >= 0 && practiceShotTick >= 0 && tick >= std::max(practiceHitTick + kPracticeHitAfter,
                                                                                               practiceShotTick + kPracticeShotAfter);
    }
    void Label(const TickView& v, char* out, std::size_t size) const override {
        loomzero::World& world = v.world;
        const int tick = v.tick;
        const bool hit = v.hit;
        // 연습 장면: 카메라 x, 적 탄 수, 플레이어 샷 수, 잡몹 수, 잡몹이 맞았으면 H
        std::snprintf(out, size, "t%d cam %d enemy %zu shots %zu mobs %zu%s", tick, world.CameraX(),
                      world.EnemyShots().size(), world.Shots().size(), world.Mobs().Size(), hit ? " H" : "");
    }
    bool Check(loomzero::World& /*world*/, bool /*sceneDone*/) override {
        bool ok = true;
        if ((practiceShotTick < 0 || practiceHitTick < 0)) {
            std::fprintf(stderr, "practice 장면: 표적이 적 탄을 쏘고(%s) 잡몹이 맞는(%s) 모습을 보지 못했다\n", practiceShotTick >= 0 ? "쏨" : "안 쏨",
                         practiceHitTick >= 0 ? "맞음" : "안 맞음");
            ok = false;
        }
        return ok;
    }

private:
    int practiceShotTick = -1;  // 적 탄이 처음 나온 틱
    int practiceHitTick = -1;   // 잡몹이 처음 맞은 틱
};

class CutScene final : public Scene {
public:
    int TickLimit() const override { return kCutTickLimit; }
    std::string_view FixedRoomName() const override { return "Cut"; }
    std::string_view FixedRoomText() const override { return kCutRoomText; }
    bool Setup(loomzero::World& world) override {
        loomzero::PracticeSettings& settings = world.MutablePractice();
        settings.dummyFire = loomzero::DummyFire::Straight;
        settings.dummyFireIntervalTicks = kCutFireInterval;
        settings.dummyShotSpeed = loomzero::kTuning.shotSpeed * 0.5f;
        return true;
    }
    bool ShowBoxes() const override { return false; }
    loomzero::Input Bot(loomzero::World& world, int /*tick*/, float /*lastX*/) override { return CutBot(world, kCutReach); }
    void AfterStep(const TickView& v, TickResult& r) override {
        loomzero::World& world = v.world;
        const int tick = v.tick;
        const int hpBefore = v.hpBefore;
        const loomzero::Player& player = v.player;
        bool& capture = r.capture;
        bool& showBoxes = r.showBoxes;
        bool& sceneDone = r.sceneDone;
                // 사건은 효과음으로 센다: 표적이 쏠 때 EnemyShot, Normal 탄을 지울 때 Cut, Hard 탄이 처음 튕길 때 Deflect 를 탄마다 하나씩 낸다.
                // 효과음 대기열은 넘치면 버리므로 틱마다 비워 이번 틱 것만 센다
                const std::vector<loomzero::Sfx> sfx = world.ConsumeSfxEvents();
                const auto heard = [&sfx](loomzero::Sfx s) { return std::find(sfx.begin(), sfx.end(), s) != sfx.end(); };
                cutFired += static_cast<int>(std::count(sfx.begin(), sfx.end(), loomzero::Sfx::EnemyShot));
                // 탄 종류는 쏠 때 정해지므로 Normal 탄 kCutCount 발을 쏜 뒤 바꾼다. 그래서 그 kCutCount 번을 지운 뒤 나는 지우기는 Hard 탄이 지워진 것이다
                if (cutFired >= static_cast<int>(kCutCount)) {
                    world.MutablePractice().dummyShotKind = loomzero::ShotKind::Hard;
                }
                const bool normalDone = cutTicks.size() >= kCutCount;
                if (heard(loomzero::Sfx::Cut)) {
                    if (normalDone) {
                        hardCut = true;
                    } else {
                        cutTicks.push_back(tick);
                    }
                }
                const bool hurt = player.hp < hpBefore;
                cutHurt = cutHurt || (hurt && !normalDone);
                if (heard(loomzero::Sfx::Deflect) && deflectTick < 0) {
                    deflectTick = tick;
                }
                if (hurt && deflectTick >= 0 && hardHitTick < 0) {
                    hardHitTick = tick;
                }
                auto at = [tick](int from, int after) { return from >= 0 && tick == from + after; };
                const bool cutNow = !cutTicks.empty() && tick == cutTicks.back();
                bool marked = cutNow || at(hardHitTick, 0);
                for (int offset : kCutOffsets) {
                    marked = marked || (!cutTicks.empty() && at(cutTicks.front(), offset));
                }
                for (int offset : kDeflectOffsets) {
                    marked = marked || at(deflectTick, offset);
                }
                capture = marked;
                showBoxes = cutNow || at(deflectTick, 0) || at(hardHitTick, 0);
                sceneDone = hardHitTick >= 0 && tick >= std::max(hardHitTick, deflectTick + kDeflectOffsets.back());
    }
    void Label(const TickView& v, char* out, std::size_t size) const override {
        loomzero::World& world = v.world;
        const int tick = v.tick;
        const std::string& tag = v.tag;
        const int frame = v.frame;
        const loomzero::Player& player = v.player;
        loomzero::HitBox box;
        // 지우기 장면: 베는 중이면 태그와 태그 안 프레임, 베기 상자가 켜졌으면 A, 적 탄 수와 그중 Hard 탄 수, Normal 탄을 지운 횟수, 체력
        const auto hard = std::count_if(world.EnemyShots().begin(), world.EnemyShots().end(),
                                        [](const loomzero::EnemyShot& s) { return s.kind == loomzero::ShotKind::Hard; });
        std::snprintf(out, size, "t%d %s f%d%s enemy %zu hard %d cuts %zu hp %d", tick,
                      world.IsSwinging() ? tag.c_str() : "-", frame, world.PlayerAttackBox(box) ? " A" : "",
                      world.EnemyShots().size(), static_cast<int>(hard), cutTicks.size(), player.hp);
    }
    bool Check(loomzero::World& /*world*/, bool /*sceneDone*/) override {
        bool ok = true;
        if ((cutTicks.size() < kCutCount || cutHurt || hardCut || deflectTick < 0 || hardHitTick < 0)) {
            std::fprintf(stderr,
                         "cut 장면: %d 틱 안에 Normal 탄 %zu 번 지우기(%zu 번), 그동안 맞지 않기(%s), Hard 탄이 지워지지 않기(%s), "
                         "Hard 탄 튕김(%s), 튕긴 뒤 맞기(%s)가 나오지 않았다\n",
                         kCutTickLimit, kCutCount, cutTicks.size(), cutHurt ? "아니오" : "예", hardCut ? "아니오" : "예",
                         deflectTick >= 0 ? "예" : "아니오", hardHitTick >= 0 ? "예" : "아니오");
            ok = false;
        }
        return ok;
    }

private:
    std::vector<int> cutTicks;  // Normal 탄을 지운 틱(지운 순서, kCutCount 개까지)
    bool cutHurt = false;       // Normal 탄을 kCutCount 번 지우기 전에 맞았는지
    int cutFired = 0;           // 표적이 쏜 탄 수
    bool hardCut = false;       // Normal 탄을 다 지운 뒤(Hard 탄만 남은 뒤) 지우기가 났는지
    int deflectTick = -1;       // Hard 탄이 처음 튕긴 틱
    int hardHitTick = -1;       // Hard 탄이 튕긴 뒤 처음 맞은 틱
};

class BossScene final : public Scene {
public:
    int TickLimit() const override { return kBossTickLimit; }
    bool Setup(loomzero::World& world) override {
        if (!WarpToDoor(world, kBossRoom, -1)) {
            std::fprintf(stderr, "%s 방이나 그 왼쪽 문이 없다\n", std::string(kBossRoom).c_str());
            return false;
        }
        return true;
    }
    loomzero::Input Bot(loomzero::World& world, int tick, float /*lastX*/) override { return BossBot(world, tick); }
    void BeforeStep(loomzero::World& world, int /*tick*/) override {
        if (bossRamTick < 0) {
            // 걷는 보스 바로 앞에 세워 두면 걷기를 멈출 때 사거리 안이라 뿔로 찌른다. 찌르기가 시작되면 그 자리에 둔다
            const loomzero::Mob* boss = world.FindBoss();
            if (boss != nullptr && boss->walkSpeed != 0.0f) {
                const loomzero::Body& b = boss->body;
                const loomzero::Body& p = world.PlayerState().body;
                const float edge = b.x + static_cast<float>(b.facing) * b.w * 0.5f;
                world.TeleportPlayer(edge + static_cast<float>(b.facing) * (kBossRamGap + p.w * 0.5f), p.y);
            }
        }
    }
    void AfterStep(const TickView& v, TickResult& r) override {
        loomzero::World& world = v.world;
        const int tick = v.tick;
        bool& capture = r.capture;
        bool& showBoxes = r.showBoxes;
        bool& sceneDone = r.sceneDone;
                if (world.PlayerState().deadTicks > 0 && bossDefeatTick < 0) {
                    bossPlayerDied = true;
                }
                if (tick == kBossFinishTick || (bossArmedTick >= 0 && tick == bossArmedTick + kBossFinishAfterArmed)) {
                    FinishBoss(world);
                }
                const loomzero::Mob* boss = world.FindBoss();
                if (boss != nullptr) {
                    bossSeen = true;
                    lockedWhileAlive = lockedWhileAlive && world.DoorsLocked();
                }
                if (bossWasAlive && boss == nullptr && bossDefeatTick < 0 && world.BossDefeated(world.CurrentRoomIndex())) {
                    bossDefeatTick = tick;
                }
                bossWasAlive = boss != nullptr;
                const bool ramming = boss != nullptr && boss->anim.animator.Current() == kBossRamTag;
                loomzero::HitBox attack;
                const bool armed = boss != nullptr && world.MobAttackBox(*boss, attack);
                if (!world.EnemyShots().empty() && bossShotTick < 0) {
                    bossShotTick = tick;
                }
                bool ramShot = false;
                if (ramming && bossRamTick < 0) {
                    bossRamTick = tick;
                    ramShot = true;
                }
                if (armed && bossArmedTick < 0) {
                    bossArmedTick = tick;
                    ramShot = true;
                }
                auto at = [tick](int from, int after) { return from >= 0 && tick == from + after; };
                bool defeatShot = false;
                for (int offset : kBossDefeatOffsets) {
                    defeatShot = defeatShot || at(bossDefeatTick, offset);
                }
                const bool introZoomShot =
                    std::find(kBossIntroZoomTicks.begin(), kBossIntroZoomTicks.end(), tick) != kBossIntroZoomTicks.end();
                capture = tick == kBossIntroTick || introZoomShot || at(bossShotTick, 0) || at(bossShotTick, kBossShotAfter) || ramShot || defeatShot ||
                          at(bossDefeatTick, kBossOpenAfter);
                showBoxes = ramShot;
                sceneDone = bossDefeatTick >= 0 && tick >= bossDefeatTick + kBossOpenAfter;
    }
    void Label(const TickView& v, char* out, std::size_t size) const override {
        loomzero::World& world = v.world;
        const int tick = v.tick;
        const loomzero::Player& player = v.player;
        // 보스 장면: 보스 체력/최대 체력(없으면 -), 문이 잠겼으면 L, 막는 중이면 G, 공격 상자가 켜졌으면 A, 적 탄 수, 플레이어 체력
        const loomzero::Mob* boss = world.FindBoss();
        loomzero::HitBox attack;
        const bool armed = boss != nullptr && world.MobAttackBox(*boss, attack);
        std::snprintf(out, size, "t%d boss %d/%d%s%s%s enemy %zu hp %d", tick, boss ? boss->hp : -1,
                      boss ? boss->maxHp : -1, world.DoorsLocked() ? " L" : "", boss && boss->guarded ? " G" : "",
                      armed ? " A" : "", world.EnemyShots().size(), player.hp);
    }
    bool Check(loomzero::World& world, bool /*sceneDone*/) override {
        bool ok = true;
        if (bossPlayerDied) {
            std::fprintf(stderr, "boss 장면: 보스가 쓰러지기 전에 플레이어가 쓰러졌다\n");
            ok = false;
        }
        if (!bossSeen || !lockedWhileAlive || bossDefeatTick < 0 || world.DoorsLocked() ||
            !world.BossDefeated(world.CurrentRoomIndex())) {
            std::fprintf(stderr, "boss 장면: 보스가 나오고(%s) 살아 있는 동안 문이 잠기고(%s) 쓰러져 처치가 적혀 문이 열리지(%s) 못했다\n",
                         bossSeen ? "나옴" : "안 나옴", lockedWhileAlive ? "잠김" : "안 잠김", bossDefeatTick >= 0 ? "열림" : "안 열림");
            ok = false;
        }
        if (bossRamTick < 0) {
            std::fprintf(stderr, "boss 장면: 뿔 찌르기를 보지 못해 그 장면은 건너뛰었다\n");
        }
        return ok;
    }

private:
    bool bossSeen = false;         // 보스가 나왔는지
    bool lockedWhileAlive = true;  // 보스가 살아 있는 동안 늘 문이 잠겨 있었는지
    bool bossWasAlive = false;
    int bossShotTick = -1;         // 적 탄이 처음 나온 틱
    int bossRamTick = -1;          // 뿔 찌르기가 처음 시작된 틱
    int bossArmedTick = -1;        // 보스 공격 상자가 처음 켜진 틱
    int bossDefeatTick = -1;       // 보스가 쓰러진 틱
    bool bossPlayerDied = false;   // 보스가 쓰러지기 전에 플레이어가 쓰러졌는지
};

}  // namespace

std::unique_ptr<Scene> MakeEnemyScene(std::string_view name) {
    if (name == "turret") {
        return std::make_unique<TurretScene>();
    }
    if (name == "practice") {
        return std::make_unique<PracticeScene>();
    }
    if (name == "cut") {
        return std::make_unique<CutScene>();
    }
    if (name == "boss") {
        return std::make_unique<BossScene>();
    }
    return nullptr;
}

}  // namespace capture
