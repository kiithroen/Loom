#include "Loom/FolderList.h"

#include <algorithm>
#include <format>
#include <system_error>
#include <utility>

namespace loom {

namespace {

std::string Utf8Path(const std::u8string& u8) { return std::string(reinterpret_cast<const char*>(u8.data()), u8.size()); }

}  // namespace

bool ListFolderFiles(const std::filesystem::path& dir, std::string_view ext, std::string_view noun, std::vector<FolderEntry>& out,
                     std::string& error) {
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec) || !std::filesystem::is_directory(dir, ec)) {
        error = std::format("{} 디렉터리를 열 수 없다: {}", noun, Utf8Path(dir.generic_u8string()));
        return false;
    }
    // 순회·파일 검사 오류(권한, 끊긴 링크)를 예외 대신 error_code 로 받는다. 점으로 시작하는 하위 폴더는 들어가지 않는다
    std::vector<FolderEntry> paths;
    std::filesystem::recursive_directory_iterator it(dir, ec);
    for (; !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        std::error_code fileEc;
        if (it->is_directory(fileEc)) {
            if (Utf8Path(it->path().filename().u8string()).starts_with('.')) {
                it.disable_recursion_pending();
            }
            continue;
        }
        if (it->is_regular_file(fileEc) && it->path().extension() == ext) {
            paths.push_back({it->path(), Utf8Path(it->path().lexically_relative(dir).generic_u8string())});
        }
    }
    if (ec) {
        error = std::format("{} 디렉터리 순회 실패: {}", noun, Utf8Path(dir.generic_u8string()));
        return false;
    }
    // 결과 순서(컴파일 순서, 방 인덱스)가 결정적이도록 상대 경로 오름차순으로 정렬한다
    std::sort(paths.begin(), paths.end(), [](const FolderEntry& a, const FolderEntry& b) { return a.name < b.name; });
    out = std::move(paths);
    return true;
}

}  // namespace loom
