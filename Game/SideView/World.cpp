#include "World.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "Framework/Profiler.h"
#include "Loom/RuntimeTools.h"
#include "Tuning.h"

namespace sideview {

namespace {

// 몸통 오른쪽·아래 모서리를 타일 칸으로 바꿀 때 빼는 값. 모서리가 타일 경계에 딱 붙어 있으면 다음 칸과 겹치지 않는다
constexpr float kEdge = 0.001f;
// DropThrough 가 몸통을 내리는 거리. kEdge 보다 커야 다음 틱에 발이 원웨이 윗면 아래에 있다고 본다
constexpr float kDropNudge = 1.0f;
// 부하 시험 잡몹의 스크립트(시트 이름)
constexpr std::string_view kStressScript = "Walker";

int TileOf(float px) { return framework::WorldToTile(px, kTileSize); }
float TileOrigin(int tile) { return framework::TileOrigin(tile, kTileSize); }

}  // namespace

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
        mob.anim.animator.Bind(SheetFor(MobScript(mob)));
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
    abilities_ = 0;
    bannerTicks_ = 0;
    jumpWasHeld_ = false;
    shotWasHeld_ = false;
    tick_ = 0;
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
    // 낮은 천장 밑에서 다시 시작하면 서지 못하므로 기어가는 자세로 시작한다
    if (!CanStand(body)) {
        player_.sliding = true;
        SetPlayerHeight(body, kTuning.slideHeight);
    }
    shots_.clear();
    enemyShots_.clear();
    explosions_.clear();
    aberration_.Clear();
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
    if (transition_.phase != TransitionPhase::None) {
        // 전환 중에는 스크립트와 물리를 멈추고 누른 이벤트를 버린다. 키 이전 상태는 그대로 두어 전환 중에 뗀 키는 전환 뒤 첫 틱에 뗀 이벤트로 간다.
        // 그래서 스크립트가 받는 누름·뗌은 짝이 맞는다(모으던 차지가 풀리지 않은 채 남지 않는다)
        LOOM_PROFILE_SCOPE("Transition");
        StepTransition();
        UpdateAnimations();
        return;
    }
    // 쓰러져 있는 동안은 플레이어 스크립트가 없으므로 이벤트를 보내지 않는다(Send 가 걸러 낸다). 키 이전 상태는 그대로 따라간다
    const bool alive = player_.deadTicks == 0;
    player_.moveX = alive ? std::clamp(input.moveX, -1, 1) : 0;
    player_.downHeld = alive && input.downHeld;
    if (input.jumpPressed) {
        Send(player_.instance, "JumpPressed");
    }
    if (jumpWasHeld_ && !input.jumpHeld) {
        Send(player_.instance, "JumpReleased");
    }
    jumpWasHeld_ = input.jumpHeld;
    if (input.dashPressed) {
        Send(player_.instance, "DashPressed");
    }
    if (input.shotPressed) {
        Send(player_.instance, "ShotPressed");
    }
    if (shotWasHeld_ && !input.shotHeld) {
        Send(player_.instance, "ShotReleased");
    }
    shotWasHeld_ = input.shotHeld;

