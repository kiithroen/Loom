# 계층 구조

Loom 기반 레트로 게임 프로젝트는 단방향 의존성을 갖는 3계층으로 나눈다.

```mermaid
flowchart TD
    Game["3계층: 게임 (앱)"] --> Framework["2계층: raylib 게임 프레임워크"]
    Framework --> Core["1계층: Loom::Core"]
    Framework --> Raylib["raylib (PC · 웹 · 안드로이드)"]
```

## 계층별 역할과 경계

| 계층 | 구성 | 책임 | 의존성 제약 |
|---|---|---|---|
| **1계층: `Loom::Core`** | 렉서, 파서, 컴파일러, VM, 스케줄러, 직렬화 | 스크립트 컴파일·실행, 결정적 틱 스케줄링, 호스트 바인딩 | 외부 의존성·예외·파일시스템 의존 0. 상위 계층 참조 금지 |
| **2계층: 게임 프레임워크** | 플랫폼 셸 + 공통 런타임 | 3플랫폼 실행 루프, 가상 해상도 캔버스, 입력·오디오·리소스, `Loom::Core` 통합 | `Loom::Core` 와 타이트하게 결합. 게임별 로직 포함 금지 |
| **3계층: 게임 (앱)** | 게임 규칙, 전용 호스트 동사, 에셋, `.loom` 스크립트 | 스테이지·전투·UI·연출 구현 | 프레임워크가 제공하는 루프와 추상화 위에서만 동작 |

## 2계층 내부 분리: 플랫폼 셸 / 공통 런타임

2계층은 `Loom::Core` 와 밀접하게 붙되, 테스트와 3플랫폼 이식성을 위해 내부를 둘로 나눈다. Loom 쪽(`loom_core`·`loom_runtime`)은 스크립트 컴파일·실행과 개발 도구만 갖는 순수 스크립트 계층이고, 게임 오브젝트(스크립트 인스턴스와의 수명 대응)는 게임 쪽 `Framework/` 에 둔다. `Framework/` 는 샘플 게임들이 같이 쓰고, 게임 폴더를 포함 경로로 열지 않는다.

