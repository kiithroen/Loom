#include "Framework/GraphicsBaseline.h"

#include "raylib.h"
#include "rlgl.h"

#if defined(GRAPHICS_API_OPENGL_ES3)
#include <GLES3/gl3.h>

#include <cstring>
#endif

namespace framework {
namespace {

// RGBA16F 텍스처를 색 첨부로 붙인 프레임버퍼가 완전한지 본다. 만든 것은 모두 지운다
bool HalfFloatTargetComplete() {
    const unsigned int texture = rlLoadTexture(nullptr, 4, 4, RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16, 1);
    if (texture == 0) {
        return false;
    }
    bool complete = false;
    if (const unsigned int fbo = rlLoadFramebuffer(); fbo != 0) {
        rlFramebufferAttach(fbo, texture, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
        complete = rlFramebufferComplete(fbo);
        // rlUnloadFramebuffer 는 깊이 첨부만 지우므로 색 텍스처는 따로 지운다
        rlUnloadFramebuffer(fbo);
    }
    rlUnloadTexture(texture);
    return complete;
}

#if defined(GRAPHICS_API_OPENGL_ES3)
// GLES 3 확장 목록에서 이름을 찾는다. Emscripten 은 WebGL 확장을 "GL_" 를 붙인 이름으로도 알리고, 알리는 확장은 모두 켜 둔다
bool HasGlExtension(const char* name) {
    GLint count = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &count);
    for (GLint i = 0; i < count; ++i) {
        const auto* ext = reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS, static_cast<GLuint>(i)));
        if (ext != nullptr && std::strcmp(ext, name) == 0) {
            return true;
        }
    }
    return false;
}
#endif

}  // namespace

GraphicsProbe ProbeGraphics() {
    GraphicsProbe probe;
    probe.api = kPlatformGraphicsApi;
#if defined(GRAPHICS_API_OPENGL_ES3)
    // WebGL 2 는 3.0 으로 알린다
    glGetIntegerv(GL_MAJOR_VERSION, &probe.major);
    glGetIntegerv(GL_MINOR_VERSION, &probe.minor);
    probe.colorBufferFloat = HasGlExtension("GL_EXT_color_buffer_float");
#else
    // raylib 이 요청한 컨텍스트 버전이다. 데스크톱은 GLFW 로 3.3 코어 컨텍스트를 요청하고 못 만들면 창을 열지 못하므로
    // 창이 열렸으면 3.3 이상이다. GLES 2 로 빌드한 raylib 이면 2.0 이라 기준에서 걸린다
    switch (rlGetVersion()) {
        case RL_OPENGL_43: probe.major = 4; probe.minor = 3; break;
        case RL_OPENGL_33: probe.major = 3; probe.minor = 3; break;
        case RL_OPENGL_21: probe.major = 2; probe.minor = 1; break;
        case RL_OPENGL_ES_20: probe.major = 2; probe.minor = 0; break;
        default: break;
    }
#endif
    probe.halfFloatTarget = HalfFloatTargetComplete();
    return probe;
}

}  // namespace framework
