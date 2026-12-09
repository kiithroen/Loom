// LoomZero 개발 변수 표. 연습 설정(PracticeSettings)을 이름으로 읽고 쓴다(설정 파일 dev.cfg, 명령줄 --set, 디버그 패널 Practice 탭).
// 개발 구성의 실행 파일·패널·테스트만 쓴다. raylib 을 쓰지 않는다
#pragma once

#ifdef LOOM_DEV
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "World.h"

namespace loomzero {

// 개발 변수 설정 파일 이름. 에셋 뿌리에 두는 개인 파일이라 저장소에 넣지 않는다
inline constexpr std::string_view kDevConfigFile = "dev.cfg";

enum class DevVarKind { Bool, Int, Float, Enum };

// 패널 묶음 이름(DevVar::group). 무적 토글 한 줄과 표적(Dummy) 설정이다
inline constexpr const char* kDevGroupToggles = "Toggles";
inline constexpr const char* kDevGroupDummy = "Dummy";

// PracticeSettings 필드 하나. kind 에 맞는 접근자만 채운다. 이름은 멤버 이름이자 설정 파일·--set·패널의 이름이다.
// min·max 는 Int·Float 의 허용 범위(SetDevVar 검사와 패널 범위)이고 Enum 은 0..enumCount-1 이다. group 은 패널 묶음 이름, help 는 패널 툴팁(영어)이다
struct DevVar {
    const char* name;
    const char* group;
    DevVarKind kind;
    bool PracticeSettings::* boolMember;
    int PracticeSettings::* intMember;
    float PracticeSettings::* floatMember;
    int (*getEnum)(const PracticeSettings&);
    void (*setEnum)(PracticeSettings&, int);
    const char* (*enumName)(int);  // 값 i 의 이름(호스트 enum 멤버 이름과 같다)
    int enumCount;
    double min;
    double max;
    float dragSpeed;  // 패널 드래그 폭
    const char* help;
};

// 표. PracticeSettings 의 필드를 빠짐없이 한 번씩 담고, 표 순서가 패널 순서다(같은 묶음끼리 이어 둔다)
std::span<const DevVar> DevVars();
// 이름의 표 항목. 없으면 nullptr
const DevVar* FindDevVar(std::string_view name);

// 이름의 변수를 value 로 정한다. Bool 은 true·false·1·0, Int 는 정수, Float 는 숫자, Enum 은 멤버 이름만 받는다.
// 모르는 이름, 형식 오류, 범위 밖 값, 모르는 enum 이름이면 error 에 까닭을 넣고 false 이며 settings 를 건드리지 않는다
bool SetDevVar(PracticeSettings& settings, std::string_view name, std::string_view value, std::string& error);
// 변수 값을 SetDevVar 가 다시 받는 표기로 적는다(Bool 은 true·false, Enum 은 멤버 이름)
std::string FormatDevVar(const PracticeSettings& settings, const DevVar& var);

// "이름 = 값" 한 마디를 SetDevVar 로 적용한다. 이름·값 앞뒤 공백은 무시하고, = 이 없으면 실패한다. 명령줄 --set 값과 설정 파일 한 줄이 쓴다
bool ApplyDevAssignment(std::string_view assignment, PracticeSettings& settings, std::string& error);

// 설정 파일 본문을 줄마다 읽어 적용한다. 줄은 "이름 = 값"(ApplyDevAssignment)이고 # 뒤는 주석이며 빈 줄과 맨 앞 UTF-8 BOM 은 무시한다.
// 잘못된 줄은 "N번째 줄: 까닭" 을 errors 에 더하고 건너뛰며 나머지 줄은 그대로 적용한다. 오류가 없으면 true 다
bool ApplyDevConfig(std::string_view text, PracticeSettings& settings, std::vector<std::string>& errors);

}  // namespace loomzero
#endif  // LOOM_DEV
