#include "Loom/RuntimeTools.h"

#include <algorithm>
#include <cstdio>
#include <format>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string_view>
#include <system_error>
#include <utility>

namespace loom {

TraceHooks TraceRecorder::Hooks() {
    TraceHooks hooks;
    hooks.onTransition = [this](int64_t tick, int inst, std::string_view script, std::string_view from,
                                std::string_view to) {
        Push(std::format("[{}] #{} {}: {} -> {}", tick, inst, script, from, to));
    };
    hooks.onEvent = [this](int64_t tick, int inst, std::string_view event, bool handled) {
        Push(std::format("[{}] #{} on {} ({})", tick, inst, event, handled ? "ok" : "ign"));
    };
    hooks.onEmit = [this](int64_t tick, int inst, std::string_view signal) {
        Push(std::format("[{}] #{} emit {}", tick, inst, signal));
    };
    return hooks;
}

void TraceRecorder::Push(std::string line) {
    lines_.push_back(std::move(line));
    if (lines_.size() > capacity_) {
        lines_.erase(lines_.begin(), lines_.begin() + static_cast<std::ptrdiff_t>(lines_.size() - capacity_));
    }
}

std::string DescribeTrackWait(const TrackSnapshot& snapshot) {
    switch (snapshot.state) {
        case TrackState::Waiting:
            return std::format("{}t", snapshot.remainingWaitTicks);
        case TrackState::HostWaiting:
            return std::string(snapshot.waitHost);
        case TrackState::SignalWaiting:
            return snapshot.waitSignal.empty() ? std::string() : std::format("sig:{}", snapshot.waitSignal);
        default:
            return {};
    }
}

std::string FormatRuntimeError(const Diagnostic& d) {
    // 끝나지 않는 재귀(호출 깊이 제한)에서도 로그가 몇 줄로 끝나게 맨 위·맨 아래만 남긴다
    constexpr size_t kHead = 5;
    constexpr size_t kTail = 5;
    std::string out = FormatDiagnostic(d);
    auto frame = [&](const StackFrame& f) {
        out += f.file.empty() ? std::format("\n  {} {}:{}", f.function, f.line, f.column)
                              : std::format("\n  {} {}:{}:{}", f.function, f.file, f.line, f.column);
    };
    if (d.stack.size() <= kHead + kTail + 1) {
        for (const StackFrame& f : d.stack) {
            frame(f);
        }
    } else {
        for (size_t k = 0; k < kHead; ++k) {
            frame(d.stack[k]);
        }
        out += std::format("\n  ... {}단 생략", d.stack.size() - kHead - kTail);
        for (size_t k = d.stack.size() - kTail; k < d.stack.size(); ++k) {
            frame(d.stack[k]);
        }
    }
    if (!d.where.empty()) {
        out += "\n  " + d.where;
    }
    return out;
}

bool ReadFolderFiles(const std::filesystem::path& dir, std::string_view ext, std::string_view noun,
                     std::vector<FolderFile>& out, std::string& error) {
    std::vector<FolderEntry> paths;
    if (!ListFolderFiles(dir, ext, noun, paths, error)) {
        return false;
    }
    if (paths.empty()) {
        error = std::format("{} 파일이 없다: {}", noun, dir.string());
        return false;
    }
    std::vector<FolderFile> files;
    files.reserve(paths.size());
    for (const auto& [path, name] : paths) {
        std::ifstream in(path, std::ios::binary);
        if (!in) {
            error = std::format("{} 파일을 열 수 없다: {}", noun, path.string());
            return false;
        }
        std::ostringstream ss;
        ss << in.rdbuf();
        if (in.bad()) {
            error = std::format("{} 파일을 읽을 수 없다: {}", noun, path.string());
            return false;
        }
        files.push_back({name, ss.str()});
    }
    out = std::move(files);
    return true;
}

std::optional<std::filesystem::path> FindDumpHostArg(int argc, char** argv) {
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::string_view(argv[i]) == "--dump-host") {
            return std::filesystem::path(argv[i + 1]);
        }
    }
    return std::nullopt;
}

bool WriteHostManifest(const Host& host, const std::filesystem::path& path, std::string& error, int tickRate) {
    // 등록 파일은 매니페스트 폴더 기준 상대 경로로 적는다(커밋한 매니페스트가 기계마다 달라지지 않게)
    std::error_code ec;
    std::filesystem::path absolute = std::filesystem::absolute(path, ec);
    const std::u8string base = (ec ? path : absolute).parent_path().generic_u8string();
    const std::string json =
        host.ExportManifestJson(tickRate, std::string_view(reinterpret_cast<const char*>(base.data()), base.size()));
    // 줄바꿈(CRLF·LF)만 다른 같은 내용이면 쓰지 않는다. 체크아웃이 바꾼 줄바꿈을 빌드가 되돌려 작업 트리가 바뀐 것으로 보이지 않게 한다
    if (std::ifstream in(path, std::ios::binary); in) {
        std::string existing((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        std::erase(existing, '\r');
        if (existing == json) {
            return true;
        }
    }
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        error = "호스트 매니페스트 파일을 열 수 없다: " + path.string();
        return false;
    }
    out.write(json.data(), static_cast<std::streamsize>(json.size()));
    out.close();
    if (!out) {
        error = "호스트 매니페스트 파일을 쓸 수 없다: " + path.string();
        return false;
    }
    return true;
}

int DumpHostManifest(const Host& host, const std::filesystem::path& path, int tickRate) {
    std::string error;
    if (!WriteHostManifest(host, path, error, tickRate)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    return 0;
}

void SourceWatcher::Watch(std::vector<std::filesystem::path> dirs) {
    dirs_ = std::move(dirs);
    stamps_ = Scan(dirs_);
}

bool SourceWatcher::Poll() {
    std::vector<FileStamp> now = Scan(dirs_);
    if (now == stamps_) {
        return false;
    }
    stamps_ = std::move(now);
    return true;
}

std::vector<SourceWatcher::FileStamp> SourceWatcher::Scan(const std::vector<std::filesystem::path>& dirs) {
    std::vector<FileStamp> stamps;
    for (const std::filesystem::path& dir : dirs) {
        // 순회 중 오류(없는 디렉터리, 권한)는 예외 대신 ec 로 받고, 그때까지 본 파일만 쓴다
        std::error_code ec;
        std::filesystem::recursive_directory_iterator it(dir, ec);
        for (; !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
            std::error_code fileEc;
            if (it->is_directory(fileEc)) {
                const std::u8string name = it->path().filename().u8string();
                if (!name.empty() && name.front() == u8'.') {
                    it.disable_recursion_pending();
                }
                continue;
            }
            if (!it->is_regular_file(fileEc)) {
                continue;
            }
            FileStamp stamp;
            const std::u8string u8 = it->path().generic_u8string();
            stamp.path.assign(reinterpret_cast<const char*>(u8.data()), u8.size());
            stamp.size = it->file_size(fileEc);
            stamp.writeTime = static_cast<int64_t>(it->last_write_time(fileEc).time_since_epoch().count());
            stamps.push_back(std::move(stamp));
        }
    }
    std::sort(stamps.begin(), stamps.end(),
              [](const FileStamp& a, const FileStamp& b) { return a.path < b.path; });
    return stamps;
}

}  // namespace loom
