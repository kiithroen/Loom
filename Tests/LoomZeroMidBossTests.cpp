// LoomZero 중간 보스 WallCannon 테스트: 실제 스크립트·시트·개발 방 MidBoss 로 방 데이터, 장갑 튕김, 코어 높이(점프 샷·점프 베기만 닿는다),
// 내려치기 자리와 주먹, 주먹이 바닥에 놓인 확정 딜 타임, 주먹 땅 콤보와 브레이크 게이지, 탄막의 Hard 탄, 브레이크 중 멈춤과 회복 뒤 재개,
// 처치 뒤 문 열림과 기록

#include <functional>
#include <tuple>
#include <utility>

#include "LoomZeroTestSupport.h"

using namespace loomzero_test;

namespace {

constexpr std::string_view kCannonRoom = "MidBoss";
constexpr std::string_view kCannonScript = "WallCannon";

// Scripts/Bosses/WallCannon.loom 의 'const <형> name = <수>;' 값. 시험이 스크립트 상수를 옮겨 적지 않고 원본에서 읽는다. 못 찾으면 NaN 이다.
// 초 리터럴(수 뒤에 s)이면 seconds 가 참이고 value 는 초다
struct CannonNumber {
    float value = std::nanf("");
    bool seconds = false;
};
CannonNumber ReadCannonNumber(std::string_view name) {
    std::ifstream file(fs::path(LOOM_LOOMZERO_DIR) / "Scripts" / "Bosses" / (std::string(kCannonScript) + ".loom"), std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    for (const char* type : {"float", "int"}) {
        const std::string key = "const " + std::string(type) + " " + std::string(name) + " = ";
        const size_t at = text.find(key);
        if (at != std::string::npos) {
            char* end = nullptr;
            CannonNumber n;
            n.value = std::strtof(text.c_str() + at + key.size(), &end);
            n.seconds = end != nullptr && *end == 's';
            return n;
        }
    }
    return {};
}
float CannonConst(std::string_view name) { return ReadCannonNumber(name).value; }
// 틱 수 상수. 초 리터럴이면 가장 가까운 틱 수로 바꾼다. 못 찾으면 -1
int CannonTicks(std::string_view name) {
    const CannonNumber n = ReadCannonNumber(name);
    if (std::isnan(n.value)) {
        return -1;
    }
    return n.seconds ? framework::SecondsToTicks(n.value) : static_cast<int>(n.value);
}

std::string CannonTag(const loomzero::World& world) {
    const loomzero::Mob* boss = world.FindBoss();
    return boss != nullptr ? std::string(boss->anim.animator.Current()) : std::string();
}

bool TagStarts(const loomzero::World& world, std::string_view prefix) { return CannonTag(world).rfind(prefix, 0) == 0; }

size_t CannonIndex(const loomzero::World& world) {
    for (size_t i = 0; i < world.Mobs().Size(); ++i) {
        if (world.Mobs().IsLive(i) && world.Mobs()[i].boss) {
            return i;
        }
    }
    return world.Mobs().Size();
}

// set 의 tag 태그에서 시트 상자 name 이 처음 켜진 프레임의 월드 사각형. 피벗을 body 아래 가운데에 두고 flip 이면 좌우로 뒤집는다
// (World 가 시트 상자를 놓는 셈과 같다). 태그·상자가 없거나 태그 안에서 켜지지 않으면 false
bool SheetBoxIn(const framework::SpriteAnimSet& set, std::string_view tag, std::string_view name, const loomzero::Body& body, bool flip,
                loomzero::HitBox& out) {
    const int clip = set.FindClip(tag);
    const int box = set.FindBox(name);
    if (clip < 0 || box < 0) {
        return false;
    }
    const framework::AnimClip& c = set.clips[static_cast<size_t>(clip)];
    for (int f = c.from; f <= c.to; ++f) {
        framework::AnimRect r;
        if (framework::AnimBoxAt(set, box, f, flip, false, r)) {
            out = {body.x + static_cast<float>(r.x) + static_cast<float>(r.w) * 0.5f, Bottom(body) + static_cast<float>(r.y) + static_cast<float>(r.h) * 0.5f,
                   static_cast<float>(r.w), static_cast<float>(r.h)};
            return true;
        }
    }
    return false;
}

// 포대 시트의 tag 태그에서 상자 name 의 월드 사각형(포대는 보는 쪽으로 뒤집어 그린다)
bool CannonBox(const loomzero::World& world, std::string_view tag, std::string_view name, loomzero::HitBox& out) {
    const loomzero::Mob& boss = *world.FindBoss();
    return SheetBoxIn(*boss.anim.animator.Set(), tag, name, boss.body, boss.body.facing < 0, out);
}

// 코어(core_fire 태그의 피격 상자) 월드 사각형
bool CoreBox(const loomzero::World& world, loomzero::HitBox& out) { return CannonBox(world, "core_fire", loomzero::kHurtBox, out); }

// 플레이어가 바닥(포대 발 높이)에 서서 오른쪽을 볼 때 플레이어 시트 tag 의 공격 상자 월드 사각형
bool StandingSlashBox(const loomzero::World& world, std::string_view tag, float centerX, loomzero::HitBox& out) {
    const loomzero::Body& p = world.PlayerState().body;
    loomzero::Body body = p;
    body.x = centerX;
    body.y = Bottom(world.FindBoss()->body) - p.h * 0.5f;
    return SheetBoxIn(*SheetNamed(world, loomzero::kPlayerSheet), tag, loomzero::kAttackBox, body, false, out);
}

// 플레이어 몸통 가운데 x 를 x 에 두고 발을 바닥(포대 발 높이)에 세운다
void Stand(loomzero::World& world, float x) {
    const loomzero::Body& p = world.PlayerState().body;
    PlacePlayer(world, x - p.w * 0.5f, Bottom(world.FindBoss()->body) - p.h);
}

// 플레이어 몸통 오른쪽 끝을 포대 몸통 왼쪽 끝에서 gap 픽셀 왼쪽에 세운다(포대는 오른쪽 벽에서 왼쪽을 본다)
void StandBeforeBody(loomzero::World& world, float gap) {
    const loomzero::Body& p = world.PlayerState().body;
    Stand(world, Left(world.FindBoss()->body) - gap - p.w * 0.5f);
}

// 포대가 보는 쪽으로 몸통 가운데에서 스크립트 상수 name 만큼 떨어진 내려치기 자리 x
float SpotX(const loomzero::World& world, std::string_view name) {
    const loomzero::Body& b = world.FindBoss()->body;
    return b.x + static_cast<float>(b.facing) * CannonConst(name);
}

// 개발 방 MidBoss 에 들어가 등장 거리 안 바닥에 서서, 포대가 나와 등장 연출을 마치고 게이지를 달 때까지(싸움 시작) 돌린다.
// 플레이어는 무적(godMode)이고 오른쪽(포대 쪽)을 본다
bool MakeCannonWorld(loomzero::World& world, std::string& reason) {
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) || !world.LoadRoomDirectory(fs::path(LOOM_LOOMZERO_DIR) / "Rooms", err) ||
        !world.LoadSprites(LoomZeroAssets(), err)) {
        reason = err;
        return false;
    }
    const int room = world.FindRoomIndex(kCannonRoom);
    if (room < 0) {
        reason = "MidBoss 방이 없다";
        return false;
    }
    world.MutablePractice().godMode = true;
    world.WarpToRoom(room);
    const loomzero::Room& r = world.CurrentRoom();
    if (r.bossSpawn < 0 || r.spawns[static_cast<size_t>(r.bossSpawn)].script != kCannonScript) {
        reason = "MidBoss 방의 보스 스폰이 WallCannon 이 아니다";
        return false;
    }
    const loomzero::SpawnPoint& spawn = r.spawns[static_cast<size_t>(r.bossSpawn)];
    world.Step(Hold(1));
    const loomzero::Body& p = world.PlayerState().body;
    const float x = framework::TileCenter(spawn.tx, loomzero::kTileSize) - CannonConst("ENGAGE_RANGE") + static_cast<float>(loomzero::kTileSize);
    PlacePlayer(world, x - p.w * 0.5f, framework::TileOrigin(spawn.ty + 1, loomzero::kTileSize) - p.h);
    for (int t = 0; t < kTickLimit && (world.FindBoss() == nullptr || world.FindBoss()->poiseMax == 0); ++t) {
        world.Step(Hold(0));
    }
    const loomzero::Mob* boss = world.FindBoss();
    if (boss == nullptr || boss->poiseMax == 0 || boss->body.facing >= 0 || p.facing <= 0 || !boss->armored || !boss->flying) {
        reason = "검사 배치가 틀렸다: 포대가 나와 등장을 마치지 않았거나 왼쪽을 보지 않거나 장갑·비행이 꺼져 있다";
        return false;
    }
    return true;
}

