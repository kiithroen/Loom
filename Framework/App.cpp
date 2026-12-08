#include "Framework/App.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <optional>
#include <span>

#include "Framework/DebugFont.h"
#include "Framework/FixedLoop.h"
#include "Framework/GraphicsBaseline.h"
#include "Framework/PostFx.h"
#include "Framework/GpuSync.h"
#include "Framework/Profiler.h"
#include "Framework/SceneShader.h"
#include "Framework/Storage.h"
#include "Loom/Assert.h"
#include "rlgl.h"

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#include <emscripten/html5.h>

// raylib 의 웹 터치 콜백은 touchend 한 번에 뗀 손가락 하나만 지우고(함께 뗀 나머지는 남는다) 그때 남은 손가락의
// 눌림 상태도 모두 끈다. 뗀 버튼이 눌린 채로 남거나 누르고 있는 버튼이 풀리지 않게, 터치 조작은 캔버스 터치 이벤트의
// touches 를 따로 읽는다.
// 좌표는 raylib 화면 좌표(캔버스 픽셀)로 바꿔 손가락 id(Touch.identifier)와 함께 [id0, x0, y0, id1, x1, y1, ...] 로 둔다
EM_JS(void, loom_touch_install, (), {
    var canvas = Module.canvas;
    var state = { points: [] };
    Module.loomTouch = state;
    if (!canvas) return;
    var update = function (e) {
        var rect = canvas.getBoundingClientRect();
        var sx = rect.width > 0 ? canvas.width / rect.width : 1;
        var sy = rect.height > 0 ? canvas.height / rect.height : 1;
        var points = [];
        for (var i = 0; i < e.touches.length; ++i) {
            var t = e.touches[i];
            points.push(t.identifier, (t.clientX - rect.left) * sx, (t.clientY - rect.top) * sy);
        }
        state.points = points;
    };
    ['touchstart', 'touchmove', 'touchend', 'touchcancel'].forEach(function (type) {
        canvas.addEventListener(type, update, { passive: true });
    });
    var clear = function () { state.points = []; };
    window.addEventListener('blur', clear);
    document.addEventListener('visibilitychange', function () {
        if (document.hidden) clear();
    });
});

EM_JS(int, loom_touch_count, (), { return Module.loomTouch ? (Module.loomTouch.points.length / 3) | 0 : 0; });

EM_JS(float, loom_touch_value, (int index), {
    var points = Module.loomTouch ? Module.loomTouch.points : [];
    return index < points.length ? points[index] : 0;
});

EM_JS(int, loom_touch_id, (int index), {
    var points = Module.loomTouch ? Module.loomTouch.points : [];
    return index < points.length ? (points[index] | 0) : 0;
});

// raylib 웹은 캔버스 버퍼를 CSS 픽셀 크기로 잡아 devicePixelRatio 가 정수가 아니면 브라우저가 비정수 배로 늘린다.
// 그래서 창 크기 조절은 raylib(FLAG_WINDOW_RESIZABLE) 대신 SyncWebCanvas 가 하고, 버퍼를 기기 픽셀 크기로 잡는다.
// 정확한 기기 픽셀 크기는 ResizeObserver 의 device-pixel-content-box 로 받고, 모르는 브라우저는 CSS 크기 x devicePixelRatio 로 셈한다
EM_JS(void, loom_canvas_install, (), {
    var canvas = Module.canvas;
    var state = { deviceW: 0, deviceH: 0, cssW: 0, cssH: 0, dpr: 0 };
    Module.loomCanvas = state;
    if (!canvas || typeof ResizeObserver === 'undefined') return;
    try {
        new ResizeObserver(function (entries) {
            var entry = entries[entries.length - 1];
            var box = entry.devicePixelContentBoxSize && entry.devicePixelContentBoxSize[0];
            if (!box) return;
            state.deviceW = Math.round(box.inlineSize);
            state.deviceH = Math.round(box.blockSize);
            state.cssW = canvas.clientWidth;
            state.cssH = canvas.clientHeight;
            state.dpr = window.devicePixelRatio || 1;
        }).observe(canvas, { box: 'device-pixel-content-box' });
    } catch (e) {
        // device-pixel-content-box 를 모르는 브라우저는 관찰하지 않고 계산값만 쓴다
    }
});

// 캔버스 표시 크기(CSS)를 창 안쪽 크기로 맞추고, 버퍼가 될 기기 픽셀 크기를 (너비 << 16) | 높이 로 돌려준다.
// 관찰값은 지금 표시 크기·배율에서 잰 것이고 계산값과 2px 안으로 가까울 때만 반올림 보정으로 쓴다(기기 에뮬레이션처럼
// 둘이 어긋나는 환경이 있다). 크기가 막 바뀐 프레임은 계산값을 쓰고 관찰이 오면 다음 프레임에 고친다
EM_JS(int, loom_canvas_sync, (), {
    var canvas = Module.canvas;
    var state = Module.loomCanvas;
    if (!canvas || !state) return 0;
    var cssW = Math.max(1, window.innerWidth | 0);
    var cssH = Math.max(1, window.innerHeight | 0);
    if (canvas.style.width !== cssW + 'px') canvas.style.width = cssW + 'px';
    if (canvas.style.height !== cssH + 'px') canvas.style.height = cssH + 'px';
    var dpr = window.devicePixelRatio || 1;
    var w = Math.round(cssW * dpr);
    var h = Math.round(cssH * dpr);
    if (state.deviceW > 0 && state.cssW === cssW && state.cssH === cssH && state.dpr === dpr &&
        Math.abs(state.deviceW - w) <= 2 && Math.abs(state.deviceH - h) <= 2) {
        w = state.deviceW;
        h = state.deviceH;
    }
    w = Math.min(Math.max(w, 1), 32767);
    h = Math.min(Math.max(h, 1), 65535);
    return (w << 16) | h;
});

EM_JS(float, loom_device_pixel_ratio, (), { return window.devicePixelRatio || 1; });

// 그래픽 기준에 못 미친 까닭을 캔버스 위에 HTML 로 띄운다. WebGL 컨텍스트를 못 만들어도 보인다
EM_JS_DEPS(loom_graphics_notice, "$UTF8ToString");
EM_JS(void, loom_show_graphics_notice, (const char* reason, const char* requirement), {
    var box = document.createElement('div');
    box.id = 'graphics-notice';
    box.style.cssText = 'position:fixed;inset:0;display:flex;flex-direction:column;align-items:center;' +
        'justify-content:center;gap:8px;padding:16px;background:#0c0c10;color:#d8d8e0;' +
        'font:16px/1.5 monospace;text-align:center;';
    var lines = ['Unsupported graphics', UTF8ToString(reason), 'Requires ' + UTF8ToString(requirement),
                 'Try a recent version of Chrome, Edge, Firefox or Safari.'];
    lines.forEach(function (text) {
        var line = document.createElement('div');
        line.textContent = text;
        box.appendChild(line);
    });
    document.body.appendChild(box);
    var hint = document.getElementById('rotate-hint');
    if (hint) hint.style.display = 'none';
});
#endif
#ifdef __ANDROID__
#include "Framework/AndroidGlue.h"
#endif

