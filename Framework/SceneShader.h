#pragma once

#include <array>
#include <cmath>
#include <span>

#include "raylib.h"

namespace framework {

// sRGB 8비트 채널 값(0~1 로 나눈 것)을 선형 값으로 바꾼다. 셰이더의 srgbToLinear 와 같은 식이다
inline float SrgbToLinear(float c) {
    return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

// 표준 스프라이트 셰이더의 머티리얼. 색은 sRGB 8비트로 주고 셰이더가 선형으로 바꾼다.
// 픽셀 출력은 알베도 × 틴트 × (밝기 + 점광원 확산) + 이미시브 색 × 세기 + 림 라이트다. 1.0 을 넘는 값만 블룸으로 번지므로 팔레트 색은 밝기 1·세기 0
// 그대로 둔다. 밝기를 1 보다 크게 주면 스프라이트가 제 색으로 밝아져(픽셀아트의 색 단계가 남는다) 1.0 을 넘는 픽셀이 번진다.
// 이미시브는 모든 불투명 픽셀에 같은 색을 더한다. 스프라이트 일부만 빛나게 하려면 아틀라스의 발광 텍셀(SpriteGlow.h)을 쓴다.
// 외곽선은 세기가 0보다 클 때 DrawSprite 로 그린 스프라이트의 불투명 텍셀 상하좌우 바깥 한 텍셀에 외곽선 색 × 세기를 그린다.
// rim 이 0보다 크면 실루엣 둘레의 띠가 방향광(SetDirectionalLight)과 점광원(SetPointLights)을 받는다. 불투명 텍셀마다 5x5 이웃에서 가장 가까운 투명
// 텍셀까지 거리 d(텍셀 가운데 사이)를 재 띠 가중치 clamp(1 - (d - 1) / rimWidth, 0, 1)를 정하고(바깥 줄이 1, rimWidth 는 1 ~ 2),
// 불투명 이웃을 거리 제곱으로 나눠 더한 안쪽 방향의 반대를 바깥 노말로 본다. 그 노말이 빛이 오는 쪽을 향한 정도(코사인, 음수는 0)
// × 띠 가중치만큼 빛마다 색 × 세기(점광원은 거리 감쇠도 곱한다) × rim 을 더한다. 노말은 화면 미분으로 캔버스 방향으로 옮기므로 뒤집기·회전·확대를 따른다.
// 이웃은 텍스처에서 바로 읽으므로 림 라이트를 쓰는 스프라이트는 아틀라스에서 둘레 두 텍셀이 비어 있어야 한다(외곽선 패스에는 림을 더하지 않는다).
// diffuse 가 0보다 크면 픽셀이 점광원을 정면을 보는 평면처럼 받는다: 그 픽셀에 닿는 점광원 빛(색 × 세기 × 거리 감쇠)의 합 × diffuse 를
// 밝기에 더해 알베도 × 틴트에 곱한다(방향과 노말은 보지 않고 방향광은 받지 않는다). 어둡게 깐 배경을 빛 근처만 밝힐 때 쓴다
struct SpriteMaterial {
    float brightness = 1.0f;
    Color emissive = {0, 0, 0, 255};
    float emissiveIntensity = 0.0f;
    Color outline = {0, 0, 0, 255};
    float outlineIntensity = 0.0f;
    float rim = 0.0f;
    float rimWidth = 1.0f;
    float diffuse = 0.0f;
};

// 캔버스 전체에 하나 있는 가상 방향광. 림 라이트(SpriteMaterial::rim)만 이 빛을 받고 알베도는 그대로다.
// direction 은 빛이 나아가는 방향(캔버스 좌표, x 오른쪽·y 아래, 길이는 상관없다)이고 색은 sRGB 8비트, 세기는 선형 배율이다
struct DirectionalLight {
    Vector2 direction = {0.0f, 1.0f};
    Color color = {255, 255, 255, 255};
    float intensity = 0.0f;
};

// 캔버스 위 한 점에서 퍼지는 점광원. 림 라이트(SpriteMaterial::rim)와 확산(SpriteMaterial::diffuse)이 이 빛을 받는다.
// position 은 캔버스 픽셀 좌표(그리기 좌표와 같다), radius 는 빛이 닿는 거리(픽셀)다. 캔버스 픽셀 가운데까지 거리 d 에서
// 세기는 (1 - (d / radius)^2)^2 로 줄어 radius 에서 0 이 된다. 색은 sRGB 8비트, 세기는 선형 배율이다
struct PointLight {
    Vector2 position = {0.0f, 0.0f};
    float radius = 0.0f;
    Color color = {255, 255, 255, 255};
    float intensity = 0.0f;
};

// 한 캔버스 패스가 쓰는 점광원 수의 상한. 넘는 빛은 버린다
inline constexpr int kMaxPointLights = 8;

bool operator==(const SpriteMaterial& a, const SpriteMaterial& b);

// 공통 머리말(GLSL ES 3.00 / 데스크톱 330, GLES 는 highp)과 raylib 정점 셰이더에 fragment 를 붙여 셰이더를 만든다.
// 프래그먼트 셰이더는 fragTexCoord·fragColor 를 받고 finalColor 로 낸다. 만들지 못하면 멈춘다
Shader LoadSceneShader(const char* fragment, const char* name);

// HDR 캔버스(Canvas, AppConfig::hdr)의 스프라이트 셰이더. 캔버스 패스 동안 모든 raylib 그리기가 표준 스프라이트 셰이더를
// 거쳐 텍스처·정점 색을 선형으로 바꾼 뒤 RGBA16F 버퍼에 블렌딩한다. 출력은 PostFxPipeline 이 한다.
// 캔버스 패스 안에서 게임이 BeginShaderMode 를 쓰면 표준 셰이더가 풀리므로 머티리얼로 그린다. 메인 스레드에서만 쓴다
class SceneShaders {
public:
    SceneShaders();
    ~SceneShaders();
    SceneShaders(const SceneShaders&) = delete;
    SceneShaders& operator=(const SceneShaders&) = delete;

    // 캔버스 패스를 연다. 기본 머티리얼, 꺼진 방향광, 빈 점광원으로 되돌리고 이 묶음을 아래 자유 함수의 대상으로 둔다.
    // canvasHeight 는 그리는 렌더 텍스처의 높이(픽셀)다. 렌더 텍스처는 화면 y 가 위라 프래그먼트 위치를 캔버스 좌표로 뒤집는 데 쓴다
    void BeginScene(int canvasHeight);
    void EndScene();

    void SetMaterial(const SpriteMaterial& material);
    const SpriteMaterial& CurrentMaterial() const { return material_; }
    void SetLight(const DirectionalLight& light);
    void SetPointLights(std::span<const PointLight> lights);
    void DrawSprite(Texture2D texture, Rectangle src, Rectangle dst, Vector2 origin, float rotation, Color tint);

private:
    void UploadMaterial();
    void UploadLight();
    void UploadPointLights();
    void SetOutlinePass(bool on, Rectangle src);

    Shader sprite_{};
    int brightnessLoc_ = -1;
    int emissiveLoc_ = -1;
    int outlineLoc_ = -1;
    int spriteRectLoc_ = -1;
    int rimLoc_ = -1;
    int rimWidthLoc_ = -1;
    int diffuseLoc_ = -1;
    int lightDirLoc_ = -1;
    int lightColorLoc_ = -1;
    int canvasHeightLoc_ = -1;
    int pointLightsLoc_ = -1;
    int pointColorsLoc_ = -1;
    SpriteMaterial material_{};
    DirectionalLight light_{};
    std::array<PointLight, kMaxPointLights> points_{};
    int pointCount_ = 0;
};

// 아래 함수는 HDR 캔버스 패스(Canvas::Begin ~ End) 안에서 머티리얼을 쓴다. 패스 밖이나 LDR 캔버스에서는 머티리얼을 무시하고
// raylib 기본 그리기를 한다(SetSpriteMaterial 은 아무 일도 하지 않는다). 머티리얼 값은 셰이더 유니폼이라 바뀔 때마다
// 모아 둔 그리기를 먼저 보내므로(배치가 끊긴다) 같은 머티리얼끼리 모아 그린다
void SetSpriteMaterial(const SpriteMaterial& material);
void ResetSpriteMaterial();
// 지금 HDR 캔버스 패스의 방향광을 정한다. 캔버스 패스를 열 때마다 꺼진 빛(세기 0)으로 돌아가므로 프레임마다 정한다.
// 패스 밖이나 LDR 캔버스에서는 아무 일도 하지 않는다
void SetDirectionalLight(const DirectionalLight& light);
// 지금 HDR 캔버스 패스의 점광원을 앞에서부터 kMaxPointLights 개까지 정한다(나머지는 버린다). 캔버스 패스를 열 때마다
// 비워지므로 프레임마다 정한다. 패스 밖이나 LDR 캔버스에서는 아무 일도 하지 않는다
void SetPointLights(std::span<const PointLight> lights);
// DrawTexturePro 와 같다. 지금 머티리얼에 외곽선이 있으면 사각형을 한 텍셀씩 넓혀 그리고 src 바깥 텍셀은 투명으로 본다.
// 외곽선 스프라이트는 src 를 유니폼으로 넘기므로 하나씩 따로 그린다
void DrawSprite(Texture2D texture, Rectangle src, Rectangle dst, Vector2 origin, float rotation, Color tint);
// 지금 그리는 대상 전체를 color 로 지운다. HDR 캔버스에서는 ClearBackground 가 셰이더를 거치지 않아 sRGB 값이 선형 버퍼에
// 그대로 들어가므로, 블렌딩을 끄고 셰이더로 채운다. LDR 에서는 ClearBackground 다
void ClearCanvas(Color color);

}  // namespace framework
