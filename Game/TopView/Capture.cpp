// 화면 확인용 캡처 도구(데스크톱 전용). 숨긴 창에서 게임 월드를 정해진 입력으로 돌리며 고른 틱의 화면을 한 장의 PNG
// 시트로 모은다. 게임과 같은 CRT 설정(CrtLook)으로 화면 배율 kFrameScale 에서 출력한 것을 찍는다. 사용: loom_topview_capture <장면> <출력.png>. 장면 목록은 인자 없이 실행하면 나온다
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "Art.h"
#include "Framework/App.h"
#include "Framework/AssetDir.h"
#include "Framework/DebugFont.h"
#include "Framework/FrameSheet.h"
#include "Framework/Profiler.h"
#include "Framework/ScriptCounters.h"
#include "Renderer.h"
#include "World.h"
#include "raylib.h"

namespace {

constexpr int kSheetColumns = 3;
constexpr int kFrameScale = 3;
// stress 장면: 띄우는 부하 시험 적 수(게임 안 스킬 버튼 한 번과 같게), 재기 전에 몰려드는 틱, 재는 동안 몇 틱마다 한 장 찍는지.
// 재는 틱 수는 프로파일러 기록 창이다
constexpr int kStressCount = 200;
constexpr int kStressSettleTicks = 120;
constexpr int kStressCaptureEvery = 40;

// 장면이 쓰는 도우미. Step 은 틱을 돌리고, Capture 는 지금 화면을 시트에 한 칸 더한다
class Recorder {
public:
    Recorder(game::World& world, const game::SpriteAtlas& atlas)
        : world_(world),
          atlas_(atlas),
          screen_(LoadRenderTexture(game::kVirtualWidth * kFrameScale, game::kVirtualHeight * kFrameScale)) {
        canvas_.SetCrt(game::CrtLook());
    }
    ~Recorder() { UnloadRenderTexture(screen_); }
    Recorder(const Recorder&) = delete;
    Recorder& operator=(const Recorder&) = delete;

    void Step(const game::Input& input, int ticks = 1) {
        for (int i = 0; i < ticks; ++i) {
            world_.Step(input);
            world_.ConsumeSfxEvents();
        }
    }

    // 지금 화면을 가상 해상도 캔버스에 그리기만 한다
    void Render() {
        static const std::string kNoError;
        static const std::vector<std::string> kNoLogs;
        canvas_.Begin();
        game::RenderWorld(atlas_, world_, game::kVirtualWidth, game::kVirtualHeight,
                          {0, false, false, false, kNoError, kNoLogs});
        canvas_.End();
    }

    // 마지막으로 그린 캔버스를 화면 배율로 출력해 시트에 한 칸 더한다
    void AddFrame(std::string label) {
        BeginTextureMode(screen_);
        canvas_.PresentTo(screen_.texture.width, screen_.texture.height, BLACK, true);
        EndTextureMode();
        sheet_.Add(screen_, std::move(label));
    }

    void Capture(std::string label) {
        Render();
        AddFrame(std::move(label));
    }

    // 일시정지 화면(설정 줄)을 얹어 찍는다
    void CapturePaused(std::string label, const framework::OptionsMenu& menu, const framework::GameOptions& options,
                       bool touch) {
        static const std::string kNoError;
        static const std::vector<std::string> kNoLogs;
        canvas_.Begin();
        game::RenderWorld(atlas_, world_, game::kVirtualWidth, game::kVirtualHeight,
                          {0, true, options.muted, false, kNoError, kNoLogs, touch, &menu, options});
        canvas_.End();
        AddFrame(std::move(label));
    }

    bool Export(const char* path) { return sheet_.Export(path); }

