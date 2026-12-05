// 서바이버 샘플 화면 확인용 캡처 도구(데스크톱 전용). 숨긴 창에서 느린 원을 그리며 걷고(레벨업 선택은 아래로 한 칸 옮겨 고른다)
// 정해진 틱의 화면을 한 장의 PNG 시트로 모은다. 사용: loom_survivor_capture <출력.png>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "Framework/AssetDir.h"
#include "Framework/FrameSheet.h"
#include "Renderer.h"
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
constexpr float kLoopSeconds = 12.0f;

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "사용: loom_survivor_capture <출력.png>\n");
        return 2;
    }
    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(FLAG_WINDOW_HIDDEN);
    InitWindow(survivor::kVirtualWidth, survivor::kVirtualHeight, "loom_survivor_capture");

    survivor::World world;
    std::string err;
    const std::filesystem::path dir = framework::DesktopAssetDir(LOOM_SURVIVOR_DIR);
    world.SetSeed(1);
    if (!world.LoadScripts(dir / "Scripts", err)) {
        std::fprintf(stderr, "리소스 로드 실패: %s\n", err.c_str());
        CloseWindow();
        return 1;
    }

    int code = 0;
    RenderTexture2D target = LoadRenderTexture(survivor::kVirtualWidth, survivor::kVirtualHeight);
    {
        framework::FrameSheet sheet(kSheetColumns, kFrameScale);
        std::vector<int> captureTicks(std::begin(kCaptureTicks), std::end(kCaptureTicks));
        const float omega = 6.2831853f / (kLoopSeconds * survivor::kTickRate);
        int choiceTicks = 0;
        bool choiceCaptured = false;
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
            // 첫 선택 화면이 열린 틱을 기억해 그 뒤 몇 틱째에 한 장 더 찍는다
            const bool wasOpen = world.CurrentChoice().open;
            world.Step(in);
            if (!choiceCaptured && !wasOpen && world.CurrentChoice().open) {
                choiceCaptured = true;
                captureTicks.push_back(tick + kChoiceCaptureOffset);
            }
            if (std::find(captureTicks.begin(), captureTicks.end(), tick) == captureTicks.end()) {
                continue;
            }
            BeginTextureMode(target);
            survivor::RenderWorld(world, {});
            EndTextureMode();
            int enemies = 0;
            for (const survivor::Enemy& e : world.Enemies()) {
                (void)e;
                ++enemies;
            }
            char label[64];
            std::snprintf(label, sizeof(label), "t%d lv%d e%d hb%d", tick, world.PlayerState().level, enemies,
                          static_cast<int>(world.Hitboxes().size()));
            sheet.Add(target, label);
        }
        if (!world.RuntimeErrors().empty()) {
            std::fprintf(stderr, "런타임 오류: %s\n", world.RuntimeErrors().front().message.c_str());
            code = 1;
        }
        if (!sheet.Export(argv[1])) {
            std::fprintf(stderr, "PNG 저장 실패: %s\n", argv[1]);
            code = 1;
        } else {
            std::printf("저장: %s\n", argv[1]);
        }
    }
    UnloadRenderTexture(target);
    CloseWindow();
    return code;
}
