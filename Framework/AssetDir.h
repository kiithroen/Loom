#pragma once

#include <filesystem>
#include <system_error>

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

}  // namespace framework