- **플랫폼 셸 (raylib)**: 2D 가상 해상도 캔버스만 다룬다. 3D(카메라, 모델 로드)는 3D 게임을 시작할 때 그 게임에 필요한 것만 올린다
  - 고정 저해상도 `RenderTexture2D`(`TEXTURE_FILTER_POINT`) 기반 가상 해상도 캔버스 및 정수 스케일링/레터박스 출력. 정수 배율은 화면(기기) 픽셀 기준이다. 웹은 raylib 5.5 가 캔버스 버퍼를 CSS 픽셀 크기로 잡으므로 창 크기 조절을 raylib(`FLAG_WINDOW_RESIZABLE`) 대신 매 프레임 `SyncWebCanvas` 가 한다: 표시 크기는 창 안쪽 크기(CSS), 버퍼는 그 기기 픽셀 크기(`ResizeObserver` 의 `device-pixel-content-box` 로 반올림을 보정, 없으면 CSS 크기 x `devicePixelRatio`)로 맞추고 `SetWindowSize` 로 raylib 에 알린다
  - 그래픽 기준(`Framework/GraphicsBaseline.h`): 데스크톱 OpenGL 3.3, 안드로이드 OpenGL ES 3.1, 웹 WebGL 2(OpenGL ES 3.0) 위에서 RGBA16F 렌더 타깃을 쓸 수 있어야 하고, GLES·WebGL 은 `EXT_color_buffer_float` 확장도 있어야 한다. 못 미치는 환경의 대체 경로는 없다. 웹·안드로이드의 raylib 은 GLES 3(`OPENGL_VERSION "ES 3.0"`, 웹은 WebGL 2)으로 빌드한다. raylib 5.5 에는 ES 3.1 설정이 없어 그리기는 ES 3.0 API 로 하고, GLES 3.1 은 기기 하한으로만 둔다. ES 3.1 기능(컴퓨트 셰이더·SSBO)은 raylib 이 데스크톱 GL 4.3 에서만 감싸므로 쓰지 않는다. 셰이더는 GLSL ES 3.00 과 GLSL 330 의 공통 기능으로 쓰고 머리말만 바꾼다(`SceneShader.cpp`). raylib 에는 Vulkan·WebGPU 백엔드가 없어 GL 계열만 쓴다. raylib 은 FetchContent 패치(`Tools/patch_raylib.cmake`)로 고친다: 안드로이드 EGL 컨텍스트 버전 3과 `GLESv3` 링크, GLES 3 경로의 `glDrawBuffersEXT` 를 코어 `glDrawBuffers` 로, 그래픽 컨텍스트를 못 만들면 `InitWindow` 가 돌아오게. 안드로이드 매니페스트의 `glEsVersion 0x00030001` 로 스토어가 GLES 3.1 미만 기기를 거른다. `RunApp` 은 창을 연 뒤 `ProbeGraphics` 로 버전과 확장 목록을 읽고 RGBA16F 텍스처를 붙인 프레임버퍼가 완전한지 보며, 결과를 `GRAPHICS:` 로그 한 줄로 남긴다. 못 미치면 게임을 띄우지 않고 까닭과 기준을 화면 가운데에 띄운다(데스크톱·안드로이드는 raylib 기본 글꼴, 웹은 HTML). 컨텍스트를 못 만들어 창이 열리지 않으면(데스크톱 GL 3.3, 웹 WebGL 2) GL 로 그릴 수 없으므로 데스크톱은 로그만 남기고 웹은 HTML 로 안내한다. 판정(`GraphicsBaselineFailure`)은 raylib 없는 인라인 함수라 헤드리스로 테스트한다
  - HDR 캔버스(`AppConfig::hdr`, `Framework/SceneShader.h`): 켜면 캔버스 색 버퍼가 가상 해상도의 RGBA16F 선형 값이다(R11G11B10 은 파란 채널 가수부가 5비트라 밝은 팔레트 색이 원래 8비트 값으로 돌아오지 않아 쓰지 않는다). `Canvas::Begin` ~ `End` 동안 표준 스프라이트 셰이더(`SceneShaders`)가 모든 raylib 그리기를 받아 텍스처·정점 색(sRGB 8비트)을 선형으로 바꾸고 `알베도 × 틴트 × (밝기 + 점광원 확산) + 이미시브 색 × 세기 + 림 라이트` 를 선형 공간에서 블렌딩한다. 밝기는 스프라이트를 제 색으로 밝혀 픽셀아트의 색 단계를 남긴 채 1.0 을 넘는 픽셀만 블룸으로 번지게 하고, 이미시브는 모든 불투명 픽셀에 같은 색을 더한다. 스프라이트 일부만 빛나게 할 때는 아틀라스의 발광 텍셀(`Framework/SpriteGlow.h`)을 쓴다: 알파가 `255 - n`(n 은 1 ~ `kGlowLevels`)인 텍셀은 불투명으로 보고 알베도에 `1 + n × kGlowStep` 을 곱한다. 이 알파 범위는 발광 표시로 예약하므로 반투명 그림에 쓰지 않고, 실루엣 사본(`AppendSilhouette`)과 외곽선은 발광 텍셀을 보통 불투명 텍셀로 본다. 텍셀 데이터라 머티리얼을 바꾸지 않아 배치가 끊기지 않는다. 머티리얼(`SpriteMaterial`: 밝기, 이미시브 색·세기, 외곽선 색·세기, 림 세기·띠 폭, 확산 세기)은 셰이더 유니폼이라 `SetSpriteMaterial` 로 바꿀 때마다 모아 둔 그리기를 먼저 보낸다(배치가 끊긴다). 그래서 게임은 같은 머티리얼끼리 모아 그린다. 외곽선은 `DrawSprite`(`AtlasTexture::Draw` 가 거친다)로 그린 스프라이트에만 그린다: 사각형을 한 텍셀씩 넓히고 `texelFetch` 로 src 안 불투명 텍셀의 상하좌우 바깥 한 텍셀을 칠하며, src 바깥(아틀라스의 옆 스프라이트)은 투명으로 본다. src 를 유니폼으로 넘기므로 외곽선 스프라이트는 하나씩 따로 보낸다. 림 라이트(`SpriteMaterial::rim`·`rimWidth`)는 캔버스 패스의 빛을 실루엣 둘레의 띠에만 더한다. 빛은 가상 방향광 하나(`DirectionalLight`, `SetDirectionalLight`)와 점광원 `kMaxPointLights` 개까지(`PointLight`, `SetPointLights`, 캔버스 픽셀 위치·반지름, 넘는 빛은 버린다)이고 패스를 열 때 모두 꺼진다. 불투명 텍셀마다 5x5 이웃에서 가장 가까운 투명 텍셀까지 거리로 띠 가중치(투명 텍셀과 맞닿으면 1, 안쪽으로 `rimWidth` 텍셀을 가며 0 으로 준다)를 정하고, 불투명 이웃을 거리 제곱으로 나눠 더한 안쪽 방향의 반대를 바깥 노말로 본다. 노말은 텍셀 좌표의 화면 미분(`dFdx`·`dFdy`)으로 캔버스 방향에 옮겨(뒤집기·회전·확대를 따른다) 빛마다 빛이 오는 쪽과의 코사인 × 띠 가중치만큼 빛 색 × 세기 × rim 을 더한다. 점광원은 캔버스 픽셀 가운데에서 빛 쪽 방향을 재고(렌더 텍스처는 화면 y 가 위라 `gl_FragCoord` 를 캔버스 높이로 뒤집는다) 거리 d 에서 `(1 - (d / 반지름)^2)^2` 로 줄인다. 알베도는 바꾸지 않는다. 확산(`SpriteMaterial::diffuse`)은 같은 점광원을 정면을 보는 평면처럼 받는다: 픽셀에 닿는 점광원 빛(색 × 세기 × 같은 거리 감쇠)의 합 × diffuse 를 밝기에 더해 알베도에 곱한다(방향은 보지 않고 방향광은 받지 않는다). 어둡게 깐 배경을 빛 근처만 밝힐 때 쓴다. 이웃을 텍스처에서 바로 읽으므로 림 라이트를 쓰는 아틀라스는 스프라이트 둘레 두 텍셀을 비운다(텍스처 밖은 투명으로 본다). `ClearBackground` 는 셰이더를 거치지 않으므로 HDR 캔버스는 `ClearCanvas` 로 지우고, 캔버스 패스 안에서 `BeginShaderMode` 를 쓰지 않는다. GLES 셰이더는 float·int·sampler2D 정밀도를 highp 로 둔다(기본 정밀도면 1.0 을 넘는 값과 sRGB 변환, 큰 아틀라스 좌표가 깨진다). 셰이더나 RGBA16F 프레임버퍼를 못 만들면 멈춘다. 끄면(기본값) RGBA8 캔버스이고 머티리얼을 무시한다
  - HDR 후처리(`AppConfig::postFx`, `Framework/PostFx.h`): HDR 캔버스면 `Canvas` 가 `PostFxPipeline` 을 갖는다. 블룸은 캔버스를 다시 그린 프레임에만 다시 만든다(`RunApp` 이 캔버스 패스를 닫은 뒤 `Canvas::ApplyPostFx` 를 부른다. raylib 은 렌더 텍스처 모드를 겹쳐 쓸 수 없으므로 캔버스 패스 안에서 부르지 않는다). 발광 전용 버퍼(MRT)는 두지 않으며, 번질 것은 씬 값으로만 고른다: 씬 크기 버퍼에 밝기 최댓값이 임계값을 넘은 양만 남기며(소프트 니는 임계값 위에만 있어 1.0 이하 팔레트 색은 번지지 않는다) 3x3 텐트로 한 번 흐리고, 13탭 다운샘플로 절반씩 최대 여섯 단계를 줄인 뒤 가장 작은 단계부터 3x3 텐트로 키우며 `scatter` 비율로 아래 단계와 섞어 씬 크기 버퍼에 모은다. 씬 크기 단계가 1픽셀 거리의 가까운 빛을 맡는다. 출력 패스(`PostFxPipeline::Composite`)는 화면 해상도에서 한 번 그린다: 씬은 포인트, 블룸은 선형 샘플링으로 늘려 `씬 + 블룸 × 세기` 를 채널마다 [0, 1] 로 자르고 sRGB 로 바꾼 뒤 화면 픽셀 노이즈 디더를 얹어 8비트로 반올림한다. 디더 폭은 반정밀도 왕복 오차를 더해도 반올림 경계를 넘지 않게 잡아 1.0 이하 불투명 팔레트 색은 원래 8비트 값으로 돌아온다. 톤매핑 곡선(필르믹·PBR Neutral·GT 등)은 두지 않는다: 픽셀아트 팔레트 색이 화면에 그대로 나오게 하고, 1.0 을 넘는 색은 채널이 하나씩 차올라 흰색 쪽으로 간다(주황 → 노랑 → 흰색). 그래서 파랑·보라 같은 차가운 색은 이미시브 세기가 높으면 흰색으로 탄다. 출력 패스는 색수차를 걸 수 있다(`Canvas::SetAberration`, 앱 안에서는 `framework::SetAberration`): 세기(캔버스 픽셀)가 0 보다 크면 화면 가운데에서 멀어질수록 비례해 R 은 바깥쪽, B 는 안쪽 위치의 `씬 + 블룸` 을 읽어(G 는 제자리) 화면 가장자리 가운데에서 세기만큼 어긋난다. HUD 도 함께 어긋난다. 게임이 캔버스를 그릴 때마다 지금 세기를 넣으며, LDR 캔버스는 쓰지 않는다. 설정은 `Canvas::SetPostFx` 로 바꾸며 다음 출력부터 적용한다(블룸을 다시 만든다)
  - CRT 출력(`AppConfig::crt`, `Framework/Crt.h`): LDR 캔버스는 CRT 를 켜면 창에 늘려 그릴 때 CRT 패스(`CrtFilter`)를 거친다. 화면 해상도에서 한 번 그리며, 화면 픽셀마다 휜 화면(`CrtWarp`)의 캔버스 위치를 구해 위아래 두 캔버스 줄을 가우스 빔으로 더하고(밝은 색일수록 빔이 굵다), 줄 안의 가로 색은 이웃 두 텍셀 사이 좁은 구간에서만 섞는다. 그 위에 화면 픽셀 세 칸 주기의 세로 RGB 마스크(평균 밝기 유지)와 비네트를 곱하고, 휜 화면 밖은 둥근 모서리로 검정 처리한다. 계산은 선형 공간에서 하고 sRGB 로 되돌린 뒤 1 LSB 미만 디더를 얹는다. 효과를 모두 끄면 포인트 확대와 같은 8비트 값이 나온다. 스캔라인과 마스크는 화면 배율 2 ~ 3 배 사이에서 서서히 켜진다. `Canvas::ScreenToCanvas` 도 같은 휨을 따른다. HDR 캔버스는 쓰지 않는다
  - 플랫폼별 메인 루프(PC 창 루프, 웹 `emscripten_set_main_loop`, 안드로이드 `NativeActivity`). 웹은 탭이 숨으면, 안드로이드는 포커스를 잃으면(`APP_CMD_LOST_FOCUS`, raylib 이 포커스가 돌아올 때까지 이벤트 폴링에서 멈춘다) 프레임이 멈추므로 그 순간 `AppHooks::onSuspend` 로 게임에 알린다. 안드로이드는 raylib 의 명령 콜백(`android_app::onAppCmd`)을 감싸서 받는다
  - 입력 추상화(키보드·게임패드·모바일 터치 버튼을 단일 입력 구조체로 통합). 터치 버튼은 `AppConfig::touchOverlay` 로 끄거나, 항상 켜거나, 첫 터치 뒤에 켠다. 기본값 `Auto` 는 앱 루프가 플랫폼 값(PC 끔, 안드로이드 항상, 웹 첫 터치 뒤)으로 바꾼다. 오른쪽 위 일시정지 버튼과 안드로이드 뒤로 가기 키는 `Pause` 다. 버튼 크기는 화면 짧은 변에 비례하되 논리 픽셀(웹 CSS 픽셀, 안드로이드 dp) 범위로 묶는다. 화면 픽셀/논리 픽셀 배율은 웹 `devicePixelRatio`, 안드로이드 화면 밀도/160 이다(`DisplayScale`). 게임은 `IsTouchOverlayActive` 로 화면 안내 문구를 터치 버튼 기준으로 바꾼다. 웹은 raylib 웹 터치 콜백이 손가락을 뗄 때 뗀 점 대신 마지막 점을 지우므로, 터치 버튼은 캔버스 터치 이벤트의 `touches` 를 JS 에서 따로 추적해 읽는다
  - 칩튠 오디오: `Framework/Synth.h` 는 raylib 없는 결정적 파형 합성(펄스·삼각파·LFSR 노이즈, 주파수 스윕, 노트 열, 16스텝 패턴 루프 곡 `LoopSong`)이고, `Framework/AudioPlayer.h` 는 게임이 정한 번호로 효과음(`Sound`)을 틀고 BGM 루프 하나를 `AudioStream` 으로 이어 채운다. 효과음 레시피와 곡 데이터, 마스터 게인은 게임이 갖고, 플레이어 음량·음소거는 공통 옵션(아래)이 raylib 마스터 볼륨으로 정한다. 웹은 첫 입력에서 오디오 잠금을 풀고, 화면에서 내려가면 게임이 `onSuspend` 에서 BGM 을 멈춘다
  - 리소스 로더: 에셋 뿌리는 `Framework/AssetDir.h` 의 `GameAssetRoot`(데스크톱은 실행 파일 옆 배포 폴더나 빌드 때 박은 소스 트리, 웹은 `--preload-file` 이 에셋 폴더를 싣는 가상 파일 시스템 루트 `/`, 안드로이드는 APK 에셋 뿌리)다. `LoadAssetBytes` 는 파일 하나를 바이트로 읽고(`LoadFileData`), `ReadAssetFolder` 는 에셋 폴더 하나를 `loom::FolderReader` 계약으로 읽는다(데스크톱·웹은 `loom::ReadFolderFiles`, 안드로이드는 APK 에셋을 순회할 수 없어 빌드가 이름 순서로 적은 `manifest.txt` 순서). 게임은 뿌리 아래 폴더 경로와 `ReadAssetFolder` 를 World 의 폴더 로드 함수에 넘겨 플랫폼 분기 없이 읽는다. 웹 오디오 잠금은 miniaudio 가 click·touchend 에서, `Web/shell.html` 이 keydown 에서 푼다
  - 스프라이트 아틀라스(`Framework/AtlasTexture.h`): 에셋 뿌리 아래의 PNG 를 `LoadAssetBytes` 로 읽어 디코딩하고, 아래에 같은 크기의 실루엣 사본(`Framework/Silhouette.h` 의 `AppendSilhouette`, 헤더만)을 붙인 높이 두 배 텍스처로 포인트 필터를 걸어 올린다. 그릴 때는 원본 좌표 사각형과 뒤집기·실루엣 여부를 주며, 실루엣 사본에 tint 를 곱하면 한 색 실루엣(피격 섬광·잔상)이다. GPU 텍스처 압축·밉맵은 쓰지 않는다. 사각형 표와 게임별 그리기 도우미는 게임의 `Art.*` 가 갖는다
  - 오류 띠(`Framework/ErrorStrip.h`, 헤더만): 로드 오류와 스크립트 런타임 오류(`loom::FormatDiagnostic` 의 `파일:줄:칸: 메시지`)의 첫 줄을 화면 맨 아래 띠에 디버그 글꼴(아래)로 그린다. 화면 폭을 넘으면 `Framework/TextFit.h` 의 `FitToWidth`(raylib 없음)가 코드 포인트 경계에서 잘라 `...` 를 붙인다. 띠 높이는 글꼴 한 줄 위아래에 2픽셀씩이고(`ErrorStripHeight`) 색은 게임이 정한다. 띠에는 첫 줄만 보이므로 오류 전문은 로그로 본다: 세 게임이 `ScriptRuntime::SetRuntimeErrorSink` 에 `LogScriptError` 를 걸어 런타임 오류마다 `loom::FormatRuntimeError`(첫 줄, 호출 스택, 난 곳)를 raylib 로그(데스크톱 stdout, 안드로이드 logcat, 웹 콘솔)에 남기고, 로드 오류도 같은 로그에 남긴다
  - 디버그 글꼴(`Framework/DebugFont.h`): 오류 띠처럼 개발 중에 보는 글자를 그리는 한글 도트 글꼴(Neo둥근모 `neodgm.ttf`, 16px, SIL OFL 1.1, 고지는 `Licenses/THIRD_PARTY_LICENSES.txt`)이다. 게임 화면의 글꼴은 게임마다 따로 고른다. `RunApp` 이 그래픽 기준 검사 뒤에 싣고 창을 닫기 전에 내리며, 캡처 도구도 싣는다. ASCII·라틴-1·일반 구두점·화살표·한글 호환 자모·한글 음절 11172자 중 글꼴에 있는 글자를 싣고 없는 글자는 `?` 로 그린다. 글꼴이 16px 격자에 맞춘 외곽선이라 이 크기로 래스터화하면 회색 없이 0·255 만 나오고, 점 필터로 `kDebugFontSize` 의 정수 배로만 그린다(`DrawDebugText`·`MeasureDebugText`). 아틀라스는 글리프를 `kDebugFontAtlasWidth`(GLES 3.1·WebGL 2 가 보장하는 최대 텍스처 크기) 폭의 줄에 이어 담은 GRAY_ALPHA 텍스처다(raylib `GenImageFontAtlas` 는 이 글자 수면 폭을 4096 으로 잡는다). 파일을 못 읽으면 raylib 기본 글꼴(ASCII)로 그린다
  - 프레임워크 에셋(`Framework/Assets/`, `Framework/AssetDir.h` 의 `FrameworkAssetRoot`): 게임과 상관없이 프레임워크가 읽는 파일(디버그 글꼴)이다. 데스크톱은 실행 파일 옆에 `Framework/` 폴더가 있으면 그곳, 없으면 빌드 때 박은 소스 폴더(`LOOM_FRAMEWORK_ASSET_DIR`)를 쓰고, 웹은 모든 게임이 가상 파일 시스템 `/Framework` 에 미리 싣고(`loom_web_game`), 안드로이드는 모든 플레이버 APK 의 `assets/Framework/` 에 넣는다(`syncLoomFrameworkAssets`)
  - 디버그 UI(데스크톱 개발 구성 `Debug`·`RelWithDebInfo`, `LOOM_ENABLE_DEBUG_UI`): `game_debug_ui` 타깃의 `Framework/DebugUi.h` 가 Dear ImGui 사이드 패널과 공통 Loom / Time 탭(시간 조절, 틱 통계, 런타임 오류, 인스턴스·트랙 인스펙터, 추적 로그)·Render 탭(블룸·CRT 켜기와 세기 슬라이더)을 갖고 게임은 자기 탭을 더한다. 시간 조절 `Framework/DebugTime.h` 는 디버그 UI 없이도 쓴다([`debug_ui.md`](debug_ui.md))
  - 프레임 프로파일러(`Framework/Profiler.h`, 헤더만): 이름 붙은 구역을 계층으로 재 최근 프레임의 평균·최대·자기 시간과 카운터를 모은다. 앱 루프가 입력·틱·그리기·출력·버퍼 교체(기다림) 구역을 스스로 나누고, `F2`·네 손가락 터치로 창 HUD 를 켜며 끌 때 보고서를 로그에 남긴다. HUD 에서 렌더 모드(HDR+블룸·HDR·LDR, CRT 게임은 CRT·LDR)와 GPU 동기 측정(`Framework/GpuSync.h`)을 실행 중에 바꿔 비교한다. 헤더만이라 시뮬레이션 계층도 구역을 건다([`profiler.md`](profiler.md))
  - 저장 파일(`Framework/Storage.h`): `AppConfig::storageId` 이름의 플랫폼별 저장 폴더(Windows `%APPDATA%`, 그 밖의 데스크톱 `$XDG_DATA_HOME`, 웹은 IndexedDB 와 동기화하는 IDBFS 폴더, 안드로이드는 앱 내부 저장소 `internalDataPath`)에 파일 이름으로 읽고 쓴다. 쓰기는 임시 파일을 거쳐 바꿔치기하고, 웹은 쓴 뒤 IndexedDB 에 반영한다. 웹은 IndexedDB 에서 불러오기를 마친 첫 프레임에 `onInit` 을 부른다
  - 공통 옵션(`Framework/Options.h`, 헤더만): 플레이어가 바꾸고 앱을 다시 켜도 남는 옵션 `GameOptions`(음량 0 ~ `kVolumeSteps`, 음소거, 전체 화면, 블룸, CRT)다. 저장 파일 `kOptionsFile`(`settings.txt`)은 `키=값` 줄 모음(`OptionsText`)이고 키는 필드 이름과 같다. 다시 쓸 때 모르는 키와 줄 순서를 남기므로 게임이 같은 파일에 제 키를 더할 수 있다. `RunApp` 이 저장 파일을 다 불러온 뒤 `onInit` 앞에서 읽어 적용하고, 게임은 `CurrentOptions` 로 읽고 `SetOptions` 로 바꾼다(바로 적용하고 바뀌었으면 저장한다). 음량·음소거는 raylib 마스터 볼륨(단계 비율의 제곱, 음소거면 0)이고, 전체 화면은 데스크톱의 테두리 없는 창이며 F11 로도 바꾼다. 블룸·CRT 는 게임이 고른 화면 효과를 허락하는 스위치라 기본값이 켜짐이고, 블룸은 블룸을 켠 HDR 게임, CRT 는 CRT 를 켠 LDR 게임에서만 캔버스에 적용한다. `SupportedOptions` 는 이 플랫폼과 게임에서 뜻이 있는 옵션을 알린다(설정 화면이 줄을 고를 때). 적용할 때마다 `OPTIONS:` 로그 한 줄을 남긴다. `storageId` 가 비면 저장하지 않고 실행 중에만 남는다
  - 설정 화면(`Framework/OptionsMenu.h`, 헤더만): 공통 옵션을 바꾸는 줄 목록·커서·값 바꾸기 규칙이고, 그리기와 글꼴·줄 이름은 게임이 한다. 줄(`OptionRow`)은 음량·소리(음소거의 반대)가 늘 있고 전체 화면·블룸·CRT 는 `OptionsSupport`(`SupportedOptions`)가 켠 것만 이 순서로 붙는다. `OptionsMenu::Step` 은 틱마다 방향 축과 확정 누름을 받는다: 축이 문턱을 넘는 순간에만 한 칸 움직이고(누른 채로는 반복하지 않고, 연 순간 누르고 있던 방향은 뗄 때까지 무시한다), 위아래는 커서를 돌려 옮기고, 좌우는 음량을 한 단계씩 바꾸거나 켜고 끄는 줄을 뒤집으며, 확정도 켜고 끄는 줄을 뒤집는다. 같은 틱의 대각 입력은 커서만 옮긴다. 옵션을 바꿨으면 참이고 게임이 `SetOptions` 로 넘긴다
