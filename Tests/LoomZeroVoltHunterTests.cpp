// LoomZero 보스 1 VoltHunter(전격 사냥꾼) 테스트: 실제 스크립트·시트·프로젝트 방 Boss 로 방 데이터, 시트 태그와 공격 상자, 번개 돌진(예고·공격·
// 회복, 벽에서 멈춤, 맞힘, 저스트 대시 회피), 전기 구슬(VOLLEY 차례·조준·뛰어넘기), 전기 파동(모양·뛰어넘기), 점프만으로 구슬 기술 피하기,
// 벽 내려찍기(매달림·조준 자리 착지·착지 불꽃), 돌진 숨 고르기·착지의 확정 딜 타임, 거리에 따른 기술 고르기, 바닥·공중 브레이크와 회복 뒤 재개,
// 2페이즈(과충전, 이어 달리는 돌진, VOLLEY_ANGRY 탄막 뛰어넘기, 이어 하는 내려찍기), 약점(매달린 동안 차지샷), 처치 뒤 문 열림과 기록

#include <functional>
#include <regex>
#include <set>

#include "LoomZeroTestSupport.h"

using namespace loomzero_test;

namespace {

constexpr std::string_view kHunterRoom = "S1Boss";
constexpr std::string_view kHunterScript = "VoltHunter";
// 한 시험이 원하는 기술을 기다리며 넘겨 볼 기술 수의 한계(자리 잡기 값)
constexpr int kMoveTries = 12;

std::string HunterSource() {
    std::ifstream file(fs::path(LOOM_LOOMZERO_DIR) / "Scripts" / "Bosses" / (std::string(kHunterScript) + ".loom"), std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
}

float HunterConst(std::string_view name) { return ScriptNumber(kHunterScript, name); }
int HunterTicks(std::string_view name) { return ScriptInt(kHunterScript, name); }

enum class Move { None, Dash, Orbs, Slam };

// enum VoltMove 의 멤버를 맨 바깥 상수로 옮기는 탐침. 모듈은 스크립트 enum 을 남기지 않으므로 이것을 더해 컴파일해 멤버 값을 읽는다
constexpr std::string_view kMoveProbe =
    "const int PROBE_VOLT_DASH = VoltMove.Dash;\nconst int PROBE_VOLT_ORBS = VoltMove.Orbs;\nconst int PROBE_VOLT_SLAM = VoltMove.Slam;\n";

// VoltMove 값의 기술. 멤버가 아니면 None
Move MoveOfValue(int64_t value) {
    const std::pair<const char*, Move> members[] = {{"PROBE_VOLT_DASH", Move::Dash}, {"PROBE_VOLT_ORBS", Move::Orbs}, {"PROBE_VOLT_SLAM", Move::Slam}};
    for (const auto& [probe, move] : members) {
        const loom::ConstantInfo* c = ScriptConstant({}, probe, kMoveProbe);
        if (c != nullptr && c->type == loom::ValueType::Int && c->value.integer == value) {
            return move;
        }
    }
    return Move::None;
}

// 스크립트의 VoltMove 순서 표(NEAR_ORDER·FAR_ORDER)의 칸마다 기술. 표가 없으면 빈 목록이다
std::vector<Move> HunterOrder(std::string_view name) {
    std::vector<Move> out;
    for (const int64_t value : ScriptInts(kHunterScript, name)) {
        out.push_back(MoveOfValue(value));
    }
    return out;
}

const char* MoveName(Move move) {
    switch (move) {
    case Move::Dash: return "Dash";
    case Move::Orbs: return "Orbs";
    case Move::Slam: return "Slam";
    default: return "None";
    }
}

std::string HunterTag(const loomzero::World& world) {
    const loomzero::Mob* boss = world.FindBoss();
    return boss != nullptr ? std::string(boss->anim.animator.Current()) : std::string();
}

// 거리 맞추기(쉬는 틈) 동안의 기본 태그
bool RestTag(std::string_view tag) { return tag == "idle" || tag == "walk" || tag == "air"; }

// 기술의 첫 예고 태그. 전기 구슬은 VOLLEY 칸마다 구슬(orb_charge)이나 파동(wave_charge)을 예고한다
Move TelegraphMove(std::string_view tag) {
    if (tag == "crouch") {
        return Move::Dash;
    }
    if (tag == "orb_charge" || tag == "wave_charge") {
        return Move::Orbs;
    }
    return tag == "leap" ? Move::Slam : Move::None;
}

const loomzero::Mob& Hunter(const loomzero::World& world) { return *world.FindBoss(); }

size_t HunterIndex(const loomzero::World& world) { return static_cast<size_t>(BossIndex(world)); }

// 아레나 바닥(방 맨 아래 줄의 윗면) 높이
float FloorTop(const loomzero::World& world) { return static_cast<float>((world.CurrentRoom().height - 1) * kTileSize); }

// 높이 y 의 줄에서 x 에서 side 쪽으로 처음 만나는 고체 칸(문 포함)의 안쪽 면(월드 픽셀)
float WallEdge(const loomzero::Room& room, float x, float y, int side) {
    const int ty = static_cast<int>(std::floor(y / static_cast<float>(kTileSize)));
    int tx = static_cast<int>(std::floor(x / static_cast<float>(kTileSize)));
    while (!room.IsSolid(tx, ty)) {
        tx += side;
    }
    return static_cast<float>((side < 0 ? tx + 1 : tx) * kTileSize);
}

// 플레이어 몸통 가운데 x 를 x 에 두고 발을 아레나 바닥에 세운다
void Stand(loomzero::World& world, float x) {
    const loomzero::Body& p = world.PlayerState().body;
    PlacePlayer(world, x - p.w * 0.5f, FloorTop(world) - p.h);
}

// 플레이어를 x 에 세우고 dir 쪽을 보게 한다. 다른 쪽을 보고 있으면 한 틱 dir 로 돌린 뒤 다시 x 에 세운다
bool StandFacing(loomzero::World& world, float x, int dir) {
    Stand(world, x);
    if (world.PlayerState().body.facing != dir) {
        world.Step(Hold(dir));
        Stand(world, x);
    }
    return world.PlayerState().body.facing == dir;
}

// 플레이어를 피격 판정의 dir 반대쪽 끝(보스 쪽 끝)이 edge 에 오게 세운다. 지금 프레임의 피격 판정으로 잰다
void StandHurtEdgeAt(loomzero::World& world, float edge, int dir) {
    const loomzero::Player& p = world.PlayerState();
    const loomzero::HitBox hurt = world.PlayerHurtBox();
    const float near = dir > 0 ? Left(hurt) : Right(hurt);
    Stand(world, p.body.x + edge - near);
}

// 거리 맞추기 범위: 이 거리에 세우면 보스는 달려오지도 물러나지도 않고, far 는 NEAR_RANGE 밖·near 는 안이다
float FarGap() { return (HunterConst("NEAR_RANGE") + HunterConst("KEEP_FAR")) * 0.5f; }
float NearGap() { return (HunterConst("KEEP_NEAR") + HunterConst("NEAR_RANGE")) * 0.5f; }

// 보스 몸통 가운데에서 가로로 gap 떨어진 바닥에 플레이어를 세운다. 방 가운데 쪽(넓은 쪽)에 세운다
void KeepGap(loomzero::World& world, float gap) {
    const loomzero::Mob& boss = Hunter(world);
    const float side = boss.body.x < world.CurrentRoom().PixelWidth() * 0.5f ? 1.0f : -1.0f;
    Stand(world, boss.body.x + side * gap);
}

// 프로젝트 방 Boss 에 들어가 보스가 등장 연출을 마치고 브레이크 게이지를 달 때까지(싸움 시작) 돌린다. 플레이어는 무적(godMode)이다
bool MakeHunterWorld(loomzero::World& world, std::string& reason) {
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) || !world.LoadRoomDirectory(fs::path(LOOM_LOOMZERO_DIR) / "Rooms", err) ||
        !world.LoadSprites(LoomZeroAssets(), err)) {
        reason = err;
        return false;
    }
    const int room = world.FindRoomIndex(kHunterRoom);
    if (room < 0) {
        reason = "S1Boss 방이 없다";
        return false;
    }
    world.MutablePractice().godMode = true;
    world.WarpToRoom(room);
    const loomzero::Room& r = world.CurrentRoom();
    if (r.bossSpawn < 0 || r.spawns[static_cast<size_t>(r.bossSpawn)].script != kHunterScript) {
        reason = "S1Boss 방의 보스 스폰이 VoltHunter 가 아니다";
        return false;
    }
    if (!StepUntilGrounded(world, Hold(0)) || world.FindBoss() == nullptr || Hunter(world).poiseMax != 0) {
        reason = "검사 배치가 틀렸다: 플레이어가 바닥에 서기 전에 등장 연출이 끝났거나 보스가 나오지 않았다";
        return false;
    }
    for (int t = 0; t < kTickLimit && Hunter(world).poiseMax == 0; ++t) {
        world.Step(Hold(0));
    }
    if (Hunter(world).poiseMax == 0) {
        reason = "보스가 등장 연출을 마치고 브레이크 게이지를 달지 않았다";
        return false;
    }
    return true;
}

// 보스 기술을 차례로 읽는다. 예고 태그로 바뀐 틱에 새 기술로 센다. 전기 구슬은 탄막 표(1페이즈 VOLLEY, 2페이즈 VOLLEY_ANGRY) 칸 수만큼
// 예고(구슬·파동)를 이어 쓰므로 첫 예고만 센다
struct MoveReader {
    explicit MoveReader(bool angry = false) : volley(ScriptInts(kHunterScript, angry ? "VOLLEY_ANGRY" : "VOLLEY").size()) {}
    size_t volley;
    size_t chargesLeft = 0;
    std::string last;
    Move Read(const std::string& tag) {
        Move started = Move::None;
        if (tag != last) {
            const Move m = TelegraphMove(tag);
            if (m == Move::Orbs && chargesLeft > 0) {
                --chargesLeft;
            } else if (m != Move::None) {
                started = m;
                chargesLeft = m == Move::Orbs ? volley - 1 : 0;
            }
        }
        last = tag;
        return started;
    }
};

// 쉬는 틈(기본 태그)이면 틱마다 rest 를 부르며 다음 기술이 시작될 때까지 돌린다. 시작된 기술(한계 안에 없으면 None)
Move StepUntilMove(loomzero::World& world, MoveReader& reader, const std::function<void()>& rest) {
    for (int t = 0; t < kTickLimit; ++t) {
        if (world.FindBoss() == nullptr) {
            return Move::None;
        }
        if (rest && RestTag(HunterTag(world))) {
            rest();
        }
        world.Step(Hold(0));
        const Move m = reader.Read(HunterTag(world));
        if (m != Move::None) {
            return m;
        }
    }
    return Move::None;
}

