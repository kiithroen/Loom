# 빌드와 테스트

## 요구

- PC: Visual Studio 2026(C++ 데스크톱 워크로드). CMake 가 PATH 에 없으면 Visual Studio 에 든 것을 쓴다
- 웹: Emscripten SDK(`EMSDK` 환경변수, 없으면 `C:\emsdk`·`D:\emsdk` 순서로 찾는다). SDK 위치를 바꾸면 `build-web/` 을 지우고 다시 구성한다
- 안드로이드: Android SDK(API 35), NDK(`27.2.12479018`), CMake `3.22.1`, JDK 17+
- 레벨 에디터: LDtk 1.5.3(횡스크롤 방 묶음 `Game/SideView/Rooms/*.ldtk`·`Game/LoomZero/Rooms/*.ldtk`, [`sample_sideview.md`](sample_sideview.md) 방 데이터)
- 안드로이드 에뮬레이터: APK 는 arm64 만 담지만 API 35 x86_64 이미지(`google_apis`)가 arm64 를 번역해 돌린다. 호스트 GPU(`-gpu host`)로 띄운다. SwiftShader(`-gpu swiftshader_indirect`)는 GLES 3.0 이라 그래픽 기준 안내 화면이 뜬다. 호스트 GPU 로 부팅하다 에뮬레이터가 죽으면 `-feature -Vulkan` 을 더한다
- 실행: 데스크톱 OpenGL 3.3, 안드로이드 OpenGL ES 3.1 과 `EXT_color_buffer_float`, 웹 WebGL 2 와 `EXT_color_buffer_float`([`architecture.md`](architecture.md) 그래픽 기준). 못 미치면 게임 대신 안내 화면이 뜨고 로그에 `GRAPHICS:` 줄이 남는다

## 명령

