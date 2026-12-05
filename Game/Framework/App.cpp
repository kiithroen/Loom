#include "Framework/App.h"

#include <algorithm>
#include <cmath>
#include <memory>

#include "Framework/FixedLoop.h"
#include "Framework/Storage.h"
#include "Loom/Assert.h"

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#include <emscripten/html5.h>
#endif

namespace framework {
namespace {

struct TouchLayout {
    Rectangle dpadUp;
    Rectangle dpadDown;
    Rectangle dpadLeft;
    Rectangle dpadRight;
    Rectangle action;
    Rectangle secondary;
    Rectangle roll;
    Rectangle skill;
};

TouchLayout ComputeTouchLayout(int screenW, int screenH) {
    float unit = std::clamp(static_cast<float>(std::min(screenW, screenH)) * 0.11f, 36.0f, 64.0f);
    float pad = unit * 0.45f;
    float cx = pad + unit * 1.5f;
    float cy = static_cast<float>(screenH) - pad - unit * 1.5f;
    float rightX = static_cast<float>(screenW) - pad - unit * 1.1f;
    float rightY = static_cast<float>(screenH) - pad - unit * 1.1f;

    return {
        {cx - unit * 0.5f, cy - unit * 1.5f, unit, unit},
        {cx - unit * 0.5f, cy + unit * 0.5f, unit, unit},
        {cx - unit * 1.5f, cy - unit * 0.5f, unit, unit},
        {cx + unit * 0.5f, cy - unit * 0.5f, unit, unit},
        {rightX, rightY, unit * 1.1f, unit * 1.1f},
        {rightX - unit * 1.35f, rightY - unit * 0.35f, unit * 1.0f, unit * 1.0f},
        {rightX - unit * 0.15f, rightY - unit * 1.35f, unit * 1.0f, unit * 1.0f},
        {rightX - unit * 1.35f, rightY - unit * 1.55f, unit * 1.0f, unit * 1.0f},
    };
}

bool AnyPointerInRect(Rectangle rect) {
    int count = GetTouchPointCount();
    for (int i = 0; i < count; i++) {
        if (CheckCollisionPointRec(GetTouchPosition(i), rect)) {
            return true;
        }
    }
    if (IsMouseButtonDown(MOUSE_BUTTON_LEFT) && CheckCollisionPointRec(GetMousePosition(), rect)) {
        return true;
    }
    return false;
}

void LoomAssertToRaylib(const char* expr, const char* message, const char* file, int line) {
    TraceLog(LOG_FATAL, "Loom assert failed (%s:%d): %s — %s", file, line, expr, message);
}

// 웹(Emscripten)과 데스크톱 모두에서 동일한 프레임/틱 루프를 공유하기 위한 런타임 상태
struct AppState {
    AppConfig config;
    AppHooks hooks;
    Canvas canvas;
    FixedLoop loop;
    InputState pendingInput{};
    uint32_t prevTouchDown = 0;
    bool started = false;
    bool touchOverlayActive = false;

    AppState(const AppConfig& cfg, AppHooks h)
        : config(cfg),
          hooks(std::move(h)),
          canvas(cfg.virtualWidth, cfg.virtualHeight),
          loop(cfg.tickRate),
          touchOverlayActive(cfg.touchOverlay == TouchOverlay::On) {}

    // 저장 파일을 불러오는 동안(웹 IndexedDB)은 레터박스 색만 칠하고, 끝난 첫 프레임에 onInit 을 부른다
    bool EnsureStarted() {
        if (started) {
            return true;
        }
        if (!IsStorageReady()) {
            BeginDrawing();
            ClearBackground(config.letterboxColor);
            EndDrawing();
            return false;
        }
        started = true;
        if (hooks.onInit) {
            hooks.onInit();
        }
        loop.Reset();
        return true;
    }