bool StepUntilMoveIs(loomzero::World& world, MoveReader& reader, Move want, const std::function<void()>& rest) {
    for (int i = 0; i < kMoveTries; ++i) {
        const Move m = StepUntilMove(world, reader, rest);
        if (m == want) {
            return true;
        }
        if (m == Move::None) {
            return false;
        }
    }
    return false;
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

// 지금 태그가 이어지는 동안 돌려 이어진 틱 수를 센다(이미 본 지금 틱을 1 로 센다). 틱마다 Step 전에 each 를 불러 false 면 -1 이다
int CountTag(loomzero::World& world, const std::function<bool()>& each) {
    const std::string tag = HunterTag(world);
    int ticks = 0;
    while (ticks < kTickLimit && HunterTag(world) == tag) {
        ++ticks;
        if (each && !each()) {
            return -1;
        }
        world.Step(Hold(0));
    }
    return ticks;
}

// 보스 공격 상자가 지금 켜져 있는지
bool Armed(const loomzero::World& world) {
    loomzero::HitBox box;
    return world.MobAttackBox(Hunter(world), box);
}

// 보스가 보는 쪽(dir)으로 몸통이나 켜진 공격 상자가 닿는 가장 먼 가로 자리
float HazardFront(const loomzero::World& world, int dir) {
    const loomzero::Body& b = Hunter(world).body;
    float front = dir > 0 ? Right(b) : Left(b);
    loomzero::HitBox box;
    if (world.MobAttackBox(Hunter(world), box)) {
        front = dir > 0 ? std::max(front, Right(box)) : std::min(front, Left(box));
    }
    return front;
}

// 시트 tag 의 공격 상자가 몸통(너비 w) 앞끝보다 앞으로 나가는 가장 큰 거리(오른쪽을 볼 때 피벗 기준 상자로 잰다). 켜진 프레임이 없으면 0
float AttackReach(const framework::SpriteAnimSet& set, std::string_view tag, float w) {
    const int clip = set.FindClip(tag);
    const int box = set.FindBox(loomzero::kAttackBox);
    float reach = 0.0f;
    if (clip < 0 || box < 0) {
        return reach;
    }
    const framework::AnimClip& c = set.clips[static_cast<size_t>(clip)];
    for (int f = c.from; f <= c.to; ++f) {
        framework::AnimRect r;
        if (framework::AnimBoxAt(set, box, f, false, false, r)) {
            reach = std::max(reach, static_cast<float>(r.x + r.w) - w * 0.5f);
        }
    }
    return reach;
}

// 이번 틱 새로 생긴 적 탄(쏜 순서). before 는 Step 전 적 탄 수
std::vector<loomzero::EnemyShot> NewShots(const loomzero::World& world, size_t before) {
    const auto& shots = world.EnemyShots();
    return before < shots.size() ? std::vector<loomzero::EnemyShot>(shots.begin() + static_cast<std::ptrdiff_t>(before), shots.end())
                                 : std::vector<loomzero::EnemyShot>{};
}

// 낮은 탄: 원 아래끝이 바닥 위 반지름 안에 있다(바닥에 닿지 않아 지워지지 않고 바닥을 따라간다)
bool LowShot(const loomzero::EnemyShot& s, float floorTop) {
    const float clear = floorTop - (s.y + s.radius);
    return clear >= 0.0f && clear < s.radius;
}

// 방 데이터: 프로젝트 방 Boss 의 보스 스폰은 VoltHunter 이다. 왼쪽 끝 열은 벽과 문(들어오는 문), 오른쪽 끝 열은 벽으로 바닥에서 천장까지 막혔고,
// 안쪽 바닥은 평평하며 방 전체가 카메라 고정 구역이다. 안쪽 칸마다 천장이 바닥에서 매달림 높이(CLING_HEIGHT)에 몸통 키(HEIGHT)를 더한 것보다 높다
bool RunHunterRoomTest(std::string& reason) {
    loomzero::World world;
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) ||
        !world.LoadRoomDirectory(fs::path(LOOM_LOOMZERO_DIR) / "Rooms", err)) {
        reason = err;
        return false;
    }
    const loomzero::Room* room = FindRoom(world, kHunterRoom);
    if (room == nullptr || room->bossSpawn < 0 || room->spawns[static_cast<size_t>(room->bossSpawn)].script != kHunterScript) {
        reason = "S1Boss 방이 없거나 보스 스폰이 VoltHunter 가 아니다";
        return false;
    }
    const int floorRow = room->height - 1;
    for (int ty = 0; ty < floorRow; ++ty) {
        if (!room->IsSolid(0, ty) || !room->IsWall(room->width - 1, ty)) {
            reason = "양옆 끝 열이 바닥에서 천장까지 막히지 않았다(줄 " + std::to_string(ty) + ")";
            return false;
        }
    }
    if (room->DoorOn(-1) == nullptr || room->DoorOn(1) != nullptr) {
        reason = "S1Boss 방은 왼쪽 문 하나만 가져야 한다";
        return false;
    }
    const float need = HunterConst("CLING_HEIGHT") + HunterConst("HEIGHT");
    const float floorTop = static_cast<float>(floorRow * kTileSize);
    for (int tx = 1; tx < room->width - 1; ++tx) {
        if (!room->IsWall(tx, floorRow) || room->IsSolid(tx, floorRow - 1)) {
            reason = "안쪽 바닥이 평평하지 않다(열 " + std::to_string(tx) + ")";
            return false;
        }
        int ty = floorRow - 1;
        while (ty >= 0 && !room->IsSolid(tx, ty)) {
            --ty;
        }
        if (floorTop - static_cast<float>((ty + 1) * kTileSize) < need) {
            reason = "천장이 벽 내려찍기 매달림 높이보다 낮다(열 " + std::to_string(tx) + ")";
            return false;
        }
    }
    const bool covered = std::any_of(room->cameraLocks.begin(), room->cameraLocks.end(), [&](const loomzero::CameraLock& lock) {
        return lock.tx <= 0 && lock.ty <= 0 && lock.tx + lock.w >= room->width && lock.ty + lock.h >= room->height;
    });
    if (!covered) {
        reason = "카메라 고정 구역이 방 전체를 덮지 않는다";
        return false;
    }
    return true;
}

// 시트: 스크립트가 트는 태그와 기본 태그(idle·walk·air)가 모두 있다. 공격 상자는 번개 돌진(dash)과 급강하(dive)의 모든 프레임에서만 켜지고,
// 예고 태그(crouch·orb_charge·wave_charge·aim·overcharge)는 깜빡이도록 프레임이 둘 이상이다
bool RunHunterSheetTest(std::string& reason) {
    loomzero::World world;
    std::string err;
    if (!world.LoadSprites(LoomZeroAssets(), err)) {
        reason = err;
        return false;
    }
    const framework::SpriteAnimSet* set = SheetNamed(world, kHunterScript);
    if (set == nullptr) {
        reason = "VoltHunter 시트가 없다";
        return false;
    }
    std::set<std::string> tags = {"idle", "walk", "air"};
    const std::string text = HunterSource();
    const std::regex anim(R"re((?:Loop|Play|Wait)Anim\("(\w+)"\))re");
    for (std::sregex_iterator it(text.begin(), text.end(), anim), end; it != end; ++it) {
        tags.insert((*it)[1].str());
    }
    for (const std::string& tag : tags) {
        if (set->FindClip(tag) < 0) {
            reason = "시트에 스크립트가 쓰는 태그 " + tag + " 가 없다";
            return false;
        }
    }
    const int box = set->FindBox(loomzero::kAttackBox);
    if (box < 0) {
        reason = "시트에 공격 상자가 없다";
        return false;
    }
    for (const framework::AnimClip& clip : set->clips) {
        const bool attack = clip.name == "dash" || clip.name == "dive";
        for (int f = clip.from; f <= clip.to; ++f) {
            framework::AnimRect r;
            if (framework::AnimBoxAt(*set, box, f, false, false, r) != attack) {
                reason = "공격 상자가 " + clip.name + " 의 프레임 " + std::to_string(f) + " 에서 " + (attack ? "꺼져" : "켜져") + " 있다";
                return false;
            }
        }
    }
    for (const char* tag : {"crouch", "orb_charge", "wave_charge", "aim", "overcharge"}) {
        const framework::AnimClip& clip = set->clips[static_cast<size_t>(set->FindClip(tag))];
        if (clip.to <= clip.from) {
            reason = std::string("예고 태그 ") + tag + " 의 프레임이 하나뿐이라 깜빡이지 않는다";
            return false;
        }
    }
    return true;
}

// 번개 돌진: 웅크림(crouch) 예고는 DASH_TELEGRAPH 틱 동안 공격 상자 없이 제자리에 있다. 돌진(dash) 동안은 공격 상자를 켜고 틱마다 DASH_SPEED 를
// 넘지 않게 보는 쪽으로 나아가며 길에 선 플레이어를 접촉 피해(DAMAGE)로 한 번 맞힌다. DASH_DISTANCE 안에 벽이 있으면 벽에 붙어 멈추고,
// DASH_RECOVER 틱 동안 공격 상자 없이 제자리에서 숨을 고른 뒤(recover, 확정 딜 타임은 volt_punish 가 본다) 거리 맞추기로 돌아간다
bool RunHunterDashTest(std::string& reason) {
    loomzero::World world;
    if (!MakeHunterWorld(world, reason)) {
        return false;
    }
    const float distance = HunterConst("DASH_DISTANCE");
    const float speed = framework::PerTick(HunterConst("DASH_SPEED"));
    const int damage = static_cast<int>(HunterConst("DAMAGE"));
    const float far = FarGap();
    MoveReader reader;
    const loomzero::Player& player = world.PlayerState();
    for (int tries = 0; tries < kMoveTries; ++tries) {
        if (!StepUntilMoveIs(world, reader, Move::Dash, [&] { KeepGap(world, far); })) {
            reason = "검사 배치가 틀렸다: 번개 돌진이 오지 않았다";
            return false;
        }
        const loomzero::Body& b = Hunter(world).body;
        const int dir = b.facing;
        const float front = dir > 0 ? Right(b) : Left(b);
        const float wall = WallEdge(world.CurrentRoom(), b.x, b.y, dir);
        const float ahead = (wall - front) * static_cast<float>(dir);
        // 거리로 멈추는 돌진이거나 플레이어를 세울 자리가 없으면 다음 돌진을 기다린다
        if (ahead > distance || ahead < 2.0f * (player.body.w + 4.0f * speed)) {
            continue;
        }
        const float x0 = b.x;
        Stand(world, front + static_cast<float>(dir) * ahead * 0.5f);
        world.MutablePractice().godMode = false;
        const int hp = player.hp;
        const int crouch = CountTag(world, [&] { return !Armed(world) && std::fabs(b.x - x0) <= kEps && player.hp == hp; });
        if (crouch != HunterTicks("DASH_TELEGRAPH") || HunterTag(world) != "dash") {
            reason = "웅크림 예고가 공격 상자 없이 제자리에서 DASH_TELEGRAPH 틱 이어진 뒤 돌진하지 않았다(" + std::to_string(crouch) + " 틱, 다음 " +
                     HunterTag(world) + ")";
            return false;
        }
        float prev = b.x;
        bool slow = false;
        int frozen = 0;  // 맞힌 히트스톱으로 멈춘 틱
        const int dash = CountTag(world, [&] {
            frozen += world.HitstopTicks() > 0 ? 1 : 0;
            const float step = (b.x - prev) * static_cast<float>(dir);
            slow = slow || step < -kEps || step > speed + kEps;
            prev = b.x;
            if (player.hp < hp) {
                world.MutablePractice().godMode = true;
            }
            return Armed(world);
        });
        if (dash < 0 || slow || HunterTag(world) != "recover") {
            reason = "돌진이 공격 상자를 켠 채 DASH_SPEED 로 나아간 뒤 숨 고르기로 넘어가지 않았다";
            return false;
        }
        const float stop = dir > 0 ? Right(b) : Left(b);
        const float moving = static_cast<float>(dash - frozen);
        if (std::fabs(stop - wall) > kEps || std::fabs(b.x - x0) >= distance || moving < ahead / speed || moving > ahead / speed + 2.0f) {
            reason = "DASH_DISTANCE 안의 벽에 붙어 멈추지 않았다(멈춘 끝 " + std::to_string(stop) + ", 벽 " + std::to_string(wall) + ", " + std::to_string(dash) +
                     " 틱, 히트스톱 " + std::to_string(frozen) + ")";
            return false;
        }
        if (player.hp != hp - damage) {
            reason = "길에 선 플레이어를 돌진이 접촉 피해로 한 번 맞히지 않았다(체력 " + std::to_string(hp) + " -> " + std::to_string(player.hp) + ")";
            return false;
        }
        world.MutablePractice().godMode = true;
        const float rest = b.x;
        const int recover = CountTag(world, [&] { return !Armed(world) && std::fabs(b.x - rest) <= kEps; });
        if (recover != HunterTicks("DASH_RECOVER") || !RestTag(HunterTag(world))) {
            reason = "숨 고르기가 공격 상자 없이 제자리에서 DASH_RECOVER 틱 이어진 뒤 거리 맞추기로 돌아가지 않았다(" + std::to_string(recover) + " 틱, 다음 " +
                     HunterTag(world) + ")";
            return false;
        }
        return NoRuntimeErrors(world.RuntimeErrors(), reason);
    }
    reason = "검사 배치가 틀렸다: DASH_DISTANCE 안에 벽이 있는 번개 돌진이 오지 않았다";
    return false;
}

