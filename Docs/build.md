# 빌드와 테스트

PC·웹·안드로이드 빌드, 테스트 실행, 구성, 배포 묶음을 다룬다.

코드: `build.bat`, `build-web.bat`, `run-web.bat`, `package-web.bat`, `build-android.bat`, `bench.bat`, `run-*.bat`, `CMakeLists.txt`, `Android/app/build.gradle.kts`
테스트: `Tests/`

## 요구 도구

- PC: Visual Studio 2026(C++ 데스크톱 워크로드). CMake 가 PATH 에 없으면 Visual Studio 에 든 것을 쓴다
- 웹: Emscripten SDK(`EMSDK`, 없으면 `C:\emsdk`·`D:\emsdk`)와 Ninja. SDK 위치를 바꾸면 `build-web/` 을 지우고 다시 구성한다
- 안드로이드: Android SDK(API 35), NDK `27.2.12479018`, CMake `3.22.1`, JDK 17 이상. APK 는 arm64 만 담는다. 에뮬레이터는 API 35 x86_64 이미지를 `-gpu host` 로 띄운다(죽으면 `-feature -Vulkan`)
- 도구: Python·Pillow, Aseprite, LDtk 1.5.3(횡스크롤 방), Node.js(VS Code 확장)
- 실행: 데스크톱 GL 3.3, 안드로이드 GLES 3.1, 웹 WebGL 2(GLES·WebGL 은 `EXT_color_buffer_float`). 못 미치면 안내 화면과 로그 `GRAPHICS:` 줄이 나온다

## `build.bat`

`build.bat [common|topview|sideview|survivor] [테스트 말...] [--update]`. 처음이면 `build/` 에 구성하고 Debug 로 빌드한 뒤, 게임 실행 파일의 `--dump-host` 로 `host_manifest.json` 을 다시 쓰고 테스트 실행 파일을 돌린다.

| 대상 | 빌드하고 돌리는 것 |
|---|---|
| (없음) | 모든 타깃, 매니페스트, 테스트 실행 파일 |
| `common` | `loom.exe`, `loom_tests_common`(언어·VM, 런타임, 프레임워크, 언어 서버), `loom_tests_render`(그리기 GPU), `loom_unity_check`(유니티 빌드 검사) |
| `topview`·`sideview`·`survivor` | 그 샘플, 캡처 도구(서바이버는 벤치도), 매니페스트, `loom_tests_<대상>` |

- 결과: 실행 파일마다 `N 통과, 0 실패` 줄을 찍고 끝 줄이 `build.bat: tests passed [...]` 여야 한다. 실패가 있으면 나머지도 돌린 뒤 `build.bat: tests FAILED [...]` 로 끝난다
- 테스트 말: 대상 뒤에 주면 묶음 이름과 같거나 이름에 그 말이 든 테스트만 돈다(`build.bat topview combat`). 맞는 테스트가 없는 실행 파일은 묶음 이름을 찍고 4 로 끝난다. 고치는 동안만 쓰고 커밋 전 검증은 말 없이 한다
- `--update`: 골든 기대 파일(공통 테스트에만 있다)을 지금 출력으로 다시 쓴다. 쓴 뒤 `git diff` 로 본다
- 묶음 이름: common 은 `golden`·`core_api`·`core_runtime`·`json`·`framework`·`framework_data`·`sprite_anim`·`tile_collision`·`lsp`, topview 는 `dungeon`·`combat`·`progress`·`feel`·`shop`, render·sideview·survivor 는 실행 파일 이름과 같다

## 실행·웹·안드로이드·벤치

`[게임]` 은 `topview`·`sideview`·`survivor` 다(웹은 주지 않으면 `topview`).

