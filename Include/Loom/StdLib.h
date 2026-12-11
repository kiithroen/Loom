#pragma once

#include "Loom/Api.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "Loom/Host.h"

namespace loom {

// 어느 호스트에나 거는 표준 함수. TickRate·Seconds 는 컴파일러가 처리하는 언어 내장이라 여기 없다(Builtins.h)
//   Abs(x)  Min(a, b)  Max(a, b)  Clamp(x, lo, hi)  Sqrt(x)  Pow(b, e)  Sign(x)  → float
//   Floor(x)  Round(x)  Ceil(x)                                                   → int
//   Sin/Cos/Tan/Asin/Acos/Atan2  DegToRad/RadToDeg                                → float
//   Lerp/Clamp01/InverseLerp/SmoothStep/MoveTowards/Lerp2/Lerp3/LerpColor         → float/vec/color
//   RandomSeed(s)  Random()  RandomRange(a, b)  RandomInt(a, b)  RandomChance(p)  → 난수
//   AbsInt(x)  MinInt(a, b)  MaxInt(a, b)  ClampInt(x, lo, hi)                    → int
//   StrLen(s)  Find(s, sub)                                                       → int
//   Substr(s, start, len)  ToString(x)                                            → string
//   Contains(s, sub)  StartsWith(s, pre)  EndsWith(s, suf)                        → bool
//   BitAnd/BitOr/BitXor/BitNot/BitShl/BitShr(0..63 밖 0, BitShr 논리)  HasFlag/HasAnyFlag/SetFlag/ClearFlag/ToggleFlag → 비트·플래그
//   Rotate2(v, rad)  DeltaAngle([-pi,pi])/LerpAngle/MoveTowardsAngle  MoveTowards2/3  SignInt  Repeat/PingPong(<=0이면 0)  RandomWeighted(없으면 -1)
//
// 돌려주는 것은 난수의 상태다. 호스트에 붙어 있어 스케줄러를 새로 만들어도 이어지므로,
// 시뮬레이션을 처음부터 다시 돌릴 때(리셋·리플레이) Reset 으로 되돌려야 같은 수열이 다시 나온다
LOOM_API std::shared_ptr<class StandardRandom> AddStandardLibrary(Host& host);

// 결정적 난수(SplitMix64). 같은 상태에서 시작하면 늘 같은 수열이 나온다. 스크립트 표준 라이브러리와
// 게임 C++(던전 생성, 셔플, 스폰 위치)이 같이 쓴다. 난수 흐름마다 따로 하나씩 둔다
class LOOM_API StandardRandom {
public:
    StandardRandom() = default;
    explicit StandardRandom(uint64_t seed) : state_(seed) {}

    void Seed(uint64_t seed) { state_ = seed; }  // RandomSeed(s) 와 같다
    void Reset() { state_ = kInitialState; }     // 처음 상태로 되돌린다
    uint64_t Next();
    double NextDouble();  // [0, 1). 위 53비트
    float NextFloat();    // [0, 1). 위 24비트
    // [0, bound) 의 정수(Next() % bound). bound 가 1 이하면 수를 쓰지 않고 0 이다
    size_t NextIndex(size_t bound);

private:
    static constexpr uint64_t kInitialState = 0x9E3779B97F4A7C15ULL;
    uint64_t state_ = kInitialState;
};

// rng 로 items 를 피셔-예이츠 셔플한다. 뒤 칸 i 부터 [0, i] 의 한 칸(NextIndex(i + 1))과 바꾼다
template <class T>
void Shuffle(std::span<T> items, StandardRandom& rng) {
    for (size_t i = items.size(); i-- > 1;) {
        std::swap(items[i], items[rng.NextIndex(i + 1)]);
    }
}

// UTF-8 글의 코드 포인트(글자) 수. 이어지는 바이트(10xxxxxx)는 세지 않는다. 스크립트 StrLen 과 같은 규칙이다
LOOM_API int64_t CountCodePoints(std::string_view s);
// s 의 index 번째(0 부터) 코드 포인트가 시작하는 바이트 자리. index 가 0 이하면 0, 글자 수 이상이면 s.size() 다
LOOM_API size_t CodePointByteOffset(std::string_view s, int64_t index);

// C# 의 string.Format 처럼 "{0}" 자리에 args[0] 을 넣어 out 에 쓴다. "{{" 와 "}}" 는 중괄호 하나다.
// 값은 ToDisplayString 으로 찍는다(문자열은 따옴표 없이). 잘못된 포맷이면 오류 메시지를 돌려준다.
// 포맷한 글은 호스트 함수가 바로 쓴다(로그·대사 출력)
LOOM_API std::optional<std::string> FormatValues(std::string_view format, std::span<const Value> args,
                                        const StringPool& strings, std::string& out);
LOOM_API std::optional<std::string> ValidateFormatString(std::string_view format, size_t argCount);

}  // namespace loom