// 저스트 대시: 돌진해 오는 보스 쪽으로 회피 창 한가운데쯤에서 닿게 대시를 누르면 저스트 대시에 성공하고(Dodge 소리, 피해 없음),
// 성공 무적이 켜지며 충전은 생기지 않고, 보스가 지나가 멈출 때까지 맞지 않는다
bool RunHunterJustDashTest(std::string& reason) {
    if (!kTuning.justDash) {
        reason = "검사 배치가 틀렸다: 저스트 대시 기능이 꺼져 있다";
        return false;
    }
    loomzero::World world;
    if (!MakeHunterWorld(world, reason)) {
        return false;
    }
    const float bossStep = framework::PerTick(HunterConst("DASH_SPEED"));
    const float approach = (bossStep + framework::PerTick(kTuning.dashSpeed)) * static_cast<float>(kTuning.justDashWindowTicks) * 0.5f;
    const float far = FarGap();
    MoveReader reader;
    const loomzero::Player& player = world.PlayerState();
    const framework::SpriteAnimSet& set = *Hunter(world).anim.animator.Set();
    for (int tries = 0; tries < kMoveTries; ++tries) {
        if (!StepUntilMoveIs(world, reader, Move::Dash, [&] { KeepGap(world, far); })) {
            reason = "검사 배치가 틀렸다: 번개 돌진이 오지 않았다";
            return false;
        }
        const loomzero::Body& b = Hunter(world).body;
        const int dir = b.facing;
        const float front = dir > 0 ? Right(b) : Left(b);
        const float start = AttackReach(set, "dash", b.w) + approach + 6.0f * bossStep;
        const float ahead = (WallEdge(world.CurrentRoom(), b.x, b.y, dir) - front) * static_cast<float>(dir);
        if (ahead < start + 2.0f * player.body.w) {
            continue;
        }
        if (!StandFacing(world, front + static_cast<float>(dir) * (start + player.body.w), -dir)) {
            reason = "검사 배치가 틀렸다: 플레이어가 보스 쪽을 보지 않는다";
            return false;
        }
        StandHurtEdgeAt(world, front + static_cast<float>(dir) * start, dir);
        world.MutablePractice().godMode = false;
        const int hp = player.hp;
        const auto gap = [&] {
            const loomzero::HitBox hurt = world.PlayerHurtBox();
            return ((dir > 0 ? Left(hurt) : Right(hurt)) - HazardFront(world, dir)) * static_cast<float>(dir);
        };
        if (!StepUntil(world, [&] { return HunterTag(world) == "dash" && gap() <= approach; }) || player.hp != hp || player.charge != loomzero::ChargeLevel::None) {
            reason = "검사 배치가 틀렸다: 돌진이 다가오기 전에 맞았거나 충전이 있다";
            return false;
        }
        loomzero::Input input = PressDash(-dir);
        int judgement = 0;
        std::vector<loomzero::Sfx> sfx;
        for (judgement = 1; judgement < kTickLimit; ++judgement) {
            sfx = StepSfx(world, input);
            input = Hold(0);
            if (CountSfx(sfx, loomzero::Sfx::Dodge) > 0 || player.hp != hp || player.dashTicks == 0) {
                break;
            }
        }
        if (CountSfx(sfx, loomzero::Sfx::Dodge) != 1 || player.hp != hp || judgement > kTuning.justDashWindowTicks) {
            reason = "회피 창 안에 돌진에 닿게 누른 대시가 저스트 대시에 성공하지 않았다(판정 " + std::to_string(judgement) + "): " + SfxList(sfx);
            return false;
        }
        for (int t = 0; t < kTickLimit && world.HitstopTicks() > 0; ++t) {
            world.Step(Hold(0));
        }
        sfx = StepSfx(world, Hold(0));
        if (player.dodgeInvulnTicks <= 0 || player.charge != loomzero::ChargeLevel::None || CountSfx(sfx, loomzero::Sfx::ChargeReady) != 0) {
            reason = "돌진을 저스트 대시로 피했는데 히트스톱이 끝난 첫 틱에 성공 무적이 없거나 충전이 생겼다(충전 " + ChargeName(player.charge) + ")";
            return false;
        }
        if (!StepUntil(world, [&] { return HunterTag(world) != "dash"; }) || player.hp != hp) {
            reason = "저스트 대시로 피한 돌진이 지나가는 동안 맞았다";
            return false;
        }
        world.MutablePractice().godMode = true;
        return NoRuntimeErrors(world.RuntimeErrors(), reason);
    }
    reason = "검사 배치가 틀렸다: 플레이어를 세울 자리가 있는 번개 돌진이 오지 않았다";
    return false;
}

// 쉬는 틈마다 플레이어를 FarGap 에 세우며 보스 태그가 tag 가 될 때까지 돌린다
bool StepUntilTagKeeping(loomzero::World& world, std::string_view tag) {
    const float far = FarGap();
    for (int t = 0; t < kTickLimit; ++t) {
        if (HunterTag(world) == tag) {
            return true;
        }
        if (RestTag(HunterTag(world))) {
            KeepGap(world, far);
        }
        world.Step(Hold(0));
    }
    return HunterTag(world) == tag;
}

// 보스 몸통 가운데에서 이번 틱에 낸 낮은 Hard 전기 불꽃(SPARK_SPEED, 가운데에서 한 틱 이동 안)을 쪽마다 센다. 같은 틱에 다른 적 탄이 지워져도
// 쏜 순서로 자르지 않고 자리로 가려낸다
void CountFreshSparks(const loomzero::World& world, int& left, int& right) {
    const loomzero::Body& b = Hunter(world).body;
    const float floorTop = FloorTop(world);
    const float sparkSpeed = HunterConst("SPARK_SPEED");
    left = 0;
    right = 0;
    for (const loomzero::EnemyShot& s : world.EnemyShots()) {
        if (s.kind == loomzero::ShotKind::Hard && s.look == loomzero::ShotLook::Volt && s.vy == 0.0f && LowShot(s, floorTop) &&
            std::fabs(std::fabs(s.vx) - sparkSpeed) <= kEps && std::fabs(s.x - b.x) <= framework::PerTick(sparkSpeed) + kEps) {
            (s.vx < 0.0f ? left : right)++;
        }
    }
}

// 2페이즈 체력: 남은 체력이 이 값 이하이면 다음 기술 전에 과충전한다(최대 체력의 ANGRY_HP_PERCENT 퍼센트, 내림)
int AngryHp(const loomzero::World& world) { return Hunter(world).maxHp * HunterTicks("ANGRY_HP_PERCENT") / 100; }

// 싸움을 시작한 보스의 체력을 2페이즈 체력으로 깎아, 첫 기술을 마친 뒤의 과충전(overcharge)과 방전(wave_slam)을 지나 2페이즈 쉬는 틈에 들 때까지
// 돌린다. 쉬는 틈에는 플레이어를 FarGap 에 세운다
bool MakeAngryHunterWorld(loomzero::World& world, std::string& reason) {
    if (!MakeHunterWorld(world, reason)) {
        return false;
    }
    world.DamageMob(HunterIndex(world), Hunter(world).hp - AngryHp(world));
    if (!StepUntilTagKeeping(world, "overcharge") ||
        !StepUntil(world, [&] { return HunterTag(world) != "overcharge" && HunterTag(world) != "wave_slam"; }) || !RestTag(HunterTag(world))) {
        reason = "검사 배치가 틀렸다: 2페이즈 체력으로 깎은 보스가 과충전을 마치고 쉬는 틈에 들지 않았다(" + HunterTag(world) + ")";
        return false;
    }
    return true;
}

// 기본 태그(거리 맞추기)인 동안 플레이어를 FarGap 에 세우며 돌려 이어진 틱 수를 센다(이미 본 지금 틱을 1 로 센다). 그 뒤 기술 예고로 넘어가지
// 않으면 -1 이다
int CountRest(loomzero::World& world) {
    const float far = FarGap();
    int ticks = 0;
    while (ticks < kTickLimit && RestTag(HunterTag(world))) {
        ++ticks;
        KeepGap(world, far);
        world.Step(Hold(0));
    }
    return TelegraphMove(HunterTag(world)) != Move::None ? ticks : -1;
}

// 전기 구슬 기술의 탄 한 발을 쏠 때까지 돌린다. 예고 태그 charge(구슬 orb_charge·파동 wave_charge)에 들어간 틱에 플레이어를 보스 몸통에서
// gap 떨어진 방 가운데 쪽 바닥에 보스 쪽을 보고 세우고 예고 틱 수를 센다. 예고가 끝난 틱에 탄 하나가 생겨야 하고, 그 탄 말고 날고 있는
// 적 탄이 있으면(앞서 쏜 탄이 아직 플레이어에 닿지 않았다) 다음 예고를 기다린다
bool StepUntilVolley(loomzero::World& world, std::string_view charge, float gap, int& telegraph, loomzero::EnemyShot& shot,
                     std::string& reason) {
    const std::string tag(charge);
    for (int tries = 0; tries < kMoveTries * 4; ++tries) {
        if (!StepUntilTagKeeping(world, charge)) {
            break;
        }
        const loomzero::Body& b = Hunter(world).body;
        const int side = b.x < world.CurrentRoom().PixelWidth() * 0.5f ? 1 : -1;
        const bool turn = world.PlayerState().body.facing != -side;
        if (!StandFacing(world, b.x + static_cast<float>(side) * gap, -side)) {
            reason = "검사 배치가 틀렸다: 플레이어가 보스 쪽을 보지 않는다";
            return false;
        }
        // 이미 본 지금 틱과 StandFacing 이 돌린 틱도 예고 틱으로 센다
        telegraph = 1 + (turn && HunterTag(world) == tag ? 1 : 0);
        size_t before = world.EnemyShots().size();
        while (telegraph < kTickLimit && HunterTag(world) == tag) {
            before = world.EnemyShots().size();
            world.Step(Hold(0));
            telegraph += HunterTag(world) == tag ? 1 : 0;
        }
        const std::vector<loomzero::EnemyShot> fired = NewShots(world, before);
        if (fired.size() != 1) {
            reason = tag + " 예고가 끝난 틱에 탄 한 발이 나오지 않았다(" + std::to_string(fired.size()) + " 발)";
            return false;
        }
        if (world.EnemyShots().size() != 1) {
            continue;
        }
        shot = fired.front();
        return true;
    }
    reason = "검사 배치가 틀렸다: 다른 탄이 없을 때의 " + tag + " 예고가 오지 않았다";
    return false;
}

// 끝까지 누른 점프의 체공 틱(점프 속도와 중력의 연속 근사)
float AirTicks() { return 2.0f * kTuning.jumpSpeed / kTuning.gravity / PerTick(1.0f); }

// 적 탄 s 의 앞끝에서 지금 피격 판정까지 가로 틈. 피격 판정 쪽으로 오지 않거나 이미 닿았으면 음수다
float GapToHurt(const loomzero::World& world, const loomzero::EnemyShot& s) {
    const loomzero::HitBox hurt = world.PlayerHurtBox();
    if (s.vx > 0.0f) {
        return Left(hurt) - (s.x + s.radius);
    }
    return s.vx < 0.0f ? (s.x - s.radius) - Right(hurt) : -1.0f;
}

// 땅에 선 플레이어가 날아오는 적 탄 s 를 뛰어넘으려면 지금 뛰어야 하는지. 탄이 피격 판정을 가로지르는 틱을 끝까지 누른 점프 체공의 가운데에
// 둔다(체공 가운데가 가장 높으므로 탄이 피격 판정의 어느 높이를 지나든 같은 때다). 피격 판정 쪽으로 오지 않거나 지금 피격 판정의 위나 아래로
// 지나갈 탄이면 거짓이다. 가로지르는 틱이 체공 틱 이상이면 뛰어넘을 수 없으므로 cannot 을 켠다
bool JumpNowFor(const loomzero::World& world, const loomzero::EnemyShot& s, bool& cannot) {
    const float gap = GapToHurt(world, s);
    if (gap < 0.0f) {
        return false;
    }
    const loomzero::HitBox hurt = world.PlayerHurtBox();
    const float step = PerTick(std::fabs(s.vx));
    const float cross = (hurt.w + 2.0f * s.radius) / step;
    const float toContact = gap / step;
    const float y = s.y + PerTick(s.vy) * (toContact + cross * 0.5f);
    if (y + s.radius <= Top(hurt) || y - s.radius >= Bottom(hurt)) {
        return false;
    }
    const float air = AirTicks();
    if (cross >= air) {
        cannot = true;
        return false;
    }
    return toContact <= (air - cross) * 0.5f;
}

