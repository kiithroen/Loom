#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "Loom/Host.h"

namespace loom {

// 어느 호스트에나 거는 표준 함수
//   Abs(x)  Min(a, b)  Max(a, b)  Clamp(x, lo, hi)  Sqrt(x)  Pow(b, e)  Sign(x)  → float
//   Floor(x)  Round(x)  Ceil(x)                                                   → int
//   Sin/Cos/Tan/Asin/Acos/Atan2  DegToRad/RadToDeg                                → float
//   Lerp/Clamp01/InverseLerp/SmoothStep/MoveTowards/Lerp2/Lerp3/LerpColor         → float/vec/color
//   RandomSeed(s)  Random()  RandomRange(a, b)  RandomInt(a, b)  RandomChance(p)  → 난수
//   AbsInt(x)  MinInt(a, b)  MaxInt(a, b)  ClampInt(x, lo, hi)                    → int
//   StrLen(s)  Find(s, sub)                                                       → int
//   Substr(s, start, len)  ToString(x)                                            → string
//   Contains(s, sub)  StartsWith(s, pre)  EndsWith(s, suf)                        → bool
void AddStandardLibrary(Host& host);

// C# 의 string.Format 처럼 "{0}" 자리에 args[0] 을 넣어 out 에 쓴다. "{{" 와 "}}" 는 중괄호 하나다.
// 값은 ToDisplayString 으로 찍는다(문자열은 따옴표 없이). 잘못된 포맷이면 오류 메시지를 돌려준다.
// VM 은 새 문자열을 만들지 않으므로, 포맷한 글은 호스트 함수가 바로 쓰고(로그·대사 출력) 스크립트에 돌려주지 않는다
std::optional<std::string> FormatValues(std::string_view format, std::span<const Value> args,
                                        const StringPool& strings, std::string& out);
std::optional<std::string> ValidateFormatString(std::string_view format, size_t argCount);

}  // namespace loom