namespace framework {
namespace {

bool g_touchOverlayActive = false;
struct AppState;
// 공통 옵션 API(CurrentOptions·SetOptions)가 닿는 실행 중인 앱. RunApp 안에서만 비어 있지 않다
AppState* g_app = nullptr;

// 화면 픽셀이 논리 픽셀(웹 CSS 픽셀, 안드로이드 dp)의 몇 배인지. 손가락 크기에 맞출 UI(터치 버튼)의 픽셀 크기에 곱한다
float DisplayScale() {
#if defined(__EMSCRIPTEN__)
    return loom_device_pixel_ratio();
#elif defined(__ANDROID__)
    android_app* app = GetAndroidApp();
    const int32_t density = (app != nullptr && app->config != nullptr) ? AConfiguration_getDensity(app->config) : 0;
    if (density <= 0 || density >= ACONFIGURATION_DENSITY_ANY) {
        return 1.0f;
    }
    return static_cast<float>(density) / static_cast<float>(ACONFIGURATION_DENSITY_MEDIUM);
#else
    return 1.0f;
#endif
}

// 지금 화면에 닿아 있는 터치 점의 수와 위치(창 좌표), 손가락 id. 웹은 raylib 대신 loom_touch_install 의 추적을 읽는다
int TouchPointCount() {
#ifdef __EMSCRIPTEN__
    return loom_touch_count();
#else
    return GetTouchPointCount();
#endif
}

Vector2 TouchPointPosition(int index) {
#ifdef __EMSCRIPTEN__
    return {loom_touch_value(index * 3 + 1), loom_touch_value(index * 3 + 2)};
#else
    return GetTouchPosition(index);
#endif
}

int TouchPointId(int index) {
#ifdef __EMSCRIPTEN__
    return loom_touch_id(index * 3);
#else
    return GetTouchPointId(index);
#endif
}

// 한 프레임에 닿아 있는 터치 점들(플랫폼 순서)
struct TouchFrame {
    std::array<TouchPoint, TouchStick::kMaxPoints> points{};
    int count = 0;

    std::span<const TouchPoint> View() const { return std::span<const TouchPoint>(points.data(), static_cast<size_t>(count)); }
};

// 데스크톱은 터치 점이 없을 때 눌린 마우스 왼쪽 버튼을 터치 점 하나로 본다. 웹·안드로이드는 마우스를 보지 않는다. raylib 이
// 터치를 마우스 왼쪽 버튼으로도 흉내 내는데, 웹은 touchcancel 때 풀지 않아 눌린 채로 남는다
TouchFrame ReadTouchFrame() {
    TouchFrame frame;
    frame.count = std::min(TouchPointCount(), TouchStick::kMaxPoints);
    for (int i = 0; i < frame.count; ++i) {
        const Vector2 pos = TouchPointPosition(i);
        frame.points[static_cast<size_t>(i)] = {TouchPointId(i), {pos.x, pos.y}};
    }
#if !defined(__EMSCRIPTEN__) && !defined(__ANDROID__)
    // 마우스로 흉내 낸 터치 점의 id. 플랫폼 터치 id 는 0 이상이다
    constexpr int kMousePointerId = -1;
    if (frame.count == 0 && IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
        const Vector2 pos = GetMousePosition();
        frame.points[0] = {kMousePointerId, {pos.x, pos.y}};
        frame.count = 1;
    }
#endif
    return frame;
}

// round 면 둥근 버튼(TouchButtonContains), 아니면 네모 안을 본다. skipId 가 있으면 그 손가락은 보지 않는다(이동 스틱이 잡은 손가락)
bool AnyPointerOnButton(std::span<const TouchPoint> points, Rectangle button, bool round, std::optional<int> skipId) {
    for (const TouchPoint& p : points) {
        if (skipId && p.id == *skipId) {
            continue;
        }
        const Vector2 at{p.pos.x, p.pos.y};
        if (round ? TouchButtonContains(button, at) : CheckCollisionPointRec(at, button)) {
            return true;
        }
    }
    return false;
}

#ifdef __EMSCRIPTEN__
// 캔버스 버퍼를 기기 픽셀 크기로 맞춘다. SetWindowSize 는 GLFW 를 거쳐 raylib 의 화면 크기와 마우스 좌표 배율도 바꾼다
// 버퍼 크기를 바꿨으면 true 다. 크기를 바꾸면 버퍼 내용이 지워진다
bool SyncWebCanvas() {
    const int packed = loom_canvas_sync();
    if (packed == 0) {
        return false;
    }
    const int w = (packed >> 16) & 0x7fff;
    const int h = packed & 0xffff;
    if (w == GetScreenWidth() && h == GetScreenHeight()) {
        return false;
    }
    SetWindowSize(w, h);
    loom_canvas_sync();  // GLFW 가 크기를 바꾸며 지운 표시 크기(style)를 되돌린다
    return true;
}
#endif

// 프로파일러를 켜고 끄는 터치 손가락 수. 키보드는 F2 다
constexpr int kProfilerTouchCount = 4;

// 프로파일러 HUD 의 조작 줄. 렌더 모드와 GPU 동기를 보여 주고, DrawProfilerOverlay 가 누를 자리(창 좌표)를 채운다
struct ProfilerControls {
    const char* renderMode = "";
    bool gpuSync = false;
    Rectangle renderRect{};
    Rectangle syncRect{};
};

// 프로파일러 HUD 를 창 왼쪽 위에 그린다: 머리줄, 조작 줄, 바쁜 시간 그래프(위쪽 끝은 틱 예산의 두 배), 구역 표, 카운터
void DrawProfilerOverlay(int tickRate, ProfilerControls& controls) {
    const Profiler& prof = Profiler::Instance();
    const float scale = DisplayScale();
    const int font = std::max(10, static_cast<int>(std::lround(10.0f * scale)));
    const int lineH = font + 2;
    const int pad = font / 2;
    const double budgetMs = 1000.0 / static_cast<double>(tickRate > 0 ? tickRate : 60);
    const std::vector<Profiler::ZoneStat> zones = prof.Zones();
    const std::vector<Profiler::CounterStat> counters = prof.Counters();
    const int colName = pad;
    const int colAvg = pad + font * 14;
    const int colSelf = colAvg + font * 4;
    const int colMax = colSelf + font * 4;
    const int colCalls = colMax + font * 4;
    const int width = colCalls + font * 3 + pad;
    const int graphH = font * 4;
    const int rows = 3 + static_cast<int>(zones.size()) + static_cast<int>(counters.size());
    const int height = pad * 3 + rows * lineH + graphH;
    DrawRectangle(0, 0, width, height, Color{0, 0, 0, 190});

    const Color text{230, 230, 240, 255};
    const Color dim{150, 150, 165, 255};
    const Color warn{255, 120, 90, 255};
    int y = pad;
    const double busy = prof.AvgBusyMs();
    const double interval = prof.AvgIntervalMs();
    const std::string head = TextFormat("busy %.2f / %.1f ms   frame %.2f ms (%.0f fps)", busy, budgetMs, interval,
                                        interval > 0.0 ? 1000.0 / interval : 0.0);
    DrawText(head.c_str(), colName, y, font, busy > budgetMs ? warn : text);
    y += lineH;

    // 조작 줄: 글자 자리를 누르면(터치·마우스) 바꾼다. 키보드는 F4·F8 이다
    const Color control{255, 220, 90, 255};
    const std::string renderLabel = TextFormat("F4 render %s", controls.renderMode);
    const std::string syncLabel = TextFormat("F8 gpu sync %s", controls.gpuSync ? "on" : "off");
    const int syncX = colName + MeasureText(renderLabel.c_str(), font) + font * 2;
    DrawText(renderLabel.c_str(), colName, y, font, control);
    DrawText(syncLabel.c_str(), syncX, y, font, control);
    controls.renderRect = {0.0f, static_cast<float>(y - pad / 2), static_cast<float>(syncX - font),
                           static_cast<float>(lineH + pad)};
    controls.syncRect = {static_cast<float>(syncX - font), static_cast<float>(y - pad / 2),
                         static_cast<float>(MeasureText(syncLabel.c_str(), font) + font * 2), static_cast<float>(lineH + pad)};
    y += lineH;

    // 최근 프레임의 바쁜 시간 막대. 창이 낮아 표가 잘려도 보이도록 머리줄 바로 아래에 둔다.
    // 오른쪽이 가장 최근이고 가운데 선이 틱 예산이다
    const int frames = prof.RecordedFrames();
    const int graphW = width - pad * 2;
    const float barW = static_cast<float>(graphW) / static_cast<float>(Profiler::kHistory);
    DrawRectangle(pad, y, graphW, graphH, Color{30, 30, 40, 220});
    for (int ago = 0; ago < frames; ++ago) {
        const double ms = prof.BusyMs(ago);
        const float h =
            static_cast<float>(std::clamp(ms / (budgetMs * 2.0), 0.0, 1.0)) * static_cast<float>(graphH);
        const float x = static_cast<float>(pad + graphW) - barW * static_cast<float>(ago + 1);
        DrawRectangleRec({x, static_cast<float>(y + graphH) - h, std::max(1.0f, barW), h},
                         ms > budgetMs ? warn : Color{120, 200, 140, 255});
    }
    DrawLine(pad, y + graphH / 2, pad + graphW, y + graphH / 2, Color{255, 220, 90, 160});
    y += graphH + pad;
    DrawText("zone", colName, y, font, dim);
    DrawText("avg", colAvg, y, font, dim);
    DrawText("self", colSelf, y, font, dim);
    DrawText("max", colMax, y, font, dim);
    DrawText("calls", colCalls, y, font, dim);
    y += lineH;
    for (const Profiler::ZoneStat& z : zones) {
        const Color c = z.idle ? dim : (z.maxMs > budgetMs ? warn : text);
        DrawText(z.name, colName + z.depth * font, y, font, c);
        DrawText(TextFormat("%.3f", z.avgMs), colAvg, y, font, c);
        DrawText(TextFormat("%.3f", z.selfAvgMs), colSelf, y, font, c);
        DrawText(TextFormat("%.3f", z.maxMs), colMax, y, font, c);
        DrawText(TextFormat("%.1f", z.avgCalls), colCalls, y, font, c);
        y += lineH;
    }
    for (const Profiler::CounterStat& cs : counters) {
        DrawText(cs.name, colName, y, font, dim);
        DrawText(TextFormat("%.1f", cs.avg), colAvg, y, font, text);
        DrawText(TextFormat("%lld", static_cast<long long>(cs.max)), colMax, y, font, text);
        y += lineH;
    }

}

void LoomAssertToRaylib(const char* expr, const char* message, const char* file, int line) {
    TraceLog(LOG_FATAL, "Loom assert failed (%s:%d): %s — %s", file, line, expr, message);
}

// 그래픽 기준 검사 결과를 로그에 남긴다(데스크톱 stdout, 안드로이드 logcat, 웹 콘솔)
void LogGraphicsProbe(const GraphicsProbe& probe, const std::string& failure) {
    const char* ext = probe.api == GraphicsApi::DesktopGl ? "-" : (probe.colorBufferFloat ? "yes" : "no");
    // WebGL 2 는 OpenGL ES 버전으로 알린다
    const char* api = probe.api == GraphicsApi::WebGl ? "WebGL 2, OpenGL ES" : GraphicsApiName(probe.api);
    TraceLog(failure.empty() ? LOG_INFO : LOG_ERROR, "GRAPHICS: %s %d.%d, EXT_color_buffer_float %s, RGBA16F target %s%s%s",
             api, probe.major, probe.minor, ext, probe.halfFloatTarget ? "yes" : "no", failure.empty() ? "" : ": ",
             failure.c_str());
}

// 그래픽 기준에 못 미치면 게임을 띄우지 않고 까닭을 화면 가운데에 띄운다. 웹은 HTML 로 띄우고 바로 돌아온다.
// 데스크톱·안드로이드는 창을 닫거나 ESC·뒤로 가기를 누를 때까지 그린다. 글자는 raylib 기본 글꼴(ASCII)이다
void RunGraphicsNotice(const AppConfig& config, GraphicsApi api, const std::string& reason) {
    const std::string requirement = GraphicsRequirement(api);
#ifdef __EMSCRIPTEN__
    (void)config;
    loom_show_graphics_notice(reason.c_str(), requirement.c_str());
#else
    const std::string lines[] = {"Unsupported graphics", reason, "Requires " + requirement};
    const Color color = {216, 216, 224, 255};
    while (!WindowShouldClose()) {
        if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_BACK)) {
            break;
        }
        const int screenW = GetScreenWidth();
        const int screenH = GetScreenHeight();
        // 가장 긴 줄이 화면 폭의 90% 안에 들 때까지 글자를 줄인다
        int size = std::max(20, std::min(screenW, screenH) / 20);
        auto widest = [&]() {
            int w = 0;
            for (const std::string& line : lines) {
                w = std::max(w, MeasureText(line.c_str(), size));
            }
            return w;
        };
        while (size > 10 && widest() > screenW * 9 / 10) {
            --size;
        }
        const int gap = size / 2;
        int y = (screenH - (3 * size + 2 * gap)) / 2;
        BeginDrawing();
        ClearBackground(config.letterboxColor);
        for (const std::string& line : lines) {
            DrawText(line.c_str(), (screenW - MeasureText(line.c_str(), size)) / 2, y, size, color);
            y += size + gap;
        }
        EndDrawing();
    }
#endif
}