- **공통 런타임 (헤드리스 가능)**:
  - 고정 틱 누적기(`Step`)와 결정적 시뮬레이션 루프
  - 월드 좌표 규약(`Framework/WorldSpace.h`, 헤더만): 월드 픽셀 위치, 충돌 모양 가운데 기준, 초당 비율과 틱 변환(`PerTick`·`SecondsToTicks`), 칸 번호 변환, 화면 반올림(`SnapToPixel`·`ToScreen`). 모든 게임이 쓴다([`coordinates.md`](coordinates.md))
  - 게임 오브젝트 테이블(`Framework/ObjectTable.h`, 헤더만): ECS 저장소처럼 순회·조회와 바인딩 도우미만 맡고 오브젝트 필드의 의미(위치 등)는 모른다. `framework::ObjectTable<T>` 는 스크립트 인스턴스와 값 구조체 한 종류를 짝지어 넣기(`Spawn`·`Add`)·빼기·인스턴스 번호/핸들 조회·넣은 순서 순회(range-for 는 살아 있는 칸만)를 한다. `T` 는 상속 없이 `int instance` 하나만 가지면 된다(`TableObject` concept). `Despawn` 은 칸만 비우고 `Compact` 가 순서를 지키며 빈 칸을 걷어 내며, `DetachScript` 는 오브젝트를 남기고 스크립트만 없앤다(스케줄러가 빈 번호를 다시 쓰므로 `instance` 를 -1 로 바꾼다). 번호 대응은 Despawn 뒤에 지워 `exit` 안의 `HostSelf` 동사가 자기를 찾는다. 스케줄러를 바꾸면 `Clear` 로 Despawn 없이 대응을 버린다. 원소는 `deque` 라 도는 중에 스폰해도 참조가 살아 있다. 바인딩 도우미: `BindSelf` 는 `fn(T&, 인자...)` 를 self 동사로 걸고 부른 인스턴스의 오브젝트를 찾아 넘긴다(못 찾으면 반환형 기본값). `BindObjectProperty` 는 `get(const T&)` 를 object 속성으로 걸고 핸들의 오브젝트를 못 찾으면 런타임 오류다. 조회는 테이블이나 `인스턴스 번호 -> 포인터` 함수로 넘기며, 이름은 게임이 정한다. 멈추는 함수(`Wait*`)는 대기 중에 번호로 다시 찾아야 해서 도우미를 쓰지 않는다
  - 스크립트 칸(`Framework/ScriptSlot.h`, 헤더만): 엔티티 없이 한 칸에 하나만 도는 스크립트(게임 모드·방 컨트롤러·스킬·유물)를 붙잡는다. 인스턴스 번호와 세대 핸들을 함께 들고 살아 있는지·`Despawn`·`Send`·`SetField` 는 핸들로 해서, 스크립트가 스스로 끝난 뒤 스케줄러가 번호를 다시 줘도 다른 인스턴스를 건드리지 않는다. `Spawn` 은 살아 있는 앞 인스턴스를 지우고 띄우고, 스케줄러를 바꾸면 `Forget` 으로 지우지 않고 비운다. 번호(`Instance`)는 호스트 함수의 `self.id` 와 맞춰 보는 데만 쓴다
  - 질문 칸(`Framework/ChoicePrompt.h`, 헤더만): 스크립트가 멈추는 함수로 띄우고 플레이어의 답을 기다리는 질문(대사 넘기기·선택지)의 상태다. 빈 문자열은 숨긴 선택지라 커서가 건너뛰고 번호(인자 자리)는 그대로이며, 질문마다 `serial` 이 늘어 다른 질문에 밀리거나 닫힌 대기는 답을 받지 못한다. `MakeWaitChoose` 는 `Wait*(string...) -> int` 선택지 대기 호스트 함수를 만든다(밀리면 `-1`, 모두 숨기면 런타임 오류, 대기가 끊기면 자기 질문이 떠 있을 때만 닫는다). 입력·화면은 게임이 정한다(탑다운 대화창 `WaitChoose`, 서바이버 레벨업 선택 `WaitChooseSkill`)
  - 화면 연출 세기(`Framework/ScreenFx.h`, 헤더만): `FxPulse` 는 시작 세기에서 남은 틱에 비례해 0 까지 선형으로 줄어드는 세기다. 지금 남은 세기 이상인 것이 들어오면 처음부터 다시 시작하고 약한 것은 버리며, 게임 틱마다 `Step` 으로 한 틱씩 줄인다. `ScreenShake` 는 그 세기(캔버스 픽셀)로 남은 틱 수만으로 정해지는 흔들림 오프셋을 낸다(틱마다 좌우를, 두 틱마다 위아래를 뒤집고 세로는 가로의 `kVerticalRatio` 배). 난수를 쓰지 않아 같은 틱 순서면 같은 값이 나온다. 세기 프리셋, 거는 사건, 지우는 시점, 화면에 적용하는 곳(흔들림은 카메라 원점에만 더하고 HUD 는 빼기, 색수차는 `SetAberration` 으로 캔버스 출력에 넘기기)은 게임이 정한다(탑다운 화면 흔들림, 횡스크롤 피격 색수차)
  - 공통 호스트 바인딩(로그, 2D 이동/충돌 보조, 사운드/이펙트 트리거)
  - 개발 도구(`Loom/RuntimeTools.h`): `TraceRecorder` 는 `TraceHooks` 로 상태 전환·이벤트·시그널을 한 줄씩 적어 최근 줄만 남기고(디버그 HUD·디버그 UI), `DescribeTrackWait` 는 트랙 대기 사유를 짧게 적고, `FormatRuntimeError` 는 런타임 오류를 로그용 여러 줄(깊은 호출 스택은 맨 위·맨 아래만)로 적고, `ReadFolderFiles` 는 폴더 바로 아래의 한 확장자 파일을 파일 이름 바이트 순으로 모두 읽고(순회 순서에 기대지 않는다), `FolderReader` 는 같은 계약의 폴더 읽기 함수 형식으로 폴더를 읽는 로드 함수(`ScriptRuntime::LoadDirectory`, 게임의 방·데이터 폴더 로드)가 받는다(기본값 `ReadFolderFiles`, 실행 파일은 `framework::ReadAssetFolder`), `FindDumpHostArg`·`WriteHostManifest`·`DumpHostManifest`(실패 사유를 찍고 종료 코드를 돌려준다) 는 `--dump-host <경로>` 로 호스트 매니페스트를 쓰고, `SourceWatcher` 는 에셋 폴더의 파일 목록·크기·수정 시각을 경로 순으로 비교해 핫 리로드할 때를 알린다
  - 핫 리로드 판단(`Framework/HotReload.h`, 헤더만): 틱마다 `Update(input)` 를 부르면 F5 를 눌렀거나 일정 틱마다 살핀 폴더(`SourceWatcher`)가 바뀌었을 때 참이다. 웹·안드로이드는 늘 거짓이다. 무엇을 다시 읽고 실패하면 무엇을 남길지는 게임이 정한다
  - 스크립트 카운터(`Framework/ScriptCounters.h`, 헤더만): `SetScriptCounters(sched)` 가 마지막 틱 통계를 프로파일러 카운터 `script instances`·`script instructions` 로 남긴다
  - 헤드리스 테스트 도우미(`Loom/HeadlessTest.h`): PASS/FAIL 줄을 찍고 세는 `RunTest`, 파일을 바이트 그대로 읽는 `ReadAll`, 런타임 오류가 없는지 보고 첫 오류를 이유로 적는 `NoRuntimeErrors`
  - 개발용 `.loom` 핫 리로드 및 릴리즈용 `.loomc`(또는 `EmitBytecodeHeader`) 바이트코드 로드. `ScriptRuntime` 은 새 모듈이 컴파일·`SetModuleCheck` 검사·`CheckHost` 를 모두 통과해야 바꾸고, 바꿀 때 옛 스케줄러를 `KillAll` 로 끊는다. 실패하면 돌던 모듈을 그대로 둔다. 모듈마다 문자열 풀을 새로 만들어 옛 모듈·실패한 컴파일의 문자열이 쌓이지 않는다. 컴파일 오류는 모두 한 줄씩 돌려준다

