# raylib 소스 패치. FetchContent 의 PATCH_COMMAND 로 raylib 소스 폴더에서 돈다(cmake -P, 작업 폴더 = 소스 폴더).
# 안드로이드를 GLES 3 으로 올리고(raylib 5.5 는 EGL 컨텍스트 버전을 2로 고정하고 GLESv2 만 링크한다),
# 그래픽 컨텍스트를 못 만들면 InitWindow 가 돌아오게 한다(Framework/App.cpp 가 IsWindowReady 로 보고 안내한다).
# 여러 번 돌아도 같은 결과다. 고칠 곳을 못 찾으면(raylib 을 올려 원문이 바뀌면) 구성을 멈춘다.
# 체크아웃 줄 끝이 CRLF 일 수 있으므로 여러 줄에 걸친 곳은 정규식으로 찾는다.

# done_regex 가 맞으면 이미 고친 것이다. 아니면 old_regex 를 replacement 로 바꾸고, 바뀐 것이 없으면 멈춘다
function(loom_patch_file path done_regex old_regex replacement)
    file(READ "${path}" text)
    string(REGEX MATCH "${done_regex}" done "${text}")
    if(done)
        return()
    endif()
    string(REGEX REPLACE "${old_regex}" "${replacement}" patched "${text}")
    if(patched STREQUAL text)
        message(FATAL_ERROR "raylib patch: anchor not found in ${path}: ${old_regex}")
    endif()
    file(WRITE "${path}" "${patched}")
    message(STATUS "raylib patch: ${path}")
endfunction()

set(src "${CMAKE_CURRENT_SOURCE_DIR}")

# 안드로이드 기본 그래픽 API 를 GLES 3 으로 두고 GLESv3 을 링크한다(libGLESv3 은 GLES 2 함수도 낸다)
loom_patch_file("${src}/cmake/LibraryConfigurations.cmake"
    "\"PLATFORM_ANDROID\"\\)\r?\n[ \t]*set\\(GRAPHICS \"GRAPHICS_API_OPENGL_ES3\"\\)"
    "(\"PLATFORM_ANDROID\"\\)\r?\n[ \t]*set\\(GRAPHICS \")GRAPHICS_API_OPENGL_ES2\"\\)"
    "\\1GRAPHICS_API_OPENGL_ES3\")")
loom_patch_file("${src}/cmake/LibraryConfigurations.cmake"
    "EGL GLESv3 OpenSLES"
    "EGL GLESv2 OpenSLES"
    "EGL GLESv3 OpenSLES")

# raylib 5.5 InitWindow 는 InitPlatform 이 실패해도(데스크톱 GL 3.3, 웹 WebGL 2 컨텍스트를 못 만들면) GL 초기화로 넘어가
# 없는 컨텍스트를 건드려 죽는다. 실패하면 돌아오게 한다. 창 준비 플래그는 성공할 때만 서므로 IsWindowReady 가 false 다
loom_patch_file("${src}/src/rcore.c"
    "if \\(InitPlatform\\(\\) != 0\\)"
    "(\r?\n[ \t]*)InitPlatform\\(\\);"
    "\\1if (InitPlatform() != 0) { TRACELOG(LOG_WARNING, \"SYSTEM: Failed to initialize platform\"); return; }")

# raylib 5.5 의 GLES 3 경로는 확장 함수 glDrawBuffersEXT 를 부르는데 안드로이드 libGLESv3 에는 없어 링크가 깨진다.
# GLES 3.0 코어 함수 glDrawBuffers 로 바꾼다(인자와 GL_COLOR_ATTACHMENTn_EXT 값이 코어와 같다)
loom_patch_file("${src}/src/rlgl.h"
    "glDrawBuffers\\(count, buffers\\); // loom: GLES 3 core"
    "glDrawBuffersEXT\\(count, buffers\\);"
    "glDrawBuffers(count, buffers); // loom: GLES 3 core")

# EGL 컨텍스트 버전을 그래픽 API 에 맞춘다. 프레임버퍼 설정(EGL_OPENGL_ES3_BIT)은 원래 rlGetVersion 을 따른다
loom_patch_file("${src}/src/platforms/rcore_android.c"
    "EGL_CONTEXT_CLIENT_VERSION, \\(rlGetVersion"
    "EGL_CONTEXT_CLIENT_VERSION, 2,"
    "EGL_CONTEXT_CLIENT_VERSION, (rlGetVersion() == RL_OPENGL_ES_30)? 3 : 2,")
