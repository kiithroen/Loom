// 서바이버 샘플 화면 확인용 캡처 도구(데스크톱 전용). 숨긴 창에서 느린 원을 그리며 걷고(레벨업 선택은 아래로 한 칸 옮겨 고른다)
// 정해진 틱의 화면을 한 장의 PNG 시트로 모은다. 게임과 같은 HDR 캔버스에 그리고 블룸을 더해 화면 배율로 출력한 것을 찍는다. 사용: loom_survivor_capture [skills|boss|stress|stress-skills|stress-render] <출력.png>
// skills 장면은 시작하자마자 공격 스킬을 최대 레벨로 올리고 진화까지 시켜 둔 채 같은 길을 걷는다.
// boss 장면은 시작하자마자 엘리트와 보스를 띄우고, 상자가 생기면 플레이어를 옮겨 줍게 하고, 마지막에 런을 클리어로 끝내 결과 화면을 찍는다
// stress 장면은 부하 시험 좀비를 깔아 몰려들게 둔 뒤 틱과 그리기를 프레임 프로파일러로 재 보고서를 찍는다(Release 로 잰다).
// stress-skills 는 skills 장면의 스킬을 주고, 매 틱 스폰 고리에서 적 상한까지 좀비를 채워 히트박스 판정·그리기까지 잰다.
// stress-render 는 같은 부하에서 렌더 모드(HDR+블룸·HDR·LDR)마다 그리기·후처리·최종 출력의 CPU+GPU 시간을 견준다
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "Framework/App.h"
#include "Framework/AssetDir.h"
#include "Framework/DebugFont.h"
#include "Framework/FrameSheet.h"
#include "Framework/GpuSync.h"
#include "Framework/Profiler.h"
#include "Framework/WorldSpace.h"
#include "Art.h"
#include "Bench.h"
#include "Renderer.h"
#include "Tuning.h"
#include "World.h"
#include "raylib.h"

namespace {

constexpr int kSheetColumns = 3;
constexpr int kFrameScale = 2;
// 3900 은 첫 포위 무리가 둘러싼 때다
constexpr int kCaptureTicks[] = {30, 600, 1200, 1800, 2400, 3000, 3600, 3900, 4200, 4800};
// 첫 선택 화면이 열린 뒤 이 틱째에도 한 장 찍는다
constexpr int kChoiceCaptureOffset = 5;
// 선택 화면을 이 틱 동안 열어 둔다. 중간에 아래를 한 번 누르고 끝에서 확정한다
constexpr int kChoiceHoldTicks = 20;
constexpr int kChoiceDownTick = 10;
// 플레이어가 원을 한 바퀴 도는 시간(초)
constexpr float kLoopSeconds = 12.0f;
// skills 장면에서 찍는 틱. 화염병이 날아가는 장면이 걸리도록 몇 틱 간격으로 묶어 찍는다
constexpr int kSkillsCaptureTicks[] = {600, 610, 620, 1500, 1510, 1520, 2400, 2410, 2420};
// skills 장면에서 최대 레벨까지 올릴 만큼 준다(최대 레벨은 스킬 스크립트의 표가 정한다)
constexpr int kSkillsGrants = 5;
// boss 장면은 종류마다 화면 안에서 처음 예고를 건 뒤 이 틱째에도 한 장 찍는다
constexpr int kWarnCaptureOffset = 6;
// boss 장면에서 찍는 틱. 마지막 틱 바로 전에 ClearRun 한다
constexpr int kBossCaptureTicks[] = {150, 180, 240, 420, 600, 900, 1200, 1500, 1802};
constexpr int kBossClearTick = 1800;
// stress 장면: 까는 좀비 수, 재기 전에 몰려드는 틱, 재는 동안 몇 틱마다 한 장 찍는지. 재는 틱 수는 프로파일러 기록 창이다
constexpr int kStressCount = 800;
constexpr int kStressSettleTicks = 120;
constexpr int kStressCaptureEvery = 40;
constexpr float kGoldenAngle = 2.39996323f;
// stress-render 장면의 최종 출력 크기. 폰 가로 화면에 가까운 풀 HD 다
constexpr int kRenderBenchWidth = 1920;
constexpr int kRenderBenchHeight = 1080;

// 원을 그리며 걷는 이동 입력이 한 틱에 도는 각도. 한 바퀴가 kLoopSeconds 를 틱으로 바꾼 만큼 걸린다
float LoopStepAngle() { return 6.2831853f / static_cast<float>(framework::SecondsToTicks(kLoopSeconds)); }

// 공격 스킬 넷을 올리고 Bolt·Aura 를 진화시킨다. 진화 조건과 칸 수는 레벨업 스크립트 몫이라 여기서는 따지지 않는다
void GrantShowcaseSkills(survivor::World& world) {
    for (const char* skill : {"Bolt", "Aura", "Slash", "Firebomb"}) {
        while (world.SkillLevel(skill) < kSkillsGrants) {
            world.GrantSkill(skill);
        }
    }
    world.GrantSkill("Might");
    world.GrantSkill("Vigor");
    world.EvolveSkill("Bolt", "HolyBolt");
    world.EvolveSkill("Aura", "SoulAura");
}

// boss 장면: skills 장면의 스킬을 주고(기사를 쓰러뜨려 상자를, 리치를 화나게 해 알림을 보려고) 플레이어 양쪽에 기사와 리치를 띄운다
void SetupBossScene(survivor::World& world) {
    GrantShowcaseSkills(world);
    int knight = 0;
    int lich = 0;
    for (size_t i = 0; i < survivor::kEnemyKinds.size(); ++i) {
        const std::string_view name = survivor::kEnemyKinds[i].name;
        knight = name == "Knight" ? static_cast<int>(i) : knight;
        lich = name == "Lich" ? static_cast<int>(i) : lich;
    }
    world.SpawnScriptedEnemy("Charger", knight, 110.0f, 20.0f);
    world.SpawnScriptedEnemy("Lich", lich, -120.0f, -30.0f);
}

// HDR 캔버스에 그리고(블룸까지) 화면 배율 타깃에 출력해 시트에 한 칸 더한다
struct Shot {
    framework::Canvas& canvas;
    RenderTexture2D& screen;
    framework::FrameSheet& sheet;

