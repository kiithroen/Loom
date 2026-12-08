#include "World.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "Framework/HitShapes.h"
#include "Framework/Profiler.h"
#include "Loom/RuntimeTools.h"
#include "Tuning.h"

namespace loomzero {

namespace {

// 몸통 오른쪽·아래 모서리를 타일 칸으로 바꿀 때 빼는 값. 모서리가 타일 경계에 딱 붙어 있으면 다음 칸과 겹치지 않는다
constexpr float kEdge = framework::kTileEdge;
// DropThrough 가 몸통을 내리는 거리. kEdge 보다 커야 다음 틱에 발이 원웨이 윗면 아래에 있다고 본다
constexpr float kDropNudge = 1.0f;
// 부하 시험 잡몹의 스크립트(시트 이름)
constexpr std::string_view kStressScript = "Walker";

int TileOf(float px) { return framework::WorldToTile(px, kTileSize); }
float TileOrigin(int tile) { return framework::TileOrigin(tile, kTileSize); }

// 카메라 한 축: 몸통 가운데를 화면 가운데에 두고 방 밖을 비추지 않게 자른 뒤 정수 픽셀로 반올림한다. 방이 화면만 하면 0 이다
int CameraAxis(float center, float roomSize, float viewSize) {
    return framework::SnapToPixel(std::clamp(center - viewSize * 0.5f, 0.0f, std::max(0.0f, roomSize - viewSize)));
}

// 재생기의 지금 프레임에서 시트 상자 name 이 켜져 있으면(같은 이름 이벤트가 있는 프레임) out 에 월드 사각형을 넣고 true 다.
// 상자는 피벗 기준 캔버스 픽셀이고, 피벗은 몸통 아래 가운데에 온다(렌더러와 같다). flip 이면 그림과 같이 좌우로 뒤집는다
bool SheetBoxAt(const framework::SpriteAnimator& anim, const Body& body, std::string_view name, bool flip, HitBox& out) {
    const framework::SpriteAnimSet* set = anim.Set();
    framework::AnimRect r;
    if (set == nullptr || !framework::AnimBoxAt(*set, set->FindBox(name), anim.Frame(), flip, false, r)) {
        return false;
    }
    out.x = body.x + static_cast<float>(r.x) + static_cast<float>(r.w) * 0.5f;
    out.y = Bottom(body) + static_cast<float>(r.y) + static_cast<float>(r.h) * 0.5f;
    out.w = static_cast<float>(r.w);
    out.h = static_cast<float>(r.h);
    return true;
}

}  // namespace

const char* AbilityName(Ability ability) {
    switch (ability) {
        case Ability::Buster: return "Buster";
        case Ability::ChargeShot: return "ChargeShot";
        case Ability::Dash: return "Dash";
        case Ability::WallJump: return "WallJump";
        case Ability::Saber: return "Saber";
        case Ability::SaberCombo: return "SaberCombo";
        case Ability::AirSlash: return "AirSlash";
        case Ability::ChargeSaber: return "ChargeSaber";
    }
    return "";
}

const char* DummyFireName(DummyFire fire) {
    switch (fire) {
        case DummyFire::None: return "None";
        case DummyFire::Straight: return "Straight";
        case DummyFire::Aimed: return "Aimed";
        case DummyFire::Spread: return "Spread";
    }
    return "";
}

const char* ShotKindName(ShotKind kind) {
    switch (kind) {
        case ShotKind::Normal: return "Normal";
        case ShotKind::Hard: return "Hard";
    }
    return "";
}

World::World() {
    RegisterHost();
    // 플레이어와 방 스폰 글자가 띄우는 스크립트가 모두 있어야 모듈을 쓴다. 없으면 돌던 모듈을 그대로 둔다
    runtime_.SetModuleCheck([](const loom::Module& module) -> std::optional<std::string> {
        if (module.FindScript("Player") < 0) {
            return "Player 스크립트가 없다";
        }
        for (const SpawnGlyph& entry : SpawnGlyphs()) {
            if (module.FindScript(entry.script) < 0) {
                return std::string(entry.script) + " 스크립트가 없다";
            }
        }
        return std::nullopt;
    });
}

bool World::LoadScripts(const std::filesystem::path& dir, std::string& error, loom::FolderReader read) {
    if (!runtime_.LoadDirectory(dir, error, framework::kTickRate, read)) {
        return false;
    }
    ForgetInstances();
    Reset();
    return true;
}

bool World::LoadSource(std::string_view source, std::string& error) {
    if (!runtime_.LoadSource(source, error, framework::kTickRate)) {
        return false;
    }
    ForgetInstances();
    Reset();
    return true;
}

bool World::ReloadScripts(const std::filesystem::path& dir, std::string& error, loom::FolderReader read) {
    if (!runtime_.LoadDirectory(dir, error, framework::kTickRate, read)) {
        return false;
    }
    ForgetInstances();
    player_.wallSliding = false;
    player_.charge = 0;
    player_.saberCharge = 0;
    player_.swing = {};
    player_.anim.scripted = AnimOverride::None;
    if (player_.deadTicks == 0) {
        SpawnPlayerScript();
    }
    if (transition_.phase == TransitionPhase::None) {
        CullAndSpawnMobs();
    }
    return true;
}

bool World::LoadSprites(const std::filesystem::path& dir, std::string& error, loom::FolderReader read) {
    std::vector<CharacterSheet> next;
    if (!LoadCharacterSheets(dir, next, error, read)) {
        return false;
    }
    // 새 시트로 다시 묶은 뒤에 옛 시트를 버린다(재생기가 옛 시트를 가리키는 동안 없애지 않는다)
    std::vector<CharacterSheet> old = std::move(sprites_);
    sprites_ = std::move(next);
    player_.anim.animator.Bind(SheetFor(kPlayerSheet));
    for (Mob& mob : mobs_) {
        mob.anim.animator.Bind(SheetFor(mob.script));
    }
    return true;
}

bool World::SetRooms(std::vector<Room> next, std::string& error) {
    int start = -1;
    if (!LinkRooms(next, start, error)) {
        return false;
    }
    if (next == rooms_) {
        return true;
    }
    // 옛 방의 스폰 지점을 가리키는 잡몹을 먼저 지운다
    mobs_.DespawnAll(runtime_.Scheduler());
    rooms_ = std::move(next);
    start_ = start;
    current_ = start;
    Reset();
    return true;
}

bool World::LoadRooms(const std::vector<RoomSource>& sources, std::string& error) {
    std::vector<Room> next;
    next.reserve(sources.size());
    for (const RoomSource& source : sources) {
        Room room;
        if (!ParseRoom(source.name, source.text, room, error)) {
            return false;
        }
        next.push_back(std::move(room));
    }
    return SetRooms(std::move(next), error);
}

bool World::LoadLdtkRooms(std::string_view source, std::string_view json, std::string& error) {
    std::vector<Room> next;
    if (!AppendLdtkRooms(source, json, next, error)) {
        return false;
    }
    return SetRooms(std::move(next), error);
}

bool World::LoadRoomDirectory(const std::filesystem::path& dir, std::string& error, loom::FolderReader read) {
    std::vector<loom::FolderFile> files;
    if (!read(dir, ".ldtk", "LDtk 프로젝트", files, error)) {
        return false;
    }
    // 파일 이름 순서, 파일 안에서는 레벨 순서가 방 인덱스다
    std::vector<Room> next;
    for (const loom::FolderFile& file : files) {
        if (!AppendLdtkRooms(file.name, file.text, next, error)) {
            return false;
        }
    }
    return SetRooms(std::move(next), error);
}

bool World::LoadRoomText(std::string_view name, std::string_view text, std::string& error) {
    return LoadRooms({{std::string(name), std::string(text)}}, error);
}

void World::ForgetInstances() {
    mobs_.Clear();
    player_.instance = -1;
    spawnStates_.assign(CurrentRoom().spawns.size(), {});
}

void World::Reset() {
    // 시작 칸의 가운데 바닥에 발을 둔다
    const Room& start = rooms_[static_cast<size_t>(start_)];
    respawn_.room = start_;
    respawn_.x = framework::TileCenter(start.playerTx, kTileSize);
    respawn_.feetY = TileOrigin(start.playerTy + 1);
    respawn_.facing = 1;
    bossDefeated_.assign(rooms_.size(), 0);
    damageLog_.clear();
    sfxEvents_.clear();
    jumpWasHeld_ = false;
    shotWasHeld_ = false;
    attackWasHeld_ = false;
    tick_ = 0;
    scriptRandom_->Seed(seed_);
    Respawn();
}

void World::Respawn() {
    loom::Scheduler* sched = runtime_.Scheduler();
    mobs_.DespawnAll(sched);
    if (sched && player_.instance >= 0) {
        sched->Despawn(player_.instance);
    }
    transition_ = {};
    current_ = respawn_.room;
    spawnStates_.assign(CurrentRoom().spawns.size(), {});
    player_ = {};
    player_.hp = kTuning.playerMaxHp;
    player_.anim.animator.Bind(SheetFor(kPlayerSheet));
    Body& body = player_.body;
    body.w = kTuning.playerWidth;
    body.h = kTuning.playerHeight;
    body.x = respawn_.x;
    body.y = respawn_.feetY - body.h * 0.5f;
    body.facing = respawn_.facing;
    shots_.clear();
    enemyShots_.clear();
    explosions_.clear();
    hitSparks_.clear();
    dusts_.clear();
    dodgeGhost_ = {};
    aberration_.Clear();
    shake_.Clear();
    hitstopTicks_ = 0;
    hitstopPresses_ = {};
    zoom_ = {1.0f, 1.0f};
    focusWeight_ = {};
    focusX_ = {};
    focusY_ = {};
    SpawnPlayerScript();
    UpdateCamera();
    CullAndSpawnMobs();
}

void World::SpawnPlayerScript() {
    loom::Scheduler* sched = runtime_.Scheduler();
    player_.instance = sched ? sched->SpawnScript("Player") : -1;
}

void World::Send(int instance, std::string_view event) {
    loom::Scheduler* sched = runtime_.Scheduler();
    if (sched && instance >= 0 && sched->IsAlive(instance)) {
        sched->SendEvent(instance, event, {});
    }
}

void World::Step(const Input& input) {
    ++tick_;
    aberration_.Step();
    shake_.Step();
    // 연출 카메라는 문 전환·쓰러짐과 상관없이 틱마다 옮긴다. 이번 틱 스크립트가 새로 건 보간은 다음 틱부터 옮겨진다
    zoom_.Step();
    focusWeight_.Step();
    focusX_.Step();
    focusY_.Step();
    if (transition_.phase != TransitionPhase::None) {
        // 전환 중에는 스크립트와 물리를 멈추고 누른 이벤트를 버린다. 키 이전 상태는 그대로 두어 전환 중에 뗀 키는 전환 뒤 첫 틱에 뗀 이벤트로 간다.
        // 그래서 스크립트가 받는 누름·뗌은 짝이 맞는다
        LOOM_PROFILE_SCOPE("Transition");
        // 전환이 시작된 틱에 생긴 히트스톱은 버린다(전환 뒤에 멈추지 않게)
        hitstopTicks_ = 0;
        hitstopPresses_ = {};
        StepTransition();
        UpdateAnimations();
        return;
    }
    // 히트스톱 중에는 이 값만 줄이고 나머지(스크립트·물리·샷·피격·애니메이션·효과 틱)를 멈춘다. 누른 키는 모아 두었다가 끝난 첫 틱에
    // 누른 이벤트로 보내고 그 틱은 누르고 있는 것으로 친다. 그동안 뗀 키는 다음 틱에 뗀 이벤트로 가서 짧게 두드린 점프도 한 틱 누른 낮은
    // 점프가 된다. 누르고 있던 키를 떼었다 다시 눌렀으면 뗌을 먼저 보낸다. 그래서 누름·뗌은 짝이 맞는다
    if (hitstopTicks_ > 0) {
        --hitstopTicks_;
        hitstopPresses_.jump = hitstopPresses_.jump || input.jumpPressed;
        hitstopPresses_.dash = hitstopPresses_.dash || input.dashPressed;
        hitstopPresses_.shot = hitstopPresses_.shot || input.shotPressed;
        hitstopPresses_.attack = hitstopPresses_.attack || input.attackPressed;
        return;
    }
    const HeldPresses held = std::exchange(hitstopPresses_, {});
    // 쓰러져 있는 동안은 플레이어 스크립트가 없으므로 이벤트를 보내지 않는다(Send 가 걸러 낸다). 키 이전 상태는 그대로 따라간다
    const bool alive = player_.deadTicks == 0;
    player_.moveX = alive ? std::clamp(input.moveX, -1, 1) : 0;
    player_.downHeld = alive && input.downHeld;
    player_.attackHeld = alive && input.attackHeld;
    player_.shotHeld = alive && input.shotHeld;
    // 누름·뗌 이벤트를 보내고 키의 이전 상태를 고친다. buffered 는 히트스톱 중에 모아 둔 누름이다
    const auto sendKey = [this](bool pressed, bool isHeld, bool buffered, bool& wasHeld, const char* pressEvent,
                                const char* releaseEvent) {
        if (wasHeld && (!isHeld || buffered)) {
            Send(player_.instance, releaseEvent);
        }
        if (pressed || buffered) {
            Send(player_.instance, pressEvent);
        }
        wasHeld = isHeld || buffered;
    };
    sendKey(input.jumpPressed, input.jumpHeld, held.jump, jumpWasHeld_, "JumpPressed", "JumpReleased");
    if (input.dashPressed || held.dash) {
        Send(player_.instance, "DashPressed");
    }
    sendKey(input.shotPressed, input.shotHeld, held.shot, shotWasHeld_, "ShotPressed", "ShotReleased");
    sendKey(input.attackPressed, input.attackHeld, held.attack, attackWasHeld_, "AttackPressed", "AttackReleased");

    {
        LOOM_PROFILE_SCOPE("Script");
        runtime_.Tick();
    }
    // 효과 틱은 효과를 만드는 단계(물리의 움직임 먼지, 구덩이·가시, 샷, 베기)보다 먼저라서 이번 틱에 생긴 효과는 온전한 틱 수만큼 그려진다
    UpdateEffects();
    {
        LOOM_PROFILE_SCOPE("Physics");
        if (alive) {
            MovePlayer();
        }
        for (Mob& mob : mobs_) {
            mob.body.vx = static_cast<float>(mob.body.facing) * mob.walkSpeed;
            MoveBody(mob.body, kTuning.maxFallSpeed);
        }
    }
    TryEnterDoor();
    UpdateCamera();
    // 몸통이 방 아래로 다 빠지면(구덩이) 무적이어도 쓰러진다. 폭발은 화면 아래 가장자리(방 아래 끝에서 반 칸 위)에 남긴다
    if (alive) {
        if (const float roomBottom = CurrentRoom().PixelHeight(); Top(player_.body) >= roomBottom) {
            KillPlayer(player_.body.x, roomBottom - static_cast<float>(kTileSize) * 0.5f);
        }
    }
    // 가시: 무적(invulnTicks)이 아닐 때만 즉사한다. 무적 틱은 CheckPlayerHits 가 줄이므로 이번 틱에는 아직 그대로다.
    // 체력이 다한 것과 같은 흐름이라 폭발은 몸통 가운데에 남기고 피격 연출(색수차·흔들림·히트스톱)도 건다
    if (alive && !practice_.godMode && player_.deadTicks == 0 && player_.invulnTicks == 0 && TouchesSpike()) {
        HurtFeedback();
        KillPlayer(player_.body.x, player_.body.y);
    }
    {
        LOOM_PROFILE_SCOPE("Shots");
        MoveShots();
        MoveEnemyShots();
    }
    {
        LOOM_PROFILE_SCOPE("Attack");
        PlayerAttack();
    }
    if (transition_.phase == TransitionPhase::None) {
        LOOM_PROFILE_SCOPE("PlayerHits");
        CheckPlayerHits();
    }
    {
        LOOM_PROFILE_SCOPE("CullSpawn");
        CullAndSpawnMobs();
    }
    // 쓰러진 틱에는 줄이지 않는다. 그래서 쓰러진 틱 뒤 respawnTicks 번째 틱에 다시 시작한다
    if (!alive && --player_.deadTicks == 0) {
        Respawn();
    }
    UpdateAnimations();
}

void World::UpdateAnimations() {
    LOOM_PROFILE_SCOPE("Animation");
    if (player_.anim.animator.Set() != nullptr) {
        StepCharacterAnim(player_.anim, PlayerAnimTag(player_));
    }
    for (Mob& mob : mobs_) {
        if (const framework::SpriteAnimSet* set = mob.anim.animator.Set()) {
            StepCharacterAnim(mob.anim, MobAnimTag(mob, *set));
        }
    }
}

const framework::SpriteAnimSet* World::SheetFor(std::string_view name) const {
    for (const CharacterSheet& sheet : sprites_) {
        if (sheet.name == name) {
            return sheet.set.get();
        }
    }
    return nullptr;
}

int World::DrawnFootY(const Body& body, float offsetX) const {
    const float slope =
        body.grounded ? framework::StandingSlopeDy(CurrentRoom().Grid(), body.x, body.y, body.w, body.h) : 0.0f;
    return framework::SnapFootY(body.x + offsetX, Bottom(body), slope);
}

bool World::IsSwinging() const {
    const Player& p = player_;
    const framework::SpriteAnimator& anim = p.anim.animator;
    return p.deadTicks == 0 && !p.swing.tag.empty() && p.anim.scripted == AnimOverride::Once && anim.Current() == p.swing.tag &&
           !anim.IsFinished();
}

HitBox World::PlayerHurtBox() const {
    const Body& b = player_.body;
    HitBox slice;
    if (SheetBoxAt(player_.anim.animator, b, kHurtBox, b.facing < 0, slice)) {
        return slice;
    }
    const float gap = std::clamp(kTuning.playerHurtFootGap, 0.0f, b.h);
    const float w = std::clamp(kTuning.playerHurtWidth, 0.0f, b.w);
    const float h = std::clamp(kTuning.playerHurtHeight, 0.0f, b.h - gap);
    const float bottom = Bottom(b) - gap;
    return {b.x, bottom - h * 0.5f, w, h};
}

bool World::PlayerAttackBox(HitBox& out) const {
    return IsSwinging() && SheetBoxAt(player_.anim.animator, player_.body, kAttackBox, player_.body.facing < 0, out);
}

HitBox World::MobHurtBox(const Mob& mob) const {
    HitBox slice;
    if (SheetBoxAt(mob.anim.animator, mob.body, kHurtBox, MobDrawnFlipped(mob), slice)) {
        return slice;
    }
    return {mob.body.x, mob.body.y, mob.body.w, mob.body.h};
}

bool World::MobAttackBox(const Mob& mob, HitBox& out) const {
    if (mob.anim.scripted == AnimOverride::None || mob.anim.animator.IsFinished()) {
        return false;
    }
    return SheetBoxAt(mob.anim.animator, mob.body, kAttackBox, MobDrawnFlipped(mob), out);
}

bool World::MobDrawnFlipped(const Mob& mob) const {
    if (MobScript(mob) == "Turret") {
        return player_.body.x < mob.body.x;
    }
    return mob.body.facing < 0;
}

std::string_view World::MobScript(const Mob& mob) const { return mob.script; }

bool World::DoorsLocked() const {
    return CurrentRoom().bossSpawn >= 0 && !BossDefeated(current_);
}

const Mob* World::FindBoss() const {
    for (const Mob& mob : mobs_) {
        if (mob.boss) {
            return &mob;
        }
    }
    return nullptr;
}

// 몸통 전체가 문 높이 안에 든 채로 문에 붙어 그쪽으로 밀고 있으면 전환을 시작한다. 보스가 살아 있는 방은 문이 잠겨 시작하지 않는다
void World::TryEnterDoor() {
    if (DoorsLocked() || player_.hurtTicks > 0 || player_.deadTicks > 0 || IsSwinging()) {
        return;
    }
    const int side = player_.moveX;
    const Room& room = CurrentRoom();
    const Door* door = side != 0 ? room.DoorOn(side) : nullptr;
    if (!door) {
        return;
    }
    const Body& b = player_.body;
    const bool touching = side > 0 ? Right(b) >= TileOrigin(room.width - 1) - kEdge : Left(b) <= TileOrigin(1) + kEdge;
    const bool inside = Top(b) >= TileOrigin(door->ty0) - kEdge && Bottom(b) <= TileOrigin(door->ty1 + 1) + kEdge;
    if (!touching || !inside) {
        return;
    }
    transition_ = {};
    transition_.phase = TransitionPhase::Opening;
    EmitSfx(Sfx::Door);
    transition_.side = side;
    transition_.fromRoom = current_;
    transition_.toRoom = door->targetRoom;
}

void World::StepTransition() {
    Transition& t = transition_;
    ++t.tick;
    switch (t.phase) {
        case TransitionPhase::Opening:
            if (t.tick >= kTuning.doorTicks) {
                BeginScroll();
            }
            break;
        case TransitionPhase::Scrolling: {
            const float progress = std::min(1.0f, static_cast<float>(t.tick) / static_cast<float>(kTuning.scrollTicks));
            player_.body.x = t.startX + (t.endX - t.startX) * progress;
            cameraX_ = framework::SnapToPixel(t.startCameraX + (t.endCameraX - t.startCameraX) * progress);
            cameraY_ = framework::SnapToPixel(t.startCameraY + (t.endCameraY - t.startCameraY) * progress);
            if (t.tick >= kTuning.scrollTicks) {
                t.phase = TransitionPhase::Closing;
                t.tick = 0;
            }
            break;
        }
        case TransitionPhase::Closing:
            if (t.tick >= kTuning.doorTicks) {
                transition_ = {};
                respawn_ = {current_, player_.body.x, Bottom(player_.body), player_.body.facing};
                UpdateCamera();
                CullAndSpawnMobs();
            }
            break;
        case TransitionPhase::None:
            break;
    }
}

// 방을 바꾸고 플레이어·카메라 좌표를 새 방 기준으로 옮긴다. 오른쪽 문으로 나가면 옛 방이 새 방 왼쪽에, 왼쪽 문이면 오른쪽에 붙어 있고,
// 세로로는 두 문 아래끝이 같은 높이에 오게 붙어 있다고 본다. 플레이어 y 는 그 차이만큼 옮긴다(LinkRooms 가 두 문의 칸 수가 같음을 보장하므로
// 몸통은 새 문 높이 안에 든다). 카메라는 이 이어 붙인 좌표에서 가로로 정확히 한 화면 흐르고(문 앞의 카메라는 옛 방 끝에서 잘려 있다),
// 세로로는 같은 비율로 새 방에서 UpdateCamera 가 정할 높이까지 옮긴다
void World::BeginScroll() {
    Transition& t = transition_;
    const Room& from = rooms_[static_cast<size_t>(t.fromRoom)];
    const Room& to = rooms_[static_cast<size_t>(t.toRoom)];
    mobs_.DespawnAll(runtime_.Scheduler());
    shots_.clear();
    enemyShots_.clear();
    explosions_.clear();
    hitSparks_.clear();
    dusts_.clear();
    dodgeGhost_ = {};
    Player& p = player_;
    Body& b = p.body;
    const Door* exitDoor = from.DoorOn(t.side);
    const Door* entryDoor = to.DoorOn(-t.side);
    t.prevOffsetX = t.side > 0 ? -from.PixelWidth() : to.PixelWidth();
    t.prevOffsetY = exitDoor && entryDoor ? TileOrigin(entryDoor->ty1 - exitDoor->ty1) : 0.0f;
    b.x += t.prevOffsetX;
    b.y += t.prevOffsetY;
    t.startX = b.x;
    // 들어온 문 바로 안쪽: 몸통 왼쪽이 왼쪽 문 칸의 오른쪽 면에, 또는 몸통 오른쪽이 오른쪽 문 칸의 왼쪽 면에 닿는 자리
    t.endX = t.side > 0 ? framework::CenterFromMinEdge(TileOrigin(1), b.w)
                        : framework::CenterFromMaxEdge(TileOrigin(to.width - 1), b.w);
    t.startCameraX = static_cast<float>(cameraX_) + t.prevOffsetX;
    t.endCameraX = t.side > 0 ? 0.0f : std::max(0.0f, to.PixelWidth() - static_cast<float>(kVirtualWidth));
    t.startCameraY = static_cast<float>(cameraY_) + t.prevOffsetY;
    t.endCameraY = static_cast<float>(CameraAxis(b.y, to.PixelHeight(), static_cast<float>(kViewHeight)));
    cameraX_ = framework::SnapToPixel(t.startCameraX);
    cameraY_ = framework::SnapToPixel(t.startCameraY);
    b.vx = 0.0f;
    b.vy = 0.0f;
    b.facing = t.side;
    p.dashTicks = 0;
    p.dodgeTicks = 0;
    p.kickTicks = 0;
    p.hurtTicks = 0;
    p.wallSliding = false;
    p.dashJump = false;
    p.swing = {};
    p.anim.scripted = AnimOverride::None;
    current_ = t.toRoom;
    spawnStates_.assign(to.spawns.size(), {});
    t.phase = TransitionPhase::Scrolling;
    t.tick = 0;
}

float World::DoorOpenAmount(int roomIndex, int side) const {
    const Transition& t = transition_;
    const bool exitDoor = roomIndex == t.fromRoom && side == t.side;
    const bool entryDoor = roomIndex == t.toRoom && side == -t.side;
    const float doorProgress = std::min(1.0f, static_cast<float>(t.tick) / static_cast<float>(kTuning.doorTicks));
    switch (t.phase) {
        case TransitionPhase::Opening:
            return exitDoor ? doorProgress : 0.0f;
        case TransitionPhase::Scrolling:
            return exitDoor || entryDoor ? 1.0f : 0.0f;
        case TransitionPhase::Closing:
            return entryDoor ? 1.0f - doorProgress : 0.0f;
        case TransitionPhase::None:
            break;
    }
    return 0.0f;
}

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
        AddDust(DustKind::Dash, backX, FootFloorY(b, backX), b.facing);
    }
    if (p.kickTicks > 0 && p.kickTicks == kTuning.wallKickTicks) {
        AddDust(DustKind::WallKick, b.facing > 0 ? Left(b) : Right(b), Bottom(b), b.facing);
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
        AddDust(DustKind::Land, b.x, Bottom(b), b.facing);
        EmitSfx(Sfx::Land);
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
            AddDust(DustKind::WallSlide, b.facing > 0 ? Left(b) : Right(b), Bottom(b), b.facing);
        }
    } else {
        p.wallSlideTicks = 0;
    }
}

