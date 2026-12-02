#include "Loom/StdLib.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>

namespace loom {
namespace {

bool IsUtf8Start(char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; }

int64_t CountCodePoints(std::string_view s) {
    int64_t count = 0;
    for (char c : s) {
        if (IsUtf8Start(c)) {
            count++;
        }
    }
    return count;
}

size_t CodePointByteOffset(std::string_view s, int64_t index) {
    if (index <= 0) {
        return 0;
    }
    int64_t cp = 0;
    for (size_t i = 0; i < s.size(); i++) {
        if (IsUtf8Start(s[i])) {
            if (cp == index) {
                return i;
            }
            cp++;
        }
    }
    return s.size();
}

}  // namespace

void AddStandardLibrary(Host& host) {
    host.Bind("Abs", [](double x) { return std::abs(x); });
    host.Bind("Min", [](double a, double b) { return std::min(a, b); });
    host.Bind("Max", [](double a, double b) { return std::max(a, b); });
    host.Bind("Clamp", [](double x, double lo, double hi) { return std::max(lo, std::min(x, hi)); });
    host.Bind("Sqrt", [](double x) { return std::sqrt(x); });
    host.Bind("Floor", [](double x) { return static_cast<int64_t>(std::floor(x)); });
    host.Bind("Round", [](double x) { return static_cast<int64_t>(std::llround(x)); });
    host.Bind("Length", [](Vec2 v) -> double {
        return std::sqrt(static_cast<double>(v.x) * v.x + static_cast<double>(v.y) * v.y);
    });
    host.Bind("Distance", [](Vec2 a, Vec2 b) -> double {
        double dx = static_cast<double>(b.x) - a.x;
        double dy = static_cast<double>(b.y) - a.y;
        return std::sqrt(dx * dx + dy * dy);
    });
    host.Bind("Normalize", [](Vec2 v) -> Vec2 {
        double len = std::sqrt(static_cast<double>(v.x) * v.x + static_cast<double>(v.y) * v.y);
        if (len <= 1e-6) {
            return {};
        }
        return {static_cast<float>(v.x / len), static_cast<float>(v.y / len)};
    });
    host.Bind("Dot", [](Vec2 a, Vec2 b) -> double {
        return static_cast<double>(a.x) * b.x + static_cast<double>(a.y) * b.y;
    });
    host.Bind("AbsInt", [](int64_t x) -> int64_t {
        return x == std::numeric_limits<int64_t>::min() ? std::numeric_limits<int64_t>::max() : (x < 0 ? -x : x);
    });
    host.Bind("MinInt", [](int64_t a, int64_t b) -> int64_t { return std::min(a, b); });
    host.Bind("MaxInt", [](int64_t a, int64_t b) -> int64_t { return std::max(a, b); });
    host.Bind("ClampInt", [](int64_t x, int64_t lo, int64_t hi) -> int64_t {
        return std::max(lo, std::min(x, hi));
    });
    host.Bind("StrLen", [](std::string_view s) -> int64_t { return CountCodePoints(s); });
    host.Bind("Substr", [](std::string_view s, int64_t start, int64_t len) -> std::string {
        if (len <= 0) {
            return {};
        }
        int64_t clampedStart = std::max<int64_t>(0, start);
        size_t beginByte = CodePointByteOffset(s, clampedStart);
        size_t endByte = CodePointByteOffset(s, clampedStart + len);
        return std::string(s.substr(beginByte, endByte - beginByte));
    });
    host.Bind("Find", [](std::string_view s, std::string_view needle) -> int64_t {
        if (needle.empty()) {
            return 0;
        }
        size_t pos = s.find(needle);
        if (pos == std::string_view::npos) {
            return -1;
        }
        return CountCodePoints(s.substr(0, pos));
    });
    host.Bind("Contains", [](std::string_view s, std::string_view needle) -> bool {
        return s.find(needle) != std::string_view::npos;
    });
    host.Bind("StartsWith", [](std::string_view s, std::string_view prefix) -> bool {
        return s.starts_with(prefix);
    });
    host.Bind("EndsWith", [](std::string_view s, std::string_view suffix) -> bool {
        return s.ends_with(suffix);
    });
    host.Add({"ToString", {HostType::Any}, false, HostType::String,
              [](HostCall& call) -> std::optional<std::string> {
                  call.result = Value::String(call.strings.InternDynamic(ToDisplayString(call.args[0])));
                  return std::nullopt;
              }});
}

std::optional<std::string> FormatValues(std::string_view format, std::span<const Value> args, std::string& out) {
    size_t i = 0;
    while (i < format.size()) {
        char c = format[i];
        if (c == '}') {
            if (i + 1 < format.size() && format[i + 1] == '}') {
                out += '}';
                i += 2;
                continue;
            }
            return "포맷 문자열이 잘못되었다(여는 { 가 없는 } 가 있다)";
        }
        if (c != '{') {
            out += c;
            i++;
            continue;
        }
        if (i + 1 < format.size() && format[i + 1] == '{') {
            out += '{';
            i += 2;
            continue;
        }
        // {숫자}
        size_t close = format.find('}', i);
        if (close == std::string_view::npos) {
            return "포맷 문자열이 잘못되었다(닫는 } 가 없다)";
        }
        std::string_view digits = format.substr(i + 1, close - i - 1);
        if (digits.empty() || digits.size() > 3 || !std::all_of(digits.begin(), digits.end(), [](char d) {
                return d >= '0' && d <= '9';
            })) {
            return std::format("포맷 문자열이 잘못되었다({{{}}} 는 인자 번호가 아니다)", digits);
        }
        size_t index = 0;
        for (char d : digits) {
            index = index * 10 + static_cast<size_t>(d - '0');
        }
        if (index >= args.size()) {
            return std::format("포맷의 {{{}}} 에 넣을 인자가 없다(인자 {}개)", index, args.size());
        }
        out += ToDisplayString(args[index]);
        i = close + 1;
    }
    return std::nullopt;
}

std::optional<std::string> ValidateFormatString(std::string_view format, size_t argCount) {
    size_t i = 0;
    while (i < format.size()) {
        char c = format[i];
        if (c == '}') {
            if (i + 1 < format.size() && format[i + 1] == '}') {
                i += 2;
                continue;
            }
            return "포맷 문자열이 잘못되었다(여는 { 가 없는 } 가 있다)";
        }
        if (c != '{') {
            i++;
            continue;
        }
        if (i + 1 < format.size() && format[i + 1] == '{') {
            i += 2;
            continue;
        }
        size_t close = format.find('}', i);
        if (close == std::string_view::npos) {
            return "포맷 문자열이 잘못되었다(닫는 } 가 없다)";
        }
        std::string_view digits = format.substr(i + 1, close - i - 1);
        if (digits.empty() || digits.size() > 3 || !std::all_of(digits.begin(), digits.end(), [](char d) {
                return d >= '0' && d <= '9';
            })) {
            return std::format("포맷 문자열이 잘못되었다({{{}}} 는 인자 번호가 아니다)", digits);
        }
        size_t index = 0;
        for (char d : digits) {
            index = index * 10 + static_cast<size_t>(d - '0');
        }
        if (index >= argCount) {
            return std::format("포맷의 {{{}}} 에 넣을 인자가 없다(인자 {}개)", index, argCount);
        }
        i = close + 1;
    }
    return std::nullopt;
}

}  // namespace loom
