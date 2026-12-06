#pragma once

#include <vector>

#include "raylib.h"

namespace framework {

// 최종 패스의 톤매핑. 입력은 선형 HDR 값, 출력은 [0, 1] 선형 값이다
enum class ToneMap {
    // 밝기 최댓값이 1.0 이하인 색은 그대로 둔다(팔레트 색이 바뀌지 않는다). 넘는 색은 색 비율을 지킨 채 최댓값을 1.0 으로
    // 맞추고, 넘친 양만큼 Khronos PBR Neutral 의 채도 감소 식으로 흰색 쪽으로 민다
    NeutralHighlights,
    // Khronos PBR Neutral 원래 식. 1.0 이하 색도 조금 바뀐다
    PbrNeutral,
    // 채널마다 [0, 1] 로 자른다(기본값). 1.0 을 넘는 색은 채널이 하나씩 차올라 흰색 쪽으로 간다
    None,
};

// HDR 캔버스의 블룸·톤매핑 설정. 블룸은 밝기 최댓값이 threshold 를 넘은 양만 번지게 하고, threshold ~ threshold + knee
// 구간은 넘은 양을 제곱으로 부드럽게 늘린다. scatter 는 0 이면 좁게, 1 에 가까울수록 넓게 번진다
struct PostFxSettings {
    bool bloom = true;
    float bloomIntensity = 0.6f;
    float bloomThreshold = 1.0f;
    float bloomKnee = 0.5f;
    float bloomScatter = 0.65f;
    ToneMap toneMap = ToneMap::None;
};

// RGBA16F 텍스처 하나를 붙인 프레임버퍼(깊이 첨부 없음). 만들지 못하면 멈춘다(그래픽 기준을 통과했으면 만들 수 있어야 한다)
RenderTexture2D LoadHdrTarget(int width, int height);
void UnloadHdrTarget(RenderTexture2D& target);

// HDR 캔버스의 후처리. 씬 버퍼에서 블룸을 만들고(UpdateBloom), 화면 해상도에서 씬과 블룸을 합쳐 톤매핑과 sRGB 변환을
// 한 번에 한다(Composite). 블룸은 밝은 부분만 남겨 씬 크기에서 한 번 흐린 버퍼를 절반씩 줄여 가며 흐리고, 가장 작은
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
    // 지금 그리는 대상의 dst 사각형에 씬 + 블룸 × 세기를 톤매핑하고 sRGB 로 바꿔 그린다. 씬은 포인트, 블룸은 선형 샘플링이다
    void Composite(const Texture2D& scene, Rectangle dst) const;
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
    int toneMapLoc_ = -1;
};

}  // namespace framework
