#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "Framework/ObjectTable.h"
#include "Loom/ScriptRuntime.h"
#include "Room.h"

namespace sideview {

inline constexpr int kTickRate = 60;
inline constexpr int kHudHeight = 20;
inline constexpr int kVirtualWidth = kViewTilesX * kTileSize;
inline constexpr int kVirtualHeight = kHudHeight + kRoomHeight * kTileSize;

// 타일과 부딪는 몸통. 위치는 왼쪽 위 모서리(픽셀), 속도는 틱당 픽셀이다
struct Body {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    int facing = 1;  // -1 왼쪽, 1 오른쪽
    bool grounded = false;
};

// 플레이어. 스크립트 동사는 아래 틱 수와 플래그만 바꾸고, 좌우 속도는 물리 단계가 대시 → 벽점프 밀림 → 입력 순으로 정한다
struct Player {
    int instance = -1;
    Body body;
    int moveX = 0;             // 이번 틱의 좌우 입력(-1, 0, 1)
    bool downHeld = false;     // 이번 틱에 아래를 누르고 있는지
    int dashTicks = 0;         // 남은 대시 틱. 벽에 막히면 0 이 된다
    int kickTicks = 0;         // 벽점프 뒤 입력을 무시하고 밀려나는 남은 틱
    bool dashJump = false;     // 대시 중에 뛴 점프. 착지할 때까지 공중 좌우 속도가 dashSpeed 다
    bool wallSliding = false;  // 켜져 있으면 낙하 속도를 wallSlideSpeed 로 자른다
};

// 잡몹. 테이블(framework::ObjectTable)에 넣는 값이다
struct Mob {
    int instance = -1;
    Body body;
    float walkSpeed = 0.0f;  // 바라보는 쪽으로 걷는 속도. 스크립트가 Walk 로 정한다
    int spawnPoint = -1;     // 띄운 방 스폰 지점의 인덱스
};

// 한 틱의 입력. ...Pressed 는 누른 틱에만 참이다
struct Input {
    int moveX = 0;
    bool jumpPressed = false;
    bool jumpHeld = false;
    bool downHeld = false;
    bool dashPressed = false;
};

// 횡스크롤 샘플의 헤드리스 시뮬레이션. 방 하나의 타일 충돌(고체·원웨이), 플레이어·잡몹 몸통 물리, 카메라, 화면 밖 잡몹 정리를 맡고
// 행동(점프·대시·벽점프의 시작과 끝, 순찰·방향 전환)은 .loom 스크립트가 호스트 동사로 정한다
class World {
public:
    World();

    // 스크립트를 컴파일해 바꾸고 방을 처음 상태로 되돌린다. 실패하면 돌던 모듈·상태를 그대로 둔다
    bool LoadScripts(const std::filesystem::path& dir, std::string& error);
    bool LoadSource(std::string_view source, std::string& error);
    // 핫 리로드. 플레이어 몸통은 두고 스크립트 인스턴스를 새 모듈로 다시 띄운다. 잡몹은 스폰 지점에서 새로 띄운다
    bool ReloadScripts(const std::filesystem::path& dir, std::string& error);
    // 방을 바꾸고 처음 상태로 되돌린다. 지금 방과 같으면 아무것도 하지 않는다(핫 리로드가 방을 다시 읽어도 진행을 두게)
    bool LoadRoomFile(const std::filesystem::path& path, std::string& error);
    bool LoadRoomText(std::string_view name, std::string_view text, std::string& error);

    // 플레이어를 시작점에 두고 잡몹을 모두 지운 뒤 플레이어 스크립트를 다시 띄운다
    void Reset();
    // 한 틱: 입력 이벤트 → 스크립트 → 몸통 물리 → 카메라 → 화면 밖 잡몹 정리·스폰
    void Step(const Input& input);
    // 테스트·디버그용. 플레이어 몸통을 옮기고 멈춘다. 카메라와 스폰은 다음 Step 에서 따라온다
    void TeleportPlayer(float x, float y);

    const Room& CurrentRoom() const { return room_; }
    const Player& PlayerState() const { return player_; }
    const framework::ObjectTable<Mob>& Mobs() const { return mobs_; }
    float CameraX() const { return cameraX_; }
    int64_t TickCount() const { return tick_; }
    loom::Host& Host() { return runtime_.Host(); }
    loom::Scheduler* ScriptScheduler() { return runtime_.Scheduler(); }
    const std::vector<loom::Diagnostic>& RuntimeErrors() const { return runtime_.RuntimeErrors(); }

private:
    struct SpawnState {
        int instance = -1;       // 이 지점에서 띄워 아직 살아 있는 잡몹. 없으면 -1
        bool wasInView = false;  // 지난 판정 때 범위 안이었는지. 밖에서 안으로 들어올 때만 띄운다
    };

    void RegisterHost();
    // 모듈을 바꾼 뒤 부른다. 새 스케줄러는 인스턴스 번호를 처음부터 매기므로 옛 번호를 Despawn 없이 버린다
    void ForgetInstances();
    void SpawnPlayerScript();
    void Send(int instance, std::string_view event);
    bool Overlaps(float x, float y, float w, float h) const;
    bool OverlapsFloor(float x, float y, float w, float h) const;
    bool CrossesOneWay(const Body& body, float ny) const;
    void MoveBody(Body& body, float maxFallSpeed) const;
    void MovePlayer();
    bool WallAt(const Body& body, int side) const;
    bool LedgeAhead(const Body& body) const;
    int PushingWall(const Player& player) const;
    bool WallJump(Player& player) const;
    bool DropThrough(Body& body) const;
    void UpdateCamera();
    void CullAndSpawnMobs();
    void SpawnMob(size_t spawnIndex);
    Player* FindPlayer(int instance);
    Body* FindBody(int instance);

    loom::ScriptRuntime runtime_;
    Room room_;
    Player player_;
    framework::ObjectTable<Mob> mobs_;
    std::vector<SpawnState> spawnStates_;  // room_.spawns 와 같은 순서
    float cameraX_ = 0.0f;
    bool jumpWasHeld_ = false;
    int64_t tick_ = 0;
};

}  // namespace sideview