// TouchOverlay::Auto 를 이 플랫폼의 기본값으로 바꾼 설정
AppConfig ResolvePlatformDefaults(AppConfig cfg) {
    if (cfg.touchOverlay == TouchOverlay::Auto) {
#if defined(__ANDROID__)
        cfg.touchOverlay = TouchOverlay::On;
#elif defined(__EMSCRIPTEN__)
        cfg.touchOverlay = TouchOverlay::OnFirstTouch;
#else
        cfg.touchOverlay = TouchOverlay::Off;
#endif
    }
    return cfg;
}

// 웹(Emscripten)과 데스크톱 모두에서 동일한 프레임/틱 루프를 공유하기 위한 런타임 상태
// 프로파일러에서 바꾸는 렌더 모드. HDR 게임은 HDR+블룸 → HDR(블룸 끔) → LDR(RGBA8 캔버스, 표준 셰이더·후처리 없음)을
// 돌며 비용을 견준다. LDR 은 성능 비교용이라 화면이 HDR 과 다를 수 있다(발광 텍셀이 조금 비치고 반투명 덮개가 짙다).
// CRT 를 켠 LDR 게임은 CRT ↔ LDR(CRT 끔)을 오간다
enum class RenderMode { Bloom, NoBloom, Ldr, Crt };

const char* RenderModeName(RenderMode mode) {
    switch (mode) {
    case RenderMode::Bloom: return "HDR+bloom";
    case RenderMode::NoBloom: return "HDR";
    case RenderMode::Ldr: return "LDR";
    case RenderMode::Crt: return "CRT";
    }
    return "";
}

struct AppState {
    AppConfig config;
    AppHooks hooks;
    std::unique_ptr<Canvas> canvas;
    RenderMode renderMode = RenderMode::Ldr;
    bool gpuSync = false;
    ProfilerControls profilerControls;
    FixedLoop loop;
    InputState pendingInput{};
    uint32_t prevTouchDown = 0;
    int prevTouchCount = 0;
    TouchStick touchStick;
    TouchTaps touchTaps;
    bool started = false;
    bool touchOverlayActive = false;
    bool prevTouchOverlayActive = false;
    bool prevProfEnabled = false;
    bool canvasDrawn = false;  // 캔버스에 게임 화면을 한 번이라도 그렸는지
    const ColorLut* colorLut = nullptr;  // 렌더 모드를 바꿔 새로 만드는 캔버스에도 이어 건다(SetColorLut)
    OptionsText optionsText;   // 저장 파일 내용. 공통 키만 바꿔 쓰고 다른 키는 그대로 둔다
    GameOptions options;

