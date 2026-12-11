#include "Loom/StdLib.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <limits>
#include <memory>

namespace loom {
namespace {

// UTF-8 연속 바이트(10xxxxxx)가 아닌 시작 바이트인지 판별한다
bool IsUtf8Start(char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; }

}  // namespace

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

namespace {

constexpr double kPi = 3.14159265358979323846;

double DeltaAngleRad(double from, double to) {
    double d = std::fmod(to - from, 2.0 * kPi);
    if (d > kPi) {
        d -= 2.0 * kPi;
    } else if (d < -kPi) {
        d += 2.0 * kPi;
    }
    return d;
}

double RepeatVal(double t, double length) {
    if (length <= 0.0) {
        return 0.0;
    }
    double r = t - std::floor(t / length) * length;
    return r >= length ? 0.0 : r;
}

// "{}" / "{{}}" 이스케이프와 순차 인자 인덱스를 검사하며 포맷 문자열을 순회한다
template <typename OnChar, typename OnArg>
std::optional<std::string> ParseFormatString(std::string_view format, size_t argCount, OnChar&& onChar,
                                             OnArg&& onArg) {
    size_t i = 0;
    while (i < format.size()) {
        char c = format[i];
        if (c == '}') {
            if (i + 1 < format.size() && format[i + 1] == '}') {
                onChar('}');
                i += 2;
                continue;
            }
            return "포맷 문자열이 잘못되었다(여는 { 가 없는 } 가 있다)";
        }
        if (c != '{') {
            onChar(c);
            i++;
            continue;
        }
        if (i + 1 < format.size() && format[i + 1] == '{') {
            onChar('{');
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
        onArg(index);
        i = close + 1;
    }
    return std::nullopt;
}

}  // namespace

uint64_t StandardRandom::Next() {
    uint64_t z = (state_ += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

double StandardRandom::NextDouble() { return static_cast<double>(Next() >> 11) * 0x1.0p-53; }

float StandardRandom::NextFloat() { return static_cast<float>(Next() >> 40) * 0x1.0p-24f; }

size_t StandardRandom::NextIndex(size_t bound) { return bound <= 1 ? 0 : static_cast<size_t>(Next() % bound); }

std::shared_ptr<StandardRandom> AddStandardLibrary(Host& host) {
    host.Bind("Abs(x)", [](double x) { return std::abs(x); });
    host.Bind("Min(first, second)", [](double a, double b) { return std::min(a, b); });
    host.Bind("Max(first, second)", [](double a, double b) { return std::max(a, b); });
    host.Bind("Clamp(x, lo, hi)", [](double x, double lo, double hi) { return std::max(lo, std::min(x, hi)); });
    host.Bind("Sqrt(x)", [](double x) { return std::sqrt(x); });
    host.Bind("Floor(x)", [](double x) { return static_cast<int64_t>(std::floor(x)); });
    host.Bind("Round(x)", [](double x) { return static_cast<int64_t>(std::llround(x)); });
    host.Bind("Length(vector)", [](Vec2 v) -> double {
        return std::sqrt(static_cast<double>(v.x) * v.x + static_cast<double>(v.y) * v.y);
    });
    host.Bind("Distance(from, to)", [](Vec2 a, Vec2 b) -> double {
        double dx = static_cast<double>(b.x) - a.x;
        double dy = static_cast<double>(b.y) - a.y;
        return std::sqrt(dx * dx + dy * dy);
    });
    host.Bind("Normalize(vector)", [](Vec2 v) -> Vec2 {
        double len = std::sqrt(static_cast<double>(v.x) * v.x + static_cast<double>(v.y) * v.y);
        if (len <= 1e-6) {
            return {};
        }
        return {static_cast<float>(v.x / len), static_cast<float>(v.y / len)};
    });
    host.Bind("Dot(lhs, rhs)", [](Vec2 a, Vec2 b) -> double {
        return static_cast<double>(a.x) * b.x + static_cast<double>(a.y) * b.y;
    });
    host.Bind("AbsInt(x)", [](int64_t x) -> int64_t {
        return x == std::numeric_limits<int64_t>::min() ? std::numeric_limits<int64_t>::max() : (x < 0 ? -x : x);
    });
    host.Bind("MinInt(first, second)", [](int64_t a, int64_t b) -> int64_t { return std::min(a, b); });
    host.Bind("MaxInt(first, second)", [](int64_t a, int64_t b) -> int64_t { return std::max(a, b); });
    host.Bind("ClampInt(x, lo, hi)", [](int64_t x, int64_t lo, int64_t hi) -> int64_t {
        return std::max(lo, std::min(x, hi));
    });
    host.Bind("StrLen(text)", [](std::string_view s) -> int64_t { return CountCodePoints(s); });
    host.Bind("Substr(text, start, length)", [](std::string_view s, int64_t start, int64_t len) -> std::string {
        if (len <= 0) {
            return {};
        }
        int64_t clampedStart = std::max<int64_t>(0, start);
        // clampedStart + len 이 넘치지 않게 끝을 int64 최댓값에서 자른다(끝이 문자열보다 뒤면 문자열 끝이다)
        int64_t end = len > std::numeric_limits<int64_t>::max() - clampedStart ? std::numeric_limits<int64_t>::max()
                                                                                 : clampedStart + len;
        size_t beginByte = CodePointByteOffset(s, clampedStart);
        size_t endByte = CodePointByteOffset(s, end);
        return std::string(s.substr(beginByte, endByte - beginByte));
    });
    host.Bind("Find(text, needle)", [](std::string_view s, std::string_view needle) -> int64_t {
        if (needle.empty()) {
            return 0;
        }
        size_t pos = s.find(needle);
        if (pos == std::string_view::npos) {
            return -1;
        }
        return CountCodePoints(s.substr(0, pos));
    });
    host.Bind("Contains(text, needle)", [](std::string_view s, std::string_view needle) -> bool {
        return s.find(needle) != std::string_view::npos;
    });
    host.Bind("StartsWith(text, prefix)", [](std::string_view s, std::string_view prefix) -> bool {
        return s.starts_with(prefix);
    });
    host.Bind("EndsWith(text, suffix)", [](std::string_view s, std::string_view suffix) -> bool {
        return s.ends_with(suffix);
    });
    host.Add({"ToString(value)", {HostType::Any}, false, HostType::String,
              [](HostCall& call, std::string&) -> bool {
                  call.result = Value::String(call.strings.InternDynamic(ToDisplayString(call.args[0], call.strings)));
                  return true;
              }});

    host.Bind("Lerp(from, to, t)", [](double a, double b, double t) -> double { return a + (b - a) * t; });
    host.Bind("Length3(vector)", [](Vec3 v) -> double {
        return std::sqrt(static_cast<double>(v.x) * v.x + static_cast<double>(v.y) * v.y +
                         static_cast<double>(v.z) * v.z);
    });
    host.Bind("Distance3(from, to)", [](Vec3 a, Vec3 b) -> double {
        double dx = static_cast<double>(b.x) - a.x;
        double dy = static_cast<double>(b.y) - a.y;
        double dz = static_cast<double>(b.z) - a.z;
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    });
    host.Bind("Normalize3(vector)", [](Vec3 v) -> Vec3 {
        double len = std::sqrt(static_cast<double>(v.x) * v.x + static_cast<double>(v.y) * v.y +
                               static_cast<double>(v.z) * v.z);
        if (len <= 1e-6) {
            return {};
        }
        return {static_cast<float>(v.x / len), static_cast<float>(v.y / len), static_cast<float>(v.z / len)};
    });
    host.Bind("Dot3(lhs, rhs)", [](Vec3 a, Vec3 b) -> double {
        return static_cast<double>(a.x) * b.x + static_cast<double>(a.y) * b.y + static_cast<double>(a.z) * b.z;
    });
    host.Bind("Cross(lhs, rhs)", [](Vec3 a, Vec3 b) -> Vec3 {
        return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
    });
    host.Bind("Lerp3(from, to, t)", [](Vec3 a, Vec3 b, double t) -> Vec3 {
        float ft = static_cast<float>(t);
        return {a.x + (b.x - a.x) * ft, a.y + (b.y - a.y) * ft, a.z + (b.z - a.z) * ft};
    });
    host.Bind("Length4(vector)", [](Vec4 v) -> double {
        return std::sqrt(static_cast<double>(v.x) * v.x + static_cast<double>(v.y) * v.y +
                         static_cast<double>(v.z) * v.z + static_cast<double>(v.w) * v.w);
    });
    host.Bind("Dot4(lhs, rhs)", [](Vec4 a, Vec4 b) -> double {
        return static_cast<double>(a.x) * b.x + static_cast<double>(a.y) * b.y + static_cast<double>(a.z) * b.z +
               static_cast<double>(a.w) * b.w;
    });
    host.Bind("Normalize4(vector)", [](Vec4 v) -> Vec4 {
        double len = std::sqrt(static_cast<double>(v.x) * v.x + static_cast<double>(v.y) * v.y +
                               static_cast<double>(v.z) * v.z + static_cast<double>(v.w) * v.w);
        if (len <= 1e-6) {
            return {};
        }
        return {static_cast<float>(v.x / len), static_cast<float>(v.y / len), static_cast<float>(v.z / len),
                static_cast<float>(v.w / len)};
    });
    host.Bind("QuatIdentity", []() -> Quat { return {}; });
    host.Bind("QuatFromAxisAngle(axis, radians)", [](Vec3 axis, double radians) -> Quat {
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
    host.Bind("QuatNormalize(quat)", [](Quat q) -> Quat {
        double len = std::sqrt(static_cast<double>(q.x) * q.x + static_cast<double>(q.y) * q.y +
                               static_cast<double>(q.z) * q.z + static_cast<double>(q.w) * q.w);
        if (len <= 1e-6) {
            return {};
        }
        return {static_cast<float>(q.x / len), static_cast<float>(q.y / len), static_cast<float>(q.z / len),
                static_cast<float>(q.w / len)};
    });
    host.Bind("QuatConjugate(quat)", [](Quat q) -> Quat { return {-q.x, -q.y, -q.z, q.w}; });
    host.Bind("QuatSlerp(from, to, t)", [](Quat a, Quat b, double t) -> Quat {
        double dot = static_cast<double>(a.x) * b.x + static_cast<double>(a.y) * b.y +
                     static_cast<double>(a.z) * b.z + static_cast<double>(a.w) * b.w;
        if (dot < 0.0) {
            b = {-b.x, -b.y, -b.z, -b.w};
            dot = -dot;
        }
        if (dot > 0.9995) {
            // 거의 같은 방향이면 선형 보간 뒤 정규화한다
            double x = a.x + (b.x - a.x) * t;
            double y = a.y + (b.y - a.y) * t;
            double z = a.z + (b.z - a.z) * t;
            double w = a.w + (b.w - a.w) * t;
            double len = std::sqrt(x * x + y * y + z * z + w * w);
            if (len <= 1e-6) {
                return {};
            }
            return {static_cast<float>(x / len), static_cast<float>(y / len), static_cast<float>(z / len),
                    static_cast<float>(w / len)};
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
    host.Bind("LerpColor(from, to, t)", [](Color a, Color b, double t) -> Color {
        float ft = static_cast<float>(t);
        return {a.r + (b.r - a.r) * ft, a.g + (b.g - a.g) * ft, a.b + (b.b - a.b) * ft,
                a.a + (b.a - a.a) * ft};
    });

    host.Bind("Ceil(x)", [](double x) -> int64_t { return static_cast<int64_t>(std::ceil(x)); });
    host.Bind("Sign(x)", [](double x) -> double { return x > 0.0 ? 1.0 : (x < 0.0 ? -1.0 : 0.0); });
    host.Bind("Pow(base, exp)", [](double base, double exp) -> double { return std::pow(base, exp); });

    host.Bind("Sin(rad)", [](double rad) -> double { return std::sin(rad); });
    host.Bind("Cos(rad)", [](double rad) -> double { return std::cos(rad); });
    host.Bind("Tan(rad)", [](double rad) -> double { return std::tan(rad); });
    host.Bind("Asin(x)", [](double x) -> double { return std::asin(std::clamp(x, -1.0, 1.0)); });
    host.Bind("Acos(x)", [](double x) -> double { return std::acos(std::clamp(x, -1.0, 1.0)); });
    host.Bind("Atan2(y, x)", [](double y, double x) -> double { return std::atan2(y, x); });
    host.Bind("DegToRad(deg)", [](double deg) -> double { return deg * (kPi / 180.0); });
    host.Bind("RadToDeg(rad)", [](double rad) -> double { return rad * (180.0 / kPi); });

    host.Bind("Clamp01(x)", [](double x) -> double { return std::clamp(x, 0.0, 1.0); });
    host.Bind("InverseLerp(from, to, value)", [](double a, double b, double v) -> double {
        return a == b ? 0.0 : (v - a) / (b - a);
    });
    host.Bind("SmoothStep(edge0, edge1, x)", [](double edge0, double edge1, double x) -> double {
        if (edge0 == edge1) {
            return x < edge0 ? 0.0 : 1.0;
        }
        double t = std::clamp((x - edge0) / (edge1 - edge0), 0.0, 1.0);
        return t * t * (3.0 - 2.0 * t);
    });
    host.Bind("MoveTowards(current, target, maxDelta)", [](double current, double target, double maxDelta) -> double {
        if (maxDelta <= 0.0) {
            return current;
        }
        double diff = target - current;
        if (std::abs(diff) <= maxDelta) {
            return target;
        }
        return current + (diff > 0.0 ? maxDelta : -maxDelta);
    });
    host.Bind("Lerp2(from, to, t)", [](Vec2 a, Vec2 b, double t) -> Vec2 {
        float ft = static_cast<float>(t);
        return {a.x + (b.x - a.x) * ft, a.y + (b.y - a.y) * ft};
    });

    auto rng = std::make_shared<StandardRandom>();
    host.Bind("RandomSeed(seed)", [rng](int64_t seed) { rng->Seed(static_cast<uint64_t>(seed)); });
    host.Bind("Random", [rng]() -> double { return rng->NextDouble(); });
    host.Bind("RandomRange(min, max)", [rng](double min, double max) -> double {
        if (min > max) {
            std::swap(min, max);
        }
        return min + (max - min) * rng->NextDouble();
    });
    host.Bind("RandomInt(min, max)", [rng](int64_t min, int64_t max) -> int64_t {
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
    host.Bind("RandomChance(probability)", [rng](double p) -> bool {
        if (p <= 0.0) {
            return false;
        }
        if (p >= 1.0) {
            return true;
        }
        return rng->NextDouble() < p;
    });

    host.Bind("BitAnd(a, b)", [](int64_t a, int64_t b) -> int64_t {
        return static_cast<int64_t>(static_cast<uint64_t>(a) & static_cast<uint64_t>(b));
    });
    host.Bind("BitOr(a, b)", [](int64_t a, int64_t b) -> int64_t {
        return static_cast<int64_t>(static_cast<uint64_t>(a) | static_cast<uint64_t>(b));
    });
    host.Bind("BitXor(a, b)", [](int64_t a, int64_t b) -> int64_t {
        return static_cast<int64_t>(static_cast<uint64_t>(a) ^ static_cast<uint64_t>(b));
    });
    host.Bind("BitNot(a)", [](int64_t a) -> int64_t { return static_cast<int64_t>(~static_cast<uint64_t>(a)); });
    host.Bind("BitShl(a, shift)", [](int64_t a, int64_t shift) -> int64_t {
        if (shift < 0 || shift >= 64) {
            return 0;
        }
        return static_cast<int64_t>(static_cast<uint64_t>(a) << static_cast<uint64_t>(shift));
    });
    host.Bind("BitShr(a, shift)", [](int64_t a, int64_t shift) -> int64_t {
        if (shift < 0 || shift >= 64) {
            return 0;
        }
        return static_cast<int64_t>(static_cast<uint64_t>(a) >> static_cast<uint64_t>(shift));
    });
    host.Bind("HasFlag(flags, mask)", [](int64_t flags, int64_t mask) -> bool {
        return (static_cast<uint64_t>(flags) & static_cast<uint64_t>(mask)) == static_cast<uint64_t>(mask);
    });
    host.Bind("HasAnyFlag(flags, mask)", [](int64_t flags, int64_t mask) -> bool {
        return (static_cast<uint64_t>(flags) & static_cast<uint64_t>(mask)) != 0;
    });
    host.Bind("SetFlag(flags, mask)", [](int64_t flags, int64_t mask) -> int64_t {
        return static_cast<int64_t>(static_cast<uint64_t>(flags) | static_cast<uint64_t>(mask));
    });
    host.Bind("ClearFlag(flags, mask)", [](int64_t flags, int64_t mask) -> int64_t {
        return static_cast<int64_t>(static_cast<uint64_t>(flags) & ~static_cast<uint64_t>(mask));
    });
    host.Bind("ToggleFlag(flags, mask)", [](int64_t flags, int64_t mask) -> int64_t {
        return static_cast<int64_t>(static_cast<uint64_t>(flags) ^ static_cast<uint64_t>(mask));
    });

    host.Bind("Rotate2(vector, radians)", [](Vec2 v, double radians) -> Vec2 {
        double c = std::cos(radians);
        double s = std::sin(radians);
        return {static_cast<float>(v.x * c - v.y * s), static_cast<float>(v.x * s + v.y * c)};
    });
    host.Bind("DeltaAngle(from, to)", [](double from, double to) -> double { return DeltaAngleRad(from, to); });
    host.Bind("LerpAngle(from, to, t)",
              [](double from, double to, double t) -> double { return from + DeltaAngleRad(from, to) * t; });
    host.Bind("MoveTowardsAngle(current, target, maxDelta)", [](double current, double target, double maxDelta) -> double {
        if (maxDelta <= 0.0) {
            return current;
        }
        double d = DeltaAngleRad(current, target);
        if (std::abs(d) <= maxDelta) {
            return target;
        }
        return current + (d > 0.0 ? maxDelta : -maxDelta);
    });
    host.Bind("MoveTowards2(current, target, maxDelta)", [](Vec2 current, Vec2 target, double maxDelta) -> Vec2 {
        if (maxDelta <= 0.0) {
            return current;
        }
        double dx = static_cast<double>(target.x) - current.x;
        double dy = static_cast<double>(target.y) - current.y;
        double dist = std::sqrt(dx * dx + dy * dy);
        if (dist <= maxDelta || dist <= 1e-12) {
            return target;
        }
        double scale = maxDelta / dist;
        return {static_cast<float>(current.x + dx * scale), static_cast<float>(current.y + dy * scale)};
    });
    host.Bind("MoveTowards3(current, target, maxDelta)", [](Vec3 current, Vec3 target, double maxDelta) -> Vec3 {
        if (maxDelta <= 0.0) {
            return current;
        }
        double dx = static_cast<double>(target.x) - current.x;
        double dy = static_cast<double>(target.y) - current.y;
        double dz = static_cast<double>(target.z) - current.z;
        double dist = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (dist <= maxDelta || dist <= 1e-12) {
            return target;
        }
        double scale = maxDelta / dist;
        return {static_cast<float>(current.x + dx * scale), static_cast<float>(current.y + dy * scale),
                static_cast<float>(current.z + dz * scale)};
    });
    host.Bind("SignInt(x)", [](int64_t x) -> int64_t { return x > 0 ? 1 : (x < 0 ? -1 : 0); });
    host.Bind("Repeat(t, length)", [](double t, double length) -> double { return RepeatVal(t, length); });
    host.Bind("PingPong(t, length)", [](double t, double length) -> double {
        if (length <= 0.0) {
            return 0.0;
        }
        return length - std::abs(RepeatVal(t, length * 2.0) - length);
    });
    host.Add({"RandomWeighted(weights)", {HostType::Float}, true, HostType::Int,
              [rng](HostCall& call, std::string&) -> bool {
                  double total = 0.0;
                  int64_t lastPositive = -1;
                  for (size_t i = 0; i < call.args.size(); ++i) {
                      double w = call.args[i].number;
                      if (std::isfinite(w) && w > 0.0) {
                          total += w;
                          lastPositive = static_cast<int64_t>(i);
                      }
                  }
                  if (total <= 0.0) {
                      call.result = Value::Int(-1);
                      return true;
                  }
                  double pick = rng->NextDouble() * total;
                  double acc = 0.0;
                  for (size_t i = 0; i < call.args.size(); ++i) {
                      double w = call.args[i].number;
                      if (std::isfinite(w) && w > 0.0) {
                          acc += w;
                          if (pick < acc) {
                              call.result = Value::Int(static_cast<int64_t>(i));
                              return true;
                          }
                      }
                  }
                  call.result = Value::Int(lastPositive);
                  return true;
              }});
    return rng;
}

std::optional<std::string> FormatValues(std::string_view format, std::span<const Value> args,
                                        const StringPool& strings, std::string& out) {
    return ParseFormatString(
        format, args.size(), [&](char c) { out += c; },
        [&](size_t index) { out += ToDisplayString(args[index], strings); });
}

std::optional<std::string> ValidateFormatString(std::string_view format, size_t argCount) {
    return ParseFormatString(format, argCount, [](char) {}, [](size_t) {});
}

}  // namespace loom