// 전기 구슬: 기술 한 번에 VOLLEY 표 차례대로 탄이 나온다(Hard 칸은 바닥 파동, Normal 칸은 조준 구슬이라 조준 구슬은 Normal 칸 수만큼 나온다).
// 구슬은 구슬 예고(orb_charge)가 ORB_TELEGRAPH 틱 이어진 뒤 쏘는 순간의 플레이어 몸통 가운데를 겨눈 Normal·전기 모양(Volt)·SHOT_DAMAGE 탄이고
// ORB_SPEED 로 난다. 땅에 서 있는 플레이어를 겨눈 첫 구슬은 체공 가운데에 피격 판정 앞을 지나가게 뛰면(JumpNowFor) 맞지 않고 뒤로 빠져나간다.
// 플레이어는 FarGap 에 서서 구슬을 뛰어넘을 때 말고는 움직이지 않고, 그 밖의 탄은 무적으로 지나 보낸다
bool RunHunterOrbJumpTest(std::string& reason) {
    using loomzero::ShotKind;
    loomzero::World world;
    if (!MakeHunterWorld(world, reason)) {
        return false;
    }
    MoveReader reader;
    const float far = FarGap();
    if (!StepUntilMoveIs(world, reader, Move::Orbs, [&] { KeepGap(world, far); })) {
        reason = "검사 배치가 틀렸다: 전기 구슬 기술이 오지 않았다";
        return false;
    }
    const std::vector<int64_t> volley = ScriptInts(kHunterScript, "VOLLEY");
    const int orbsInVolley = static_cast<int>(std::count(volley.begin(), volley.end(), static_cast<int64_t>(ShotKind::Normal)));
    const loomzero::Player& player = world.PlayerState();
    const float speed = HunterConst("ORB_SPEED");
    std::vector<int64_t> kinds;
    std::string lastTag = HunterTag(world);
    int telegraph = lastTag == "orb_charge" ? 1 : 0;
    bool tracking = false;  // 첫 구슬이 나왔다
    bool jumped = false;
    bool passed = false;
    loomzero::EnemyShot orb;
    loomzero::HitBox standing;  // 첫 구슬을 쏜 틱의 피격 판정(서 있다)
    int hp = player.hp;
    // 첫 구슬은 쏜 속도로 찾는다(같은 기술의 다른 구슬은 다른 때 겨누고 파동은 Hard 다)
    const auto findOrb = [&]() -> const loomzero::EnemyShot* {
        for (const loomzero::EnemyShot& s : world.EnemyShots()) {
            if (s.kind == ShotKind::Normal && s.vx == orb.vx && s.vy == orb.vy) {
                return &s;
            }
        }
        return nullptr;
    };
    for (int t = 0; t < kTickLimit && (kinds.size() < volley.size() || (tracking && !passed)); ++t) {
        bool jump = false;
        if (tracking && !jumped && player.body.grounded) {
            const loomzero::EnemyShot* live = findOrb();
            bool cannot = false;
            jump = live != nullptr && JumpNowFor(world, *live, cannot);
            if (cannot) {
                reason = "구슬이 피격 판정을 가로지르는 틱이 점프 체공 틱보다 길어 뛰어넘을 수 없다";
                return false;
            }
            if (jump) {
                world.MutablePractice().godMode = false;
                hp = player.hp;
                jumped = true;
            }
        }
        const std::vector<loomzero::Sfx> sfx = StepSfx(world, jump ? PressJump() : Hold(0, !player.body.grounded));
        const std::string tag = HunterTag(world);
        telegraph = tag == "orb_charge" ? (lastTag == "orb_charge" ? telegraph + 1 : 1) : telegraph;
        lastTag = tag;
        // 이번 틱에 쏜 탄은 적 탄 목록 끝에 쏜 순서로 붙는다
        const auto& shots = world.EnemyShots();
        const size_t fired = std::min(static_cast<size_t>(CountSfx(sfx, loomzero::Sfx::EnemyShot)), shots.size());
        for (size_t i = shots.size() - fired; i < shots.size(); ++i) {
            const loomzero::EnemyShot s = shots[i];
            kinds.push_back(static_cast<int64_t>(s.kind));
            if (s.kind != ShotKind::Normal) {
                continue;
            }
            const loomzero::Body& b = Hunter(world).body;
            const float dx = player.body.x - b.x;
            const float dy = player.body.y - b.y;
            const float len = std::sqrt(dx * dx + dy * dy);
            if (telegraph != HunterTicks("ORB_TELEGRAPH") || s.look != loomzero::ShotLook::Volt ||
                s.damage != static_cast<int>(HunterConst("SHOT_DAMAGE")) || std::fabs(s.vx - dx / len * speed) > 0.01f ||
                std::fabs(s.vy - dy / len * speed) > 0.01f) {
                reason = "구슬 예고가 ORB_TELEGRAPH 틱 이어진 뒤 플레이어 몸통 가운데를 겨눈 ORB_SPEED 전기 구슬이 나오지 않았다(예고 " +
                         std::to_string(telegraph) + " 틱)";
                return false;
            }
            if (!tracking) {
                if (!player.body.grounded) {
                    reason = "검사 배치가 틀렸다: 첫 구슬을 쏠 때 플레이어가 땅에 서 있지 않았다";
                    return false;
                }
                tracking = true;
                orb = s;
                standing = world.PlayerHurtBox();
            }
        }
        if (jumped && !passed) {
            if (player.hp != hp) {
                reason = "서 있는 플레이어를 겨눈 구슬을 체공 가운데에 지나가게 뛰었는데 맞았다";
                return false;
            }
            const loomzero::EnemyShot* live = findOrb();
            const float back = live == nullptr ? 0.0f : live->x - (orb.vx > 0.0f ? live->radius : -live->radius);
            passed = live != nullptr && (orb.vx > 0.0f ? back > Right(standing) : back < Left(standing));
            if (live == nullptr) {
                reason = "검사 배치가 틀렸다: 뛰어넘는 구슬이 플레이어 뒤로 빠져나가기 전에 사라졌다";
                return false;
            }
            if (passed) {
                world.MutablePractice().godMode = true;
            }
        }
    }
    if (kinds != volley) {
        reason = "전기 구슬 기술 한 번에 VOLLEY 표 차례대로 탄이 나오지 않았다(" + std::to_string(kinds.size()) + " 발, 표 " +
                 std::to_string(volley.size()) + " 칸)";
        return false;
    }
    if (orbsInVolley == 0 || !tracking || !jumped || !passed) {
        reason = "검사 배치가 틀렸다: 서 있는 플레이어를 겨눈 구슬을 뛰어넘어 보지 못했다(VOLLEY 의 Normal 칸 " + std::to_string(orbsInVolley) + ")";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 전기 파동: 파동 예고(wave_charge)가 WAVE_TELEGRAPH 틱 이어진 뒤 쏜 파동은 Hard·전기 모양·SHOT_DAMAGE 이고 보는 쪽으로 WAVE_SPEED 로 바닥을
// 따라 낮게 난다
bool RunHunterWaveTest(std::string& reason) {
    loomzero::World world;
    if (!MakeHunterWorld(world, reason)) {
        return false;
    }
    int telegraph = 0;
    loomzero::EnemyShot wave;
    if (!StepUntilVolley(world, "wave_charge", NearGap(), telegraph, wave, reason)) {
        return false;
    }
    const int facing = Hunter(world).body.facing;
    if (telegraph != HunterTicks("WAVE_TELEGRAPH") || wave.kind != loomzero::ShotKind::Hard || wave.look != loomzero::ShotLook::Volt ||
        wave.damage != static_cast<int>(HunterConst("SHOT_DAMAGE")) || std::fabs(wave.vx - static_cast<float>(facing) * HunterConst("WAVE_SPEED")) > kEps ||
        wave.vy != 0.0f || !LowShot(wave, FloorTop(world))) {
        reason = "파동 예고가 WAVE_TELEGRAPH 틱 이어진 뒤 보는 쪽 바닥을 따라 낮게 나는 Hard 전기 파동이 나오지 않았다(예고 " + std::to_string(telegraph) + " 틱)";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 전기 구슬 기술은 땅에 선 플레이어가 점프만으로 다 피할 수 있다. 보스에게서 먼 자리(FarGap)와 가까운 자리(NearGap)마다 그 자리에 서서 기술을
// 맞고, 무적 없이 탄막 표(1페이즈 VOLLEY, angry 면 2페이즈 VOLLEY_ANGRY) 칸 수만큼 쏘고 날아오는 탄이 다 지나갈 때까지 탄마다 JumpNowFor 가
// 고른 틱에 뛴다(뛰는 동안은 점프 키를 누르고 있어 끝까지 오른다). 그동안 맞지 않아야 하고, 바닥을 따라오는 파동(Hard 칸)마다 적어도 한 번은
// 뛴다. 예고는 표 차례대로 오고(파동 wave_charge, 구슬 orb_charge) 그사이에 다른 기술이 끼지 않는다
bool CheckVolleyJump(bool angry, std::string& reason) {
    const std::vector<int64_t> volley = ScriptInts(kHunterScript, angry ? "VOLLEY_ANGRY" : "VOLLEY");
    const int waves = static_cast<int>(std::count(volley.begin(), volley.end(), static_cast<int64_t>(loomzero::ShotKind::Hard)));
    const std::pair<const char*, float> spots[] = {{"먼 자리", FarGap()}, {"가까운 자리", NearGap()}};
    for (const auto& [what, gap] : spots) {
        loomzero::World world;
        if (!(angry ? MakeAngryHunterWorld(world, reason) : MakeHunterWorld(world, reason))) {
            return false;
        }
        MoveReader reader(angry);
        if (!StepUntilMoveIs(world, reader, Move::Orbs, [&] { KeepGap(world, gap); })) {
            reason = std::string(what) + ": 검사 배치가 틀렸다: 전기 구슬 기술이 오지 않았다";
            return false;
        }
        const loomzero::Player& player = world.PlayerState();
        world.MutablePractice().godMode = false;
        const int hp = player.hp;
        size_t fired = 0;
        int jumps = 0;
        bool done = false;
        // 예고 태그로 읽은 탄 종류(구슬 Normal·파동 Hard)를 차례로 모은다. 탄막을 다 쏘기 전에 다른 기술 예고가 오면 안 된다
        std::vector<int64_t> kinds;
        std::string last;
        bool other = false;
        for (int t = 0; t < kTickLimit && !done; ++t) {
            const std::string tag = HunterTag(world);
            if (tag != last && (tag == "orb_charge" || tag == "wave_charge")) {
                kinds.push_back(static_cast<int64_t>(tag == "wave_charge" ? loomzero::ShotKind::Hard : loomzero::ShotKind::Normal));
            }
            other = other || (fired < volley.size() && (tag == "crouch" || tag == "leap"));
            last = tag;
            bool incoming = false;
            bool jump = false;
            bool cannot = false;
            for (const loomzero::EnemyShot& s : world.EnemyShots()) {
                incoming = incoming || GapToHurt(world, s) >= 0.0f;
                jump = jump || (player.body.grounded && JumpNowFor(world, s, cannot));
            }
            if (cannot) {
                reason = std::string(what) + ": 피격 판정을 가로지르는 틱이 점프 체공 틱보다 길어 뛰어넘을 수 없는 탄이 있다";
                return false;
            }
            done = fired >= volley.size() && !incoming;
            if (done) {
                break;
            }
            const std::vector<loomzero::Sfx> sfx = StepSfx(world, jump ? PressJump() : Hold(0, !player.body.grounded));
            fired += static_cast<size_t>(CountSfx(sfx, loomzero::Sfx::EnemyShot));
            jumps += jump ? 1 : 0;
            if (player.hp != hp) {
                reason = std::string(what) + ": 땅에 서서 날아오는 탄마다 체공 가운데에 지나가게 뛰었는데 맞았다(" + std::to_string(fired) +
                         " 발째까지 쏨, " + std::to_string(jumps) + " 번 뜀)";
                return false;
            }
        }
        if (!done || jumps < waves) {
            reason = std::string(what) + ": 검사 배치가 틀렸다: 기술의 탄이 다 지나가지 않았거나 파동 수보다 적게 뛰었다(" + std::to_string(jumps) + " 번)";
            return false;
        }
        if (other || kinds != volley) {
            reason = std::string(what) + ": 전기 구슬 기술의 예고가 " + (angry ? "VOLLEY_ANGRY" : "VOLLEY") + " 표 차례와 다르거나 탄막 도중 다른 기술이 왔다(" +
                     std::to_string(kinds.size()) + " 번 예고)";
            return false;
        }
        world.MutablePractice().godMode = true;
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    return true;
}

bool RunHunterVolleyJumpTest(std::string& reason) { return CheckVolleyJump(false, reason); }

// 전기 파동은 뛰어넘을 수 있다: 체공 시간(점프 속도·중력)의 가운데에 파동이 피격 판정 아래를 지나가게 점프를 누르면, 파동이 플레이어 뒤로
// 빠져나갈 때까지 맞지 않고 파동도 그대로 남는다
bool RunHunterWaveJumpTest(std::string& reason) {
    loomzero::World world;
    if (!MakeHunterWorld(world, reason)) {
        return false;
    }
    int telegraph = 0;
    loomzero::EnemyShot wave;
    if (!StepUntilVolley(world, "wave_charge", NearGap(), telegraph, wave, reason)) {
        return false;
    }
    const loomzero::Player& player = world.PlayerState();
    const int dir = wave.vx > 0.0f ? 1 : -1;
    const float step = framework::PerTick(std::fabs(wave.vx));
    const float airTicks = 2.0f * kTuning.jumpSpeed / kTuning.gravity / framework::PerTick(1.0f);
    const float crossTicks = (world.PlayerHurtBox().w + 2.0f * wave.radius) / step;
    if (crossTicks >= airTicks) {
        reason = "파동이 피격 판정 아래를 지나는 틱이 점프 체공 틱보다 길어 뛰어넘을 수 없다";
        return false;
    }
    const float lead = (airTicks - crossTicks) * 0.5f * step;
    world.MutablePractice().godMode = false;
    const int hp = player.hp;
    const auto waveFront = [&] {
        const auto& shots = world.EnemyShots();
        const auto it = std::find_if(shots.begin(), shots.end(), [](const loomzero::EnemyShot& s) { return s.kind == loomzero::ShotKind::Hard; });
        return it == shots.end() ? std::nanf("") : it->x + static_cast<float>(dir) * it->radius;
    };
    const auto nearEdge = [&] {
        const loomzero::HitBox hurt = world.PlayerHurtBox();
        return dir > 0 ? Left(hurt) : Right(hurt);
    };
    if (!StepUntil(world, [&] { return (nearEdge() - waveFront()) * static_cast<float>(dir) <= lead; }) || player.hp != hp) {
        reason = "검사 배치가 틀렸다: 파동이 다가오기 전에 맞았거나 파동이 사라졌다";
        return false;
    }
    const loomzero::HitBox standing = world.PlayerHurtBox();
    const float farEdge = dir > 0 ? Right(standing) : Left(standing);
    world.Step(PressJump());
    const auto passed = [&] {
        const float back = waveFront() - static_cast<float>(dir) * 2.0f * wave.radius;
        return std::isnan(back) || (back - farEdge) * static_cast<float>(dir) > 0.0f;
    };
    if (!StepUntil(world, passed, Hold(0, true)) || player.hp != hp || std::isnan(waveFront())) {
        reason = "체공 가운데에 지나가게 뛰었는데 전기 파동에 맞았거나 파동이 사라졌다(체력 " + std::to_string(hp) + " -> " + std::to_string(player.hp) + ")";
        return false;
    }
    world.MutablePractice().godMode = true;
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 벽 거리(World::WallDistance, 호스트 WallDistance): 몸통 가운데에서 그쪽으로 거리보다 조금 덜 뻗은 LineOfSight 는 막히지 않고 조금 더 뻗으면
// 막힌다. 세로 면(꽉 찬 칸·경사 옆 변)이면 가운데 + 거리가 칸 경계와 정확히 같다. reach 안에 벽이 없으면 -1(reach 만큼 뻗어도 막히지 않는다),
// 가운데가 고체 안이면 0 이다. 경사 방들의 칸마다 여러 자리에서 양쪽을 보고, 세로 면·빗면·없음·고체 안이 모두 나와야 한다
bool RunWallDistanceTest(std::string& reason) {
    constexpr double kReach = 160.0;  // 자리 잡기 값
    constexpr float kNudge = 0.01f;   // 허용 오차
    const std::string_view rooms[] = {kSlopeRoom, kGentleSlopeRoom};
    const float fx[] = {0.0f, 0.25f, 3.5f, 8.0f, 15.75f};
    const float fy[] = {0.5f, 8.0f, 12.25f};
    int faces = 0, surfaces = 0, none = 0, inside = 0;
    for (const std::string_view text : rooms) {
        loomzero::World world;
        if (!MakeWorld(world, text, reason)) {
            return false;
        }
        const framework::TileGrid grid = world.Grid();
        const loomzero::Room& room = world.CurrentRoom();
        for (int ty = 0; ty < room.height; ++ty) {
            for (int tx = 0; tx < room.width; ++tx) {
                for (const float ox : fx) {
                    for (const float oy : fy) {
                        loomzero::Body b;
                        b.x = static_cast<float>(tx * kTileSize) + ox;
                        b.y = static_cast<float>(ty * kTileSize) + oy;
                        b.w = 8.0f;
                        b.h = 8.0f;
                        for (const int side : {-1, 1}) {
                            const double d = world.WallDistance(b, side, kReach);
                            const float s = static_cast<float>(side);
                            const auto clear = [&](double len) { return framework::LineOfSight(grid, b.x, b.y, b.x + s * static_cast<float>(len), b.y); };
                            framework::TileRayHit hit;
                            const bool hits = framework::RaycastSolid(grid, b.x, b.y, b.x + s * static_cast<float>(kReach), b.y, hit);
                            bool ok = false;
                            if (d < 0.0) {
                                ok = d == -1.0 && !hits && clear(kReach);
                                ++none;
                            } else if (d == 0.0) {
                                ok = hits && !clear(kNudge);
                                ++inside;
                            } else if (hits && hit.normalY == 0.0f) {
                                const double face = static_cast<double>(b.x) + static_cast<double>(side) * d;
                                ok = clear(d - kNudge) && !clear(d + kNudge) && std::fmod(face, static_cast<double>(kTileSize)) == 0.0;
                                ++faces;
                            } else {
                                ok = hits && clear(d - kNudge) && !clear(d + kNudge);
                                ++surfaces;
                            }
                            if (!ok) {
                                reason = "(" + std::to_string(b.x) + ", " + std::to_string(b.y) + ") 에서 " + (side < 0 ? "왼쪽" : "오른쪽") + " 벽 거리 " +
                                         std::to_string(d) + " 가 LineOfSight 와 맞지 않는다";
                                return false;
                            }
                        }
                    }
                }
            }
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    if (faces == 0 || surfaces == 0 || none == 0 || inside == 0) {
        reason = "검사 배치가 틀렸다: 세로 면·빗면·없음·고체 안 중 나오지 않은 경우가 있다";
        return false;
    }
    return true;
}

// 벽 내려찍기: 몸통 가운데에서 가까운 벽 쪽으로 돌아 뛰어올라(leap, 비행) 발이 바닥에서 CLING_HEIGHT 높이인 자리로 그 벽에 붙고, 벽을 등지고
// CLING 틱 매달린 뒤 AIM 틱 조준을 예고한다(둘 다 제자리). 예고가 끝난 순간의 플레이어 몸통 가운데 x 로 공격 상자를 켠 채 내리꽂아(dive) 그
// 자리 바닥에 내려앉고, 내려앉은 틱에 몸통 가운데에서 양옆으로 SPARK_SPEED 의 낮은 Hard 전기 불꽃을 한 발씩 낸다(land). 착지와 숨 고르기(recover)를
// 공격 상자 없이 지난 뒤 거리 맞추기로 돌아간다(확정 딜 타임 길이는 volt_punish 가 본다)
bool RunHunterWallSlamTest(std::string& reason) {
    loomzero::World world;
    if (!MakeHunterWorld(world, reason)) {
        return false;
    }
    const float far = FarGap();
    const float probe = HunterConst("PROBE_STEP");
    const float clingHeight = HunterConst("CLING_HEIGHT");
    const float floorTop = FloorTop(world);
    const loomzero::Room& room = world.CurrentRoom();
    MoveReader reader;
    for (int tries = 0; tries < kMoveTries; ++tries) {
        if (!StepUntilMoveIs(world, reader, Move::Slam, [&] { KeepGap(world, far); })) {
            reason = "검사 배치가 틀렸다: 벽 내려찍기가 오지 않았다";
            return false;
        }
        const loomzero::Body& b = Hunter(world).body;
        const float x0 = b.x;
        const float toLeft = x0 - WallEdge(room, x0, b.y, -1);
        const float toRight = WallEdge(room, x0, b.y, 1) - x0;
        // 두 벽이 같은 탐색 칸 안이면 등 뒤 쪽을 고르므로 다음 내려찍기를 기다린다
        if (std::fabs(toLeft - toRight) <= probe) {
            continue;
        }
        const int wall = toLeft < toRight ? -1 : 1;
        if (b.facing != wall || !Hunter(world).flying) {
            reason = "벽 내려찍기가 가까운 벽 쪽으로 돌아 날아오르지 않았다";
            return false;
        }
        // 곧게 위로 매달림 높이까지 오른 뒤에만 옆으로 난다
        const auto rising = [&] { return Hunter(world).flying && (std::fabs(b.x - x0) <= kEps || Bottom(b) <= floorTop - clingHeight + kEps); };
        if (CountTag(world, rising) < 0 ||
            HunterTag(world) != "cling") {
            reason = "뛰어오르기 뒤 매달림으로 넘어가지 않았다(다음 " + HunterTag(world) + ")";
            return false;
        }
        const float clingY = floorTop - clingHeight - b.h * 0.5f;
        const float edge = WallEdge(room, x0, clingY, wall);
        if (std::fabs(Bottom(b) - (floorTop - clingHeight)) > kEps || std::fabs((wall > 0 ? Right(b) : Left(b)) - edge) > kEps || b.facing != -wall ||
            !Hunter(world).flying) {
            reason = "매달린 자리가 바닥에서 CLING_HEIGHT 높이의 가까운 벽이 아니거나 벽을 등지지 않았다(발 " + std::to_string(Bottom(b)) + ")";
            return false;
        }
        const float aimX = room.PixelWidth() * 0.5f;
        Stand(world, aimX);
        const float hx = b.x;
        const float hy = b.y;
        const auto still = [&] { return std::fabs(b.x - hx) <= kEps && std::fabs(b.y - hy) <= kEps && !Armed(world); };
        const int cling = CountTag(world, still);
        const std::string afterCling = HunterTag(world);
        const int aim = CountTag(world, still);
        if (cling != HunterTicks("CLING") || afterCling != "aim" || aim != HunterTicks("AIM") || HunterTag(world) != "dive") {
            reason = "매달림 CLING 틱과 조준 예고 AIM 틱을 제자리에서 지난 뒤 급강하하지 않았다(" + std::to_string(cling) + "·" + std::to_string(aim) + " 틱)";
            return false;
        }
        // 착지 불꽃이 플레이어에 닿아 지워지지 않게 조준이 끝난 뒤 매달렸던 벽 밑으로 옮긴다
        Stand(world, edge - static_cast<float>(wall) * world.PlayerState().body.w);
        std::vector<loomzero::Sfx> sfx;
        size_t before = 0;
        bool unarmed = false;
        for (int t = 0; t < kTickLimit && HunterTag(world) == "dive" && !unarmed; ++t) {
            unarmed = !Armed(world);
            before = world.EnemyShots().size();
            sfx = StepSfx(world, Hold(0));
        }
        if (unarmed || HunterTag(world) != "land") {
            reason = "급강하가 공격 상자를 켠 채 내려앉지 않았다(다음 " + HunterTag(world) + ")";
            return false;
        }
        if (std::fabs(b.x - aimX) > kEps || std::fabs(Bottom(b) - floorTop) > kEps || Hunter(world).flying) {
            reason = "조준이 끝난 순간의 플레이어 자리 바닥에 내려앉지 않았다(" + std::to_string(b.x) + ", 발 " + std::to_string(Bottom(b)) + ")";
            return false;
        }
        const std::vector<loomzero::EnemyShot> sparks = NewShots(world, before);
        const float sparkSpeed = HunterConst("SPARK_SPEED");
        bool left = false;
        bool right = false;
        for (const loomzero::EnemyShot& s : sparks) {
            const bool ok = s.kind == loomzero::ShotKind::Hard && s.look == loomzero::ShotLook::Volt && s.vy == 0.0f && LowShot(s, floorTop) &&
                            std::fabs(std::fabs(s.vx) - sparkSpeed) <= kEps && std::fabs(s.x - b.x) <= framework::PerTick(sparkSpeed) + kEps;
            left = left || (ok && s.vx < 0.0f);
            right = right || (ok && s.vx > 0.0f);
        }
        if (sparks.size() != 2 || !left || !right || CountSfx(sfx, loomzero::Sfx::EnemyShot) != 2) {
            reason = "내려앉은 틱에 양옆으로 낮은 Hard 전기 불꽃이 한 발씩 나오지 않았다(" + std::to_string(sparks.size()) + " 발)";
            return false;
        }
        const auto quiet = [&] { return !Armed(world); };
        if (CountTag(world, quiet) < 0 || HunterTag(world) != "recover" || CountTag(world, quiet) < 0 || !RestTag(HunterTag(world))) {
            reason = "착지 뒤 숨 고르기를 지나 거리 맞추기로 돌아가지 않았다(다음 " + HunterTag(world) + ")";
            return false;
        }
        return NoRuntimeErrors(world.RuntimeErrors(), reason);
    }
    reason = "검사 배치가 틀렸다: 가까운 벽이 분명한 벽 내려찍기가 오지 않았다";
    return false;
}

// 열린 확정 딜 타임이 닫힐 때까지 돌리며 열린 틱부터 남은 틱이 0 이 된 틱까지 센다(이미 본 지금 틱을 1 로 센다). 틱마다 Step 전에 each 를 불러
// false 면 -1 이다
int CountPunish(loomzero::World& world, const std::function<bool()>& each) {
    int ticks = 1;
    while (ticks <= kTickLimit && Hunter(world).punishTicks > 0) {
        if (each && !each()) {
            return -1;
        }
        world.Step(Hold(0));
        ++ticks;
    }
    return ticks;
}

// 확정 딜 타임: 번개 돌진의 숨 고르기(recover)에 들어선 틱에 DASH_RECOVER 틱 창이 열리고, 창이 닫힐 때까지 보스 몸통에 겹쳐 선 플레이어(무적을
// 끈 채)는 맞지 않으며 겹친 채 닫히면 접촉 보류가 걸린다. 벽 내려찍기가 내려앉은 틱에 LAND_RECOVER 틱 창이 열리고, 창이 닫힐 때까지 착지(land)와
// 숨 고르기(recover)를 공격 상자 없이 제자리에서 지난 뒤 다음 틱에 거리 맞추기로 돌아간다
bool RunHunterPunishTest(std::string& reason) {
    loomzero::World world;
    if (!MakeHunterWorld(world, reason)) {
        return false;
    }
    const float far = FarGap();
    MoveReader reader;
    const loomzero::Player& player = world.PlayerState();
    if (!StepUntilMoveIs(world, reader, Move::Dash, [&] { KeepGap(world, far); }) || !StepUntil(world, [&] { return HunterTag(world) == "recover"; })) {
        reason = "검사 배치가 틀렸다: 번개 돌진의 숨 고르기가 오지 않았다";
        return false;
    }
    if (Hunter(world).punishTicks <= 0 || Hunter(world).punishLength != HunterTicks("DASH_RECOVER") || player.invulnTicks != 0) {
        reason = "숨 고르기에 들어선 틱에 DASH_RECOVER 틱 확정 딜 타임이 열리지 않았다";
        return false;
    }
    // 김 자리를 정하지 않은 보스의 김은 몸통 윗변 가운데에서 피어오른다
    const loomzero::World::SteamSource steam = loomzero::World::SteamSourceOf(Hunter(world));
    if (Hunter(world).steamSpot || steam.x != Hunter(world).body.x || steam.y != Top(Hunter(world).body)) {
        reason = "김 자리를 정하지 않은 보스의 김이 몸통 윗변 가운데에서 피어오르지 않는다";
        return false;
    }
    world.MutablePractice().godMode = false;
    const int hp = player.hp;
    const int dash = CountPunish(world, [&] {
        const loomzero::Body& b = Hunter(world).body;
        world.TeleportPlayer(b.x, Bottom(b) - player.body.h * 0.5f);
        return player.hp == hp;
    });
    if (dash != HunterTicks("DASH_RECOVER") || player.hp != hp || !Hunter(world).contactHeld) {
        reason = "돌진 숨 고르기의 확정 딜 타임 동안 겹쳐 선 플레이어가 맞았거나 길이가 DASH_RECOVER 가 아니거나 접촉 보류가 걸리지 않았다(" + std::to_string(dash) +
                 " 틱)";
        return false;
    }
    world.MutablePractice().godMode = true;
    if (!StepUntilMoveIs(world, reader, Move::Slam, [&] { KeepGap(world, far); }) || !StepUntil(world, [&] { return HunterTag(world) == "land"; })) {
        reason = "검사 배치가 틀렸다: 벽 내려찍기의 착지가 오지 않았다";
        return false;
    }
    if (Hunter(world).punishTicks <= 0 || Hunter(world).punishLength != HunterTicks("LAND_RECOVER")) {
        reason = "내려앉은 틱에 LAND_RECOVER 틱 확정 딜 타임이 열리지 않았다";
        return false;
    }
    const loomzero::Body& b = Hunter(world).body;
    const float x0 = b.x;
    const int land = CountPunish(world, [&] {
        const std::string tag = HunterTag(world);
        return (tag == "land" || tag == "recover") && !Armed(world) && std::fabs(b.x - x0) <= kEps;
    });
    if (land != HunterTicks("LAND_RECOVER") || HunterTag(world) != "recover") {
        reason = "착지의 확정 딜 타임이 LAND_RECOVER 틱이 아니거나 그동안 착지·숨 고르기를 제자리에서 지나지 않았다(" + std::to_string(land) + " 틱, 지금 " +
                 HunterTag(world) + ")";
        return false;
    }
    world.Step(Hold(0));
    if (!RestTag(HunterTag(world))) {
        reason = "착지의 확정 딜 타임이 닫힌 다음 틱에 거리 맞추기로 돌아가지 않았다(다음 " + HunterTag(world) + ")";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 플레이어를 쉬는 틈마다 차례 번호별 거리(near 면 NearGap, 아니면 FarGap)에 세우며 기술 count 개를 읽는다. 시작된 기술과 그 차례에 기대한
// 기술(가로 거리가 NEAR_RANGE 안이면 NEAR_ORDER, 아니면 FAR_ORDER 의 차례 번호 % 길이 칸)이 모두 같아야 한다. 전기 구슬의 첫 예고는 VOLLEY 첫
// 칸의 예고다
bool CheckMoveOrder(const std::function<bool(int)>& nearAt, int count, std::string& got, std::string& reason) {
    loomzero::World world;
    if (!MakeHunterWorld(world, reason)) {
        return false;
    }
    const std::vector<Move> nearOrder = HunterOrder("NEAR_ORDER");
    const std::vector<Move> farOrder = HunterOrder("FAR_ORDER");
    const std::vector<int64_t> volley = ScriptInts(kHunterScript, "VOLLEY");
    MoveReader reader;
    for (int turn = 0; turn < count; ++turn) {
        const bool near = nearAt(turn);
        const Move m = StepUntilMove(world, reader, [&] { KeepGap(world, near ? NearGap() : FarGap()); });
        const std::vector<Move>& order = near ? nearOrder : farOrder;
        const Move want = order[static_cast<size_t>(turn) % order.size()];
        got += std::string(MoveName(m)) + " ";
        if (m != want) {
            reason = std::to_string(turn) + " 번째 기술이 " + (near ? "NEAR_ORDER" : "FAR_ORDER") + " 의 " + MoveName(want) + " 가 아니다: " + got;
            return false;
        }
        if (m == Move::Orbs && HunterTag(world) != (volley.front() == static_cast<int64_t>(loomzero::ShotKind::Hard) ? "wave_charge" : "orb_charge")) {
            reason = "전기 구슬의 첫 예고가 VOLLEY 첫 칸의 예고가 아니다";
            return false;
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 기술 고르기: 쉬는 틈이 끝난 순간의 가로 거리가 NEAR_RANGE 안이면 NEAR_ORDER, 아니면 FAR_ORDER 의 다음 칸을 쓰고 두 표는 차례 번호를 같이
// 쓴다. 늘 멀리·늘 가까이·번갈아 세운 세 경우 모두 기대한 순서와 같다(같은 차례에 두 표가 다른 칸이 있어야 의미가 있다)
bool RunHunterMoveChoiceTest(std::string& reason) {
    const std::vector<Move> nearOrder = HunterOrder("NEAR_ORDER");
    const std::vector<Move> farOrder = HunterOrder("FAR_ORDER");
    if (nearOrder.empty() || farOrder.empty() || nearOrder == farOrder || ScriptInts(kHunterScript, "VOLLEY").empty() ||
        std::find(nearOrder.begin(), nearOrder.end(), Move::None) != nearOrder.end() ||
        std::find(farOrder.begin(), farOrder.end(), Move::None) != farOrder.end()) {
        reason = "검사 배치가 틀렸다: 순서 표가 비었거나 두 표가 같거나 VoltMove 가 아닌 칸이 있다";
        return false;
    }
    if (!(HunterConst("KEEP_NEAR") < HunterConst("NEAR_RANGE") && HunterConst("NEAR_RANGE") < HunterConst("KEEP_FAR"))) {
        reason = "검사 배치가 틀렸다: KEEP_NEAR < NEAR_RANGE < KEEP_FAR 가 아니다";
        return false;
    }
    const int count = static_cast<int>(std::max(nearOrder.size(), farOrder.size())) + 1;
    struct Case {
        const char* what;
        std::function<bool(int)> nearAt;
    };
    const Case cases[] = {
        {"늘 멀리", [](int) { return false; }},
        {"늘 가까이", [](int) { return true; }},
        {"번갈아", [](int turn) { return turn % 2 == 1; }},
    };
    for (const Case& c : cases) {
        std::string got;
        if (!CheckMoveOrder(c.nearAt, count, got, reason)) {
            reason = std::string(c.what) + ": " + reason;
            return false;
        }
    }
    return true;
}

// 브레이크 뒤 회복: 게이지가 다시 차는 틱(breakTicks 가 0 이 된 틱)부터 거리 맞추기(기본 태그)로 다시 시작해 REST 틱 이상 지난 뒤 다음 기술을
// 시작한다
bool CheckResume(loomzero::World& world, std::string& reason) {
    const float far = FarGap();
    if (!RestTag(HunterTag(world)) && HunterTag(world) != "stagger") {
        reason = "회복한 틱의 태그가 비틀거림이나 기본 태그가 아니다(" + HunterTag(world) + ")";
        return false;
    }
    MoveReader reader;
    int ticks = 0;
    bool restSeen = false;
    for (; ticks < kTickLimit; ++ticks) {
        const std::string tag = HunterTag(world);
        restSeen = restSeen || RestTag(tag);
        if (reader.Read(tag) != Move::None) {
            break;
        }
        if (tag != "stagger" && !RestTag(tag)) {
            reason = "회복 뒤 거리 맞추기 전에 기술 태그 " + tag + " 로 넘어갔다";
            return false;
        }
        if (RestTag(tag)) {
            KeepGap(world, far);
        }
        world.Step(Hold(0));
    }
    if (!restSeen || ticks < HunterTicks("REST") || ticks > HunterTicks("REST") + kStayTicks) {
        reason = "회복 뒤 거리 맞추기를 REST 틱 넘게 하고 다음 기술을 시작하지 않았다(" + std::to_string(ticks) + " 틱)";
        return false;
    }
    return true;
}

// 바닥 브레이크: 돌진 예고(웅크림) 중에 브레이크에 빠지면 다음 두 틱 안에 비틀거림(stagger)으로 바뀌고, 브레이크 동안 제자리에서 공격 상자도
// 탄도 없이 비틀거리며 돌진하지 않는다. 회복하면 거리 맞추기부터 다시 한다
bool RunHunterBreakGroundTest(std::string& reason) {
    loomzero::World world;
    if (!MakeHunterWorld(world, reason)) {
        return false;
    }
    const float far = FarGap();
    MoveReader reader;
    if (!StepUntilMoveIs(world, reader, Move::Dash, [&] { KeepGap(world, far); })) {
        reason = "검사 배치가 틀렸다: 번개 돌진이 오지 않았다";
        return false;
    }
    world.BreakMob(HunterIndex(world));
    const loomzero::Mob& boss = Hunter(world);
    if (boss.breakTicks == 0) {
        reason = "검사 배치가 틀렸다: BreakMob 이 브레이크에 빠뜨리지 않았다";
        return false;
    }
    const float x0 = boss.body.x;
    for (int t = 0; t < 2 && HunterTag(world) != "stagger"; ++t) {
        world.Step(Hold(0));
    }
    if (HunterTag(world) != "stagger") {
        reason = "바닥에서 브레이크에 빠진 뒤 두 틱 안에 비틀거리지 않았다(" + HunterTag(world) + ")";
        return false;
    }
    while (boss.breakTicks > 0) {
        if (HunterTag(world) != "stagger" || Armed(world) || std::fabs(boss.body.x - x0) > kEps) {
            reason = "브레이크 중 제자리에서 공격 상자 없이 비틀거리지 않았다(" + HunterTag(world) + ")";
            return false;
        }
        if (CountSfx(StepSfx(world, Hold(0)), loomzero::Sfx::EnemyShot) != 0) {
            reason = "브레이크 중 탄을 쐈다";
            return false;
        }
    }
    if (!CheckResume(world, reason)) {
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 공중 브레이크: 벽에 매달린 채 브레이크에 빠지면 다음 두 틱 안에 비행을 끄고 그 자리에서 곧게 떨어지며(공격 상자 없음), 바닥에 내려앉으면
// 브레이크가 끝나기 전에 비틀거린다. 내려앉아도 착지 불꽃을 내지 않는다. 회복하면 거리 맞추기부터 다시 한다
bool RunHunterBreakAirTest(std::string& reason) {
    loomzero::World world;
    if (!MakeHunterWorld(world, reason)) {
        return false;
    }
    const float far = FarGap();
    MoveReader reader;
    if (!StepUntilMoveIs(world, reader, Move::Slam, [&] { KeepGap(world, far); }) || !StepUntil(world, [&] { return HunterTag(world) == "cling"; })) {
        reason = "검사 배치가 틀렸다: 벽 매달림이 오지 않았다";
        return false;
    }
    world.BreakMob(HunterIndex(world));
    const loomzero::Mob& boss = Hunter(world);
    const float x0 = boss.body.x;
    for (int t = 0; t < 2 && boss.flying; ++t) {
        world.Step(Hold(0));
    }
    if (boss.flying || boss.breakTicks == 0) {
        reason = "공중에서 브레이크에 빠진 뒤 두 틱 안에 비행을 끄지 않았다";
        return false;
    }
    float prevY = boss.body.y;
    int shots = 0;
    while (boss.breakTicks > 0 && !(boss.body.grounded && HunterTag(world) == "stagger")) {
        if (Armed(world) || std::fabs(boss.body.x - x0) > kEps || boss.body.y < prevY - kEps || !RestTag(HunterTag(world))) {
            reason = "공중 브레이크 뒤 그 자리에서 공격 상자 없이 곧게 떨어지지 않았다(" + HunterTag(world) + ")";
            return false;
        }
        prevY = boss.body.y;
        shots += CountSfx(StepSfx(world, Hold(0)), loomzero::Sfx::EnemyShot);
    }
    if (HunterTag(world) != "stagger" || std::fabs(Bottom(boss.body) - FloorTop(world)) > kEps || boss.breakTicks == 0) {
        reason = "공중 브레이크 뒤 브레이크가 끝나기 전에 바닥에 내려앉아 비틀거리지 않았다(" + HunterTag(world) + ")";
        return false;
    }
    while (boss.breakTicks > 0) {
        if (HunterTag(world) != "stagger" || Armed(world)) {
            reason = "내려앉은 뒤 브레이크가 끝날 때까지 비틀거리지 않았다";
            return false;
        }
        shots += CountSfx(StepSfx(world, Hold(0)), loomzero::Sfx::EnemyShot);
    }
    if (shots != 0) {
        reason = "공중 브레이크로 떨어져 내려앉았는데 탄(착지 불꽃)을 냈다";
        return false;
    }
    if (!CheckResume(world, reason)) {
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 과충전: 2페이즈 체력 바로 위에서는 과충전하지 않는다. 확정 딜 타임 중에 2페이즈 체력이 되어도 그 창은 닫힐 때까지 숨 고르기를 이어 가고,
// 숨 고르기를 마치면 거리 맞추기 없이 과충전(overcharge)으로 넘어간다. 과충전은 플레이어 쪽을 보고 OVERCHARGE 틱 동안 제자리에서 탄 없이
// 이어지고, 끝난 틱에 바닥을 내려치며(wave_slam) 양옆으로 SPARK_SPEED 의 낮은 Hard 불꽃을 한 발씩 낸다. 쉬는 틈은 1페이즈가 REST 틱,
// 과충전 뒤가 REST_ANGRY 틱이다
bool RunHunterOverchargeTest(std::string& reason) {
    loomzero::World world;
    if (!MakeHunterWorld(world, reason)) {
        return false;
    }
    const size_t index = HunterIndex(world);
    world.DamageMob(index, Hunter(world).hp - AngryHp(world) - 1);
    const loomzero::Mob& boss = Hunter(world);
    const loomzero::Body& b = boss.body;
    const float far = FarGap();
    MoveReader reader;
    // 1페이즈 쉬는 틈: 돌진의 숨 고르기가 끝난 틱부터 다음 기술 예고까지
    if (!StepUntilMoveIs(world, reader, Move::Dash, [&] { KeepGap(world, far); }) || !StepUntil(world, [&] { return HunterTag(world) == "recover"; }) ||
        !StepUntil(world, [&] { return HunterTag(world) != "recover"; })) {
        reason = "검사 배치가 틀렸다: 번개 돌진의 숨 고르기가 오지 않았다";
        return false;
    }
    const int calm = CountRest(world);
    if (calm != HunterTicks("REST")) {
        reason = "1페이즈 쉬는 틈이 REST 틱이 아니다(" + std::to_string(calm) + " 틱)";
        return false;
    }
    // 2페이즈 체력 바로 위: 확정 딜 타임이 열릴 때까지 과충전하지 않는다
    for (int t = 0; t < kTickLimit && boss.punishTicks == 0; ++t) {
        if (HunterTag(world) == "overcharge") {
            reason = "2페이즈 체력보다 체력이 많은데 과충전했다";
            return false;
        }
        if (RestTag(HunterTag(world))) {
            KeepGap(world, far);
        }
        world.Step(Hold(0));
    }
    if (boss.punishTicks == 0) {
        reason = "검사 배치가 틀렸다: 확정 딜 타임이 열리지 않았다";
        return false;
    }
    world.DamageMob(index, 1);
    if (boss.hp > AngryHp(world)) {
        reason = "검사 배치가 틀렸다: 보스 체력이 2페이즈 체력까지 내려가지 않았다";
        return false;
    }
    while (boss.punishTicks > 0) {
        if (HunterTag(world) != "recover" && HunterTag(world) != "land") {
            reason = "2페이즈 체력이 된 뒤 확정 딜 타임이 닫히기 전에 숨 고르기를 끊었다(" + HunterTag(world) + ")";
            return false;
        }
        world.Step(Hold(0));
    }
    for (int t = 0; t < kTickLimit && (HunterTag(world) == "recover" || HunterTag(world) == "land"); ++t) {
        world.Step(Hold(0));
    }
    if (HunterTag(world) != "overcharge") {
        reason = "숨 고르기를 마친 뒤 거리 맞추기 없이 과충전으로 넘어가지 않았다(" + HunterTag(world) + ")";
        return false;
    }
    const float dx = world.PlayerState().body.x - b.x;
    if (std::fabs(dx) > 1.0f && b.facing != (dx > 0.0f ? 1 : -1)) {
        reason = "과충전이 플레이어 쪽을 보지 않는다";
        return false;
    }
    // 내려찍기 착지 자리에 선 플레이어에 방전 불꽃이 바로 닿아 지워지지 않게 비켜 세운다
    KeepGap(world, far);
    const float x0 = b.x;
    int over = 0;
    std::vector<loomzero::Sfx> sfx;
    while (over < kTickLimit && HunterTag(world) == "overcharge") {
        ++over;
        if (std::fabs(b.x - x0) > kEps) {
            reason = "과충전 중에 움직였다";
            return false;
        }
        sfx = StepSfx(world, Hold(0));
        if (HunterTag(world) == "overcharge" && CountSfx(sfx, loomzero::Sfx::EnemyShot) != 0) {
            reason = "과충전 중에 탄을 쐈다";
            return false;
        }
    }
    if (over != HunterTicks("OVERCHARGE") || HunterTag(world) != "wave_slam") {
        reason = "과충전이 OVERCHARGE 틱 이어진 뒤 바닥을 내려치지 않았다(" + std::to_string(over) + " 틱, 다음 " + HunterTag(world) + ")";
        return false;
    }
    int left = 0;
    int right = 0;
    CountFreshSparks(world, left, right);
    if (left != 1 || right != 1 || CountSfx(sfx, loomzero::Sfx::EnemyShot) != 2) {
        reason = "과충전이 끝난 틱에 양옆으로 낮은 Hard 전기 불꽃이 한 발씩 나오지 않았다(왼쪽 " + std::to_string(left) + ", 오른쪽 " + std::to_string(right) + ")";
        return false;
    }
    if (!StepUntil(world, [&] { return HunterTag(world) != "wave_slam"; })) {
        reason = "바닥 내려치기가 끝나지 않았다";
        return false;
    }
    const int angry = CountRest(world);
    if (angry != HunterTicks("REST_ANGRY")) {
        reason = "과충전 뒤 쉬는 틈이 REST_ANGRY 틱이 아니다(" + std::to_string(angry) + " 틱)";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 2페이즈 번개 돌진: 첫 돌진은 DASH_TELEGRAPH 틱 웅크린 뒤 달리고, 멈추면 숨을 고르지 않고 플레이어 쪽으로 돌아 DASH_CHAIN_TELEGRAPH 틱
// 웅크린 뒤 다시 달린다. 웅크림은 제자리에서 공격 상자와 확정 딜 타임 없이, 달리기는 공격 상자를 켜고 한다. DASH_CHAIN_ANGRY 번째 돌진이 멈춘 뒤에만
// 확정 딜 타임을 열고 DASH_RECOVER 틱 숨을 고른 뒤 거리 맞추기로 돌아간다
bool RunHunterAngryDashTest(std::string& reason) {
    loomzero::World world;
    if (!MakeAngryHunterWorld(world, reason)) {
        return false;
    }
    const float far = FarGap();
    MoveReader reader(true);
    if (!StepUntilMoveIs(world, reader, Move::Dash, [&] { KeepGap(world, far); })) {
        reason = "검사 배치가 틀렸다: 2페이즈 번개 돌진이 오지 않았다";
        return false;
    }
    const loomzero::Mob& boss = Hunter(world);
    const loomzero::Body& b = boss.body;
    const int chain = HunterTicks("DASH_CHAIN_ANGRY");
    for (int i = 0; i < chain; ++i) {
        const float dx = world.PlayerState().body.x - b.x;
        if (i > 0 && std::fabs(dx) > 1.0f && b.facing != (dx > 0.0f ? 1 : -1)) {
            reason = "이어 달리는 돌진이 플레이어 쪽으로 돌지 않았다";
            return false;
        }
        const float x0 = b.x;
        const int crouch = CountTag(world, [&] { return !Armed(world) && std::fabs(b.x - x0) <= kEps && boss.punishTicks == 0; });
        const int want = HunterTicks(i == 0 ? "DASH_TELEGRAPH" : "DASH_CHAIN_TELEGRAPH");
        if (crouch != want || HunterTag(world) != "dash") {
            reason = std::to_string(i + 1) + " 번째 돌진의 웅크림이 제자리에서 " + (i == 0 ? "DASH_TELEGRAPH" : "DASH_CHAIN_TELEGRAPH") +
                     " 틱 이어진 뒤 달리지 않았다(" + std::to_string(crouch) + " 틱, 다음 " + HunterTag(world) + ")";
            return false;
        }
        const int dash = CountTag(world, [&] { return Armed(world); });
        const char* next = i + 1 < chain ? "crouch" : "recover";
        if (dash < 0 || HunterTag(world) != next) {
            reason = std::to_string(i + 1) + " 번째 돌진이 공격 상자를 켠 채 달린 뒤 " + next + " 로 넘어가지 않았다(다음 " + HunterTag(world) + ")";
            return false;
        }
    }
    if (boss.punishTicks <= 0) {
        reason = "마지막 돌진 뒤 확정 딜 타임이 열리지 않았다";
        return false;
    }
    const float rest = b.x;
    const int recover = CountTag(world, [&] { return !Armed(world) && std::fabs(b.x - rest) <= kEps; });
    if (recover != HunterTicks("DASH_RECOVER") || !RestTag(HunterTag(world))) {
        reason = "마지막 돌진 뒤 숨 고르기가 DASH_RECOVER 틱 이어진 뒤 거리 맞추기로 돌아가지 않았다(" + std::to_string(recover) + " 틱, 다음 " +
                 HunterTag(world) + ")";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

bool RunHunterAngryVolleyJumpTest(std::string& reason) { return CheckVolleyJump(true, reason); }

// 2페이즈 벽 내려찍기: 뛰어오르기 → 매달림 → 조준 → 급강하 → 착지를 SLAM_CHAIN_ANGRY 번 잇고, 착지마다 그 틱에 몸통 가운데에서 양옆으로 낮은
// Hard 불꽃을 한 발씩 낸다. 마지막이 아닌 착지는 확정 딜 타임 없이 착지 그림(land)만 튼 뒤 다시 뛰어오르고, 마지막 착지에서만 확정 딜 타임을
// 열어 숨을 고른(recover) 뒤 거리 맞추기로 돌아간다. 매달린 동안 플레이어를 방 가운데에 세워 그쪽으로 내리꽂게 하고, 급강하가 시작되면 매달렸던
// 벽 밑으로 비켜 착지 불꽃이 바로 플레이어에 닿지 않게 한다
bool RunHunterAngrySlamTest(std::string& reason) {
    loomzero::World world;
    if (!MakeAngryHunterWorld(world, reason)) {
        return false;
    }
    const float far = FarGap();
    MoveReader reader(true);
    if (!StepUntilMoveIs(world, reader, Move::Slam, [&] { KeepGap(world, far); })) {
        reason = "검사 배치가 틀렸다: 2페이즈 벽 내려찍기가 오지 않았다";
        return false;
    }
    const loomzero::Mob& boss = Hunter(world);
    const loomzero::Body& b = boss.body;
    const float floorTop = FloorTop(world);
    const float center = world.CurrentRoom().PixelWidth() * 0.5f;
    const int chain = HunterTicks("SLAM_CHAIN_ANGRY");
    int leaps = 1;  // StepUntilMoveIs 가 첫 뛰어오르기 틱에 멈췄다
    int lands = 0;
    bool recovered = false;
    std::string tag = HunterTag(world);
    for (int t = 0; t < kTickLimit * 2 && !RestTag(tag); ++t) {
        if (tag == "cling") {
            Stand(world, center);
        }
        if (lands < chain && boss.punishTicks > 0) {
            reason = "마지막 착지 전에 확정 딜 타임이 열렸다(" + std::to_string(lands) + " 번 착지, " + tag + ")";
            return false;
        }
        world.Step(Hold(0));
        const std::string now = HunterTag(world);
        if (now == tag) {
            continue;
        }
        if (now == "dive") {
            Stand(world, b.x);
        } else if (now == "leap") {
            ++leaps;
        } else if (now == "land") {
            ++lands;
            int sparksLeft = 0;
            int sparksRight = 0;
            CountFreshSparks(world, sparksLeft, sparksRight);
            if (sparksLeft != 1 || sparksRight != 1 || std::fabs(Bottom(b) - floorTop) > kEps || boss.flying) {
                reason = std::to_string(lands) + " 번째 착지에서 바닥에 내려앉아 양옆으로 낮은 Hard 불꽃을 한 발씩 내지 않았다";
                return false;
            }
            if ((boss.punishTicks > 0) != (lands == chain)) {
                reason = std::to_string(lands) + " 번째 착지에서 확정 딜 타임이 " + (lands == chain ? "열리지 않았다" : "열렸다");
                return false;
            }
        } else if (now == "recover") {
            recovered = true;
        } else if (now != "cling" && now != "aim" && !RestTag(now)) {
            reason = "2페이즈 벽 내려찍기 도중 다른 태그 " + now + " 로 넘어갔다";
            return false;
        }
        tag = now;
    }
    if (leaps != chain || lands != chain || !recovered || !RestTag(tag)) {
        reason = "2페이즈 벽 내려찍기가 뛰어오르기·착지를 SLAM_CHAIN_ANGRY 번 한 뒤 숨 고르기를 지나 거리 맞추기로 돌아가지 않았다(뛰어오르기 " +
                 std::to_string(leaps) + ", 착지 " + std::to_string(lands) + ", 다음 " + tag + ")";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 쉬는 틈이면 플레이어를 FarGap 에 세우며 input 으로 done 이 될 때까지 돌린다
bool StepKeeping(loomzero::World& world, const std::function<bool()>& done, const loomzero::Input& input) {
    const float far = FarGap();
    for (int t = 0; t < kTickLimit * 2; ++t) {
        if (done()) {
            return true;
        }
        if (RestTag(HunterTag(world))) {
            KeepGap(world, far);
        }
        world.Step(input);
    }
    return done();
}

// 플레이어 몸통 가운데를 보스 몸통 가운데에서 보스가 보는 쪽으로 이만큼 떨어진 자리에 두고 쏜다(자리 잡기 값)
constexpr float kShootGap = 40.0f;

// 보스 앞(보스가 보는 쪽 kShootGap)에 보스 쪽을 보고 발을 feetY 에 둔 플레이어가 샷 한 발을 낸다(허공이면 그 틱부터 떨어진다). charged 면 누르고
// 있던 샷 키를 떼어 다 모은 차지샷을, 아니면 샷 키를 눌러 일반 샷을 낸다. 샷이 사라지고 그 Hit 이벤트를 보스 스크립트가 처리할 때까지(히트스톱이
// 끝난 다음 틱) 돌려 줄어든 보스 체력을 돌려준다. 샷이 나가지 않았거나 사라지지 않으면 -1 이다
int ShootHunter(loomzero::World& world, float feetY, bool charged) {
    WaitFireInterval(world, charged ? HoldShot() : Hold(0));
    const loomzero::Body& b = Hunter(world).body;
    const int toward = -b.facing;
    world.Step(charged ? HoldShot(toward) : Hold(toward));
    const loomzero::Player& p = world.PlayerState();
    PlacePlayer(world, b.x + static_cast<float>(b.facing) * kShootGap - p.body.w * 0.5f, feetY - p.body.h);
    const int hp = Hunter(world).hp;
    world.Step(charged ? Hold(0) : PressShot());
    if (p.body.facing != toward || p.muzzleTick != world.TickCount() || p.muzzleCharged != charged ||
        !StepUntil(world, [&] { return world.Shots().empty(); })) {
        return -1;
    }
    for (int t = 0; t < kTickLimit && world.HitstopTicks() > 0; ++t) {
        world.Step(Hold(0));
    }
    world.Step(Hold(0));
    return hp - Hunter(world).hp;
}

// 약점: 매달린 보스의 피격 판정은 땅에 서서 쏜 차지샷(버스터 높이 + 차지샷 반지름)이 닿지 않는 높이이고, 끝까지 누른 점프의 버스터 높이에 걸친다.
// 땅에 선 보스가 맞은 차지샷과 매달린 보스가 맞은 일반 샷은 피해만 주고 브레이크 게이지를 깎지 않는다. 매달린 보스가 맞은 차지샷은 게이지를
// WEAK_POISE 만큼 깎고, 게이지가 다하면 브레이크에 빠져 벽에서 떨어진 뒤 바닥에서 비틀거린다
bool RunHunterWeakPointTest(std::string& reason) {
    loomzero::World world;
    if (!MakeHunterWorld(world, reason)) {
        return false;
    }
    const loomzero::Mob& boss = Hunter(world);
    const loomzero::Body& b = boss.body;
    const loomzero::Player& player = world.PlayerState();
    const float floorTop = FloorTop(world);
    const auto full = [&] { return player.charge == loomzero::ChargeLevel::Full; };
    if (!StepKeeping(world, [&] { return full() && RestTag(HunterTag(world)) && b.grounded && world.Shots().empty(); }, HoldShot())) {
        reason = "검사 배치가 틀렸다: 충전을 다 모은 채 보스가 쉬는 틈이 오지 않았다";
        return false;
    }
    const int groundDrop = ShootHunter(world, floorTop, true);
    if (groundDrop != kTuning.chargedShotDamage || boss.poise != boss.poiseMax) {
        reason = "땅에 선 보스가 맞은 차지샷이 차지샷 피해만 주지 않았다(체력 " + std::to_string(groundDrop) + " 줄어듦, 게이지 " + std::to_string(boss.poise) +
                 "/" + std::to_string(boss.poiseMax) + ")";
        return false;
    }
    if (!StepKeeping(world, [&] { return HunterTag(world) == "cling" && world.Shots().empty(); }, Hold(0))) {
        reason = "검사 배치가 틀렸다: 벽 매달림이 오지 않았다";
        return false;
    }
    loomzero::HitBox hurt;
    if (!world.MobHurtRegion(boss, hurt)) {
        reason = "매달린 보스에 맞는 부위가 없다";
        return false;
    }
    const float standTop = floorTop - kTuning.busterHeight - kTuning.chargedShotRadius;
    const float jumpBuster = floorTop - kTuning.busterHeight - FullJumpRise();
    if (standTop <= Bottom(hurt) || jumpBuster <= Top(hurt) || jumpBuster + framework::PerTick(kTuning.jumpSpeed) >= Bottom(hurt)) {
        reason = "매달린 보스에 땅에 서서 쏜 차지샷이 닿거나, 끝까지 누른 점프의 버스터 높이가 매달린 보스의 피격 판정에 걸치지 않는다";
        return false;
    }
    const float busterAtCenter = b.y + kTuning.busterHeight;  // 버스터가 보스 몸통 가운데 높이에 오는 발 높이
    const int normalDrop = ShootHunter(world, busterAtCenter, false);
    if (normalDrop != kTuning.shotDamage || boss.poise != boss.poiseMax) {
        reason = "매달린 보스가 맞은 일반 샷이 일반 샷 피해만 주지 않았다(체력 " + std::to_string(normalDrop) + " 줄어듦, 게이지 " + std::to_string(boss.poise) +
                 "/" + std::to_string(boss.poiseMax) + ")";
        return false;
    }
    if (!StepKeeping(world, [&] { return HunterTag(world) == "cling" && full() && world.Shots().empty(); }, HoldShot())) {
        reason = "검사 배치가 틀렸다: 충전을 다 모은 채 벽 매달림이 오지 않았다";
        return false;
    }
    const int poise = boss.poise;
    const int chargedDrop = ShootHunter(world, b.y + kTuning.busterHeight, true);
    const int want = std::max(0, poise - HunterTicks("WEAK_POISE"));
    if (chargedDrop != kTuning.chargedShotDamage || boss.poise != want) {
        reason = "매달린 보스가 맞은 차지샷이 브레이크 게이지를 WEAK_POISE 만큼 깎지 않았다(체력 " + std::to_string(chargedDrop) + " 줄어듦, 게이지 " +
                 std::to_string(poise) + " -> " + std::to_string(boss.poise) + ")";
        return false;
    }
    if (want > 0) {
        return NoRuntimeErrors(world.RuntimeErrors(), reason);
    }
    if (boss.breakTicks <= 0 || !StepUntil(world, [&] { return HunterTag(world) == "stagger"; })) {
        reason = "약점으로 게이지가 다한 보스가 브레이크에 빠져 비틀거리지 않았다(" + HunterTag(world) + ")";
        return false;
    }
    if (boss.flying || !b.grounded || std::fabs(Bottom(b) - floorTop) > kEps || boss.breakTicks <= 0) {
        reason = "약점으로 브레이크에 빠진 보스가 브레이크 중에 벽에서 떨어져 바닥에서 비틀거리지 않았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 처치: 보스가 살아 있는 동안 문이 잠기고, 쓰러뜨리면 문이 풀리고 방에 처치가 기록되며 그대로 있어도 다시 들어와도 보스는 다시 나오지 않는다
bool RunHunterDefeatTest(std::string& reason) {
    loomzero::World world;
    if (!MakeHunterWorld(world, reason)) {
        return false;
    }
    const int room = world.CurrentRoomIndex();
    if (!world.DoorsLocked() || world.BossDefeated(room)) {
        reason = "보스가 살아 있는데 문이 잠기지 않았거나 처치가 기록돼 있다";
        return false;
    }
    world.DamageMob(HunterIndex(world), Hunter(world).hp);
    if (world.FindBoss() != nullptr || world.DoorsLocked() || !world.BossDefeated(room)) {
        reason = "보스를 쓰러뜨렸는데 남아 있거나 문이 잠겨 있거나 처치가 기록되지 않았다";
        return false;
    }
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
    }
    world.WarpToRoom(room);
    for (int t = 0; t < kStayTicks; ++t) {
        world.Step(Hold(0));
        if (world.FindBoss() != nullptr || world.DoorsLocked()) {
            reason = "쓰러뜨린 보스가 다시 나왔거나 문이 다시 잠겼다";
            return false;
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

}  // namespace

void RunLoomZeroVoltHunterTests(int& passed, int& failed) {
    RunTest("LoomZero/volt_room", RunHunterRoomTest, passed, failed);
    RunTest("LoomZero/volt_sheet", RunHunterSheetTest, passed, failed);
    RunTest("LoomZero/volt_dash", RunHunterDashTest, passed, failed);
    RunTest("LoomZero/volt_just_dash", RunHunterJustDashTest, passed, failed);
    RunTest("LoomZero/volt_orb_jump", RunHunterOrbJumpTest, passed, failed);
    RunTest("LoomZero/volt_wave", RunHunterWaveTest, passed, failed);
    RunTest("LoomZero/volt_volley_jump", RunHunterVolleyJumpTest, passed, failed);
    RunTest("LoomZero/volt_wave_jump", RunHunterWaveJumpTest, passed, failed);
    RunTest("LoomZero/wall_distance", RunWallDistanceTest, passed, failed);
    RunTest("LoomZero/volt_wall_slam", RunHunterWallSlamTest, passed, failed);
    RunTest("LoomZero/volt_punish", RunHunterPunishTest, passed, failed);
    RunTest("LoomZero/volt_move_choice", RunHunterMoveChoiceTest, passed, failed);
    RunTest("LoomZero/volt_break_ground", RunHunterBreakGroundTest, passed, failed);
    RunTest("LoomZero/volt_break_air", RunHunterBreakAirTest, passed, failed);
    RunTest("LoomZero/volt_overcharge", RunHunterOverchargeTest, passed, failed);
    RunTest("LoomZero/volt_angry_dash", RunHunterAngryDashTest, passed, failed);
    RunTest("LoomZero/volt_angry_volley_jump", RunHunterAngryVolleyJumpTest, passed, failed);
    RunTest("LoomZero/volt_angry_slam", RunHunterAngrySlamTest, passed, failed);
    RunTest("LoomZero/volt_weak_point", RunHunterWeakPointTest, passed, failed);
    RunTest("LoomZero/volt_defeat", RunHunterDefeatTest, passed, failed);
}
