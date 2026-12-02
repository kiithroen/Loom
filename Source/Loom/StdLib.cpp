#include "Loom/StdLib.h"
#include "Loom/Operations.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <limits>
#include <memory>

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

constexpr double kPi = 3.14159265358979323846;

struct SplitMix64 {
    uint64_t state = 0x9E3779B97F4A7C15ULL;

    uint64_t Next() {
        uint64_t z = (state += 0x9E3779B97F4A7C15ULL);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31);
    }

    double NextDouble() {
        return static_cast<double>(Next() >> 11) * 0x1.0p-53;
    }
};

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
                  call.result = Value::String(call.strings.InternDynamic(ToDisplayString(call.args[0], call.strings)));
                  return std::nullopt;
              }});

    host.Bind("Lerp", [](double a, double b, double t) -> double { return a + (b - a) * t; });
    host.Bind("Length3", [](Vec3 v) -> double {
        return std::sqrt(static_cast<double>(v.x) * v.x + static_cast<double>(v.y) * v.y +
                         static_cast<double>(v.z) * v.z);
    });
    host.Bind("Distance3", [](Vec3 a, Vec3 b) -> double {
        double dx = static_cast<double>(b.x) - a.x;
        double dy = static_cast<double>(b.y) - a.y;
        double dz = static_cast<double>(b.z) - a.z;
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    });
    host.Bind("Normalize3", [](Vec3 v) -> Vec3 {
        double len = std::sqrt(static_cast<double>(v.x) * v.x + static_cast<double>(v.y) * v.y +
                               static_cast<double>(v.z) * v.z);
        if (len <= 1e-6) {
            return {};
        }
        return {static_cast<float>(v.x / len), static_cast<float>(v.y / len), static_cast<float>(v.z / len)};
    });
    host.Bind("Dot3", [](Vec3 a, Vec3 b) -> double {
        return static_cast<double>(a.x) * b.x + static_cast<double>(a.y) * b.y + static_cast<double>(a.z) * b.z;
    });
    host.Bind("Cross", [](Vec3 a, Vec3 b) -> Vec3 {
        return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
    });
    host.Bind("Lerp3", [](Vec3 a, Vec3 b, double t) -> Vec3 {
        float ft = static_cast<float>(t);
        return {a.x + (b.x - a.x) * ft, a.y + (b.y - a.y) * ft, a.z + (b.z - a.z) * ft};
    });
    host.Bind("Length4", [](Vec4 v) -> double {
        return std::sqrt(static_cast<double>(v.x) * v.x + static_cast<double>(v.y) * v.y +
                         static_cast<double>(v.z) * v.z + static_cast<double>(v.w) * v.w);
    });
    host.Bind("Dot4", [](Vec4 a, Vec4 b) -> double {
        return static_cast<double>(a.x) * b.x + static_cast<double>(a.y) * b.y + static_cast<double>(a.z) * b.z +
               static_cast<double>(a.w) * b.w;
    });
    host.Bind("Normalize4", [](Vec4 v) -> Vec4 {
        double len = std::sqrt(static_cast<double>(v.x) * v.x + static_cast<double>(v.y) * v.y +
                               static_cast<double>(v.z) * v.z + static_cast<double>(v.w) * v.w);
        if (len <= 1e-6) {
            return {};
        }
        return {static_cast<float>(v.x / len), static_cast<float>(v.y / len), static_cast<float>(v.z / len),
                static_cast<float>(v.w / len)};
    });
    host.Bind("QuatIdentity", []() -> Quat { return {}; });
    host.Bind("QuatFromAxisAngle", [](Vec3 axis, double radians) -> Quat {
        double len = std::sqrt(static_cast<double>(axis.x) * axis.x + static_cast<double>(axis.y) * axis.y +
                               static_cast<double>(axis.z) * axis.z);
        if (len <= 1e-6) {
            return {};
        }
        double half = radians * 0.5;
        double s = std::sin(half) / len;
        return {static_cast<float>(axis.x * s), static_cast<float>(axis.y * s), static_cast<float>(axis.z * s),
                static_cast<float>(std::cos(half))};
    });
    host.Bind("QuatFromEuler", [](double pitch, double yaw, double roll) -> Quat {
        double hp = pitch * 0.5;
        double hy = yaw * 0.5;
        double hr = roll * 0.5;
        Quat qPitch{static_cast<float>(std::sin(hp)), 0.0f, 0.0f, static_cast<float>(std::cos(hp))};
        Quat qYaw{0.0f, static_cast<float>(std::sin(hy)), 0.0f, static_cast<float>(std::cos(hy))};
        Quat qRoll{0.0f, 0.0f, static_cast<float>(std::sin(hr)), static_cast<float>(std::cos(hr))};
        return QuatMul(QuatMul(qYaw, qPitch), qRoll);
    });
    host.Bind("QuatNormalize", [](Quat q) -> Quat {
        double len = std::sqrt(static_cast<double>(q.x) * q.x + static_cast<double>(q.y) * q.y +
                               static_cast<double>(q.z) * q.z + static_cast<double>(q.w) * q.w);
        if (len <= 1e-6) {
            return {};
        }
        return {static_cast<float>(q.x / len), static_cast<float>(q.y / len), static_cast<float>(q.z / len),
                static_cast<float>(q.w / len)};
    });
    host.Bind("QuatConjugate", [](Quat q) -> Quat { return {-q.x, -q.y, -q.z, q.w}; });
    host.Bind("QuatSlerp", [](Quat a, Quat b, double t) -> Quat {
        double dot = static_cast<double>(a.x) * b.x + static_cast<double>(a.y) * b.y +
                     static_cast<double>(a.z) * b.z + static_cast<double>(a.w) * b.w;
        if (dot < 0.0) {
            b = {-b.x, -b.y, -b.z, -b.w};
            dot = -dot;
        }
        if (dot > 0.9995) {
            double len = std::sqrt(
                std::pow(a.x + (b.x - a.x) * t, 2) + std::pow(a.y + (b.y - a.y) * t, 2) +
                std::pow(a.z + (b.z - a.z) * t, 2) + std::pow(a.w + (b.w - a.w) * t, 2));
            if (len <= 1e-6) {
                return {};
            }
            return {static_cast<float>((a.x + (b.x - a.x) * t) / len),
                    static_cast<float>((a.y + (b.y - a.y) * t) / len),
                    static_cast<float>((a.z + (b.z - a.z) * t) / len),
                    static_cast<float>((a.w + (b.w - a.w) * t) / len)};
        }
        double theta0 = std::acos(std::clamp(dot, -1.0, 1.0));
        double theta = theta0 * t;
        double sinTheta = std::sin(theta);
        double sinTheta0 = std::sin(theta0);
        double s0 = std::cos(theta) - dot * sinTheta / sinTheta0;
        double s1 = sinTheta / sinTheta0;
        return {static_cast<float>(s0 * a.x + s1 * b.x), static_cast<float>(s0 * a.y + s1 * b.y),
                static_cast<float>(s0 * a.z + s1 * b.z), static_cast<float>(s0 * a.w + s1 * b.w)};
    });
    host.Bind("LerpColor", [](Color a, Color b, double t) -> Color {
        float ft = static_cast<float>(t);
        return {a.r + (b.r - a.r) * ft, a.g + (b.g - a.g) * ft, a.b + (b.b - a.b) * ft,
                a.a + (b.a - a.a) * ft};
    });

    host.Bind("Ceil", [](double x) -> int64_t { return static_cast<int64_t>(std::ceil(x)); });
    host.Bind("Sign", [](double x) -> double { return x > 0.0 ? 1.0 : (x < 0.0 ? -1.0 : 0.0); });
    host.Bind("Pow", [](double base, double exp) -> double { return std::pow(base, exp); });

    host.Bind("Sin", [](double rad) -> double { return std::sin(rad); });
    host.Bind("Cos", [](double rad) -> double { return std::cos(rad); });
    host.Bind("Tan", [](double rad) -> double { return std::tan(rad); });
    host.Bind("Asin", [](double x) -> double { return std::asin(std::clamp(x, -1.0, 1.0)); });
    host.Bind("Acos", [](double x) -> double { return std::acos(std::clamp(x, -1.0, 1.0)); });
    host.Bind("Atan2", [](double y, double x) -> double { return std::atan2(y, x); });
    host.Bind("DegToRad", [](double deg) -> double { return deg * (kPi / 180.0); });
    host.Bind("RadToDeg", [](double rad) -> double { return rad * (180.0 / kPi); });

    host.Bind("Clamp01", [](double x) -> double { return std::clamp(x, 0.0, 1.0); });
    host.Bind("InverseLerp", [](double a, double b, double v) -> double {
        return a == b ? 0.0 : (v - a) / (b - a);
    });
    host.Bind("SmoothStep", [](double edge0, double edge1, double x) -> double {
        if (edge0 == edge1) {
            return x < edge0 ? 0.0 : 1.0;
        }
        double t = std::clamp((x - edge0) / (edge1 - edge0), 0.0, 1.0);
        return t * t * (3.0 - 2.0 * t);
    });
    host.Bind("MoveTowards", [](double current, double target, double maxDelta) -> double {
        if (maxDelta <= 0.0) {
            return current;
        }
        double diff = target - current;
        if (std::abs(diff) <= maxDelta) {
            return target;
        }
        return current + (diff > 0.0 ? maxDelta : -maxDelta);
    });
    host.Bind("Lerp2", [](Vec2 a, Vec2 b, double t) -> Vec2 {
        float ft = static_cast<float>(t);
        return {a.x + (b.x - a.x) * ft, a.y + (b.y - a.y) * ft};
    });

    auto rng = std::make_shared<SplitMix64>();
    host.Bind("RandomSeed", [rng](int64_t seed) { rng->state = static_cast<uint64_t>(seed); });
    host.Bind("Random", [rng]() -> double { return rng->NextDouble(); });
    host.Bind("RandomRange", [rng](double min, double max) -> double {
        if (min > max) {
            std::swap(min, max);
        }
        return min + (max - min) * rng->NextDouble();
    });
    host.Bind("RandomInt", [rng](int64_t min, int64_t max) -> int64_t {
        if (min > max) {
            std::swap(min, max);
        }
        if (min == max) {
            return min;
        }
        uint64_t span = static_cast<uint64_t>(max) - static_cast<uint64_t>(min);
        if (span == std::numeric_limits<uint64_t>::max()) {
            return static_cast<int64_t>(rng->Next());
        }
        uint64_t bound = span + 1;
        uint64_t threshold = (0ULL - bound) % bound;
        uint64_t r = 0;
        do {
            r = rng->Next();
        } while (r < threshold);
        return static_cast<int64_t>(static_cast<uint64_t>(min) + (r % bound));
    });
    host.Bind("RandomChance", [rng](double p) -> bool {
        if (p <= 0.0) {
            return false;
        }
        if (p >= 1.0) {
            return true;
        }
        return rng->NextDouble() < p;
    });
}

std::optional<std::string> FormatValues(std::string_view format, std::span<const Value> args,
                                        const StringPool& strings, std::string& out) {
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
        out += ToDisplayString(args[index], strings);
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