이 분리를 유지하면 게임 로직과 스크립트 연동을 raylib 창 없이 틱 단위로 헤드리스 테스트할 수 있다.

## 스레드

게임 코드는 메인 스레드 하나에서 돈다. 프레임 루프(`framework::RunApp`)가 입력 → 고정 틱(월드 시뮬레이션과 스크립트 VM) → 그리기 → 화면 출력을 차례로 하고, 스크립트의 동시성은 틱 안에서 정해진 순서로 번갈아 도는 코루틴(트랙)이다. 그래서 실행 순서가 결정적이고, 웹은 스레드에 필요한 SharedArrayBuffer(COOP·COEP 헤더) 없이 배포한다.

- 게임 코드 밖의 스레드는 데스크톱·안드로이드의 raylib 오디오(miniaudio) 장치 스레드다. 게임은 메인 스레드에서 `UpdateAudioStream` 으로 BGM 을 채우고, 스레드 사이 동기화는 raylib 이 한다
- 안드로이드는 `native_app_glue` 가 게임 루프를 자바 UI 스레드와 다른 네이티브 스레드에서 돌린다. 수명주기 콜백도 그 스레드의 이벤트 폴링 안에서 불린다
- 웹은 pthread 없이 빌드해 브라우저 메인 스레드에서 돈다. 저장(IndexedDB)은 스레드가 아니라 비동기 콜백이다
- 스레드를 새로 쓰지 않는다. 결정성과 무관한 일(에셋 로드·저장)을 나눠야 할 때도 상태를 공유하지 않고 메시지로만 주고받는다

