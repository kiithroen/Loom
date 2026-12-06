#include "Framework/Storage.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>

#ifdef __ANDROID__
#include "Framework/AndroidGlue.h"
#endif

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>

// 저장 폴더를 IDBFS 로 마운트하고 IndexedDB 의 저장 파일을 비동기로 불러온다. 끝나면 Module.loomSave.ready 가 true 다.
// IndexedDB 데이터베이스 이름이 마운트 경로라서, 같은 출처(origin)의 다른 게임과 겹치지 않게 경로에 storageId 를 쓴다
EM_JS_DEPS(loom_storage, "$FS,$IDBFS,$UTF8ToString");
EM_JS(void, loom_storage_mount, (const char* dirPtr), {
    var dir = UTF8ToString(dirPtr);
    var save = { ready: false, mounted: false, busy: false, again: false };
    Module.loomSave = save;
    try {
        FS.mkdirTree(dir);
        FS.mount(IDBFS, {}, dir);
        save.mounted = true;
    } catch (e) {
        console.warn('저장 폴더를 IndexedDB 에 마운트하지 못했다. 이번 세션 동안만 저장한다', e);
        save.ready = true;
        return;
    }
    save.busy = true;
    FS.syncfs(true, function (err) {
        if (err) console.warn('IndexedDB 에서 저장 파일을 불러오지 못했다', err);
        save.ready = true;
        save.busy = false;
        if (save.again) {
            save.again = false;
            loom_storage_persist();
        }
    });
});

EM_JS(int, loom_storage_ready, (), { return Module.loomSave && Module.loomSave.ready ? 1 : 0; });

// 메모리 FS 의 저장 폴더를 IndexedDB 에 반영한다. syncfs 는 겹쳐 돌리면 안 되므로, 반영 중에 또 부르면 끝난 뒤 한 번 더 돈다
EM_JS(void, loom_storage_persist, (), {
    var save = Module.loomSave;
    if (!save || !save.mounted) return;
    if (save.busy) {
        save.again = true;
        return;
    }
    var run = function () {
        save.busy = true;
        FS.syncfs(false, function (err) {
            if (err) console.warn('저장 파일을 IndexedDB 에 쓰지 못했다', err);
            save.busy = false;
            if (save.again) {
                save.again = false;
                run();
            }
        });
    };
    run();
});
#endif

namespace framework {
namespace {

std::filesystem::path g_saveDir;

bool IsPlainFileName(std::string_view name) {
    if (name.empty() || name == "." || name == "..") {
        return false;
    }
    return name.find_first_of("/\\:") == std::string_view::npos;
}

std::filesystem::path PlatformSaveDir(const std::string& storageId) {
#if defined(__EMSCRIPTEN__)
    return std::filesystem::path("/") / storageId;
#elif defined(__ANDROID__)
    // 앱 전용 내부 저장소라 다른 앱과 겹치지 않으므로 storageId 폴더를 따로 두지 않는다. 앱을 지우면 함께 지워진다
    (void)storageId;
    android_app* app = GetAndroidApp();
    if (app == nullptr || app->activity == nullptr || app->activity->internalDataPath == nullptr) {
        return {};
    }
    return std::filesystem::path(app->activity->internalDataPath);
#elif defined(_WIN32)
    // 사용자 이름에 한글이 들어갈 수 있어 넓은 문자로 읽는다
    wchar_t* appData = nullptr;
    size_t len = 0;
    if (_wdupenv_s(&appData, &len, L"APPDATA") != 0 || appData == nullptr) {
        return {};
    }
    std::filesystem::path base(appData);
    std::free(appData);
    if (base.empty()) {
        return {};
    }
    return base / storageId;
#else
    const char* xdg = std::getenv("XDG_DATA_HOME");
    if (xdg != nullptr && *xdg != '\0') {
        return std::filesystem::path(xdg) / storageId;
    }
    const char* home = std::getenv("HOME");
    if (home == nullptr || *home == '\0') {
        return {};
    }
    return std::filesystem::path(home) / ".local" / "share" / storageId;
#endif
}

}  // namespace

void InitStorage(const std::string& storageId) {
    g_saveDir = IsPlainFileName(storageId) ? PlatformSaveDir(storageId) : std::filesystem::path();
#ifdef __EMSCRIPTEN__
    if (!g_saveDir.empty()) {
        loom_storage_mount(g_saveDir.string().c_str());
    }
#endif
}

bool IsStorageReady() {
#ifdef __EMSCRIPTEN__
    return g_saveDir.empty() || loom_storage_ready() != 0;
#else
    return true;
#endif
}

bool IsStorageAvailable() { return !g_saveDir.empty(); }

std::optional<std::string> ReadSaveFile(std::string_view name) {
    if (g_saveDir.empty() || !IsPlainFileName(name)) {
        return std::nullopt;
    }
    std::ifstream in(g_saveDir / std::string(name), std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (in.bad()) {
        return std::nullopt;
    }
    return bytes;
}

bool WriteSaveFile(std::string_view name, std::string_view bytes) {
    if (g_saveDir.empty() || !IsPlainFileName(name)) {
        return false;
    }
    std::error_code ec;
    std::filesystem::create_directories(g_saveDir, ec);
    if (ec) {
        return false;
    }
    const std::filesystem::path target = g_saveDir / std::string(name);
    std::filesystem::path temp = target;
    temp += ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) {
            return false;
        }
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        out.close();
        if (!out) {
            std::filesystem::remove(temp, ec);
            return false;
        }
    }
    std::filesystem::rename(temp, target, ec);
    if (ec) {
        std::error_code ignored;
        std::filesystem::remove(temp, ignored);
        return false;
    }
#ifdef __EMSCRIPTEN__
    loom_storage_persist();
#endif
    return true;
}

}  // namespace framework
