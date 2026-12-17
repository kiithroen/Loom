#include "Loom/FolderList.h"

#include <algorithm>
#include <format>
#include <set>
#include <system_error>
#include <utility>

namespace loom {

namespace {

std::string Utf8Path(const std::u8string& u8) { return std::string(reinterpret_cast<const char*>(u8.data()), u8.size()); }

// UTF-8 문자열에서 ASCII 영문 대문자('A'..'Z')만 소문자로 바꾼다(대소문자만 다른 경로 찾기)
std::string AsciiLowerPath(std::string_view text) {
    std::string out(text);
    for (char& ch : out) {
        if (ch >= 'A' && ch <= 'Z') {
            ch = static_cast<char>(ch - 'A' + 'a');
        }
    }
    return out;
}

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

std::vector<std::filesystem::path> ListModDirs(const std::filesystem::path& assetRoot, std::string_view sub) {
    std::vector<std::pair<std::string, std::filesystem::path>> found;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(assetRoot / "Mods", ec), end; !ec && it != end; it.increment(ec)) {
        std::string name = Utf8Path(it->path().filename().u8string());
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
}

std::vector<std::vector<ModOverlayIssue>> CheckModOverlay(std::span<const std::vector<std::string>> layers) {
    std::vector<std::vector<ModOverlayIssue>> out(layers.size());
    // 받아들인 앞선 층(기본과 오류 없는 모드)의 경로, 그리고 소문자 키마다 그 키의 경로 가운데 바이트 순서로 가장 앞선 것
    std::set<std::string, std::less<>> earlier;
    std::map<std::string, std::string, std::less<>> earlierByLower;
    auto accept = [&](const std::vector<std::string>& names) {
        for (const std::string& name : names) {
            earlier.insert(name);
            auto [it, inserted] = earlierByLower.try_emplace(AsciiLowerPath(name), name);
            if (!inserted && name < it->second) {
                it->second = name;
            }
        }
    };
    if (!layers.empty()) {
        accept(layers[0]);
    }
    for (size_t i = 1; i < layers.size(); i++) {
        std::vector<ModOverlayIssue>& issues = out[i];
        for (const std::string& name : layers[i]) {
            // 정확히 같은 경로는 바꾸기다(앞선 층에 대소문자 쌍이 함께 있어도 같은 경로를 바꾼다)
            if (earlier.contains(name)) {
                continue;
            }
            if (auto it = earlierByLower.find(AsciiLowerPath(name)); it != earlierByLower.end()) {
                issues.push_back({name, std::format("앞선 층의 파일과 대소문자만 다르다: {} (앞선 층: {})", name, it->second)});
            }
        }
        if (issues.empty()) {
            accept(layers[i]);
        }
    }
    return out;
}

std::string JoinModOverlayIssues(std::span<const ModOverlayIssue> issues) {
    std::string out;
    for (const ModOverlayIssue& issue : issues) {
        if (!out.empty()) {
            out += '\n';
        }
        out += issue.message;
    }
    return out;
}

}  // namespace loom
