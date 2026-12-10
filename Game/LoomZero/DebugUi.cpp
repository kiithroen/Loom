#include "DebugUi.h"

#ifdef LOOM_ENABLE_DEBUG_UI

#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <string>
#include <string_view>

#include "DevVars.h"
#include "Framework/App.h"
#include "Renderer.h"
#include "Tuning.h"
#include "TuningData.h"
#include "World.h"
#include "imgui.h"
#include "raylib.h"

namespace loomzero {
namespace {

// 카메라 연출 미리 보기 버튼의 배율과 틱 수
constexpr float kPreviewIntroZoom = 0.5f;
constexpr int kPreviewIntroTicks = 90;
constexpr float kPreviewFocusZoom = 2.0f;
constexpr int kPreviewFocusTicks = 30;

constexpr std::array<int, 3> kDpsWindows = {1, 5, 15};
static_assert(kDpsWindows.back() * framework::kTickRate <= kDamageLogTicks, "DPS 창은 피해 기록 길이 안이어야 한다");

// DamageSource 값 순서 그대로다(DPS 계기판이 값을 칸 번호로 쓴다)
constexpr std::array<DamageSource, 4> kSources = {DamageSource::Shot, DamageSource::ChargedShot, DamageSource::Saber, DamageSource::Debug};

const char* SourceName(DamageSource source) {
    switch (source) {
        case DamageSource::Shot:
            return "Shot";
        case DamageSource::ChargedShot:
            return "ChargedShot";
        case DamageSource::Saber:
            return "Saber";
        case DamageSource::Debug:
            return "Debug";
    }
    return "?";
}

// Tuning 탭 드래그의 상한. 하한은 표의 최솟값이다
constexpr float kTuningDragMax = 100000.0f;
// 파일 값과 다른 튜닝 필드의 이름 색
constexpr ImVec4 kTuningChangedColor = {1.0f, 0.8f, 0.3f, 1.0f};
constexpr ImVec4 kTuningErrorColor = {1.0f, 0.4f, 0.4f, 1.0f};

void SeparatorText(const char* text) {
    ImGui::Spacing();
    ImGui::TextDisabled("%s", text);
    ImGui::Separator();
}

// 개발 변수 하나의 위젯(Bool 체크박스, Int·Float 는 표 범위로 자르는 드래그, Enum 콤보)과 설명 툴팁. 이름이 위젯 이름이자 dev.cfg·--set 의 이름이다
void DrawDevVar(PracticeSettings& settings, const DevVar& var) {
    bool hovered = false;
    switch (var.kind) {
        case DevVarKind::Bool:
            ImGui::Checkbox(var.name, &(settings.*var.boolMember));
            hovered = ImGui::IsItemHovered();
            break;
        case DevVarKind::Int:
            ImGui::DragInt(var.name, &(settings.*var.intMember), var.dragSpeed, static_cast<int>(var.min), static_cast<int>(var.max), "%d",
                           ImGuiSliderFlags_AlwaysClamp);
            hovered = ImGui::IsItemHovered();
            break;
        case DevVarKind::Float:
            ImGui::DragFloat(var.name, &(settings.*var.floatMember), var.dragSpeed, static_cast<float>(var.min), static_cast<float>(var.max),
                             "%.1f", ImGuiSliderFlags_AlwaysClamp);
            hovered = ImGui::IsItemHovered();
            break;
        case DevVarKind::Enum: {
            const int current = var.getEnum(settings);
            const bool open = ImGui::BeginCombo(var.name, var.enumName(current));
            hovered = ImGui::IsItemHovered();
            if (open) {
                for (int i = 0; i < var.enumCount; ++i) {
                    if (ImGui::Selectable(var.enumName(i), i == current)) {
                        var.setEnum(settings, i);
                    }
                    if (i == current) {
                        ImGui::SetItemDefaultFocus();
                    }
                }
                ImGui::EndCombo();
            }
            break;
        }
    }
    if (hovered) {
        ImGui::SetTooltip("%s", var.help);
    }
}

// 개발 변수 표에서 group 묶음의 변수를 표 순서로 그린다. sameLine 이면 한 줄에 잇는다(토글 묶음)
void DrawDevVarGroup(PracticeSettings& settings, std::string_view group, bool sameLine) {
    bool first = true;
    for (const DevVar& var : DevVars()) {
        if (group != var.group) {
            continue;
        }
        if (sameLine && !first) {
            ImGui::SameLine();
        }
        DrawDevVar(settings, var);
        first = false;
    }
}

// 모든 탭 맨 위에 그리는 줄. Practice 방 이동 버튼(방이 없으면 비활성, 이미 그 방에 있어도 입구로 다시 옮긴다)과
// 테스트용 무적 토글(연습 설정 godMode), 보스 즉사 버튼(지금 방에 살아 있는 보스가 없으면 비활성)이다
void DrawTopBar(World& world) {
    const int index = world.FindRoomIndex("Practice");
    ImGui::BeginDisabled(index < 0);
    if (ImGui::Button("Go to Practice Room", ImVec2(-1.0f, 0.0f))) {
        world.WarpToRoom(index);
    }
    ImGui::EndDisabled();
    if (index < 0 && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("No room named Practice");
    }
    ImGui::Checkbox("God mode", &world.MutablePractice().godMode);
    ImGui::SameLine();
    ImGui::BeginDisabled(world.FindBoss() == nullptr);
    if (ImGui::Button("Kill boss")) {
        world.KillBoss();
    }
    ImGui::EndDisabled();
}

}  // namespace

void DebugUi::UpdateAndRender(World& world, RenderOverlay& overlay, const framework::RenderDebugView& render, bool integerScaling,
                              const framework::LoomDebugView& loom) {
    framework::Canvas& canvas = *render.canvas;
    if (!shell_.Update(canvas)) {
        return;
    }
    if (clickToSpawn_ && IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && !framework::DebugUi::IsMouseOverPanel()) {
        SpawnAtMouse(world, canvas, integerScaling);
    }
    const framework::DebugTab tabs[] = {
        {"Practice", [&] { DrawPracticeTab(world, overlay); }},
        {"Player", [&] { DrawPlayerTab(world); }},
        {"Tuning", [&] { DrawTuningTab(world); }},
    };
    shell_.Render(tabs, loom, render);
}

// 캔버스 좌표를 월드로 바꾼다. 렌더러는 그리기 카메라(World::ViewCamera)의 왼쪽 위를 캔버스 왼쪽 위에 놓고 배율만큼 늘인다.
// 캔버스 밖 클릭은 무시한다. 클릭 자리는 잡몹의 발 높이다
void DebugUi::SpawnAtMouse(World& world, const framework::Canvas& canvas, bool integerScaling) {
    const auto glyphs = SpawnGlyphs();
    if (spawnScript_ < 0 || static_cast<size_t>(spawnScript_) >= glyphs.size()) {
        return;
    }
    const Vector2 cpos = canvas.ScreenToCanvas(GetMousePosition(), integerScaling);
    if (cpos.x < 0.0f || cpos.x >= static_cast<float>(kVirtualWidth) || cpos.y < 0.0f || cpos.y >= static_cast<float>(kVirtualHeight)) {
        return;
    }
    const RenderCamera cam = world.ViewCamera();
    const float worldX = cam.WorldX(cpos.x);
    const float worldY = cam.WorldY(cpos.y);
    world.SpawnDebugMob(glyphs[static_cast<size_t>(spawnScript_)].script, worldX, worldY);
}

// 연출 카메라 미리 보기. 배율 슬라이더는 바로 바꾸고, 연출 버튼은 스크립트 연출과 같은 API 로 보간을 건다.
// 방 크기와 상관없이 배율은 그대로 쓰고, 방 밖은 렌더러가 메운다
void DebugUi::DrawCameraSection(World& world, RenderOverlay& overlay) {
    SeparatorText("Camera");
    const RenderCamera cam = world.ViewCamera();
    ImGui::Text("zoom %.2f  view (%.0f, %.0f) %.0fx%.0f%s", cam.zoom, cam.x, cam.y, cam.Width(), cam.Height(),
                world.CameraMoving() ? "  moving" : "");
    ImGui::Text("logic (%d, %d)  lead %.1f  lock %d%s", world.CameraX(), world.CameraY(), world.CameraLead(), world.CameraLockZone(),
                world.CameraLockBlending() ? "  blending" : "");
    float zoom = world.CameraZoomTarget();
    ImGui::SetNextItemWidth(180.0f);
    if (ImGui::SliderFloat("Zoom", &zoom, kMinCameraZoom, kMaxCameraZoom, "%.2f", ImGuiSliderFlags_Logarithmic)) {
        world.ZoomCamera(zoom, 0);
    }
    ImGui::SameLine();
    ImGui::Checkbox("Logic frame", &overlay.logicFrame);
    // 스테이지 입장: 멀리서 원래 화면으로 들어온다
    if (ImGui::Button("Intro zoom-out")) {
        world.FollowCamera(0);
        world.ZoomCamera(kPreviewIntroZoom, 0);
        world.ZoomCamera(1.0f, kPreviewIntroTicks);
    }
    ImGui::SameLine();
    // 보스 등장: 보스(없으면 플레이어)를 당겨 보고 돌아온다. 돌아오기는 Return 으로 건다
    if (ImGui::Button("Focus zoom-in")) {
        const Mob* boss = world.FindBoss();
        const Body& target = boss ? boss->body : world.PlayerState().body;
        world.FocusCamera(target.x, target.y, kPreviewFocusTicks);
        world.ZoomCamera(kPreviewFocusZoom, kPreviewFocusTicks);
    }
    ImGui::SameLine();
    if (ImGui::Button("Return")) {
        world.FollowCamera(kPreviewFocusTicks);
        world.ZoomCamera(1.0f, kPreviewFocusTicks);
    }
}

void DebugUi::DrawPracticeTab(World& world, RenderOverlay& overlay) {
    DrawTopBar(world);
    SeparatorText("Warp");
    const auto& rooms = world.Rooms();
    warpRoom_ = std::clamp(warpRoom_, 0, std::max(0, static_cast<int>(rooms.size()) - 1));
    if (!rooms.empty()) {
        ImGui::SetNextItemWidth(180.0f);
        if (ImGui::BeginCombo("##warpRoom", rooms[static_cast<size_t>(warpRoom_)].name.c_str())) {
            for (size_t i = 0; i < rooms.size(); ++i) {
                const bool selected = static_cast<int>(i) == warpRoom_;
                if (ImGui::Selectable(rooms[i].name.c_str(), selected)) {
                    warpRoom_ = static_cast<int>(i);
                }
                if (selected) {
                    ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button("Warp")) {
            world.WarpToRoom(warpRoom_);
        }
    }

    SeparatorText("Spawn");
    const auto glyphs = SpawnGlyphs();
    if (!glyphs.empty()) {
        spawnScript_ = std::clamp(spawnScript_, 0, static_cast<int>(glyphs.size()) - 1);
        ImGui::SetNextItemWidth(180.0f);
        if (ImGui::BeginCombo("Script", glyphs[static_cast<size_t>(spawnScript_)].script)) {
            for (size_t i = 0; i < glyphs.size(); ++i) {
                const bool selected = static_cast<int>(i) == spawnScript_;
                if (ImGui::Selectable(glyphs[i].script, selected)) {
                    spawnScript_ = static_cast<int>(i);
                }
                if (selected) {
                    ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SliderFloat("Distance", &spawnDistance_, 8.0f, 200.0f, "%.0f px");
        if (ImGui::Button("Spawn in front")) {
            const Body& body = world.PlayerState().body;
            const float x = body.x + static_cast<float>(body.facing) * spawnDistance_;
            world.SpawnDebugMob(glyphs[static_cast<size_t>(spawnScript_)].script, x, body.y + body.h * 0.5f);
        }
        ImGui::SameLine();
        ImGui::Checkbox("Click to spawn", &clickToSpawn_);
    }

    SeparatorText("Mobs");
    size_t alive = 0;
    for (size_t i = 0; i < world.Mobs().Size(); ++i) {
        alive += world.Mobs().IsLive(i) ? 1 : 0;
    }
    ImGui::Text("Alive: %zu", alive);
    if (ImGui::Button("Kill All")) {
        world.KillAllMobs();
    }
    ImGui::SameLine();
    if (ImGui::Button("Despawn All")) {
        world.DespawnAllMobs();
    }
    const framework::ObjectTable<Mob>& mobs = world.Mobs();
    size_t killIndex = mobs.Size();
    for (size_t i = 0; i < mobs.Size(); ++i) {
        if (!mobs.IsLive(i)) {
            continue;
        }
        const Mob& mob = mobs[i];
        ImGui::PushID(mob.instance);
        const std::string_view script = world.MobScript(mob);
        ImGui::Text("%.*s  hp %d/%d  (%.0f, %.0f)", static_cast<int>(script.size()), script.data(), mob.hp, mob.maxHp, mob.body.x,
                    mob.body.y);
        int hp = mob.hp;
        ImGui::SetNextItemWidth(160.0f);
        if (ImGui::SliderInt("##hp", &hp, 1, std::max(mob.maxHp, 100))) {
            world.SetMobHp(i, hp);
        }
        ImGui::SameLine();
        if (ImGui::Button("Kill")) {
            killIndex = i;
        }
        ImGui::PopID();
    }
    if (killIndex < mobs.Size()) {
        world.KillMobAt(killIndex);
    }

    // 연습 설정은 개발 변수 표(DevVars.h)로 그린다. 묶음 이름이 머리말이다
    PracticeSettings& practice = world.MutablePractice();
    SeparatorText(kDevGroupToggles);
    DrawDevVarGroup(practice, kDevGroupToggles, true);
    ImGui::SameLine();
    ImGui::Checkbox("Hitboxes", &overlay.hitBoxes);

    // 속성 칩. 고르면 해금하고 끼운다(None 은 칩을 뺀다)
    SeparatorText("Chip");
    for (size_t i = 0; i < kElementNames.size(); ++i) {
        const auto element = static_cast<Element>(i);
        if (i > 0) {
            ImGui::SameLine();
        }
        const std::string label(kElementNames[i]);
        if (ImGui::RadioButton(label.c_str(), world.EquippedChip() == element)) {
            world.SetChipUnlocked(element, true);
            world.EquipChip(element);
        }
    }

    DrawCameraSection(world, overlay);

    SeparatorText(kDevGroupDummy);
    ImGui::TextWrapped("Dummy hp is read when it spawns; the other settings apply from its next cycle.");
    DrawDevVarGroup(practice, kDevGroupDummy, false);

    DrawDpsSection(world);
}

// 창 길이 안(현재 틱 기준)의 피해 기록을 출처별로 합한다. 시간은 게임 틱이다
void DebugUi::DrawDpsSection(World& world) {
    SeparatorText("DPS");
    for (size_t i = 0; i < kDpsWindows.size(); ++i) {
        if (i > 0) {
            ImGui::SameLine();
        }
        char label[16];
        std::snprintf(label, sizeof(label), "%ds", kDpsWindows[i]);
        if (ImGui::RadioButton(label, dpsWindowSeconds_ == kDpsWindows[i])) {
            dpsWindowSeconds_ = kDpsWindows[i];
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Clear")) {
        world.ClearDamageLog();
    }
    const int64_t windowTicks = static_cast<int64_t>(dpsWindowSeconds_) * framework::kTickRate;
    const int64_t from = world.TickCount() - windowTicks;
    std::array<int, kSources.size()> damage{};
    std::array<int, kSources.size()> hits{};
    for (const DamageRecord& record : world.DamageLog()) {
        if (record.tick <= from) {
            continue;
        }
        const size_t s = static_cast<size_t>(record.source);
        damage[s] += record.damage;
        ++hits[s];
    }
    const float seconds = static_cast<float>(dpsWindowSeconds_);
    int totalDamage = 0;
    int totalHits = 0;
    if (ImGui::BeginTable("dps", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
        ImGui::TableSetupColumn("Source");
        ImGui::TableSetupColumn("Damage");
        ImGui::TableSetupColumn("DPS");
        ImGui::TableSetupColumn("Hits");
        ImGui::TableHeadersRow();
        auto row = [&](const char* name, int dmg, int count) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(name);
            ImGui::TableNextColumn();
            ImGui::Text("%d", dmg);
            ImGui::TableNextColumn();
            ImGui::Text("%.2f", static_cast<double>(static_cast<float>(dmg) / seconds));
            ImGui::TableNextColumn();
            ImGui::Text("%d", count);
        };
        for (const DamageSource source : kSources) {
            const size_t s = static_cast<size_t>(source);
            row(SourceName(source), damage[s], hits[s]);
            totalDamage += damage[s];
            totalHits += hits[s];
        }
        row("Total", totalDamage, totalHits);
        ImGui::EndTable();
    }
}

void DebugUi::DrawPlayerTab(World& world) {
    DrawTopBar(world);
    const Player& p = world.PlayerState();
    SeparatorText("Health");
    int hp = p.hp;
    if (ImGui::SliderInt("HP", &hp, 1, std::max(1, kTuning.playerMaxHp))) {
        world.SetPlayerHp(hp);
    }
    if (ImGui::Button("Full heal")) {
        world.SetPlayerHp(kTuning.playerMaxHp);
    }
    ImGui::SameLine();
    if (ImGui::Button("Set respawn here")) {
        world.SetRespawnHere();
    }

    SeparatorText("Abilities");
    if (ImGui::Button("All on")) {
        for (int i = 0; i < kAbilityCount; ++i) {
            world.SetAbility(static_cast<Ability>(i), true);
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("All off")) {
        for (int i = 0; i < kAbilityCount; ++i) {
            world.SetAbility(static_cast<Ability>(i), false);
        }
    }
    for (int i = 0; i < kAbilityCount; ++i) {
        const Ability ability = static_cast<Ability>(i);
        bool on = world.HasAbility(ability);
        if (ImGui::Checkbox(AbilityName(ability), &on)) {
            world.SetAbility(ability, on);
        }
    }

    SeparatorText("State");
    ImGui::Text("Room: %s (%d)", world.CurrentRoom().name.c_str(), world.CurrentRoomIndex());
    ImGui::Text("Pos: (%.1f, %.1f)  Vel: (%.1f, %.1f)", p.body.x, p.body.y, p.body.vx, p.body.vy);
    ImGui::Text("Grounded: %s  Facing: %d  Wall sliding: %s", p.body.grounded ? "yes" : "no", p.body.facing, p.wallSliding ? "yes" : "no");
    ImGui::Text("HP: %d / %d", p.hp, kTuning.playerMaxHp);
    ImGui::Text("Hurt: %d  Invuln: %d  Dead: %d", p.hurtTicks, p.invulnTicks, p.deadTicks);
    ImGui::Text("Dash: %d  Kick: %d  Charge: %s  Fire cooldown: %d  Swinging: %s", p.dashTicks, p.kickTicks,
                std::string(kChargeLevelNames[static_cast<size_t>(p.charge)]).c_str(), p.fireCooldownTicks,
                world.IsSwinging() ? "yes" : "no");
    ImGui::Text("Tick: %lld", static_cast<long long>(world.TickCount()));
}

// 지금 튜닝을 FormatTuning 으로 tuning.json 에 쓰고 다시 읽어 파일 값(LoadedTuning)을 맞춘다
void DebugUi::SaveTuningFile() {
    const std::filesystem::path path = tuningDir_ / kTuningFile;
    const std::string text = FormatTuning(MutableTuning());
    {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        file.write(text.data(), static_cast<std::streamsize>(text.size()));
        if (!file) {
            tuningStatus_ = "Save failed: " + path.string();
            tuningStatusError_ = true;
            return;
        }
    }
    std::string error;
    tuningStatusError_ = !LoadTuning(tuningDir_, error);
    tuningStatus_ = tuningStatusError_ ? error : "Saved " + path.string();
    tuningSaved_ = true;
}

void DebugUi::ReloadTuningFile() {
    std::string error;
    tuningStatusError_ = !LoadTuning(tuningDir_, error);
    tuningStatus_ = tuningStatusError_ ? error : "Reloaded " + (tuningDir_ / kTuningFile).string();
}

// 필드 표(TuningGroups)대로 그린다. 파일 값(LoadedTuning)과 다른 필드는 이름에 * 를 붙이고 색을 바꾸며, 올려 두면 파일 값을 보인다.
// 위젯 ID 는 ### 뒤의 필드 이름이라 표시가 바뀌어도 드래그가 끊기지 않는다
void DebugUi::DrawTuningTab(World& world) {
    DrawTopBar(world);
    Tuning& tuning = MutableTuning();
    const Tuning& file = LoadedTuning();
    if (ImGui::Button("Save to file")) {
        SaveTuningFile();
    }
    ImGui::SameLine();
    if (ImGui::Button("Reload from file")) {
        ReloadTuningFile();
    }
    ImGui::SameLine();
    if (ImGui::Button("Reset to file")) {
        tuning = file;
    }
    ImGui::SameLine();
    if (ImGui::Button("Respawn player")) {
        world.RespawnPlayer();
    }
    if (!tuningStatus_.empty()) {
        if (tuningStatusError_) {
            ImGui::PushStyleColor(ImGuiCol_Text, kTuningErrorColor);
        }
        ImGui::TextWrapped("%s", tuningStatus_.c_str());
        if (tuningStatusError_) {
            ImGui::PopStyleColor();
        }
    }
    ImGui::TextWrapped("* differs from Data/tuning.json. Sizes and playerMaxHp apply on respawn; mob sizes apply to newly spawned mobs.");

    for (const TuningGroup& group : TuningGroups()) {
        bool groupChanged = false;
        for (const TuningField& f : group.fields) {
            groupChanged = groupChanged || !TuningFieldEqual(f, tuning, file);
        }
        const std::string header = std::string(group.name) + (groupChanged ? " *" : "") + "###" + group.name;
        if (!ImGui::CollapsingHeader(header.c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
            continue;
        }
        for (const TuningField& f : group.fields) {
            const bool changed = !TuningFieldEqual(f, tuning, file);
            const std::string label = std::string(f.name) + (changed ? " *" : "") + "###" + f.name;
            if (changed) {
                ImGui::PushStyleColor(ImGuiCol_Text, kTuningChangedColor);
            }
            switch (f.kind) {
                case TuningKind::Float:
                    ImGui::DragFloat(label.c_str(), &(tuning.*f.floatMember), f.dragSpeed, static_cast<float>(f.min), kTuningDragMax, "%.3f",
                                     ImGuiSliderFlags_AlwaysClamp);
                    break;
                case TuningKind::Int:
                    ImGui::DragInt(label.c_str(), &(tuning.*f.intMember), f.dragSpeed, static_cast<int>(f.min), static_cast<int>(kTuningDragMax),
                                   "%d", ImGuiSliderFlags_AlwaysClamp);
                    break;
                case TuningKind::Bool:
                    ImGui::Checkbox(label.c_str(), &(tuning.*f.boolMember));
                    break;
            }
            if (changed) {
                ImGui::PopStyleColor();
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("file: %s", FormatTuningValue(f, file).c_str());
                }
            }
        }
    }
}

}  // namespace loomzero

#endif  // LOOM_ENABLE_DEBUG_UI