bool StepUntil(loomzero::World& world, const std::function<bool()>& done, const loomzero::Input& input = Hold(0)) {
    for (int t = 0; t < kTickLimit; ++t) {
        if (done()) {
            return true;
        }
        world.Step(input);
    }
    return done();
}

bool StepUntilTag(loomzero::World& world, std::string_view tag) {
    return StepUntil(world, [&] { return CannonTag(world) == tag; });
}

// 지금 돌고 있는 내려치기가 있으면 끝까지 넘기고 다음 내려치기의 들기(raise_*) 태그까지 돌린다
bool StepUntilNextRaise(loomzero::World& world) {
    if (!StepUntil(world, [&] { return !TagStarts(world, "raise_") && !TagStarts(world, "slam_") && !TagStarts(world, "recover_"); })) {
        return false;
    }
    return StepUntil(world, [&] { return TagStarts(world, "raise_"); });
}

// 샷 한 발이 맞거나 튕기거나 사라질 때까지의 결과
struct ShotOutcome {
    bool fired = false;
    bool deflected = false;
    bool reversed = false;      // 튕긴 샷의 가로 속도가 쏜 쪽과 반대다
    bool regionOpen = false;    // 맞거나 튕긴 틱 끝에 포대의 맞는 부위(MobHurtRegion)가 열려 있었다
    int hpDrop = 0;
    int deflectSparks = 0;
    int deflectSfx = 0;
};

// input 으로 쏜 뒤 그 샷이 맞거나 튕기거나 사라질 때까지 hold 로 돌린다. 앞서 튕겨 나간 샷은 화면에 남아 있어도 되고, 튕기지 않은 샷은 없어야 한다.
// 결과는 불꽃으로 가른다: 튕김 불꽃이 나면 튕긴 것이고 이때 새 샷은 샷 목록 끝에 남아 있다(샷 칸은 순서를 지킨 채 걷힌다). 명중·사그라듦 불꽃이면 맞은 것이다
ShotOutcome FireAndFollow(loomzero::World& world, const loomzero::Input& input, const loomzero::Input& hold) {
    ShotOutcome out;
    const int hp = world.FindBoss()->hp;
    const auto live = [&world] {
        return std::count_if(world.Shots().begin(), world.Shots().end(), [](const loomzero::Shot& s) { return !s.deflected; });
    };
    if (live() != 0) {
        return out;
    }
    std::vector<loomzero::Sfx> sfx = StepSfx(world, input);
    // 쏜 틱에 이미 맞아 사라질 수 있으므로 쏜 것은 샷 소리로 본다
    if (CountSfx(sfx, loomzero::Sfx::Shot) != 1) {
        return out;
    }
    out.fired = true;
    const float facing = static_cast<float>(world.PlayerState().body.facing);
    for (int t = 0; t < kTickLimit; ++t) {
        out.deflectSfx += CountSfx(sfx, loomzero::Sfx::Deflect);
        out.deflectSparks += static_cast<int>(NewSparks(world, loomzero::HitSparkKind::Deflect).size());
        const bool hit = !NewSparks(world, loomzero::HitSparkKind::Shot).empty();
        loomzero::HitBox region;
        if (out.deflectSparks > 0 || hit || live() == 0) {
            out.deflected = out.deflectSparks > 0 && !world.Shots().empty() && world.Shots().back().deflected;
            out.reversed = out.deflected && world.Shots().back().vx * facing < 0.0f;
            out.regionOpen = world.FindBoss() != nullptr && world.MobHurtRegion(*world.FindBoss(), region);
            break;
        }
        sfx = StepSfx(world, hold);
    }
    out.hpDrop = hp - (world.FindBoss() != nullptr ? world.FindBoss()->hp : 0);
    return out;
}