    AppState(const AppConfig& cfg, AppHooks h)
        : config(ResolvePlatformDefaults(cfg)),
          hooks(std::move(h)),
          canvas(std::make_unique<Canvas>(cfg.virtualWidth, cfg.virtualHeight, cfg.hdr, cfg.postFx)),
          renderMode(cfg.hdr ? (cfg.postFx.bloom ? RenderMode::Bloom : RenderMode::NoBloom)
                             : (cfg.crt.enabled ? RenderMode::Crt : RenderMode::Ldr)),
          loop(cfg.tickRate),
          touchOverlayActive(config.touchOverlay == TouchOverlay::On) {
        canvas->SetCrt(cfg.crt);
        canvas->SetUiScale(cfg.uiScale);
    }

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
        LoadOptions();
        if (hooks.onInit) {
            hooks.onInit();
        }
        loop.Reset();
        return true;
    }

    // 저장 파일에서 공통 옵션을 읽어 적용한다. 파일이 없거나 저장하지 않는 게임이면 기본값이다
    void LoadOptions() {
        const std::optional<std::string> text = ReadSaveFile(kOptionsFile);
        optionsText = text ? OptionsText::Parse(*text) : OptionsText{};
        options = ReadGameOptions(optionsText);
        ApplyOptions();
    }

    void SetOptions(const GameOptions& next) {
        GameOptions clamped = next;
        clamped.volume = std::clamp(clamped.volume, 0, kVolumeSteps);
        if (clamped == options) {
            return;
        }
        options = clamped;
        ApplyOptions();
        WriteGameOptions(optionsText, options);
        if (!WriteSaveFile(kOptionsFile, optionsText.Serialize()) && IsStorageAvailable()) {
            TraceLog(LOG_WARNING, "Failed to write %s", kOptionsFile);
        }
    }

    OptionsSupport Support() const {
        OptionsSupport s;
#if !defined(__EMSCRIPTEN__) && !defined(__ANDROID__)
        s.fullscreen = true;
#endif
        s.bloom = config.hdr && config.postFx.bloom;
        s.crt = !config.hdr && config.crt.enabled;
        return s;
    }

    // 옵션을 오디오 장치·창·캔버스에 맞춘다. 같은 값을 다시 적용해도 된다. 블룸·CRT 는 게임이 켠 효과만 끄고 켠다
    void ApplyOptions() {
        if (IsAudioDeviceReady()) {
            SetMasterVolume(MasterVolumeGain(options));
        }
        TraceLog(LOG_INFO, "OPTIONS: volume %d/%d%s, fullscreen %d, integer scaling %d, bloom %d, crt %d (master volume %.2f)",
                 options.volume, kVolumeSteps, options.muted ? " muted" : "", options.fullscreen ? 1 : 0,
                 options.integerScaling ? 1 : 0, options.bloom ? 1 : 0, options.crt ? 1 : 0,
                 IsAudioDeviceReady() ? GetMasterVolume() : 0.0f);
        const OptionsSupport support = Support();
#if !defined(__EMSCRIPTEN__) && !defined(__ANDROID__)
        if (options.fullscreen != IsWindowState(FLAG_BORDERLESS_WINDOWED_MODE)) {
            ToggleBorderlessWindowed();
        }
#endif
        if (support.bloom && canvas->Hdr() && canvas->CurrentPostFx().bloom != options.bloom) {
            PostFxSettings settings = canvas->CurrentPostFx();
            settings.bloom = options.bloom;
            canvas->SetPostFx(settings);
        }
        if (support.crt && !canvas->Hdr() && canvas->CurrentCrt().enabled != options.crt) {
            CrtSettings crt = canvas->CurrentCrt();
            crt.enabled = options.crt;
            canvas->SetCrt(crt);
        }
        SyncRenderMode();
    }

    // 프로파일러 HUD 의 렌더 모드 표기를 지금 캔버스에 맞춘다
    void SyncRenderMode() {
        if (canvas->Hdr()) {
            renderMode = canvas->CurrentPostFx().bloom ? RenderMode::Bloom : RenderMode::NoBloom;
        } else {
            renderMode = canvas->CrtActive() ? RenderMode::Crt : RenderMode::Ldr;
        }
    }

    // F2 나 네 손가락 터치로 프로파일러를 켜고 끈다. 끌 때 그동안의 보고서를 로그로 남긴다(안드로이드는 logcat)
    void ToggleProfiler(int touches) {
        const bool touchToggle = touches >= kProfilerTouchCount && prevTouchCount < kProfilerTouchCount;
        if (!IsKeyPressed(KEY_F2) && !touchToggle) {
            return;
        }
        Profiler& prof = Profiler::Instance();
        if (prof.Enabled()) {
            const std::string report = prof.FormatReport();
            size_t pos = 0;
            while (pos < report.size()) {
                const size_t end = report.find('\n', pos);
                TraceLog(LOG_INFO, "%s", report.substr(pos, end - pos).c_str());
                pos = end == std::string::npos ? report.size() : end + 1;
            }
        }
        prof.SetEnabled(!prof.Enabled());
        if (!prof.Enabled()) {
            profilerControls.renderRect = {};
            profilerControls.syncRect = {};
        }
    }

    // 프로파일러가 켜져 있을 때 F4·F8 이나 HUD 조작 줄을 눌러(첫 손가락이 닿은 자리, 데스크톱은 마우스) 렌더 모드와
    // GPU 동기를 바꾼다. 조작 줄 자리는 지난 프레임의 HUD 가 채운 것이다. 마우스 클릭을 소비하면 true
    bool HandleProfilerControls(bool touchBegan) {
        if (!Profiler::Instance().Enabled()) {
            return false;
        }
        bool tapped = touchBegan;
        bool mouseTapped = false;
        Vector2 at = touchBegan ? TouchPointPosition(0) : Vector2{};
#ifndef __EMSCRIPTEN__
        if (!tapped && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
            tapped = true;
            mouseTapped = true;
            at = GetMousePosition();
        }
#endif
        bool consumedMouse = false;
        if (IsKeyPressed(KEY_F4) || (tapped && CheckCollisionPointRec(at, profilerControls.renderRect))) {
            CycleRenderMode();
            consumedMouse = mouseTapped && CheckCollisionPointRec(at, profilerControls.renderRect);
        }
        if (IsKeyPressed(KEY_F8) || (tapped && CheckCollisionPointRec(at, profilerControls.syncRect))) {
            gpuSync = !gpuSync;
            consumedMouse = consumedMouse || (mouseTapped && CheckCollisionPointRec(at, profilerControls.syncRect));
        }
        return consumedMouse;
    }

    // 다음 렌더 모드로 바꾼다. HDR 과 LDR 사이는 캔버스를 새로 만들고, 블룸만 바꿀 때는 후처리 설정만 바꾼다.
    // HDR 이 아닌 게임은 CRT 를 켰으면 CRT 만 켜고 끄며, 아니면 LDR 만 있다. 새 캔버스는 다음 프레임에 다시 그린다
    void CycleRenderMode() {
        SyncRenderMode();
        if (!config.hdr) {
            if (config.crt.enabled) {
                CrtSettings crt = canvas->CurrentCrt();
                crt.enabled = renderMode != RenderMode::Crt;
                canvas->SetCrt(crt);
                renderMode = crt.enabled ? RenderMode::Crt : RenderMode::Ldr;
            }
            return;
        }
        const int reserved = canvas->RightReserved();
        PostFxSettings settings = canvas->Hdr() ? canvas->CurrentPostFx() : config.postFx;
        switch (renderMode) {
        case RenderMode::Bloom:
            renderMode = RenderMode::NoBloom;
            settings.bloom = false;
            canvas->SetPostFx(settings);
            return;
        case RenderMode::NoBloom:
            renderMode = RenderMode::Ldr;
            canvas = std::make_unique<Canvas>(config.virtualWidth, config.virtualHeight, false);
            break;
        case RenderMode::Ldr:
        case RenderMode::Crt:
            renderMode = RenderMode::Bloom;
            settings.bloom = true;
            canvas = std::make_unique<Canvas>(config.virtualWidth, config.virtualHeight, true, settings);
            break;
        }
        canvas->SetRightReserved(reserved);
        canvas->SetUiScale(config.uiScale);
        canvas->SetColorLut(colorLut);
        canvasDrawn = false;
    }

    // GPU 동기 측정이 켜져 있으면 지금까지의 그리기를 GPU 가 끝낼 때까지 기다려 그 시간이 지금 구역에 들어가게 한다
    void SyncGpuIfMeasuring() const {
        if (gpuSync && Profiler::Instance().Enabled()) {
            FinishGpu();
        }
    }

    // 한 프레임: 입력 → 고정 틱(0번 이상) → 틱이 돌았으면 가상 해상도 캔버스에 그리기 → 창에 늘려 그리고 HUD → 버퍼 교체.
    // 프로파일러 구역도 이 단계대로 나눈다. 버퍼 교체(EndDrawing)는 프레임 제한·수직 동기 대기를 포함하므로 기다리는 구역이다.
    // EndDrawing 은 입력 이벤트 폴링과 프레임 시간 측정도 하므로 그릴 것이 없는 프레임에도 늘 부른다
    // 지금 화면 터치 조작. 프로파일러가 켜져 있으면 개발용 버튼을 더한다. 탭 모드는 게임에 묻는다(입력과 그리기 사이에 틱이
    // 상태를 바꿀 수 있어 그릴 때 다시 묻는다)
    TouchControls ActiveTouchControls() const {
        const uint32_t profiler = Profiler::Instance().Enabled() ? config.profilerTouchButtons : 0u;
        const bool tapMode = hooks.touchTapMode && hooks.touchTapMode();
        return {(config.touchButtons | profiler) & kTouchButtons, config.touchStick, tapMode};
    }

    void Frame() {
        Profiler& prof = Profiler::Instance();
        prof.BeginFrame();
#ifdef __EMSCRIPTEN__
        const bool resized = SyncWebCanvas();
#endif
        if (!EnsureStarted()) {
            prof.EndFrame(GetFrameTime());
            return;
        }
        {
            LOOM_PROFILE_SCOPE("Input");
            const int touches = TouchPointCount();
            const bool touchBegan = touches > 0 && prevTouchCount == 0;
            ToggleProfiler(touches);
#if !defined(__EMSCRIPTEN__) && !defined(__ANDROID__)
            if (IsKeyPressed(KEY_F11)) {
                GameOptions next = options;
                next.fullscreen = !next.fullscreen;
                SetOptions(next);
            }
#endif
            const bool consumedMouse = HandleProfilerControls(touchBegan);
            prevTouchCount = touches;
            if (!touchOverlayActive && config.touchOverlay == TouchOverlay::OnFirstTouch && TouchPointCount() > 0) {
                touchOverlayActive = true;
            }
            g_touchOverlayActive = touchOverlayActive;
            const bool blockKeyboard = hooks.shouldBlockKeyboard && hooks.shouldBlockKeyboard();
            const bool blockMouse = consumedMouse || (hooks.shouldBlockMouse && hooks.shouldBlockMouse());
            InputState frame =
                PollInput(touchOverlayActive, !blockKeyboard, !blockMouse, ActiveTouchControls(), &touchStick, &touchTaps);
            if (touchOverlayActive) {
                if (touchTaps.Tapped()) {
                    const TouchVec at = touchTaps.TapPos();
                    const Vector2 onCanvas = canvas->ScreenToCanvas({at.x, at.y}, options.integerScaling);
                    frame.tapped = true;
                    frame.tapX = onCanvas.x;
                    frame.tapY = onCanvas.y;
                }
                uint32_t touchDown = frame.down & kTouchButtons;
                // 터치 엣지는 이전 프레임과 비교해 보완한다
                frame.pressed |= (touchDown & ~prevTouchDown);
                frame.released |= (~touchDown & prevTouchDown);
                prevTouchDown = touchDown;
            }
            pendingInput.Accumulate(frame);
        }

        int steps = 0;
        {
            LOOM_PROFILE_SCOPE("Update");
            steps = loop.Advance(GetFrameTime(), [&]() {
                LOOM_PROFILE_SCOPE("Tick");
                if (hooks.onTick) {
                    hooks.onTick(pendingInput);
                }
                pendingInput.ConsumeEdges();
            });
        }

        // 게임 상태는 틱에서만 바뀐다. 화면 주사율이 틱 레이트보다 높아 틱이 돌지 않은 프레임은 캔버스를 다시 그리지 않는다
        const bool redraw = steps > 0 || !canvasDrawn;
        if (redraw) {
            // raylib 은 그리기를 모았다가 캔버스를 닫을 때(EndTextureMode) GPU 로 보낸다. 게임의 그리기 구역은 정점을 쌓는
            // CPU 시간이고, 모은 그리기를 보내는 시간은 Flush 에 들어간다
            LOOM_PROFILE_SCOPE("Render");
            canvas->Begin();
            if (hooks.onRender) {
                hooks.onRender(canvas->Width(), canvas->Height());
            }
            {
                LOOM_PROFILE_SCOPE("Flush");
                canvas->End();
                SyncGpuIfMeasuring();
            }
            if (canvas->UiScale() > 0 && hooks.onUiRender) {
                canvas->BeginUi();
                hooks.onUiRender(canvas->Width() * canvas->UiScale(), canvas->Height() * canvas->UiScale());
                canvas->EndUi();
            }
            canvasDrawn = true;
        }
        if (canvas->PostFxPending()) {
            LOOM_PROFILE_SCOPE("PostFx");
            canvas->ApplyPostFx();
            SyncGpuIfMeasuring();
        }

#ifdef __EMSCRIPTEN__
        // 브라우저는 그 프레임에 무언가 그렸을 때만 캔버스를 화면에 올리고, 아니면 지난 그림을 그대로 둔다. 그래서 캔버스가
        // 그대로면 창 출력도 건너뛴다. 버퍼 크기가 바뀌면 지워졌으니 다시 낸다. 디버그 오버레이와 프로파일러 HUD 는
        // 프레임마다 입력을 받거나 값이 바뀌므로 켜져 있으면 늘 낸다
        const bool present = redraw || resized || static_cast<bool>(hooks.onOverlayRender) || prof.Enabled() ||
                             (prof.Enabled() != prevProfEnabled) || (touchOverlayActive != prevTouchOverlayActive);
#else
        // 데스크톱·안드로이드는 버퍼를 교체하면 뒤 버퍼 내용이 정해져 있지 않으므로 늘 새로 낸다
        const bool present = true;
#endif
        prevProfEnabled = prof.Enabled();
        prevTouchOverlayActive = touchOverlayActive;
        {
            LOOM_PROFILE_SCOPE("Present");
            BeginDrawing();
            if (present) {
                canvas->Present(config.letterboxColor, options.integerScaling);
                if (touchOverlayActive) {
                    DrawTouchOverlay(GetScreenWidth(), GetScreenHeight(), ActiveTouchControls(), &touchStick);
                }
                if (hooks.onOverlayRender) {
                    hooks.onOverlayRender(*canvas);
                    SyncRenderMode();
                }
                if (prof.Enabled()) {
                    LOOM_PROFILE_SCOPE("ProfilerHud");
                    profilerControls.renderMode = RenderModeName(renderMode);
                    profilerControls.gpuSync = gpuSync;
                    DrawProfilerOverlay(config.tickRate, profilerControls);
                }
            }
            SyncGpuIfMeasuring();
        }
        {
            LOOM_PROFILE_IDLE_SCOPE("Swap+Wait");
            EndDrawing();
        }
        prof.EndFrame(GetFrameTime());
    }

    void Suspend() {
        pendingInput = {};
        prevTouchDown = {};
        touchStick.Reset();
        touchTaps.Reset();
        if (started && hooks.onSuspend) {
            hooks.onSuspend();
        }
    }
};

