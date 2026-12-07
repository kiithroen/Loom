# raylib 소스 패치. FetchContent 의 PATCH_COMMAND 로 raylib 소스 폴더에서 돈다(cmake -P, 작업 폴더 = 소스 폴더).
# 안드로이드를 GLES 3 으로 올리고(raylib 6.2 는 안드로이드 기본 그래픽 API 를 ES2 로 두고, GLESv2 만 링크하며, EGL 컨텍스트
# 버전을 2로 고정한다), 안드로이드 창 크기 변경(폴더블 접고 펴기, 멀티 윈도)을 따라가게 한다(raylib 은 처음 창 크기로 버퍼를
# 고정하고 크기 변경을 무시한다). 여러 번 돌아도 같은 결과다. 고칠 곳을 못 찾으면(raylib 을 올려 원문이 바뀌면) 구성을 멈춘다.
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

# 창 버퍼를 처음 창 크기로 고정하지 않고 늘 창 크기를 따르게 한다(setBuffersGeometry 의 0, 0). 처음 만들 때와 백그라운드에서
# 돌아와 표면을 다시 만들 때 둘 다다. 다시 만들 때 raylib 은 옛 크기를 넣으므로 그사이 접거나 펴면 그림이 늘어난다
loom_patch_file("${src}/src/platforms/rcore_android.c"
    "setBuffersGeometry\\(platform\\.app->window, 0, 0, displayFormat\\);[ \t]*// Loom"
    "ANativeWindow_setBuffersGeometry\\(platform\\.app->window, CORE\\.Window\\.render\\.width, CORE\\.Window\\.render\\.height, displayFormat\\);"
    "ANativeWindow_setBuffersGeometry(platform.app->window, 0, 0, displayFormat);  // Loom: 버퍼는 늘 창 크기다")
loom_patch_file("${src}/src/platforms/rcore_android.c"
    "setBuffersGeometry\\(app->window, 0, 0, displayFormat\\);[ \t]*// Loom"
    "ANativeWindow_setBuffersGeometry\\(app->window,[ \t\r\n]+CORE\\.Window\\.render\\.width \\+ CORE\\.Window\\.renderOffset\\.x,[ \t\r\n]+CORE\\.Window\\.render\\.height \\+ CORE\\.Window\\.renderOffset\\.y,[ \t\r\n]+displayFormat\\);"
    "ANativeWindow_setBuffersGeometry(app->window, 0, 0, displayFormat);  // Loom: 버퍼는 늘 창 크기다. 화면 크기는 LoomSyncWindowSize 가 맞춘다")

# 프레임마다 이벤트를 다 처리한 뒤 창 크기를 보고, 바뀌었으면 raylib 의 화면·렌더 크기와 뷰포트를 새 크기로 맞추고
# IsWindowResized 를 켠다. 터치 좌표 환산(화면/표시 크기 비)도 이 값을 쓴다. 게임은 InitWindow(0, 0) 이라 화면 = 창 크기다
set(_loom_sync_window_size [=[
// Loom 패치: 창 크기가 바뀌면(폴더블 접고 펴기, 멀티 윈도) 화면·렌더 크기와 뷰포트를 새 창 크기로 맞춘다.
// 창 버퍼가 늘 창 크기라서 화면 크기를 창 크기와 같게 두고 raylib 배율은 쓰지 않는다(InitWindow(0, 0) 일 때와 같다).
// PollInputEvents 끝에서 프레임마다 한 번 불러 IsWindowResized 를 다시 정한다
static void LoomSyncWindowSize(void)
{
    CORE.Window.resizedLastFrame = false;
    if (!CORE.Window.ready || (platform.app->window == NULL) || (platform.surface == EGL_NO_SURFACE)) return;

    int width = ANativeWindow_getWidth(platform.app->window);
    int height = ANativeWindow_getHeight(platform.app->window);
    if ((width <= 0) || (height <= 0)) return;
    if ((width == CORE.Window.display.width) && (height == CORE.Window.display.height)) return;

    TRACELOG(LOG_INFO, "DISPLAY: Window resized: %i x %i -> %i x %i", CORE.Window.display.width, CORE.Window.display.height, width, height);
    CORE.Window.display.width = width;
    CORE.Window.display.height = height;
    CORE.Window.screen.width = width;
    CORE.Window.screen.height = height;
    CORE.Window.renderOffset.x = 0;
    CORE.Window.renderOffset.y = 0;
    CORE.Window.screenScale = MatrixIdentity();
    CORE.Window.currentFbo.width = width;
    CORE.Window.currentFbo.height = height;
    SetupViewport(width, height);
    CORE.Window.resizedLastFrame = true;
}
]=])
loom_patch_file("${src}/src/platforms/rcore_android.c"
    "static void LoomSyncWindowSize\\(void\\)"
    "(\r?\n)(// Register all input events\r?\nvoid PollInputEvents\\(void\\)\r?\n\\{)"
    "\\1${_loom_sync_window_size}\\1\\2")
loom_patch_file("${src}/src/platforms/rcore_android.c"
    "LoomSyncWindowSize\\(\\);"
    "(\r?\n)(\\}\r?\n\r?\n//-+\r?\n// Module Internal Functions Definition)"
    "\\1    LoomSyncWindowSize();  // Loom: 창 크기가 바뀌었으면 따라간다\\1\\2")
