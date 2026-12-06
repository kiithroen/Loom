#pragma once

#include <string>

namespace framework {

// 렌더러가 요구하는 그래픽 기준이다. 데스크톱 OpenGL 3.3, 안드로이드 OpenGL ES 3.1, 웹 WebGL 2(OpenGL ES 3.0) 위에서
// RGBA16F 렌더 타깃을 쓸 수 있어야 한다. GLES·WebGL 은 EXT_color_buffer_float 확장이 있어야 한다. 못 미치는 환경의 대체 경로는 없다
enum class GraphicsApi { DesktopGl, GlEs, WebGl };

// 이 빌드의 플랫폼이 쓰는 그래픽 API
#if defined(__EMSCRIPTEN__)
inline constexpr GraphicsApi kPlatformGraphicsApi = GraphicsApi::WebGl;
#elif defined(__ANDROID__)
inline constexpr GraphicsApi kPlatformGraphicsApi = GraphicsApi::GlEs;
#else
inline constexpr GraphicsApi kPlatformGraphicsApi = GraphicsApi::DesktopGl;
#endif

// 창을 연 뒤 GL 컨텍스트에서 읽은 값(ProbeGraphics)
struct GraphicsProbe {
    GraphicsApi api = GraphicsApi::DesktopGl;
    int major = 0;
    int minor = 0;
    bool colorBufferFloat = false;  // 확장 목록에 EXT_color_buffer_float 가 있는지. 데스크톱은 보지 않는다
    bool halfFloatTarget = false;   // RGBA16F 텍스처를 붙인 프레임버퍼가 완전한지
};

inline int MinimumGraphicsMinor(GraphicsApi api) {
    switch (api) {
        case GraphicsApi::DesktopGl: return 3;
        case GraphicsApi::GlEs: return 1;
        case GraphicsApi::WebGl: return 0;
    }
    return 0;
}

inline const char* GraphicsApiName(GraphicsApi api) {
    switch (api) {
        case GraphicsApi::DesktopGl: return "OpenGL";
        case GraphicsApi::GlEs: return "OpenGL ES";
        case GraphicsApi::WebGl: return "WebGL";
    }
    return "?";
}

// 이 플랫폼의 기준 한 줄. 예: "OpenGL ES 3.1 + EXT_color_buffer_float"
inline std::string GraphicsRequirement(GraphicsApi api) {
    if (api == GraphicsApi::WebGl) {
        return "WebGL 2 + EXT_color_buffer_float";
    }
    std::string text = std::string(GraphicsApiName(api)) + " 3." + std::to_string(MinimumGraphicsMinor(api));
    if (api == GraphicsApi::GlEs) {
        text += " + EXT_color_buffer_float";
    }
    return text;
}

// 기준에 못 미치면 화면 안내에 쓸 까닭 한 줄을, 맞으면 빈 문자열을 돌려준다. 버전, 확장, 렌더 타깃 순서로 처음 못 미친 것 하나다.
// 안내는 raylib 기본 글꼴(ASCII)로 그리므로 영어다
inline std::string GraphicsBaselineFailure(const GraphicsProbe& probe) {
    const int minMinor = MinimumGraphicsMinor(probe.api);
    if (probe.major < 3 || (probe.major == 3 && probe.minor < minMinor)) {
        if (probe.api == GraphicsApi::WebGl) {
            return "WebGL 2 is not available";
        }
        return std::string(GraphicsApiName(probe.api)) + " 3." + std::to_string(minMinor) +
               " or later is required (found " + std::to_string(probe.major) + "." + std::to_string(probe.minor) + ")";
    }
    if (probe.api != GraphicsApi::DesktopGl && !probe.colorBufferFloat) {
        return "EXT_color_buffer_float is not supported";
    }
    if (!probe.halfFloatTarget) {
        return "RGBA16F render targets are not supported";
    }
    return {};
}

// 지금 GL 컨텍스트를 살핀다. 창(InitWindow)을 연 뒤 메인 스레드에서 부른다. 정의는 game_framework(raylib)에만 있다
GraphicsProbe ProbeGraphics();

}  // namespace framework
