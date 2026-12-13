#pragma once

#include <string_view>

namespace loom {

// 컴파일러가 직접 처리하는 언어 내장 이름(Docs/language.md). 스크립트 선언과 호스트 함수·enum 은 이 이름을 쓸 수 없다
//  - TickRate: 초당 틱 수 상수(int). CompileOptions::tickRate 이고, 초 리터럴(0.5s)을 틱으로 바꿀 때와 같은 값이다
//  - Seconds(ticks): 틱 수(int)를 초(float)로 바꾼다. ticks 를 실수로 바꿔 TickRate 로 나눈 값이다
inline constexpr std::string_view kTickRateName = "TickRate";
inline constexpr std::string_view kSecondsName = "Seconds";

// 호스트가 틱 레이트를 따로 주지 않을 때 쓰는 초당 틱 수(CompileOptions·ScriptRuntime·FixedLoop·호스트 매니페스트의 기본값)
inline constexpr int kDefaultTickRate = 60;

constexpr bool IsBuiltinName(std::string_view name) { return name == kTickRateName || name == kSecondsName; }

}  // namespace loom
