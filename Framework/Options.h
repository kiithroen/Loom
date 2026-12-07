#pragma once

#include <algorithm>
#include <charconv>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace framework {

// 저장 파일의 `키=값` 줄 모음. 읽은 순서를 지키고 모르는 키도 남겨, 다시 쓸 때 다른 쪽(게임·새 버전)이 넣은 키를 잃지 않는다.
// 같은 키가 여러 번 나오면 마지막 값이 이긴다. `=` 가 없거나 키가 빈 줄과 `#` 로 시작하는 줄은 버린다. 줄 끝 CR 은 지운다
class OptionsText {
public:
    static OptionsText Parse(std::string_view text) {
        OptionsText out;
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
            if (line.empty() || line.front() == '#' || eq == std::string_view::npos || eq == 0) {
                continue;
            }
            out.Set(line.substr(0, eq), line.substr(eq + 1));
        }
        return out;
    }

    // 키마다 `키=값\n` 한 줄. 순서는 처음 나온(넣은) 순서다
    std::string Serialize() const {
        std::string out;
        for (const auto& [key, value] : entries_) {
            out += key;
            out += '=';
            out += value;
            out += '\n';
        }
        return out;
    }

    std::optional<std::string_view> Get(std::string_view key) const {
        for (const auto& [k, v] : entries_) {
            if (k == key) {
                return std::string_view(v);
            }
        }
        return std::nullopt;
    }

    // 있는 키는 값만 바꾸고(자리는 그대로) 없는 키는 끝에 더한다. 값에 줄바꿈이 있으면 그 앞까지만 쓴다
    void Set(std::string_view key, std::string_view value) {
        if (key.empty() || key.front() == '#' || key.find_first_of("=\r\n") != std::string_view::npos) {
            return;
        }
        value = value.substr(0, value.find_first_of("\r\n"));
        for (auto& [k, v] : entries_) {
            if (k == key) {
                v.assign(value);
                return;
            }
        }
        entries_.emplace_back(std::string(key), std::string(value));
    }

    // "1"·"0" 만 읽는다. 키가 없거나 다른 값이면 fallback
    bool GetBool(std::string_view key, bool fallback) const {
        const std::optional<std::string_view> v = Get(key);
        if (v == "1") {
            return true;
        }
        if (v == "0") {
            return false;
        }
        return fallback;
    }

    // 십진 정수를 [lo, hi] 로 잘라 읽는다. 키가 없거나 정수가 아니면 fallback
    int GetInt(std::string_view key, int fallback, int lo, int hi) const {
        const int clampedFallback = std::clamp(fallback, lo, hi);
        const std::optional<std::string_view> v = Get(key);
        if (!v || v->empty()) {
            return clampedFallback;
        }
        int parsed = 0;
        const auto [ptr, ec] = std::from_chars(v->data(), v->data() + v->size(), parsed);
        if (ec != std::errc{} || ptr != v->data() + v->size()) {
            return clampedFallback;
        }
        return std::clamp(parsed, lo, hi);
    }

    void SetBool(std::string_view key, bool value) { Set(key, value ? "1" : "0"); }
    void SetInt(std::string_view key, int value) { Set(key, std::to_string(value)); }

    size_t Size() const { return entries_.size(); }

private:
    std::vector<std::pair<std::string, std::string>> entries_;
};

// 음량 단계 수. 음량은 0(소리 없음) ~ kVolumeSteps(최대) 정수다
inline constexpr int kVolumeSteps = 10;

// 플레이어가 바꾸고 앱을 다시 켜도 남는 공통 옵션. RunApp 이 저장 파일(kOptionsFile)에서 읽어 적용한다(Framework/App.h).
// bloom·crt 는 게임이 고른 화면 효과를 허락하는 스위치라 기본값이 켜짐이다. bloom 은 블룸을 켠 HDR 게임(AppConfig::postFx.bloom),
// crt 는 CRT 를 켠 LDR 게임(AppConfig::crt.enabled)에서만 뜻이 있다. fullscreen 은 데스크톱만 쓴다(테두리 없는 창).
// integerScaling 이면 캔버스를 화면에 정수 배로만 늘려 픽셀 크기가 고르고 남는 곳은 레터박스다. 끄면 화면비를 지킨 채 가득 늘린다
struct GameOptions {
    int volume = kVolumeSteps;
    bool muted = false;
    bool fullscreen = false;
    bool bloom = true;
    bool crt = true;
    bool integerScaling = true;

    bool operator==(const GameOptions&) const = default;
};

// 이 플랫폼과 게임에서 뜻이 있는 공통 옵션(SupportedOptions, Framework/App.h). 설정 화면이 보일 줄을 고를 때 쓴다
struct OptionsSupport {
    bool fullscreen = false;  // 데스크톱
    bool bloom = false;       // 블룸을 켠 HDR 게임(AppConfig::hdr·postFx.bloom)
    bool crt = false;         // CRT 를 켠 LDR 게임(AppConfig::crt.enabled)
};

// 공통 옵션의 저장 파일 이름(Framework/Storage.h). 키는 GameOptions 필드 이름과 같다
inline constexpr const char* kOptionsFile = "settings.txt";

// 파일에 없는 키와 읽을 수 없는 값은 defaults 를 쓴다. 음량은 [0, kVolumeSteps] 로 자른다
inline GameOptions ReadGameOptions(const OptionsText& text, const GameOptions& defaults = {}) {
    GameOptions o;
    o.volume = text.GetInt("volume", defaults.volume, 0, kVolumeSteps);
    o.muted = text.GetBool("muted", defaults.muted);
    o.fullscreen = text.GetBool("fullscreen", defaults.fullscreen);
    o.bloom = text.GetBool("bloom", defaults.bloom);
    o.crt = text.GetBool("crt", defaults.crt);
    o.integerScaling = text.GetBool("integerScaling", defaults.integerScaling);
    return o;
}

// 공통 키만 바꾸고 다른 키는 그대로 둔다
inline void WriteGameOptions(OptionsText& text, const GameOptions& options) {
    text.SetInt("volume", std::clamp(options.volume, 0, kVolumeSteps));
    text.SetBool("muted", options.muted);
    text.SetBool("fullscreen", options.fullscreen);
    text.SetBool("bloom", options.bloom);
    text.SetBool("crt", options.crt);
    text.SetBool("integerScaling", options.integerScaling);
}

// 마스터 볼륨(0 ~ 1). 음소거면 0 이다. 단계마다 들리는 크기가 고르게 늘도록 단계 비율의 제곱이다
inline float MasterVolumeGain(const GameOptions& options) {
    if (options.muted) {
        return 0.0f;
    }
    const float t = static_cast<float>(std::clamp(options.volume, 0, kVolumeSteps)) / static_cast<float>(kVolumeSteps);
    return t * t;
}

}  // namespace framework
