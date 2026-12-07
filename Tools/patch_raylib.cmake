# raylib 소스 패치. FetchContent 의 PATCH_COMMAND 로 raylib 소스 폴더에서 돈다(cmake -P, 작업 폴더 = 소스 폴더).
# 안드로이드를 GLES 3 으로 올린다(raylib 6.2 는 안드로이드 기본 그래픽 API 를 ES2 로 두고, GLESv2 만 링크하며, EGL 컨텍스트
# 버전을 2로 고정한다). 여러 번 돌아도 같은 결과다. 고칠 곳을 못 찾으면(raylib 을 올려 원문이 바뀌면) 구성을 멈춘다.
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

# 안드로이드 기본 그래픽 API 를 GLES 3 으로 두고 GLESv3 을 링크한다(libGLESv3 은 GLES 2 함수도 낸다).
# 기본값을 바꾸지 않으면 OPENGL_VERSION "ES 3.0" 이 ES2 기본값을 덮어쓴다는 경고가 난다
loom_patch_file("${src}/cmake/LibraryConfigurations.cmake"
    "\"PLATFORM_ANDROID\"\\)\r?\n[ \t]*set\\(GRAPHICS \"GRAPHICS_API_OPENGL_ES3\"\\)"
    "(\"PLATFORM_ANDROID\"\\)\r?\n[ \t]*set\\(GRAPHICS \")GRAPHICS_API_OPENGL_ES2\"\\)"
    "\\1GRAPHICS_API_OPENGL_ES3\")")
loom_patch_file("${src}/cmake/LibraryConfigurations.cmake"
    "EGL GLESv3 OpenSLES"
    "EGL GLESv2 OpenSLES"
    "EGL GLESv3 OpenSLES")

# EGL 컨텍스트 버전을 그래픽 API 에 맞춘다. 프레임버퍼 설정(EGL_OPENGL_ES3_BIT)은 원래 rlGetVersion 을 따른다
loom_patch_file("${src}/src/platforms/rcore_android.c"
    "EGL_CONTEXT_CLIENT_VERSION, \\(rlGetVersion"
    "EGL_CONTEXT_CLIENT_VERSION, 2,"
    "EGL_CONTEXT_CLIENT_VERSION, (rlGetVersion() == RL_OPENGL_ES_30)? 3 : 2,")
