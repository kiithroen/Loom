#include "DebugUi.h"

#ifdef LOOM_ENABLE_DEBUG_UI

#include <algorithm>
#include <array>
#include <cstdio>
#include <string>
#include <vector>

#include "Framework/App.h"
#include "Renderer.h"
#include "Tuning.h"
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
constexpr std::array<DamageSource, 5> kSources = {DamageSource::Shot, DamageSource::ChargedShot, DamageSource::Saber, DamageSource::Mark,
                                                  DamageSource::Debug};

const char* SourceName(DamageSource source) {
    switch (source) {
        case DamageSource::Shot:
            return "Shot";
        case DamageSource::ChargedShot:
            return "ChargedShot";
        case DamageSource::Saber:
            return "Saber";
        case DamageSource::Mark:
            return "Mark";
        case DamageSource::Debug:
            return "Debug";
    }
    return "?";
}

// 튜닝 필드 하나. 이름은 Tuning 의 멤버 이름이고 Copy as C++ 의 지정 초기화 이름이다
struct FloatField {
    const char* name;
    float Tuning::* member;
    float speed;
};
struct IntField {
    const char* name;
    int Tuning::* member;
};
struct FieldGroup {
    const char* name;
    std::vector<FloatField> floats;
    std::vector<IntField> ints;
};

const std::vector<FieldGroup>& TuningGroups() {
    static const std::vector<FieldGroup> groups = {
        {"Movement",
         {{"gravity", &Tuning::gravity, 5.0f},
          {"maxFallSpeed", &Tuning::maxFallSpeed, 1.0f},
          {"runSpeed", &Tuning::runSpeed, 0.5f},
          {"jumpSpeed", &Tuning::jumpSpeed, 1.0f},
          {"jumpCutSpeed", &Tuning::jumpCutSpeed, 1.0f}},
         {}},
        {"Dash", {{"dashSpeed", &Tuning::dashSpeed, 1.0f}}, {{"dashTicks", &Tuning::dashTicks}}},
        {"Wall",
         {{"wallSlideSpeed", &Tuning::wallSlideSpeed, 1.0f}, {"wallJumpSpeed", &Tuning::wallJumpSpeed, 1.0f}},
         {{"wallKickTicks", &Tuning::wallKickTicks}}},
        {"Sizes",
         {{"playerWidth", &Tuning::playerWidth, 0.25f},
          {"playerHeight", &Tuning::playerHeight, 0.25f},
          {"playerHurtWidth", &Tuning::playerHurtWidth, 0.25f},
          {"playerHurtHeight", &Tuning::playerHurtHeight, 0.25f},
          {"playerHurtFootGap", &Tuning::playerHurtFootGap, 0.25f},
          {"mobWidth", &Tuning::mobWidth, 0.25f},
          {"mobHeight", &Tuning::mobHeight, 0.25f}},
         {}},
        {"Culling", {{"cullMargin", &Tuning::cullMargin, 1.0f}, {"cullMarginY", &Tuning::cullMarginY, 1.0f}}, {}},
        {"Doors", {}, {{"doorTicks", &Tuning::doorTicks}, {"scrollTicks", &Tuning::scrollTicks}}},
        {"Shots",
         {{"shotSpeed", &Tuning::shotSpeed, 1.0f},
          {"shotRadius", &Tuning::shotRadius, 0.1f},
          {"chargedShotRadius", &Tuning::chargedShotRadius, 0.1f},
          {"enemyShotRadius", &Tuning::enemyShotRadius, 0.1f}},
         {{"maxShots", &Tuning::maxShots}, {"shotDamage", &Tuning::shotDamage}, {"chargedShotDamage", &Tuning::chargedShotDamage}}},
        {"Just dash",
         {},
         {{"justDashWindowTicks", &Tuning::justDashWindowTicks},
          {"justDashCooldownTicks", &Tuning::justDashCooldownTicks},
          {"justDashInvulnTicks", &Tuning::justDashInvulnTicks},
          {"justDashHitstopTicks", &Tuning::justDashHitstopTicks}}},
        {"Mark burst",
         {},
         {{"markTicks", &Tuning::markTicks}, {"markBurstDamage", &Tuning::markBurstDamage}, {"markBurstHitstopTicks", &Tuning::markBurstHitstopTicks}}},
        {"Effects",
         {{"hurtAberrationPx", &Tuning::hurtAberrationPx, 0.1f},
          {"shakeLightPx", &Tuning::shakeLightPx, 0.1f},
          {"shakeMediumPx", &Tuning::shakeMediumPx, 0.1f},
          {"shakeHeavyPx", &Tuning::shakeHeavyPx, 0.1f},
          {"landDustSpeed", &Tuning::landDustSpeed, 1.0f}},
         {{"hitFlashTicks", &Tuning::hitFlashTicks},
          {"explosionTicks", &Tuning::explosionTicks},
          {"muzzleFlashTicks", &Tuning::muzzleFlashTicks},
          {"hitSparkTicks", &Tuning::hitSparkTicks},
          {"dodgeGhostTicks", &Tuning::dodgeGhostTicks},
          {"dustTicks", &Tuning::dustTicks},
          {"dashDustInterval", &Tuning::dashDustInterval},
          {"wallSlideDustInterval", &Tuning::wallSlideDustInterval},
          {"hurtAberrationTicks", &Tuning::hurtAberrationTicks},
          {"shakeLightTicks", &Tuning::shakeLightTicks},
          {"shakeMediumTicks", &Tuning::shakeMediumTicks},
          {"shakeHeavyTicks", &Tuning::shakeHeavyTicks}}},
        {"Hitstop",
         {},
         {{"saberHitstopTicks", &Tuning::saberHitstopTicks},
          {"saberHitstopPerDamage", &Tuning::saberHitstopPerDamage},
          {"chargedShotHitstopTicks", &Tuning::chargedShotHitstopTicks},
          {"hurtHitstopTicks", &Tuning::hurtHitstopTicks},
          {"bossDefeatHitstopTicks", &Tuning::bossDefeatHitstopTicks}}},
        {"Player",
         {{"hurtKnockSpeed", &Tuning::hurtKnockSpeed, 1.0f}, {"hurtLiftSpeed", &Tuning::hurtLiftSpeed, 1.0f}},
         {{"playerMaxHp", &Tuning::playerMaxHp},
          {"hurtTicks", &Tuning::hurtTicks},
          {"invulnTicks", &Tuning::invulnTicks},
          {"respawnTicks", &Tuning::respawnTicks}}},
    };
    return groups;
}