void World::TeleportPlayer(float x, float y) {
    player_.body.x = x;
    player_.body.y = y;
    player_.body.vx = 0.0f;
    player_.body.vy = 0.0f;
}

void World::WarpTo(int roomIndex, float x, float y) {
    respawn_ = {roomIndex, x, y + kTuning.playerHeight * 0.5f, 1};
    Respawn();
}

void World::DamageMob(size_t index, int damage) {
    if (index < mobs_.Size() && mobs_.IsLive(index) && HitMob(index, damage, DamageSource::Debug)) {
        mobs_.Compact();
    }
}

void World::SetAbility(Ability ability, bool on) {
    const uint32_t bit = 1u << static_cast<uint32_t>(ability);
    abilities_ = on ? (abilities_ | bit) : (abilities_ & ~bit);
}

bool World::SpawnDebugMob(std::string_view script, float x, float feetY) {
    loom::Scheduler* sched = runtime_.Scheduler();
    const SpawnGlyph* entry = FindSpawnScript(script);
    if (!sched || entry == nullptr) {
        return false;
    }
    Mob mob;
    mob.debug = true;
    mob.boss = entry->boss;
    mob.script = entry->script;
    mob.body.w = kTuning.mobWidth;
    mob.body.h = kTuning.mobHeight;
    mob.body.x = x;
    mob.body.y = feetY - mob.body.h * 0.5f;
    mob.body.facing = player_.body.x < mob.body.x ? -1 : 1;
    mob.anim.animator.Bind(SheetFor(mob.script));
    return mobs_.Spawn(*sched, mob.script, {}, std::move(mob)) >= 0;
}

