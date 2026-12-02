#include "Loom/StdLib.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>

namespace loom {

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