std::string FloatLiteral(float value) {
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%.6g", static_cast<double>(value));
    std::string text = buf;
    if (text.find_first_of(".en") == std::string::npos) {
        text += ".0";
    }
    return text + "f";
}

// 기본값과 다른 필드만 `.이름 = 값,` 줄로 만든다
std::string FormatTuningOverrides(const Tuning& tuning) {
    std::string out;
    for (const FieldGroup& group : TuningGroups()) {
        for (const FloatField& f : group.floats) {
            if (tuning.*f.member != kDefaultTuning.*f.member) {
                out += std::string(".") + f.name + " = " + FloatLiteral(tuning.*f.member) + ",\n";
            }
        }
        for (const IntField& f : group.ints) {
            if (tuning.*f.member != kDefaultTuning.*f.member) {
                out += std::string(".") + f.name + " = " + std::to_string(tuning.*f.member) + ",\n";
            }
        }
    }
    return out;
}

void SeparatorText(const char* text) {
    ImGui::Spacing();
    ImGui::TextDisabled("%s", text);
    ImGui::Separator();
}

// 모든 탭 맨 위에 그리는 Practice 방 이동 버튼. 방이 없으면 비활성이고, 이미 그 방에 있어도 입구로 다시 옮긴다
void DrawGoToPractice(World& world) {
    const int index = world.FindRoomIndex("Practice");
    ImGui::BeginDisabled(index < 0);
    if (ImGui::Button("Go to Practice Room", ImVec2(-1.0f, 0.0f))) {
        world.WarpToRoom(index);
    }
    ImGui::EndDisabled();
    if (index < 0 && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("No room named Practice");
    }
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

// 캔버스 좌표를 월드로 바꾼다. 렌더러는 그리기 카메라(World::ViewCamera)의 왼쪽 위를 HUD 바로 아래(캔버스 y = kHudHeight)에 놓고
// 배율만큼 늘인다. HUD 줄이나 캔버스 밖 클릭은 무시한다. 클릭 자리는 잡몹의 발 높이다
void DebugUi::SpawnAtMouse(World& world, const framework::Canvas& canvas, bool integerScaling) {
    const auto glyphs = SpawnGlyphs();
    if (spawnScript_ < 0 || static_cast<size_t>(spawnScript_) >= glyphs.size()) {
        return;
    }
    const Vector2 cpos = canvas.ScreenToCanvas(GetMousePosition(), integerScaling);
    if (cpos.x < 0.0f || cpos.x >= static_cast<float>(kVirtualWidth) || cpos.y < static_cast<float>(kHudHeight) ||
        cpos.y >= static_cast<float>(kVirtualHeight)) {
        return;
    }
    const RenderCamera cam = world.ViewCamera();
    const float worldX = cam.WorldX(cpos.x);
    const float worldY = cam.WorldY(cpos.y - static_cast<float>(kHudHeight));
    world.SpawnDebugMob(glyphs[static_cast<size_t>(spawnScript_)].script, worldX, worldY);
}

// 연출 카메라 미리 보기. 배율 슬라이더는 바로 바꾸고, 연출 버튼은 스크립트 연출과 같은 API 로 보간을 건다.
// 방 크기와 상관없이 배율은 그대로 쓰고, 방 밖은 렌더러가 메운다
void DebugUi::DrawCameraSection(World& world, RenderOverlay& overlay) {
    SeparatorText("Camera");
    const RenderCamera cam = world.ViewCamera();
    ImGui::Text("zoom %.2f  view (%.0f, %.0f) %.0fx%.0f%s", cam.zoom, cam.x, cam.y, cam.Width(), cam.Height(),
                world.CameraMoving() ? "  moving" : "");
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
    DrawGoToPractice(world);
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

    SeparatorText("Toggles");
    PracticeSettings& practice = world.MutablePractice();
    ImGui::Checkbox("God mode", &practice.godMode);
    ImGui::SameLine();
    ImGui::Checkbox("Mobs invincible", &practice.mobsInvincible);
    ImGui::SameLine();
    ImGui::Checkbox("Hitboxes", &overlay.hitBoxes);
    // 차별점: 켜고 끄며 테스트 표적 앞에서 견준다
    ImGui::Checkbox("Just dash", &practice.justDash);
    ImGui::SameLine();
    ImGui::Checkbox("Instant charge", &practice.instantCharge);
    ImGui::Checkbox("Mark burst", &practice.markBurst);

    DrawCameraSection(world, overlay);

    SeparatorText("Dummy");
    ImGui::TextWrapped("Dummy hp is read when it spawns; the other settings apply from its next cycle.");
    ImGui::DragInt("hp", &practice.dummyHp, 0.5f, 1, 100000);
    ImGui::DragInt("contact damage", &practice.dummyContactDamage, 0.1f, 0, 1000);
    ImGui::SetNextItemWidth(140.0f);
    if (ImGui::BeginCombo("fire mode", DummyFireName(practice.dummyFire))) {
        for (int i = 0; i < kDummyFireCount; ++i) {
            const DummyFire fire = static_cast<DummyFire>(i);
            if (ImGui::Selectable(DummyFireName(fire), fire == practice.dummyFire)) {
                practice.dummyFire = fire;
            }
        }
        ImGui::EndCombo();
    }
    ImGui::DragInt("interval ticks", &practice.dummyFireIntervalTicks, 0.5f, 1, 100000);
    ImGui::DragFloat("shot speed", &practice.dummyShotSpeed, 1.0f, 0.0f, 2000.0f, "%.0f");
    ImGui::DragInt("shot damage", &practice.dummyShotDamage, 0.1f, 0, 1000);
    ImGui::SetNextItemWidth(140.0f);
    if (ImGui::BeginCombo("shot kind", ShotKindName(practice.dummyShotKind))) {
        for (int i = 0; i < kShotKindCount; ++i) {
            const ShotKind kind = static_cast<ShotKind>(i);
            if (ImGui::Selectable(ShotKindName(kind), kind == practice.dummyShotKind)) {
                practice.dummyShotKind = kind;
            }
        }
        ImGui::EndCombo();
    }
    ImGui::DragInt("spread count", &practice.dummySpreadCount, 0.1f, 1, 32);
    ImGui::DragFloat("spread deg", &practice.dummySpreadDeg, 0.5f, 0.0f, 180.0f, "%.1f");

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
    DrawGoToPractice(world);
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
    ImGui::Text("Dash: %d  Kick: %d  Charge: %d  Saber charge: %d  Swinging: %s", p.dashTicks, p.kickTicks, p.charge, p.saberCharge,
                world.IsSwinging() ? "yes" : "no");
    ImGui::Text("Tick: %lld", static_cast<long long>(world.TickCount()));
}

void DebugUi::DrawTuningTab(World& world) {
    DrawGoToPractice(world);
    Tuning& tuning = MutableTuning();
    if (ImGui::Button("Reset to Game Default")) {
        tuning = kDefaultTuning;
    }
    ImGui::SameLine();
    if (ImGui::Button("Copy as C++")) {
        const std::string text = FormatTuningOverrides(tuning);
        SetClipboardText(text.empty() ? "// game defaults\n" : text.c_str());
    }
    ImGui::SameLine();
    if (ImGui::Button("Respawn player")) {
        world.RespawnPlayer();
    }
    ImGui::TextWrapped("Sizes and playerMaxHp apply on respawn; mob sizes apply to newly spawned mobs.");

    for (const FieldGroup& group : TuningGroups()) {
        if (!ImGui::CollapsingHeader(group.name, ImGuiTreeNodeFlags_DefaultOpen)) {
            continue;
        }
        for (const FloatField& f : group.floats) {
            ImGui::DragFloat(f.name, &(tuning.*f.member), f.speed, 0.0f, 100000.0f, "%.2f");
        }
        for (const IntField& f : group.ints) {
            int& value = tuning.*f.member;
            ImGui::DragInt(f.name, &value, 0.2f, 0, 100000);
            // 0 이면 의미가 없는 값(최대 체력, 샷 수)은 1 이상으로 둔다
            if (f.member == &Tuning::playerMaxHp || f.member == &Tuning::maxShots) {
                value = std::max(value, 1);
            }
        }
    }
}

}  // namespace loomzero

#endif  // LOOM_ENABLE_DEBUG_UI