    {
        LOOM_PROFILE_SCOPE("Script");
        runtime_.Tick();
    }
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
    UpdateEffects();
    {
        LOOM_PROFILE_SCOPE("Shots");
        MoveShots();
        MoveEnemyShots();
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

std::string_view World::MobScript(const Mob& mob) const {
    if (mob.stress) {
        return kStressScript;
    }
    const Room& room = CurrentRoom();
    if (mob.spawnPoint < 0 || mob.spawnPoint >= static_cast<int>(room.spawns.size())) {
        return {};
    }
    return room.spawns[static_cast<size_t>(mob.spawnPoint)].script;
}

// 몸통 전체가 문 높이 안에 든 채로 문에 붙어 그쪽으로 밀고 있으면 전환을 시작한다
void World::TryEnterDoor() {
    if (DoorsLocked() || player_.hurtTicks > 0 || player_.deadTicks > 0) {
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
            cameraX_ = framework::SnapToPixel(t.startCamera + (t.endCamera - t.startCamera) * progress);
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

// 방을 바꾸고 플레이어·카메라 좌표를 새 방 기준으로 옮긴다. 오른쪽 문으로 나가면 옛 방이 새 방 왼쪽에, 왼쪽 문이면 오른쪽에 붙어 있다고 보고,
// 카메라는 이 이어 붙인 좌표에서 정확히 한 화면 흐른다(문 앞의 카메라는 옛 방 끝에서 잘려 있다). 플레이어 y 는 그대로다(이어진 문은 같은 줄이다)
void World::BeginScroll() {
    Transition& t = transition_;
    const Room& from = rooms_[static_cast<size_t>(t.fromRoom)];
    const Room& to = rooms_[static_cast<size_t>(t.toRoom)];
    mobs_.DespawnAll(runtime_.Scheduler());
    shots_.clear();
    enemyShots_.clear();
    explosions_.clear();
    Player& p = player_;
    Body& b = p.body;
    t.prevOffsetX = t.side > 0 ? -from.PixelWidth() : to.PixelWidth();
    b.x += t.prevOffsetX;
    t.startX = b.x;
    // 들어온 문 바로 안쪽: 몸통 왼쪽이 왼쪽 문 칸의 오른쪽 면에, 또는 몸통 오른쪽이 오른쪽 문 칸의 왼쪽 면에 닿는 자리
    t.endX = t.side > 0 ? framework::CenterFromMinEdge(TileOrigin(1), b.w)
                        : framework::CenterFromMaxEdge(TileOrigin(to.width - 1), b.w);
    t.startCamera = static_cast<float>(cameraX_) + t.prevOffsetX;
    t.endCamera = t.side > 0 ? 0.0f : std::max(0.0f, to.PixelWidth() - static_cast<float>(kVirtualWidth));
    cameraX_ = framework::SnapToPixel(t.startCamera);
    b.vx = 0.0f;
    b.vy = 0.0f;
    b.facing = t.side;
    p.dashTicks = 0;
    p.kickTicks = 0;
    p.hurtTicks = 0;
    p.wallSliding = false;
    p.dashJump = false;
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

// 좌우 속도는 피격 밀림 → 슬라이드 → 대시 → 벽점프 밀림 → 입력 순으로 하나만 쓴다. 점프·대시·벽 미끄럼·슬라이드는 스크립트 동사가
// vy 와 Player 필드를 바꿔 둔다
void World::MovePlayer() {
    Player& p = player_;
    Body& b = p.body;
    // 슬라이드 시간이 다 됐거나 땅을 벗어났으면 머리 위가 빌 때 일어선다. 일어서지 못하면 계속 기어간다
    if (p.sliding && (p.slideTicks <= 0 || !b.grounded) && CanStand(b)) {
        p.sliding = false;
        p.slideTicks = 0;
        SetPlayerHeight(b, kTuning.playerHeight);
    }
    const bool dashing = p.dashTicks > 0;
    if (p.hurtTicks > 0) {
        // 맞은 쪽을 본 채 뒤로 밀린다
        b.vx = static_cast<float>(-b.facing) * kTuning.hurtKnockSpeed;
        --p.hurtTicks;
    } else if (p.sliding) {
        // 기어가는 동안은 누른 쪽으로 돌 수 있다(막다른 천장 밑에 갇히지 않게). 누르지 않으면 보던 쪽으로 계속 간다
        if (p.slideTicks > 0) {
            --p.slideTicks;
        } else if (p.moveX != 0) {
            b.facing = p.moveX;
        }
        b.vx = static_cast<float>(b.facing) * kTuning.slideSpeed;
    } else if (dashing) {
        b.vx = static_cast<float>(b.facing) * kTuning.dashSpeed;
        --p.dashTicks;
    } else if (p.kickTicks > 0) {
        b.vx = static_cast<float>(b.facing) * kTuning.runSpeed;
        --p.kickTicks;
    } else {
        const float speed = p.dashJump ? kTuning.dashSpeed : kTuning.runSpeed;
        b.vx = static_cast<float>(p.moveX) * speed;
        if (p.moveX != 0) {
            b.facing = p.moveX;
        }
    }
    MoveBody(b, p.wallSliding ? kTuning.wallSlideSpeed : kTuning.maxFallSpeed);
    // MoveBody 는 막힌 축의 속도를 0 으로 만든다. 벽에 막힌 대시는 남은 틱을 버린다
    if (dashing && b.vx == 0.0f) {
        p.dashTicks = 0;
    }
    if (b.grounded) {
        p.dashJump = false;
    }
    // 벽 미끄럼 중에는 벽 반대쪽을 본다. 다음 틱 스크립트가 쏘는 샷이 벽 반대쪽으로 나간다
    if (p.wallSliding) {
        const int wall = PushingWall(p);
        if (wall != 0) {
            b.facing = -wall;
        }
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

void World::UnlockAbility(Ability ability) {
    if (HasAbility(ability)) {
        return;
    }
    abilities_ |= AbilityBit(ability);
    bannerTicks_ = kTuning.abilityBannerTicks;
    bannerAbility_ = ability;
}

void World::SetPlayerHeight(Body& body, float height) {
    const float feet = Bottom(body);
    body.h = height;
    body.y = feet - height * 0.5f;
}

bool World::CanStand(const Body& body) const {
    return !Overlaps(Left(body), Bottom(body) - kTuning.playerHeight, body.w, kTuning.playerHeight);
}

// 누른 좌우 쪽으로, 누르지 않았으면 바라보는 쪽으로 미끄러진다. 대시·벽점프 밀림은 버린다
void World::StartSlide(Player& player) {
    Body& b = player.body;
    if (player.moveX != 0) {
        b.facing = player.moveX;
    }
    if (!player.sliding) {
        SetPlayerHeight(b, kTuning.slideHeight);
    }
    player.sliding = true;
    player.slideTicks = kTuning.slideTicks;
    player.dashTicks = 0;
    player.kickTicks = 0;
    player.dashJump = false;
}

void World::DamageMob(size_t index, int damage) {
    if (index < mobs_.Size() && mobs_.IsLive(index) && HitMob(index, damage)) {
        mobs_.Compact();
    }
}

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

// 사각형이 고체 타일과 겹치는지. 원웨이는 보지 않는다
bool World::Overlaps(float left, float top, float w, float h) const {
    const int tx0 = TileOf(left);
    const int tx1 = TileOf(left + w - kEdge);
    const int ty0 = TileOf(top);
    const int ty1 = TileOf(top + h - kEdge);
    for (int ty = ty0; ty <= ty1; ++ty) {
        for (int tx = tx0; tx <= tx1; ++tx) {
            if (CurrentRoom().IsSolid(tx, ty)) {
                return true;
            }
        }
    }
    return false;
}

// 사각형이 디딜 수 있는 타일(고체·원웨이)과 겹치는지. 발밑 탐침에 쓴다
bool World::OverlapsFloor(float left, float top, float w, float h) const {
    const int tx0 = TileOf(left);
    const int tx1 = TileOf(left + w - kEdge);
    const int ty0 = TileOf(top);
    const int ty1 = TileOf(top + h - kEdge);
    for (int ty = ty0; ty <= ty1; ++ty) {
        for (int tx = tx0; tx <= tx1; ++tx) {
            if (CurrentRoom().IsSolid(tx, ty) || CurrentRoom().IsOneWay(tx, ty)) {
                return true;
            }
        }
    }
    return false;
}

// 내려가는 몸통의 발이 이번 틱에 원웨이 타일 윗면을 위에서 아래로 지나는지. 새 발 위치가 든 줄의 윗면만 보면 된다(한 틱 이동은 한 칸보다 짧다).
// 지난 틱에 발이 이미 윗면 아래에 있었으면(아래에서 뛰어 지나는 중, DropThrough 뒤) 걸리지 않는다
bool World::CrossesOneWay(const Body& body, float ny) const {
    const int row = TileOf(framework::MaxEdge(ny, body.h) - kEdge);
    const float top = TileOrigin(row);
    if (Bottom(body) > top + kEdge) {
        return false;
    }
    const int tx0 = TileOf(Left(body));
    const int tx1 = TileOf(Right(body) - kEdge);
    for (int tx = tx0; tx <= tx1; ++tx) {
        if (CurrentRoom().IsOneWay(tx, row)) {
            return true;
        }
    }
    return false;
}

// x 축을 먼저 옮겨 고체 타일 면에 붙이고, 그다음 중력을 더한 y 축을 옮긴다. 축을 나눠야 바닥을 달리다 모서리에 걸리지 않는다.
// 원웨이는 내려갈 때만 y 축을 막는다. 고체와 원웨이 모두 새 발 위치가 든 줄의 윗면에 붙인다.
// 한 틱 이동이 타일 한 칸보다 짧다고 가정한다(속도 튜닝이 지킨다). grounded 는 이번 틱에 바닥에 막혔는지다.
// 튜닝 속도는 틱당 값이 정확히 나오는 수라서(PerTick) 서 있는 몸통의 모서리는 타일 경계에 딱 붙는다
void World::MoveBody(Body& body, float maxFallSpeed) const {
    if (body.vx != 0.0f) {
        const float nx = body.x + framework::PerTick(body.vx);
        const float left = framework::MinEdge(nx, body.w);
        if (Overlaps(left, Top(body), body.w, body.h)) {
            // 부딪힌 타일 면에 몸통 옆면을 붙인다
            body.x = body.vx > 0.0f
                         ? framework::CenterFromMaxEdge(TileOrigin(TileOf(framework::MaxEdge(nx, body.w) - kEdge)), body.w)
                         : framework::CenterFromMinEdge(TileOrigin(TileOf(left) + 1), body.w);
            body.vx = 0.0f;
        } else {
            body.x = nx;
        }
    }
    body.vy = std::min(body.vy + framework::PerTick(kTuning.gravity), maxFallSpeed);
    const float ny = body.y + framework::PerTick(body.vy);
    const float top = framework::MinEdge(ny, body.h);
    body.grounded = false;
    if (Overlaps(Left(body), top, body.w, body.h) || (body.vy > 0.0f && CrossesOneWay(body, ny))) {
        // 내려가면 발을 막은 줄의 윗면에, 올라가면 머리를 막은 칸의 아랫면에 붙인다
        body.y = body.vy > 0.0f
                     ? framework::CenterFromMaxEdge(TileOrigin(TileOf(framework::MaxEdge(ny, body.h) - kEdge)), body.h)
                     : framework::CenterFromMinEdge(TileOrigin(TileOf(top) + 1), body.h);
        body.grounded = body.vy > 0.0f;
        body.vy = 0.0f;
    } else {
        body.y = ny;
    }
}

// side 쪽(-1 왼쪽, 1 오른쪽) 1픽셀 기둥이 고체와 겹치면 벽이다. 원웨이는 벽이 아니다
bool World::WallAt(const Body& body, int side) const {
    const float probeX = side > 0 ? Right(body) : Left(body) - 1.0f;
    return Overlaps(probeX, Top(body), 1.0f, body.h);
}

// 바라보는 쪽 앞 1픽셀, 발밑 1픽셀에 디딜 타일(고체·원웨이)이 없으면 낭떠러지다
bool World::LedgeAhead(const Body& body) const {
    const float probeX = body.facing > 0 ? Right(body) : Left(body) - 1.0f;
    return !OverlapsFloor(probeX, Bottom(body), 1.0f, 1.0f);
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

// 서 있는 발밑 줄에 고체가 없으면(그러면 발은 원웨이 위에 있다) 몸통을 kDropNudge 만큼 내려 다음 물리 단계에서 그 발판을 지나 떨어지게 한다
bool World::DropThrough(Body& body) const {
    if (!body.grounded) {
        return false;
    }
    const int row = TileOf(Bottom(body) + kEdge);
    const int tx0 = TileOf(Left(body));
    const int tx1 = TileOf(Right(body) - kEdge);
    for (int tx = tx0; tx <= tx1; ++tx) {
        if (CurrentRoom().IsSolid(tx, row)) {
            return false;
        }
    }
    body.y += kDropNudge;
    body.grounded = false;
    return true;
}

// 플레이어 몸통 가운데를 화면 가운데에 두되 방 밖을 비추지 않게 자르고 정수 픽셀로 반올림한다
void World::UpdateCamera() {
    const float viewW = static_cast<float>(kVirtualWidth);
    const float maxX = std::max(0.0f, CurrentRoom().PixelWidth() - viewW);
    cameraX_ = framework::SnapToPixel(std::clamp(player_.body.x - viewW * 0.5f, 0.0f, maxX));
}

// 카메라 좌우로 cullMargin 만큼 넓힌 범위를 벗어난 잡몹을 지우고, 범위 밖에서 안으로 들어온 빈 스폰 지점에서 잡몹을 띄운다.
// 그래서 띄운 지점이 범위 안에 머무는 동안에는 잡몹이 사라져도 다시 나오지 않는다. 지운 칸은 순회를 마친 뒤 Compact 로 걷어 내고,
// Compact 가 인덱스를 바꾸므로 스폰 지점은 인스턴스 번호로 잡몹을 가리킨다
void World::CullAndSpawnMobs() {
    const float left = static_cast<float>(cameraX_) - kTuning.cullMargin;
    const float right = static_cast<float>(cameraX_ + kVirtualWidth) + kTuning.cullMargin;
    bool culled = false;
    for (size_t i = 0; i < mobs_.Size(); ++i) {
        if (!mobs_.IsLive(i)) {
            continue;
        }
        const Body& body = mobs_[i].body;
        if (!mobs_[i].boss && (Right(body) < left || Left(body) > right)) {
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
        const bool inView = sx >= left && sx <= right;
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
    mob.body.w = kTuning.mobWidth;
    mob.body.h = kTuning.mobHeight;
    // 스폰 칸 가운데 바닥에 발을 둔다
    mob.body.x = framework::TileCenter(point.tx, kTileSize);
    mob.body.y = TileOrigin(point.ty + 1) - mob.body.h * 0.5f;
    // 나타날 때 플레이어 쪽을 본다
    mob.body.facing = player_.body.x < mob.body.x ? -1 : 1;
    mob.anim.animator.Bind(SheetFor(point.script));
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
    // 화면 안에 몸통 전체가 드는 칸 중에서, 몸통 높이만큼 비어 있고 바로 아래가 고체·원웨이인 칸을 모은다. 양 끝 열(벽·문)은 뺀다
    const Room& room = CurrentRoom();
    const int rows = static_cast<int>(std::ceil(kTuning.mobHeight / static_cast<float>(kTileSize)));
    const int firstTx = std::max(1, static_cast<int>(std::ceil(static_cast<float>(cameraX_) / static_cast<float>(kTileSize))));
    const int lastTx = std::min(room.width - 2, TileOf(static_cast<float>(cameraX_ + kVirtualWidth)) - 1);
    std::vector<std::pair<int, int>> cells;
    for (int ty = rows - 1; ty + 1 < room.height; ++ty) {
        for (int tx = firstTx; tx <= lastTx; ++tx) {
            bool clear = room.IsSolid(tx, ty + 1) || room.IsOneWay(tx, ty + 1);
            for (int r = 0; r < rows && clear; ++r) {
                clear = !room.IsSolid(tx, ty - r) && !room.IsOneWay(tx, ty - r);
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
// 차지샷은 모은 것을 잃지 않게 그 제한을 받지 않는다. 벽에 붙어 쏘면 첫 이동에서 벽에 닿아 사라진다
bool World::Fire(const Player& player, bool charged) {
    if (!charged) {
        const auto normal = std::count_if(shots_.begin(), shots_.end(), [](const Shot& s) { return !s.charged; });
        if (normal >= kTuning.maxShots) {
            return false;
        }
    }
    const Body& b = player.body;
    Shot shot;
    shot.w = charged ? kTuning.chargedShotWidth : kTuning.shotWidth;
    shot.h = charged ? kTuning.chargedShotHeight : kTuning.shotHeight;
    shot.x = b.facing > 0 ? Right(b) + shot.w * 0.5f : Left(b) - shot.w * 0.5f;
    shot.y = b.y;
    shot.vx = static_cast<float>(b.facing) * kTuning.shotSpeed;
    shot.damage = charged ? kTuning.chargedShotDamage : kTuning.shotDamage;
    shot.charged = charged;
    shots_.push_back(shot);
    return true;
}

// 사각형이 카메라 화면(가로)이나 방 높이(세로)를 벗어났는지
template <typename Box>
bool World::OutOfView(const Box& box) const {
    const float left = static_cast<float>(cameraX_);
    const float right = static_cast<float>(cameraX_ + kVirtualWidth);
    const float bottom = TileOrigin(kRoomHeight);
    return Right(box) < left || Left(box) > right || Bottom(box) < 0.0f || Top(box) > bottom;
}

// 샷을 옮기고, 화면 밖으로 나가거나 고체 타일에 닿은 샷을 지운다(원웨이는 지나간다). 남은 샷은 잡몹 표 순서로
// 처음 겹친 살아 있는 잡몹 하나를 맞히고 사라진다. 막는 잡몹에 맞으면 피해 없이 뒤쪽 위로 튕겨 나가고, 튕긴 샷은 잡몹을 더 맞히지 않는다.
// 쓰러진 잡몹 칸은 샷을 다 돈 뒤 Compact 로 걷어 낸다
void World::MoveShots() {
    bool killed = false;
    size_t write = 0;
    for (size_t i = 0; i < shots_.size(); ++i) {
        Shot shot = shots_[i];
        shot.x += framework::PerTick(shot.vx);
        shot.y += framework::PerTick(shot.vy);
        bool gone = OutOfView(shot) || Overlaps(Left(shot), Top(shot), shot.w, shot.h);
        for (size_t m = 0; !gone && !shot.deflected && m < mobs_.Size(); ++m) {
            if (!mobs_.IsLive(m)) {
                continue;
            }
            if (BoxesOverlap(shot, mobs_[m].body)) {
                if (mobs_[m].guarded) {
                    shot.vx = -shot.vx;
                    shot.vy = -std::fabs(shot.vx);
                    shot.deflected = true;
                } else {
                    killed = HitMob(m, shot.damage) || killed;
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

// 적 탄을 곧게 옮기고, 화면 밖으로 나가거나 고체 타일에 닿으면 지운다(원웨이는 지나간다). 플레이어를 맞히는 것은 CheckPlayerHits 가 한다
void World::MoveEnemyShots() {
    std::erase_if(enemyShots_, [this](EnemyShot& shot) {
        shot.x += framework::PerTick(shot.vx);
        shot.y += framework::PerTick(shot.vy);
        return OutOfView(shot) || Overlaps(Left(shot), Top(shot), shot.w, shot.h);
    });
}

// 잡몹 체력을 깎고 번쩍이게 한다. 체력이 다하면 가운데에 폭발을 남기고 지운다. 그 스폰 지점은 비지만 wasInView 는 그대로라서
// 지점이 범위를 벗어났다가 다시 들어와야 잡몹이 다시 나온다. 보스가 쓰러지면 몸통 가운데와 네 귀퉁이에 폭발을 남기고, 그 방의 보스를
// 쓰러뜨린 것으로 적어(문이 열리고 다시 나오지 않는다) 남은 적 탄을 지운다. 지운 칸은 부른 쪽이 Compact 로 걷어 낸다
bool World::HitMob(size_t index, int damage) {
    Mob& mob = mobs_[index];
    mob.hp -= damage;
    mob.flashTicks = kTuning.hitFlashTicks;
    if (mob.hp > 0) {
        return false;
    }
    const Body& mb = mob.body;
    explosions_.push_back({mb.x, mb.y, kTuning.explosionTicks});
    if (mob.boss) {
        for (int corner = 0; corner < 4; ++corner) {
            explosions_.push_back({corner % 2 == 0 ? Left(mb) : Right(mb), corner < 2 ? Top(mb) : Bottom(mb), kTuning.explosionTicks});
        }
        bossDefeated_[static_cast<size_t>(current_)] = 1;
        enemyShots_.clear();
        if (CurrentRoom().reward) {
            UnlockAbility(*CurrentRoom().reward);
        }
    }
    if (mob.spawnPoint >= 0) {
        spawnStates_[static_cast<size_t>(mob.spawnPoint)].instance = -1;
    }
    mobs_.Despawn(runtime_.Scheduler(), index);
    return true;
}

// 살아 있는 플레이어가 피해를 주는 잡몹이나 적 탄과 겹치면 맞는다. 잡몹 테이블 순서로 처음 겹친 잡몹 하나, 없으면 쏜 순서로
// 처음 겹친 적 탄 하나에만 맞고, 맞힌 탄은 사라진다. 무적 틱은 여기서 줄여서, 맞은 틱 뒤 invulnTicks 번의 판정을 건너뛴다(그동안 탄은 지나간다)
void World::CheckPlayerHits() {
    Player& p = player_;
    if (p.deadTicks > 0) {
        return;
    }
    if (p.invulnTicks > 0) {
        --p.invulnTicks;
        return;
    }
    const Body& b = p.body;
    for (const Mob& mob : mobs_) {
        if (mob.contactDamage > 0 && BoxesOverlap(b, mob.body)) {
            HurtPlayer(mob.contactDamage, mob.body.x);
            return;
        }
    }
    for (size_t i = 0; i < enemyShots_.size(); ++i) {
        const EnemyShot shot = enemyShots_[i];
        if (BoxesOverlap(b, shot)) {
            enemyShots_.erase(enemyShots_.begin() + static_cast<std::ptrdiff_t>(i));
            HurtPlayer(shot.damage, shot.x);
            return;
        }
    }
}

// 체력을 깎고 무적을 건다. 체력이 다하면 쓰러진다. 아니면 맞은 쪽을 보고 위로 튀며 hurtTicks 동안 뒤로 밀리고,
// 대시·벽점프 밀림·벽 미끄럼을 버린 뒤 스크립트에 Hurt 를 보낸다(다음 틱 스크립트가 받는다)
void World::HurtPlayer(int damage, float sourceCenterX) {
    Player& p = player_;
    p.hp -= damage;
    p.invulnTicks = kTuning.invulnTicks;
    aberration_.Add(kTuning.hurtAberrationPx, kTuning.hurtAberrationTicks);
    if (p.hp <= 0) {
        KillPlayer();
        return;
    }
    Body& b = p.body;
    b.facing = sourceCenterX < b.x ? -1 : 1;
    b.vy = -kTuning.hurtLiftSpeed;
    b.grounded = false;
    p.hurtTicks = kTuning.hurtTicks;
    p.dashTicks = 0;
    p.kickTicks = 0;
    p.dashJump = false;
    p.wallSliding = false;
    // 슬라이드는 남은 시간을 버린다. 머리 위가 비면 다음 물리 단계에서 일어선다
    p.slideTicks = 0;
    Send(p.instance, "Hurt");
}

// 몸통 가운데에 폭발을 남기고 스크립트 인스턴스를 지운다. 몸통은 그 자리에 둔 채 respawnTicks 뒤 Respawn 한다
void World::KillPlayer() {
    Player& p = player_;
    const Body& b = p.body;
    explosions_.push_back({b.x, b.y, kTuning.explosionTicks});
    if (loom::Scheduler* sched = runtime_.Scheduler(); sched && p.instance >= 0) {
        sched->Despawn(p.instance);
    }
    p.instance = -1;
    p.hp = 0;
    p.hurtTicks = 0;
    p.invulnTicks = 0;
    p.dashTicks = 0;
    p.kickTicks = 0;
    p.dashJump = false;
    p.wallSliding = false;
    p.charge = 0;
    p.deadTicks = kTuning.respawnTicks;
}

// 번쩍임과 폭발의 남은 틱을 줄인다. 샷보다 먼저 돌아서 이번 틱에 생긴 번쩍임·폭발은 온전한 틱 수만큼 그려진다
void World::UpdateEffects() {
    for (Mob& mob : mobs_) {
        if (mob.flashTicks > 0) {
            --mob.flashTicks;
        }
    }
    std::erase_if(explosions_, [](Explosion& e) { return --e.ticks <= 0; });
    if (bannerTicks_ > 0) {
        --bannerTicks_;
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

}  // namespace sideview
