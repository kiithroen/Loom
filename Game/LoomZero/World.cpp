#include "World.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "Framework/Profiler.h"
#include "Loom/RuntimeTools.h"
#include "Tuning.h"
#include "WorldInternal.h"

namespace loomzero {
using namespace detail;

namespace {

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
        case Ability::AirDash: return "AirDash";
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
    // 플레이어와 방 스폰 글자·기믹 종류가 띄우는 스크립트가 모두 있어야 모듈을 쓴다. 없으면 돌던 모듈을 그대로 둔다
    runtime_.SetModuleCheck([](const loom::Module& module) -> std::optional<std::string> {
        if (module.FindScript("Player") < 0) {
            return "Player 스크립트가 없다";
        }
        for (const SpawnGlyph& entry : SpawnGlyphs()) {
            if (module.FindScript(entry.script) < 0) {
                return std::string(entry.script) + " 스크립트가 없다";
            }
        }
        for (const GimmickKind& kind : GimmickKinds()) {
            if (module.FindScript(kind.script) < 0) {
                return std::string(kind.script) + " 스크립트가 없다";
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
    player_.charge = ChargeLevel::None;
    player_.queuedShot = QueuedShot::None;
    player_.swing = {};
    player_.anim.scripted = AnimOverride::None;
    if (player_.deadTicks == 0) {
        SpawnPlayerScript();
    }
    // 기믹은 방에 사는 동안 늘 있으므로 전환 중에도 지금 방 것을 처음 자리에 다시 띄운다
    SpawnGimmicks();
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
    if (!LinkRooms(next, start, error) || !CheckSpawnSpotsClear(next, kTuning.playerWidth, kTuning.playerHeight, error)) {
        return false;
    }
    if (next == rooms_) {
        return true;
    }
    // 옛 방의 스폰 지점·기믹 자리를 가리키는 잡몹과 기믹을 먼저 지운다
    mobs_.DespawnAll(runtime_.Scheduler());
    DespawnGimmicks();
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
    if (!AppendLdtkRooms(source, json, next, error, includeDevRooms_)) {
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
        if (!AppendLdtkRooms(file.name, file.text, next, error, includeDevRooms_)) {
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
    gimmicks_.Clear();
    RebuildTileOverrides();
    player_.gimmick = -1;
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
    respawn_.checkpoint = -1;
    bossDefeated_.assign(rooms_.size(), 0);
    chipsUnlocked_ = 0;
    equippedChip_ = Element::None;
    checkpointsActive_.assign(rooms_.size(), {});
    for (size_t i = 0; i < rooms_.size(); ++i) {
        checkpointsActive_[i].assign(rooms_[i].checkpoints.size(), 0);
    }
    retryCount_ = 0;
#ifdef LOOM_DEV
    damageLog_.clear();
#endif
    feedback_.ClearSfx();
    jumpWasHeld_ = false;
    shotWasHeld_ = false;
    attackWasHeld_ = false;
    tick_ = 0;
    scriptTicks_ = 0;
    scriptRandom_->Seed(seed_);
    Respawn();
}

void World::Respawn() {
    loom::Scheduler* sched = runtime_.Scheduler();
    mobs_.DespawnAll(sched);
    DespawnGimmicks();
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
    feedback_.ClearEffects();
    feedback_.ClearImpact();
    hitstopPresses_ = {};
    camera_.ResetZoomFocus();
    SpawnPlayerScript();
    SpawnGimmicks();
    // 다시 시작은 선행 오프셋과 로직 카메라를 흐르지 않게 바로 맞춘다
    camera_.ResetLead(body.facing);
    camera_.Snap(CurrentRoom(), body.x, body.y);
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
    feedback_.StepScreen();
    // 연출 카메라는 문 전환·쓰러짐과 상관없이 틱마다 옮긴다. 이번 틱 스크립트가 새로 건 보간은 다음 틱부터 옮겨진다
    camera_.Step();
    if (transition_.phase != TransitionPhase::None) {
        // 전환 중에는 스크립트와 물리를 멈추고 누른 이벤트를 버린다. 키 이전 상태는 그대로 두어 전환 중에 뗀 키는 전환 뒤 첫 틱에 뗀 이벤트로 간다.
        // 그래서 스크립트가 받는 누름·뗌은 짝이 맞는다
        LOOM_PROFILE_SCOPE("Transition");
        // 전환이 시작된 틱에 생긴 히트스톱은 버린다(전환 뒤에 멈추지 않게)
        feedback_.ClearHitstop();
        hitstopPresses_ = {};
        StepTransition();
        UpdateAnimations();
        return;
    }
    // 히트스톱 중에는 이 값만 줄이고 나머지(스크립트·물리·샷·피격·애니메이션·효과 틱)를 멈춘다. 누른 키는 모아 두었다가 끝난 첫 틱에
    // 누른 이벤트로 보내고 그 틱은 누르고 있는 것으로 친다. 그동안 뗀 키는 다음 틱에 뗀 이벤트로 가서 짧게 두드린 점프도 한 틱 누른 낮은
    // 점프가 된다. 누르고 있던 키를 떼었다 다시 눌렀으면 뗌을 먼저 보낸다. 그래서 누름·뗌은 짝이 맞는다
    if (feedback_.HitstopTicks() > 0) {
        feedback_.StepHitstop();
        hitstopPresses_.jump = hitstopPresses_.jump || input.jumpPressed;
        hitstopPresses_.dash = hitstopPresses_.dash || input.dashPressed;
        hitstopPresses_.shot = hitstopPresses_.shot || input.shotPressed;
        hitstopPresses_.attack = hitstopPresses_.attack || input.attackPressed;
        return;
    }
    const HeldPresses held = std::exchange(hitstopPresses_, {});
    // 기억한 샷은 이번 틱 누름보다 먼저 낸다. 그래서 같은 틱에 새로 누른 샷은 다음 간격으로 기억된다
    FireQueuedShot();
    // 쓰러져 있는 동안은 플레이어 스크립트가 없으므로 이벤트를 보내지 않는다(Send 가 걸러 낸다). 키 이전 상태는 그대로 따라간다
    const bool alive = player_.deadTicks == 0;
    player_.moveX = alive ? std::clamp(input.moveX, -1, 1) : 0;
    player_.downHeld = alive && input.downHeld;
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
        ++scriptTicks_;
    }
    // 효과 틱은 효과를 만드는 단계(물리의 움직임 먼지, 구덩이·가시, 샷, 베기)보다 먼저라서 이번 틱에 생긴 효과는 온전한 틱 수만큼 그려진다
    UpdateEffects();
    // 이번 틱 움직임을 플레이어가 몰았는지(밀림이 아닌지)는 MovePlayer 가 hurtTicks 를 줄이기 전에 잰다. 그래야 밀림 마지막 틱도 밀림으로 본다
    const bool driven = alive && player_.hurtTicks == 0;
    {
        LOOM_PROFILE_SCOPE("Physics");
        // 기믹을 먼저 옮겨야 그 위에 선 플레이어가 같은 틱에 같은 만큼 옮겨진다
        MoveGimmicks();
        if (alive) {
            MovePlayer();
        }
        for (Mob& mob : mobs_) {
            if (mob.flying) {
                MoveFlyingMob(mob);
                continue;
            }
            if (mob.pushTicks > 0) {
                // 막기 밀림은 걷기를 갈음한다. 땅에 서서 미는 쪽 앞이 낭떠러지면 그 자리에 선다(벽은 MoveBody 가 막는다)
                --mob.pushTicks;
                const int side = mob.pushVx < 0.0f ? -1 : 1;
                mob.body.vx = mob.body.grounded && LedgeAt(mob.body, side) ? 0.0f : mob.pushVx;
            } else {
                mob.body.vx = static_cast<float>(mob.body.facing) * mob.walkSpeed;
            }
            MoveBody(mob.body, kTuning.maxFallSpeed);
        }
    }
    TryEnterDoor();
    StepCameraLead(driven);
    UpdateCamera();
    // 체크포인트는 구덩이·가시보다 먼저 본다. 그래서 밟은 틱에 쓰러져도 그 체크포인트에서 다시 시작한다. 이번 틱에 문 전환이 시작됐으면 보지 않는다
    if (alive && transition_.phase == TransitionPhase::None) {
        TouchCheckpoints();
    }
    // 몸통이 방 아래로 다 빠지면(구덩이) 무적이어도 쓰러진다. 이번 틱에 문 전환이 시작됐으면 보지 않는다. 폭발은 화면 아래 가장자리(방 아래 끝에서 반 칸 위)에 남긴다
    if (alive && transition_.phase == TransitionPhase::None) {
        if (const float roomBottom = CurrentRoom().PixelHeight(); Top(player_.body) >= roomBottom) {
            KillPlayer(player_.body.x, roomBottom - static_cast<float>(kTileSize) * 0.5f);
        }
    }
    // 가시: 무적(invulnTicks)이 아닐 때만 즉사한다. 무적 틱은 CheckPlayerHits 가 줄이므로 이번 틱에는 아직 그대로다.
    // 체력이 다한 것과 같은 흐름이라 폭발은 몸통 가운데에 남기고 피격 연출(색수차·흔들림·히트스톱)도 건다
    if (alive && transition_.phase == TransitionPhase::None && !Practice().godMode && player_.deadTicks == 0 && player_.invulnTicks == 0 &&
        TouchesSpike()) {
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

void World::StepCameraLead(bool driven) {
    const float vx = player_.body.vx;
    const bool steer = driven && vx != 0.0f && std::fabs(vx) >= kTuning.cameraLeadMinSpeed;
    camera_.StepLead(steer ? (vx > 0.0f ? 1 : -1) : 0);
}

void World::TouchCheckpoints() {
    if (player_.deadTicks > 0) {
        return;
    }
    const Room& room = CurrentRoom();
    const Body& b = player_.body;
    int touched = -1;
    for (size_t i = 0; i < room.checkpoints.size(); ++i) {
        const Checkpoint& cp = room.checkpoints[i];
        const auto left = static_cast<float>(cp.tx * kTileSize);
        const auto top = static_cast<float>(cp.ty * kTileSize);
        const auto right = static_cast<float>((cp.tx + cp.w) * kTileSize);
        const auto bottom = static_cast<float>((cp.ty + cp.h) * kTileSize);
        if (Right(b) <= left || Left(b) >= right || Bottom(b) <= top || Top(b) >= bottom) {
            continue;
        }
        // 겹친 것 가운데 하나가 이미 다시 시작 자리면 그대로 둔다(맞닿은 두 체크포인트를 함께 밟아도 자리가 오가지 않는다)
        if (respawn_.room == current_ && respawn_.checkpoint == static_cast<int>(i)) {
            return;
        }
        if (touched < 0) {
            touched = static_cast<int>(i);
        }
    }
    if (touched < 0) {
        return;
    }
    const Checkpoint& cp = room.checkpoints[static_cast<size_t>(touched)];
    respawn_ = {current_, cp.SpotX(), cp.SpotFeetY(), b.facing, touched};
    checkpointsActive_[static_cast<size_t>(current_)][static_cast<size_t>(touched)] = 1;
}

bool World::CheckpointActive(int roomIndex, int index) const {
    if (roomIndex < 0 || roomIndex >= static_cast<int>(checkpointsActive_.size())) {
        return false;
    }
    const std::vector<uint8_t>& active = checkpointsActive_[static_cast<size_t>(roomIndex)];
    return index >= 0 && index < static_cast<int>(active.size()) && active[static_cast<size_t>(index)] != 0;
}

void World::UpdateAnimations() {
    LOOM_PROFILE_SCOPE("Animation");
    StepPlayerAnim(player_, tick_);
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
    const float slope = body.grounded ? framework::StandingSlopeDy(Grid(), body.x, body.y, body.w, body.h) : 0.0f;
    return framework::SnapFootY(body.x + offsetX, Bottom(body), slope);
}

// 방 안 칸은 덮어쓰기가 있으면 그 모양, 없으면 방 칸이다. 방 밖 칸 규칙(옆은 고체, 위아래는 빈칸)은 Room::ShapeAt 그대로다
framework::TileGrid World::Grid() const {
    return framework::TileGrid(kTileSize, this, [](const void* context, int tx, int ty) {
        const World& world = *static_cast<const World*>(context);
        const Room& room = world.CurrentRoom();
        if (tx >= 0 && tx < room.width && ty >= 0 && ty < room.height &&
            world.tileOverrides_.size() == static_cast<size_t>(room.width) * static_cast<size_t>(room.height)) {
            if (const std::optional<framework::TileShape>& shape = world.tileOverrides_[static_cast<size_t>(ty * room.width + tx)]) {
                return *shape;
            }
        }
        return room.ShapeAt(tx, ty);
    });
}

void World::RebuildTileOverrides() {
    const Room& room = CurrentRoom();
    tileOverrides_.assign(static_cast<size_t>(room.width) * static_cast<size_t>(room.height), std::nullopt);
    for (const Gimmick& g : gimmicks_) {
        if (g.shape != GimmickShape::Solid) {
            continue;
        }
        // SetShape 가 Solid 를 칸 격자에 맞는 기믹에만 허락하므로 모서리를 반올림한 칸이 곧 사각형 칸이다
        const int tx0 = static_cast<int>(std::lround(Left(g) / static_cast<float>(kTileSize)));
        const int ty0 = static_cast<int>(std::lround(Top(g) / static_cast<float>(kTileSize)));
        const int tx1 = static_cast<int>(std::lround(Right(g) / static_cast<float>(kTileSize)));
        const int ty1 = static_cast<int>(std::lround(Bottom(g) / static_cast<float>(kTileSize)));
        for (int ty = std::max(ty0, 0); ty < std::min(ty1, room.height); ++ty) {
            for (int tx = std::max(tx0, 0); tx < std::min(tx1, room.width); ++tx) {
                tileOverrides_[static_cast<size_t>(ty * room.width + tx)] = framework::TileShape::Solid;
            }
        }
    }
}

void World::StrikeGimmick(const Gimmick& g, StrikeKind kind) {
    loom::Scheduler* sched = runtime_.Scheduler();
    if (sched && g.instance >= 0 && sched->IsAlive(g.instance)) {
        const loom::Value arg = loom::Value::Int(static_cast<int64_t>(kind));
        sched->SendEvent(g.instance, "Struck", {&arg, 1});
    }
}

void World::GuardHit(Mob& mob, StrikeKind kind) {
    mob.guardFlashTicks = kTuning.guardFlashTicks;
    loom::Scheduler* sched = runtime_.Scheduler();
    if (sched && mob.instance >= 0 && sched->IsAlive(mob.instance)) {
        const loom::Value arg = loom::Value::Int(static_cast<int64_t>(kind));
        sched->SendEvent(mob.instance, "Guarded", {&arg, 1});
    }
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

bool World::MobHurtRegion(const Mob& mob, HitBox& out) const {
    if (mob.armored) {
        return SheetBoxAt(mob.anim.animator, mob.body, kHurtBox, MobDrawnFlipped(mob), out);
    }
    out = MobHurtBox(mob);
    return true;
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

void World::SetAbility(Ability ability, bool on) {
    const uint32_t bit = 1u << static_cast<uint32_t>(ability);
    abilities_ = on ? (abilities_ | bit) : (abilities_ & ~bit);
}

bool World::ChipUnlocked(Element element) const {
    const int idx = static_cast<int>(element);
    return element != Element::None && idx > 0 && idx < static_cast<int>(Element::Count) &&
           (chipsUnlocked_ & (1u << static_cast<uint32_t>(element))) != 0;
}

bool World::EquipChip(Element element) {
    if (element != Element::None && !ChipUnlocked(element)) {
        return false;
    }
    equippedChip_ = element;
    return true;
}

int World::FindRoomIndex(std::string_view name) const {
    for (size_t i = 0; i < rooms_.size(); ++i) {
        if (rooms_[i].name == name) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

SfxLoop World::CurrentLoop() const {
    if (transition_.phase != TransitionPhase::None) {
        return SfxLoop::None;
    }
    switch (player_.charge) {
        case ChargeLevel::Charging: return SfxLoop::Charging;
        case ChargeLevel::Full: return SfxLoop::Charged;
        default: return SfxLoop::None;
    }
}

// 번쩍임·막기 번쩍임·브레이크·확정 딜 타임과 폭발, 플레이어 발사 간격의 남은 틱을 줄인다. 샷·베기보다 먼저 돌아서 이번 틱에 생긴 번쩍임·폭발·간격·브레이크는
// 온전한 틱 수만큼 남는다(히트스톱 중에는 돌지 않으므로 함께 멈춘다). 브레이크가 끝난 틱에는 게이지를 다 채우고 잡몹 스크립트에 Recovered 를 보내며,
// 접촉 피해를 겹침이 풀릴 때까지 꺼 둔다(contactHeld, 이번 틱 피격 판정에서 겹치지 않았으면 풀린다). 확정 딜 타임이 끝난 틱도 같다
void World::UpdateEffects() {
    if (player_.fireCooldownTicks > 0) {
        --player_.fireCooldownTicks;
    }
    for (Mob& mob : mobs_) {
        if (mob.flashTicks > 0) {
            --mob.flashTicks;
        }
        if (mob.guardFlashTicks > 0) {
            --mob.guardFlashTicks;
        }
        if (mob.breakTicks > 0 && --mob.breakTicks == 0) {
            mob.poise = mob.poiseMax;
            mob.contactHeld = true;
            Send(mob.instance, "Recovered");
        }
        if (mob.punishTicks > 0 && --mob.punishTicks == 0) {
            mob.contactHeld = true;
        }
    }
    feedback_.StepEffects();
}

bool World::BreakWarning(const Mob& mob) { return mob.breakTicks > 0 && mob.breakTicks <= kTuning.breakWarnTicks; }

bool World::PunishWarning(const Mob& mob) { return mob.punishTicks > 0 && mob.punishTicks <= kTuning.punishWarnTicks; }

World::SteamSource World::SteamSourceOf(const Mob& mob) {
    if (mob.steamSpot) {
        return {mob.body.x + static_cast<float>(mob.body.facing) * mob.steamForward, mob.body.y + mob.steamDown, mob.steamWidth};
    }
    return {mob.body.x, Top(mob.body), mob.body.w * 2.0f / 3.0f};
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