#ifdef __EMSCRIPTEN__
void EmscriptenFrame(void* arg) {
    static_cast<AppState*>(arg)->Frame();
}

// 탭이 숨으면 브라우저가 requestAnimationFrame 을 멈춰 프레임이 돌지 않는다. 숨는 순간 게임에 알려 일시정지시킨다
EM_BOOL OnVisibilityChange(int, const EmscriptenVisibilityChangeEvent* event, void* user) {
    if (event->hidden) {
        static_cast<AppState*>(user)->Suspend();
    }
    return EM_FALSE;
}
#endif

#ifdef __ANDROID__
// raylib 은 포커스를 잃으면(홈 버튼, 앱 전환, 알림창) EndDrawing 안의 이벤트 폴링에서 포커스가 돌아올 때까지 멈춘다.
// 멈추기 전에 게임에 알리려고 raylib 의 명령 콜백을 감싼다. 콜백은 그 폴링 안에서 게임 루프와 같은 스레드로 불린다
void (*g_raylibOnAppCmd)(android_app*, int32_t) = nullptr;
AppState* g_androidState = nullptr;

void OnAndroidAppCmd(android_app* app, int32_t cmd) {
    if (g_raylibOnAppCmd != nullptr) {
        g_raylibOnAppCmd(app, cmd);
    }
    if ((cmd == APP_CMD_LOST_FOCUS || cmd == APP_CMD_PAUSE) && g_androidState != nullptr) {
        g_androidState->Suspend();
    }
}
#endif

}  // namespace

