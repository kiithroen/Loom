#pragma once

#include <filesystem>
#include <system_error>

#include "raylib.h"

namespace game {

// 데스크톱 빌드의 게임 에셋 폴더(Scripts·Rooms·Data·Assets 를 담는다). 실행 파일 옆에 Scripts 폴더가 있으면(배포 묶음)
// 그곳을 쓰고, 없으면 빌드 때 박은 개발용 소스 트리(LOOM_GAME_DIR)로 돌아간다
inline std::filesystem::path DesktopGameDir() {
    std::error_code ec;
    const std::filesystem::path exeDir(GetApplicationDirectory());
    if (std::filesystem::is_directory(exeDir / "Scripts", ec)) {
        return exeDir;
    }
    return std::filesystem::path(LOOM_GAME_DIR);
}

}  // namespace game
