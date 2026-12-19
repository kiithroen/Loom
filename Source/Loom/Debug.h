#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <span>
#include <string>
#include <string_view>

#include "Loom/Compiler.h"
#include "Loom/Scheduler.h"
#include "Loom/Host.h"

namespace loom {

// 테스트용 가짜 월드. 수직선 위의 액터 하나가 틱마다 목표 쪽으로 한 칸 움직인다.
// 한 틱은 스크립트(스케줄러) 다음에 월드 순서다. 그래서 틱 0 에 WaitMoveTo(3) 하면 틱 3 에 도착해 이어 돈다
struct FakeWorld {
    int64_t position = 0;
    int64_t target = 0;
    int64_t steps = 0;  // 지금까지 지난 월드 틱 수
    Scheduler* scheduler = nullptr;  // 이벤트를 보낼 곳(Send). 돌리는 동안만 있다
    int scriptCount = 0;             // 모듈에 선언된 스크립트 수(SpawnScript 범위 확인)
    int pendingWaits = 0;            // 현재 HostWaiting 으로 살아 있는 waitUntil 수
    int cancelledWaits = 0;          // 끝나기 전에 onCancel 로 취소된 waitUntil 수
    std::deque<int64_t> answers;     // 가짜 플레이어가 고를 선택지 번호. 앞에서부터 쓴다(PlayerChooses 가 넣는다)