Canvas::Canvas(int width, int height, bool hdr, const PostFxSettings& postFx)
    : width_(width), height_(height), postFxSettings_(postFx) {
    if (hdr) {
        target_ = LoadHdrTarget(width_, height_);
        shaders_ = std::make_unique<SceneShaders>();
        postFx_ = std::make_unique<PostFxPipeline>(width_, height_, postFxSettings_);
    } else {
        target_ = LoadRenderTexture(width_, height_);
    }
    SetTextureFilter(target_.texture, TEXTURE_FILTER_POINT);
}

Canvas::~Canvas() {
    SetUiScale(0);
    if (shaders_) {
        postFx_.reset();
        shaders_.reset();
        UnloadHdrTarget(target_);
    } else {
        UnloadRenderTexture(target_);
    }
}

void Canvas::Begin() {
    BeginTextureMode(target_);
    if (shaders_) {
        shaders_->BeginScene(target_.texture.height);
    }
}

void Canvas::End() {
    if (shaders_) {
        shaders_->EndScene();
        bloomDirty_ = true;
    }
    EndTextureMode();
}

void Canvas::ApplyPostFx() {
    if (postFx_ && bloomDirty_) {
        postFx_->UpdateBloom(target_.texture);
        bloomDirty_ = false;
    }
}

void Canvas::SetPostFx(const PostFxSettings& settings) {
    postFxSettings_ = settings;
    if (postFx_) {
        postFx_->SetSettings(settings);
        bloomDirty_ = true;
    }
}

void Canvas::SetCrt(const CrtSettings& settings) {
    crtSettings_ = settings;
    if (settings.enabled && !shaders_ && !crt_) {
        crt_ = std::make_unique<CrtFilter>();
    }
}

void Canvas::SetUiScale(int scale) {
    scale = std::max(0, scale);
    if (scale == uiScale_) {
        return;
    }
    if (uiScale_ > 0) {
        UnloadRenderTexture(ui_);
        ui_ = {};
    }
    uiScale_ = scale;
    if (uiScale_ > 0) {
        ui_ = LoadRenderTexture(width_ * uiScale_, height_ * uiScale_);
        SetTextureFilter(ui_.texture, TEXTURE_FILTER_POINT);
        // 새 텍스처 내용은 정해져 있지 않다. 처음 그리기 전에 출력해도 비어 보이게 지운다
        BeginTextureMode(ui_);
        ClearBackground(BLANK);
        EndTextureMode();
    }
}

void Canvas::BeginUi() {
    if (uiScale_ <= 0) {
        return;
    }
    BeginTextureMode(ui_);
    ClearBackground(BLANK);
    // 색은 보통 알파 블렌딩, 알파는 1 - (1 - a)(1 - 밑 알파) 로 쌓으면 레이어가 미리 곱한 알파가 된다(출력은 BLEND_ALPHA_PREMULTIPLY)
    rlSetBlendFactorsSeparate(RL_SRC_ALPHA, RL_ONE_MINUS_SRC_ALPHA, RL_ONE, RL_ONE_MINUS_SRC_ALPHA, RL_FUNC_ADD, RL_FUNC_ADD);
    BeginBlendMode(BLEND_CUSTOM_SEPARATE);
}

void Canvas::EndUi() {
    if (uiScale_ <= 0) {
        return;
    }
    EndBlendMode();
    EndTextureMode();
}

Rectangle Canvas::ComputeDestRect(int screenW, int screenH, bool integerScaling) const {
    float sw = static_cast<float>(screenW);
    float sh = static_cast<float>(screenH);
    float vw = static_cast<float>(width_);
    float vh = static_cast<float>(height_);

    float scale = std::min(sw / vw, sh / vh);
    if (integerScaling && scale >= 1.0f) {
        scale = std::floor(scale);
    }
    const float dw = vw * scale;
    const float dh = vh * scale;
    // 왼쪽 위가 반 픽셀에 걸리면 포인트 샘플링이 텍셀 경계를 화면 픽셀 가운데에서 읽어 열 폭이 들쭉날쭉해진다. 정수 픽셀로 내린다
    return {std::floor((sw - dw) * 0.5f), std::floor((sh - dh) * 0.5f), dw, dh};
}

void Canvas::Present(Color letterboxColor, bool integerScaling) const {
    PresentTo(std::max(1, GetScreenWidth() - rightReserved_), GetScreenHeight(), letterboxColor, integerScaling);
}

void Canvas::PresentTo(int targetWidth, int targetHeight, Color letterboxColor, bool integerScaling) const {
    ClearBackground(letterboxColor);
    Rectangle src = {0.0f, 0.0f, static_cast<float>(width_), -static_cast<float>(height_)};
    Rectangle dst = ComputeDestRect(targetWidth, targetHeight, integerScaling);
    if (postFx_) {
        postFx_->Composite(target_.texture, dst, aberration_, colorLut_);
    } else if (CrtActive()) {
        crt_->Draw(target_.texture, dst, crtSettings_);
    } else {
        DrawTexturePro(target_.texture, src, dst, {0.0f, 0.0f}, 0.0f, WHITE);
    }
    if (uiScale_ > 0) {
        const Rectangle uiSrc = {0.0f, 0.0f, static_cast<float>(ui_.texture.width), -static_cast<float>(ui_.texture.height)};
        BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
        DrawTexturePro(ui_.texture, uiSrc, dst, {0.0f, 0.0f}, 0.0f, WHITE);
        EndBlendMode();
    }
}

Vector2 Canvas::ScreenToCanvas(Vector2 screenPos, bool integerScaling) const {
    const int availW = std::max(1, GetScreenWidth() - rightReserved_);
    Rectangle dst = ComputeDestRect(availW, GetScreenHeight(), integerScaling);
    if (dst.width <= 0.0f || dst.height <= 0.0f) {
        return {0.0f, 0.0f};
    }
    Vector2 uv = {(screenPos.x - dst.x) / dst.width, (screenPos.y - dst.y) / dst.height};
    if (CrtActive()) {
        uv = CrtWarp(uv, std::max(0.0f, crtSettings_.curvature));
    }
    return {uv.x * static_cast<float>(width_), uv.y * static_cast<float>(height_)};
}

