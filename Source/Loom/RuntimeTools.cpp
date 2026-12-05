#include "Loom/RuntimeTools.h"

#include <algorithm>
#include <format>
#include <fstream>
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

std::optional<std::filesystem::path> FindDumpHostArg(int argc, char** argv) {
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::string_view(argv[i]) == "--dump-host") {
            return std::filesystem::path(argv[i + 1]);
        }
    }
    return std::nullopt;
}

bool WriteHostManifest(const Host& host, const std::filesystem::path& path, std::string& error) {
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        error = "호스트 매니페스트 파일을 열 수 없다: " + path.string();
        return false;
    }
    const std::string json = host.ExportManifestJson();
    out.write(json.data(), static_cast<std::streamsize>(json.size()));
    out.close();
    if (!out) {
        error = "호스트 매니페스트 파일을 쓸 수 없다: " + path.string();
        return false;
    }
    return true;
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
        std::filesystem::directory_iterator it(dir, ec);
        for (; !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
            std::error_code fileEc;
            if (!it->is_regular_file(fileEc)) {
                continue;
            }
            FileStamp stamp;
            stamp.path = it->path().generic_string();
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
