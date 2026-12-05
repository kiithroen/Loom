// 메타 진행 저장 파일의 읽기·쓰기. 파일 입출력은 창 루프(Main.cpp)가 Framework/Storage.h 로 하고, 여기는 내용만 다룬다

#include "MetaProgress.h"

#include <algorithm>
#include <charconv>
#include <limits>

namespace game {

namespace {

constexpr std::string_view kVersionLine = "version=1";

}  // namespace

bool MetaProgress::HasUnlocked(std::string_view id) const {
    return std::find(unlocked.begin(), unlocked.end(), id) != unlocked.end();
}

MetaProgress ParseMetaProgress(std::string_view text) {
    MetaProgress progress;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        std::string_view line = text.substr(pos, end - pos);
        pos = end + 1;
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        const size_t eq = line.find('=');
        if (eq == std::string_view::npos) {
            continue;
        }
        const std::string_view key = line.substr(0, eq);
        const std::string_view value = line.substr(eq + 1);
        if (key == "shards") {
            long long parsed = 0;
            const auto [ptr, ec] = std::from_chars(value.data(), value.data() + value.size(), parsed);
            if (ec == std::errc() && ptr == value.data() + value.size()) {
                progress.shards = static_cast<int>(std::clamp<long long>(parsed, 0, std::numeric_limits<int>::max()));
            }
        } else if (key == "unlock") {
            if (!value.empty() && !progress.HasUnlocked(value)) {
                progress.unlocked.emplace_back(value);
            }
        }
    }
    return progress;
}

std::string SerializeMetaProgress(const MetaProgress& progress) {
    std::string out(kVersionLine);
    out += "\nshards=" + std::to_string(std::max(0, progress.shards)) + "\n";
    for (const std::string& id : progress.unlocked) {
        out += "unlock=" + id + "\n";
    }
    return out;
}

}  // namespace game
