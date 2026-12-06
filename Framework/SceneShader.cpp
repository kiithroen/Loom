#include "Framework/SceneShader.h"

#include <string>

#include "Framework/SpriteGlow.h"
#include "rlgl.h"

namespace framework {
namespace {

// 지금 열린 HDR 캔버스 패스의 셰이더 묶음. 패스 밖이면 nullptr 다
SceneShaders* g_activeScene = nullptr;

// 셰이더는 GLSL ES 3.00 과 GLSL 330 의 공통 기능으로 쓰고 머리말만 바꾼다. GLES 는 정밀도를 highp 로 올린다:
// 기본값(mediump·lowp 샘플러)이면 sRGB 변환의 pow 와 1.0 을 넘는 RGBA16F 값, 큰 아틀라스의 텍셀 좌표가 깨진다
#if defined(GRAPHICS_API_OPENGL_ES3)
constexpr const char* kHeader =
    "#version 300 es\n"
    "precision highp float;\n"
    "precision highp int;\n"
    "precision highp sampler2D;\n";
#else
constexpr const char* kHeader = "#version 330\n";
#endif

// raylib 배치가 넘기는 정점 속성·유니폼 이름(vertexPosition, vertexTexCoord, vertexColor, mvp, texture0)을 그대로 쓴다
constexpr const char* kVertex = R"(
in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec4 vertexColor;
out vec2 fragTexCoord;
out vec4 fragColor;
uniform mat4 mvp;
void main() {
    fragTexCoord = vertexTexCoord;
    fragColor = vertexColor;
    gl_Position = mvp * vec4(vertexPosition, 1.0);
}
)";

// 표준 스프라이트 셰이더. 텍스처와 정점 색(틴트)은 sRGB 8비트라 선형으로 바꾼다. 알파는 선형 그대로다.
// brightness 는 알베도 × 틴트에 곱하는 배율, emissive 는 선형 색 × 세기, outline.rgb 는 선형 색 × 세기이고 outline.w 가 1 이면 외곽선 패스다.
// 발광 텍셀(SpriteGlow.h, GLOW_LEVELS·GLOW_STEP 은 앞에 붙이는 정의)은 불투명으로 보고 알베도에 발광 배율을 곱한다.
// 외곽선 패스는 spriteRect(텍셀, 끝 제외) 바깥을 투명으로 보고, 비어 있는 텍셀은 상하좌우 이웃의 최대 불투명도로 외곽선을 그린다
constexpr const char* kSpriteFragment = R"(
in vec2 fragTexCoord;
in vec4 fragColor;
uniform sampler2D texture0;
uniform float brightness;
uniform vec3 emissive;
uniform vec4 outline;
uniform ivec4 spriteRect;
out vec4 finalColor;

vec3 srgbToLinear(vec3 c) {
    return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), c));
}

// 알파 255 - n(1 <= n <= GLOW_LEVELS)의 n. 발광 텍셀이 아니면 0 이다
float glowLevel(float a) {
    float n = floor((1.0 - a) * 255.0 + 0.5);
    return (n >= 1.0 && n <= GLOW_LEVELS) ? n : 0.0;
}

float opacity(float a) { return glowLevel(a) > 0.0 ? 1.0 : a; }

vec4 fetchInRect(ivec2 p) {
    if (any(lessThan(p, spriteRect.xy)) || any(greaterThanEqual(p, spriteRect.zw))) {
        return vec4(0.0);
    }
    return texelFetch(texture0, p, 0);
}