TouchLayout ComputeTouchLayout(int screenW, int screenH, float displayScale) {
    const float unit = std::clamp(static_cast<float>(std::min(screenW, screenH)) * 0.11f, 36.0f * displayScale, 64.0f * displayScale);
    const float pad = unit * 0.45f;
    const float screenWf = static_cast<float>(screenW);
    const float screenHf = static_cast<float>(screenH);

    TouchLayout layout{};
    // 받침은 버튼 세 칸 너비의 원이고 왼쪽 아래 구석에서 pad 만큼 떨어져 쉰다. 잡는 영역은 화면 왼쪽 절반 전체다
    const float radius = unit * 1.5f;
    layout.stick.rest = {pad + radius, static_cast<float>(screenH) - pad - radius};
    layout.stick.radius = radius;
    layout.stick.deadZone = radius * 0.2f;
    layout.stick.zone = {0.0f, 0.0f, screenWf * 0.5f, screenHf};
    // A·B·C·S 는 원이다. A 를 오른쪽 아래 구석에 두고 B·C·S 는 A 가운데에서 비켜 둔다(누르는 자리끼리 겹치지 않는 간격)
    auto circle = [](float cx, float cy, float r) { return Rectangle{cx - r, cy - r, r * 2.0f, r * 2.0f}; };
    const float actionR = unit * 0.69f;
    const float buttonR = unit * 0.625f;
    const float ax = screenWf - pad - actionR;
    const float ay = screenHf - pad - actionR;
    layout.action = circle(ax, ay, actionR);
    layout.secondary = circle(ax - unit * 1.75f, ay - unit * 0.5f, buttonR);
    layout.roll = circle(ax - unit * 0.25f, ay - unit * 1.75f, buttonR);
    layout.skill = circle(ax - unit * 1.75f, ay - unit * 2.0f, buttonR);
    layout.pause = {screenWf - pad - unit * 0.8f, pad, unit * 0.8f, unit * 0.8f};
    return layout;
}

bool TouchButtonContains(Rectangle button, Vector2 point) {
    const float r = button.width * 0.5f;
    return CheckCollisionPointCircle(point, {button.x + r, button.y + button.height * 0.5f}, r * 1.15f);
}

InputState PollInput(bool touchOverlay, bool readKeyboard, bool readMouse, const TouchControls& touch, TouchStick* stick,
                     TouchTaps* taps) {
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
    readKey(Button::Pause, KEY_BACK);  // 안드로이드 뒤로 가기. raylib 이 OS 에 넘기지 않고 키로만 남긴다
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
        // RB 도 Roll 이다. 면 버튼으로 충전을 쥔 채 오른손 엄지를 떼지 않고 구르기·대시를 쓸 수 있게 한다
        readPad(Button::Roll, GAMEPAD_BUTTON_RIGHT_TRIGGER_1);
        readPad(Button::Skill, GAMEPAD_BUTTON_RIGHT_FACE_UP);
        readPad(Button::Pause, GAMEPAD_BUTTON_MIDDLE_RIGHT);
    }

    if (touchOverlay) {
        const TouchLayout layout = ComputeTouchLayout(GetScreenWidth(), GetScreenHeight(), DisplayScale());
        const uint32_t visible = touch.VisibleButtons();
        TouchFrame frame = ReadTouchFrame();
        if (taps != nullptr) {
            // 탭으로 잡은 손가락은 스틱·버튼에서 뺀다. 일시정지 버튼에서 닿은 손가락은 탭이 아니라 일시정지다
            const Rectangle p = layout.pause;
            const TouchRect pause = (visible & Mask(Button::Pause)) != 0 ? TouchRect{p.x, p.y, p.width, p.height} : TouchRect{};
            const TouchFrame all = frame;
            frame.count = taps->Update(all.View(), touch.tapMode && readMouse, pause, frame.points);
            if (taps->Tapped()) {
                state.pressed |= Mask(Button::Action);
            }
            if (touch.tapMode && readMouse && taps->Holding()) {
                state.down |= Mask(Button::Action);
            }
        }
        // 마우스를 막은 프레임과 탭 모드에도 스틱을 갱신해 손가락마다 닿기 시작한 자리를 놓치지 않는다
        std::optional<int> stickId;
        if (stick != nullptr) {
            const TouchVec axes = stick->Update(layout.stick, frame.View(), touch.stick, readMouse && !touch.tapMode);
            state.moveX += axes.x;
            state.moveY += axes.y;
            if (stick->Held()) {
                stickId = stick->HeldId();
            }
        }
        auto readButton = [&](Rectangle rect, Button button) {
            const bool round = button != Button::Pause;
            if (readMouse && (visible & Mask(button)) != 0 && AnyPointerOnButton(frame.View(), rect, round, stickId)) {
                state.down |= Mask(button);
            }
        };
        readButton(layout.action, Button::Action);
        readButton(layout.secondary, Button::Secondary);
        readButton(layout.roll, Button::Roll);
        readButton(layout.skill, Button::Skill);
        readButton(layout.pause, Button::Pause);
    }

    state.moveX = std::clamp(state.moveX, -1.0f, 1.0f);
    state.moveY = std::clamp(state.moveY, -1.0f, 1.0f);
    return state;
}

void DrawTouchOverlay(int screenW, int screenH, const TouchControls& touch, const TouchStick* stick) {
    const float scale = DisplayScale();
    const TouchLayout layout = ComputeTouchLayout(screenW, screenH, scale);
    const int fontSize = std::max(10, static_cast<int>(std::lround(20.0f * scale)));
    const int pauseFontSize = std::max(10, static_cast<int>(std::lround(16.0f * scale)));
    const float line = std::max(1.0f, 2.0f * scale);
    Color fill{255, 255, 255, 40};
    Color border{255, 255, 255, 110};

    // 이동 스틱: 받침 원과 손잡이. 잡고 있으면 손잡이가 손가락을 따라가고 진하게 보인다
    if (!touch.tapMode) {
        const bool held = stick != nullptr && stick->Held();
        const TouchVec base = held ? stick->Base() : layout.stick.rest;
        const TouchVec knob = held ? stick->Knob() : layout.stick.rest;
        const float radius = layout.stick.radius;
        DrawCircleV({base.x, base.y}, radius, fill);
        DrawRing({base.x, base.y}, radius - line, radius, 0.0f, 360.0f, 64, border);
        DrawCircleV({knob.x, knob.y}, radius * 0.42f, held ? Color{255, 255, 255, 120} : Color{255, 255, 255, 70});
    }

    auto drawLabel = [&](Rectangle r, const char* label, int size) {
        const int textW = MeasureText(label, size);
        DrawText(label, static_cast<int>(r.x + (r.width - static_cast<float>(textW)) * 0.5f),
                 static_cast<int>(r.y + (r.height - static_cast<float>(size)) * 0.5f), size, WHITE);
    };
    auto drawButton = [&](Rectangle r, Button button, const char* label) {
        if ((touch.VisibleButtons() & Mask(button)) == 0) {
            return;
        }
        if (button == Button::Pause) {
            DrawRectangleRec(r, fill);
            DrawRectangleLinesEx(r, line, border);
            drawLabel(r, label, pauseFontSize);
            return;
        }
        const float br = r.width * 0.5f;
        const Vector2 center{r.x + br, r.y + r.height * 0.5f};
        DrawCircleV(center, br, fill);
        DrawRing(center, br - line, br, 0.0f, 360.0f, 48, border);
        drawLabel(r, label, fontSize);
    };
    drawButton(layout.action, Button::Action, "A");
    drawButton(layout.secondary, Button::Secondary, "B");
    drawButton(layout.roll, Button::Roll, "C");
    drawButton(layout.skill, Button::Skill, "S");
    drawButton(layout.pause, Button::Pause, "II");
}

bool IsTouchOverlayActive() { return g_touchOverlayActive; }

