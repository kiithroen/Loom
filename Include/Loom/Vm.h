#pragma once

#include "Loom/Api.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Loom/Diagnostic.h"
#include "Loom/Host.h"
#include "Loom/Proto.h"
#include "Loom/Value.h"

namespace loom {

// 호출이 이만큼 겹치면(끝나지 않는 재귀) 멈춘다
constexpr int kMaxCallDepth = 256;

// defer 본문·watch 조건은 건 트랙 안에서 새 트랙으로 돈다(C++ 재귀). 그 안에서 또 defer·watch 조건을 돌리는 겹침이 이만큼을 넘으면 멈춘다.
// 네이티브 스택이 작은 플랫폼(웹)에서도 넘치지 않게 작게 잡는다
constexpr int kMaxNestedTracks = 8;

// 트랙 하나가 한 틱에 돌 수 있는 명령 수의 기본값. 스케줄러가 바꿀 수 있다(Scheduler::SetInstructionBudget)
constexpr int64_t kDefaultInstructionBudget = 100'000;

enum class TrackState {
    Ready,     // 아직 안 돌았거나, 멈췄다가 다시 돌 차례다
    Waiting,   // wait 로 멈췄다. WaitTicks() 틱 뒤에 이어 돈다
    Spawning,  // TRACK 을 만났다. 스케줄러가 SpawnFunction()·Captured() 로 새 트랙을 만든 뒤 바로 이어 돌린다
    Joining,   // JOIN 을 만났다. 이 트랙이 띄운 트랙이 모두 끝나면 이어 돈다
    HostWaiting,  // 멈추는 호스트 함수(WaitMoveTo)가 끝나기를 기다린다. 스케줄러가 PollHostWait 로 묻는다
    Going,     // GO 를 만났다. 스케줄러가 GoTarget() 상태로 바꾼다(이 트랙은 끊긴다)
    SignalWaiting,  // WAITS 로 멈췄다. WaitSignal() 시그널이 켜지면 이어 돈다
    Finished,  // 맨 아래 함수가 돌아왔다. Result() 가 돌려준 값이다
    Failed,    // 런타임 오류로 멈췄다. Error() 가 오류다. 다시 돌 수 없다
};

// 트랙이 속한 스크립트 인스턴스. main 과 그 트랙 블록은 없다(fields 가 nullptr, instance 가 -1)
struct TrackOwner {
    std::vector<Value>* fields = nullptr;  // 인스턴스의 필드(GETF·SETF)
    std::vector<char>* signals = nullptr;  // 인스턴스의 시그널. 켜졌으면 1(EMIT·WAITS)
    const bool* alive = nullptr;           // 인스턴스가 살아 있으면 true(Despawn 시 false)
    const int* state = nullptr;            // 인스턴스의 현재 상태 번호(Op::IsState)
    int instance = -1;                     // 인스턴스 번호. 호스트 함수에 HostCall::self 로 넘긴다
    ObjectHandle handle;                   // 인스턴스 핸들(세대 번호 포함). self 와 HostCall::selfHandle 에 넘긴다
    void (*onEmit)(void* user, int instance, int signal) = nullptr;
    void* traceUser = nullptr;
};

// 멈출 수 없는 핸들러를 도는 트랙이면 무엇인가. 컴파일러가 update·exit 에서 멈추는 것(exit 는 go 도)을 함수를 거치는 것까지 막으므로,
// 여기서 멈추려 하면 컴파일러의 버그다(LOOM_ASSERT)
enum class TrackMode {
    Normal,
    Update,  // 멈출 수 없다. go 는 된다
    Exit,    // 멈출 수도 go 할 수도 없다
    Condition,  // watch 조건. 멈출 수도 go 할 수도 없다
    Defer,      // defer 본문. 멈출 수도 go 할 수도 없다. 인스턴스가 파괴되는 중에도 끝까지 돈다
};

// 트랙 하나. 자기 값 스택과 프레임을 가진 코루틴이다.
// Resume 은 멈춘 자리부터 wait·TRACK·JOIN 을 만나거나 끝날 때까지 돈다. 스크립트 함수 호출이 C++ 재귀가 아니라 frames_ 에 쌓이기만 하므로,
// 함수 몇 단 안에서 wait 해도 Resume 에서 빠져나오기만 하면 그대로 멈춘 것이다(색 없는 코루틴)
class LOOM_API Track {
public:
    // module 의 function 번 함수를 처음부터 돌릴 트랙. captured 를 r0.. 에 복사해 둔다(트랙 블록이 받는 바깥 변수).
    // owner 는 이 트랙이 속한 스크립트 인스턴스다
    Track(const Module& module, int function, std::span<const Value> captured = {}, TrackOwner owner = {},
          TrackMode mode = TrackMode::Normal);
    ~Track();
    Track(Track&&) noexcept;
    Track& operator=(Track&&) noexcept;
    Track(const Track&) = delete;
    Track& operator=(const Track&) = delete;

