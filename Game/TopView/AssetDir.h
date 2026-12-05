#pragma once

#include <filesystem>

#include "Framework/AssetDir.h"

namespace game {

// 탑다운 게임의 데스크톱 에셋 폴더(Scripts·Rooms·Data·Assets 를 담는다). 개발 빌드는 LOOM_TOPVIEW_DIR 소스 트리를 쓴다
inline std::filesystem::path DesktopGameDir() { return framework::DesktopAssetDir(LOOM_TOPVIEW_DIR); }

}  // namespace game
