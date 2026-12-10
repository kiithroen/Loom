cmake_minimum_required(VERSION 3.22)
project(Loom LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(ANDROID)
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
endif()

set(_loom_desktop_default OFF)
if(PROJECT_IS_TOP_LEVEL AND NOT ANDROID AND NOT EMSCRIPTEN)
    set(_loom_desktop_default ON)
endif()

option(LOOM_BUILD_CLI "Build loom CLI" ${_loom_desktop_default})
option(LOOM_BUILD_GAME "Build sample games" ${PROJECT_IS_TOP_LEVEL})
option(LOOM_BUILD_TESTS "Build golden tests" ${_loom_desktop_default})
option(LOOM_ENABLE_SANITIZERS "Enable ASan/UBSan in Debug builds" OFF)

# 소스 파일이 모두 있으면 out_var 를 TRUE 로 둔다. 하나라도 없으면 경고를 남기고 FALSE 로 둔다.
# 게임·테스트 대상은 이것으로 감싸서, 다른 작업이 대상만 먼저 등록하고 파일을 아직 만들지 않았어도 구성 전체가 실패하지 않게 한다
function(loom_sources_exist out_var)
    foreach(src IN LISTS ARGN)
        if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${src}")
            message(WARNING "${src} 가 없어 이 대상을 건너뛴다")
            set(${out_var} FALSE PARENT_SCOPE)
            return()
        endif()
    endforeach()
    set(${out_var} TRUE PARENT_SCOPE)
endfunction()

add_library(loom_project_options INTERFACE)
if(MSVC)
    # 소스와 문자열이 UTF-8 이다(한국어 오류 메시지)
    target_compile_options(loom_project_options INTERFACE /utf-8 /W4 /permissive-)
    # Visual Studio 생성기는 한 타깃의 cpp 를 한 파일씩 컴파일한다. /MP 로 코어마다 나눠 컴파일한다
    target_compile_options(loom_project_options INTERFACE /MP)
    if(LOOM_ENABLE_SANITIZERS)
        target_compile_options(loom_project_options INTERFACE $<$<CONFIG:Debug>:/fsanitize=address>)
    endif()
else()
    target_compile_options(loom_project_options INTERFACE -Wall -Wextra -Wpedantic)
    if(LOOM_ENABLE_SANITIZERS AND NOT EMSCRIPTEN)
        target_compile_options(loom_project_options INTERFACE $<$<CONFIG:Debug>:-fsanitize=address,undefined -fno-omit-frame-pointer>)
        target_link_options(loom_project_options INTERFACE $<$<CONFIG:Debug>:-fsanitize=address,undefined>)
    endif()
endif()
# 개발 구성(Debug·RelWithDebInfo)은 LOOM_DEV 를 정의하고 출시 구성(Release·MinSizeRel)은 정의하지 않는다(Framework/DevBuild.h).
# 디버그 패널을 링크하는 조건과 같다. 모든 타깃이 이 대상을 링크하므로 한 구성 안에서는 모두 같은 값을 본다.
# LOOM_DEV_FEATURES 를 끄면 구성과 상관없이 정의하지 않는다(안드로이드 릴리스는 AGP 가 RelWithDebInfo 로 빌드하므로 Gradle 이 끈다)
option(LOOM_DEV_FEATURES "Define LOOM_DEV in Debug and RelWithDebInfo" ON)
# LOOM_DEV_GENEX 는 개발 구성에서 참인 생성식이고, LOOM_DEV_TARGETS 는 개발 전용 타깃(캡처·LoomZero 테스트)을 만들지 여부다.
# 단일 구성 생성기(Ninja·Makefile)는 출시 구성이면 개발 전용 타깃을 만들지 않고, 다중 구성은 VS 의 EXCLUDE_FROM_DEFAULT_BUILD_* 로 출시 구성 빌드에서 뺀다
get_property(_loom_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(NOT LOOM_DEV_FEATURES)
    set(LOOM_DEV_GENEX "0")
    set(LOOM_DEV_TARGETS OFF)
else()
    set(LOOM_DEV_GENEX "$<NOT:$<CONFIG:Release,MinSizeRel>>")
    if(NOT _loom_multi_config AND CMAKE_BUILD_TYPE MATCHES "^(Release|MinSizeRel)$")
        set(LOOM_DEV_TARGETS OFF)
    else()
        set(LOOM_DEV_TARGETS ON)
    endif()
endif()
target_compile_definitions(loom_project_options INTERFACE $<${LOOM_DEV_GENEX}:LOOM_DEV=1>)

# 언어 본체. 외부 의존성이 없다
add_library(loom_core STATIC
    Source/Loom/Assert.cpp
    Source/Loom/Token.cpp
    Source/Loom/Lexer.cpp
    Source/Loom/Ast.cpp
    Source/Loom/Parser.cpp
    Source/Loom/Value.cpp
    Source/Loom/Opcode.cpp
    Source/Loom/Compiler.cpp
    Source/Loom/CompilerConst.cpp
    Source/Loom/CompilerStmt.cpp
    Source/Loom/CompilerExpr.cpp
    Source/Loom/CompilerScript.cpp
    Source/Loom/Disassembler.cpp
    Source/Loom/Operations.cpp
    Source/Loom/Vm.cpp
    Source/Loom/Scheduler.cpp
    Source/Loom/Serializer.cpp
    Source/Loom/SerializerValidate.cpp
    Source/Loom/Host.cpp
    Source/Loom/Json.cpp
    Source/Loom/StdLib.cpp
    Source/Loom/FolderList.cpp
)
target_compile_features(loom_core PUBLIC cxx_std_20)
target_include_directories(loom_core PUBLIC Include PRIVATE Source)
target_link_libraries(loom_core PRIVATE loom_project_options)
add_library(Loom::Core ALIAS loom_core)

if(LOOM_BUILD_CLI OR LOOM_BUILD_TESTS)
    # CLI·테스트용 디버그/덤프 유틸리티
    add_library(loom_debug STATIC Source/Loom/Debug.cpp)
    target_link_libraries(loom_debug PUBLIC loom_core PRIVATE loom_project_options)
    target_include_directories(loom_debug PUBLIC Source)

    # 언어 서버(loom lsp)의 분석·프로토콜 계층. 편집기 확장(Tools/vscode-loom)이 loom.exe 를 띄워 쓴다
    add_library(loom_lsp STATIC Source/Lsp/Analysis.cpp Source/Lsp/Features.cpp Source/Lsp/Server.cpp)
    target_link_libraries(loom_lsp PUBLIC loom_core loom_debug PRIVATE loom_project_options)
endif()

if(LOOM_BUILD_CLI)
    # loom.exe — 단계마다 하위 명령이 는다(tokens, ast, dis, run, check, build, lsp)
    add_executable(loom_cli Source/Cli/Main.cpp)
    target_link_libraries(loom_cli PRIVATE loom_core loom_debug loom_lsp loom_project_options)
    set_target_properties(loom_cli PROPERTIES OUTPUT_NAME loom)
endif()

if(LOOM_BUILD_GAME OR LOOM_BUILD_TESTS)
    # 2계층: 헤드리스 공통 런타임
    add_library(loom_runtime STATIC Source/Loom/ScriptRuntime.cpp Source/Loom/RuntimeTools.cpp)
    target_include_directories(loom_runtime PUBLIC Include)
    target_link_libraries(loom_runtime PUBLIC loom_core PRIVATE loom_project_options)

    # 2계층 게임 공통 헤더 경로("Framework/X.h"). 헤더만인 도구(ObjectTable.h)는 raylib 없는 헤드리스 타깃도 쓴다
    add_library(game_framework_headers INTERFACE)
    target_include_directories(game_framework_headers INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(game_framework_headers INTERFACE loom_runtime)

    # 헤드리스 데이터 읽기(LDtk 프로젝트, Aseprite 시트), 타일 격자 충돌, 칩튠 파형 합성. raylib 에 기대지 않아 시뮬레이션과 테스트가 같이 쓴다
    add_library(game_framework_data STATIC Framework/Ldtk.cpp Framework/SpriteAnim.cpp Framework/TileCollision.cpp Framework/Synth.cpp)
    target_link_libraries(game_framework_data PUBLIC game_framework_headers PRIVATE loom_project_options)

    # 헤드리스 게임 시뮬레이션. raylib 창과 테스트 러너가 같이 쓴다
    add_library(topview_sim STATIC
        Game/TopView/Dungeon.cpp
        Game/TopView/GameData.cpp
        Game/TopView/MetaProgress.cpp
        Game/TopView/World.cpp
        Game/TopView/WorldRun.cpp
        Game/TopView/WorldRewards.cpp
        Game/TopView/WorldShop.cpp
        Game/TopView/WorldPlayer.cpp
        Game/TopView/WorldActors.cpp
        Game/TopView/WorldHost.cpp
        Game/TopView/WorldHostEnemy.cpp
        Game/TopView/WorldHostRoom.cpp
        Game/TopView/WorldHostPlayer.cpp
        Game/TopView/WorldCombat.cpp
        Game/TopView/WorldPhysics.cpp
        Game/TopView/WorldFx.cpp
    )
    target_include_directories(topview_sim PUBLIC Game/TopView)
    target_link_libraries(topview_sim PUBLIC game_framework_headers PRIVATE loom_project_options)

    # 횡스크롤 샘플의 헤드리스 시뮬레이션
    add_library(sideview_sim STATIC Game/SideView/CharacterAnim.cpp Game/SideView/Room.cpp Game/SideView/World.cpp
        Game/SideView/WorldHost.cpp)
    target_link_libraries(sideview_sim PUBLIC game_framework_headers game_framework_data PRIVATE loom_project_options)

    # LoomZero(출시 게임)의 헤드리스 시뮬레이션
    loom_sources_exist(_ok Game/LoomZero/CameraRig.cpp Game/LoomZero/CharacterAnim.cpp Game/LoomZero/Feedback.cpp
        Game/LoomZero/Room.cpp Game/LoomZero/Sound.cpp Game/LoomZero/World.cpp Game/LoomZero/WorldCombat.cpp
        Game/LoomZero/WorldDev.cpp Game/LoomZero/WorldHost.cpp Game/LoomZero/WorldPhysics.cpp Game/LoomZero/WorldRooms.cpp
        Game/LoomZero/TuningData.cpp Game/LoomZero/DevVars.cpp)
    if(_ok)
        add_library(loomzero_sim STATIC Game/LoomZero/CameraRig.cpp Game/LoomZero/CharacterAnim.cpp Game/LoomZero/Feedback.cpp
            Game/LoomZero/Room.cpp Game/LoomZero/Sound.cpp Game/LoomZero/World.cpp Game/LoomZero/WorldCombat.cpp
            Game/LoomZero/WorldDev.cpp Game/LoomZero/WorldHost.cpp Game/LoomZero/WorldPhysics.cpp Game/LoomZero/WorldRooms.cpp
            Game/LoomZero/TuningData.cpp Game/LoomZero/DevVars.cpp)
        target_link_libraries(loomzero_sim PUBLIC game_framework_headers game_framework_data PRIVATE loom_project_options)
    endif()

    # 서바이버 샘플의 헤드리스 시뮬레이션
    add_library(survivor_sim STATIC Game/Survivor/World.cpp Game/Survivor/WorldHost.cpp Game/Survivor/Bench.cpp)
    target_link_libraries(survivor_sim PUBLIC game_framework_headers PRIVATE loom_project_options)
endif()

if(LOOM_BUILD_GAME)
    include(FetchContent)
    set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(BUILD_GAMES OFF CACHE BOOL "" FORCE)
    # 그래픽 기준(Framework/GraphicsBaseline.h): 데스크톱은 raylib 기본값 GL 3.3, 웹·안드로이드는 GLES 3(웹은 WebGL 2)이다
    if(EMSCRIPTEN)
        set(PLATFORM "Web" CACHE STRING "" FORCE)
        set(LOOM_ENABLE_DEBUG_UI OFF CACHE BOOL "" FORCE)
        # raylib 이 -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 를 건다. GRAPHICS 는 raylib 웹 기본값(ES2)을 미리 바꿔
        # OPENGL_VERSION 과 어긋난다는 경고를 막는다
        set(OPENGL_VERSION "ES 3.0" CACHE STRING "" FORCE)
        set(GRAPHICS "GRAPHICS_API_OPENGL_ES3")
    elseif(ANDROID)
        set(PLATFORM "Android" CACHE STRING "" FORCE)
        set(LOOM_ENABLE_DEBUG_UI OFF CACHE BOOL "" FORCE)
        # 안드로이드 기본값을 ES3 로 바꾸는 것은 raylib 패치(Tools/patch_raylib.cmake)다
        set(OPENGL_VERSION "ES 3.0" CACHE STRING "" FORCE)
    else()
        option(LOOM_ENABLE_DEBUG_UI "Enable Dear ImGui + rlImGui debug UI on desktop (Debug and RelWithDebInfo only)" ON)
    endif()
    # raylib 소스 패치(안드로이드 GLES 3). 스크립트가 바뀌면 다시 구성하고, 해시가 명령줄에
    # 들어가 이미 받은 소스에도 패치 단계가 다시 돈다. 패치는 더하기만 하므로 빼거나 바꾸면 _deps/raylib-* 를 지우고 다시 구성한다
    set(_raylib_patch "${CMAKE_CURRENT_SOURCE_DIR}/Tools/patch_raylib.cmake")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_raylib_patch}")
    file(SHA256 "${_raylib_patch}" _raylib_patch_hash)
    string(SUBSTRING "${_raylib_patch_hash}" 0 12 _raylib_patch_hash)
    FetchContent_Declare(
        raylib
        GIT_REPOSITORY https://github.com/raysan5/raylib.git
        GIT_TAG 6.2
        GIT_SHALLOW TRUE
        PATCH_COMMAND "${CMAKE_COMMAND}" "-DLOOM_PATCH_HASH=${_raylib_patch_hash}" -P "${_raylib_patch}"
    )
    FetchContent_MakeAvailable(raylib)

    # 2계층 raylib 플랫폼 셸(Framework/). 두 샘플 게임이 같이 쓴다
    add_library(game_framework STATIC
        Framework/App.cpp
        Framework/Storage.cpp
        Framework/AudioPlayer.cpp
        Framework/FrameSheet.cpp
        Framework/AtlasTexture.cpp
        Framework/GraphicsBaseline.cpp
        Framework/SceneShader.cpp
        Framework/PostFx.cpp
        Framework/GpuSync.cpp
        Framework/Crt.cpp
        Framework/DebugFont.cpp
        Framework/SpriteAnimDraw.cpp
    )
    target_link_libraries(game_framework PUBLIC game_framework_headers game_framework_data raylib PRIVATE loom_project_options)
    # 데스크톱 개발용 프레임워크 에셋 폴더(Framework/AssetDir.h 의 FrameworkAssetRoot)
    target_compile_definitions(game_framework PUBLIC LOOM_FRAMEWORK_ASSET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Framework/Assets")
    if(ANDROID)
        # raylib 은 native_app_glue 헤더 경로를 자기 디렉터리에만 건다(Framework/AndroidGlue.h)
        target_include_directories(game_framework PRIVATE "${ANDROID_NDK}/sources/android/native_app_glue")
    endif()

    # 웹 게임 대상의 공통 링크 설정. game_dir 아래의 각 폴더(ARGN)를 가상 파일 시스템 루트(/폴더)에, 프레임워크 공용 에셋
    # (Framework/Assets)을 /Framework 에 미리 싣는다
    function(loom_web_game target game_dir)
        set_target_properties(${target} PROPERTIES SUFFIX ".html")
        set(_preload "SHELL:--preload-file \"${CMAKE_CURRENT_SOURCE_DIR}/Framework/Assets@/Framework\"")
        set(_globs "${CMAKE_CURRENT_SOURCE_DIR}/Framework/Assets/*")
        foreach(_sub IN LISTS ARGN)
            list(APPEND _preload "SHELL:--preload-file \"${CMAKE_CURRENT_SOURCE_DIR}/${game_dir}/${_sub}@/${_sub}\"")
            list(APPEND _globs "${CMAKE_CURRENT_SOURCE_DIR}/${game_dir}/${_sub}/*")
        endforeach()
        # 링크 옵션은 같은 토큰이 겹치면 CMake 가 하나만 남기므로, 인자를 받는 플래그는 SHELL: 로 묶는다
        target_link_options(${target} PRIVATE
            "-sALLOW_MEMORY_GROWTH=1"
            # raylib 의 miniaudio 웹 오디오 콜백이 Module.HEAPF32 를 읽는다. 새 Emscripten 은 기본으로 내보내지 않는다
            "-sEXPORTED_RUNTIME_METHODS=HEAPF32"
            "-lidbfs.js"
            "SHELL:--shell-file \"${CMAKE_CURRENT_SOURCE_DIR}/Web/shell.html\""
            ${_preload}
        )
        file(GLOB_RECURSE _web_assets CONFIGURE_DEPENDS ${_globs})
        set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS
            "${CMAKE_CURRENT_SOURCE_DIR}/Web/shell.html"
            ${_web_assets})
    endfunction()

    # 샘플 게임 실행 파일 / 공유 라이브러리
    if(ANDROID)
        # Gradle 플레이버가 구성 폴더를 나누려고 넘기는 게임 이름(Android/app/build.gradle.kts). 대상은 플레이버의 targets 가 고른다
        if(DEFINED LOOM_ANDROID_GAME)
            message(STATUS "Android game flavor: ${LOOM_ANDROID_GAME}")
        endif()
        add_library(loom_topview SHARED Game/TopView/Main.cpp Game/TopView/Art.cpp Game/TopView/Audio.cpp Game/TopView/Renderer.cpp)
        target_link_libraries(loom_topview PRIVATE topview_sim game_framework loom_project_options)
        target_link_options(loom_topview PRIVATE "-Wl,-u,ANativeActivity_onCreate")
        loom_sources_exist(_ok Game/SideView/Main.cpp Game/SideView/Renderer.cpp Game/SideView/Art.cpp)
        if(_ok)
            add_library(loom_sideview SHARED Game/SideView/Main.cpp Game/SideView/Renderer.cpp Game/SideView/Art.cpp)
            target_link_libraries(loom_sideview PRIVATE sideview_sim game_framework loom_project_options)
            target_link_options(loom_sideview PRIVATE "-Wl,-u,ANativeActivity_onCreate")
        endif()
        loom_sources_exist(_ok Game/LoomZero/Main.cpp Game/LoomZero/Renderer.cpp Game/LoomZero/Art.cpp)
        if(_ok AND TARGET loomzero_sim)
            add_library(loom_loomzero SHARED Game/LoomZero/Main.cpp Game/LoomZero/Renderer.cpp Game/LoomZero/Art.cpp)
            target_link_libraries(loom_loomzero PRIVATE loomzero_sim game_framework loom_project_options)
            target_link_options(loom_loomzero PRIVATE "-Wl,-u,ANativeActivity_onCreate")
        endif()
        loom_sources_exist(_ok Game/Survivor/Main.cpp Game/Survivor/Renderer.cpp Game/Survivor/Art.cpp)
        if(_ok)
            add_library(loom_survivor SHARED Game/Survivor/Main.cpp Game/Survivor/Renderer.cpp Game/Survivor/Art.cpp)
            target_link_libraries(loom_survivor PRIVATE survivor_sim game_framework loom_project_options)
            target_link_options(loom_survivor PRIVATE "-Wl,-u,ANativeActivity_onCreate")
        endif()
    elseif(EMSCRIPTEN)
        add_executable(loom_topview Game/TopView/Main.cpp Game/TopView/Art.cpp Game/TopView/Audio.cpp Game/TopView/Renderer.cpp)
        target_link_libraries(loom_topview PRIVATE topview_sim game_framework loom_project_options)
        loom_web_game(loom_topview Game/TopView Scripts Rooms Data Assets)
        loom_sources_exist(_ok Game/SideView/Main.cpp Game/SideView/Renderer.cpp Game/SideView/Art.cpp)
        if(_ok)
            add_executable(loom_sideview Game/SideView/Main.cpp Game/SideView/Renderer.cpp Game/SideView/Art.cpp)
            target_link_libraries(loom_sideview PRIVATE sideview_sim game_framework loom_project_options)
            loom_web_game(loom_sideview Game/SideView Scripts Rooms Assets)
        endif()
        loom_sources_exist(_ok Game/LoomZero/Main.cpp Game/LoomZero/Renderer.cpp Game/LoomZero/Art.cpp)
        if(_ok AND TARGET loomzero_sim)
            add_executable(loom_loomzero Game/LoomZero/Main.cpp Game/LoomZero/Renderer.cpp Game/LoomZero/Art.cpp)
            target_link_libraries(loom_loomzero PRIVATE loomzero_sim game_framework loom_project_options)
            loom_web_game(loom_loomzero Game/LoomZero Scripts Rooms Assets Data)
        endif()
        loom_sources_exist(_ok Game/Survivor/Main.cpp Game/Survivor/Renderer.cpp Game/Survivor/Art.cpp)
        if(_ok)
            add_executable(loom_survivor Game/Survivor/Main.cpp Game/Survivor/Renderer.cpp Game/Survivor/Art.cpp)
            target_link_libraries(loom_survivor PRIVATE survivor_sim game_framework loom_project_options)
            loom_web_game(loom_survivor Game/Survivor Scripts Assets)
        endif()
        # 서바이버 적 층 비교 벤치의 웹어셈블리 판. node 로 돌린다. 벤치 스크립트를 바이너리에 넣어 /Bench 에서 읽는다
        loom_sources_exist(_ok Game/Survivor/BenchMain.cpp)
        if(_ok)
            add_executable(loom_survivor_bench Game/Survivor/BenchMain.cpp)
            target_link_libraries(loom_survivor_bench PRIVATE survivor_sim loom_project_options)
            target_compile_definitions(loom_survivor_bench PRIVATE LOOM_SURVIVOR_DIR="/")
            target_link_options(loom_survivor_bench PRIVATE
                "-sALLOW_MEMORY_GROWTH=1"
                "SHELL:--embed-file \"${CMAKE_CURRENT_SOURCE_DIR}/Game/Survivor/Bench@/Bench\"")
            file(GLOB _bench_scripts CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Game/Survivor/Bench/*")
            set_property(TARGET loom_survivor_bench APPEND PROPERTY LINK_DEPENDS ${_bench_scripts})
        endif()
    else()
        add_executable(loom_topview Game/TopView/Main.cpp Game/TopView/Art.cpp Game/TopView/Audio.cpp Game/TopView/Renderer.cpp)
        target_link_libraries(loom_topview PRIVATE topview_sim game_framework loom_project_options)

        # 화면 확인용 캡처 도구. 숨긴 창에서 장면을 돌려 프레임 시트 PNG 를 남긴다
        add_executable(loom_topview_capture Game/TopView/Capture.cpp Game/TopView/Art.cpp Game/TopView/Renderer.cpp)
        target_link_libraries(loom_topview_capture PRIVATE topview_sim game_framework loom_project_options)
        target_compile_definitions(loom_topview_capture PRIVATE LOOM_TOPVIEW_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Game/TopView")

        # 횡스크롤 샘플과 그 캡처 도구
        loom_sources_exist(_ok Game/SideView/Main.cpp Game/SideView/Capture.cpp Game/SideView/Renderer.cpp Game/SideView/Art.cpp)
        if(_ok)
            add_executable(loom_sideview Game/SideView/Main.cpp Game/SideView/Renderer.cpp Game/SideView/Art.cpp)
            target_link_libraries(loom_sideview PRIVATE sideview_sim game_framework loom_project_options)
            add_executable(loom_sideview_capture Game/SideView/Capture.cpp Game/SideView/Renderer.cpp Game/SideView/Art.cpp)
            target_link_libraries(loom_sideview_capture PRIVATE sideview_sim game_framework loom_project_options)
            target_compile_definitions(loom_sideview_capture PRIVATE LOOM_SIDEVIEW_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Game/SideView")
        endif()

        # LoomZero 와 그 캡처 도구
        loom_sources_exist(_ok Game/LoomZero/Main.cpp Game/LoomZero/Renderer.cpp Game/LoomZero/Art.cpp Game/LoomZero/Capture.cpp Game/LoomZero/CaptureScript.cpp)
        if(_ok AND TARGET loomzero_sim)
            add_executable(loom_loomzero Game/LoomZero/Main.cpp Game/LoomZero/Renderer.cpp Game/LoomZero/Art.cpp)
            target_link_libraries(loom_loomzero PRIVATE loomzero_sim game_framework loom_project_options)
            if(LOOM_DEV_TARGETS)
                add_executable(loom_loomzero_capture Game/LoomZero/Capture.cpp Game/LoomZero/CaptureScript.cpp Game/LoomZero/Renderer.cpp Game/LoomZero/Art.cpp)
                target_link_libraries(loom_loomzero_capture PRIVATE loomzero_sim game_framework loom_project_options)
                target_compile_definitions(loom_loomzero_capture PRIVATE LOOM_LOOMZERO_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Game/LoomZero")
                # 개발 API(연습 설정·워프·디버그 스폰)를 쓰므로 개발 구성에서만 빌드한다
                set_target_properties(loom_loomzero_capture PROPERTIES EXCLUDE_FROM_DEFAULT_BUILD_RELEASE ON EXCLUDE_FROM_DEFAULT_BUILD_MINSIZEREL ON)
            endif()
        endif()

        # 서바이버 샘플과 그 캡처 도구
        loom_sources_exist(_ok Game/Survivor/Main.cpp Game/Survivor/Capture.cpp Game/Survivor/Renderer.cpp Game/Survivor/Art.cpp)
        if(_ok)
            add_executable(loom_survivor Game/Survivor/Main.cpp Game/Survivor/Renderer.cpp Game/Survivor/Art.cpp)
            target_link_libraries(loom_survivor PRIVATE survivor_sim game_framework loom_project_options)
            add_executable(loom_survivor_capture Game/Survivor/Capture.cpp Game/Survivor/Renderer.cpp Game/Survivor/Art.cpp)
            target_link_libraries(loom_survivor_capture PRIVATE survivor_sim game_framework loom_project_options)
            target_compile_definitions(loom_survivor_capture PRIVATE LOOM_SURVIVOR_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Game/Survivor")
        endif()
        # 서바이버 적 층 비교 벤치. 창 없이 돌고 raylib 을 링크하지 않는다. 시간은 Release 로 잰다(bench.bat)
        loom_sources_exist(_ok Game/Survivor/BenchMain.cpp)
        if(_ok)
            add_executable(loom_survivor_bench Game/Survivor/BenchMain.cpp)
            target_link_libraries(loom_survivor_bench PRIVATE survivor_sim loom_project_options)
            target_compile_definitions(loom_survivor_bench PRIVATE LOOM_SURVIVOR_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Game/Survivor")
        endif()
        if(LOOM_ENABLE_DEBUG_UI)
            # 재현 빌드를 위해 커밋을 고정한다. 올릴 때는 SHA 를 바꾸고 디버그 UI 를 빌드해 본다
            FetchContent_Declare(
                imgui
                GIT_REPOSITORY https://github.com/ocornut/imgui.git
                GIT_TAG 9b0df6c9b64b125db21dc9276cb502eae8fd7302
            )
            FetchContent_MakeAvailable(imgui)

            FetchContent_Declare(
                rlimgui
                GIT_REPOSITORY https://github.com/raylib-extras/rlImGui.git
                GIT_TAG 5c17e70e98ae9f50ca94bdcad0e3b3536b46a203
            )
            FetchContent_MakeAvailable(rlimgui)

            add_library(rlimgui_lib STATIC
                ${imgui_SOURCE_DIR}/imgui.cpp
                ${imgui_SOURCE_DIR}/imgui_draw.cpp
                ${imgui_SOURCE_DIR}/imgui_tables.cpp
                ${imgui_SOURCE_DIR}/imgui_widgets.cpp
                ${rlimgui_SOURCE_DIR}/rlImGui.cpp
            )
            target_include_directories(rlimgui_lib PUBLIC ${imgui_SOURCE_DIR} ${rlimgui_SOURCE_DIR})
            target_link_libraries(rlimgui_lib PUBLIC raylib)

            # 2계층 디버그 패널(공통 Loom / Time 탭). 게임은 자기 탭을 더한다
            add_library(game_debug_ui STATIC Framework/DebugUi.cpp)
            target_link_libraries(game_debug_ui PUBLIC game_framework rlimgui_lib PRIVATE loom_project_options)
            target_compile_definitions(game_debug_ui PUBLIC LOOM_ENABLE_DEBUG_UI=1)

            # 출시 구성(Release·MinSizeRel)은 패널을 링크하지 않는다. 그러면 LOOM_ENABLE_DEBUG_UI 가 정의되지 않아 패널 코드와 ImGui 가 실행 파일에서 빠진다
            target_sources(loom_topview PRIVATE Game/TopView/DebugUi.cpp)
            target_link_libraries(loom_topview PRIVATE $<${LOOM_DEV_GENEX}:game_debug_ui>)
            # LoomZero 는 자기 탭(Practice·Player·Tuning)을 더한다
            if(TARGET loom_loomzero)
                target_sources(loom_loomzero PRIVATE Game/LoomZero/DebugUi.cpp)
            endif()
            # 횡스크롤·서바이버는 게임 탭 없이 공통 탭만 쓴다
            foreach(_game loom_sideview loom_loomzero loom_survivor)
                if(TARGET ${_game})
                    target_link_libraries(${_game} PRIVATE $<${LOOM_DEV_GENEX}:game_debug_ui>)
                endif()
            endforeach()
        endif()
    endif()

    # 게임 실행 파일의 개발용 에셋 폴더(Framework/AssetDir.h 의 GameAssetRoot). 데스크톱은 실행 파일 옆에 Scripts 폴더가 없으면
    # 이곳을 쓰고, 웹·안드로이드는 묶인 에셋을 읽어 이 값을 쓰지 않는다
    target_compile_definitions(loom_topview PRIVATE LOOM_TOPVIEW_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Game/TopView")
    if(TARGET loom_sideview)
        target_compile_definitions(loom_sideview PRIVATE LOOM_SIDEVIEW_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Game/SideView")
    endif()
    if(TARGET loom_loomzero)
        target_compile_definitions(loom_loomzero PRIVATE LOOM_LOOMZERO_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Game/LoomZero")
    endif()
    if(TARGET loom_survivor)
        target_compile_definitions(loom_survivor PRIVATE LOOM_SURVIVOR_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Game/Survivor")
    endif()
endif()

if(LOOM_BUILD_TESTS)
    # 테스트 실행 파일은 계층·게임마다 따로 둔다. 한 게임의 코드가 깨져 있어도 다른 쪽은 빌드·검증할 수 있다.
    # 모두 Tests/TestMain.cpp 의 main 을 쓰고, 묶음 파일(*Bundle.cpp)이 돌릴 테스트를 정한다
    enable_testing()
    loom_sources_exist(_ok Tests/TestMain.cpp Tests/CommonBundle.cpp Tests/GoldenTests.cpp Tests/CoreApiTests.cpp Tests/CoreRuntimeTests.cpp Tests/FrameworkTests.cpp Tests/FrameworkDataTests.cpp Tests/JsonTests.cpp Tests/SpriteAnimTests.cpp Tests/TileCollisionTests.cpp Tests/LspTests.cpp)
    if(_ok)
        add_executable(loom_tests_common Tests/TestMain.cpp Tests/CommonBundle.cpp Tests/GoldenTests.cpp
            Tests/CoreApiTests.cpp Tests/CoreRuntimeTests.cpp Tests/FrameworkTests.cpp Tests/FrameworkDataTests.cpp
            Tests/JsonTests.cpp Tests/SpriteAnimTests.cpp Tests/TileCollisionTests.cpp Tests/LspTests.cpp)
        target_link_libraries(loom_tests_common PRIVATE loom_core loom_debug loom_lsp game_framework_headers game_framework_data loom_project_options)
        target_compile_definitions(loom_tests_common PRIVATE LOOM_TESTS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Tests")
        add_test(NAME common COMMAND loom_tests_common)
    endif()

    loom_sources_exist(_ok Tests/TestMain.cpp Tests/TopViewBundle.cpp Tests/GameDungeonTests.cpp Tests/GameCombatTests.cpp Tests/GameProgressTests.cpp Tests/GameFeelTests.cpp Tests/GameShopTests.cpp)
    if(_ok)
        add_executable(loom_tests_topview Tests/TestMain.cpp Tests/TopViewBundle.cpp Tests/GameDungeonTests.cpp
            Tests/GameCombatTests.cpp Tests/GameProgressTests.cpp Tests/GameFeelTests.cpp Tests/GameShopTests.cpp)
        target_link_libraries(loom_tests_topview PRIVATE loom_debug topview_sim loom_project_options)
        target_compile_definitions(loom_tests_topview PRIVATE LOOM_TOPVIEW_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Game/TopView")
        add_test(NAME topview COMMAND loom_tests_topview)
    endif()

    loom_sources_exist(_ok Tests/TestMain.cpp Tests/SideviewBundle.cpp Tests/SideviewTests.cpp)
    if(_ok)
        add_executable(loom_tests_sideview Tests/TestMain.cpp Tests/SideviewBundle.cpp Tests/SideviewTests.cpp)
        target_link_libraries(loom_tests_sideview PRIVATE sideview_sim loom_project_options)
        target_compile_definitions(loom_tests_sideview PRIVATE LOOM_SIDEVIEW_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Game/SideView")
        add_test(NAME sideview COMMAND loom_tests_sideview)
    endif()

    loom_sources_exist(_ok Tests/TestMain.cpp Tests/LoomZeroBundle.cpp Tests/LoomZeroTests.cpp Tests/LoomZeroMoveTests.cpp Tests/LoomZeroShotTests.cpp Tests/LoomZeroDataTests.cpp Tests/LoomZeroSlashTests.cpp Tests/LoomZeroEnemyTests.cpp Tests/LoomZeroBossTests.cpp Tests/LoomZeroPracticeTests.cpp Tests/LoomZeroPresentationTests.cpp Tests/LoomZeroDodgeTests.cpp Tests/LoomZeroGimmickTests.cpp Tests/LoomZeroBreakTests.cpp Tests/LoomZeroMidBossTests.cpp Tests/LoomZeroVoltHunterTests.cpp Tests/LoomZeroChipTests.cpp Tests/LoomZeroCaptureTests.cpp Game/LoomZero/CaptureScript.cpp)
    if(_ok AND TARGET loomzero_sim AND LOOM_DEV_TARGETS)
        add_executable(loom_tests_loomzero Tests/TestMain.cpp Tests/LoomZeroBundle.cpp Tests/LoomZeroTests.cpp Tests/LoomZeroMoveTests.cpp Tests/LoomZeroShotTests.cpp Tests/LoomZeroDataTests.cpp Tests/LoomZeroSlashTests.cpp Tests/LoomZeroEnemyTests.cpp Tests/LoomZeroBossTests.cpp Tests/LoomZeroPracticeTests.cpp Tests/LoomZeroPresentationTests.cpp Tests/LoomZeroDodgeTests.cpp Tests/LoomZeroGimmickTests.cpp Tests/LoomZeroBreakTests.cpp Tests/LoomZeroMidBossTests.cpp Tests/LoomZeroVoltHunterTests.cpp Tests/LoomZeroChipTests.cpp Tests/LoomZeroCaptureTests.cpp Game/LoomZero/CaptureScript.cpp)
        target_link_libraries(loom_tests_loomzero PRIVATE loomzero_sim loom_project_options)
        target_compile_definitions(loom_tests_loomzero PRIVATE LOOM_LOOMZERO_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Game/LoomZero")
        # 개발 API 를 쓰므로 개발 구성에서만 빌드하고 돈다
        set_target_properties(loom_tests_loomzero PROPERTIES EXCLUDE_FROM_DEFAULT_BUILD_RELEASE ON EXCLUDE_FROM_DEFAULT_BUILD_MINSIZEREL ON)
        add_test(NAME loomzero COMMAND loom_tests_loomzero CONFIGURATIONS Debug RelWithDebInfo)
    endif()

    loom_sources_exist(_ok Tests/TestMain.cpp Tests/SurvivorBundle.cpp Tests/SurvivorTests.cpp)
    if(_ok)
        add_executable(loom_tests_survivor Tests/TestMain.cpp Tests/SurvivorBundle.cpp Tests/SurvivorTests.cpp)
        target_link_libraries(loom_tests_survivor PRIVATE survivor_sim loom_project_options)
        target_compile_definitions(loom_tests_survivor PRIVATE LOOM_SURVIVOR_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Game/Survivor")
        add_test(NAME survivor COMMAND loom_tests_survivor)
    endif()

    # 2계층 그리기 GPU 테스트. 숨긴 창으로 데스크톱 GL 컨텍스트를 만들므로 raylib 게임 대상이 있을 때만 둔다
    loom_sources_exist(_ok Tests/TestMain.cpp Tests/RenderBundle.cpp Tests/RenderTests.cpp)
    if(_ok AND TARGET game_framework)
        add_executable(loom_tests_render Tests/TestMain.cpp Tests/RenderBundle.cpp Tests/RenderTests.cpp)
        target_link_libraries(loom_tests_render PRIVATE game_framework loom_project_options)
        target_compile_definitions(loom_tests_render PRIVATE LOOM_TESTS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Tests")
        add_test(NAME render COMMAND loom_tests_render)
    endif()
endif()
