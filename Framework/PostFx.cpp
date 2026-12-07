#include "Framework/PostFx.h"

#include <algorithm>
#include <cstdint>
#include <optional>

#include "Framework/App.h"
#include "Framework/SceneShader.h"
#include "rlgl.h"

namespace framework {
namespace {

// 블룸 단계 수의 상한. 단계마다 절반으로 줄므로 가장 넓은 번짐 반경을 정한다
constexpr int kMaxBloomLevels = 6;

// 씬 크기 첫 단계. 텍셀마다 밝기 최댓값이 threshold 를 넘은 양(excess)만 남기고 3x3 텐트로 흐린다. threshold ~
// threshold + knee 는 넘은 양을 제곱으로 늘리고 그 위는 기울기 1 로 이어 붙이며 색 비율은 지킨다. 1.0 이하 팔레트 색은
// 기본 threshold 에서 하나도 남지 않는다. 이 단계가 가장 가까운(1픽셀) 번짐이고 줄이는 단계들이 그 바깥을 맡는다
constexpr const char* kPrefilterFragment = R"(
in vec2 fragTexCoord;
in vec4 fragColor;
uniform sampler2D texture0;
uniform vec2 texelSize;
uniform float threshold;
uniform float knee;
out vec4 finalColor;

vec3 bright(float x, float y) {
    vec3 c = max(texture(texture0, fragTexCoord + vec2(x, y) * texelSize).rgb, vec3(0.0));
    float peak = max(c.r, max(c.g, c.b));
    float over = peak - threshold;
    float excess = over <= 0.0 ? 0.0 : (over < knee ? over * over / (2.0 * knee) : over - 0.5 * knee);
    return c * (excess / max(peak, 1e-4));
}

void main() {
    vec3 c = bright(0.0, 0.0) * 4.0;
    c += (bright(-1.0, 0.0) + bright(1.0, 0.0) + bright(0.0, -1.0) + bright(0.0, 1.0)) * 2.0;
    c += bright(-1.0, -1.0) + bright(1.0, -1.0) + bright(-1.0, 1.0) + bright(1.0, 1.0);
    finalColor = vec4(c / 16.0, 1.0);
}
)";

// 절반 크기로 줄이는 13탭 필터(Jimenez 2014). 선형 샘플링 탭을 원본 텍셀 단위로 놓는다
constexpr const char* kDownsampleFragment = R"(
in vec2 fragTexCoord;
in vec4 fragColor;
uniform sampler2D texture0;
uniform vec2 texelSize;
out vec4 finalColor;

vec3 tap(float x, float y) { return texture(texture0, fragTexCoord + vec2(x, y) * texelSize).rgb; }

void main() {
    vec3 corners = tap(-2.0, 2.0) + tap(2.0, 2.0) + tap(-2.0, -2.0) + tap(2.0, -2.0);
    vec3 edges = tap(0.0, 2.0) + tap(-2.0, 0.0) + tap(2.0, 0.0) + tap(0.0, -2.0);
    vec3 inner = tap(-1.0, 1.0) + tap(1.0, 1.0) + tap(-1.0, -1.0) + tap(1.0, -1.0);
    vec3 c = tap(0.0, 0.0) * 0.125 + corners * 0.03125 + edges * 0.0625 + inner * 0.125;
    finalColor = vec4(c, 1.0);
}
)";

// 한 단계 작은 버퍼를 3x3 텐트 필터로 키운다. 알파가 scatter 라 알파 블렌딩으로 대상 단계와 섞인다
constexpr const char* kUpsampleFragment = R"(
in vec2 fragTexCoord;
in vec4 fragColor;
uniform sampler2D texture0;
uniform vec2 texelSize;
uniform float scatter;
out vec4 finalColor;

vec3 tap(float x, float y) { return texture(texture0, fragTexCoord + vec2(x, y) * texelSize).rgb; }