| 명령 | 하는 일 |
|---|---|
| `build.bat` | 처음이면 `build/` 에 구성하고, 모든 타깃을 Debug 로 빌드하고, 게임마다 호스트 매니페스트(`Game/TopView/`·`Game/SideView/`·`Game/LoomZero/`·`Game/Survivor/host_manifest.json`)와 LoomZero 캡처 장면 스크립트의 캡처 호스트 매니페스트(`Game/LoomZero/CaptureScenes/host_manifest.json`, `loom_loomzero_capture.exe --dump-host`)를 다시 쓴 뒤 테스트 실행 파일을 모두 돌린다. 실행 파일마다 `N 통과, 0 실패` 줄을 찍고, 끝 줄이 `build.bat: tests passed [...]` 여야 한다. 하나라도 실패하면 나머지도 돌린 뒤 `build.bat: tests FAILED [...]` 로 끝난다. 빌드는 서로 기대지 않는 프로젝트를 함께(`cmake --build --parallel`), 한 프로젝트의 cpp 를 코어마다 나눠(MSVC `/MP`) 컴파일한다 |
| `build.bat common` | `loom.exe` 와 `loom_tests_common`·`loom_tests_render` 만 빌드하고 돈다(Loom 언어·VM, 공통 런타임, 프레임워크, 그리기 GPU 테스트) |
| `build.bat topview` | 탑다운 샘플·캡처 도구·`loom_tests_topview` 만 빌드하고, 탑다운 매니페스트를 다시 쓰고, 그 테스트만 돈다 |
| `build.bat sideview` | 횡스크롤 샘플·캡처 도구·`loom_tests_sideview` 만 빌드하고, 횡스크롤 매니페스트를 다시 쓰고, 그 테스트만 돈다 |
| `build.bat loomzero` | LoomZero·캡처 도구·`loom_tests_loomzero` 만 빌드하고, LoomZero 매니페스트와 캡처 호스트 매니페스트를 다시 쓰고, 그 테스트만 돈다. 캡처 장면 스크립트가 문법·타입 오류면 `LoomZero/capture_scene_scripts` 가, 장면을 끝까지 돌려 검사(`Check`)가 하나라도 아니오면 `LoomZero/capture_scene_checks` 가 실패한다 |
| `build.bat survivor` | 서바이버 샘플·캡처 도구·벤치·`loom_tests_survivor` 만 빌드하고, 서바이버 매니페스트를 다시 쓰고, 그 테스트만 돈다 |
| `build.bat --update` | 골든 기대 파일을 지금 출력으로 다시 쓴다(기대 파일은 공통 테스트에만 있다). 대상과 함께 줄 수 있다. 쓴 뒤 `git diff` 로 바뀐 줄을 눈으로 확인한다 |
| `build.bat <대상> <말>...` | 그 대상의 테스트 중 묶음 이름이 말과 같거나 이름에 말이 든 테스트만 돈다(`build.bat loomzero move shot`, `build.bat loomzero air_dash`). 대상 없이는 줄 수 없다. 실행 파일은 `고른 테스트만 돌렸다:` 줄을 찍고 끝 줄에 ` only:` 가 붙는다. 대상의 실행 파일 어디에도 맞는 테스트가 없으면 묶음 이름을 알리고 실패한다. 고치는 동안 빨리 돌려 보는 용도이고, 검증은 말 없이 한다 |
| `bench.bat [적 수...]` | 서바이버 적 층 비교 벤치(`loom_survivor_bench`)를 Release 로 빌드해 돌리고 층·적 수마다 마크다운 표 한 줄을 찍는다(기본 적 수 100·300·1000, [`sample_survivor.md`](sample_survivor.md) "층 비교 벤치") |
| `build-web.bat` | 처음이면 `build-web/` 에 Emscripten/Ninja 로 구성하고 웹 대상(탑다운·횡스크롤·LoomZero·서바이버와 서바이버 웹어셈블리 벤치)을 Release 로 빌드한다 |
| `package-web.bat [topview\|sideview\|loomzero\|survivor]` | `build-web.bat` 을 돌린 뒤 한 게임의 올릴 파일(`index.html`·`loom_<게임>.js`·`.wasm`·`.data`)과 서드파티 고지(`THIRD_PARTY_LICENSES.txt`)를 모아 zip 으로 묶는다. 탑다운(기본)은 `dist\web\`·`dist\loom-web.zip`, 나머지는 `dist\web-<게임>\`·`dist\loom-<게임>-web.zip` 이다. zip 은 `index.html` 이 맨 위에 있어 HTML5 게임 호스팅에 그대로 올린다 |
| `build-android.bat [topview\|sideview\|loomzero\|survivor]` | `Android/` Gradle 래퍼로 디버그 APK 를 만든다. 게임마다 제품 플레이버 하나이고, 게임을 주지 않으면 모든 플레이버를 빌드한다(`assembleDebug`, 주면 `assemble<게임>Debug`) |
| `build-android.bat [topview\|sideview\|loomzero\|survivor] --release` | 서명한 릴리스 AAB(스토어 업로드용, `bundle…Release`)와 APK(기기 설치 확인용, `assemble…Release`)를 만든다. 서명 정보가 없으면 네이티브 빌드 전에 멈춘다(아래 "안드로이드 릴리스 서명") |
| `run-topview.bat`·`run-sideview.bat`·`run-loomzero.bat`·`run-survivor.bat` | PC 게임(탑다운·횡스크롤·LoomZero·서바이버)을 실행한다. 실행 파일이 없으면 먼저 그 게임 대상으로 `build.bat <게임>` 을 돌린다. 인자는 게임에 그대로 넘긴다(LoomZero 개발 구성은 `--practice` 로 Practice 방에서 시작하고 `--set 이름=값` 으로 개발 변수를 정한다, [`systems.md`](../Game/LoomZero/Docs/systems.md) "입력과 개발 기능") |
| `run-web.bat [topview\|sideview\|loomzero\|survivor] [포트]` | `build-web.bat` 으로 웹 대상을 증분 빌드한 뒤 `build-web/` 을 로컬 서버(`Tools/serve_web.py`)로 띄우고 그 게임 페이지를 브라우저로 연다(기본은 탑다운·포트 `8000`). 서버는 모든 응답에 `Cache-Control: no-store` 를 붙여 다시 빌드한 wasm·js·data 를 브라우저가 캐시에서 꺼내 쓰지 않게 한다 |
| `python Tools/generate_survivor_atlas.py [--preview <경로>]` | 서바이버 픽셀아트 아틀라스(`Game/Survivor/Assets/atlas.png`)와 사각형·팔레트 헤더(`Game/Survivor/AtlasLayout.h`)를 다시 만든다(Pillow 필요). 스프라이트를 고친 뒤 돌리고 두 파일을 함께 커밋한다 |
| `py -3 Tools/generate_atlas.py` | 탑다운 픽셀아트 아틀라스(`Game/TopView/Assets/atlas.png`)와 연출 스프라이트 영역 헤더(`Game/TopView/AtlasFx.h`)를 다시 만든다(Pillow 필요, 연출은 `Tools/atlas_fx.py`). 스프라이트를 고치면 이것을 돌리고 둘을 함께 커밋한다 |
| `python Tools/export_aseprite.py <원본 폴더> <출력 폴더> [--image]` | 원본 폴더의 Aseprite 파일을 시트 PNG·JSON 으로 출력 폴더에 내보낸다(Aseprite 필요, 설정은 [`sprite_animation.md`](sprite_animation.md)). 횡스크롤·LoomZero 캐릭터는 `Game/SideView/Sprites` → `Game/SideView/Assets`(`Game/LoomZero/`도 같은 방식)이고, 원본을 고친 뒤 돌려 원본과 시트를 함께 커밋한다. `--image` 는 시트 대신 첫 프레임을 합친 PNG 한 장을 캔버스 크기 그대로 쓴다(LoomZero 원경 `Game/LoomZero/Backdrops` → `Game/LoomZero/Assets`) |
| `python Tools/mannequin_sprite.py <포즈.json> <출력.aseprite> [--preview 폴더]` | 포즈 JSON 으로 부위별 단색 마네킹을 그려 부위마다 레이어를 나눈 Aseprite 원본을 쓴다. 사람 몸은 관절 각도 표(`humanoid`)로, 잡몹·보스 같은 몸은 도형 목록(`shapes`)으로 그린다. 태그·프레임 길이·`pivot` 슬라이스·프레임 이벤트와, 정한 레이어(칼날·궤적, 뿔 등. 태그마다 바꿀 수 있다) 픽셀에서 계산한 상자 슬라이스가 든다(포즈 형식은 파일 머리말). 디자인 없는 임시 캐릭터용이고, LoomZero 캐릭터 포즈는 `Game/LoomZero/Sprites/<이름>.poses.json` 이다. 만든 원본은 `export_aseprite.py` 로 내보낸다. `--preview` 는 태그별 GIF 와 4배 시트를 쓴다 |
| `python Tools/make_color_lut.py <출력.png> [--size N]` | 색 보정 LUT 의 항등 스트립 PNG(한 변 N 칸, 기본 16)를 만든다(Pillow 필요, 배치는 [`architecture.md`](architecture.md) HDR 후처리). 게임 화면 캡처 옆에 붙여 이미지 편집기에서 함께 색 보정한 뒤 LUT 부분만 잘라 게임 에셋으로 쓴다 |
| `loom check` | 게임 빌드 없이 호스트 매니페스트(`--host`) 기준으로 `.loom` 파일·디렉터리를 컴파일 검사한다 |
| `loom lsp` | stdin/stdout 으로 언어 서버를 돌린다. 편집기 확장이 띄운다([`editor.md`](editor.md)) |
| `npm ci` 후 `npm run package`(`Tools/vscode-loom` 에서) | VS Code 확장을 `Tools/loom-lang-<버전>.vsix` 로 싼다(Node.js 필요, [`editor.md`](editor.md)) |
| `build\Debug\loom_sideview_capture.exe [boss\|slide\|hurt\|ram] <출력.png>` | 횡스크롤 샘플을 정해진 입력으로 돌려 고른 틱의 화면을 게임과 같은 HDR 캔버스·블룸과 UI 레이어로 화면 배율에서 찍어 PNG 시트로 남긴다(PC 전용, `Game/SideView/Capture.cpp`). 장면을 주지 않으면 시작 방을 달리고, `boss` 는 보스 방 전투, `slide` 는 슬라이드로 낮은 통로를 지나는 장면, `hurt` 는 잡몹과 부딪혀 처음 맞은 틱부터 피격 색수차가 줄어드는 장면, `ram` 은 보스가 뿔로 찌르는 동안을 판정 테두리와 함께 찍은 장면이다 |
| `build\Debug\loom_loomzero_capture.exe [장면] <출력.png>` | LoomZero 를 같은 방식으로 찍는다(`Game/LoomZero/Capture.cpp`). 장면은 모두 장면 스크립트(`Game/LoomZero/CaptureScenes/*.loom`, 스크립트 이름의 소문자, 규약은 [`systems.md`](../Game/LoomZero/Docs/systems.md) "캡처 장면 스크립트")이고, 모르는 장면이면 장면 이름을 보이고 종료 코드 2 로 끝난다. `--dump-host <경로>` 는 캡처 호스트 매니페스트만 쓴다. 장면마다 찍는 내용은 [`systems.md`](../Game/LoomZero/Docs/systems.md) "구성"의 캡처 장면 목록에 있다 |
| `build\Debug\loom_topview_capture.exe <장면> <출력.png>` | 숨긴 창에서 정해진 입력으로 게임 월드를 돌려 고른 틱의 화면을 게임과 같은 CRT 출력으로 화면 배율에서 찍어 한 장의 PNG 시트로 남긴다(PC 전용, `Game/TopView/Capture.cpp`). 인자 없이 실행하면 장면 목록이 나온다. 연출을 바꾸면 이것으로 화면을 확인한다. `stress` 장면은 무적으로 시작 방에 부하 시험 적 `kStressCount` 마리를 띄워 몰려들게 둔 뒤, 프로파일러 기록 창만큼 틱·그리기 구역 시간을 재 보고서를 찍는다. 시간을 볼 때는 `cmake --build build --config Release --target loom_topview_capture` 로 만든 `build\Release\` 판을 쓴다 |
| `build\Debug\loom_survivor_capture.exe [skills\|boss\|stress\|stress-skills\|stress-render] <출력.png>` | 서바이버 샘플을 고정 시드로 원을 그리며 걷고 레벨업은 저절로 골라, 고른 틱과 첫 선택 화면을 PNG 시트로 남긴다(PC 전용, `Game/Survivor/Capture.cpp`). `skills` 는 공격 스킬 넷을 최대 레벨로 올리고 진화시킨 장면, `boss` 는 엘리트·보스의 예고·탄·상자 알림과 클리어 결과 화면이다. `stress` 는 부하 시험 좀비를 깔고 틱·그리기 구역 시간을 프로파일러 보고서로 찍는다. `stress-skills` 는 같은 측정을 최대 스킬과 적 상한까지 채우는 유입으로 한다. `stress-render` 는 같은 부하에서 렌더 모드(HDR+블룸·HDR·LDR)마다 그리기·후처리·최종 출력 시간을 GPU 대기까지 넣어 표로 찍는다. 시간을 볼 때는 `cmake --build build --config Release --target loom_survivor_capture` 로 만든 `build\Release\` 판을 쓴다 |

산출물은 `build\Debug\loom.exe`(CLI), `build\Debug\loom_topview.exe`·`loom_topview_capture.exe`(PC 탑다운 샘플과 캡처 도구), `build\Debug\loom_sideview.exe`·`loom_sideview_capture.exe`(PC 횡스크롤 샘플과 캡처 도구), `build\Debug\loom_loomzero.exe`·`loom_loomzero_capture.exe`(PC LoomZero 와 캡처 도구), `build\Debug\loom_survivor.exe`·`loom_survivor_capture.exe`·`loom_survivor_bench.exe`(PC 서바이버 샘플과 캡처·벤치 도구), `build\Release\loom_survivor_bench.exe`(`bench.bat` 이 만드는 벤치), `build\Debug\loom_tests_common.exe`·`loom_tests_render.exe`·`loom_tests_topview.exe`·`loom_tests_sideview.exe`·`loom_tests_loomzero.exe`·`loom_tests_survivor.exe`(테스트 실행 파일), `build-web\loom_topview.html`·`loom_sideview.html`·`loom_loomzero.html`·`loom_survivor.html`(웹 게임), `build-web\loom_survivor_bench.js`(웹어셈블리 벤치, `node` 로 돌린다), `dist\web\`·`dist\loom-web.zip`·`dist\web-<게임>\`·`dist\loom-<게임>-web.zip`(웹 배포 묶음), `Android\app\build\outputs\apk\<게임>\debug\app-<게임>-debug.apk`(안드로이드 디버그 APK), `Android\app\build\outputs\bundle\<게임>Release\app-<게임>-release.aab`·`Android\app\build\outputs\apk\<게임>\release\app-<게임>-release.apk`(안드로이드 릴리스)다. `<게임>` 은 `topview`·`sideview`·`loomzero`·`survivor` 다.

## 구성

| CMake 구성 | 뜻 | `LOOM_DEV` |
|---|---|---|
| `Debug` | 디버그(`build.bat`) | 정의 |
| `RelWithDebInfo` | 개발: 최적화에 개발 기능(디버그 패널, 연습 설정, 개발 전용 방, 부하 시험)을 켠다 | 정의 |
| `Release`·`MinSizeRel` | 출시: 웹(`build-web.bat`), PC 배포 | 정의하지 않음 |

- `loom_project_options` 가 `LOOM_DEV=1` 을 정의하므로 한 구성 안의 모든 타깃이 같은 값을 본다. 코드는 `Framework/DevBuild.h` 의 `framework::kDevBuild` 로 값만 바꾸는 분기를 쓰고(`if constexpr`), API·멤버를 없앨 때만 `#ifdef LOOM_DEV` 를 쓴다. 반대 뜻의 매크로는 두지 않는다
- CMake 옵션 `LOOM_DEV_FEATURES`(기본 켬)를 끄면 구성과 상관없이 `LOOM_DEV` 를 정의하지 않고 디버그 패널도 링크하지 않는다(`LOOM_DEV_GENEX` 하나가 두 조건을 정한다). 안드로이드 릴리스 빌드는 AGP 가 네이티브를 `RelWithDebInfo` 로 빌드하므로 Gradle 이 `-DLOOM_DEV_FEATURES=OFF` 를 넘겨 출시 빌드로 만든다(`Android/app/build.gradle.kts`)
- 개발 구성 전용 타깃: `loom_tests_loomzero`·`loom_loomzero_capture` 는 LoomZero 개발 API 를 쓴다. `LOOM_DEV_FEATURES` 를 끄거나 단일 구성 생성기(Ninja·Makefile)에서 출시 구성을 고르면 타깃을 만들지 않는다. VS 같은 다중 구성 생성기에서는 출시 구성의 기본 빌드에서 빠지고(`EXCLUDE_FROM_DEFAULT_BUILD_RELEASE`·`..._MINSIZEREL`), 이름을 주어 빌드하면 진입 소스의 `#error` 로 멈춘다

## 안드로이드 릴리스 서명

`Android/app/build.gradle.kts` 가 서명 정보를 `Android/keystore.properties` 에서 먼저 읽고, 거기 없는 키는 환경변수에서 읽는다. 키 저장소 파일과 `keystore.properties` 는 git 에 올리지 않는다(`.gitignore`).

| `keystore.properties` 키 | 환경변수 | 뜻 |
|---|---|---|
| `storeFile` | `LOOM_KEYSTORE_FILE` | 키 저장소(`.jks`) 경로. 상대 경로는 `Android/` 기준 |
| `storePassword` | `LOOM_KEYSTORE_PASSWORD` | 키 저장소 비밀번호 |
| `keyAlias` | `LOOM_KEY_ALIAS` | 키 별칭 |
| `keyPassword` | `LOOM_KEY_PASSWORD` | 키 비밀번호 |

- 업로드 키는 JDK 의 `keytool -genkeypair -v -keystore upload.jks -alias upload -keyalg RSA -keysize 2048 -validity 10000` 으로 만든다. 잃어버리면 같은 앱으로 업데이트를 올릴 수 없으므로 저장소 밖에 따로 보관한다
- 스토어에 올릴 때마다 `build.gradle.kts` 의 `versionCode` 를 올린다. 사용자에게 보이는 버전은 `versionName` 이다
- 릴리스 빌드는 네이티브를 `RelWithDebInfo` 에 `LOOM_DEV_FEATURES=OFF` 로 빌드하고(위 "구성"), 네이티브 심볼 표(`ndk.debugSymbolLevel = SYMBOL_TABLE`)를 AAB 에 넣어 스토어 콘솔이 크래시 스택을 함수 이름으로 보여 준다
- 안드로이드 게임 목록은 `build.gradle.kts` 의 `loomGames` 다. 항목마다 플레이버 이름, 앱 ID, 네이티브 라이브러리(CMake 대상, `AndroidManifest.xml` 의 `android.app.lib_name`), 에셋 폴더와 복사할 확장자들을 적는다(한 폴더에 PNG·JSON 처럼 여러 확장자를 둘 수 있다). 빌드 때 그 게임의 에셋 폴더(`Game/<게임>/Scripts` 등)를 `manifest.txt` 와 함께 그 플레이버 APK 의 `assets/` 로 복사하고, 게임은 `framework::ReadAssetFolder` 로 목록 순서대로 읽는다. 프레임워크 에셋(`Framework/Assets/`)은 모든 플레이버의 `assets/Framework/` 로 복사한다. 앱 이름은 `src/main/res/values/strings.xml` 이 기본이고 플레이버 폴더(`src/<게임>/res/values/`)가 덮는다
- 플레이버는 CMake 에 `-DLOOM_ANDROID_GAME=<게임>` 을 넘긴다. 인자가 같으면 플레이버들이 `.cxx` 구성 폴더를 같이 써서 Gradle 이 작업 의존성 오류로 멈춘다

## 저장 파일 위치

설정·진행 저장 파일은 `Framework/Storage.h` 로 읽고 쓴다. 프레임워크 공통 옵션은 `settings.txt` 에 남는다([`architecture.md`](architecture.md) 공통 옵션). 탑다운 샘플은 `storageId` 가 `LoomDungeon` 이고 `settings.txt` 와 메타 진행 `progress.txt` 를 쓴다. 횡스크롤·LoomZero·서바이버는 `storageId` 를 두지 않아 옵션이 실행 중에만 남는다.

| 플랫폼 | 위치 |
|---|---|
| Windows | `%APPDATA%\LoomDungeon\` |
| 웹 | 메모리 FS `/LoomDungeon` 을 IDBFS 로 마운트한다. 브라우저 IndexedDB 의 데이터베이스 `/LoomDungeon` 에 남는다(출처별) |
| 안드로이드 | 앱 전용 내부 저장소(`ANativeActivity::internalDataPath`). 앱을 지우면 함께 지워진다 |

## PC 게임 에셋 경로

`loom_topview.exe` 는 실행 파일 옆에 `Scripts/` 폴더가 있으면 그 폴더를 에셋 루트로 쓰고(배포 묶음), 없으면 빌드 때 박은 소스 트리의 `Game/TopView/` 를 쓴다(`framework::DesktopAssetDir`, `Framework/AssetDir.h`).
배포할 때는 `Release` 구성으로 빌드한 실행 파일(디버그 패널과 개발 기능이 빠진다, 위 "구성"과 [`debug_ui.md`](debug_ui.md)) 옆에 `Scripts/`·`Rooms/`·`Data/`·`Assets/` 와 `Licenses/THIRD_PARTY_LICENSES.txt` 를 함께 둔다. `loom_sideview.exe`·`loom_loomzero.exe`·`loom_survivor.exe` 도 같은 규칙으로 각각 `Game/SideView/`·`Game/LoomZero/`·`Game/Survivor/` 를 쓴다.
프레임워크 에셋(디버그 글꼴)은 실행 파일 옆에 `Framework/` 폴더가 있으면 그곳을, 없으면 소스 트리의 `Framework/Assets/` 를 쓰므로(`framework::FrameworkAssetRoot`) 배포 묶음에는 `Framework/Assets/` 를 실행 파일 옆 `Framework/` 로 함께 둔다.

## 외부 의존성

CMake `FetchContent` 로 받는다. raylib 는 릴리스 태그로, 디버그 UI 용 imgui·rlImGui 는 커밋 SHA 로 고정한다. 올릴 때는 `CMakeLists.txt` 의 `GIT_TAG` 를 바꾸고 디버그 UI 를 켠 빌드로 확인한다.

raylib 은 받은 뒤 `Tools/patch_raylib.cmake` 로 고친다(`PATCH_COMMAND`, 고치는 곳은 [`architecture.md`](architecture.md) 그래픽 기준과 가상 해상도 캔버스). 고칠 곳을 못 찾으면 구성이 멈추므로 raylib 을 올리면 새 원문에 맞춘다. 스크립트를 바꾸면 다음 빌드가 다시 구성하면서 이미 받은 소스에도 패치를 다시 건다. 패치는 더하기만 하므로 패치를 빼거나 바꿨으면 `build/_deps/raylib-*`·`build-web/_deps/raylib-*`·`Android/app/.cxx` 를 지우고 다시 구성한다.

출시 묶음에 넣는 서드파티 라이선스 고지는 `Licenses/THIRD_PARTY_LICENSES.txt` 다. 출시 빌드에 들어가는 외부 코드와 글꼴(raylib 과 raylib 에 든 라이브러리, 프레임워크 디버그 글꼴 Neo둥근모, 웹은 Emscripten 런타임, 안드로이드는 NDK 의 native app glue) 중 고지가 필요한 것은 원문을 싣고, 필요 없는 것은 이름만 적는다. 디버그 UI(imgui·rlImGui)는 출시 구성에 들어가지 않으므로 싣지 않는다. 웹 묶음(`package-web.bat`)과 안드로이드 APK·AAB(`assets/`, `build.gradle.kts` 가 `Licenses/` 를 에셋 폴더로 더한다)에는 저절로 들어가고, PC 는 실행 파일 옆에 둔다. raylib·Emscripten·NDK 를 올리거나 외부 코드를 더하면 이 파일의 목록과 원문을 새 버전 기준으로 다시 맞춘다.

## 골든 테스트

`Tests/<묶음>/*.loom` 마다 출력을 만들어 옆의 기대 파일과 글자 그대로 비교한다. 줄 끝(CRLF)과 앞의 BOM 은 비교 전에 맞춘다.

- 파일 안에 `---` 만 있는 줄이 있으면 그 줄로 **사례**를 나눠 따로 돌리고, 출력도 `---` 줄로 이어 붙인다.
  런타임 오류는 프로그램을 멈추므로 오류 사례는 하나씩 나눈다. 사례마다 다른 사례의 줄은 빈 줄로 바꿔 돌려서, 오류의 줄 번호가 파일의 줄 번호와 같다.
  `loom ast`·`dis`·`run`·`ticks` 도 같은 방식으로 나누므로 테스트 파일을 그대로 열어 볼 수 있다
- 다르면 지금 출력을 `.actual` 로 남기고 처음 다른 줄 번호를 알린다(`.actual` 은 git 에 안 올라간다)
- 묶음은 `Tests/GoldenTests.cpp` 의 `suites` 표에 한 줄로 더한다(폴더, 기대 파일 확장자, 출력을 만드는 함수)
- C++ API 테스트는 묶음별 파일에 둔다. 각 파일이 `RunXxxTests(passed, failed)` 를 내보낸다(`TestSupport.h` 에 선언, PASS/FAIL 을 찍는 `RunTest` 는 `Loom/HeadlessTest.h`)
- 테스트 실행 파일은 여섯이다. 공통 `main`(`TestMain.cpp`)에 실행 파일마다 묶음 파일 하나(`CommonBundle.cpp`·`RenderBundle.cpp`·`TopViewBundle.cpp`·`SideviewBundle.cpp`·`LoomZeroBundle.cpp`·`SurvivorBundle.cpp`)를 링크하고, 그 파일의 `RunTestBundle` 이 부를 `RunXxxTests` 를 정한다. 새 묶음 파일은 맞는 실행 파일의 소스 목록(`CMakeLists.txt`)과 묶음 파일에 더한다
- 묶음 파일(LoomZero 는 `LoomZeroTests.cpp`)은 `RunXxxTests` 를 `RunTestGroup("묶음 이름", ...)` 으로 부른다. 실행 파일 인자는 돌릴 테스트를 고르는 말이고, 말이 지금 묶음 이름과 같거나 테스트 이름에 들어 있으면 그 테스트가 돈다(`loom::test::Select`, 골든은 묶음 `golden` 에서 파일마다 고른다). 고른 말에 맞는 테스트가 그 실행 파일에 없으면 묶음 이름을 찍고 4 로 끝난다
  - common: `golden`·`core_api`·`core_runtime`·`json`·`framework`·`framework_data`·`sprite_anim`·`tile_collision`·`lsp`, render: `render`
  - topview: `dungeon`·`combat`·`progress`·`feel`·`shop`, sideview: `sideview`, survivor: `survivor`
  - loomzero: `move`·`shot`·`data`·`slash`·`enemy`·`boss`·`practice`·`presentation`·`dodge`·`gimmick`·`break`·`midboss`·`volthunter`·`chip`·`capture`
- 공통 실행 파일은 게임 코드를 링크하지 않는다. 공통 테스트와 `TestSupport.h` 에서 게임 헤더를 include 하지 않는다
- 그리기 테스트(`loom_tests_render`)는 데스크톱에서 숨긴 창을 띄워 실제 GL 3.3 컨텍스트로 그리고, 결과를 GPU 에서 읽어 비교한다(골든 파일 없음). 그래픽 컨텍스트를 못 만드는 환경에서는 `Render/window` 로 실패한다. GLES·WebGL 셰이더는 이 테스트로 돌지 않으므로 셰이더를 고치면 웹·안드로이드에서 띄워 본다

| 파일 | 실행 파일 | 맡은 테스트 |
|---|---|---|
| `GoldenTests.cpp` | common | 위 골든 묶음 |
| `CoreApiTests.cpp` | common | 호스트·컴파일러·직렬화 등 코어 공개 API |
| `CoreRuntimeTests.cpp` | common | 스케줄러·핸들·despawn·필드 접근·대기 바인딩·바이트코드 헤더·프레임워크 런타임·호스트 매니페스트·추적·개발 도구(`RuntimeTools`) |
| `FrameworkDataTests.cpp` | common | JSON DOM 읽기(값·이스케이프·숫자 문법·깊이 한도·오류 위치)와 LDtk 프로젝트 읽기(레이어 정의·타일셋 정의·레벨·IntGrid·엔티티·필드·타일 레이어와 자동 레이어의 타일, 지원하지 않는 설정과 형식 오류의 위치) |
| `FrameworkTests.cpp` | common | 2계층 `ObjectTable` 수명·조회·순회와 바인딩 도우미, `ScriptSlot` 의 번호 재사용 안전성, `ChoicePrompt` 커서 규칙과 선택지 대기의 답·밀려남·끊김, 공통 옵션 읽기·쓰기와 설정 화면(`OptionsMenu`)의 줄·커서·값 바꾸기, 화면 연출 세기(`FxPulse`)의 센 쪽 우선·선형 감쇠와 흔들림(`ScreenShake`) 오프셋, 프레임 프로파일러의 켜고 끄기·구역 트리·자기 시간·기다리는 구역·카운터, 그래픽 기준(`GraphicsBaselineFailure`), `AppendSilhouette`·`FitToWidth`·`HotReload`, 월드 좌표 규약 도우미(`WorldSpace.h`)의 반올림·경사 바닥의 발 반올림·칸 번호·틱 변환, 판정 모양(`HitShapes.h`)의 원·사각형 겹침과 선분이 들어가는 비율, 이동 스틱(`TouchStick.h`)의 방향 판정(데드존 밖 빈틈 없음, 8방향 칸·좌우 우선·아날로그)과 손가락 잡기(영역 안에서 닿은 손가락만, 영역 밖으로 나가도 유지, 받침 따라오기, 다른 손가락이 빼앗지 못함), 터치 탭 모드(`TouchTaps.h`, 탭 모드에서 새로 닿은 손가락만 탭이고 탭한 손가락은 탭 모드가 끝나도 뗄 때까지 스틱·버튼에 넘기지 않음, 일시정지 버튼 자리는 탭이 아님)와 `InputState` 의 탭 누적, `ChoicePrompt::AnswerAt`, 바인딩 표 읽기(`ReadBindings`: 키보드·마우스·패드가 표를 따르고 끈 장치·없는 패드·묶지 않은 입력은 보지 않음, 이동 스틱 자리는 표가 정함, 빈 표는 모든 입력을 눌러도 아무것도 내지 않음) |
| `InputTestSupport.h` | common·topview·sideview·loomzero·survivor | 입력 바인딩 테스트가 같이 쓰는 가짜 장치(`InputDevices`)·표 비교 도우미와 샘플 게임 셋의 배치(게임 헤더는 include 하지 않는다) |
| `TileCollisionTests.cpp` | common | 타일 격자 충돌(`TileCollision.h`)의 이동(평지·원웨이·45도와 완만한 경사·반칸 블록 오르내리기·경사 벽과 천장, 반칸 턱), 완만한 경사 이음 검사, 선 빗면의 기울기, 사각형 질의, 원 겹침, 레이캐스트(정해 둔 선분과, 무작위 선분을 촘촘한 점 표본과 대조)·시야 |
| `RenderTests.cpp` | render | HDR 캔버스 팔레트 왕복(모든 채널 단계가 텍스처·정점 색 경로 모두, 디더 노이즈의 양 끝에서도 원래 8비트 값으로 돌아오는지), 이미시브 합·밝기 곱·1.0 을 넘는 값 보존·머티리얼을 바꿀 때 배치 끊기, 발광 텍셀(배율·배경이 비치지 않음·머티리얼 밝기와 곱·범위 밖 알파는 반투명·외곽선이 불투명으로 봄), 외곽선 모양(옆 스프라이트가 번지지 않음·뒤집기·확대)과 `ClearCanvas` 색, 림 라이트(둘레 띠의 폭에 따른 감소·비대칭 모양과 대각선 빛에서 좌우·상하 뒤집기와 확대를 따른 노말·rim 0 은 그대로, 점광원은 픽셀 위치에서 잰 방향과 거리 감쇠·반지름 밖은 그대로·상한을 넘는 빛은 버림, CPU 기준 식과 비교), 점광원 확산(알베도 × (밝기 + 확산 × 빛 합)·확산 0 은 빛 안에서도 그대로, CPU 기준 식과 비교), 1.0 을 넘는 값의 채널별 클램프(CPU 기준 식과 비교)와 팔레트 색이 정확한지, 블룸(사방 대칭·거리에 따른 감소·홀짝 위치·가장자리 클램프·팔레트 색은 번지지 않음·끄면 다시 그리지 않아도 포인트 샘플링 그대로), CRT 출력(효과를 끄면 포인트 확대와 같은 8비트 값·화면 배율 2 배면 스캔라인과 마스크가 꺼짐, 스캔라인 줄 가운데가 경계보다 밝고 대칭, 마스크 세 칸 주기, 화면 휨이 `CrtWarp` 와 같은 위치·휜 화면 밖 검정), 한글 디버그 글꼴(아틀라스가 보장 텍스처 폭 안인지, 한글·ASCII 폭과 `?` 대체, 정수 배 출력이 회색 없이 또렷하고 2배가 1배를 늘린 것과 같은지), 캔버스 출력 사각형(배수가 아닌 창에서 정수 배율과 화면비를 지킨 늘이기의 자리·레터박스·열 색, 왼쪽 위 내림), UI 레이어(LDR·HDR 캔버스 위에 2배 해상도로 덮이고, 투명·불투명·반투명이 한 번 알파 블렌딩한 색이며, 다시 그리면 지워짐), 비네트(기준 식과 비교, 1.0 을 넘는 색은 곱한 뒤 자름), 색 보정 LUT(한 변 16 칸 항등 LUT 는 모든 채널 단계가 원래 8비트 값, 칸 사이는 스트립 칸의 삼선형 보간과 같고 칸 수가 달라도 같음, 섞는 비율, 스트립 규칙에 맞지 않는 그림과 없는 파일은 받지 않고 돌던 LUT 를 둠, PNG 에셋 읽기), 데스크톱 첫 창 배율(UI 배율의 배수로 올리기와 모니터에 맞춰 내리기), 화면 터치 조작(스틱 받침이 화면·잡는 영역 안이고 영역이 버튼과 겹치지 않음, A·B·C·S 를 누르는 자리가 둘레 밖으로 조금 넓고 누르는 자리끼리·스틱 영역과 겹치지 않음, A 는 둥글게 그리고 숨긴 버튼은 그리지 않음, 잡은 스틱의 손잡이를 손가락 자리에 그림, 탭 모드는 일시정지 버튼만 그림), BGM 메모리 WAV(raylib 이 같은 샘플레이트·모노·16비트와 샘플로 읽음) |
| `GameDungeonTests.cpp` | topview | 던전 생성·방 템플릿·방 전환·조우·함정·층 진행·방 크기·피격 이벤트·런 흐름 |
| `GameCombatTests.cpp` | topview | 적 스크립트(리셋하면 같은 시드의 스크립트 난수 수열, 새 시드면 다른 수열 포함)·근접·패링과 가드·투사체·적 원형·구르기·가드 브레이크·환경 시너지 |
| `GameProgressTests.cpp` | topview | 유물·보스·보상·스킬·무기·데이터·모드·오디오·디버그 API·플레이어 스크립트·입력·게임 매니페스트만으로 스크립트 컴파일·조작 배치 표(샘플 배치와 같은지) |
| `GameFeelTests.cpp` | topview | 타격감·조작감 |
| `GameShopTests.cpp` | topview | 상점 방 생성·템플릿 규칙·골드 줍기와 드랍·상인 대화로 사기와 거절·터치 탭으로 선택지 고르기(숨긴 선택지를 건너뛴 줄, 상자 밖 탭은 버림)·말하던 상대가 떠나면 대화 닫기 |
| `SideviewTests.cpp` | sideview | 횡스크롤 착지·점프·점프 버퍼·코요테 시간·벽·대시·원웨이·경사(45도, 완만한 경사와 반칸 블록, 오르내릴 때 그린 발이 바닥에 붙는지)·잡몹 순찰·화면 밖 정리와 스폰·핫 리로드·문 전환·샷과 차지샷(지형을 지나가는 샷 포함)·잡몹 체력과 되살아나기·플레이어 피격(피격 색수차 포함)과 다시 시작·막기와 적 탄·포탑 시야·보스 방 잠금과 페이즈 전환·잡몹 공격 상자(시트 이벤트로 켜지고 뒤집히며 몸통 밖 플레이어를 맞힘)·어빌리티 해금과 슬라이드·방 횃불 파싱·방 텍스트 오류·LDtk 레벨 읽기(같은 내용의 방 텍스트와 같은 방이 되는지, LDtk 쪽 오류, 샘플 방 묶음)·방 타일(코드 오토타일 규칙과 반칸 블록 변형, LDtk 타일 레이어의 패스·순서·뒤집기와 오류)·스크립트 난수 시드(같은 시드로 다시 시작하면 같은 수열, 다른 시드면 다른 수열)·조작 배치 표(샘플 배치와 같은지) |
| `LoomZeroTests.cpp` | loomzero | 시스템별 묶음 함수(`RunLoomZero<묶음>Tests`)를 순서대로 부르는 진입점 |
| `LoomZeroTestSupport.h` | loomzero | 여러 묶음이 같이 쓰는 방 텍스트·월드 세우기·입력·진행 도우미(함수·상수는 `inline`, 전역 상태는 한 정의). 한 묶음만 쓰는 도우미는 그 묶음 파일의 익명 네임스페이스에 둔다 |
| `LoomZeroMoveTests.cpp` | loomzero | LoomZero 착지·점프·점프 버퍼·코요테 시간·벽·대시·원웨이·경사·잡몹 순찰·화면 밖 정리와 스폰·핫 리로드·벽 미끄럼·벽 오르기 |
| `LoomZeroShotTests.cpp` | loomzero | 문 전환·샷과 차지샷(발사 간격과 기억한 한 발·머즐·벽·문·잡몹 체력과 되살아나기)·샷 충전(베는 동안·맞고 밀려나는 동안 누른 샷 키의 충전, 누름만 있고 누르고 있지 않은 입력)·플레이어 피격·죽음과 다시 시작·구덩이·세로로 긴 방과 화면 밖 정리 |
| `LoomZeroDataTests.cpp` | loomzero | 방 텍스트·LDtk 읽기와 오류·방 타일·캐릭터 시트와 애니메이션 태그·스크립트 난수 시드·튜닝 데이터·조작 배치 표(마우스 왼쪽이 베기이고 점프가 아님, 마우스 밖은 샘플 배치와 같음) |
| `LoomZeroSlashTests.cpp` | loomzero | 근접 베기(땅 2연타와 한 베기에 잡몹마다 한 번 맞히기, 땅 베기 중 이동·방향 고정, 공중 베기와 착지 끊김, 맞으면 끊김, `attack` 이벤트 프레임에서만 켜지고 좌우로 뒤집히는 상자), 3타·대시 베기·벽 베기·세이버 차지 없음 |
| `LoomZeroEnemyTests.cpp` | loomzero | 적 탄(지형·경사·원웨이·무적·우선순위·화면 밖 정리)·시트 피격 상자(`hurtbox`: 플레이어·잡몹 판정 갈음, 뒤집기, 샷·베기·적 탄)·막기와 튕김·방패병 밀림(일반·차지샷 거리와 밀리는 동안의 막기, 벽·낭떠러지에서 멈춤, 등 뒤 샷은 밀지 않음)·포대(사격·시야·열림 애니메이션) |
| `LoomZeroBossTests.cpp` | loomzero | 보스 방(잠금·되살아나기·화면 밖 정리·호스트 함수·단계 감시)·히트스톱(거는 사건과 길이, 멈춘 동안의 무적·밀림·베기, 그동안 누른 키의 전달)과 화면 흔들림·맞힌 자리 불꽃(종류·자리·방향·수명)·움직임 먼지(대시·착지 문턱·벽 미끄럼·벽차기의 자리와 주기, 경사에서 빗면에 붙는 대시 먼지)·잡몹 공격 상자·가시 방 |
| `LoomZeroPracticeTests.cpp` | loomzero | 튜닝 저장소·어빌리티 끄기·무적·표적·디버그 잡몹·피해 기록·방 워프와 진입점·연습 방 프로젝트·표적 사격·개발 변수(표가 연습 설정 필드를 한 번씩 덮는지, 종류별 이름으로 정하기와 거절, 설정 파일의 주석·빈 줄·줄 번호 오류)·개발 전용 방 건너뛰기(만든 프로젝트와 실제 방 묶음) |
| `LoomZeroPresentationTests.cpp` | loomzero | 연출 카메라(줌·화면 맞춤·보간)·원경·효과음(레시피 파형, 동작·판정·스크립트가 내는 소리와 그 틱, 충전 루프, `PlaySfx`·쌓기 한도) |
| `LoomZeroDodgeTests.cpp` | loomzero | 베기와 적 탄(켜진 베기 상자에 겹친 `Normal`·`Hard` 탄이 지워지지 않고 불꽃·소리·히트스톱 없이 그대로 날아가 플레이어를 맞힘)·적 탄 종류(호스트 `Shoot` 의 종류 인자와 범위 밖 값, 표적 설정의 탄 종류)·저스트 대시(적 탄·잡몹 회피와 성공 무적·히트스톱, 창 길이, 창 간격과 성공 무적 중 간격 멈춤, 대시가 끝나면 닫히는 창, 켜고 끄기, 가시는 피하지 못함, 성공 뒤 충전이 생기지 않음) |
| `LoomZeroChipTests.cpp` | loomzero | 속성 칩(실제 `VoltHunter` 의 보상 칩, 보스 처치로 해금·장착, 차지샷에 실리는 속성과 기억한 차지샷, 일반 샷은 늘 None, 차지샷 명중 불꽃 종류, 다시 시작·문 전환·Reset 에서의 수명, 디버그로 띄운 보스는 보상 없음, 장착·해금 규칙) |
| `LoomZeroCaptureTests.cpp` | loomzero | 캡처 장면 스크립트(캡처 호스트 매니페스트로 컴파일, 조상 스크립트 제외와 원문에서 조상 찾기, 장면 이름, 고정 방)와 모든 장면을 화면 없이 끝까지 돌린 검사(`Check`). 캡처 도구의 `CaptureScript.cpp` 를 함께 링크한다 |
| `LoomZeroGimmickTests.cpp` | loomzero | 공용 기믹·움직이는 발판·무너지는 발판 |
| `LoomZeroBreakTests.cpp` | loomzero | 부서지는 벽·브레이크 게이지·확정 딜 타임 |
| `LoomZeroMidBossTests.cpp` | loomzero | 대형 벽 포대 중간 보스(`WallCannon`) |
| `LoomZeroVoltHunterTests.cpp` | loomzero | 전격 사냥꾼 보스 1(`VoltHunter`)·가로 벽 거리(`WallDistance`) |
| `SurvivorTests.cpp` | survivor | 서바이버 플레이어 이동·적 추적과 밀어내기(크기가 섞인 적을 모든 쌍 계산과 대조)·큰 적의 격자 조회 반경·접촉 피해와 무적·히트박스 관통·재타격·`defer` 정리·처치 보석과 `Killed`·경험치와 레벨·보석 줍기·레벨업 선택·스킬 이벤트·`Bolt`·`Orbit`·`Aura`·패시브 보정치·`Slash` 엇박 트랙·`Firebomb` 병과 불 장판 사슬·`WaitHitboxEnd`·패시브 넷·진화 후보와 갈아 끼우기·진화 스킬 덮어쓰기와 처치 반응·엘리트 예고와 돌진·상자 드랍과 열기·적 탄·종류 표 원거리 공격(멈춰 서기·쿨타임·탄 값)·보스 페이즈·클리어와 다시 시작·웨이브의 엘리트·보스·클리어 순서·게임 스크립트 한 판·핫 리로드 뒤 진행 유지·결정성·무리 목표와 대형·개체 적 속성과 이동·층별 처치 정리·층별 핫 리로드·벤치 시나리오·웨이브의 포위 무리·스크립트 난수 시드(같은 시드로 다시 시작하면 같은 수열, 다른 시드면 다른 수열)·조작 배치 표(샘플 배치와 같은지) |

| 묶음 | 기대 파일 | 출력 |
|---|---|---|
| `Lexer` | `.tokens` | `loom tokens` 와 같은 토큰 덤프 |
| `Parser` | `.ast` | `loom ast` 와 같은 S-식 덤프 |
| `Compiler` | `.dis` | `loom dis` 와 같은 디스어셈블(프로그램 하나) |
| `Vm` | `.out` | `loom run --no-fold` 와 같은 실행 결과(`print`·`Log` 가 찍은 줄, 돌려준 값, 오류). 상수 식도 VM 이 계산한다 |
| `Tracks` | `.out` | `loom ticks` 와 같은 틱이 붙은 실행 결과(`[30] int 1`, `[30] 끝`). 대기와 트랙([`scheduler.md`](scheduler.md)) |
| `Vm(접기)` | `.out` | 같은 파일을 상수 접기를 켜고 돌려 **같은 기대 파일**과 견준다. 접은 결과가 실행 결과와 같은지 본다. `--update` 때 기대 파일을 쓰지 않는다 |
| `Compiler(바이트코드)`·`Vm(바이트코드)`·`Tracks(바이트코드)` | `.dis`·`.out` | 컴파일한 모듈을 직렬화했다가 다시 읽어(역직렬화 검증 포함) **같은 기대 파일**과 견준다. `--update` 때 기대 파일을 쓰지 않는다 |

## 폴더

| 폴더 | 내용 |
|---|---|
| `Include/Loom/` | 공개 API 헤더(`Loom.h` 등). 외부 프로젝트는 `Loom::Core` 를 링크해 쓴다 |
| `Source/Loom/` | 언어 본체 구현 및 내부 헤더(`loom_core`), 테스트·CLI용 디버그 유틸리티(`loom_debug`) |
| `Source/Cli/` | `loom.exe` (`LOOM_BUILD_CLI`) |
| `Framework/` | 샘플 게임들이 같이 쓰는 2계층 플랫폼 셸과 공통 도구(`game_framework`), 프레임워크 에셋(`Framework/Assets/`, 디버그 글꼴). 샘플과 함께 `LOOM_BUILD_GAME` 으로 켠다 |
| `Game/TopView/` | 탑다운 샘플 게임(`topview_sim`, `loom_topview.exe`, `Scripts/**/*.loom`) |
| `Game/SideView/` | 횡스크롤 샘플 게임(`sideview_sim`, `loom_sideview.exe`) |
| `Game/LoomZero/` | 출시 게임 LoomZero(`loomzero_sim`, `loom_loomzero.exe`) |
| `Game/Survivor/` | 서바이버 샘플 게임(`survivor_sim`, `loom_survivor.exe`) |
| `Tests/` | 계층·게임별 테스트 실행 파일과 골든 묶음별 입력·기대 파일(`LOOM_BUILD_TESTS`) |
| `Web/` | Emscripten HTML 셸(`shell.html`) |
| `Android/` | Android NDK/Gradle 프로젝트(`app/build.gradle.kts`, `AndroidManifest.xml`) |
| `Licenses/` | 출시 묶음에 넣는 서드파티 라이선스 고지(`THIRD_PARTY_LICENSES.txt`) |
| `Docs/` | 언어 명세, 부분별 구현 설명, 로드맵 |