    // 같은 트랙 버퍼를 새 실행용으로 되돌린다(stack_/frames_/watches_ 의 capacity 는 유지)
    void Reset(const Module& module, int function, std::span<const Value> captured = {}, TrackOwner owner = {},
               TrackMode mode = TrackMode::Normal);
    // 스크래치로 쓰고 난 뒤 값·오류·콜백 참조를 비운다(capacity 는 유지)
    void ClearScratch();

    // 이어 돈다. host 는 컴파일할 때 쓴 호스트와 같아야 한다(CheckHost). 호스트 함수가 돌려주는 문자열은 strings 에 인터닝한다
    TrackState Resume(const Host& host, StringPool& strings);

    TrackState State() const { return state_; }
    int64_t WaitTicks() const { return waitTicks_; }  // Waiting 일 때 기다릴 틱 수(1 이상)
    const Value& Result() const { return result_; }
    const Diagnostic& Error() const { return error_; }
    int SpawnFunction() const { return spawnFunction_; }  // Spawning 일 때 띄울 트랙 블록의 함수 번호
    int GoTarget() const { return goTarget_; }            // Going 일 때 갈 상태 번호
    int WaitSignal() const { return waitSignal_; }        // SignalWaiting 일 때 기다리는 시그널 번호
    std::string_view WaitHostName() const { return hostWaitName_; }
    std::string_view TopFunctionName() const;
    int TopLine() const;
    const TrackOwner& Owner() const { return owner_; }
    void SetEmitHook(void (*fn)(void*, int, int), void* user) {
        owner_.onEmit = fn;
        owner_.traceUser = user;
    }
    std::span<const Value> Captured() const;               // Spawning 일 때 넘길 바깥 변수(지금 프레임의 r0..)

    // HostWaiting 일 때 호스트 함수가 끝났는지 묻는다. 끝났으면 돌려준 값을 호출의 결과 칸에 넣고 true 를 돌려준다(그러면 이어 돌 수 있다)
    bool PollHostWait();
    void CancelHostWait();

    // 남은 명령 예산. 명령 하나를 돌 때마다 하나씩 줄고, 0 에서 다음 명령을 돌려 하면 런타임 오류로 멈춘다.
    // 스케줄러가 틱마다 다시 채운다. watch 조건은 건 트랙의 예산을 함께 쓴다
    void SetBudget(int64_t budget) { budget_ = budget; }
    int64_t Budget() const { return budget_; }

    bool HasWatches() const { return !watches_.empty(); }
    // 끊길 때(go, 같은 이벤트의 재시작, Despawn) 스케줄러가 부른다. 걸린 defer 를 안쪽 것부터 모두 돌리고 난 오류를 돌려준다.
    // 끝났거나 오류로 멈춘 트랙은 아무것도 돌리지 않는다
    std::vector<Diagnostic> Unwind(const Host& host, StringPool& strings);
    // 걸린 watch 의 조건을 바깥 것부터 본다. 참인 것이 있으면 그 watch 를 건 자리까지 되감고(Ready) true 를 돌려준다.
    // 조건이 런타임 오류면 이 트랙이 Failed 가 되고 true 를 돌려준다
    bool CheckWatches(const Host& host, StringPool& strings);
    void MarkStrings(StringPool& strings) const;
    // Going 인 트랙을 그 go 자리의 런타임 오류로 멈춘다. 스케줄러가 상태 전환을 막을 때 쓴다
    TrackState FailAtGo(std::string message);

private:
    // 부르는 중인 함수 하나. 레지스터는 값 스택의 base 부터 maxRegisters 칸이다(레지스터 창)
    struct Frame {
        const Proto* proto;
        size_t pc;    // 다음에 꺼낼 명령. 다른 함수를 부르거나 멈춘 동안 여기 맡겨 둔다
        size_t base;  // 이 함수의 r0 이 값 스택의 몇 번째 칸인가
    };