## 게임 데이터 배치

게임 데이터(수치 표·목록)는 그 데이터를 읽는 쪽에 따라 둘 곳을 정한다. Loom 의 `const`·`const 레코드[]` 는 컴파일 타임 표라 호스트가 읽는 API 가 없고 호스트 함수 인자로도 넘길 수 없으므로(상수 배열·레코드 행은 값이 아니다), C++ 이 읽는 초기화 데이터는 C++ 이 JSON 을 읽어 원본으로 든다.

| 데이터 | 둘 곳 | 예 |
|---|---|---|
| 스크립트만 읽는다 | `.loom` 의 `const`·`const 레코드[]` | 서바이버 스킬 목록·진화(`Progression.loom`), 웨이브 시간표(`Director.loom`) |
| C++ 이 읽고 튜닝하는 초기화 데이터(여러 개체의 표) | 게임의 `Data/*.json`(핫 리로드된다) | 탑다운 적·유물·무기·상점·전투 수치 |
| C++ 이 읽고 거의 바뀌지 않는 상수 | 게임의 C++ 상수 헤더(다시 빌드해야 바뀐다) | 횡스크롤·서바이버 `Tuning.h` 의 `Tuning` |

- 개체 종류가 적고 값이 몇 개뿐인 경우에는 표 대신 그 스크립트의 `const` 를 스크립트가 `enter` 에서 호스트 함수로 C++ 에 넣어도 된다(횡스크롤 잡몹·보스의 `SetHp`·`SetContactDamage`·`SetSize`). 호스트 함수를 부르기 전(스크립트를 읽지 않은 헤드리스 월드 포함)에는 C++ 기본값이고, C++ 이 스폰 전에 그 값을 읽을 수 없다. 값이 늘거나 개체끼리 수치를 맞춰 볼 일이 생기면 JSON 으로 옮긴다
- 스크립트 상수는 `loom check` 가 타입·enum·필드 이름을 검사하고 시간 단위(`2.5s`)와 상수식을 쓸 수 있다. 레코드 상수는 필드를 모두 채워야 하므로 선택 필드가 많은 데이터는 JSON 이 낫다
- JSON 은 읽는 게임 코드가 형식·범위·ID 참조를 검사한다
- C++ 과 스크립트가 함께 쓰는 데이터는 C++ 이 JSON 을 읽어 원본으로 들고 스크립트에 넘긴다. 실행 중에 바뀌거나 C++ 도 쓰는 값은 호스트 함수·속성으로 그때그때 읽게 하고(`Hp`, `WeaponCooldownTicks()`), 스폰한 뒤 바뀌지 않고 스크립트만 쓰는 값은 스폰할 때 필드 초기값으로 넣는다(탑다운 `enemies.json` 의 `fields`. 스크립트 필드에 기본값을 둔다)
- 문자열 ID 참조(스크립트 이름, 다른 표의 ID)는 어느 쪽에 두든 컴파일러가 검사하지 않는다