void main() {
    vec3 tint = srgbToLinear(fragColor.rgb);
    vec4 texel;
    if (outline.w > 0.5) {
        ivec2 p = ivec2(floor(fragTexCoord * vec2(textureSize(texture0, 0))));
        texel = fetchInRect(p);
        if (texel.a <= 0.0) {
            float edge = max(max(opacity(fetchInRect(p + ivec2(1, 0)).a), opacity(fetchInRect(p - ivec2(1, 0)).a)),
                             max(opacity(fetchInRect(p + ivec2(0, 1)).a), opacity(fetchInRect(p - ivec2(0, 1)).a)));
            finalColor = vec4(outline.rgb, edge * fragColor.a);
            return;
        }
    } else {
        texel = texture(texture0, fragTexCoord);
    }
    float glow = glowLevel(texel.a);
    float alpha = glow > 0.0 ? 1.0 : texel.a;
    finalColor = vec4(srgbToLinear(texel.rgb) * tint * brightness * (1.0 + glow * GLOW_STEP) + emissive, alpha * fragColor.a);
}
)";

// 스프라이트 셰이더 앞에 발광 텍셀 규칙(SpriteGlow.h)을 정의로 붙인다
std::string SpriteFragmentSource() {
    return "#define GLOW_LEVELS " + std::to_string(kGlowLevels) + ".0\n#define GLOW_STEP " + std::to_string(kGlowStep) +
           "\n" + kSpriteFragment;
}

void SetShaderVec4(Shader shader, int loc, float x, float y, float z, float w) {
    const float v[4] = {x, y, z, w};
    SetShaderValue(shader, loc, v, SHADER_UNIFORM_VEC4);
}

}  // namespace

// 컴파일·링크에 실패하면 raylib 은 기본 셰이더를 돌려준다. 그래픽 기준을 통과한 환경에서 실패하면 코드 결함이라 멈춘다
Shader LoadSceneShader(const char* fragment, const char* name) {
    const std::string vs = std::string(kHeader) + kVertex;
    const std::string fs = std::string(kHeader) + fragment;
    Shader shader = LoadShaderFromMemory(vs.c_str(), fs.c_str());
    if (!IsShaderValid(shader) || shader.id == rlGetShaderIdDefault()) {
        TraceLog(LOG_FATAL, "SCENE: failed to build the %s shader", name);
    }
    return shader;
}

bool operator==(const SpriteMaterial& a, const SpriteMaterial& b) {
    auto same = [](Color x, Color y) { return x.r == y.r && x.g == y.g && x.b == y.b && x.a == y.a; };
    return a.brightness == b.brightness && same(a.emissive, b.emissive) && a.emissiveIntensity == b.emissiveIntensity &&
           same(a.outline, b.outline) && a.outlineIntensity == b.outlineIntensity;
}

SceneShaders::SceneShaders()
    : sprite_(LoadSceneShader(SpriteFragmentSource().c_str(), "sprite")) {
    brightnessLoc_ = GetShaderLocation(sprite_, "brightness");
    emissiveLoc_ = GetShaderLocation(sprite_, "emissive");
    outlineLoc_ = GetShaderLocation(sprite_, "outline");
    spriteRectLoc_ = GetShaderLocation(sprite_, "spriteRect");
    UploadMaterial();
    SetOutlinePass(false, {});
}

SceneShaders::~SceneShaders() {
    if (g_activeScene == this) {
        g_activeScene = nullptr;
    }
    UnloadShader(sprite_);
}

void SceneShaders::BeginScene() {
    material_ = {};
    UploadMaterial();
    SetOutlinePass(false, {});
    BeginShaderMode(sprite_);
    g_activeScene = this;
}

void SceneShaders::EndScene() {
    // EndShaderMode 가 모아 둔 그리기를 지금 유니폼으로 보낸다
    EndShaderMode();
    g_activeScene = nullptr;
}

void SceneShaders::SetMaterial(const SpriteMaterial& material) {
    if (material == material_) {
        return;
    }
    // 유니폼은 모아 둔 그리기에도 적용되므로 먼저 보낸다
    rlDrawRenderBatchActive();
    material_ = material;
    UploadMaterial();
}

void SceneShaders::UploadMaterial() {
    SetShaderValue(sprite_, brightnessLoc_, &material_.brightness, SHADER_UNIFORM_FLOAT);
    const float k = material_.emissiveIntensity;
    const float emissive[3] = {SrgbToLinear(material_.emissive.r / 255.0f) * k,
                               SrgbToLinear(material_.emissive.g / 255.0f) * k,
                               SrgbToLinear(material_.emissive.b / 255.0f) * k};
    SetShaderValue(sprite_, emissiveLoc_, emissive, SHADER_UNIFORM_VEC3);
}