void main() {
    vec3 c = tap(0.0, 0.0) * 4.0;
    c += (tap(-1.0, 0.0) + tap(1.0, 0.0) + tap(0.0, -1.0) + tap(0.0, 1.0)) * 2.0;
    c += tap(-1.0, -1.0) + tap(1.0, -1.0) + tap(-1.0, 1.0) + tap(1.0, 1.0);
    finalColor = vec4(c / 16.0, scatter);
}
)";

// 최종 패스. 색수차가 켜져 있으면 R·B 채널을 가운데에서 바깥·안쪽으로 옮긴 위치에서 읽는다(G 는 제자리).
// 비네트를 곱하고 채널마다 [0, 1] 로 자르고 sRGB 로 바꾼 뒤, LUT 가 있으면(lutSize > 0) 그 값을 LUT 로 바꾼 값과 섞는다.
// 8비트로 줄일 때 생기는 블룸 그러데이션의 띠는 1 LSB 미만의 고정 패턴 노이즈로 흩고 셰이더가 직접 8비트 단계로 반올림한다. 노이즈 폭은 반 LSB 에서 RGBA16F 왕복 오차를 뺀 것보다 작아서
// 팔레트 색은 원래 8비트 값 그대로다. GPU 가 반정밀도로 쓸 때 0 쪽으로 버리면 왕복 오차가 팔레트 색에서 0.08 LSB 까지 난다.
// LUT 는 칸 여덟 개를 texelFetch 로 읽어 직접 삼선형 보간한다. 하드웨어 선형 필터는 가중치 정밀도가 구현마다 달라
// 항등 LUT 가 8비트 값을 그대로 돌려준다고 기대할 수 없다
constexpr const char* kCompositeFragment = R"(
in vec2 fragTexCoord;
in vec4 fragColor;
uniform sampler2D texture0;
uniform sampler2D bloomTexture;
uniform float bloomIntensity;
uniform vec2 sourceTexel;
uniform float aberration;
uniform float vignette;
uniform sampler2D colorLut;
uniform int lutSize;
uniform float lutAmount;
out vec4 finalColor;

vec3 linearToSrgb(vec3 c) {
    return mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(vec3(0.0031308), c));
}

vec3 lutCell(int r, int g, int b) {
    return texelFetch(colorLut, ivec2(b * lutSize + r, g), 0).rgb;
}

vec3 gradeColor(vec3 srgb) {
    float last = float(lutSize - 1);
    vec3 p = srgb * last;
    vec3 base = min(floor(p), vec3(last - 1.0));
    vec3 f = p - base;
    ivec3 i = ivec3(base);
    vec3 c00 = mix(lutCell(i.r, i.g, i.b), lutCell(i.r + 1, i.g, i.b), f.r);
    vec3 c10 = mix(lutCell(i.r, i.g + 1, i.b), lutCell(i.r + 1, i.g + 1, i.b), f.r);
    vec3 c01 = mix(lutCell(i.r, i.g, i.b + 1), lutCell(i.r + 1, i.g, i.b + 1), f.r);
    vec3 c11 = mix(lutCell(i.r, i.g + 1, i.b + 1), lutCell(i.r + 1, i.g + 1, i.b + 1), f.r);
    return mix(mix(c00, c10, f.g), mix(c01, c11, f.g), f.b);
}

vec3 sceneAt(vec2 uv) {
    vec3 c = texture(texture0, uv).rgb;
    if (bloomIntensity > 0.0) {
        c += texture(bloomTexture, uv).rgb * bloomIntensity;
    }
    return c;
}