    void Render(const survivor::World& world, const survivor::SpriteSheet& art) {
        canvas.Begin();
        survivor::RenderWorld(world, art, {});
        canvas.End();
    }
    void Take(std::string label) {
        canvas.ApplyPostFx();
        BeginTextureMode(screen);
        canvas.PresentTo(screen.texture.width, screen.texture.height, BLACK, true);
        EndTextureMode();
        sheet.Add(screen, std::move(label));
    }
};

// stress 장면. 무적으로 원을 그리며 걷고(선택 화면은 바로 확정) 마지막 kHistory 틱만 프로파일러로 잰다.
// 구역 이름은 앱 루프와 같게 Tick·Render·PostFx 로 둬 게임 안 HUD 와 같은 표로 읽는다.
// withSkills 면 공격 스킬을 최대로 주고, 처음부터 틱마다 스폰 고리(spawnRingRadius)에 적 상한(maxEnemies)까지 좀비를 채운다.
// 상한이 늘 차 있고 쓰러지는 만큼 바로 들어오므로 실제 웨이브가 낼 수 있는 가장 무거운 유입이다
void RunStressScene(survivor::World& world, const survivor::SpriteSheet& art, Shot& shot, bool withSkills) {
    world.SetGodMode(true);
    world.Step({});
    int zombie = 0;
    for (size_t i = 0; i < survivor::kEnemyKinds.size(); ++i) {
        zombie = std::string_view(survivor::kEnemyKinds[i].name) == "Zombie" ? static_cast<int>(i) : zombie;
    }
    int spawned = 0;
    int refillSerial = 0;
    if (withSkills) {
        GrantShowcaseSkills(world);
    } else {
        spawned = survivor::SpawnStressRing(world, kStressCount);
    }
    framework::Profiler& prof = framework::Profiler::Instance();
    const float omega = LoopStepAngle();
    const int total = kStressSettleTicks + framework::Profiler::kHistory;
    for (int tick = 1; tick <= total; ++tick) {
        if (tick == kStressSettleTicks + 1) {
            prof.SetEnabled(true);
        }
        prof.BeginFrame();
        survivor::Input in;
        in.moveX = std::cos(static_cast<float>(tick) * omega);
        in.moveY = std::sin(static_cast<float>(tick) * omega);
        in.confirmPressed = world.CurrentChoice().open;
        if (withSkills) {
            const survivor::Player& p = world.PlayerState();
            for (int n = world.EnemyCount(); n < survivor::kTuning.maxEnemies; ++n, ++refillSerial) {
                const float a = kGoldenAngle * static_cast<float>(refillSerial);
                world.SpawnEnemy(zombie, p.x + std::cos(a) * survivor::kTuning.spawnRingRadius,
                                 p.y + std::sin(a) * survivor::kTuning.spawnRingRadius);
                ++spawned;
            }
        }
        {
            LOOM_PROFILE_SCOPE("Tick");
            world.Step(in);
        }
        {
            LOOM_PROFILE_SCOPE("Render");
            shot.Render(world, art);
        }
        {
            LOOM_PROFILE_SCOPE("PostFx");
            shot.canvas.ApplyPostFx();
        }
        prof.SetCounter("enemies", world.EnemyCount());
        prof.SetCounter("hitboxes", static_cast<int64_t>(world.Hitboxes().size()));
        prof.SetCounter("gems", static_cast<int64_t>(world.Gems().size()));
        prof.EndFrame(framework::kTickSeconds);
        if (tick > kStressSettleTicks && (tick - kStressSettleTicks) % kStressCaptureEvery == 0) {
            char label[64];
            std::snprintf(label, sizeof(label), "t%d e%d", tick, world.EnemyCount());
            shot.Take(label);
        }
    }
    std::printf("stress: %d zombies spawned\n%s", spawned, prof.FormatReport().c_str());
}

// stress-render 장면. stress 장면처럼 좀비를 깔아 몰려들게 둔 뒤, 프레임마다 렌더 모드를 돌려 가며 같은 장면을 그린다.
// 단계마다 GPU 가 끝날 때까지 기다려(FinishGpu) 구역 시간에 GPU 시간을 넣고, 모드마다 한 번 그린 평균(구역 평균 / 호출 수)을
// 찍는다. 최종 출력은 kRenderBenchWidth x kRenderBenchHeight 타깃이다. 모드마다 화면을 한 장씩 시트에 남긴다
void RunRenderModesScene(survivor::World& world, const survivor::SpriteSheet& art, RenderTexture2D& screen,
                         framework::FrameSheet& sheet) {
    struct Mode {
        const char* name;
        std::unique_ptr<framework::Canvas> canvas;
    };
    framework::PostFxSettings noBloom = survivor::BloomSettings();
    noBloom.bloom = false;
    Mode modes[] = {
        {"HDR+bloom", std::make_unique<framework::Canvas>(survivor::kVirtualWidth, survivor::kVirtualHeight, true,
                                                          survivor::BloomSettings())},
        {"HDR", std::make_unique<framework::Canvas>(survivor::kVirtualWidth, survivor::kVirtualHeight, true, noBloom)},
        {"LDR", std::make_unique<framework::Canvas>(survivor::kVirtualWidth, survivor::kVirtualHeight, false)},
    };
    constexpr int kModes = static_cast<int>(std::size(modes));
    RenderTexture2D bench = LoadRenderTexture(kRenderBenchWidth, kRenderBenchHeight);

    world.SetGodMode(true);
    world.Step({});
    const int spawned = survivor::SpawnStressRing(world, kStressCount);
    framework::Profiler& prof = framework::Profiler::Instance();
    const float omega = LoopStepAngle();
    const int total = kStressSettleTicks + framework::Profiler::kHistory;
    for (int tick = 1; tick <= total; ++tick) {
        if (tick == kStressSettleTicks + 1) {
            prof.SetEnabled(true);
        }
        prof.BeginFrame();
        survivor::Input in;
        in.moveX = std::cos(static_cast<float>(tick) * omega);
        in.moveY = std::sin(static_cast<float>(tick) * omega);
        in.confirmPressed = world.CurrentChoice().open;
        world.Step(in);
        // 측정 전 틱은 그리지 않는다. 측정 틱은 모드를 돌아가며 그린다
        if (tick > kStressSettleTicks) {
            Mode& mode = modes[tick % kModes];
            framework::Canvas& canvas = *mode.canvas;
            LOOM_PROFILE_SCOPE(mode.name);
            {
                LOOM_PROFILE_SCOPE("Render");
                canvas.Begin();
                survivor::RenderWorld(world, art, {});
                canvas.End();
                framework::FinishGpu();
            }
            {
                LOOM_PROFILE_SCOPE("PostFx");
                canvas.ApplyPostFx();
                framework::FinishGpu();
            }
            {
                LOOM_PROFILE_SCOPE("Present");
                BeginTextureMode(bench);
                canvas.PresentTo(kRenderBenchWidth, kRenderBenchHeight, BLACK, true);
                EndTextureMode();
                framework::FinishGpu();
            }
            if (tick > total - kModes) {
                BeginTextureMode(screen);
                canvas.PresentTo(screen.texture.width, screen.texture.height, BLACK, true);
                EndTextureMode();
                sheet.Add(screen, mode.name);
            }
        }
        prof.EndFrame(framework::kTickSeconds);
    }

    std::printf("stress-render: 좀비 %d, 적 %d, 출력 %dx%d, 단계마다 GPU 대기. 모드마다 한 번 그린 평균(ms)\n", spawned,
                world.EnemyCount(), kRenderBenchWidth, kRenderBenchHeight);
    std::printf("%-10s %8s %8s %8s %8s\n", "mode", "render", "postfx", "present", "total");
    const std::vector<framework::Profiler::ZoneStat> zones = prof.Zones();
    for (const Mode& mode : modes) {
        double modeMs = 0.0;
        double stage[3] = {0.0, 0.0, 0.0};
        const char* stageNames[3] = {"Render", "PostFx", "Present"};
        for (size_t i = 0; i < zones.size(); ++i) {
            if (std::string_view(zones[i].name) != mode.name || zones[i].avgCalls <= 0.0) {
                continue;
            }
            const double calls = zones[i].avgCalls;
            modeMs = zones[i].avgMs / calls;
            for (size_t j = i + 1; j < zones.size() && zones[j].depth > zones[i].depth; ++j) {
                for (int k = 0; k < 3; ++k) {
                    if (zones[j].depth == zones[i].depth + 1 && std::string_view(zones[j].name) == stageNames[k]) {
                        stage[k] = zones[j].avgMs / calls;
                    }
                }
            }
        }
        std::printf("%-10s %8.3f %8.3f %8.3f %8.3f\n", mode.name, stage[0], stage[1], stage[2], modeMs);
    }
    UnloadRenderTexture(bench);
}

}  // namespace

