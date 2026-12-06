#include "Framework/Crt.h"

#include <algorithm>

#include "Framework/SceneShader.h"

namespace framework {
namespace {

// 화면 픽셀마다 휜 화면의 캔버스 위치를 구해, 위아래 두 줄의 빔을 더한다. 줄 안의 가로 색은 이웃 두 텍셀 사이를
// sharpness 로 좁힌 구간에서만 섞는다. 빔 굵기는 채널마다 그 색 밝기로 정한다. 마스크는 gl_FragCoord.x 의 세 칸 주기다.
// 휜 화면 밖은 둥근 사각형 거리로 화면 픽셀 하나 폭에 걸쳐 검정으로 자른다. 8비트로 줄일 때 생기는 띠는 1 LSB 미만의
// 고정 패턴 노이즈로 흩는다(효과를 다 끄면 원래 8비트 값 그대로다)
constexpr const char* kCrtFragment = R"(
in vec2 fragTexCoord;
in vec4 fragColor;
uniform sampler2D texture0;
uniform vec2 sourceSize;
uniform vec2 outputSize;
uniform float scanline;
uniform float scanlineGain;
uniform float mask;
uniform float curvature;
uniform float vignette;
uniform float sharpness;
out vec4 finalColor;

vec3 toLinear(vec3 c) {
    return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), c));
}

vec3 toSrgb(vec3 c) {
    return mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(vec3(0.0031308), c));
}

vec2 warp(vec2 uv) {
    vec2 c = uv * 2.0 - 1.0;
    c *= 1.0 + curvature * vec2(c.y * c.y, c.x * c.x);
    return c * 0.5 + 0.5;
}

vec3 fetch(int x, int y) {
    ivec2 last = ivec2(sourceSize) - 1;
    return toLinear(texelFetch(texture0, clamp(ivec2(x, y), ivec2(0), last), 0).rgb);
}

vec3 rowColor(float x, int y) {
    float fx = x - 0.5;
    float x0 = floor(fx);
    float t = clamp((fx - x0 - 0.5) * sharpness + 0.5, 0.0, 1.0);
    return mix(fetch(int(x0), y), fetch(int(x0) + 1, y), t);
}

vec3 beam(float dist, vec3 c) {
    vec3 sigma = mix(vec3(0.2), vec3(0.34), c);
    return exp(-dist * dist / (2.0 * sigma * sigma));
}

void main() {
    vec2 uv = warp(fragTexCoord);
    float radius = curvature * min(outputSize.x, outputSize.y);
    vec2 q = abs(uv - 0.5) * outputSize - (0.5 * outputSize - radius);
    float outside = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - radius;
    float inside = clamp(0.5 - outside, 0.0, 1.0);

    float fade = smoothstep(2.0, 3.0, outputSize.y / sourceSize.y);
    vec2 pos = uv * sourceSize;
    float fy = pos.y - 0.5;
    float y0 = floor(fy);
    float d = fy - y0;
    vec3 c0 = rowColor(pos.x, int(y0));
    vec3 c1 = rowColor(pos.x, int(y0) + 1);
    vec3 flatColor = d < 0.5 ? c0 : c1;
    vec3 lines = (c0 * beam(d, c0) + c1 * beam(1.0 - d, c1)) * scanlineGain;
    vec3 color = mix(flatColor, lines, scanline * fade);

    float phase = mod(floor(gl_FragCoord.x), 3.0);
    vec3 m = mix(vec3(1.0 - mask), vec3(1.0), vec3(equal(vec3(phase), vec3(0.0, 1.0, 2.0))));
    m /= (1.0 + 2.0 * (1.0 - mask)) / 3.0;
    color *= mix(vec3(1.0), m, fade);

    vec2 c = uv * 2.0 - 1.0;
    float r2 = dot(c, c) * 0.5;
    color *= 1.0 - vignette * r2 * r2;

    vec3 srgb = toSrgb(clamp(color, 0.0, 1.0) * inside);
    float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    srgb = floor(srgb * 255.0 + 0.5 + (noise - 0.5) * 0.8) / 255.0;
    finalColor = vec4(clamp(srgb, 0.0, 1.0), 1.0);
}
)";

void SetFloat(Shader shader, int loc, float value) { SetShaderValue(shader, loc, &value, SHADER_UNIFORM_FLOAT); }

void SetVec2(Shader shader, int loc, float x, float y) {
    const float v[2] = {x, y};
    SetShaderValue(shader, loc, v, SHADER_UNIFORM_VEC2);
}

}  // namespace

Vector2 CrtWarp(Vector2 uv, float curvature) {
    const float cx = uv.x * 2.0f - 1.0f;
    const float cy = uv.y * 2.0f - 1.0f;
    const float wx = cx * (1.0f + curvature * cy * cy);
    const float wy = cy * (1.0f + curvature * cx * cx);
    return {wx * 0.5f + 0.5f, wy * 0.5f + 0.5f};
}

CrtFilter::CrtFilter() : shader_(LoadSceneShader(kCrtFragment, "crt")) {
    sourceSizeLoc_ = GetShaderLocation(shader_, "sourceSize");
    outputSizeLoc_ = GetShaderLocation(shader_, "outputSize");
    scanlineLoc_ = GetShaderLocation(shader_, "scanline");
    scanlineGainLoc_ = GetShaderLocation(shader_, "scanlineGain");
    maskLoc_ = GetShaderLocation(shader_, "mask");
    curvatureLoc_ = GetShaderLocation(shader_, "curvature");
    vignetteLoc_ = GetShaderLocation(shader_, "vignette");
    sharpnessLoc_ = GetShaderLocation(shader_, "sharpness");
}

CrtFilter::~CrtFilter() { UnloadShader(shader_); }

void CrtFilter::Draw(const Texture2D& canvas, Rectangle dst, const CrtSettings& settings) const {
    BeginShaderMode(shader_);
    SetVec2(shader_, sourceSizeLoc_, static_cast<float>(canvas.width), static_cast<float>(canvas.height));
    SetVec2(shader_, outputSizeLoc_, dst.width, dst.height);
    SetFloat(shader_, scanlineLoc_, std::clamp(settings.scanline, 0.0f, 1.0f));
    SetFloat(shader_, scanlineGainLoc_, std::max(0.0f, settings.scanlineGain));
    SetFloat(shader_, maskLoc_, std::clamp(settings.mask, 0.0f, 1.0f));
    SetFloat(shader_, curvatureLoc_, std::max(0.0f, settings.curvature));
    SetFloat(shader_, vignetteLoc_, std::clamp(settings.vignette, 0.0f, 1.0f));
    SetFloat(shader_, sharpnessLoc_, std::max(1.0f, settings.sharpness));
    DrawTexturePro(canvas, {0.0f, 0.0f, static_cast<float>(canvas.width), -static_cast<float>(canvas.height)}, dst,
                   {0.0f, 0.0f}, 0.0f, WHITE);
    EndShaderMode();
}

}  // namespace framework