void main() {
    vec3 c;
    if (aberration > 0.0) {
        vec2 shift = (fragTexCoord - 0.5) * 2.0 * aberration * sourceTexel;
        c = vec3(sceneAt(fragTexCoord + shift).r, sceneAt(fragTexCoord).g, sceneAt(fragTexCoord - shift).b);
    } else {
        c = sceneAt(fragTexCoord);
    }
    if (vignette > 0.0) {
        vec2 v = fragTexCoord * 2.0 - 1.0;
        float r2 = dot(v, v) * 0.5;
        c *= 1.0 - vignette * r2 * r2;
    }
    vec3 srgb = linearToSrgb(clamp(c, 0.0, 1.0));
    if (lutSize > 0) {
        srgb = mix(srgb, gradeColor(srgb), lutAmount);
    }
    float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    srgb = floor(srgb * 255.0 + 0.5 + (noise - 0.5) * 0.8) / 255.0;
    finalColor = vec4(clamp(srgb, 0.0, 1.0), 1.0);
}
)";

void SetFloat(Shader shader, int loc, float value) { SetShaderValue(shader, loc, &value, SHADER_UNIFORM_FLOAT); }

void SetTexelSize(Shader shader, int loc, const Texture2D& src) {
    const float texel[2] = {1.0f / static_cast<float>(src.width), 1.0f / static_cast<float>(src.height)};
    SetShaderValue(shader, loc, texel, SHADER_UNIFORM_VEC2);
}

}  // namespace

ColorLut::~ColorLut() { Unload(); }

bool ColorLut::Load(const std::filesystem::path& assetRoot, std::string_view relPath, std::string& error) {
    const std::string name(relPath);
    const std::string path = (assetRoot / std::filesystem::path(name)).string();
    const std::optional<std::vector<uint8_t>> bytes = LoadAssetBytes(path.c_str());
    if (!bytes || bytes->empty()) {
        error = "색 보정 LUT(" + name + ")를 열 수 없다";
        return false;
    }
    Image image = LoadImageFromMemory(".png", bytes->data(), static_cast<int>(bytes->size()));
    if (image.data == nullptr) {
        error = "색 보정 LUT(" + name + ")를 디코딩하지 못했다";
        return false;
    }
    std::string reason;
    const bool loaded = LoadFromImage(image, reason);
    UnloadImage(image);
    if (!loaded) {
        error = "색 보정 LUT(" + name + "): " + reason;
    }
    return loaded;
}