| 명령 | 하는 일 |
|---|---|
| `run-<게임>.bat` | PC 게임을 띄운다. 실행 파일이 없으면 `build.bat <게임>` 부터 돌리고, 인자는 게임에 넘긴다 |
| `build-web.bat` | `build-web/` 에 Emscripten·Ninja 로 구성해 웹 대상(샘플과 서바이버 웹 벤치)을 Release 로 빌드한다 |
| `build-web.bat --dev` | 최적화한 개발 빌드를 `build-web-dev/` 에 `RelWithDebInfo` 로 빌드한다(구성 절) |
| `run-web.bat [게임] [포트] [--dev]` | 웹을 증분 빌드하고 `Tools/serve_web.py`(캐시 끔)로 띄워 그 게임 페이지를 연다. `--dev` 는 개발 빌드를 띄운다 |
| `package-web.bat [게임]` | 올릴 파일(`index.html`, `.js`·`.wasm`·`.data`, 라이선스 고지)을 `dist\web\`(탑다운)이나 `dist\web-<게임>\` 에 모아 zip 으로 묶는다 |
| `build-android.bat [게임]` | Gradle 래퍼로 디버그 APK 를 만든다. 게임마다 제품 플레이버이고, 게임을 주지 않으면 모두 만든다 |
| `build-android.bat [게임] --profile` | 최적화한 개발 APK(`profile` 빌드 타입)를 디버그 키로 서명해 만든다 |
| `build-android.bat [게임] --release` | 서명한 릴리스 AAB(스토어)와 APK(기기 확인)를 만든다. 서명 정보가 없으면 네이티브 빌드 전에 멈춘다 |
| `bench.bat [적 수...]` | 서바이버 적 층 비교 벤치를 Release 로 빌드해 돌린다([`sample_survivor.md`](sample_survivor.md)) |

캡처 도구(`loom_<게임>_capture`)와 에셋 생성 스크립트(`Tools/*.py`)는 각 샘플 문서에 있다.

## 구성

| CMake 구성 | 쓰는 곳 | `LOOM_DEV` |
|---|---|---|
| `Debug` | `build.bat`, 안드로이드 디버그 | 정의 |
| `RelWithDebInfo` | 최적화한 개발 빌드: PC, 웹 `build-web.bat --dev`, 안드로이드 `profile` | 정의 |
| `Release`·`MinSizeRel` | 출시: 웹, PC 배포 | 정의하지 않음 |

- 최적화한 개발 빌드는 출시 빌드의 성능을 재면서 프로파일러 부하 시험·디버그 HUD 를 쓰는 용도다. 웹은 `build-web.bat` 이 `RelWithDebInfo` 플래그를 `-O3` 로 바꾸고 DWARF(`-g`) 대신 함수 이름(`--profiling-funcs`)만 남긴다. DWARF 를 남기면 링크 뒤 wasm 최적화가 줄어 출시 빌드와 시간이 달라진다. 안드로이드 `profile` 은 디버그 불가 빌드 타입이라 AGP 가 네이티브를 `RelWithDebInfo` 로 빌드한다
- `loom_project_options` 가 `LOOM_DEV_GENEX` 로 `LOOM_DEV=1` 을 정의하므로 한 구성의 모든 타깃이 같은 값을 본다. 반대 뜻의 매크로는 두지 않는다
- 옵션 `LOOM_DEV_FEATURES`(기본 켬)를 끄면 구성과 상관없이 정의하지 않는다. 안드로이드 릴리스는 AGP 가 네이티브를 `RelWithDebInfo` 로 빌드하므로 Gradle 이 이 옵션을 끈다
- `LOOM_ENABLE_DEBUG_UI`(데스크톱만 켬)는 imgui·rlImGui 로 디버그 패널(`game_debug_ui`)을 만든다. 패널은 개발 구성에서만 링크되고 그때만 같은 이름의 매크로가 정의된다(패널 코드는 그 `#ifdef` 로 감싼다)
- 출시 구성에서는 디버그 패널, 데스크톱 에셋 핫 리로드(`Framework/HotReload.h`), 게임 실행 파일의 `--dump-host`, 프로파일러 부하 시험(`Skill` 버튼과 그 터치 버튼), 탑다운 디버그 HUD 가 빠진다. 프로파일러 HUD(`F2`·네 손가락 터치)는 출시 구성에도 남는다

## 안드로이드

- 게임 목록은 `build.gradle.kts` 의 `loomGames`(플레이버, 앱 ID, 네이티브 라이브러리, 에셋 폴더와 확장자)다. 빌드 때 에셋 폴더를 `manifest.txt` 와 함께 APK `assets/` 로 복사하고 게임은 `framework::ReadAssetFolder` 로 읽는다. `Framework/Assets/` 와 `Licenses/` 도 들어간다. 앱 이름은 `src/<게임>/res/values/strings.xml` 이 `src/main` 것을 덮는다
- 플레이버마다 CMake 에 `-DLOOM_ANDROID_GAME=<게임>` 을 넘긴다. 인자가 같으면 `.cxx` 구성 폴더를 같이 써서 서로의 출력을 덮는다
- 릴리스 서명은 `Android/keystore.properties` 의 `storeFile`(상대 경로는 `Android/` 기준)·`storePassword`·`keyAlias`·`keyPassword` 를 먼저 보고, 없으면 환경변수 `LOOM_KEYSTORE_FILE`·`LOOM_KEYSTORE_PASSWORD`·`LOOM_KEY_ALIAS`·`LOOM_KEY_PASSWORD` 를 읽는다. 키 저장소와 이 파일은 git 에 올리지 않는다
- 업로드 키(`keytool -genkeypair`)를 잃으면 업데이트를 올릴 수 없으므로 저장소 밖에 둔다. 스토어에 올릴 때마다 `versionCode` 를 올린다

## 저장 파일과 에셋 경로

- 저장 파일은 `Framework/Storage.h` 로 이름으로 읽고 쓴다(공통 옵션은 `settings.txt`). 폴더 이름은 `AppConfig::storageId` 이고, 비우면 저장하지 않는다. 탑다운 샘플만 두고(`LoomDungeon`) 메타 진행 `progress.txt` 도 쓴다
- 위치: Windows `%APPDATA%\<storageId>\`, 그 밖의 데스크톱 `$XDG_DATA_HOME/<storageId>`, 웹은 IndexedDB 와 동기화하는 `/<storageId>`, 안드로이드는 앱 내부 저장소(앱을 지우면 지워진다)
- PC 게임은 실행 파일 옆에 `Scripts/` 가 있으면 그곳을, 없으면 빌드 때 박은 `Game/<게임>/` 을 에셋 루트로 쓴다(`Framework/AssetDir.h`). 프레임워크 에셋도 옆의 `Framework/` 가 없으면 소스의 `Framework/Assets/` 다
- PC 배포 묶음은 `Release` 실행 파일 옆에 그 게임의 에셋 폴더(웹 `loom_web_game` 이 싣는 폴더), `Framework/Assets/` 를 옮긴 `Framework/`, `Licenses/THIRD_PARTY_LICENSES.txt` 를 둔다

## 외부 의존성

- `FetchContent` 로 받고 `GIT_TAG` 에 고정한다(raylib 은 릴리스 태그, imgui·rlImGui 는 커밋 SHA). 올리면 디버그 UI 를 켠 빌드로 확인한다
- raylib 은 받은 뒤 `Tools/patch_raylib.cmake` 로 고친다: 안드로이드에서 GLES 3 을 기본으로 하고(GLESv3 링크, EGL 컨텍스트 버전) 창 버퍼가 창 크기 변경(접기, 멀티 윈도)을 따르게 한다. 고칠 곳을 못 찾으면 구성이 멈추므로 raylib 을 올리면 새 원문에 맞춘다. 패치를 빼거나 바꿨으면 `build/_deps/raylib-*`·`build-web/_deps/raylib-*`·`Android/app/.cxx` 를 지우고 다시 구성한다
- 서드파티 고지 `Licenses/THIRD_PARTY_LICENSES.txt` 는 출시 빌드에 들어가는 외부 코드와 글꼴만 싣는다(imgui·rlImGui 는 빠진다). 웹 묶음과 APK·AAB 에는 저절로 들어간다. 외부 코드를 올리거나 더하면 다시 맞춘다

## 테스트 구성

- 테스트 실행 파일(`loom_tests_<이름>`)마다 `Tests/TestMain.cpp` 에 묶음 파일(`*Bundle.cpp`) 하나를 링크하고, 그 `RunTestBundle` 이 `RunTestGroup("묶음", RunXxxTests)` 로 돌릴 것을 정한다. 새 테스트 파일은 `CMakeLists.txt` 소스 목록(`loom_sources_exist`)과 묶음 파일에 더한다
- 공통 실행 파일은 게임 코드를 링크하지 않고, 공통 테스트와 `TestSupport.h` 는 게임 헤더를 include 하지 않는다
- `loom_unity_check` 는 코어·런타임 소스(`loom_core`·`loom_runtime`)를 한 파일로 묶어 컴파일만 한다. 엔진에 소스째 넣으면 유니티 빌드로 묶이므로, 파일끼리 익명 네임스페이스·`static` 이름이 겹치면 여기서 빌드가 실패한다
- 그리기 테스트는 숨긴 창의 GL 3.3 컨텍스트로 그려 비교한다. GLES·WebGL 셰이더는 돌지 않으므로 셰이더를 고치면 웹·안드로이드에서 띄워 본다

## 골든 테스트

`Tests/<폴더>/*.loom` 마다 출력을 옆의 기대 파일과 글자 그대로 비교한다(`Tests/GoldenTests.cpp` 의 `suites`). 줄 끝과 BOM 은 비교 전에 맞춘다. 다르면 `.actual` 을 남기고(git 제외) 처음 다른 줄을 알린다.

| 폴더 | 기대 파일 | 출력 |
|---|---|---|
| `Lexer`·`Parser`·`Compiler` | `.tokens`·`.ast`·`.dis` | `loom tokens`·`ast`·`dis` |
| `Vm` | `.out` | `loom run --no-fold`. 상수 접기를 켜고 한 번 더 견준다 |
| `Tracks` | `.out` | `loom ticks`(줄마다 틱) |

- `Compiler`·`Vm`·`Tracks` 는 직렬화했다 다시 읽은 모듈로도 같은 기대 파일과 견준다. 이런 추가 비교는 `--update` 때 기대 파일을 쓰지 않는다
- `---` 만 있는 줄로 사례를 나눠 따로 돌린다(다른 사례의 줄은 빈 줄이 되어 줄 번호가 같다). 런타임 오류는 프로그램을 멈추므로 오류 사례는 하나씩 나눈다

## 폴더

| 폴더 | 내용 |
|---|---|
| `Include/Loom/`·`Source/` | 공개 헤더(외부 프로젝트는 `Loom::Core` 링크)와 구현 |
| `Framework/` | 샘플 공통 플랫폼 셸과 도구 |
| `Game/TopView/`·`SideView/`·`Survivor/` | 샘플 게임 |
| `Tests/`·`Tools/` | 테스트, 도구 스크립트·VS Code 확장 |
| `Web/`·`Android/`·`Licenses/` | HTML 셸, Gradle 프로젝트, 서드파티 고지 |
