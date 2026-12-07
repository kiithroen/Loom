#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Framework/Crt.h"
#include "Framework/Input.h"
#include "Framework/Options.h"
#include "Framework/PostFx.h"
#include "Loom/RuntimeTools.h"
#include "raylib.h"

namespace framework {

// 화면 터치 버튼(D패드·A·B·C·S·일시정지) 표시 방식. OnFirstTouch 는 첫 터치가 들어온 뒤부터 켠다(웹 빌드 하나를 PC·모바일 브라우저가 함께 쓴다).
// Auto 는 플랫폼 기본값이다: 안드로이드 On, 웹 OnFirstTouch, 데스크톱 Off. 켜져 있는 동안 마우스 버튼은 공격·가드로 읽지 않는다
enum class TouchOverlay { Off, On, OnFirstTouch, Auto };

struct AppConfig {
    std::string title = "Loom Game";
    // 저장 폴더 이름(Framework/Storage.h). 비우면 저장하지 않는다(공통 옵션도 실행 중에만 남는다)
    std::string storageId;
    int virtualWidth = 320;
    int virtualHeight = 180;
    // UI 레이어 배율. 0 보다 크면 가상 해상도의 이 배수 크기 UI 레이어(Canvas::SetUiScale)를 만들고 캔버스를 다시 그릴 때마다
    // onUiRender 로 그린다. 글자·HUD 를 게임 픽셀보다 촘촘하게 그릴 때 쓴다
    int uiScale = 0;
    int initialScale = 3;
    int tickRate = 60;
    TouchOverlay touchOverlay = TouchOverlay::Auto;
    Color letterboxColor = {12, 12, 16, 255};
    // 캔버스를 HDR 선형 버퍼(RGBA16F)로 그린다(Framework/SceneShader.h). 게임은 ClearBackground 대신 ClearCanvas 로 지운다
    bool hdr = false;
    // HDR 캔버스의 블룸(Framework/PostFx.h). 실행 중에는 Canvas::SetPostFx 로 바꾼다
    PostFxSettings postFx;
    // LDR 캔버스의 CRT 출력(Framework/Crt.h). HDR 캔버스에서는 쓰지 않는다. 실행 중에는 Canvas::SetCrt 로 바꾼다
    CrtSettings crt;
};

class Canvas;
class SceneShaders;

// 게임 앱이 프레임워크 루프에 연결하는 수명주기 콜백
struct AppHooks {
    // 저장 파일을 다 불러온 뒤(IsStorageReady) 첫 프레임에서 한 번 부른다. 여기서 저장 파일을 읽어도 된다
    std::function<void()> onInit;
    // 앱이 화면에서 내려갈 때(웹 탭 숨김, 안드로이드 포커스 잃음) 부른다. 그동안은 프레임이 돌지 않으므로 게임은 여기서
    // 일시정지 화면으로 가고 BGM 을 멈춘다. 돌아왔을 때 자동으로 재개하지 않는다
    std::function<void()> onSuspend;
    std::function<void(const InputState&)> onTick;
    std::function<void(int virtualWidth, int virtualHeight)> onRender;
    // AppConfig::uiScale 가 0 보다 크면 onRender 바로 뒤에 UI 레이어(가상 해상도 × uiScale)에 그린다. 투명으로 지운 뒤 부른다
    std::function<void(int uiWidth, int uiHeight)> onUiRender;
    std::function<void(Canvas&)> onOverlayRender;
    std::function<bool()> shouldBlockMouse;
    std::function<bool()> shouldBlockKeyboard;
    std::function<void()> onShutdown;
};

// 고정 저해상도 RenderTexture2D 에 그리고 정수 스케일링(또는 화면비를 지킨 늘이기)과 레터박스로 창에 출력한다.
// hdr 이면 색 버퍼가 RGBA16F 선형 값이고, Begin ~ End 동안 표준 스프라이트 셰이더로 그린다. End 뒤 ApplyPostFx 로 블룸을
// 만들고, 출력할 때 최종 패스가 블룸을 더해 채널별 클램프와 sRGB 변환을 한다. LDR 캔버스는 CRT 를 켜면 CRT 패스로 출력한다.
// UI 레이어를 켜면 출력할 때 캔버스(후처리·CRT·색수차까지) 위에 같은 출력 사각형으로 덮는다
class Canvas {
public:
    Canvas(int width, int height, bool hdr = false, const PostFxSettings& postFx = {});
    ~Canvas();

    Canvas(const Canvas&) = delete;
    Canvas& operator=(const Canvas&) = delete;