// 실패 메시지용 요약
std::string Describe(const ShotOutcome& o) {
    return "(쏨 " + std::to_string(o.fired) + ", 튕김 " + std::to_string(o.deflected) + ", 반대 " + std::to_string(o.reversed) + ", 부위 " +
           std::to_string(o.regionOpen) + ", 피해 " + std::to_string(o.hpDrop) + ", 불꽃 " + std::to_string(o.deflectSparks) + ", 소리 " +
           std::to_string(o.deflectSfx) + ")";
}

// 서 있는 자리에서 쏜다
ShotOutcome StandingShot(loomzero::World& world) { return FireAndFollow(world, PressShot(), Hold(0)); }

// 서 있는 자리에서 점프해 버스터 높이(BusterY)가 코어 아랫변까지 오른 틱의 다음 틱에 쏜다. 한 틱 오름은 코어 높이보다 작으므로
// 그때 샷 가운데는 코어 높이 안이다. 그 높이까지 오르지 못하면 쏘지 않는다
ShotOutcome JumpShot(loomzero::World& world, const loomzero::HitBox& core) {
    const loomzero::Player& player = world.PlayerState();
    world.Step(PressJump());
    for (int t = 0; t < kTickLimit && loomzero::BusterY(player.body) > Bottom(core) && player.body.vy < 0.0f; ++t) {
        world.Step(Hold(0, true));
    }
    if (loomzero::BusterY(player.body) > Bottom(core)) {
        return {};
    }
    loomzero::Input fire = Hold(0, true);
    fire.shotPressed = true;
    fire.shotHeld = true;
    return FireAndFollow(world, fire, Hold(0, true));
}

// 서 있는 자리에서 점프해 공중 베기 상자(지금 몸통 기준)가 코어 아랫변 위로 올라온 틱에 베고 베기가 끝날 때까지 돌린다. 포대 체력 감소를 돌려준다.
// 그 높이까지 오르지 못하면 -1
int JumpSlash(loomzero::World& world, const loomzero::HitBox& core) {
    const loomzero::Player& player = world.PlayerState();
    const framework::SpriteAnimSet& set = *SheetNamed(world, loomzero::kPlayerSheet);
    const int hp = world.FindBoss()->hp;
    world.Step(PressJump());
    bool high = false;
    for (int t = 0; t < kTickLimit && !high && player.body.vy < 0.0f; ++t) {
        loomzero::HitBox box;
        high = SheetBoxIn(set, "airslash", loomzero::kAttackBox, player.body, false, box) && Top(box) < Bottom(core) - kTuning.shotRadius;
        if (!high) {
            world.Step(Hold(0, true));
        }
    }
    if (!high) {
        return -1;
    }
    loomzero::Input slash = Hold(0, true);
    slash.attackPressed = true;
    world.Step(slash);
    for (int t = 0; t < kTickLimit && (world.IsSwinging() || world.HitstopTicks() > 0); ++t) {
        world.Step(Hold(0, true));
    }
    return hp - world.FindBoss()->hp;
}

// 베기 그림이 끝난 틱에는 스크립트가 아직 베기 상태라 그다음 스크립트 틱까지 입력을 받지 않는다. 그 틈을 넘기는 자리 잡기 틱 수다
constexpr int kSettleTicks = 4;

// 튕기지 않은 샷이 다 사라지고 플레이어가 바닥에 서서 베기·히트스톱이 끝난 뒤 kSettleTicks 더 돌린다(튕겨 나간 샷은 남아도 된다)
bool Settle(loomzero::World& world) {
    const bool settled = StepUntil(world, [&] {
        return std::none_of(world.Shots().begin(), world.Shots().end(), [](const loomzero::Shot& s) { return !s.deflected; }) &&
               world.PlayerState().body.grounded && !world.IsSwinging() && world.HitstopTicks() == 0;
    });
    for (int t = 0; t < kSettleTicks; ++t) {
        world.Step(Hold(0));
    }
    return settled;
}

// 땅 3연타를 한 번 하고 3타가 끝날 때까지 돌린다. 한 틱마다 포대 체력·게이지 감소를 그 틱 전 플레이어 태그·포대 태그와 함께 적는다
struct CannonHit {
    std::string playerTag;
    std::string cannonTag;
    int hpDrop = 0;
    int poiseDrop = 0;
};
bool ComboOnCannon(loomzero::World& world, std::vector<CannonHit>& log, std::string* seen = nullptr) {
    ComboInput combo;
    for (int t = 0; t < kTickLimit && !combo.Done(world); ++t) {
        const loomzero::Mob& boss = *world.FindBoss();
        const int hp = boss.hp;
        const int poise = boss.poise;
        const std::string playerTag(world.PlayerState().anim.animator.Current());
        const std::string cannonTag = CannonTag(world);
        world.Step(combo.Next(world));
        combo.Observe(world);
        if (world.FindBoss() == nullptr) {
            return false;
        }
        if (world.FindBoss()->hp != hp || world.FindBoss()->poise != poise) {
            log.push_back({playerTag, cannonTag, hp - world.FindBoss()->hp, poise - world.FindBoss()->poise});
        }
    }
    if (seen != nullptr) {
        for (const std::string& tag : combo.tags) {
            *seen += tag + " ";
        }
    }
    return combo.Complete();
}