## 저장소 전략

첫 번째 게임 출시까지는 단일 저장소 안에서 CMake 타깃(`loom_core`, `loom_runtime`, `game_framework`, `topview_sim`·`loom_topview`, `sideview_sim`·`loom_sideview`, `survivor_sim`·`loom_survivor`)으로 계층을 분리해 개발 속도를 우선한다. 두 번째 게임을 시작하는 시점에 프레임워크와 엔진을 별도 저장소로 분리한다.

| CMake 타깃 | 계층 | 경로 |
|---|---|---|
| `loom_core` | 1계층 (`Loom::Core`) | `Include/Loom/`, `Source/Loom/` |
| `loom_runtime` | 2계층 헤드리스 공통 런타임 | `Include/Loom/` (`ScriptRuntime.h`, `RuntimeTools.h`, `HeadlessTest.h`), `Source/Loom/` (`ScriptRuntime.cpp`, `RuntimeTools.cpp`) |
| `game_framework_headers` | 2계층 공통 헤더 경로(`"Framework/X.h"`, 저장소 루트) | 헤더만 쓰는 헤드리스 타깃(`topview_sim`·테스트)이 링크한다 |
| `game_framework` | 2계층 raylib 플랫폼 셸과 게임 공통 도구 | `Framework/` (`Input.h`, `FixedLoop.h`, `App.*`, `Storage.*`, `Options.h`, `OptionsMenu.h`, `Synth.*`, `AudioPlayer.*`, `AtlasTexture.*`, `GraphicsBaseline.*`, `SceneShader.*`, `PostFx.*`, `Crt.*`, `GpuSync.*`, `DebugFont.*`, `Silhouette.h`, `SpriteGlow.h`, `ErrorStrip.h`, `TextFit.h`, `HotReload.h`, `ScriptCounters.h`, `DebugTime.h`, `ObjectTable.h`, `ScriptSlot.h`, `ChoicePrompt.h`, `ScreenFx.h`, `Profiler.h`, `WorldSpace.h`, 에셋 뿌리 `AssetDir.h`, 데스크톱 개발용 `FrameSheet.*`). `ObjectTable.h`·`ScriptSlot.h`·`ChoicePrompt.h`·`ScreenFx.h`·`Options.h`·`OptionsMenu.h`·`Profiler.h`·`Silhouette.h`·`SpriteGlow.h`·`TextFit.h`·`HotReload.h`·`ScriptCounters.h`·`WorldSpace.h` 는 헤더만이라 raylib 없는 `topview_sim`·테스트도 쓴다. `GraphicsBaseline.h` 의 판정 함수도 테스트가 쓴다 |
| `game_debug_ui` | 2계층 디버그 패널(데스크톱, `LOOM_ENABLE_DEBUG_UI`) | `Framework/DebugUi.*` |
| `topview_sim` / `loom_topview` | 3계층 탑다운 샘플 게임 | `Game/TopView/` ([`sample_topview.md`](sample_topview.md)) |
| `sideview_sim` / `loom_sideview` | 3계층 횡스크롤 샘플 게임 | `Game/SideView/` ([`sample_sideview.md`](sample_sideview.md)) |
| `survivor_sim` / `loom_survivor` | 3계층 서바이버 샘플 게임 | `Game/Survivor/` ([`sample_survivor.md`](sample_survivor.md)) |
| `loom_tests_common` / `loom_tests_render` / `loom_tests_topview` / `loom_tests_sideview` / `loom_tests_survivor` | 테스트(계층·게임별 실행 파일) | `Tests/`. 공통은 1·2계층만 링크하고, 게임 테스트는 그 게임의 `*_sim` 만 링크한다. 그래서 한 게임 코드가 깨져도 다른 쪽을 빌드·검증할 수 있다. 그리기 GPU 테스트(`loom_tests_render`)는 `game_framework` 를 링크하고 숨긴 창으로 데스크톱 GL 컨텍스트를 연다 |