    void Begin();
    void End();
    // 캔버스를 다시 그렸거나 후처리 설정이 바뀌었으면 블룸을 다시 만든다. 렌더 텍스처 모드 밖에서 출력 전에 부른다
    void ApplyPostFx();
    bool PostFxPending() const { return postFx_ != nullptr && bloomDirty_; }
    void SetPostFx(const PostFxSettings& settings);
    const PostFxSettings& CurrentPostFx() const { return postFxSettings_; }
    // LDR 캔버스의 CRT 출력 설정. HDR 캔버스는 저장만 하고 쓰지 않는다. 다음 출력부터 적용한다
    void SetCrt(const CrtSettings& settings);
    const CrtSettings& CurrentCrt() const { return crtSettings_; }
    bool CrtActive() const { return crt_ != nullptr && crtSettings_.enabled; }
    // HDR 캔버스 출력의 색수차 세기(캔버스 픽셀, PostFxPipeline::Composite). 0 이면 끈다. LDR 캔버스는 저장만 하고 쓰지 않는다.
    // 다음 출력부터 적용한다
    void SetAberration(float canvasPixels) { aberration_ = canvasPixels > 0.0f ? canvasPixels : 0.0f; }
    float Aberration() const { return aberration_; }
    void Present(Color letterboxColor, bool integerScaling) const;
    // 지금 그리는 대상(창이나 렌더 텍스처)의 targetWidth x targetHeight 영역에 레터박스를 칠하고 캔버스를 가운데에 늘려 그린다.
    // integerScaling 이면 정수 배(대상이 캔버스보다 작으면 그대로 줄인다), 아니면 화면비를 지킨 채 가득 늘린다.
    // 출력 사각형의 왼쪽 위는 정수 픽셀로 내린다. 앱 창은 공통 옵션 GameOptions::integerScaling 을 따른다
    void PresentTo(int targetWidth, int targetHeight, Color letterboxColor, bool integerScaling) const;
    // 가상 해상도 화면 좌표를 실제 창 좌표에서 역변환해 마우스 조준 등에 사용한다. CRT 가 켜져 있으면 휜 화면을 따른다.
    // integerScaling 은 출력할 때와 같아야 한다(앱 창은 CurrentOptions().integerScaling)
    Vector2 ScreenToCanvas(Vector2 screenPos, bool integerScaling) const;

    // UI 레이어: 캔버스의 scale 배 크기 RGBA8(sRGB 값, 점 필터) 텍스처이고 만들 때 투명으로 지운다. 0 이하면 없앤다.
    // 같은 배율이면 아무 일도 하지 않는다. 다른 렌더 텍스처에 그리는 중에는 부르지 않는다
    void SetUiScale(int scale);
    int UiScale() const { return uiScale_; }
    // UI 레이어에 그리기를 시작한다(투명으로 지운다). 보통 알파 블렌딩으로 그리면 레이어에는 미리 곱한 알파로 쌓여서, 출력할 때
    // 반투명 UI 도 캔버스 위에 한 번 알파 블렌딩한 것과 같다. 그리는 동안 블렌드 모드를 바꾸지 않는다. UI 레이어가 없으면 아무 일도 하지 않는다
    void BeginUi();
    void EndUi();

    void SetRightReserved(int px) { rightReserved_ = px > 0 ? px : 0; }
    int RightReserved() const { return rightReserved_; }
    int Width() const { return width_; }
    int Height() const { return height_; }
    bool Hdr() const { return shaders_ != nullptr; }
    // 캔버스 색 버퍼. HDR 이면 RGBA16F 선형 값이다
    const Texture2D& ColorTexture() const { return target_.texture; }

private:
    Rectangle ComputeDestRect(int screenW, int screenH, bool integerScaling) const;

    int width_;
    int height_;
    int rightReserved_ = 0;
    RenderTexture2D target_{};
    std::unique_ptr<SceneShaders> shaders_;
    std::unique_ptr<PostFxPipeline> postFx_;
    PostFxSettings postFxSettings_;
    bool bloomDirty_ = false;
    std::unique_ptr<CrtFilter> crt_;
    CrtSettings crtSettings_;
    float aberration_ = 0.0f;
    int uiScale_ = 0;
    RenderTexture2D ui_{};
};

// 키보드·마우스(터치 오버레이 포함)는 디버그 UI 가 잡고 있을 때 따로 끌 수 있다. 게임패드는 항상 읽는다
InputState PollInput(bool touchOverlay, bool readKeyboard = true, bool readMouse = true);
void DrawTouchOverlay(int screenW, int screenH);
// 터치 버튼을 그리는 중이면 true 다. 게임이 화면 안내 문구를 키보드 대신 터치 버튼 기준으로 고를 때 쓴다
bool IsTouchOverlayActive();
std::optional<std::vector<uint8_t>> LoadAssetBytes(const char* path);
// 게임 에셋 폴더 하나를 loom::FolderReader 계약으로 읽는다. 데스크톱·웹은 loom::ReadFolderFiles 로 폴더를 직접 읽는다.
// 안드로이드는 APK 에셋을 순회할 수 없어 빌드가 이름 순서로 적어 둔 dir/manifest.txt 에서 확장자가 ext 인 파일을 그 순서로 읽는다
bool ReadAssetFolder(const std::filesystem::path& dir, std::string_view ext, std::string_view noun,
                     std::vector<loom::FolderFile>& files, std::string& error);
int RunApp(const AppConfig& config, AppHooks hooks);

// 지금 공통 옵션(Framework/Options.h). RunApp 이 onInit 전에 저장 파일 kOptionsFile 에서 읽어 적용한다.
// RunApp 밖에서는 기본값이다
const GameOptions& CurrentOptions();
// 옵션을 바로 적용하고(마스터 볼륨, 전체 화면, 블룸·CRT) 바뀌었으면 저장한다. 저장 파일의 다른 키는 남긴다.
// RunApp 의 훅 안에서 부른다. 데스크톱은 F11 로 전체 화면을 바꿔 같은 길로 저장한다
void SetOptions(const GameOptions& options);
OptionsSupport SupportedOptions();
// 실행 중인 앱 캔버스의 색수차 세기(Canvas::SetAberration). 게임이 캔버스를 그릴 때마다 지금 값을 넣는다(렌더 모드를 바꿔
// 캔버스를 새로 만들면 0 으로 돌아간다). RunApp 밖에서는 아무것도 하지 않는다
void SetAberration(float canvasPixels);

}  // namespace framework