int InitialWindowScale(const AppConfig& config, int monitorWidth, int monitorHeight) {
    const int wanted = std::max(1, config.initialScale);
    const int step = config.uiScale > 0 ? config.uiScale : 1;
    const int raised = (wanted + step - 1) / step * step;
    if (monitorWidth <= 0 || monitorHeight <= 0) {
        return raised;
    }
    auto fits = [&](int scale) {
        return static_cast<float>(config.virtualWidth * scale) <= static_cast<float>(monitorWidth) * kWindowFitRatio &&
               static_cast<float>(config.virtualHeight * scale) <= static_cast<float>(monitorHeight) * kWindowFitRatio;
    };
    if (fits(raised)) {
        return raised;
    }
    int scale = wanted;
    while (scale > 1 && !fits(scale)) {
        scale--;
    }
    return scale;
}

const GameOptions& CurrentOptions() {
    static const GameOptions kDefaults;
    return g_app != nullptr ? g_app->options : kDefaults;
}

void SetOptions(const GameOptions& options) {
    if (g_app != nullptr) {
        g_app->SetOptions(options);
    }
}

OptionsSupport SupportedOptions() { return g_app != nullptr ? g_app->Support() : OptionsSupport{}; }

void SetAberration(float canvasPixels) {
    if (g_app != nullptr && g_app->canvas) {
        g_app->canvas->SetAberration(canvasPixels);
    }
}

void SetColorLut(const ColorLut* lut) {
    if (g_app != nullptr) {
        g_app->colorLut = lut;
        if (g_app->canvas) {
            g_app->canvas->SetColorLut(lut);
        }
    }
}

std::optional<std::vector<uint8_t>> LoadAssetBytes(const char* path) {
    int size = 0;
    std::unique_ptr<unsigned char, decltype(&UnloadFileData)> data(LoadFileData(path, &size), &UnloadFileData);
    if (!data || size < 0) {
        return std::nullopt;
    }
    return std::vector<uint8_t>(data.get(), data.get() + size);
}

bool ReadAssetFolder(const std::filesystem::path& dir, std::string_view ext, std::string_view noun,
                     std::vector<loom::FolderFile>& files, std::string& error) {
#if defined(__ANDROID__)
    const std::string dirName = dir.generic_string();
    const std::string manifestPath = dirName + "/manifest.txt";
    auto manifest = LoadAssetBytes(manifestPath.c_str());
    if (!manifest) {
        error = std::string(noun) + " 목록 파일을 열 수 없다: " + manifestPath;
        return false;
    }
    const std::string text(manifest->begin(), manifest->end());
    std::vector<loom::FolderFile> next;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string::npos) {
            end = text.size();
        }
        std::string name = text.substr(pos, end - pos);
        pos = end + 1;
        if (!name.empty() && name.back() == '\r') {
            name.pop_back();
        }
        // 한 폴더에 확장자가 여러 가지인 파일을 넣을 수 있어(Assets 의 PNG·JSON) 목록에서 ext 만 고른다
        if (name.size() <= ext.size() || std::string_view(name).substr(name.size() - ext.size()) != ext) {
            continue;
        }
        const std::string assetPath = dirName + "/" + name;
        auto bytes = LoadAssetBytes(assetPath.c_str());
        if (!bytes) {
            error = std::string(noun) + " 파일을 열 수 없다: " + assetPath;
            return false;
        }
        next.push_back({std::move(name), std::string(bytes->begin(), bytes->end())});
    }
    if (next.empty()) {
        error = std::string(noun) + " 파일이 없다: " + dirName;
        return false;
    }
    files = std::move(next);
    return true;
#else
    return loom::ReadFolderFiles(dir, ext, noun, files, error);
#endif
}

int RunApp(const AppConfig& config, AppHooks hooks) {
    loom::SetAssertHandler(LoomAssertToRaylib);
#if defined(__ANDROID__)
    InitWindow(0, 0, config.title.c_str());
#else
#ifndef __EMSCRIPTEN__
    // 웹은 SyncWebCanvas 가 창 크기를 맞춘다. 수직 동기는 버퍼 교체를 모니터 주사에 맞춰 화면 찢김(티어링)을 막는다.
    // 웹은 requestAnimationFrame 이, 안드로이드는 EGL 기본 교체 간격(1)이 이미 주사에 맞춘다
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT);
#endif
    // 모니터 크기는 창을 연 뒤에야 알 수 있어, 바라는 배율로 연 뒤 모니터에 맞춰 다시 정한다
    const int wantedScale = InitialWindowScale(config, 0, 0);
    InitWindow(config.virtualWidth * wantedScale, config.virtualHeight * wantedScale, config.title.c_str());
#ifndef __EMSCRIPTEN__
    if (IsWindowReady()) {
        const int monitor = GetCurrentMonitor();
        const int monitorW = GetMonitorWidth(monitor);
        const int monitorH = GetMonitorHeight(monitor);
        const int scale = InitialWindowScale(config, monitorW, monitorH);
        if (scale != wantedScale) {
            const Vector2 monPos = GetMonitorPosition(monitor);
            SetWindowSize(config.virtualWidth * scale, config.virtualHeight * scale);
            SetWindowPosition(static_cast<int>(monPos.x) + (monitorW - config.virtualWidth * scale) / 2,
                              static_cast<int>(monPos.y) + (monitorH - config.virtualHeight * scale) / 2);
        }
        TraceLog(LOG_INFO, "WINDOW: initial scale %d (%d x %d, monitor %d x %d)", scale, config.virtualWidth * scale,
                 config.virtualHeight * scale, monitorW, monitorH);
    }
#endif
#endif
    // 그래픽 기준(Framework/GraphicsBaseline.h)에 못 미치면 게임을 띄우지 않는다. 컨텍스트를 못 만들면 창이 열리지 않는다
    // (데스크톱 GL 3.3, 웹 WebGL 2). 그때는 GL 로 그릴 수 없어 로그만 남기고, 웹은 HTML 로 안내한다
    if (!IsWindowReady()) {
        TraceLog(LOG_ERROR, "GRAPHICS: failed to create a graphics context (requires %s)",
                 GraphicsRequirement(kPlatformGraphicsApi).c_str());
#ifdef __EMSCRIPTEN__
        RunGraphicsNotice(config, kPlatformGraphicsApi, "WebGL 2 is not available");
#endif
        return 1;
    }
    {
        const GraphicsProbe probe = ProbeGraphics();
        const std::string failure = GraphicsBaselineFailure(probe);
        LogGraphicsProbe(probe, failure);
        if (!failure.empty()) {
            SetTargetFPS(30);
            RunGraphicsNotice(config, probe.api, failure);
            CloseWindow();
            return 1;
        }
    }
    SetExitKey(KEY_NULL);  // ESC 는 Pause 다. raylib 기본값이면 ESC 가 창을 닫는다
    InitAudioDevice();
    LoadDebugFont();
#ifndef __EMSCRIPTEN__
    // 틱 레이트보다 자주 그려도 바뀌는 것이 없다. 고주사율 모니터와 수직 동기가 꺼진 환경(드라이버 설정)에서 프레임 상한이 된다.
    // 웹은 브라우저가 requestAnimationFrame 으로 화면 주사율만큼 부르고, 틱이 돌지 않은 프레임은 Frame 이 출력을 건너뛴다
    SetTargetFPS(config.tickRate);
#endif

    InitStorage(config.storageId);
    {
        AppState state(config, std::move(hooks));
        g_app = &state;
#ifdef __ANDROID__
        if (android_app* app = GetAndroidApp(); app != nullptr) {
            g_raylibOnAppCmd = app->onAppCmd;
            g_androidState = &state;
            app->onAppCmd = OnAndroidAppCmd;
        }
#endif
#ifdef __EMSCRIPTEN__
        loom_touch_install();
        loom_canvas_install();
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
        g_app = nullptr;
#ifdef __ANDROID__
        if (android_app* app = GetAndroidApp(); app != nullptr && g_raylibOnAppCmd != nullptr) {
            app->onAppCmd = g_raylibOnAppCmd;
        }
        g_androidState = nullptr;
#endif
    }

    UnloadDebugFont();
    CloseAudioDevice();
    CloseWindow();
    return 0;
}

}  // namespace framework
