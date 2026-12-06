#include "DebugUi.h"

#ifdef LOOM_ENABLE_DEBUG_UI

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "Framework/App.h"
#include "Renderer.h"
#include "World.h"
#include "imgui.h"
#include "raylib.h"

namespace game {
namespace {

const char* RoomTypeLabel(RoomType type) {
    switch (type) {
        case RoomType::Start:
            return "Start";
        case RoomType::Combat:
            return "Combat";
        case RoomType::Treasure:
            return "Treasure";
        case RoomType::Shop:
            return "Shop";
        case RoomType::Boss:
            return "Boss";
    }
    return "Unknown";
}

}  // namespace

void DebugUi::UpdateAndRender(World& world, framework::Canvas& canvas, bool integerScaling,
                              const framework::LoomDebugView& loom) {
    if (!shell_.Update(canvas)) {
        return;
    }
    if (clickToSpawn_ && IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && !framework::DebugUi::IsMouseOverPanel()) {
        SpawnAtMouse(world, canvas, integerScaling);
    }
    const framework::DebugTab tabs[] = {
        {"Player", [&] { DrawPlayerTab(world); }},
        {"Gear", [&] { DrawGearTab(world); }},
        {"Combat", [&] { DrawCombatTab(world); }},
        {"Dungeon", [&] { DrawDungeonTab(world); }},
    };
    shell_.Render(tabs, loom);
}

// 캔버스 좌표에 렌더러와 같은 카메라 오프셋을 더해 방 타일 좌표로 바꾸고, 방 안이면 고른 적을 그 자리에 놓는다
void DebugUi::SpawnAtMouse(World& world, const framework::Canvas& canvas, bool integerScaling) {
    const auto& enemies = world.Data().enemies;
    if (selectedEnemyIdx_ < 0 || static_cast<size_t>(selectedEnemyIdx_) >= enemies.size()) {
        return;
    }
    const DungeonRoom& room = world.CurrentRoom();
    const auto [camX, camY] = ComputeCameraOffset(room, world.PlayerState().x, world.PlayerState().y);
    Vector2 cpos = canvas.ScreenToCanvas(GetMousePosition(), integerScaling);
    float tileX = (cpos.x + static_cast<float>(camX)) / static_cast<float>(kTileSize);
    float tileY =
        (cpos.y - static_cast<float>(kHudHeight) + static_cast<float>(camY)) / static_cast<float>(kTileSize);
    if (tileX >= 0.0f && tileY >= 0.0f && tileX < static_cast<float>(room.width) &&
        tileY < static_cast<float>(room.height)) {
        world.SpawnEnemyById(enemies[static_cast<size_t>(selectedEnemyIdx_)].id, tileX, tileY);
    }
}

void DebugUi::DrawPlayerTab(World& world) {
    const Player& p = world.PlayerState();
    bool god = world.GodMode();
    if (ImGui::Checkbox("God Mode (Invulnerable)", &god)) {
        world.SetGodMode(god);
    }
    bool noCd = world.NoCooldown();
    if (ImGui::Checkbox("No Cooldown (Skill / Roll / Stamina)", &noCd)) {
        world.SetNoCooldown(noCd);
    }

    ImGui::Separator();
    int hp = p.hp;
    int maxHp = p.maxHp;
    if (ImGui::SliderInt("HP", &hp, 0, maxHp)) {
        world.SetPlayerHp(hp);
    }
    if (ImGui::InputInt("Max HP", &maxHp)) {
        world.SetPlayerMaxHp(std::max(1, maxHp));
    }
    if (ImGui::Button("Full Heal")) {
        world.SetPlayerHp(world.PlayerState().maxHp);
    }
    ImGui::SameLine();
    if (ImGui::Button("Grant Parry Counter")) {
        world.GrantParryCounter();
    }

    ImGui::Separator();
    ImGui::Text("State: %.*s (%.*s)",
                static_cast<int>(world.PlayerStateName().size()), world.PlayerStateName().data(),
                static_cast<int>(world.PlayerScriptName().size()), world.PlayerScriptName().data());
    ImGui::Text("Pos: (%.2f, %.2f)  Stamina: %d / %d", p.x, p.y, p.guard.stamina, p.guard.maxStamina);
    ImGui::Text("Damage: %d  Speed: %.2f", p.damage, p.speed);
    ImGui::Text("Roll CD: %d  Skill CD: %d  Parry Counter: %d",
                p.roll.cooldownTicks, p.skillCooldownTicks, p.parryCounterTicks);
}

void DebugUi::DrawGearTab(World& world) {
    const Player& p = world.PlayerState();
    const GameData& data = world.Data();

    ImGui::Text("Weapon: %s", p.equippedWeaponId.c_str());
    if (ImGui::BeginCombo("Equip Weapon", p.equippedWeaponId.c_str())) {
        for (const WeaponDef& w : data.weapons) {
            bool selected = (w.id == p.equippedWeaponId);
            if (ImGui::Selectable(w.id.c_str(), selected)) {
                world.EquipWeapon(w.id);
            }
            if (selected) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }

    ImGui::Text("Skill: %s", p.equippedSkillId.c_str());
    if (ImGui::BeginCombo("Equip Skill", p.equippedSkillId.c_str())) {
        for (const SkillDef& s : data.skills) {
            bool selected = (s.id == p.equippedSkillId);
            if (ImGui::Selectable(s.id.c_str(), selected)) {
                world.EquipSkill(s.id);
            }
            if (selected) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }

    if (!data.upgrades.empty()) {
        ImGui::Separator();
        ImGui::Text("Upgrades (ATK %d  MaxHP %d  Guard %d  Roll CD x%.2f)", p.damage, p.maxHp, p.guard.maxStamina,
                    p.rollCooldownScale);
        for (size_t i = 0; i < data.upgrades.size(); ++i) {
            if (i > 0) {
                ImGui::SameLine();
            }
            if (ImGui::Button(data.upgrades[i].id.c_str())) {
                world.ApplyUpgrade(data.upgrades[i].id);
            }
        }
    }

    ImGui::Separator();
    ImGui::Text("Relics (%d / %zu)", world.RelicCount(), kMaxRelicSlots);
    ImGui::SameLine();
    if (ImGui::Button("Clear All Relics")) {
        world.ClearRelics();
    }
    for (const RelicDef& r : data.relics) {
        bool has = world.HasRelic(r.id);
        if (ImGui::Checkbox(r.id.c_str(), &has)) {
            if (has) {
                world.GrantRelic(r.id);
            } else {
                world.RemoveRelic(r.id);
            }
        }
    }
}

void DebugUi::DrawCombatTab(World& world) {
    const auto& enemies = world.Data().enemies;
    if (!enemies.empty()) {
        selectedEnemyIdx_ = std::clamp(selectedEnemyIdx_, 0, static_cast<int>(enemies.size()) - 1);
        const char* preview = enemies[static_cast<size_t>(selectedEnemyIdx_)].id.c_str();
        if (ImGui::BeginCombo("Enemy / Boss", preview)) {
            for (size_t i = 0; i < enemies.size(); ++i) {
                bool selected = (static_cast<int>(i) == selectedEnemyIdx_);
                if (ImGui::Selectable(enemies[i].id.c_str(), selected)) {
                    selectedEnemyIdx_ = static_cast<int>(i);
                }
                if (selected) {
                    ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndCombo();
        }
        if (ImGui::Button("Spawn Near Player")) {
            world.SpawnEnemyNearPlayer(enemies[static_cast<size_t>(selectedEnemyIdx_)].id);
        }
        ImGui::SameLine();
        ImGui::Checkbox("Click to Spawn", &clickToSpawn_);
    }

    ImGui::Separator();
    ImGui::Text("Alive Enemies: %d", world.AliveEnemyCount());
    if (ImGui::Button("Kill All Enemies")) {
        world.KillAllEnemies();
    }
    ImGui::SameLine();
    if (ImGui::Button("Force Clear Room")) {
        world.ForceClearRoom();
    }

    bool doorsLocked = world.CurrentRoom().doorsLocked;
    if (ImGui::Checkbox("Doors Locked", &doorsLocked)) {
        world.SetDoorsLocked(doorsLocked);
    }
}

void DebugUi::DrawDungeonTab(World& world) {
    ImGui::Text("Floor: %d / %d  Room: %d  Seed: %llu  Tick: %lld",
                world.FloorNumber(), kMaxFloors, world.CurrentRoomIndex(),
                static_cast<unsigned long long>(world.Seed()), static_cast<long long>(world.TickCount()));

    for (int f = 1; f <= kMaxFloors; ++f) {
        if (f > 1) {
            ImGui::SameLine();
        }
        char label[16];
        std::snprintf(label, sizeof(label), "Floor %d", f);
        if (ImGui::Button(label)) {
            world.JumpToFloor(f);
        }
    }

    ImGui::Separator();
    ImGui::InputText("Seed", seedInput_, sizeof(seedInput_));
    ImGui::SameLine();
    if (ImGui::Button("New Run")) {
        uint64_t newSeed = std::strtoull(seedInput_, nullptr, 10);
        if (newSeed == 0) {
            newSeed = 1;
        }
        world.NewRun(newSeed);
    }

    ImGui::Separator();
    ImGui::Text("Rooms on Current Floor:");
    const auto& rooms = world.Floor().rooms;
    for (size_t i = 0; i < rooms.size(); ++i) {
        const DungeonRoom& r = rooms[i];
        char label[64];
        std::snprintf(label, sizeof(label), "[%zu] %s%s", i, RoomTypeLabel(r.type),
                      r.cleared ? " (Cleared)" : "");
        bool current = (static_cast<int>(i) == world.CurrentRoomIndex());
        if (ImGui::Selectable(label, current)) {
            world.TeleportToRoom(static_cast<int>(i));
        }
    }
}

}  // namespace game

#endif  // LOOM_ENABLE_DEBUG_UI