// 외곽선 색은 외곽선 패스에만 싣는다. 보통 그리기(DrawRectangle·DrawTexturePro)는 src 를 모르므로 외곽선을 그리지 않는다
void SceneShaders::SetOutlinePass(bool on, Rectangle src) {
    const float k = on ? material_.outlineIntensity : 0.0f;
    SetShaderVec4(sprite_, outlineLoc_, SrgbToLinear(material_.outline.r / 255.0f) * k,
                  SrgbToLinear(material_.outline.g / 255.0f) * k, SrgbToLinear(material_.outline.b / 255.0f) * k,
                  on ? 1.0f : 0.0f);
    // src 의 너비·높이가 음수면 그 축으로 뒤집어 그리는 것이고, 영역은 x..x+|w| 그대로다
    const int x0 = static_cast<int>(std::lround(src.x));
    const int y0 = static_cast<int>(std::lround(src.y));
    const int rect[4] = {x0, y0, x0 + static_cast<int>(std::lround(std::fabs(src.width))),
                         y0 + static_cast<int>(std::lround(std::fabs(src.height)))};
    SetShaderValue(sprite_, spriteRectLoc_, rect, SHADER_UNIFORM_IVEC4);
}

void SceneShaders::DrawSprite(Texture2D texture, Rectangle src, Rectangle dst, Vector2 origin, float rotation,
                              Color tint) {
    const float srcW = std::fabs(src.width);
    const float srcH = std::fabs(src.height);
    if (material_.outlineIntensity <= 0.0f || srcW <= 0.0f || srcH <= 0.0f) {
        DrawTexturePro(texture, src, dst, origin, rotation, tint);
        return;
    }
    rlDrawRenderBatchActive();
    SetOutlinePass(true, src);
    // 한 텍셀씩 넓힌다. 회전 중심(dst.x, dst.y)은 그대로 두고 origin 을 한 텍셀만큼 옮긴다
    const float texelW = dst.width / srcW;
    const float texelH = dst.height / srcH;
    const Rectangle grownSrc = {src.x - 1.0f, src.y - 1.0f, std::copysign(srcW + 2.0f, src.width),
                                std::copysign(srcH + 2.0f, src.height)};
    const Rectangle grownDst = {dst.x, dst.y, dst.width + 2.0f * texelW, dst.height + 2.0f * texelH};
    DrawTexturePro(texture, grownSrc, grownDst, {origin.x + texelW, origin.y + texelH}, rotation, tint);
    rlDrawRenderBatchActive();
    SetOutlinePass(false, {});
}

void SetSpriteMaterial(const SpriteMaterial& material) {
    if (g_activeScene != nullptr) {
        g_activeScene->SetMaterial(material);
    }
}

void ResetSpriteMaterial() { SetSpriteMaterial({}); }

void DrawSprite(Texture2D texture, Rectangle src, Rectangle dst, Vector2 origin, float rotation, Color tint) {
    if (g_activeScene != nullptr) {
        g_activeScene->DrawSprite(texture, src, dst, origin, rotation, tint);
    } else {
        DrawTexturePro(texture, src, dst, origin, rotation, tint);
    }
}

void ClearCanvas(Color color) {
    if (g_activeScene == nullptr) {
        ClearBackground(color);
        return;
    }
    const SpriteMaterial saved = g_activeScene->CurrentMaterial();
    g_activeScene->SetMaterial({});
    rlDrawRenderBatchActive();
    rlDisableColorBlend();
    DrawRectangle(0, 0, rlGetFramebufferWidth(), rlGetFramebufferHeight(), color);
    rlDrawRenderBatchActive();
    rlEnableColorBlend();
    g_activeScene->SetMaterial(saved);
}

}  // namespace framework