    void Frame() {
        if (!EnsureStarted()) {
            return;
        }
        if (!touchOverlayActive && config.touchOverlay == TouchOverlay::OnFirstTouch && GetTouchPointCount() > 0) {
            touchOverlayActive = true;
        }
        const bool blockKeyboard = hooks.shouldBlockKeyboard && hooks.shouldBlockKeyboard();
        const bool blockMouse = hooks.shouldBlockMouse && hooks.shouldBlockMouse();
        InputState frame = PollInput(touchOverlayActive, !blockKeyboard, !blockMouse);
        if (touchOverlayActive) {
            uint32_t touchDown =
                frame.down & (Mask(Button::Action) | Mask(Button::Secondary) | Mask(Button::Roll) | Mask(Button::Skill));
            // 터치 엣지는 이전 프레임과 비교해 보완한다
            frame.pressed |= (touchDown & ~prevTouchDown);
            frame.released |= (~touchDown & prevTouchDown);
            prevTouchDown = touchDown;
        }
        pendingInput.Accumulate(frame);

        loop.Advance(GetFrameTime(), [&]() {
            if (hooks.onTick) {
                hooks.onTick(pendingInput);
            }
            pendingInput.ConsumeEdges();
        });

        canvas.Begin();
        if (hooks.onRender) {
            hooks.onRender(canvas.Width(), canvas.Height());
        }
        canvas.End();

        BeginDrawing();
        canvas.Present(config.letterboxColor, config.integerScaling);
        if (touchOverlayActive) {
            DrawTouchOverlay(GetScreenWidth(), GetScreenHeight());
        }
        if (hooks.onOverlayRender) {
            hooks.onOverlayRender(canvas);
        }
        EndDrawing();
    }
};

#ifdef __EMSCRIPTEN__
void EmscriptenFrame(void* arg) {
    static_cast<AppState*>(arg)->Frame();
}

// 탭이 숨으면 브라우저가 requestAnimationFrame 을 멈춰 프레임이 돌지 않는다. 숨는 순간 게임에 알려 일시정지시킨다
EM_BOOL OnVisibilityChange(int, const EmscriptenVisibilityChangeEvent* event, void* user) {
    auto* state = static_cast<AppState*>(user);
    if (event->hidden && state->started && state->hooks.onSuspend) {
        state->hooks.onSuspend();
    }
    return EM_FALSE;
}
#endif

}  // namespace

Canvas::Canvas(int width, int height) : width_(width), height_(height) {
    target_ = LoadRenderTexture(width_, height_);
    SetTextureFilter(target_.texture, TEXTURE_FILTER_POINT);
}

Canvas::~Canvas() { UnloadRenderTexture(target_); }

void Canvas::Begin() { BeginTextureMode(target_); }

void Canvas::End() { EndTextureMode(); }

Rectangle Canvas::ComputeDestRect(int screenW, int screenH, bool integerScaling) const {
    float sw = static_cast<float>(screenW);
    float sh = static_cast<float>(screenH);
    float vw = static_cast<float>(width_);
    float vh = static_cast<float>(height_);

    float scale = std::min(sw / vw, sh / vh);
    if (integerScaling && scale >= 1.0f) {
        scale = std::floor(scale);
    }
    float dw = vw * scale;
    float dh = vh * scale;
    return {(sw - dw) * 0.5f, (sh - dh) * 0.5f, dw, dh};
}

void Canvas::Present(Color letterboxColor, bool integerScaling) const {
    ClearBackground(letterboxColor);
    Rectangle src = {0.0f, 0.0f, static_cast<float>(width_), -static_cast<float>(height_)};
    const int availW = std::max(1, GetScreenWidth() - rightReserved_);
    Rectangle dst = ComputeDestRect(availW, GetScreenHeight(), integerScaling);
    DrawTexturePro(target_.texture, src, dst, {0.0f, 0.0f}, 0.0f, WHITE);
}

Vector2 Canvas::ScreenToCanvas(Vector2 screenPos, bool integerScaling) const {
    const int availW = std::max(1, GetScreenWidth() - rightReserved_);
    Rectangle dst = ComputeDestRect(availW, GetScreenHeight(), integerScaling);
    if (dst.width <= 0.0f || dst.height <= 0.0f) {
        return {0.0f, 0.0f};
    }
    return {
        (screenPos.x - dst.x) * static_cast<float>(width_) / dst.width,
        (screenPos.y - dst.y) * static_cast<float>(height_) / dst.height,
    };
}

InputState PollInput(bool touchOverlay, bool readKeyboard, bool readMouse) {
    InputState state{};
    if (readKeyboard) {
        if (IsKeyDown(KEY_A) || IsKeyDown(KEY_LEFT)) state.moveX -= 1.0f;
        if (IsKeyDown(KEY_D) || IsKeyDown(KEY_RIGHT)) state.moveX += 1.0f;
        if (IsKeyDown(KEY_W) || IsKeyDown(KEY_UP)) state.moveY -= 1.0f;
        if (IsKeyDown(KEY_S) || IsKeyDown(KEY_DOWN)) state.moveY += 1.0f;
    }

    auto readKey = [&](Button b, KeyboardKey k1, KeyboardKey k2 = KEY_NULL) {
        if (!readKeyboard) {
            return;
        }
        uint32_t m = Mask(b);
        if (IsKeyDown(k1) || (k2 != KEY_NULL && IsKeyDown(k2))) state.down |= m;
        if (IsKeyPressed(k1) || (k2 != KEY_NULL && IsKeyPressed(k2))) state.pressed |= m;
        if (IsKeyReleased(k1) || (k2 != KEY_NULL && IsKeyReleased(k2))) state.released |= m;
    };

    readKey(Button::Action, KEY_SPACE, KEY_Z);
    readKey(Button::Secondary, KEY_X);
    readKey(Button::Roll, KEY_LEFT_SHIFT, KEY_C);
    readKey(Button::Roll, KEY_LEFT_CONTROL);
    if (!touchOverlay && readMouse) {
        auto readMouseButton = [&](Button b, MouseButton mb) {
            uint32_t m = Mask(b);
            if (IsMouseButtonDown(mb)) state.down |= m;
            if (IsMouseButtonPressed(mb)) state.pressed |= m;
            if (IsMouseButtonReleased(mb)) state.released |= m;
        };
        readMouseButton(Button::Action, MOUSE_BUTTON_LEFT);
        readMouseButton(Button::Secondary, MOUSE_BUTTON_RIGHT);
    }
    readKey(Button::Skill, KEY_E, KEY_V);
    readKey(Button::Reset, KEY_R);
    readKey(Button::Reload, KEY_F5);
    readKey(Button::Pause, KEY_P, KEY_ESCAPE);
    readKey(Button::Debug, KEY_F3);
    readKey(Button::Mute, KEY_M);

    if (IsGamepadAvailable(0)) {
        float gx = GetGamepadAxisMovement(0, GAMEPAD_AXIS_LEFT_X);
        float gy = GetGamepadAxisMovement(0, GAMEPAD_AXIS_LEFT_Y);
        if (std::abs(gx) > 0.25f) state.moveX += gx;
        if (std::abs(gy) > 0.25f) state.moveY += gy;
        if (IsGamepadButtonDown(0, GAMEPAD_BUTTON_LEFT_FACE_LEFT)) state.moveX -= 1.0f;
        if (IsGamepadButtonDown(0, GAMEPAD_BUTTON_LEFT_FACE_RIGHT)) state.moveX += 1.0f;
        if (IsGamepadButtonDown(0, GAMEPAD_BUTTON_LEFT_FACE_UP)) state.moveY -= 1.0f;
        if (IsGamepadButtonDown(0, GAMEPAD_BUTTON_LEFT_FACE_DOWN)) state.moveY += 1.0f;

        auto readPad = [&](Button b, GamepadButton gb) {
            uint32_t m = Mask(b);
            if (IsGamepadButtonDown(0, gb)) state.down |= m;
            if (IsGamepadButtonPressed(0, gb)) state.pressed |= m;
            if (IsGamepadButtonReleased(0, gb)) state.released |= m;
        };
        readPad(Button::Action, GAMEPAD_BUTTON_RIGHT_FACE_DOWN);
        readPad(Button::Secondary, GAMEPAD_BUTTON_RIGHT_FACE_RIGHT);
        readPad(Button::Roll, GAMEPAD_BUTTON_RIGHT_FACE_LEFT);
        readPad(Button::Skill, GAMEPAD_BUTTON_RIGHT_FACE_UP);
        readPad(Button::Pause, GAMEPAD_BUTTON_MIDDLE_RIGHT);
    }

    if (touchOverlay && readMouse) {
        TouchLayout layout = ComputeTouchLayout(GetScreenWidth(), GetScreenHeight());
        if (AnyPointerInRect(layout.dpadLeft)) state.moveX -= 1.0f;
        if (AnyPointerInRect(layout.dpadRight)) state.moveX += 1.0f;
        if (AnyPointerInRect(layout.dpadUp)) state.moveY -= 1.0f;
        if (AnyPointerInRect(layout.dpadDown)) state.moveY += 1.0f;
        if (AnyPointerInRect(layout.action)) state.down |= Mask(Button::Action);
        if (AnyPointerInRect(layout.secondary)) state.down |= Mask(Button::Secondary);
        if (AnyPointerInRect(layout.roll)) state.down |= Mask(Button::Roll);
        if (AnyPointerInRect(layout.skill)) state.down |= Mask(Button::Skill);
    }

    state.moveX = std::clamp(state.moveX, -1.0f, 1.0f);
    state.moveY = std::clamp(state.moveY, -1.0f, 1.0f);
    return state;
}

void DrawTouchOverlay(int screenW, int screenH) {
    TouchLayout layout = ComputeTouchLayout(screenW, screenH);
    Color fill{255, 255, 255, 40};
    Color border{255, 255, 255, 110};
    auto drawBtn = [&](Rectangle r, const char* label) {
        DrawRectangleRec(r, fill);
        DrawRectangleLinesEx(r, 2.0f, border);
        DrawText(label, static_cast<int>(r.x + r.width * 0.35f), static_cast<int>(r.y + r.height * 0.3f), 16,
                 WHITE);
    };
    drawBtn(layout.dpadUp, "^");
    drawBtn(layout.dpadDown, "v");
    drawBtn(layout.dpadLeft, "<");
    drawBtn(layout.dpadRight, ">");
    drawBtn(layout.action, "A");
    drawBtn(layout.secondary, "B");
    drawBtn(layout.roll, "C");
    drawBtn(layout.skill, "S");
}

std::optional<std::vector<uint8_t>> LoadAssetBytes(const char* path) {
    int size = 0;
    std::unique_ptr<unsigned char, decltype(&UnloadFileData)> data(LoadFileData(path, &size), &UnloadFileData);
    if (!data || size < 0) {
        return std::nullopt;
    }
    return std::vector<uint8_t>(data.get(), data.get() + size);
}

int RunApp(const AppConfig& config, AppHooks hooks) {
    loom::SetAssertHandler(LoomAssertToRaylib);
#if defined(__ANDROID__)
    InitWindow(0, 0, config.title.c_str());
#else
    SetConfigFlags(FLAG_WINDOW_RESIZABLE);
    InitWindow(config.virtualWidth * config.initialScale, config.virtualHeight * config.initialScale,
               config.title.c_str());
#endif
    SetExitKey(KEY_NULL);  // ESC 는 Pause 다. raylib 기본값이면 ESC 가 창을 닫는다
    InitAudioDevice();
#ifndef __EMSCRIPTEN__
    SetTargetFPS(config.tickRate);
#endif

    InitStorage(config.storageId);
    {
        AppState state(config, std::move(hooks));
#ifdef __EMSCRIPTEN__
        emscripten_set_visibilitychange_callback(&state, EM_FALSE, OnVisibilityChange);
        emscripten_set_main_loop_arg(EmscriptenFrame, &state, 0, 1);
#else
        while (!WindowShouldClose()) {
            state.Frame();
        }
#endif
        if (state.started && state.hooks.onShutdown) {
            state.hooks.onShutdown();
        }
    }

    CloseAudioDevice();
    CloseWindow();
    return 0;
}

}  // namespace framework