bool ColorLut::LoadFromImage(const Image& image, std::string& error) {
    const int n = image.height;
    if (image.data == nullptr || n < kColorLutMinSize || n > kColorLutMaxSize || image.width != n * n) {
        error = "크기 " + std::to_string(image.width) + "x" + std::to_string(image.height) +
                " 가 스트립 규칙(가로 N*N, 세로 N, N 은 " + std::to_string(kColorLutMinSize) + " ~ " +
                std::to_string(kColorLutMaxSize) + ")에 맞지 않는다";
        return false;
    }
    Image rgba = ImageCopy(image);
    ImageFormat(&rgba, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    const Texture2D texture = LoadTextureFromImage(rgba);
    UnloadImage(rgba);
    if (texture.id == 0) {
        error = "텍스처를 만들지 못했다";
        return false;
    }
    SetTextureFilter(texture, TEXTURE_FILTER_POINT);
    SetTextureWrap(texture, TEXTURE_WRAP_CLAMP);
    Unload();
    texture_ = texture;
    size_ = n;
    return true;
}

void ColorLut::Unload() {
    if (texture_.id != 0) {
        UnloadTexture(texture_);
    }
    texture_ = {};
    size_ = 0;
}

Image GenColorLutIdentity(int size) {
    size = std::clamp(size, kColorLutMinSize, kColorLutMaxSize);
    const int width = size * size;
    Image image = GenImageColor(width, size, BLACK);
    auto* pixels = static_cast<Color*>(image.data);
    const int last = size - 1;
    auto level = [last](int i) { return static_cast<unsigned char>((i * 510 + last) / (2 * last)); };
    for (int g = 0; g < size; ++g) {
        for (int b = 0; b < size; ++b) {
            for (int r = 0; r < size; ++r) {
                pixels[static_cast<size_t>(g) * width + b * size + r] = {level(r), level(g), level(b), 255};
            }
        }
    }
    return image;
}

RenderTexture2D LoadHdrTarget(int width, int height) {
    RenderTexture2D target{};
    target.texture.id = rlLoadTexture(nullptr, width, height, RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16, 1);
    target.texture.width = width;
    target.texture.height = height;
    target.texture.mipmaps = 1;
    target.texture.format = PIXELFORMAT_UNCOMPRESSED_R16G16B16A16;
    target.id = rlLoadFramebuffer();
    rlFramebufferAttach(target.id, target.texture.id, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
    if (target.texture.id == 0 || target.id == 0 || !rlFramebufferComplete(target.id)) {
        TraceLog(LOG_FATAL, "POSTFX: failed to create an RGBA16F %dx%d target", width, height);
    }
    // 필터 너비만큼 가장자리 밖을 읽으므로 반복하지 않고 가장자리 텍셀을 늘인다
    SetTextureWrap(target.texture, TEXTURE_WRAP_CLAMP);
    return target;
}

void UnloadHdrTarget(RenderTexture2D& target) {
    if (target.id > 0) {
        rlUnloadFramebuffer(target.id);
    }
    if (target.texture.id > 0) {
        rlUnloadTexture(target.texture.id);
    }
    target = {};
}

PostFxPipeline::PostFxPipeline(int width, int height, const PostFxSettings& settings)
    : settings_(settings),
      prefilter_(LoadSceneShader(kPrefilterFragment, "bloom prefilter")),
      downsample_(LoadSceneShader(kDownsampleFragment, "bloom downsample")),
      upsample_(LoadSceneShader(kUpsampleFragment, "bloom upsample")),
      composite_(LoadSceneShader(kCompositeFragment, "composite")) {
    full_ = LoadHdrTarget(width, height);
    SetTextureFilter(full_.texture, TEXTURE_FILTER_BILINEAR);
    int w = width;
    int h = height;
    for (int i = 0; i < kMaxBloomLevels; ++i) {
        w = std::max(1, w / 2);
        h = std::max(1, h / 2);
        mips_.push_back(LoadHdrTarget(w, h));
        SetTextureFilter(mips_.back().texture, TEXTURE_FILTER_BILINEAR);
        if (std::min(w, h) <= 1) {
            break;
        }
    }
    thresholdLoc_ = GetShaderLocation(prefilter_, "threshold");
    kneeLoc_ = GetShaderLocation(prefilter_, "knee");
    prefilterTexelLoc_ = GetShaderLocation(prefilter_, "texelSize");
    downTexelLoc_ = GetShaderLocation(downsample_, "texelSize");
    upTexelLoc_ = GetShaderLocation(upsample_, "texelSize");
    scatterLoc_ = GetShaderLocation(upsample_, "scatter");
    bloomTextureLoc_ = GetShaderLocation(composite_, "bloomTexture");
    bloomIntensityLoc_ = GetShaderLocation(composite_, "bloomIntensity");
    sourceTexelLoc_ = GetShaderLocation(composite_, "sourceTexel");
    aberrationLoc_ = GetShaderLocation(composite_, "aberration");
    vignetteLoc_ = GetShaderLocation(composite_, "vignette");
    colorLutLoc_ = GetShaderLocation(composite_, "colorLut");
    lutSizeLoc_ = GetShaderLocation(composite_, "lutSize");
    lutAmountLoc_ = GetShaderLocation(composite_, "lutAmount");
}

PostFxPipeline::~PostFxPipeline() {
    for (RenderTexture2D& mip : mips_) {
        UnloadHdrTarget(mip);
    }
    UnloadHdrTarget(full_);
    UnloadShader(composite_);
    UnloadShader(upsample_);
    UnloadShader(downsample_);
    UnloadShader(prefilter_);
}

// src 전체를 dst 전체에 늘려 그린다. 렌더 텍스처는 GL 원점이 아래라 원본 높이를 음수로 주면 방향이 그대로 이어진다
void PostFxPipeline::DrawPass(RenderTexture2D& dst, const Texture2D& src, Shader shader) const {
    BeginTextureMode(dst);
    BeginShaderMode(shader);
    DrawTexturePro(src, {0.0f, 0.0f, static_cast<float>(src.width), -static_cast<float>(src.height)},
                   {0.0f, 0.0f, static_cast<float>(dst.texture.width), static_cast<float>(dst.texture.height)},
                   {0.0f, 0.0f}, 0.0f, WHITE);
    EndShaderMode();
    EndTextureMode();
}

void PostFxPipeline::UpdateBloom(const Texture2D& scene) {
    if (!BloomActive()) {
        return;
    }
    // 밝게 남기기·줄이기 패스는 알파 1 로 대상을 덮어쓰고, 키우기 패스는 알파(scatter)로 대상 단계와 섞는다
    rlDisableColorBlend();
    SetFloat(prefilter_, thresholdLoc_, settings_.bloomThreshold);
    SetFloat(prefilter_, kneeLoc_, std::max(0.0f, settings_.bloomKnee));
    SetTexelSize(prefilter_, prefilterTexelLoc_, scene);
    DrawPass(full_, scene, prefilter_);
    const Texture2D* src = &full_.texture;
    for (RenderTexture2D& mip : mips_) {
        SetTexelSize(downsample_, downTexelLoc_, *src);
        DrawPass(mip, *src, downsample_);
        src = &mip.texture;
    }
    rlEnableColorBlend();
    BeginBlendMode(BLEND_ALPHA);
    SetFloat(upsample_, scatterLoc_, std::clamp(settings_.bloomScatter, 0.0f, 1.0f));
    for (size_t i = mips_.size(); i > 0; --i) {
        RenderTexture2D& dst = i == 1 ? full_ : mips_[i - 2];
        SetTexelSize(upsample_, upTexelLoc_, mips_[i - 1].texture);
        DrawPass(dst, mips_[i - 1].texture, upsample_);
    }
    EndBlendMode();
}

void PostFxPipeline::Composite(const Texture2D& scene, Rectangle dst, float aberration, const ColorLut* lut) const {
    const float lutAmount = std::clamp(settings_.colorLutAmount, 0.0f, 1.0f);
    const int lutSize = lut != nullptr && lut->IsLoaded() && lutAmount > 0.0f ? lut->Size() : 0;
    BeginShaderMode(composite_);
    // 추가 샘플러는 raylib 이 다음 배치를 보낼 때 묶고 지우므로 셰이더를 켠 뒤 그리기 바로 앞에 건다.
    // LUT 를 쓰지 않으면 묶지 않는다(셰이더가 lutSize 0 이면 읽지 않는다)
    SetShaderValueTexture(composite_, bloomTextureLoc_, BloomTexture());
    if (lutSize > 0) {
        SetShaderValueTexture(composite_, colorLutLoc_, lut->StripTexture());
    }
    SetFloat(composite_, bloomIntensityLoc_, BloomActive() ? settings_.bloomIntensity : 0.0f);
    SetTexelSize(composite_, sourceTexelLoc_, scene);
    SetFloat(composite_, aberrationLoc_, std::max(0.0f, aberration));
    SetFloat(composite_, vignetteLoc_, std::clamp(settings_.vignette, 0.0f, 1.0f));
    SetShaderValue(composite_, lutSizeLoc_, &lutSize, SHADER_UNIFORM_INT);
    SetFloat(composite_, lutAmountLoc_, lutAmount);
    DrawTexturePro(scene, {0.0f, 0.0f, static_cast<float>(scene.width), -static_cast<float>(scene.height)}, dst,
                   {0.0f, 0.0f}, 0.0f, WHITE);
    EndShaderMode();
}

}  // namespace framework
