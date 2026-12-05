#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "Framework/Input.h"
#include "raylib.h"

namespace framework {

struct AppConfig {
    std::string title = "Loom Game";
    // 저장 폴더 이름(Framework/Storage.h). 비우면 저장하지 않는다
    std::string storageId;
    int virtualWidth = 320;
    int virtualHeight = 180;
    int initialScale = 3;
    int tickRate = 60;
    bool integerScaling = true;
    bool enableTouchOverlay = false;
    Color letterboxColor = {12, 12, 16, 255};
};

class Canvas;

// 게임 앱이 프레임워크 루프에 연결하는 수명주기 콜백
struct AppHooks {
    // 저장 파일을 다 불러온 뒤(IsStorageReady) 첫 프레임에서 한 번 부른다. 여기서 저장 파일을 읽어도 된다
    std::function<void()> onInit;
    std::function<void(const InputState&)> onTick;
    std::function<void(int virtualWidth, int virtualHeight)> onRender;
    std::function<void(Canvas&)> onOverlayRender;
    std::function<bool()> shouldBlockMouse;
    std::function<bool()> shouldBlockKeyboard;
    std::function<void()> onShutdown;
};

// 고정 저해상도 RenderTexture2D 에 그리고 정수 스케일링/레터박스로 창에 출력한다
class Canvas {
public:
    Canvas(int width, int height);
    ~Canvas();

    Canvas(const Canvas&) = delete;
    Canvas& operator=(const Canvas&) = delete;

    void Begin();
    void End();
    void Present(Color letterboxColor, bool integerScaling) const;
// 가상 해상도 화면 좌표를 실제 창 좌표에서 역변환해 마우스 조준 등에 사용한다
    Vector2 ScreenToCanvas(Vector2 screenPos, bool integerScaling = true) const;

    void SetRightReserved(int px) { rightReserved_ = px > 0 ? px : 0; }
    int RightReserved() const { return rightReserved_; }
    int Width() const { return width_; }
    int Height() const { return height_; }

private:
    Rectangle ComputeDestRect(int screenW, int screenH, bool integerScaling) const;

    int width_;
    int height_;
    int rightReserved_ = 0;
    RenderTexture2D target_{};
};

// 키보드·마우스(터치 오버레이 포함)는 디버그 UI 가 잡고 있을 때 따로 끌 수 있다. 게임패드는 항상 읽는다
InputState PollInput(bool touchOverlay, bool readKeyboard = true, bool readMouse = true);
void DrawTouchOverlay(int screenW, int screenH);
std::optional<std::vector<uint8_t>> LoadAssetBytes(const char* path);
int RunApp(const AppConfig& config, AppHooks hooks);

}  // namespace framework
