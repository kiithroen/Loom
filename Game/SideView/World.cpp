#include "World.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

#include "Tuning.h"

namespace sideview {

namespace {

// 몸통 오른쪽·아래 모서리를 타일 칸으로 바꿀 때 빼는 값. 모서리가 타일 경계에 딱 붙어 있으면 다음 칸과 겹치지 않는다
constexpr float kEdge = 0.001f;
// DropThrough 가 몸통을 내리는 거리. kEdge 보다 커야 다음 틱에 발이 원웨이 윗면 아래에 있다고 본다
constexpr float kDropNudge = 1.0f;

int TileOf(float px) { return static_cast<int>(std::floor(px / static_cast<float>(kTileSize))); }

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

bool World::LoadScripts(const std::filesystem::path& dir, std::string& error) {
    if (!runtime_.LoadDirectory(dir, error, kTickRate)) {
        return false;
    }
    ForgetInstances();
    Reset();
    return true;
}

bool World::LoadSource(std::string_view source, std::string& error) {
    if (!runtime_.LoadSource(source, error, kTickRate)) {
        return false;
    }
    ForgetInstances();
    Reset();
    return true;
}

bool World::ReloadScripts(const std::filesystem::path& dir, std::string& error) {
    if (!runtime_.LoadDirectory(dir, error, kTickRate)) {
        return false;
    }
    ForgetInstances();
    SpawnPlayerScript();
    CullAndSpawnMobs();
    return true;
}

bool World::LoadRoomFile(const std::filesystem::path& path, std::string& error) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = "방 파일을 열 수 없다: " + path.string();
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return LoadRoomText(path.stem().string(), ss.str(), error);
}

bool World::LoadRoomText(std::string_view name, std::string_view text, std::string& error) {
    Room next;
    if (!ParseRoom(name, text, next, error)) {
        return false;
    }
    if (next == room_) {
        return true;
    }
    // 옛 방의 스폰 지점을 가리키는 잡몹을 먼저 지운다
    mobs_.DespawnAll(runtime_.Scheduler());
    room_ = std::move(next);
    spawnStates_.assign(room_.spawns.size(), {});
    Reset();
    return true;
}

void World::ForgetInstances() {
    mobs_.Clear();
    player_.instance = -1;
    spawnStates_.assign(room_.spawns.size(), {});
}

void World::Reset() {
    loom::Scheduler* sched = runtime_.Scheduler();
    mobs_.DespawnAll(sched);
    if (sched && player_.instance >= 0) {
        sched->Despawn(player_.instance);
    }
    spawnStates_.assign(room_.spawns.size(), {});
    player_ = {};
    Body& body = player_.body;
    body.w = kTuning.playerWidth;
    body.h = kTuning.playerHeight;
    // 시작 칸의 가운데 바닥에 발을 둔다
    body.x = (static_cast<float>(room_.playerTx) + 0.5f) * kTileSize - body.w * 0.5f;
    body.y = static_cast<float>((room_.playerTy + 1) * kTileSize) - body.h;
    jumpWasHeld_ = false;
    tick_ = 0;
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
    player_.moveX = std::clamp(input.moveX, -1, 1);
    player_.downHeld = input.downHeld;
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

    runtime_.Tick();

    MovePlayer();
    for (Mob& mob : mobs_) {
        mob.body.vx = static_cast<float>(mob.body.facing) * mob.walkSpeed;
        MoveBody(mob.body, kTuning.maxFallSpeed);
    }
    UpdateCamera();
    CullAndSpawnMobs();
}

// 좌우 속도는 대시 → 벽점프 밀림 → 입력 순으로 하나만 쓴다. 점프·대시·벽 미끄럼은 스크립트 동사가 vy 와 Player 필드를 바꿔 둔다
void World::MovePlayer() {
    Player& p = player_;
    Body& b = p.body;
    const bool dashing = p.dashTicks > 0;
    if (dashing) {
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
}

void World::TeleportPlayer(float x, float y) {
    player_.body.x = x;
    player_.body.y = y;
    player_.body.vx = 0.0f;
    player_.body.vy = 0.0f;
}

// 사각형이 고체 타일과 겹치는지. 원웨이는 보지 않는다
bool World::Overlaps(float x, float y, float w, float h) const {
    const int tx0 = TileOf(x);
    const int tx1 = TileOf(x + w - kEdge);
    const int ty0 = TileOf(y);
    const int ty1 = TileOf(y + h - kEdge);
    for (int ty = ty0; ty <= ty1; ++ty) {
        for (int tx = tx0; tx <= tx1; ++tx) {
            if (room_.IsSolid(tx, ty)) {
                return true;
            }
        }
    }
    return false;
}

// 사각형이 디딜 수 있는 타일(고체·원웨이)과 겹치는지. 발밑 탐침에 쓴다
bool World::OverlapsFloor(float x, float y, float w, float h) const {
    const int tx0 = TileOf(x);
    const int tx1 = TileOf(x + w - kEdge);
    const int ty0 = TileOf(y);
    const int ty1 = TileOf(y + h - kEdge);
    for (int ty = ty0; ty <= ty1; ++ty) {
        for (int tx = tx0; tx <= tx1; ++tx) {
            if (room_.IsSolid(tx, ty) || room_.IsOneWay(tx, ty)) {
                return true;
            }
        }
    }
    return false;
}

// 내려가는 몸통의 발이 이번 틱에 원웨이 타일 윗면을 위에서 아래로 지나는지. 새 발 위치가 든 줄의 윗면만 보면 된다(한 틱 이동은 한 칸보다 짧다).
// 지난 틱에 발이 이미 윗면 아래에 있었으면(아래에서 뛰어 지나는 중, DropThrough 뒤) 걸리지 않는다
bool World::CrossesOneWay(const Body& body, float ny) const {
    const int row = TileOf(ny + body.h - kEdge);
    const float top = static_cast<float>(row * kTileSize);
    if (body.y + body.h > top + kEdge) {
        return false;
    }
    const int tx0 = TileOf(body.x);
    const int tx1 = TileOf(body.x + body.w - kEdge);
    for (int tx = tx0; tx <= tx1; ++tx) {
        if (room_.IsOneWay(tx, row)) {
            return true;
        }
    }
    return false;
}

// x 축을 먼저 옮겨 고체 타일 면에 붙이고, 그다음 중력을 더한 y 축을 옮긴다. 축을 나눠야 바닥을 달리다 모서리에 걸리지 않는다.
// 원웨이는 내려갈 때만 y 축을 막는다. 고체와 원웨이 모두 새 발 위치가 든 줄의 윗면에 붙인다.
// 한 틱 이동이 타일 한 칸보다 짧다고 가정한다(속도 튜닝이 지킨다). grounded 는 이번 틱에 바닥에 막혔는지다
void World::MoveBody(Body& body, float maxFallSpeed) const {
    if (body.vx != 0.0f) {
        const float nx = body.x + body.vx;
        if (Overlaps(nx, body.y, body.w, body.h)) {
            body.x = body.vx > 0.0f ? static_cast<float>(TileOf(nx + body.w - kEdge) * kTileSize) - body.w
                                    : static_cast<float>((TileOf(nx) + 1) * kTileSize);
            body.vx = 0.0f;
        } else {
            body.x = nx;
        }
    }
    body.vy = std::min(body.vy + kTuning.gravity, maxFallSpeed);
    const float ny = body.y + body.vy;
    body.grounded = false;
    if (Overlaps(body.x, ny, body.w, body.h) || (body.vy > 0.0f && CrossesOneWay(body, ny))) {
        if (body.vy > 0.0f) {
            body.y = static_cast<float>(TileOf(ny + body.h - kEdge) * kTileSize) - body.h;
            body.grounded = true;
        } else {
            body.y = static_cast<float>((TileOf(ny) + 1) * kTileSize);
        }
        body.vy = 0.0f;
    } else {
        body.y = ny;
    }
}

// side 쪽(-1 왼쪽, 1 오른쪽) 1픽셀 기둥이 고체와 겹치면 벽이다. 원웨이는 벽이 아니다
bool World::WallAt(const Body& body, int side) const {
    const float probeX = side > 0 ? body.x + body.w : body.x - 1.0f;
    return Overlaps(probeX, body.y, 1.0f, body.h);
}

// 바라보는 쪽 앞 1픽셀, 발밑 1픽셀에 디딜 타일(고체·원웨이)이 없으면 낭떠러지다
bool World::LedgeAhead(const Body& body) const {
    const float probeX = body.facing > 0 ? body.x + body.w : body.x - 1.0f;
    return !OverlapsFloor(probeX, body.y + body.h, 1.0f, 1.0f);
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
    const int row = TileOf(body.y + body.h + kEdge);
    const int tx0 = TileOf(body.x);
    const int tx1 = TileOf(body.x + body.w - kEdge);
    for (int tx = tx0; tx <= tx1; ++tx) {
        if (room_.IsSolid(tx, row)) {
            return false;
        }
    }
    body.y += kDropNudge;
    body.grounded = false;
    return true;
}

// 플레이어 몸통 가운데를 화면 가운데에 두되 방 밖을 비추지 않게 자른다
void World::UpdateCamera() {
    const float viewW = static_cast<float>(kVirtualWidth);
    const float maxX = std::max(0.0f, room_.PixelWidth() - viewW);
    cameraX_ = std::clamp(player_.body.x + player_.body.w * 0.5f - viewW * 0.5f, 0.0f, maxX);
}

// 카메라 좌우로 cullMargin 만큼 넓힌 범위를 벗어난 잡몹을 지우고, 범위 밖에서 안으로 들어온 빈 스폰 지점에서 잡몹을 띄운다.
// 그래서 띄운 지점이 범위 안에 머무는 동안에는 잡몹이 사라져도 다시 나오지 않는다. 지운 칸은 순회를 마친 뒤 Compact 로 걷어 내고,
// Compact 가 인덱스를 바꾸므로 스폰 지점은 인스턴스 번호로 잡몹을 가리킨다
void World::CullAndSpawnMobs() {
    const float left = cameraX_ - kTuning.cullMargin;
    const float right = cameraX_ + static_cast<float>(kVirtualWidth) + kTuning.cullMargin;
    bool culled = false;
    for (size_t i = 0; i < mobs_.Size(); ++i) {
        if (!mobs_.IsLive(i)) {
            continue;
        }
        const Body& body = mobs_[i].body;
        if (body.x + body.w < left || body.x > right) {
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
    for (size_t s = 0; s < room_.spawns.size(); ++s) {
        const float sx = (static_cast<float>(room_.spawns[s].tx) + 0.5f) * kTileSize;
        const bool inView = sx >= left && sx <= right;
        SpawnState& state = spawnStates_[s];
        if (inView && !state.wasInView && state.instance < 0) {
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
    const SpawnPoint& point = room_.spawns[spawnIndex];
    Mob mob;
    mob.spawnPoint = static_cast<int>(spawnIndex);
    mob.body.w = kTuning.mobWidth;
    mob.body.h = kTuning.mobHeight;
    mob.body.x = (static_cast<float>(point.tx) + 0.5f) * kTileSize - mob.body.w * 0.5f;
    mob.body.y = static_cast<float>((point.ty + 1) * kTileSize) - mob.body.h;
    // 나타날 때 플레이어 쪽을 본다
    const float playerCenter = player_.body.x + player_.body.w * 0.5f;
    mob.body.facing = playerCenter < mob.body.x + mob.body.w * 0.5f ? -1 : 1;
    const int index = mobs_.Spawn(*sched, point.script, {}, std::move(mob));
    if (index >= 0) {
        spawnStates_[spawnIndex].instance = mobs_[static_cast<size_t>(index)].instance;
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

}  // namespace sideview
