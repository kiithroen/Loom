#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "raylib.h"

namespace framework {

// HDR 캔버스의 후처리 설정. 블룸은 밝기 최댓값이 threshold 를 넘은 양만 번지게 하고, threshold ~ threshold + knee
// 구간은 넘은 양을 제곱으로 부드럽게 늘린다. scatter 는 0 이면 좁게, 1 에 가까울수록 넓게 번진다.
// vignette 는 출력 사각형 모서리의 어둡기(0 ~ 1, 0 이면 끈다)이고, colorLutAmount 는 색 보정 LUT(ColorLut)를 섞는 비율(0 ~ 1)이다
struct PostFxSettings {
    bool bloom = true;
    float bloomIntensity = 0.6f;
    float bloomThreshold = 1.0f;
    float bloomKnee = 0.5f;
    float bloomScatter = 0.65f;
    float vignette = 0.0f;
    float colorLutAmount = 1.0f;
};

// 색 보정 LUT 한 변의 칸 수 범위. 가장 큰 스트립도 GLES·WebGL 이 보장하는 텍스처 폭 안에 든다
inline constexpr int kColorLutMinSize = 2;
inline constexpr int kColorLutMaxSize = 32;

// 색 보정 LUT: 3D 색 표를 가로로 펼친 스트립 그림이다. 한 변이 N 칸이면 그림은 가로 N*N, 세로 N 이고, 왼쪽부터 N 칸 폭 조각 N 개가
// B = 0 ~ 1 순서로 놓인다. 조각 안에서 가로가 R(왼쪽이 0), 세로가 G(위쪽이 0)다. 입력과 출력은 모두 sRGB 값이다.
// 포인트 필터 RGBA8 텍스처로 올리고 최종 패스가 칸 사이를 직접 삼선형 보간한다. N 이 16 이면 칸 간격이 8비트 17 단계라
// 항등 LUT 가 8비트 값을 그대로 돌려준다
class ColorLut {
public:
    ColorLut() = default;
    ~ColorLut();
    ColorLut(const ColorLut&) = delete;
    ColorLut& operator=(const ColorLut&) = delete;

    // relPath(예: "Assets/grade.png")를 에셋 뿌리 assetRoot(GameAssetRoot) 아래에서 읽는다. 실패하면 돌던 텍스처를 그대로 두고
    // false 다. 창(GL 문맥)이 있어야 한다
    bool Load(const std::filesystem::path& assetRoot, std::string_view relPath, std::string& error);
    // image 를 올린다. 크기가 스트립 규칙(가로 N*N, 세로 N, N 은 kColorLutMinSize ~ kColorLutMaxSize)에 맞지 않으면 돌던 텍스처를
    // 그대로 두고 false 다
    bool LoadFromImage(const Image& image, std::string& error);
    void Unload();
    bool IsLoaded() const { return texture_.id != 0; }
    // 한 변의 칸 수 N. 올리지 않았으면 0 이다
    int Size() const { return size_; }
    const Texture2D& StripTexture() const { return texture_; }

private:
    Texture2D texture_{};
    int size_ = 0;
};

// 한 변 size 칸의 항등 LUT 스트립(RGBA8). 칸 값은 i * 255 / (size - 1) 을 반올림한 것이다. 다 쓰면 UnloadImage 한다
Image GenColorLutIdentity(int size);

// RGBA16F 텍스처 하나를 붙인 프레임버퍼(깊이 첨부 없음). 만들지 못하면 멈춘다(그래픽 기준을 통과했으면 만들 수 있어야 한다)
RenderTexture2D LoadHdrTarget(int width, int height);
void UnloadHdrTarget(RenderTexture2D& target);

// HDR 캔버스의 후처리. 씬 버퍼에서 블룸을 만들고(UpdateBloom), 화면 해상도에서 씬과 블룸을 합쳐 채널마다 [0, 1] 로 자르고
// sRGB 로 바꾼다(Composite). 톤매핑 곡선은 두지 않는다: 1.0 이하 팔레트 색은 그대로 나오고, 1.0 을 넘는 색은 채널이
// 하나씩 차올라 흰색 쪽으로 간다(주황 → 노랑 → 흰색). 블룸은 밝은 부분만 남겨 씬 크기에서 한 번 흐린 버퍼를 절반씩 줄여 가며 흐리고, 가장 작은
// 단계부터 키워 가며 scatter 비율로 섞어 씬 크기 버퍼 하나에 모은다. 메인 스레드에서만 쓴다
class PostFxPipeline {
public:
    PostFxPipeline(int width, int height, const PostFxSettings& settings);
    ~PostFxPipeline();
    PostFxPipeline(const PostFxPipeline&) = delete;
    PostFxPipeline& operator=(const PostFxPipeline&) = delete;

    void SetSettings(const PostFxSettings& settings) { settings_ = settings; }
    const PostFxSettings& Settings() const { return settings_; }
    bool BloomActive() const { return settings_.bloom && settings_.bloomIntensity > 0.0f; }

    // scene 에서 블룸을 다시 만든다. 캔버스 패스 밖에서 부른다
    void UpdateBloom(const Texture2D& scene);
    // 지금 그리는 대상의 dst 사각형에 씬 + 블룸 × 세기를 [0, 1] 로 자르고 sRGB 로 바꿔 그린다. 씬은 포인트, 블룸은 선형 샘플링이다.
    // aberration 은 색수차 세기(씬 픽셀)이고 0 이면 끈다: 화면 가운데는 그대로이고, 가운데에서 멀어질수록 비례해 R 은 바깥쪽,
    // B 는 안쪽 위치의 씬 + 블룸을 읽어 화면 가장자리 가운데에서 aberration 픽셀만큼 어긋난다.
    // 비네트는 자르기 전 선형 값에 1 - vignette × r⁴ 를 곱한다. r² 은 dst 안 위치를 가운데 0, 가장자리 ±1 로 잰 (x² + y²) / 2 라
    // 모서리에서 1 - vignette 다(CRT 출력의 비네트와 같은 식). lut 가 올라와 있으면 sRGB 로 바꾼 값을 LUT 로 바꾼 값과
    // colorLutAmount 비율로 섞는다. lut 는 그리는 동안만 쓰고 갖지 않는다
    void Composite(const Texture2D& scene, Rectangle dst, float aberration = 0.0f, const ColorLut* lut = nullptr) const;
    // 모은 블룸(씬 크기, 선형 값)
    const Texture2D& BloomTexture() const { return full_.texture; }

private:
    void DrawPass(RenderTexture2D& dst, const Texture2D& src, Shader shader) const;

    PostFxSettings settings_;
    RenderTexture2D full_{};
    std::vector<RenderTexture2D> mips_;
    Shader prefilter_{};
    Shader downsample_{};
    Shader upsample_{};
    Shader composite_{};
    int thresholdLoc_ = -1;
    int kneeLoc_ = -1;
    int prefilterTexelLoc_ = -1;
    int downTexelLoc_ = -1;
    int upTexelLoc_ = -1;
    int scatterLoc_ = -1;
    int bloomTextureLoc_ = -1;
    int bloomIntensityLoc_ = -1;
    int sourceTexelLoc_ = -1;
    int aberrationLoc_ = -1;
    int vignetteLoc_ = -1;
    int colorLutLoc_ = -1;
    int lutSizeLoc_ = -1;
    int lutAmountLoc_ = -1;
};

}  // namespace framework