int main(int argc, char** argv) {
    const std::string_view scene = argc == 3 ? std::string_view(argv[1]) : std::string_view{};
    const bool skillsScene = scene == "skills";
    const bool bossScene = scene == "boss";
    const bool stressSkillsScene = scene == "stress-skills";
    const bool stressScene = scene == "stress" || stressSkillsScene;
    const bool renderScene = scene == "stress-render";
    if (argc < 2 || argc > 3 || (argc == 3 && !skillsScene && !bossScene && !stressScene && !renderScene)) {
        std::fprintf(stderr, "사용: loom_survivor_capture [skills|boss|stress|stress-skills|stress-render] <출력.png>\n");
        return 2;
    }
    const char* outPath = argv[argc - 1];
    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(FLAG_WINDOW_HIDDEN);
    InitWindow(survivor::kVirtualWidth, survivor::kVirtualHeight, "loom_survivor_capture");
    framework::LoadDebugFont();  // 게임처럼 오류 띠를 한글 디버그 글꼴로 그린다

    survivor::World world;
    std::string err;
    const std::filesystem::path dir = framework::DesktopAssetDir(LOOM_SURVIVOR_DIR);
    world.SetSeed(1);
    if (!world.LoadScripts(dir / "Scripts", err)) {
        std::fprintf(stderr, "리소스 로드 실패: %s\n", err.c_str());
        framework::UnloadDebugFont();
        CloseWindow();
        return 1;
    }
    survivor::SpriteSheet art;
    if (!art.Load(dir, err)) {
        std::fprintf(stderr, "리소스 로드 실패: %s\n", err.c_str());
        framework::UnloadDebugFont();
        CloseWindow();
        return 1;
    }
    if (skillsScene) {
        world.Step({});
        GrantShowcaseSkills(world);
    } else if (bossScene) {
        world.Step({});
        SetupBossScene(world);
    }

    int code = 0;
    RenderTexture2D screen = LoadRenderTexture(survivor::kVirtualWidth * kFrameScale, survivor::kVirtualHeight * kFrameScale);
    if (renderScene) {
        framework::FrameSheet sheet(kSheetColumns, 1);
        RunRenderModesScene(world, art, screen, sheet);
        if (!sheet.Export(outPath)) {
            TraceLog(LOG_ERROR, "Failed to export capture sheet: %s", outPath);
            code = 1;
        }
    } else {
        framework::Canvas canvas(survivor::kVirtualWidth, survivor::kVirtualHeight, true, survivor::BloomSettings());
        framework::FrameSheet sheet(kSheetColumns, 1);
        Shot shot{canvas, screen, sheet};
        if (stressScene) {
            RunStressScene(world, art, shot, stressSkillsScene);
        } else {
            std::vector<int> captureTicks(std::begin(kCaptureTicks), std::end(kCaptureTicks));
            if (skillsScene) {
                captureTicks.assign(std::begin(kSkillsCaptureTicks), std::end(kSkillsCaptureTicks));
            } else if (bossScene) {
                captureTicks.assign(std::begin(kBossCaptureTicks), std::end(kBossCaptureTicks));
            }
            const float omega = LoopStepAngle();
            int choiceTicks = 0;
            bool choiceCaptured = skillsScene || bossScene;
            std::vector<int> warnedKinds;
            bool chestTaken = false;
            bool bannerCaptured = false;
            const int lastTick = *std::max_element(captureTicks.begin(), captureTicks.end());
            for (int tick = 1; tick <= lastTick + kChoiceCaptureOffset; ++tick) {
                survivor::Input in;
                in.moveX = std::cos(static_cast<float>(tick) * omega);
                in.moveY = std::sin(static_cast<float>(tick) * omega);
                if (world.CurrentChoice().open) {
                    ++choiceTicks;
                    in.moveX = 0.0f;
                    in.moveY = 0.0f;
                    in.downPressed = choiceTicks == kChoiceDownTick;
                    in.confirmPressed = choiceTicks == kChoiceHoldTicks;
                    if (choiceTicks == kChoiceHoldTicks) {
                        choiceTicks = 0;
                    }
                } else {
                    choiceTicks = 0;
                }
                if (bossScene && tick == kBossClearTick) {
                    world.ClearRun();
                }
                // 첫 선택 화면이 열린 틱을 기억해 그 뒤 몇 틱째에 한 장 더 찍는다
                const bool wasOpen = world.CurrentChoice().open;
                world.Step(in);
                if (!choiceCaptured && !wasOpen && world.CurrentChoice().open) {
                    choiceCaptured = true;
                    captureTicks.push_back(tick + kChoiceCaptureOffset);
                }
                if (bossScene && !chestTaken && !world.Chests().empty()) {
                    chestTaken = true;
                    world.TeleportPlayer(world.Chests().front().x, world.Chests().front().y);
                }
                // 상자를 주운 뒤 선택 화면이 닫혀 알림이 보이는 첫 틱을 찍는다
                if (chestTaken && !bannerCaptured && !world.CurrentChoice().open && world.CurrentBanner().ticks > 0) {
                    bannerCaptured = true;
                    captureTicks.push_back(tick);
                }
                if (bossScene) {
                    const survivor::Player& p = world.PlayerState();
                    for (const survivor::Enemy& e : world.Enemies()) {
                        const bool onScreen = std::abs(e.x - p.x) < survivor::kVirtualWidth / 2.0f &&
                                              std::abs(e.y - p.y) < (survivor::kVirtualHeight - survivor::kHudHeight) / 2.0f;
                        if (e.scripted.warnTicks > 0 && onScreen &&
                            std::find(warnedKinds.begin(), warnedKinds.end(), e.kind) == warnedKinds.end()) {
                            warnedKinds.push_back(e.kind);
                            captureTicks.push_back(tick + kWarnCaptureOffset);
                        }
                    }
                }
                if (std::find(captureTicks.begin(), captureTicks.end(), tick) == captureTicks.end()) {
                    continue;
                }
                shot.Render(world, art);
                int enemies = 0;
                for (const survivor::Enemy& e : world.Enemies()) {
                    (void)e;
                    ++enemies;
                }
                char label[64];
                std::snprintf(label, sizeof(label), "t%d lv%d e%d hb%d", tick, world.PlayerState().level, enemies,
                              static_cast<int>(world.Hitboxes().size()));
                shot.Take(label);
            }
        }
        if (!world.RuntimeErrors().empty()) {
            std::fprintf(stderr, "런타임 오류: %s\n", loom::FormatDiagnostic(world.RuntimeErrors().front()).c_str());
            code = 1;
        }
        if (!sheet.Export(outPath)) {
            std::fprintf(stderr, "PNG 저장 실패: %s\n", outPath);
            code = 1;
        } else {
            std::printf("저장: %s\n", outPath);
        }
    }
    UnloadRenderTexture(screen);
    art.Unload();
    framework::UnloadDebugFont();
    CloseWindow();
    return code;
}