    // 걸린 watch 하나. 조건 함수는 건 함수(frames_[depth - 1])의 r0.. 을 captured 개 받는다
    struct Watch {
        size_t depth;     // 걸 때의 프레임 수. 끊으면 여기까지 되감는다
        int function;     // 조건 함수 번호
        int captured;
        size_t cutPc;     // 끊겼을 때 이어 돌 곳(건 함수 안)
        size_t deferMark; // 걸 때의 defer 수. 끊으면 그 뒤에 건 defer 를 돌린다
    };

    // 건 defer 하나. 본문 함수는 건 함수(frames_[depth - 1])의 r0.. 을 captured 개 받는다
    struct Defer {
        size_t depth;
        int function;
        int captured;
    };

    void Enter(const Proto* callee, size_t base);
    TrackState Fail(size_t pc, std::string message);
    void AppendStack(std::vector<StackFrame>& stack, size_t topPc) const;
    std::optional<bool> RunCondition(const Watch& watch, const Host& host, StringPool& strings);
    // 마지막에 건 defer 를 하나 풀고 돌린다. 오류면 그 오류를 돌려준다
    std::optional<Diagnostic> RunDefer(const Host& host, StringPool& strings);
    // defer 를 count 개 돌린다. 오류면 이 트랙을 오류로 멈추고(자리는 pc) false
    bool RunDefers(size_t count, size_t pc, const Host& host, StringPool& strings);
    bool Cut(size_t index, const Host& host, StringPool& strings);
    // 도는 도중에 이 트랙의 인스턴스가 파괴됐다(호스트 함수·defer·조건이 Despawn 했다). exit·defer 본문은 끝까지 돈다
    bool OwnerGone() const { return mode_ != TrackMode::Exit && mode_ != TrackMode::Defer && owner_.alive && !*owner_.alive; }
    // 인스턴스가 파괴돼 그만 돈다. 남은 defer 를 안쪽 것부터 돌리고 끝낸다(자리는 pc)
    TrackState Abandon(size_t pc, const Host& host, StringPool& strings);

    const Module* module_;
    TrackOwner owner_;
    TrackMode mode_;
    int nestLevel_ = 0;  // defer 본문·watch 조건으로 겹쳐 도는 단수. 스케줄러가 돌리는 트랙은 0
    int goTarget_ = 0;
    int waitSignal_ = 0;
    std::vector<Value> stack_;  // 이 트랙의 모든 함수의 레지스터가 여기 산다
    std::vector<Frame> frames_;
    TrackState state_ = TrackState::Ready;
    int64_t waitTicks_ = 0;
    int spawnFunction_ = 0;
    int spawnCaptured_ = 0;
    std::vector<Watch> watches_;  // 바깥 것이 앞이다
    std::vector<Defer> defers_;   // 먼저 건 것이 앞이다
    int64_t budget_ = kDefaultInstructionBudget;
    HostWait hostWait_;          // HostWaiting 일 때 끝났는지 묻는 함수
    HostCancel hostCancel_;      // 끝나기 전에 끊길 때 알리는 함수(선택 사항)
    std::string hostWaitName_;   // HostWaiting 일 때 기다리는 호스트 함수 이름
    size_t hostResultSlot_ = 0;  // 그 호출의 결과를 넣을 값 스택 칸(CALLHOST 의 R[A])
    Value result_;
    Diagnostic error_;
    std::string concatScratch_;
    std::string errorScratch_;
    struct ChildScratchGuard;
    std::unique_ptr<Track> scratchChild_;
};

// CALLHOST 는 번호로 부르니 컴파일한 호스트와 다른 호스트로 돌리면 엉뚱한 함수를 부른다. 이름 목록이 다르면 false 를 돌려준다
LOOM_API bool CheckHost(const Module& module, const Host& host, std::string* error = nullptr);

}  // namespace loom