    game::World& World() { return world_; }

private:
    game::World& world_;
    const game::SpriteAtlas& atlas_;
    framework::Canvas canvas_{game::kVirtualWidth, game::kVirtualHeight};
    RenderTexture2D screen_;
    framework::FrameSheet sheet_{kSheetColumns, 1};
};

game::Input Move(float x, float y) {
    game::Input in{};
    in.moveX = x;
    in.moveY = y;
    return in;
}

game::Input Attack(bool held) {
    game::Input in{};
    in.attack = true;
    in.attackHeld = held;
    return in;
}

game::Input Hold() {
    game::Input in{};
    in.attackHeld = true;
    return in;
}

// 시작 방 가운데에서 동쪽을 보고 선다. 적 반격이 화면을 흐트러뜨리지 않게 무적으로 둔다
void FaceEastAtCenter(Recorder& r) {
    r.World().SetGodMode(true);
    r.Step(Move(1.0f, 0.0f));
    r.World().SetPlayerPosition(144.0f, 80.0f);
}

// 두 번 휘둘러 좌우로 번갈아 도는 검 궤적과 명중 불꽃·흰색 피격 섬광을 본다
void SceneSwing(Recorder& r) {
    FaceEastAtCenter(r);
    r.World().SetPlayerHp(r.World().PlayerState().maxHp - 1);
    r.World().SpawnEnemyById("Slime", 164.8f, 83.2f);
    r.Step(Attack(false));
    r.Capture("swing1 t1");
    r.Step({}, 3);
    r.Capture("swing1 t4 (hitstop)");
    r.Step({}, 3);
    r.Capture("swing1 t7");
    r.Step({}, r.World().Combat().attackCooldownTicks);
    r.World().SetPlayerPosition(144.0f, 80.0f);
    r.Step(Attack(false));
    r.Capture("swing2 t1");
    r.Step({}, 3);
    r.Capture("swing2 t4");
    r.Step({}, 3);
    r.Capture("swing2 t7");
}

// A 홀드 차지(모으는 중·완료)와 회전 베기 진행을 본다
void SceneChargeSpin(Recorder& r) {
    FaceEastAtCenter(r);
    const game::CombatConfig& c = r.World().Combat();
    r.Step(Attack(true));
    r.Step(Hold(), c.attackVisualTicks + 1 + c.chargeTicks / 2);
    r.Capture("charging");
    r.Step(Hold(), c.chargeTicks);
    r.Capture("charge ready");
    r.World().SpawnEnemyById("Slime", 121.6f, 80.0f);
    r.World().SpawnEnemyById("Slime", 144.0f, 57.6f);
    r.World().SpawnEnemyById("Slime", 166.4f, 99.2f);
    r.Step({});
    r.Capture("spin t1");
    r.Step({}, 4);
    r.Capture("spin t5");
    r.Step({}, 4);
    r.Capture("spin t9");
    r.Step({}, 4);
    r.Capture("spin t13");
}

// 화살 패링의 십자 섬광·금색 불꽃·강한 흔들림과 되받아친 금빛 화살을 본다
void SceneParry(Recorder& r) {
    FaceEastAtCenter(r);
    r.World().SetGodMode(false);
    game::ProjectileSpawnDesc arrow;
    arrow.faction = game::ProjectileFaction::Enemy;
    arrow.kind = game::ProjectileKind::Arrow;
    arrow.x = 166.4f;
    arrow.y = 80.0f;
    arrow.dirX = -1.0f;
    arrow.dirY = 0.0f;
    r.World().SpawnProjectile(arrow);
    game::Input guard{};
    guard.guard = true;
    guard.guardPressed = true;
    for (int i = 0; i < 12; ++i) {
        r.Step(guard);
        guard.guardPressed = false;
        if (!r.World().Projectiles().empty() && r.World().Projectiles()[0].reflected) {
            break;
        }
    }
    r.Capture("parry t0");
    r.Step(guard, 3);
    r.Capture("parry t3 (hitstop)");
    r.Step(guard, 4);
    r.Capture("parry t7");
    r.Step({}, 12);
    r.Capture("reflected arrow t19");
}

// 해골 기사의 예고(시작·중간·끝 떨림)와 공격 런지·베기 호, 맞은 플레이어의 흰 실루엣을 본다
void SceneTelegraph(Recorder& r) {
    FaceEastAtCenter(r);
    r.World().SetGodMode(false);
    r.World().SpawnEnemyById("SkeletonKnight", 166.4f, 80.0f);
    std::string last;
    int captured = 0;
    for (int i = 0; i < 300 && captured < 9; ++i) {
        r.Step({});
        const game::Enemy& e = r.World().EnemyState(0);
        const int remaining = e.telegraphTotalTicks - e.telegraphTicks;
        const int age = game::kEnemyAttackFlashTicks - e.attackFlashTicks;
        std::string label;
        if (e.telegraph != game::TelegraphKind::None &&
            (e.telegraphTicks == 1 || e.telegraphTicks == e.telegraphTotalTicks / 2 || remaining == 4 || remaining == 3)) {
            label = "tele " + std::to_string(e.telegraphTicks) + "/" + std::to_string(e.telegraphTotalTicks);
        } else if (e.telegraph == game::TelegraphKind::None && e.attackFlashTicks > 0 && (age == 0 || age == 2 || age == 5)) {
            label = "strike +" + std::to_string(age) + (e.strike.unparryable ? " unparryable" : "");
        }
        // 히트스톱 동안은 같은 화면이 이어지므로 한 번만 담는다
        if (!label.empty() && label != last) {
            r.Capture(label);
            captured++;
        }
        last = label;
    }
}

// 그리기 순서: 시체는 플레이어 아래에 깔리고, 산 적은 발밑이 플레이어보다 위면 뒤에, 아래면 앞에 그린다.
// 오른쪽에 2·3층 잡몹 시체를 늘어놓아 사망 프레임도 본다
void SceneDepth(Recorder& r) {
    game::World& w = r.World();
    w.SetGodMode(true);
    r.Step(Move(0.0f, 1.0f));
    w.SetPlayerPosition(144.0f, 80.0f);
    w.SpawnEnemyById("SkeletonKnight", 144.0f, 90.0f);
    w.SpawnEnemyById("BogToad", 134.0f, 86.0f);
    w.SpawnEnemyById("SporeMage", 184.0f, 88.0f);
    w.SpawnEnemyById("CinderImp", 204.0f, 88.0f);
    w.SpawnEnemyById("AbyssalWarden", 224.0f, 88.0f);
    r.Step({});
    w.KillAllEnemies();
    // 시체는 막지 않으므로 플레이어를 시체 바로 위(화면 위쪽)에 겹쳐 세운다
    const game::Enemy& corpse = w.EnemyState(0);
    w.SetPlayerPosition(corpse.x - 2.0f, corpse.y - 6.0f);
    r.Step({});
    r.Capture("corpses below player");
    const game::Player& p = w.PlayerState();
    w.SpawnEnemyById("Slime", p.x - 4.0f, p.y - 8.0f);
    w.SpawnEnemyById("SkeletonKnight", p.x + 8.0f, p.y + 6.0f);
    r.Step({});
    r.Capture("slime behind, knight in front");
}

// 상점 방: 진열대·가격·상인, 바닥 동전과 HUD 골드, 흥정 대사(드러나는 중·다 보임), 선택지, 말을 걸어 연 물건 목록(팔린 칸 숨김),
// 위층 상점의 오른 가격
void SceneShop(Recorder& r) {
    game::World& w = r.World();
    w.SetGodMode(true);
    r.Step({});
    w.TeleportToRoom(w.Floor().shopRoom);
    r.Step({}, 3);
    w.SetGold(23);
    w.SpawnGold(72.0f, 112.0f, 5);
    const game::ShopShelf* shelf0 = nullptr;
    for (const game::ShopShelf& s : w.ShopShelves()) {
        if (s.roomIndex == w.CurrentRoomIndex() && s.slot == 0) {
            shelf0 = &s;
        }
    }
    if (!shelf0) {
        return;
    }
    w.SetPlayerPosition(game::TileCenter(shelf0->tx), game::TileOrigin(shelf0->ty) + 19.2f);
    r.Step({});
    r.Capture("shop: shelf prompt");
    r.Step(Attack(false));
    r.Step({}, 12);
    r.Capture("offer revealing");
    r.Step(Attack(false));
    r.Capture("offer shown");
    r.Step(Attack(false));
    r.Capture("buy / no thanks");
    r.Step(Attack(false));
    r.Step(Attack(false));
    r.Capture("after buy");
    for (int i = 0; i < 4 && w.Dialogue().active; ++i) {
        r.Step(Attack(false));
    }
    r.Step({});
    float npcX = 0.0f;
    float npcY = 0.0f;
    for (const game::Npc& npc : w.Npcs()) {
        npcX = npc.x;
        npcY = npc.y;
    }
    w.SetPlayerPosition(npcX - 19.2f, npcY);
    r.Step({});
    r.Capture("talk prompt");
    r.Step(Attack(false));
    r.Step({}, 3);
    r.Step(Attack(false));
    r.Step(Attack(false));
    r.Capture("menu");
    r.Step(Attack(false));
    r.Capture("wares (sold hidden)");

    // 위층 상점: 층마다 오른 가격과 1번 진열대 안내
    for (int floorNumber = 2; floorNumber <= game::kMaxFloors; ++floorNumber) {
        w.JumpToFloor(floorNumber);
        w.TeleportToRoom(w.Floor().shopRoom);
        r.Step({}, 3);
        w.SetGold(40);
        for (const game::ShopShelf& s : w.ShopShelves()) {
            // 가격 글자를 가리지 않게 진열대 오른쪽 옆에 선다
            if (s.roomIndex == w.CurrentRoomIndex() && s.slot == 1) {
                w.SetPlayerPosition(game::TileOrigin(s.tx) + 25.6f, game::TileOrigin(s.ty) + 9.6f);
            }
        }
        r.Step({});
        r.Capture(TextFormat("%dF shop: shelf 1 prompt", floorNumber));
    }
}

// 보스 처치 보상: 계단과 하트 2개, 스킬·무기·체급 받침대 묶음, 체급 받침대 안내, 체급을 집은 뒤 나머지가 사라진 모습
void SceneBossReward(Recorder& r) {
    game::World& w = r.World();
    w.SetGodMode(true);
    r.Step({});
    w.TeleportToRoom(w.Floor().bossRoom);
    w.ForceClearRoom();
    if (w.UpgradePedestals().empty()) {
        return;
    }
    const game::UpgradePedestal up = w.UpgradePedestals().front();
    w.SetPlayerPosition(game::TileCenter(up.tx), game::TileCenter(up.ty + 2));
    r.Step({});
    r.Capture("boss reward");
    w.SetPlayerPosition(game::TileCenter(up.tx), game::TileOrigin(up.ty) + 19.2f);
    r.Step({});
    r.Capture("upgrade prompt");
    if (!w.SkillPedestals().empty()) {
        const game::SkillPedestal& sp = w.SkillPedestals().front();
        w.SetPlayerPosition(game::TileCenter(sp.tx), game::TileOrigin(sp.ty) + 19.2f);
        r.Step({});
        r.Capture("skill prompt");
    }
    w.SetPlayerPosition(game::TileCenter(up.tx), game::TileOrigin(up.ty) + 19.2f);
    r.Step(Attack(false));
    r.Step({}, 4);
    r.Capture("after upgrade");
}

// 드랍 아이템: 바닥의 파란 하트·공격 구슬·속도 구슬, 주운 뒤 HUD 의 방어막 하트와 구슬 아이콘, 화살을 방어막이 받은 모습
void SceneDrops(Recorder& r) {
    game::World& w = r.World();
    r.Step({});
    w.SetPlayerPosition(64.0f, 96.0f);
    w.SpawnDrop(game::DropKind::ShieldHeart, 184.0f, 56.0f);
    w.SpawnDrop(game::DropKind::AttackOrb, 216.0f, 56.0f);
    w.SpawnDrop(game::DropKind::SpeedOrb, 248.0f, 56.0f);
    r.Step({}, 6);
    r.Capture("drops on floor");
    const float px = w.PlayerState().x;
    const float py = w.PlayerState().y;
    w.SpawnDrop(game::DropKind::ShieldHeart, px, py);
    w.SpawnDrop(game::DropKind::ShieldHeart, px, py);
    w.SpawnDrop(game::DropKind::SpeedOrb, px, py);
    r.Step({}, 4);
    r.Capture("shield 2 + speed orb");
    game::ProjectileSpawnDesc arrow;
    arrow.x = px + 32.0f;
    arrow.y = py;
    arrow.dirX = -1.0f;
    arrow.dirY = 0.0f;
    w.SpawnProjectile(arrow);
    for (int i = 0; i < 30 && w.PlayerState().shield == 2; ++i) {
        r.Step({});
    }
    r.Step({}, 2);
    r.Capture("shield took the hit");
}

// 부서지는 타일: 항아리·해골 더미, 베어서 조각이 튀는 모습, 구르기로 부수는 순간과 지나간 뒤
void SceneBreakables(Recorder& r) {
    game::World& w = r.World();
    w.SetGodMode(true);
    w.SetPlayerHp(w.PlayerState().maxHp - 1);  // 검기 없이 베기만 본다
    w.SetGameModeField("_breakHeartChance", loom::Value::Float(0.0));
    w.SetGameModeField("_breakGoldChance", loom::Value::Float(1.0));
    r.Step(Move(1.0f, 0.0f));
    w.SetPlayerPosition(112.0f, 72.0f);
    w.SetTile(8, 4, game::TileKind::Pot);
    w.SetTile(8, 6, game::TileKind::Bones);
    w.SetTile(12, 4, game::TileKind::Pot);
    w.SetTile(13, 4, game::TileKind::Bones);
    r.Step({});
    r.Capture("pots and bones");
    r.Step(Attack(false));
    r.Step({}, 3);
    r.Capture("slash shatters pot");
    r.Step({}, 30);
    w.SetPlayerPosition(160.0f, 72.0f);
    game::Input roll{};
    roll.moveX = 1.0f;
    roll.roll = true;
    r.Step(roll);
    r.Step({}, 9);
    r.Capture("roll shatters pot");
    r.Step({}, 6);
    r.Capture("after roll");
}

// 해금 제단: 시작 방 제단 둘과 HUD 영혼 조각, 제단 안내, 확인 대사·선택지, 해금한 뒤 다음 제단으로 넘어간 모습,
// 조각이 모자란 제단, 사망 화면의 조각 줄
void SceneAltars(Recorder& r) {
    game::World& w = r.World();
    game::MetaProgress meta;
    meta.shards = 7;
    w.SetMetaProgress(meta);
    w.NewRun(1);
    w.SetGodMode(true);
    r.Step({});
    if (w.UnlockAltars().size() < 2) {
        return;
    }
    const game::UnlockAltar first = w.UnlockAltars()[0];
    w.SetPlayerPosition(152.0f, 80.0f);
    r.Step({});
    r.Capture("start room altars");
    // 값 글자를 가리지 않게 제단 오른쪽 옆에 선다
    w.SetPlayerPosition(game::TileOrigin(first.tx) + 25.6f, game::TileOrigin(first.ty) + 9.6f);
    r.Step({});
    r.Capture("altar prompt");
    r.Step(Attack(false));
    r.Step({}, 30);
    r.Capture("offer revealing");
    r.Step(Attack(false));
    r.Step(Attack(false));
    r.Capture("unlock / leave");
    r.Step(Attack(false));
    r.Step({}, 60);
    r.Capture("unlocked");
    for (int i = 0; i < 4 && w.Dialogue().active; ++i) {
        r.Step(Attack(false));
    }
    r.Step({}, 13);
    r.Capture("after unlock");
    const game::UnlockAltar second = w.UnlockAltars()[1];
    w.SetPlayerPosition(game::TileOrigin(second.tx) + 25.6f, game::TileOrigin(second.ty) + 9.6f);
    r.Step({});
    r.Step(Attack(false));
    r.Step({}, 3);
    r.Step(Attack(false));
    r.Step(Attack(false));
    r.Step(Attack(false));
    r.Step({}, 60);
    r.Capture("not enough shards");
    for (int i = 0; i < 4 && w.Dialogue().active; ++i) {
        r.Step(Attack(false));
    }

    // 전투 방 둘을 클리어한 뒤 죽어 조각을 받는다
    int cleared = 0;
    for (size_t i = 0; i < w.Floor().rooms.size() && cleared < 2; ++i) {
        if (w.Floor().rooms[i].type == game::RoomType::Combat) {
            w.TeleportToRoom(static_cast<int>(i));
            r.Step({}, 3);
            w.ForceClearRoom();
            r.Step({});
            ++cleared;
        }
    }
    w.SetGodMode(false);
    w.SetPlayerHp(0);
    r.Step({}, 30);
    r.Capture("death: shards earned");
}

// 저주 제단: 2층 시작 방 제단과 내놓은 유물·바칠 체력, 안내, 묻는 대사와 선택지, 유물을 받은 뒤 꺼진 제단과 줄어든 하트,
// 3층에서 골드를 고른 뒤
void SceneCurse(Recorder& r) {
    game::World& w = r.World();
    w.SetGodMode(true);
    r.Step({});
    w.JumpToFloor(2);
    r.Step({}, 3);
    const game::CurseAltar curse = w.CurseAltarState();
    if (curse.roomIndex < 0) {
        return;
    }
    w.SetPlayerPosition(152.0f, 80.0f);
    r.Step({});
    r.Capture("2F start: blood altar");
    w.SetPlayerPosition(game::TileOrigin(curse.tx) + 25.6f, game::TileOrigin(curse.ty) + 9.6f);
    r.Step({});
    r.Capture("altar prompt");
    r.Step(Attack(false));
    r.Step({}, 3);
    r.Step(Attack(false));
    r.Step(Attack(false));
    r.Capture("relic / gold / leave");
    r.Step(Attack(false));
    r.Step({}, 60);
    r.Capture("accepted");
    for (int i = 0; i < 4 && w.Dialogue().active; ++i) {
        r.Step(Attack(false));
    }
    r.Step({}, 13);
    r.Capture("altar spent, heart gone");

    w.JumpToFloor(3);
    r.Step({}, 3);
    const game::CurseAltar curse3 = w.CurseAltarState();
    if (curse3.roomIndex < 0) {
        return;
    }
    w.SetPlayerPosition(game::TileOrigin(curse3.tx) + 25.6f, game::TileOrigin(curse3.ty) + 9.6f);
    r.Step({});
    r.Step(Attack(false));
    r.Step({}, 3);
    r.Step(Attack(false));
    r.Step(Attack(false));
    r.Step({});
    r.Step(Move(0.0f, 1.0f));
    r.Step({});
    r.Capture("3F: gold chosen");
    r.Step(Attack(false));
    for (int i = 0; i < 6 && w.Dialogue().active; ++i) {
        r.Step(Attack(false));
    }
    r.Step({}, 13);
    r.Capture("3F: after gold");
}

// 런 결과 화면: 유물 셋을 들고 슬라임을 잡은 뒤 죽은 결과(재시작 대기 중·고르기 바꿈), 유물 없는 클리어 화면
void SceneResults(Recorder& r) {
    game::World& w = r.World();
    w.SetGodMode(true);
    r.Step({});
    w.GrantRelic("KeenEdge");
    w.GrantRelic("SwiftBoots");
    w.GrantRelic("VampiricFang");
    for (int n = 0; n < 1; ++n) {
        w.SetPlayerPosition(160.0f, 88.0f);
        r.Step(Move(1.0f, 0.0f));
        w.SetPlayerPosition(160.0f, 88.0f);
        w.SpawnEnemyById("Slime", 176.0f, 88.0f);
        for (int i = 0; i < framework::kTickRate * 20 && w.AliveEnemyCount() > 0; ++i) {
            r.Step((i % 15) == 0 ? Attack(false) : game::Input{});
            if (w.AliveEnemyCount() > 0 && (i % 15) == 14) {
                w.SetPlayerPosition(w.EnemyState().x - 16.0f, w.EnemyState().y);
                r.Step(Move(1.0f, 0.0f));
            }
        }
    }
    r.Step({}, framework::kTickRate * 40);
    w.SetGodMode(false);
    w.SetPlayerHp(0);
    r.Step({}, 10);
    r.Capture("died (waiting)");
    r.Step({}, game::kRunEndRestartDelayTicks);
    r.Capture("died: new run selected");
    w.StepEndMenu({});
    w.StepEndMenu(Move(0.0f, 1.0f));
    r.Capture("retry seed selected");
    w.StepEndMenu({});
    w.StepEndMenu(Attack(false));
    r.Step({}, 2);
    w.SetGodMode(true);
    w.JumpToFloor(game::kMaxFloors);
    w.TeleportToRoom(w.Floor().bossRoom);
    w.ForceClearRoom();
    r.Step({}, game::kRunEndRestartDelayTicks + 2);
    r.Capture("cleared (replay, no relics)");
}

// 미니맵 남은 픽업: 보스 방에 남긴 하트와 시작 방에 남긴 골드가 미니맵 칸에 점으로 보인다(오른쪽 위 미니맵)
void SceneMinimap(Recorder& r) {
    game::World& w = r.World();
    w.SetGodMode(true);
    r.Step({});
    w.SetPlayerPosition(272.0f, 120.0f);
    w.SpawnGold(40.0f, 24.0f, 3);
    r.Step({});
    for (const game::DungeonRoom& room : w.Floor().rooms) {
        w.TeleportToRoom(room.index);
        r.Step({});
    }
    w.TeleportToRoom(w.Floor().bossRoom);
    w.ForceClearRoom();
    r.Step({});
    for (const game::DungeonRoom& room : w.Floor().rooms) {
        if (room.type == game::RoomType::Combat) {
            w.TeleportToRoom(room.index);
            r.Step({}, 2);
            break;
        }
    }
    r.Capture("minimap: hearts in boss room, gold in start room");
}

// 변형 무기: 모두 해금한 런의 시작 방 거치대(대검·버클러가 나오는 시드)와 대검 휘두르기, 버클러 찌르기
void SceneWeapons(Recorder& r) {
    game::World& w = r.World();
    game::MetaProgress meta;
    for (const game::UnlockDef& def : w.Data().meta.unlocks) {
        meta.unlocked.push_back(def.id);
    }
    w.SetMetaProgress(meta);
    for (uint64_t seed = 1; seed <= 200; ++seed) {
        w.NewRun(seed);
        bool greatsword = false;
        bool buckler = false;
        for (const game::WeaponPedestal& p : w.WeaponPedestals()) {
            greatsword = greatsword || p.weaponId == "Greatsword";
            buckler = buckler || p.weaponId == "Buckler";
        }
        if (greatsword && buckler) {
            break;
        }
    }
    w.SetGodMode(true);
    w.SetPlayerHp(3);  // 풀피 검기 없이 휘두르기만 본다
    w.SetPlayerPosition(152.0f, 54.4f);
    r.Step({});
    r.Capture("start rack: greatsword and buckler");
    w.EquipWeapon("Greatsword");
    w.SetPlayerPosition(152.0f, 88.0f);
    r.Step({1.0f, 0.0f});
    r.Step(Attack(false));
    r.Step({}, 3);
    r.Capture("greatsword cleave");
    r.Step({}, 40);
    w.EquipWeapon("Buckler");
    r.Step({1.0f, 0.0f});
    r.Step(Attack(false));
    r.Step({}, 2);
    r.Capture("buckler stab");
    r.Step({}, 20);
    game::Input guard{};
    guard.guard = true;
    guard.guardPressed = true;
    r.Step(guard);
    guard.guardPressed = false;
    r.Step(guard, 12);
    r.Capture("buckler guard");
}

// 연출 스프라이트: 적 없이 검 휘두르기 프레임(풀피라 검기도 나간다), 반대쪽 휘두르기, 창 찌르기, 활 당김
void SceneFx(Recorder& r) {
    game::World& w = r.World();
    w.SetGodMode(true);
    w.SetPlayerPosition(120.0f, 88.0f);
    r.Step({1.0f, 0.0f});
    r.Step(Attack(false));
    r.Capture("sword t1 + beam");
    r.Step({}, 3);
    r.Capture("sword t4");
    r.Step({}, 3);
    r.Capture("sword t7");
    r.Step({}, 30);
    w.SetPlayerHp(3);
    r.Step({0.0f, 1.0f});
    r.Step(Attack(false));
    r.Step({}, 4);
    r.Capture("sword south t5");
    r.Step({}, 30);
    w.EquipWeapon("Spear");
    r.Step({1.0f, 0.0f});
    r.Step(Attack(false));
    r.Step({}, 4);
    r.Capture("spear t5");
    r.Step({}, 30);
    w.EquipWeapon("Bow");
    r.Step({0.0f, -1.0f});
    r.Step(Attack(false));
    r.Capture("bow north t1");
    r.Step({}, 30);
    // 플레이어 둘레 8 방향으로 바깥을 향해 나는 적 화살
    for (int d = 0; d < 8; ++d) {
        const float a = 0.78539816f * static_cast<float>(d);
        game::ProjectileSpawnDesc arrow;
        arrow.x = 120.0f + std::cos(a) * 40.0f;
        arrow.y = 88.0f + std::sin(a) * 40.0f;
        arrow.dirX = std::cos(a);
        arrow.dirY = std::sin(a);
        w.SpawnProjectile(arrow);
    }
    r.Capture("arrows 8 dirs");
}

// stress 장면: 무적으로 시작 방에 서서 부하 시험 적 kStressCount 마리를 띄우고, 몰려드는 kStressSettleTicks 틱 뒤
// 마지막 kHistory 틱만 프로파일러로 잰다. 구역 이름은 앱 루프와 같게 Tick·Render 로 둬 게임 안 HUD 와 같은 표로 읽는다
void SceneStress(Recorder& r) {
    game::World& w = r.World();
    w.SetGodMode(true);
    r.Step({});
    const int spawned = w.SpawnStressEnemies(kStressCount);
    framework::Profiler& prof = framework::Profiler::Instance();
    const int total = kStressSettleTicks + framework::Profiler::kHistory;
    for (int tick = 1; tick <= total; ++tick) {
        if (tick == kStressSettleTicks + 1) {
            prof.SetEnabled(true);
        }
        prof.BeginFrame();
        {
            LOOM_PROFILE_SCOPE("Tick");
            r.Step({});
        }
        {
            LOOM_PROFILE_SCOPE("Render");
            r.Render();
        }
        int64_t enemies = 0;
        for (const game::Enemy& enemy : w.Enemies()) {
            enemies += enemy.dead ? 0 : 1;
        }
        int64_t projectiles = 0;
        for (const game::Projectile& proj : w.Projectiles()) {
            projectiles += proj.alive ? 1 : 0;
        }
        prof.SetCounter("enemies", enemies);
        prof.SetCounter("projectiles", projectiles);
        prof.SetCounter("particles", static_cast<int64_t>(w.LiveParticleCount()));
        framework::SetScriptCounters(w.ScriptScheduler());
        prof.EndFrame(1.0f / static_cast<float>(framework::kTickRate));
        if (tick > kStressSettleTicks && (tick - kStressSettleTicks) % kStressCaptureEvery == 0) {
            r.AddFrame("t" + std::to_string(tick) + " e" + std::to_string(enemies) + " p" + std::to_string(projectiles));
        }
    }
    std::printf("stress: %d enemies spawned\n%s", spawned, prof.FormatReport().c_str());
}

// 일시정지 설정 화면: 데스크톱 줄(음량·소리·전체 화면·정수 배율·CRT), 음량을 내리고 소리와 정수 배율을 끄고 CRT 줄로 내려간 모습, 터치 안내
void ScenePause(Recorder& r) {
    FaceEastAtCenter(r);
    framework::OptionsSupport support;
    support.fullscreen = true;
    support.crt = true;
    framework::OptionsMenu menu;
    framework::GameOptions options;
    menu.Open(support);
    r.CapturePaused("paused: settings", menu, options, false);
    for (int i = 0; i < 3; ++i) {
        menu.Step(-1.0f, 0.0f, false, options);
        menu.Step(0.0f, 0.0f, false, options);
    }
    menu.Step(0.0f, 1.0f, false, options);
    menu.Step(0.0f, 0.0f, true, options);
    menu.Step(0.0f, 1.0f, false, options);
    menu.Step(0.0f, 0.0f, false, options);
    menu.Step(0.0f, 1.0f, false, options);
    menu.Step(1.0f, 0.0f, false, options);
    menu.Step(0.0f, 0.0f, false, options);
    menu.Step(0.0f, 1.0f, false, options);
    r.CapturePaused("volume down, sound off, pixel perfect off, on CRT", menu, options, false);
    r.CapturePaused("touch hints", menu, options, true);
}

struct Scene {
    const char* name;
    void (*run)(Recorder&);
};

const Scene kScenes[] = {
    {"swing", SceneSwing},
    {"charge", SceneChargeSpin},
    {"parry", SceneParry},
    {"telegraph", SceneTelegraph},
    {"depth", SceneDepth},
    {"shop", SceneShop},
    {"bossreward", SceneBossReward},
    {"drops", SceneDrops},
    {"breakables", SceneBreakables},
    {"altars", SceneAltars},
    {"curse", SceneCurse},
    {"results", SceneResults},
    {"minimap", SceneMinimap},
    {"weapons", SceneWeapons},
    {"fx", SceneFx},
    {"stress", SceneStress},
    {"pause", ScenePause},
};

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "사용: loom_topview_capture <장면> <출력.png>\n장면:");
        for (const Scene& s : kScenes) {
            std::fprintf(stderr, " %s", s.name);
        }
        std::fprintf(stderr, "\n");
        return 2;
    }
    const Scene* scene = nullptr;
    for (const Scene& s : kScenes) {
        if (std::string_view(argv[1]) == s.name) {
            scene = &s;
        }
    }
    if (!scene) {
        std::fprintf(stderr, "모르는 장면: %s\n", argv[1]);
        return 2;
    }

    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(FLAG_WINDOW_HIDDEN);
    InitWindow(game::kVirtualWidth, game::kVirtualHeight, "loom_topview_capture");
    framework::LoadDebugFont();  // 게임처럼 오류 띠를 한글 디버그 글꼴로 그린다

    game::World world;
    std::string err;
    const std::filesystem::path dir = framework::DesktopAssetDir(LOOM_TOPVIEW_DIR);
    if (!world.LoadRooms(dir / "Rooms", err) || !world.LoadData(dir / "Data", err) ||
        !world.LoadScripts(dir / "Scripts", err)) {
        std::fprintf(stderr, "게임 리소스 로드 실패: %s\n", err.c_str());
        framework::UnloadDebugFont();
        CloseWindow();
        return 1;
    }
    world.NewRun(1);
    int code = 0;
    {
        game::SpriteAtlas atlas;
        if (!atlas.Load(dir, err)) {
            std::fprintf(stderr, "%s\n", err.c_str());
            framework::UnloadDebugFont();
            CloseWindow();
            return 1;
        }
        Recorder recorder(world, atlas);
        scene->run(recorder);
        if (!recorder.Export(argv[2])) {
            std::fprintf(stderr, "PNG 저장 실패: %s\n", argv[2]);
            code = 1;
        } else {
            std::printf("저장: %s\n", argv[2]);
        }
    }
    framework::UnloadDebugFont();
    CloseWindow();
    return code;
}