void World::DespawnAllMobs() {
    for (SpawnState& state : spawnStates_) {
        state.instance = -1;
    }
    mobs_.DespawnAll(runtime_.Scheduler());
}

void World::KillAllMobs() {
    for (size_t i = 0; i < mobs_.Size(); ++i) {
        if (mobs_.IsLive(i)) {
            KillMob(i);
        }
    }
    mobs_.Compact();
}

void World::KillMobAt(size_t index) {
    if (index < mobs_.Size() && mobs_.IsLive(index)) {
        KillMob(index);
        mobs_.Compact();
    }
}

void World::SetMobHp(size_t index, int hp) {
    if (index >= mobs_.Size() || !mobs_.IsLive(index)) {
        return;
    }
    Mob& mob = mobs_[index];
    mob.hp = std::max(hp, 1);
    mob.maxHp = std::max(mob.maxHp, mob.hp);
}

void World::SetPlayerHp(int hp) {
    if (player_.deadTicks == 0) {
        player_.hp = std::clamp(hp, 1, kTuning.playerMaxHp);
    }
}

void World::SetRespawnHere() {
    if (transition_.phase != TransitionPhase::None) {
        return;
    }
    respawn_ = {current_, player_.body.x, Bottom(player_.body), player_.body.facing};
}

int World::FindRoomIndex(std::string_view name) const {
    for (size_t i = 0; i < rooms_.size(); ++i) {
        if (rooms_[i].name == name) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void World::WarpToRoom(int roomIndex) {
    if (roomIndex < 0 || roomIndex >= static_cast<int>(rooms_.size())) {
        return;
    }
    const Room& room = rooms_[static_cast<size_t>(roomIndex)];
    const float bodyW = kTuning.playerWidth;
    float x = framework::TileCenter(room.width / 2, kTileSize);
    float feetY = TileOrigin(room.height - 1);
    if (room.entryTx >= 0) {
        x = framework::TileCenter(room.entryTx, kTileSize);
        feetY = TileOrigin(room.entryTy + 1);
    } else if (room.hasStart) {
        x = framework::TileCenter(room.playerTx, kTileSize);
        feetY = TileOrigin(room.playerTy + 1);
    } else if (const Door* door = room.DoorOn(-1)) {
        x = framework::CenterFromMinEdge(TileOrigin(1), bodyW);
        feetY = TileOrigin(door->ty1 + 1);
    } else if (const Door* door = room.DoorOn(1)) {
        x = framework::CenterFromMaxEdge(TileOrigin(room.width - 1), bodyW);
        feetY = TileOrigin(door->ty1 + 1);
    }
    WarpTo(roomIndex, x, feetY - kTuning.playerHeight * 0.5f);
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

float CameraTween::Value() const {
    if (elapsed >= ticks) {
        return to;
    }
    const float t = static_cast<float>(elapsed) / static_cast<float>(ticks);
    return from + (to - from) * t * t * (3.0f - 2.0f * t);
}

void CameraTween::Start(float target, int durationTicks) {
    from = Value();
    to = target;
    ticks = std::max(0, durationTicks);
    elapsed = 0;
}

void World::ZoomCamera(float zoom, int ticks) {
    zoom_.Start(std::clamp(zoom, kMinCameraZoom, kMaxCameraZoom), ticks);
}

void World::FocusCamera(float x, float y, int ticks) {
    // 추적 중이었으면 초점 점을 바로 두고 섞는 비율만 옮긴다. 초점이 있었으면 그 점에서 새 점으로 옮긴다
    if (focusWeight_.to == 0.0f && focusWeight_.Done()) {
        focusX_.Start(x, 0);
        focusY_.Start(y, 0);
    } else {
        focusX_.Start(x, ticks);
        focusY_.Start(y, ticks);
    }
    focusWeight_.Start(1.0f, ticks);
}

void World::FollowCamera(int ticks) { focusWeight_.Start(0.0f, ticks); }

RenderCamera World::ViewCamera() const {
    const float weight = focusWeight_.Value();
    const float zoom = zoom_.Value();
    if (zoom == 1.0f && weight == 0.0f) {
        return {static_cast<float>(cameraX_), static_cast<float>(cameraY_), 1.0f};
    }
    RenderCamera cam;
    cam.zoom = zoom;
    const float logicX = static_cast<float>(cameraX_) + static_cast<float>(kVirtualWidth) * 0.5f;
    const float logicY = static_cast<float>(cameraY_) + static_cast<float>(kViewHeight) * 0.5f;
    cam.x = logicX + (focusX_.Value() - logicX) * weight - cam.Width() * 0.5f;
    cam.y = logicY + (focusY_.Value() - logicY) * weight - cam.Height() * 0.5f;
    if (transition_.phase != TransitionPhase::Scrolling) {
        // 축마다 방이 보이는 폭보다 넓으면 방 안으로 자르고, 좁으면 방을 가운데 둔다
        auto fit = [](float pos, float view, float room) {
            return room >= view ? std::clamp(pos, 0.0f, room - view) : (room - view) * 0.5f;
        };
        const Room& room = CurrentRoom();
        cam.x = fit(cam.x, cam.Width(), room.PixelWidth());
        cam.y = fit(cam.y, cam.Height(), room.PixelHeight());
    }
    return cam;
}

// 플레이어 몸통 가운데를 화면(HUD 아래 영역) 가운데에 두되 방 밖을 비추지 않게 가로·세로를 따로 자르고 정수 픽셀로 반올림한다
void World::UpdateCamera() {
    const Room& room = CurrentRoom();
    cameraX_ = CameraAxis(player_.body.x, room.PixelWidth(), static_cast<float>(kVirtualWidth));
    cameraY_ = CameraAxis(player_.body.y, room.PixelHeight(), static_cast<float>(kViewHeight));
}

// 카메라를 좌우로 cullMargin, 위아래로 cullMarginY 만큼 넓힌 범위를 벗어났거나 방 아래로 다 빠진(구덩이) 잡몹을 폭발 없이 지우고,
// 범위 밖에서 안으로 들어온 빈 스폰 지점에서 잡몹을 띄운다. 그래서 띄운 지점이 범위 안에 머무는 동안에는 잡몹이 사라져도 다시 나오지 않는다.
// 지운 칸은 순회를 마친 뒤 Compact 로 걷어 내고, Compact 가 인덱스를 바꾸므로 스폰 지점은 인스턴스 번호로 잡몹을 가리킨다
void World::CullAndSpawnMobs() {
    const float left = static_cast<float>(cameraX_) - kTuning.cullMargin;
    const float right = static_cast<float>(cameraX_ + kVirtualWidth) + kTuning.cullMargin;
    const float top = static_cast<float>(cameraY_) - kTuning.cullMarginY;
    const float bottom = static_cast<float>(cameraY_ + kViewHeight) + kTuning.cullMarginY;
    const float roomBottom = CurrentRoom().PixelHeight();
    bool culled = false;
    for (size_t i = 0; i < mobs_.Size(); ++i) {
        if (!mobs_.IsLive(i)) {
            continue;
        }
        const Body& body = mobs_[i].body;
        const bool outside = Right(body) < left || Left(body) > right || Bottom(body) < top || Top(body) > bottom;
        // 보스는 화면 밖으로 나가도 지우지 않는다(보스 방에는 구덩이가 없다). 디버그 잡몹은 화면 밖에서는 남기고 방 아래로 빠지면 지운다
        const Mob& m = mobs_[i];
        if (!m.boss && ((outside && !m.debug) || Top(body) >= roomBottom)) {
            const int spawnPoint = mobs_[i].spawnPoint;
            if (spawnPoint >= 0) {
                spawnStates_[static_cast<size_t>(spawnPoint)].instance = -1;
            }
            mobs_.Despawn(runtime_.Scheduler(), i);
            culled = true;
        }
    }
    if (culled) {
        mobs_.Compact();
    }
    for (size_t s = 0; s < CurrentRoom().spawns.size(); ++s) {
        const float sx = framework::TileCenter(CurrentRoom().spawns[s].tx, kTileSize);
        const float sy = framework::TileCenter(CurrentRoom().spawns[s].ty, kTileSize);
        const bool inView = sx >= left && sx <= right && sy >= top && sy <= bottom;
        SpawnState& state = spawnStates_[s];
        const bool defeated = CurrentRoom().spawns[s].boss && BossDefeated(current_);
        if (inView && !state.wasInView && state.instance < 0 && !defeated) {
            SpawnMob(s);
        }
        state.wasInView = inView;
    }
}

void World::SpawnMob(size_t spawnIndex) {
    loom::Scheduler* sched = runtime_.Scheduler();
    if (!sched) {
        return;
    }
    const SpawnPoint& point = CurrentRoom().spawns[spawnIndex];
    Mob mob;
    mob.spawnPoint = static_cast<int>(spawnIndex);
    mob.boss = point.boss;
    mob.script = FindSpawnScript(point.script)->script;
    mob.body.w = kTuning.mobWidth;
    mob.body.h = kTuning.mobHeight;
    // 스폰 칸 가운데 바닥에 발을 둔다
    mob.body.x = framework::TileCenter(point.tx, kTileSize);
    mob.body.y = TileOrigin(point.ty + 1) - mob.body.h * 0.5f;
    // 나타날 때 플레이어 쪽을 본다
    mob.body.facing = player_.body.x < mob.body.x ? -1 : 1;
    mob.anim.animator.Bind(SheetFor(mob.script));
    const int index = mobs_.Spawn(*sched, point.script, {}, std::move(mob));
    if (index >= 0) {
        spawnStates_[spawnIndex].instance = mobs_[static_cast<size_t>(index)].instance;
    }
}

int World::SpawnStressMobs(int count) {
    loom::Scheduler* sched = runtime_.Scheduler();
    if (!sched || count <= 0 || transition_.phase != TransitionPhase::None) {
        return 0;
    }
    // 화면 안에 몸통 전체가 드는 칸 중에서, 몸통 높이만큼 빈칸이고 바로 아래가 방 안의 고체·원웨이(경사는 뺀다)인 칸을 모은다.
    // 양 끝 열(벽·문)은 뺀다
    const Room& room = CurrentRoom();
    const auto tileF = static_cast<float>(kTileSize);
    const int rows = static_cast<int>(std::ceil(kTuning.mobHeight / tileF));
    const int firstTx = std::max(1, static_cast<int>(std::ceil(static_cast<float>(cameraX_) / tileF)));
    const int lastTx = std::min(room.width - 2, TileOf(static_cast<float>(cameraX_ + kVirtualWidth)) - 1);
    const int firstTy = std::max(rows - 1, static_cast<int>(std::ceil(static_cast<float>(cameraY_) / tileF)) + rows - 1);
    const int lastTy = std::min(room.height - 2, TileOf(static_cast<float>(cameraY_ + kViewHeight)) - 1);
    std::vector<std::pair<int, int>> cells;
    for (int ty = firstTy; ty <= lastTy; ++ty) {
        for (int tx = firstTx; tx <= lastTx; ++tx) {
            const framework::TileShape floor = room.ShapeAt(tx, ty + 1);
            bool clear = floor == framework::TileShape::Solid || floor == framework::TileShape::OneWay;
            for (int r = 0; r < rows && clear; ++r) {
                clear = room.ShapeAt(tx, ty - r) == framework::TileShape::Empty;
            }
            if (clear) {
                cells.emplace_back(tx, ty);
            }
        }
    }
    if (cells.empty()) {
        return 0;
    }
    // 칸을 한 바퀴 돌 때마다 칸 안에서 황금비 간격만큼 비켜 세운다
    const float slack = std::max(0.0f, static_cast<float>(kTileSize) - kTuning.mobWidth);
    int spawned = 0;
    for (int i = 0; i < count; ++i) {
        const auto [tx, ty] = cells[static_cast<size_t>(i) % cells.size()];
        const size_t lap = static_cast<size_t>(i) / cells.size();
        const float frac = std::fmod(static_cast<float>(lap) * 0.618034f, 1.0f);
        Mob mob;
        mob.stress = true;
        mob.script = kStressScript;
        mob.body.w = kTuning.mobWidth;
        mob.body.h = kTuning.mobHeight;
        mob.body.x = framework::CenterFromMinEdge(TileOrigin(tx) + slack * frac, mob.body.w);
        mob.body.y = TileOrigin(ty + 1) - mob.body.h * 0.5f;
        mob.body.facing = i % 2 == 0 ? 1 : -1;
        mob.anim.animator.Bind(SheetFor(kStressScript));
        if (mobs_.Spawn(*sched, kStressScript, {}, std::move(mob)) < 0) {
            break;
        }
        ++spawned;
    }
    return spawned;
}

// 바라보는 쪽 몸통 바로 옆, 몸통 가운데 높이에 샷을 낸다. 일반 샷은 화면에 maxShots 발이 있으면 나가지 않고,
// 차지샷은 모은 것을 잃지 않게 그 제한을 받지 않는다. 머즐 플래시는 낸 틱을 적어 두고 렌더러가 지난 틱 수로 그린다
// (효과 틱보다 먼저 쏘아도 정한 틱 수만큼 그려진다)
bool World::Fire(Player& player, bool charged) {
    if (!charged) {
        const auto normal = std::count_if(shots_.begin(), shots_.end(), [](const Shot& s) { return !s.charged; });
        if (normal >= kTuning.maxShots) {
            return false;
        }
    }
    const Body& b = player.body;
    Shot shot;
    shot.radius = charged ? kTuning.chargedShotRadius : kTuning.shotRadius;
    shot.x = b.facing > 0 ? Right(b) + shot.radius : Left(b) - shot.radius;
    shot.y = b.y;
    shot.vx = static_cast<float>(b.facing) * kTuning.shotSpeed;
    shot.damage = charged ? kTuning.chargedShotDamage : kTuning.shotDamage;
    shot.charged = charged;
    shot.startX = shot.x;
    shots_.push_back(shot);
    player.muzzleTick = tick_;
    player.muzzleCharged = charged;
    EmitSfx(charged ? Sfx::ChargedShot : Sfx::Shot);
    return true;
}

// 가운데 (x, y), 반지름 radius 인 원이 카메라 화면(HUD 아래 방 영역)을 벗어났는지
bool World::OutOfView(float x, float y, float radius) const {
    const float left = static_cast<float>(cameraX_);
    const float right = static_cast<float>(cameraX_ + kVirtualWidth);
    const float top = static_cast<float>(cameraY_);
    const float bottom = static_cast<float>(cameraY_ + kViewHeight);
    return x + radius < left || x - radius > right || y + radius < top || y - radius > bottom;
}

// 샷을 옮기고 화면 밖으로 나간 샷을 지운다. 플레이어 샷은 지형을 모두 지나가므로 벽 너머의 잡몹도 맞는다. 남은 샷은 잡몹 표 순서로
// 피격 판정(MobHurtBox)과 처음 겹친 살아 있는 잡몹 하나를 맞히고 사라진다. 막는 잡몹에 맞으면 피해 없이 뒤쪽 위로 튕겨 나가고, 튕긴 샷은 잡몹을 더 맞히지 않는다.
// 맞히거나 튕기면 닿은 자리에 불꽃을 남기고, 차지샷이 맞히면 히트스톱과 약한 흔들림을 건다(일반 샷은 걸지 않는다).
// 차지샷에 맞고 살아남은 잡몹에는 표식을 건다(연습 설정 markBurst).
// 쓰러진 잡몹 칸은 샷을 다 돈 뒤 Compact 로 걷어 낸다
void World::MoveShots() {
    bool killed = false;
    size_t write = 0;
    for (size_t i = 0; i < shots_.size(); ++i) {
        Shot shot = shots_[i];
        shot.x += framework::PerTick(shot.vx);
        shot.y += framework::PerTick(shot.vy);
        bool gone = OutOfView(shot.x, shot.y, shot.radius);
        for (size_t m = 0; !gone && !shot.deflected && m < mobs_.Size(); ++m) {
            if (!mobs_.IsLive(m)) {
                continue;
            }
            if (const HitBox hurt = MobHurtBox(mobs_[m]); framework::CircleBoxOverlap(shot, hurt)) {
                const int dir = shot.vx < 0.0f ? -1 : 1;
                if (mobs_[m].guarded) {
                    AddHitSpark(hurt, shot.x, shot.y, HitSparkKind::Deflect, dir);
                    EmitSfx(Sfx::Deflect);
                    shot.vx = -shot.vx;
                    shot.vy = -std::fabs(shot.vx);
                    shot.deflected = true;
                } else {
                    if (shot.charged) {
                        Hitstop(kTuning.chargedShotHitstopTicks);
                        shake_.Add(kTuning.shakeLightPx, kTuning.shakeLightTicks);
                    }
                    AddHitSpark(hurt, shot.x, shot.y, shot.charged ? HitSparkKind::ChargedShot : HitSparkKind::Shot, dir);
                    const bool died = HitMob(m, shot.damage, shot.charged ? DamageSource::ChargedShot : DamageSource::Shot);
                    if (!died && shot.charged && practice_.markBurst) {
                        mobs_[m].markTicks = kTuning.markTicks;
                    }
                    killed = died || killed;
                    gone = true;
                }
                break;
            }
        }
        if (!gone) {
            shots_[write++] = shot;
        }
    }
    shots_.resize(write);
    if (killed) {
        mobs_.Compact();
    }
}

// 적 탄을 곧게 옮기고, 화면(카메라 가로·세로) 밖으로 나가거나 고체 타일에 닿으면 지운다(원웨이는 지나간다).
// 플레이어를 맞히는 것은 CheckPlayerHits 가 한다
void World::MoveEnemyShots() {
    std::erase_if(enemyShots_, [this](EnemyShot& shot) {
        shot.x += framework::PerTick(shot.vx);
        shot.y += framework::PerTick(shot.vy);
        return OutOfView(shot.x, shot.y, shot.radius) ||
               framework::OverlapsSolidCircle(CurrentRoom().Grid(), shot.x, shot.y, shot.radius);
    });
}

// 베기 상자와 잡몹 피격 판정(MobHurtBox)이 겹치면 맞는다. 상자들은 지난 틱 끝에 그린 프레임으로 잰다(자리는 이번 틱 물리 뒤 몸통 기준). 쓰러진 잡몹 칸은 다 돈 뒤 Compact 로 걷어 낸다.
// 맞은 잡몹은 인스턴스 번호로 적어 두어 같은 베기의 다음 프레임에서 다시 맞지 않는다. 맞힐 때마다 불꽃을 남기고 베기 피해에 비례한
// 히트스톱을 걸며, 차지 베기면 약하게 흔든다. 표식이 남은 잡몹이면 베기 피해 뒤 표식을 터뜨린다(MarkBurst). 잡몹보다 먼저 상자에 닿은 적 탄을 지운다
void World::PlayerAttack() {
    Player& p = player_;
    HitBox box;
    if (!PlayerAttackBox(box)) {
        return;
    }
    CutShots(box);
    if (p.swing.damage <= 0) {
        return;
    }
    bool killed = false;
    for (size_t i = 0; i < mobs_.Size(); ++i) {
        if (!mobs_.IsLive(i)) {
            continue;
        }
        const int instance = mobs_[i].instance;
        const HitBox hurt = MobHurtBox(mobs_[i]);
        if (std::find(p.swing.hitMobs.begin(), p.swing.hitMobs.end(), instance) != p.swing.hitMobs.end() || !BoxesOverlap(box, hurt)) {
            continue;
        }
        p.swing.hitMobs.push_back(instance);
        // 불꽃은 베기 상자와 피격 판정이 겹친 사각형 가운데에 둔다
        AddHitSpark(hurt, (std::max(Left(box), Left(hurt)) + std::min(Right(box), Right(hurt))) * 0.5f,
                    (std::max(Top(box), Top(hurt)) + std::min(Bottom(box), Bottom(hurt))) * 0.5f, HitSparkKind::Saber, p.body.facing);
        Hitstop(kTuning.saberHitstopTicks + p.swing.damage * kTuning.saberHitstopPerDamage);
        if (p.swing.tag == kChargeSlashTag) {
            shake_.Add(kTuning.shakeLightPx, kTuning.shakeLightTicks);
        }
        const bool marked = mobs_[i].markTicks > 0;
        bool died = HitMob(i, p.swing.damage, DamageSource::Saber);
        if (marked) {
            died = MarkBurst(i, hurt, died);
        }
        killed = died || killed;
    }
    if (killed) {
        mobs_.Compact();
    }
}

// 불꽃은 피격 판정 가운데에 플레이어가 보는 쪽을 보고 남는다. 쓰러진 잡몹 칸(died)은 걷기 전이라도 건드리지 않는다
bool World::MarkBurst(size_t index, const HitBox& hurt, bool died) {
    AddHitSpark(hurt, hurt.x, hurt.y, HitSparkKind::MarkBurst, player_.body.facing);
    EmitSfx(Sfx::MarkBurst);
    Hitstop(kTuning.markBurstHitstopTicks);
    shake_.Add(kTuning.shakeLightPx, kTuning.shakeLightTicks);
    if (died) {
        return true;
    }
    mobs_[index].markTicks = 0;
    return HitMob(index, kTuning.markBurstDamage, DamageSource::Mark);
}

// 불꽃은 탄 가운데를 베기 상자 안으로 당긴 자리에 플레이어가 보는 쪽을 보고 남는다. 남는 탄의 순서는 그대로 둔다
void World::CutShots(const HitBox& box) {
    const int facing = player_.body.facing;
    size_t kept = 0;
    for (size_t i = 0; i < enemyShots_.size(); ++i) {
        EnemyShot& shot = enemyShots_[i];
        if (framework::CircleBoxOverlap(shot, box)) {
            if (shot.kind != ShotKind::Hard) {
                AddHitSpark(box, shot.x, shot.y, HitSparkKind::Cut, facing);
                EmitSfx(Sfx::Cut);
                continue;
            }
            if (!shot.clanged) {
                shot.clanged = true;
                AddHitSpark(box, shot.x, shot.y, HitSparkKind::Deflect, facing);
                EmitSfx(Sfx::Deflect);
            }
        }
        if (kept != i) {
            enemyShots_[kept] = shot;
        }
        ++kept;
    }
    enemyShots_.resize(kept);
}

void World::LogDamage(int damage, DamageSource source, int mobInstance) {
    damageLog_.push_back({tick_, damage, source, mobInstance});
    // 기록은 틱 순서로 쌓이므로 오래된 것이 앞에 몰려 있다
    const auto stale = std::find_if(damageLog_.begin(), damageLog_.end(),
                                    [this](const DamageRecord& r) { return r.tick > tick_ - kDamageLogTicks; });
    damageLog_.erase(damageLog_.begin(), stale);
}

// 잡몹 체력을 깎고 번쩍이게 하며 피해 기록에 남긴다(무적 연습 설정이면 체력만 그대로다). 체력이 다하면 KillMob 하고,
// 남으면 출처에 맞는 명중 소리를 낸다(샷·되돌린 탄은 ShotHit, 베기·디버그는 SaberHit)
bool World::HitMob(size_t index, int damage, DamageSource source) {
    Mob& mob = mobs_[index];
    LogDamage(damage, source, mob.instance);
    if (!practice_.mobsInvincible) {
        mob.hp -= damage;
    }
    mob.flashTicks = kTuning.hitFlashTicks;
    if (mob.hp > 0) {
        // 표식 격발은 MarkBurst 소리를 따로 내므로 명중 소리를 더하지 않는다
        if (source != DamageSource::Mark) {
            EmitSfx(source == DamageSource::Saber || source == DamageSource::Debug ? Sfx::SaberHit : Sfx::ShotHit);
        }
        return false;
    }
    KillMob(index);
    return true;
}

// 가운데에 폭발을 남기고 지운다. 그 스폰 지점은 비지만 wasInView 는 그대로라서
// 지점이 범위를 벗어났다가 다시 들어와야 잡몹이 다시 나온다. 보스가 쓰러지면 몸통 가운데와 네 귀퉁이에 폭발을 남기고, 그 방의 보스를
// 쓰러뜨린 것으로 적어(문이 열리고 다시 나오지 않는다. 디버그로 띄운 보스는 적지 않는다) 남은 적 탄을 지우며, 긴 히트스톱과 강한 흔들림을 건다
void World::KillMob(size_t index) {
    Mob& mob = mobs_[index];
    const Body& mb = mob.body;
    explosions_.push_back({mb.x, mb.y, kTuning.explosionTicks});
    EmitSfx(mob.boss ? Sfx::BossExplode : Sfx::Explode);
    if (mob.boss) {
        for (int corner = 0; corner < 4; ++corner) {
            explosions_.push_back({corner % 2 == 0 ? Left(mb) : Right(mb), corner < 2 ? Top(mb) : Bottom(mb), kTuning.explosionTicks});
        }
        if (!mob.debug) {
            bossDefeated_[static_cast<size_t>(current_)] = 1;
        }
        enemyShots_.clear();
        Hitstop(kTuning.bossDefeatHitstopTicks);
        shake_.Add(kTuning.shakeHeavyPx, kTuning.shakeHeavyTicks);
    }
    if (mob.spawnPoint >= 0) {
        spawnStates_[static_cast<size_t>(mob.spawnPoint)].instance = -1;
    }
    mobs_.Despawn(runtime_.Scheduler(), index);
}

// 살아 있는 플레이어의 피격 판정(PlayerHurtBox)이 피해를 주는 잡몹(몸통이나 켜진 공격 상자, 지난 틱 끝 프레임 기준)이나 적 탄과 겹치면 맞는다.
// 잡몹 테이블 순서로 처음 겹친 잡몹 하나, 없으면 쏜 순서로 처음 겹친 적 탄 하나에만 맞고 맞힌 탄은 사라진다.
// 무적 틱(피격 무적, 저스트 대시의 창과 성공 무적)은 여기서 함께 줄여서, 건 틱 뒤 그 수만큼의 판정을 건너뛴다(그동안 탄은 지나간다).
// 저스트 대시 창이 열린 판정에서는 겹친 적이 있으면 맞는 대신 성공한다
void World::CheckPlayerHits() {
    Player& p = player_;
    if (p.deadTicks > 0) {
        return;
    }
    const bool hurtInvuln = p.invulnTicks > 0;
    const bool dodgeInvuln = p.dodgeInvulnTicks > 0;
    const bool dodging = p.dodgeTicks > 0;
    p.invulnTicks -= hurtInvuln ? 1 : 0;
    p.dodgeInvulnTicks -= dodgeInvuln ? 1 : 0;
    p.dodgeTicks -= dodging ? 1 : 0;
    if (hurtInvuln || dodgeInvuln) {
        return;
    }
    const HitBox hurt = PlayerHurtBox();
    for (const Mob& mob : mobs_) {
        if (mob.contactDamage <= 0) {
            continue;
        }
        HitBox attack;
        if (BoxesOverlap(hurt, mob.body) || (MobAttackBox(mob, attack) && BoxesOverlap(hurt, attack))) {
            if (dodging) {
                JustDodge();
            } else {
                HurtPlayer(mob.contactDamage, mob.body.x);
            }
            return;
        }
    }
    for (size_t i = 0; i < enemyShots_.size(); ++i) {
        const EnemyShot shot = enemyShots_[i];
        if (framework::CircleBoxOverlap(shot, hurt)) {
            if (dodging) {
                JustDodge();
                return;
            }
            enemyShots_.erase(enemyShots_.begin() + static_cast<std::ptrdiff_t>(i));
            HurtPlayer(shot.damage, shot.x);
            return;
        }
    }
}

// 겹친 적 탄은 지우지 않고 지나가게 둔다. 잔상은 이번 틱 물리 뒤 몸통과 지난 틱 끝에 그려진 프레임으로 남긴다
void World::JustDodge() {
    Player& p = player_;
    p.dodgeTicks = 0;
    p.dodgeInvulnTicks = kTuning.justDashInvulnTicks;
    dodgeGhost_ = {p.body, p.anim.animator.Set() != nullptr ? p.anim.animator.Frame() : -1, kTuning.dodgeGhostTicks};
    EmitSfx(Sfx::Dodge);
    Hitstop(kTuning.justDashHitstopTicks);
    // 충전은 스크립트가 들고 있으므로 이벤트로 알린다. 히트스톱이 끝난 다음 스크립트 틱에 받는다
    if (practice_.instantCharge) {
        Send(p.instance, "JustDodge");
    }
}

void World::Hitstop(int ticks) { hitstopTicks_ = std::max(hitstopTicks_, ticks); }

void World::EmitSfx(Sfx sfx) {
    if (sfxEvents_.size() < kMaxPendingSfx) {
        sfxEvents_.push_back(sfx);
    }
}

std::vector<Sfx> World::ConsumeSfxEvents() {
    std::vector<Sfx> out;
    out.swap(sfxEvents_);
    return out;
}

SfxLoop World::CurrentLoop() const {
    switch (std::max(player_.charge, player_.saberCharge)) {
        case 1: return SfxLoop::Charging;
        case 2: return SfxLoop::Charged;
        default: return SfxLoop::None;
    }
}

void World::AddDust(DustKind kind, float x, float y, int facing) { dusts_.push_back({x, y, kind, facing, kTuning.dustTicks}); }

void World::AddHitSpark(const HitBox& target, float x, float y, HitSparkKind kind, int facing) {
    hitSparks_.push_back({std::clamp(x, Left(target), Right(target)), std::clamp(y, Top(target), Bottom(target)), kind, facing,
                          kTuning.hitSparkTicks});
}

void World::HurtFeedback() {
    aberration_.Add(kTuning.hurtAberrationPx, kTuning.hurtAberrationTicks);
    shake_.Add(kTuning.shakeMediumPx, kTuning.shakeMediumTicks);
    Hitstop(kTuning.hurtHitstopTicks);
}

// 체력을 깎고 무적을 건다. 체력이 다하면 쓰러진다(쓰러지는 소리만 난다). 아니면 피격 소리를 내고 맞은 쪽을 보고 위로 튀며 hurtTicks 동안 뒤로 밀리고,
// 대시·벽점프 밀림·벽 미끄럼·베기를 버린 뒤 스크립트에 Hurt 를 보낸다(다음 틱 스크립트가 받는다)
void World::HurtPlayer(int damage, float sourceCenterX) {
    if (practice_.godMode) {
        return;
    }
    Player& p = player_;
    p.hp -= damage;
    p.invulnTicks = kTuning.invulnTicks;
    HurtFeedback();
    if (p.hp <= 0) {
        KillPlayer(p.body.x, p.body.y);
        return;
    }
    EmitSfx(Sfx::PlayerHurt);
    Body& b = p.body;
    b.facing = sourceCenterX < b.x ? -1 : 1;
    b.vy = -kTuning.hurtLiftSpeed;
    b.grounded = false;
    p.hurtTicks = kTuning.hurtTicks;
    p.dashTicks = 0;
    p.dodgeTicks = 0;
    p.kickTicks = 0;
    p.dashJump = false;
    p.wallSliding = false;
    p.swing = {};
    p.anim.scripted = AnimOverride::None;
    Send(p.instance, "Hurt");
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

// 폭발을 남기고 스크립트 인스턴스를 지운다. 몸통은 그 자리에 둔 채 respawnTicks 뒤 Respawn 한다(체력이 다한 것과 구덩이가 같은 흐름이다)
void World::KillPlayer(float explosionX, float explosionY) {
    Player& p = player_;
    explosions_.push_back({explosionX, explosionY, kTuning.explosionTicks});
    EmitSfx(Sfx::PlayerDie);
    if (loom::Scheduler* sched = runtime_.Scheduler(); sched && p.instance >= 0) {
        sched->Despawn(p.instance);
    }
    p.instance = -1;
    p.hp = 0;
    p.hurtTicks = 0;
    p.invulnTicks = 0;
    p.dodgeTicks = 0;
    p.dodgeInvulnTicks = 0;
    p.dashTicks = 0;
    p.kickTicks = 0;
    p.dashJump = false;
    p.wallSliding = false;
    p.charge = 0;
    p.saberCharge = 0;
    p.swing = {};
    p.anim.scripted = AnimOverride::None;
    p.deadTicks = kTuning.respawnTicks;
}

// 번쩍임·표식과 폭발의 남은 틱을 줄인다. 샷·베기보다 먼저 돌아서 이번 틱에 생긴 번쩍임·표식·폭발은 온전한 틱 수만큼 남는다
void World::UpdateEffects() {
    for (Mob& mob : mobs_) {
        if (mob.flashTicks > 0) {
            --mob.flashTicks;
        }
        if (mob.markTicks > 0) {
            --mob.markTicks;
        }
    }
    std::erase_if(explosions_, [](Explosion& e) { return --e.ticks <= 0; });
    std::erase_if(hitSparks_, [](HitSpark& s) { return --s.ticks <= 0; });
    std::erase_if(dusts_, [](Dust& d) { return --d.ticks <= 0; });
    if (dodgeGhost_.ticks > 0) {
        --dodgeGhost_.ticks;
    }
}

Player* World::FindPlayer(int instance) {
    return instance >= 0 && instance == player_.instance ? &player_ : nullptr;
}

Body* World::FindBody(int instance) {
    if (Player* player = FindPlayer(instance)) {
        return &player->body;
    }
    if (Mob* mob = mobs_.Find(instance)) {
        return &mob->body;
    }
    return nullptr;
}

CharacterAnim* World::FindAnim(int instance) {
    if (Player* player = FindPlayer(instance)) {
        return &player->anim;
    }
    if (Mob* mob = mobs_.Find(instance)) {
        return &mob->anim;
    }
    return nullptr;
}

}  // namespace loomzero