// 두 내려치기 자리 가운데에서 벽 가까운 자리 쪽으로 조금 들어간 x(벽 가까운 자리를 고른다). 거기 서서 오른쪽을 보면 땅 1·2·3타 상자가 모두
// recover_near 에 놓인 주먹에 닿아야 하고, 닿지 않으면 false
bool FistComboSpot(const loomzero::World& world, float& x) {
    loomzero::HitBox fist;
    if (!CannonBox(world, "recover_near", loomzero::kHurtBox, fist)) {
        return false;
    }
    // 서 있는 몸통 가운데에서 땅 베기 상자 오른쪽 끝까지 가장 짧은 거리
    float reach = 1.0e9f;
    for (std::string_view tag : {std::string_view("slash1"), std::string_view("slash2"), loomzero::kComboFinishTag}) {
        loomzero::HitBox box;
        if (!StandingSlashBox(world, tag, 0.0f, box)) {
            return false;
        }
        reach = std::min(reach, Right(box));
    }
    // 가운데에서 벽 가까운 자리 쪽으로 들어가는 자리 잡기 값(픽셀)
    constexpr float kInset = 4.0f;
    const float nearX = SpotX(world, "NEAR_SPOT");
    const float farX = SpotX(world, "FAR_SPOT");
    x = (nearX + farX) * 0.5f + (nearX > farX ? kInset : -kInset);
    return x + reach > Left(fist) && x < Left(fist);
}