    void Step() {
        if (position < target) {
            position++;
        } else if (position > target) {
            position--;
        }
        steps++;
    }
};

// loom CLI 와 골든 테스트가 쓰는 호스트. 표준 함수(StdLib)에 테스트용 함수를 더한다.
//   print(any)               값을 "종류 값" 으로 한 줄 찍는다("int 7", "string \"hi\"")
//   Log(string, any...)      "{0}" 자리에 인자를 넣어 한 줄 찍는다
//   Assert(bool, string)     거짓이면 그 메시지로 런타임 오류를 낸다
//   Position → int           (속성) 가짜 월드의 액터 자리
//   Facing                   (enum) 수직선의 방향 Left(-1)·Stay(0)·Right(1). 아래 둘이 인자·반환에 enum 타입을 적은 호스트 함수다
//   Heading → Facing         (속성) 액터가 목표로 가는 방향. 도착했으면 Stay
//   Flip(Facing) → Facing    반대 방향
//   InstructionBudget → int  (속성) 스케줄러의 틱당 명령 예산
//   ObjectId → int           (속성) 부른 트랙의 스크립트 인스턴스 번호. 스크립트 밖이면 -1
//   Send(int, string, any...)  그 인스턴스에 이벤트를 보낸다(다음 틱 처음에 처리한다). 없는 이벤트·인자가 틀리면 런타임 오류
//   WaitMoveTo(int) → int    액터를 그 자리로 움직이고 도착할 때까지 트랙을 멈춘다. 걸린 틱 수를 돌려준다(이미 그 자리면 멈추지 않고 0)
//   WaitSay(string, string, any...)   "말하는 이: 대사" 를 한 줄 찍고(대사는 Log 처럼 포맷한다) 플레이어가 넘길 때까지 멈춘다.
//                            가짜 플레이어는 다음 틱에 넘긴다
//   WaitChoose(string...) → int   선택지를 찍고 플레이어가 고를 때까지 멈춘다. 고른 선택지의 인자 자리(0 부터)를 돌려준다.
//                            빈 문자열은 숨긴 선택지다(띄우지 않고 고를 수 없다). 번호는 숨겨도 바뀌지 않는다.
//                            가짜 플레이어는 다음 틱에 PlayerChooses 로 준비한 번호를 고른다. 답은 부를 때 꺼내고(끊기면 되돌린다),
//                            준비한 것이 없거나 고를 수 없는 번호면 그 자리의 런타임 오류
//   PlayerChooses(int...)    가짜 플레이어가 앞으로 고를 선택지 번호를 차례로 준비한다
//   SpawnScript(int) → int   그 번호의 스크립트 인스턴스를 새로 만들고 인스턴스 번호를 돌려준다
//   Despawn(int) → bool      그 인스턴스를 파괴한다. 이미 파괴됐거나 없으면 false
//   TrackCount → int         (속성) 스케줄러가 현재 보관 중인 트랙 수
//   PendingWaits → int       (속성) 현재 HostWaiting 으로 살아 있는 waitUntil 수
//   CancelledWaits → int     (속성) 끝나기 전에 onCancel 로 취소된 waitUntil 수
// 찍는 것은 out 에 쌓는다. out 이 nullptr 이면 버린다(컴파일만 할 때). clock 이 있으면 줄 앞에 그 틱을 "[30] " 처럼 붙인다.
// world 는 Position·WaitMoveTo 가 쓴다. 컴파일만 할 때는 nullptr 이어도 된다(부르지 않는다)
void AddTestFunctions(Host& host, std::string* out, const int64_t* clock = nullptr, FakeWorld* world = nullptr);

// loom CLI 와 골든 테스트가 쓰는 덤프. 원문을 프로그램(맨 바깥 문장들) 하나로 읽는다.
// 오류는 "오류 줄:열 메시지" 로 찍는다. hadError 에 오류가 있었는지 남긴다

// loom ast: 맨 바깥 문장마다 S-식. 파싱 오류는 그 자리에 끼워 찍는다
std::string DumpAst(std::string_view source, bool* hadError = nullptr);

// loom dis: 프로그램 하나를 컴파일한 디스어셈블
std::string DumpDisassembly(std::string_view source, bool* hadError = nullptr, const CompileOptions& options = {});

// loom run: 프로그램을 돌려 찍은 줄(print·Log)과, nil 이 아니면 돌려준 값("반환 int 7")
// 프로그램은 트랙 하나로 돈다. wait 가 있으면 끝날 때까지 틱을 넘기며 돌린다.
// 스크립트는 하나씩 인스턴스를 만들어 같이 돌리고, 맨 바깥 문장들이 끝나면 멈춘다
std::string DumpRun(std::string_view source, bool* hadError = nullptr, const CompileOptions& options = {});

// loom ticks: DumpRun 과 같되 줄마다 그 줄을 찍은 틱을 붙이고("[30] int 1"), 끝난 틱을 "[n] 끝" 으로 찍는다
std::string DumpTicks(std::string_view source, bool* hadError = nullptr, const CompileOptions& options = {});

// 위 셋과 같되 컴파일한 모듈을 바이트코드로 직렬화했다가 다시 읽어(번호 검증 포함) 그것으로 디스어셈블·실행한다
std::string DumpDisassemblyBytecode(std::string_view source, bool* hadError = nullptr,
                                    const CompileOptions& options = {});
std::string DumpRunBytecode(std::string_view source, bool* hadError = nullptr, const CompileOptions& options = {});
std::string DumpTicksBytecode(std::string_view source, bool* hadError = nullptr, const CompileOptions& options = {});

// 다중 파일 컴파일·실행용 덤프
std::string DumpDisassemblyUnits(std::span<const SourceUnit> units, bool* hadError = nullptr,
                                 const CompileOptions& options = {});
std::string DumpRunUnits(std::span<const SourceUnit> units, bool* hadError = nullptr,
                         const CompileOptions& options = {});
std::string DumpTicksUnits(std::span<const SourceUnit> units, bool* hadError = nullptr,
                           const CompileOptions& options = {});

// 원문에 "---" 만 있는 줄이 있으면 그 줄로 사례를 나눠 사례마다 dump 를 부르고, 출력을 "---" 줄로 이어 붙인다.
// 사례마다 원문 전체 줄 수를 두고 다른 사례의 줄은 빈 줄로 바꾼다. 그래야 오류의 줄 번호가 파일의 줄 번호와 같다.
// 테스트 파일 하나에 사례를 여러 개 담는 데 쓴다(골든 테스트와 CLI 가 같이 쓴다)
std::string ForEachCase(std::string_view source, const std::function<std::string(const std::string&)>& dump);

}  // namespace loom
