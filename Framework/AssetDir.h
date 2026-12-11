#pragma once

#include <algorithm>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "raylib.h"

namespace framework {

// 데스크톱 빌드의 게임 에셋 폴더. 실행 파일 옆에 Scripts 폴더가 있으면(배포 묶음) 그곳을 쓰고,
// 없으면 빌드 때 박은 개발용 소스 트리(devDir)로 돌아간다
inline std::filesystem::path DesktopAssetDir(const std::filesystem::path& devDir) {
    std::error_code ec;
    const std::filesystem::path exeDir(GetApplicationDirectory());
    if (std::filesystem::is_directory(exeDir / "Scripts", ec)) {
        return exeDir;
    }
    return devDir;
}

// 게임 에셋 폴더(Scripts·Assets 등을 담는 곳)의 뿌리. 데스크톱은 DesktopAssetDir(devDir), 웹은 --preload-file 이 에셋 폴더를 싣는
// 가상 파일 시스템 루트("/"), 안드로이드는 APK 에셋 뿌리(빈 경로)다. 웹·안드로이드는 devDir 을 쓰지 않는다
inline std::filesystem::path GameAssetRoot(const std::filesystem::path& devDir) {
#if defined(__ANDROID__)
    (void)devDir;
    return {};
#elif defined(__EMSCRIPTEN__)
    (void)devDir;
    return "/";
#else
    return DesktopAssetDir(devDir);
#endif
}

// 게임 에셋 폴더의 모드 하위 폴더(Mods/<모드>/<sub>, sub 는 "Scripts"·"Data" 등)들을 모드 폴더 이름(UTF-8 바이트) 오름차순으로 돌려준다.
// 이 순서로 기본 폴더 위에 얹으므로(ScriptRuntime::LoadDirectory 의 mods) 이름이 뒤인 모드가 같은 파일을 이긴다. 점으로 시작하는 폴더와
// sub 가 없는 모드는 건너뛴다. 모드는 데스크톱만 읽는다(웹·안드로이드는 에셋이 묶여 있어 빈 목록)
inline std::vector<std::filesystem::path> ModDirs(const std::filesystem::path& assetRoot, std::string_view sub) {
#if defined(__ANDROID__) || defined(__EMSCRIPTEN__)
    (void)assetRoot;
    (void)sub;
    return {};
#else
    std::vector<std::pair<std::string, std::filesystem::path>> found;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(assetRoot / "Mods", ec), end; !ec && it != end; it.increment(ec)) {
        const std::u8string u8 = it->path().filename().u8string();
        std::string name(u8.begin(), u8.end());
        std::error_code dirEc;
        const std::filesystem::path dir = it->path() / std::filesystem::path(std::u8string(sub.begin(), sub.end()));
        if (name.starts_with('.') || !std::filesystem::is_directory(dir, dirEc)) {
            continue;
        }
        found.emplace_back(std::move(name), dir);
    }
    std::sort(found.begin(), found.end());
    std::vector<std::filesystem::path> dirs;
    dirs.reserve(found.size());
    for (auto& [name, dir] : found) {
        dirs.push_back(std::move(dir));
    }
    return dirs;
#endif
}

// 프레임워크 공용 에셋 폴더(소스는 Framework/Assets, 디버그 글꼴 등)의 뿌리. 웹은 가상 파일 시스템의 /Framework, 안드로이드는
// APK 에셋의 Framework 폴더다. 데스크톱은 실행 파일 옆에 Framework 폴더가 있으면(배포 묶음) 그곳을, 없으면 빌드 때 박은
// 개발용 소스 폴더(game_framework 의 LOOM_FRAMEWORK_ASSET_DIR)를 쓴다
inline std::filesystem::path FrameworkAssetRoot() {
#if defined(__ANDROID__)
    return "Framework";
#elif defined(__EMSCRIPTEN__)
    return "/Framework";
#else
    std::error_code ec;
    const std::filesystem::path bundled = std::filesystem::path(GetApplicationDirectory()) / "Framework";
    if (std::filesystem::is_directory(bundled, ec)) {
        return bundled;
    }
    return LOOM_FRAMEWORK_ASSET_DIR;
#endif
}

}  // namespace framework