// 방 데이터: MidBoss 는 카메라 고정 구역 안에 WallCannon 보스 스폰을 두고, 디버그 진입점과 잠금을 확인할 왼쪽 문이 있다(문은 MidBossGate 와 이어진다).
// 방 텍스트 글자도 WallCannon 보스 스폰이다. 포대 몸통 높이는 스폰 칸 위로 트인 높이(아레나 안쪽 높이)의 절반 이상이다
bool RunMidBossRoomTest(std::string& reason) {
    loomzero::World world;
    if (!MakeCannonWorld(world, reason)) {
        return false;
    }
    const loomzero::Room& room = world.CurrentRoom();
    const loomzero::SpawnPoint& spawn = room.spawns[static_cast<size_t>(room.bossSpawn)];
    const loomzero::Door* door = room.DoorOn(-1);
    const float spawnX = framework::TileCenter(spawn.tx, loomzero::kTileSize);
    const float spawnY = framework::TileCenter(spawn.ty, loomzero::kTileSize);
    if (room.cameraLocks.empty() || room.CameraLockAt(spawnX, spawnY) < 0 || room.entryTx < 0 || door == nullptr || door->target != "MidBossGate") {
        reason = "MidBoss 방에 보스 스폰을 덮는 카메라 고정 구역·진입점·MidBossGate 로 가는 왼쪽 문이 모두 있지 않다";
        return false;
    }
    int open = 0;
    for (int ty = spawn.ty; ty >= 0 && !room.IsSolid(spawn.tx, ty); --ty) {
        ++open;
    }
    const loomzero::Mob& boss = *world.FindBoss();
    if (boss.body.h * 2.0f < static_cast<float>(open * loomzero::kTileSize) || boss.body.h != CannonConst("HEIGHT")) {
        reason = "포대 몸통 높이가 아레나 안쪽 높이의 절반보다 낮거나 스크립트 HEIGHT 와 다르다";
        return false;
    }
    const loomzero::SpawnGlyph* glyph = loomzero::FindSpawnScript(kCannonScript);
    if (glyph == nullptr || !glyph->boss) {
        reason = "스폰 표에 보스 WallCannon 이 없다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 장갑: 코어가 닫힌 동안(맞는 부위 없음) 서서 쏜 샷과 코어 높이로 점프해 쏜 샷은 몸통에 닿아 피해 없이 뒤로 튕기고 튕김 불꽃·소리를 낸다.
// 서서 벤 베기도 몸통에 닿지만 피해가 없다
bool RunMidBossArmorTest(std::string& reason) {
    loomzero::World world;
    if (!MakeCannonWorld(world, reason)) {
        return false;
    }
    loomzero::HitBox core;
    if (!CoreBox(world, core)) {
        reason = "포대 시트 core_fire 태그에 피격 상자가 없다";
        return false;
    }
    // 코어가 닫혀 있는 쉬는 틈(REST) 안에 끝나도록 베기, 서서 쏘기, 점프 샷 순서로 본다
    loomzero::HitBox region;
    StandBeforeBody(world, 2.0f);
    const int hp = world.FindBoss()->hp;
    loomzero::HitBox slash;
    bool touched = false;
    world.Step(PressAttack());
    for (int t = 0; t < kTickLimit && (world.IsSwinging() || world.HitstopTicks() > 0); ++t) {
        touched = touched || (world.PlayerAttackBox(slash) && loomzero::BoxesOverlap(slash, world.FindBoss()->body));
        if (!NewSparks(world, loomzero::HitSparkKind::Saber).empty() || world.MobHurtRegion(*world.FindBoss(), region)) {
            reason = "닫힌 포대 몸통을 벤 베기가 세이버 불꽃을 냈거나 그동안 코어가 열렸다";
            return false;
        }
        world.Step(Hold(0));
    }
    if (!touched || world.FindBoss()->hp != hp) {
        reason = "서서 벤 베기가 포대 몸통에 닿지 않았거나 피해를 줬다";
        return false;
    }
    Settle(world);
    StandBeforeBody(world, 2.0f);
    const ShotOutcome standing = StandingShot(world);
    if (!standing.fired || !standing.deflected || !standing.reversed || standing.regionOpen || standing.hpDrop != 0 || standing.deflectSparks != 1 ||
        standing.deflectSfx != 1) {
        reason = "닫힌 포대 몸통에 서서 쏜 샷이 피해 없이 튕기며 불꽃·소리를 한 번 내지 않았다 " + Describe(standing);
        return false;
    }
    Settle(world);
    StandBeforeBody(world, 2.0f);
    const ShotOutcome jump = JumpShot(world, core);
    if (!jump.fired || !jump.deflected || !jump.reversed || jump.regionOpen || jump.hpDrop != 0) {
        reason = "코어가 닫힌 동안 코어 높이로 점프해 쏜 샷이 피해 없이 튕기지 않았다 " + Describe(jump);
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 코어 높이: 서서 쏜 샷(일반·차지 반지름)과 서서 벤 땅 베기 상자는 코어 아랫변에 닿지 않고, 끝까지 누른 점프의 버스터 높이는 코어 아랫변을 넘는다.
// 탄막으로 코어가 열린 동안 서서 쏜 샷은 코어 아래 몸통에 튕기고, 점프 샷은 일반 샷 피해를 준다. 다음 탄막에서 서서 벤 베기는 피해가 없고 점프 베기는 맞는다
bool RunMidBossCoreTest(std::string& reason) {
    loomzero::World world;
    if (!MakeCannonWorld(world, reason)) {
        return false;
    }
    loomzero::HitBox core;
    if (!CoreBox(world, core)) {
        reason = "포대 시트 core_fire 태그에 피격 상자가 없다";
        return false;
    }
    const float floor = Bottom(world.FindBoss()->body);
    const float shotRadius = std::max(kTuning.shotRadius, kTuning.chargedShotRadius);
    if (floor - kTuning.busterHeight - shotRadius <= Bottom(core) || floor - kTuning.busterHeight - FullJumpRise() >= Bottom(core)) {
        reason = "서서 쏜 샷이 코어 높이에 닿거나 점프한 버스터 높이가 코어에 닿지 않는다";
        return false;
    }
    for (std::string_view tag : {"slash1", "slash2", "slash3", "dashslash"}) {
        loomzero::HitBox box;
        if (!StandingSlashBox(world, tag, 0.0f, box) || Top(box) <= Bottom(core)) {
            reason = "땅 베기 " + std::string(tag) + " 상자가 코어 높이에 닿는다";
            return false;
        }
    }

    loomzero::HitBox region;
    if (!StepUntilTag(world, "core_fire") || !world.MobHurtRegion(*world.FindBoss(), region)) {
        reason = "검사 배치가 틀렸다: 탄막에서 코어가 열리지 않았다";
        return false;
    }
    StandBeforeBody(world, 2.0f);
    const ShotOutcome standing = StandingShot(world);
    if (!standing.fired || !standing.deflected || !standing.regionOpen || standing.hpDrop != 0) {
        reason = "코어가 열린 동안 서서 쏜 샷이 코어 아래 몸통에 튕기지 않았거나 피해를 줬다 " + Describe(standing);
        return false;
    }
    Settle(world);
    StandBeforeBody(world, 2.0f);
    const ShotOutcome jump = JumpShot(world, core);
    if (!jump.fired || jump.deflected || jump.hpDrop != kTuning.shotDamage) {
        reason = "코어가 열린 동안 점프 샷이 코어를 맞히지 않았다 " + Describe(jump);
        return false;
    }

    if (!StepUntil(world, [&] { return CannonTag(world) != "core_fire"; }) || !StepUntilTag(world, "core_fire")) {
        reason = "검사 배치가 틀렸다: 다음 탄막이 오지 않았다";
        return false;
    }
    StandBeforeBody(world, 2.0f);
    const int hp = world.FindBoss()->hp;
    world.Step(PressAttack());
    for (int t = 0; t < kTickLimit && (world.IsSwinging() || world.HitstopTicks() > 0); ++t) {
        world.Step(Hold(0));
    }
    if (world.FindBoss()->hp != hp || !world.MobHurtRegion(*world.FindBoss(), region)) {
        reason = "코어가 열린 동안 서서 벤 베기가 피해를 줬거나 그사이 코어가 닫혔다";
        return false;
    }
    Settle(world);
    StandBeforeBody(world, 2.0f);
    const int jumpSlash = JumpSlash(world, core);
    if (jumpSlash <= 0) {
        reason = "코어가 열린 동안 점프 베기가 코어를 맞히지 않았다(" + std::to_string(jumpSlash) + ", 태그 " + CannonTag(world) + ")";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 내려치기: 플레이어 몸통 가운데에 가까운 자리(벽 가까이 NEAR_SPOT, 아레나 가운데 FAR_SPOT)를 고르고, 내려치는 동안 켜진 공격 상자는 고른 자리 x 를 덮고
// 다른 자리는 덮지 않으며, 그 자리에 선 플레이어는 접촉 피해를 받는다. 벽 가까운 자리 공격 상자와 포대 몸통 사이 틈은 플레이어 몸통 폭보다 좁아
// 포대에 붙어 서서 피할 수 없다
bool RunMidBossSlamTest(std::string& reason) {
    loomzero::World world;
    if (!MakeCannonWorld(world, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    for (const auto& [spot, other, side] : {std::tuple{"NEAR_SPOT", "FAR_SPOT", "near"}, std::tuple{"FAR_SPOT", "NEAR_SPOT", "far"}}) {
        const float x = SpotX(world, spot);
        const float otherX = SpotX(world, other);
        world.MutablePractice().godMode = true;
        Stand(world, x);
        if (!StepUntilNextRaise(world)) {
            reason = "검사 배치가 틀렸다: 내려치기가 오지 않았다";
            return false;
        }
        if (CannonTag(world) != "raise_" + std::string(side)) {
            reason = std::string(spot) + " 자리에 선 플레이어에게 " + CannonTag(world) + " 를 골랐다";
            return false;
        }
        world.MutablePractice().godMode = false;
        const int hp = player.hp;
        bool armed = false;
        bool hit = false;
        if (!StepUntilTag(world, "slam_" + std::string(side))) {
            reason = "들기 뒤에 내려치기 태그가 오지 않았다";
            return false;
        }
        for (int t = 0; t < kTickLimit && CannonTag(world) == "slam_" + std::string(side); ++t) {
            world.Step(Hold(0));
            loomzero::HitBox attack;
            if (world.MobAttackBox(*world.FindBoss(), attack)) {
                armed = true;
                if (x < Left(attack) || x > Right(attack) || (otherX >= Left(attack) && otherX <= Right(attack))) {
                    reason = std::string(side) + " 내려치기 공격 상자가 고른 자리를 덮지 않거나 다른 자리까지 덮는다";
                    return false;
                }
                const loomzero::Body& body = world.FindBoss()->body;
                const float gap = body.facing < 0 ? Left(body) - Right(attack) : Left(attack) - Right(body);
                if (std::string_view(side) == "near" && gap >= player.body.w) {
                    reason = "벽 가까운 자리 공격 상자와 포대 몸통 사이에 플레이어가 설 틈이 있다(" + std::to_string(gap) + ")";
                    return false;
                }
            }
            hit = hit || player.hp != hp;
        }
        if (!armed || !hit || hp - player.hp != world.FindBoss()->contactDamage) {
            reason = std::string(side) + " 내려치기 공격 상자가 켜지지 않았거나 그 자리 플레이어가 접촉 피해를 받지 않았다";
            return false;
        }
        world.MutablePractice().godMode = true;
        Settle(world);
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 확정 딜 타임: 두 자리 내려치기 모두 주먹이 바닥에 놓인 틱(recover_*)에 FIST_DOWN 틱 창이 열리고, 열린 틱부터 남은 틱이 0 이 된 틱까지
// 주먹이 바닥에 놓여 있으며 포대 몸통에 겹쳐 선 플레이어(무적을 끈 채)는 맞지 않는다. 창이 닫힌 다음 틱에 주먹을 거두고(return_*), 겹친 채
// 거두는 동안은 맞지 않으며(접촉 보류) 떨어졌다가 다시 닿으면 접촉 피해를 받는다
bool RunMidBossPunishTest(std::string& reason) {
    loomzero::World world;
    if (!MakeCannonWorld(world, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const auto overlap = [&] {
        const loomzero::Body& b = world.FindBoss()->body;
        world.TeleportPlayer(b.x, Bottom(b) - player.body.h * 0.5f);
    };
    for (const auto& [spot, side] : {std::pair{"NEAR_SPOT", "near"}, std::pair{"FAR_SPOT", "far"}}) {
        world.MutablePractice().godMode = true;
        Stand(world, SpotX(world, spot));
        const std::string recover = std::string("recover_") + side;
        if (!StepUntilNextRaise(world) || CannonTag(world) != std::string("raise_") + side || !StepUntilTag(world, recover)) {
            reason = std::string("검사 배치가 틀렸다: ") + side + " 내려치기의 주먹이 바닥에 놓이지 않았다";
            return false;
        }
        const loomzero::Mob& cannon = *world.FindBoss();
        if (cannon.punishTicks <= 0 || cannon.punishLength != CannonTicks("FIST_DOWN") || player.invulnTicks != 0) {
            reason = std::string(side) + " 주먹이 바닥에 놓인 틱에 FIST_DOWN 틱 확정 딜 타임이 열리지 않았다";
            return false;
        }
        // 김은 바닥에 놓인 주먹(시트 피격 상자) 윗변에서 주먹 폭으로 피어오른다. 1px 은 시트 정수 상자와 스크립트 상수의 반올림 허용치다
        loomzero::HitBox fist;
        const loomzero::World::SteamSource steam = loomzero::World::SteamSourceOf(cannon);
        if (!world.MobHurtRegion(cannon, fist) || std::abs(steam.x - fist.x) > 1.0f || std::abs(steam.y - Top(fist)) > 1.0f ||
            std::abs(steam.width - fist.w) > 1.0f) {
            reason = std::string(side) + " 확정 딜 타임의 김이 바닥에 놓인 주먹 윗변에서 주먹 폭으로 피어오르지 않는다";
            return false;
        }
        world.MutablePractice().godMode = false;
        const int hp = player.hp;
        int window = 1;
        for (int t = 0; t < kTickLimit && cannon.punishTicks > 0; ++t) {
            overlap();
            world.Step(Hold(0));
            ++window;
            if (player.hp != hp || CannonTag(world) != recover) {
                reason = std::string(side) + " 확정 딜 타임 동안 겹쳐 선 플레이어가 맞았거나 주먹이 바닥을 떠났다(지금 " + CannonTag(world) + ")";
                return false;
            }
        }
        if (window != CannonTicks("FIST_DOWN") || !cannon.contactHeld) {
            reason = std::string(side) + " 확정 딜 타임이 FIST_DOWN 틱이 아니거나 겹친 채 닫혀도 접촉 보류가 걸리지 않았다(" + std::to_string(window) + " 틱)";
            return false;
        }
        world.Step(Hold(0));
        const std::string back = std::string("return_") + side;
        if (CannonTag(world) != back) {
            reason = std::string(side) + " 확정 딜 타임이 닫힌 다음 틱에 주먹을 거두지 않았다(다음 " + CannonTag(world) + ")";
            return false;
        }
        for (int t = 0; t < kTickLimit && CannonTag(world) == back; ++t) {
            world.Step(Hold(0));
            if (player.hp != hp) {
                reason = std::string(side) + " 확정 딜 타임이 닫힌 순간 겹쳐 있던 플레이어가 겹친 채 맞았다";
                return false;
            }
        }
        StandBeforeBody(world, 2.0f * loomzero::kTileSize);
        world.Step(Hold(0));
        if (cannon.contactHeld || player.hp != hp) {
            reason = std::string(side) + " 떨어진 판정에서 접촉 보류가 풀리지 않았거나 맞았다";
            return false;
        }
        overlap();
        world.Step(Hold(0));
        if (player.hp != hp - cannon.contactDamage) {
            reason = std::string(side) + " 확정 딜 타임이 닫힌 뒤 떨어졌다가 다시 닿은 플레이어가 접촉 피해를 받지 않았다";
            return false;
        }
        world.MutablePractice().godMode = true;
        Settle(world);
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 주먹: 내려친 뒤 바닥에 놓인 동안(recover_near) 맞는 부위는 벽 가까운 자리를 덮는 주먹이고, 땅 3연타가 세 번 다 맞으며 3타만 게이지를 poiseComboFinish 깎는다
bool RunMidBossFistComboTest(std::string& reason) {
    loomzero::World world;
    if (!MakeCannonWorld(world, reason)) {
        return false;
    }
    float x = 0.0f;
    if (!FistComboSpot(world, x)) {
        reason = "검사 배치가 틀렸다: 주먹에 땅 3연타가 닿으면서 벽 가까운 자리를 고르게 할 자리가 없다";
        return false;
    }
    Stand(world, x);
    if (!StepUntilTag(world, "recover_near")) {
        reason = "벽 가까운 자리 내려치기의 주먹이 바닥에 놓이지 않았다";
        return false;
    }
    loomzero::HitBox region;
    const float nearX = SpotX(world, "NEAR_SPOT");
    if (!world.MobHurtRegion(*world.FindBoss(), region) || nearX < Left(region) || nearX > Right(region)) {
        reason = "바닥에 놓인 주먹의 맞는 부위가 벽 가까운 자리를 덮지 않는다";
        return false;
    }
    std::vector<CannonHit> log;
    if (!ComboOnCannon(world, log)) {
        reason = "검사 배치가 틀렸다: 땅 3연타가 나오지 않았다";
        return false;
    }
    const std::vector<std::string> tags{"slash1", "slash2", std::string(loomzero::kComboFinishTag)};
    const std::vector<int> poise{0, 0, kTuning.poiseComboFinish};
    if (log.size() != tags.size()) {
        reason = "주먹에 맞은 수가 3이 아니다: " + std::to_string(log.size());
        return false;
    }
    for (size_t i = 0; i < log.size(); ++i) {
        if (log[i].playerTag != tags[i] || log[i].cannonTag != "recover_near" || log[i].hpDrop <= 0 || log[i].poiseDrop != poise[i]) {
            reason = log[i].playerTag + " 가 바닥에 놓인 주먹을 맞히지 않았거나 게이지를 다르게 깎았다(" + std::to_string(log[i].poiseDrop) + ")";
            return false;
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 탄막: 코어가 열린 뒤 VOLLEY_GAP 마다 SPREAD_COUNT 발 부채꼴을 VOLLEYS 번 쏘고, 0 부터 세어 홀수 번째 부채꼴은 Hard, 짝수 번째는 Normal 이다.
// 체력이 절반 이하면 VOLLEYS_ANGRY 번 쏜다
bool RunMidBossBarrageTest(std::string& reason) {
    loomzero::World world;
    if (!MakeCannonWorld(world, reason)) {
        return false;
    }
    for (const bool angry : {false, true}) {
        if (angry) {
            const loomzero::Mob& boss = *world.FindBoss();
            world.SetMobHp(CannonIndex(world), boss.maxHp / 2);
        }
        if (!StepUntil(world, [&] { return CannonTag(world) != "core_open"; }) || !StepUntilTag(world, "core_open")) {
            reason = "검사 배치가 틀렸다: 탄막이 시작되지 않았다";
            return false;
        }
        std::vector<int> volleyTicks;
        std::vector<std::vector<loomzero::ShotKind>> volleys;
        for (int t = 0; t < kTickLimit && CannonTag(world) != "core_close"; ++t) {
            const std::vector<loomzero::Sfx> sfx = StepSfx(world, Hold(0));
            const int n = CountSfx(sfx, loomzero::Sfx::EnemyShot);
            if (n == 0) {
                continue;
            }
            const auto& shots = world.EnemyShots();
            std::vector<loomzero::ShotKind> kinds;
            for (size_t i = shots.size() - static_cast<size_t>(std::min<int>(n, static_cast<int>(shots.size()))); i < shots.size(); ++i) {
                kinds.push_back(shots[i].kind);
            }
            volleys.push_back(kinds);
            volleyTicks.push_back(t);
        }
        const int expected = CannonTicks(angry ? "VOLLEYS_ANGRY" : "VOLLEYS");
        if (static_cast<int>(volleys.size()) != expected) {
            reason = std::string(angry ? "체력 절반 이하 " : "") + "탄막 부채꼴 수가 " + std::to_string(volleys.size()) + " 이다(기대 " + std::to_string(expected) + ")";
            return false;
        }
        bool sawHard = false;
        for (size_t v = 0; v < volleys.size(); ++v) {
            const loomzero::ShotKind kind = v % 2 == 1 ? loomzero::ShotKind::Hard : loomzero::ShotKind::Normal;
            if (static_cast<int>(volleys[v].size()) != CannonTicks("SPREAD_COUNT") ||
                std::any_of(volleys[v].begin(), volleys[v].end(), [kind](loomzero::ShotKind k) { return k != kind; })) {
                reason = std::to_string(v) + " 번째 부채꼴의 탄 수나 종류가 다르다";
                return false;
            }
            if (v > 0 && volleyTicks[v] - volleyTicks[v - 1] != CannonTicks("VOLLEY_GAP")) {
                reason = "부채꼴 사이 틱이 VOLLEY_GAP 이 아니다: " + std::to_string(volleyTicks[v] - volleyTicks[v - 1]);
                return false;
            }
            sawHard = sawHard || kind == loomzero::ShotKind::Hard;
        }
        if (!sawHard) {
            reason = "탄막에 Hard 탄이 없다";
            return false;
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 브레이크: 바닥에 놓인 주먹에 땅 3연타를 되풀이해 게이지를 비우면 브레이크에 빠진다. 브레이크 동안 포대는 코어를 연 채(break 태그, 맞는 부위 열림)
// 굳어 탄을 쏘지 않고 공격 상자도 켜지 않는다. 브레이크가 끝나면 패턴을 처음부터 다시 해 쉬는 틱(REST) 뒤 탄막을 연다
bool RunMidBossBreakTest(std::string& reason) {
    loomzero::World world;
    if (!MakeCannonWorld(world, reason)) {
        return false;
    }
    float x = 0.0f;
    if (!FistComboSpot(world, x)) {
        reason = "검사 배치가 틀렸다: 주먹에 땅 3연타가 닿는 자리가 없다";
        return false;
    }
    const loomzero::Mob& boss = *world.FindBoss();
    const int combos = (boss.poiseMax + kTuning.poiseComboFinish - 1) / kTuning.poiseComboFinish;
    for (int i = 0; i < combos && boss.breakTicks == 0; ++i) {
        // 앞 콤보가 끝나도 주먹은 아직 바닥에 있으므로 다음 내려치기를 기다린다
        Settle(world);
        Stand(world, x);
        std::vector<CannonHit> log;
        if (!StepUntilNextRaise(world) || !StepUntilTag(world, "recover_near")) {
            reason = "검사 배치가 틀렸다: " + std::to_string(i) + " 번째 벽 가까운 자리 내려치기가 오지 않았다";
            return false;
        }
        std::string seen;
        if (!ComboOnCannon(world, log, &seen)) {
            reason = "검사 배치가 틀렸다: " + std::to_string(i) + " 번째 주먹 땅 3연타를 하지 못했다(" + seen + ")";
            return false;
        }
    }
    if (world.FindBoss()->breakTicks == 0) {
        reason = "주먹 3연타로 게이지를 비워도 브레이크에 빠지지 않았다";
        return false;
    }
    // 빠진 틱의 Broken 은 다음 스크립트 틱에 받는다. 그 뒤로 브레이크가 끝날 때까지 본다
    world.Step(Hold(0));
    world.Step(Hold(0));
    for (int t = 0; t < kTickLimit && world.FindBoss()->breakTicks > 0; ++t) {
        loomzero::HitBox box;
        if (CannonTag(world) != "break" || !world.MobHurtRegion(*world.FindBoss(), box) || world.MobAttackBox(*world.FindBoss(), box)) {
            reason = "브레이크 중 포대가 코어를 연 채 굳어 있지 않다(태그 " + CannonTag(world) + ")";
            return false;
        }
        if (CountSfx(StepSfx(world, Hold(0)), loomzero::Sfx::EnemyShot) != 0) {
            reason = "브레이크 중 포대가 탄을 쐈다";
            return false;
        }
    }
    int ticks = 0;
    for (; ticks < kTickLimit && CannonTag(world) != "core_open"; ++ticks) {
        world.Step(Hold(0));
    }
    if (CannonTag(world) != "core_open" || ticks > CannonTicks("REST") + kStayTicks) {
        reason = "브레이크가 끝난 뒤 패턴이 탄막부터 다시 시작하지 않았다(" + std::to_string(ticks) + " 틱)";
        return false;
    }
    bool fired = false;
    for (int t = 0; t < kTickLimit && !fired && CannonTag(world) != "core_close"; ++t) {
        fired = CountSfx(StepSfx(world, Hold(0)), loomzero::Sfx::EnemyShot) > 0;
    }
    if (!fired) {
        reason = "브레이크가 끝난 뒤 탄막이 탄을 쏘지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 처치: 포대가 살아 있는 동안 문이 잠기고, 쓰러뜨리면 문이 풀리고 방에 처치가 기록되며 포대는 다시 나오지 않는다
bool RunMidBossDefeatTest(std::string& reason) {
    loomzero::World world;
    if (!MakeCannonWorld(world, reason)) {
        return false;
    }
    const int room = world.FindRoomIndex(kCannonRoom);
    if (!world.DoorsLocked() || world.BossDefeated(room)) {
        reason = "포대가 살아 있는데 문이 잠기지 않았거나 처치가 기록돼 있다";
        return false;
    }
    loomzero::HitBox core;
    if (!CoreBox(world, core) || !StepUntilTag(world, "core_fire")) {
        reason = "검사 배치가 틀렸다: 탄막에서 코어가 열리지 않았다";
        return false;
    }
    world.SetMobHp(CannonIndex(world), kTuning.shotDamage);
    StandBeforeBody(world, 2.0f);
    const ShotOutcome jump = JumpShot(world, core);
    if (!jump.fired || world.FindBoss() != nullptr) {
        reason = "체력이 일반 샷 피해만큼 남은 포대가 코어 점프 샷에 쓰러지지 않았다 " + Describe(jump);
        return false;
    }
    if (world.DoorsLocked() || !world.BossDefeated(room)) {
        reason = "포대를 쓰러뜨렸는데 문이 잠겨 있거나 처치가 기록되지 않았다";
        return false;
    }
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
        if (world.FindBoss() != nullptr) {
            reason = "쓰러뜨린 포대가 다시 나왔다";
            return false;
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

}  // namespace

void RunLoomZeroMidBossTests(int& passed, int& failed) {
    RunTest("LoomZero/midboss_room", RunMidBossRoomTest, passed, failed);
    RunTest("LoomZero/midboss_armor", RunMidBossArmorTest, passed, failed);
    RunTest("LoomZero/midboss_core", RunMidBossCoreTest, passed, failed);
    RunTest("LoomZero/midboss_slam", RunMidBossSlamTest, passed, failed);
    RunTest("LoomZero/midboss_punish", RunMidBossPunishTest, passed, failed);
    RunTest("LoomZero/midboss_fist_combo", RunMidBossFistComboTest, passed, failed);
    RunTest("LoomZero/midboss_barrage", RunMidBossBarrageTest, passed, failed);
    RunTest("LoomZero/midboss_break", RunMidBossBreakTest, passed, failed);
    RunTest("LoomZero/midboss_defeat", RunMidBossDefeatTest, passed, failed);
}
