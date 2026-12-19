#pragma once

#include "Loom/Api.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <new>
#include <optional>
#include <source_location>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "Loom/Builtins.h"
#include "Loom/Value.h"

namespace loom {

// 호스트 함수의 인자·반환 타입. Any 는 아무 값이나다. 스크립트에는 없고 호스트 함수의 인자에만 쓴다(출력·포맷처럼 C++ 이 직접 다루는 것).
// 돌려주는 값은 타입이 정해져야 한다. 스크립트의 모든 식은 컴파일 타임에 타입이 정해진다
enum class HostType { Bool, Int, Float, String, Object, Vec2, Vec3, Vec4, Quat, Color, Any };

// 멈춘 호스트 함수가 끝났는지 묻는다. 끝났으면 result 에 돌려줄 값을 쓰고 true 를 돌려준다.
// 스케줄러가 틱마다(한 틱에 여러 번일 수도 있다) 부르므로 묻기만 하고 월드를 바꾸지 않는다
using HostWait = std::function<bool(Value& result)>;
// 멈춘 호스트 함수가 끝나기 전에 트랙이 끊겼을 때(go·watch·이벤트 재시작·Despawn) 부른다
using HostCancel = std::function<void()>;

template <typename T = void>
struct WaitResult {
    std::optional<T> immediate;
    std::function<std::optional<T>()> poll;
    HostCancel onCancel;
    std::optional<std::string> error;

    static WaitResult Done(T value) {
        WaitResult r;
        r.immediate = std::move(value);
        return r;
    }
    static WaitResult Pending(std::function<std::optional<T>()> pollFn, HostCancel cancelFn = {}) {
        WaitResult r;
        r.poll = std::move(pollFn);
        r.onCancel = std::move(cancelFn);
        return r;
    }
    static WaitResult Fail(std::string message) {
        WaitResult r;
        r.error = std::move(message);
        return r;
    }
};

template <>
struct WaitResult<void> {
    std::function<bool()> poll;
    HostCancel onCancel;
    std::optional<std::string> error;

    static WaitResult Done() { return {}; }
    static WaitResult Pending(std::function<bool()> pollFn, HostCancel cancelFn = {}) {
        WaitResult r;
        r.poll = std::move(pollFn);
        r.onCancel = std::move(cancelFn);
        return r;
    }
    static WaitResult Fail(std::string message) {
        WaitResult r;
        r.error = std::move(message);
        return r;
    }
};

// 일반 호스트 함수 한 번의 호출(POD). 인자는 VM 의 레지스터를 그대로 보여 준다(복사하지 않는다)
struct HostCall {
    std::span<const Value> args;
    Value result;          // 돌려줄 값. 기본은 nil
    StringPool& strings;   // 문자열을 돌려줄 때 InternDynamic 으로 인터닝한다(GC 대상)
    // 부른 트랙이 속한 스크립트 인스턴스(Scheduler::SpawnScript 가 돌려준 번호). 스크립트 밖(main)이면 -1.
    // 호스트는 이것으로 "어느 게임 오브젝트의 일인가" 를 안다(수신자를 안 적은 Health 는 스크립트가 붙은 오브젝트의 것이다)
    int self = -1;
    ObjectHandle selfHandle;
};

// 멈출 수 있는 호스트 함수(waits) 한 번의 호출. waitUntil 과 onCancel 을 채워 트랙을 멈춘다
struct HostWaitCall {
    std::span<const Value> args;
    Value result;
    StringPool& strings;
    // 멈출 수 있는 함수(waits)가 일을 시작하고 끝나기를 기다릴 때 채운다. 채우면 부른 트랙이 멈추고, 이것이 true 를 돌려줄 때 이어 돈다.
    // 이미 끝났으면(이미 도착한 곳으로 WaitMoveTo) 채우지 않고 result 만 두면 멈추지 않는다
    HostWait waitUntil;
    // waitUntil 로 멈춘 뒤 끝나기 전에 트랙이 끊기면 부른다(선택 사항). 정상 완료 때는 부르지 않는다
    HostCancel onCancel;
    int self = -1;
    ObjectHandle selfHandle;
};

// Bind·Property 콜백의 첫 인자로 적으면 부른 트랙의 스크립트 인스턴스 번호(call.self)와 핸들(call.selfHandle)을 받는다
struct HostSelf {
    int id = -1;
    ObjectHandle handle;
};

// SBO 기반 경량 호스트 콜백. std::function 대신 직접 함수 포인터로 호출하며, 64바이트 이하 캡처는 힙 할당 없이 저장한다
class HostCallback {
public:
    static constexpr size_t kBufferSize = 64;

    HostCallback() = default;
    ~HostCallback() { Reset(); }

    HostCallback(const HostCallback& other) { CopyFrom(other); }
    HostCallback& operator=(const HostCallback& other) {
        if (this != &other) {
            Reset();
            CopyFrom(other);
        }
        return *this;
    }

    HostCallback(HostCallback&& other) noexcept { MoveFrom(other); }
    HostCallback& operator=(HostCallback&& other) noexcept {
        if (this != &other) {
            Reset();
            MoveFrom(other);
        }
        return *this;
    }

    template <typename F>
        requires(!std::is_same_v<std::decay_t<F>, HostCallback> &&
                 std::is_invocable_r_v<bool, std::decay_t<F>&, HostCall&, std::string&>)
    HostCallback(F&& fn) {
        using Fn = std::decay_t<F>;
        if constexpr (sizeof(Fn) <= kBufferSize && alignof(Fn) <= alignof(std::max_align_t)) {
            new (storage_.data()) Fn(std::forward<F>(fn));
            isInline_ = true;
            invoke_ = [](const void* storage, HostCall& call, std::string& error) -> bool {
                return (*const_cast<Fn*>(std::launder(static_cast<const Fn*>(storage))))(call, error);
            };
            if constexpr (!std::is_trivially_copyable_v<Fn> || !std::is_trivially_destructible_v<Fn>) {
                ops_ = [](int op, void* dst, const void* src) {
                    if (op == 0) {
                        std::launder(static_cast<Fn*>(dst))->~Fn();
                    } else if (op == 1) {
                        new (dst) Fn(*std::launder(static_cast<const Fn*>(src)));
                    } else {
                        new (dst) Fn(std::move(*std::launder(static_cast<Fn*>(const_cast<void*>(src)))));
                    }
                };
            }
        } else {
            heap_ = new Fn(std::forward<F>(fn));
            isInline_ = false;
            invoke_ = [](const void* storage, HostCall& call, std::string& error) -> bool {
                return (*const_cast<Fn*>(std::launder(static_cast<const Fn*>(storage))))(call, error);
            };
            ops_ = [](int op, void* dst, const void* src) {
                auto** dstPtr = static_cast<Fn**>(dst);
                if (op == 0) {
                    delete *dstPtr;
                    *dstPtr = nullptr;
                } else if (op == 1) {
                    *dstPtr = new Fn(**static_cast<Fn* const*>(src));
                } else {
                    *dstPtr = *static_cast<Fn**>(const_cast<void*>(src));
                }
            };
        }
    }

    explicit operator bool() const { return invoke_ != nullptr; }

    bool operator()(HostCall& call, std::string& error) const {
        return invoke_(isInline_ ? static_cast<const void*>(storage_.data()) : heap_, call, error);
    }

private:
    void Reset() {
        if (!invoke_) {
            return;
        }
        if (ops_) {
            ops_(0, isInline_ ? static_cast<void*>(storage_.data()) : &heap_, nullptr);
        }
        invoke_ = nullptr;
        ops_ = nullptr;
        heap_ = nullptr;
        isInline_ = true;
    }

    void CopyFrom(const HostCallback& other) {
        if (!other.invoke_) {
            return;
        }
        if (!other.ops_) {
            std::memcpy(storage_.data(), other.storage_.data(), kBufferSize);
        } else if (other.isInline_) {
            other.ops_(1, storage_.data(), other.storage_.data());
        } else {
            other.ops_(1, &heap_, &other.heap_);
        }
        invoke_ = other.invoke_;
        ops_ = other.ops_;
        isInline_ = other.isInline_;
    }

    void MoveFrom(HostCallback& other) noexcept {
        if (!other.invoke_) {
            return;
        }
        invoke_ = other.invoke_;
        ops_ = other.ops_;
        isInline_ = other.isInline_;
        if (!ops_) {
            std::memcpy(storage_.data(), other.storage_.data(), kBufferSize);
        } else if (isInline_) {
            ops_(2, storage_.data(), other.storage_.data());
            other.ops_(0, other.storage_.data(), nullptr);
        } else {
            heap_ = other.heap_;
            other.heap_ = nullptr;
        }
        other.invoke_ = nullptr;
        other.ops_ = nullptr;
        other.isInline_ = true;
    }

    using InvokeFn = bool (*)(const void* storage, HostCall& call, std::string& error);
    using OpsFn = void (*)(int op, void* dst, const void* src);

    union {
        alignas(std::max_align_t) std::array<std::byte, kBufferSize> storage_;
        void* heap_ = nullptr;
    };
    InvokeFn invoke_ = nullptr;
    OpsFn ops_ = nullptr;
    bool isInline_ = true;
};

// 멈추는 호스트 함수 콜백. 실패하면 오류 메시지를 돌려준다
using HostWaitCallback = std::function<std::optional<std::string>(HostWaitCall&)>;

struct HostEnumMember {
    std::string_view name;
    int64_t value = 0;

    constexpr HostEnumMember(std::string_view n, int64_t v) : name(n), value(v) {}
    template <typename E>
        requires std::is_enum_v<E>
    constexpr HostEnumMember(std::string_view n, E v) : name(n), value(static_cast<int64_t>(v)) {}
};

struct HostEnum {
    std::string name;
    std::vector<std::pair<std::string, int64_t>> members;
    std::string source;  // 등록한 C++ 파일(HostFunction::source 와 같다)
};

struct HostFunction {
    std::string name;
    std::vector<HostType> params;
    bool variadic = false;             // 마지막 인자 타입으로 몇 개든 더 받는다(Log("{0} {1}", a, b))
    std::optional<HostType> returns;   // 없으면 void. Any 는 안 된다
    HostCallback callback;  // Host::Add 등록 시 HostDispatch 로 이동된다
    bool waits = false;                // 트랙을 멈출 수 있다(waitUntil 을 채운다). 이름이 Wait 로 시작해야 한다
    bool property = false;             // 속성: 인자 없이 값을 돌려주고, 스크립트에서 괄호 없이 이름으로 읽는다(Position)
    bool objectMember = false;         // object 핸들의 멤버(.Hp, .Damage(10)). 첫 인자가 Object 여야 한다
    int formatParam = -1;              // 0 이상이면 그 위치의 인자가 포맷 문자열이고, 그 뒤 인자들이 {0}.. 에 대응한다
    // 스크립트에 보이는 인자의 이름(object 멤버는 받는 쪽을 뺀다). 표시용(매니페스트·편집기)이라 호출 규칙에 끼지 않고 비어 있어도 된다.
    // 등록할 때 이름을 "Clamp(x, lo, hi)" 처럼 적으면 Add 가 나눠 채우고, 수가 인자 수와 다르면 거부한다
    std::vector<std::string> paramNames;
    HostWaitCallback waitCallback;
    // 등록한 C++ 파일. 등록 함수가 부른 자리(std::source_location)로 채우고, 매니페스트에 실려 언어 서버가 정의로 갈 때 쓴다.
    // 시그니처에 끼지 않는다. 매니페스트에서 읽은 것은 매니페스트 폴더 기준 상대 경로다(없으면 빈 문자열)
    std::string source;
    // 인자·반환의 호스트 enum 타입(이미 등록한 호스트 enum 의 이름). 빈 문자열은 적지 않은 것이다. paramEnums 는 params 와 같은
    // 자리이고(object 멤버의 받는 쪽 포함) 모자란 뒤쪽은 적지 않은 것으로 친다. 적은 자리의 HostType 은 Int 여야 한다.
    // 컴파일러만 본다: 그 자리를 그 enum 타입으로 검사하고, 넘어가는 값은 그대로 정수라 호출 규칙(Signature)에 끼지 않는다.
    // 등록 이름에 "Facing Flip(Facing dir)" 처럼 적으면 Add 가 나눠 채운다
    std::vector<std::string> paramEnums;
    std::string returnEnum;
};

// VM 이 CALLHOST 에서 캐시 효율적으로 읽는 핫 디스패치 항목
struct HostDispatch {
    HostCallback callback;  // Host::Add 등록 시 HostDispatch 로 이동된다
    uint16_t argc = 0;
    bool waits = false;
};

// C++ 이 스크립트에 거는 함수 목록. 컴파일러는 이름과 타입을 보고(컴파일 타임 검사), VM 은 번호로 부른다
class LOOM_API Host {
public:
    // 걸고 번호를 돌려준다. CALLHOST·CALLHOSTV 의 Bx 가 16비트라 65536 개까지다.
    // 잘못된 등록이면 -1 을 돌려주고 error 에 이유를 적는다.
    // 아래 모든 등록 함수의 이름에는 인자 이름을 붙일 수 있다: "Clamp(x, lo, hi)", "WaitAnim(tag)" (HostFunction::paramNames)
    // 인자 이름 앞과 함수·속성 이름 앞에는 호스트 enum 타입을 적을 수 있다: "SetGuard(active, GuardSide side)",
    // "GuardSide Side()", "GuardSide Facing" (HostFunction::paramEnums·returnEnum). C++ 타입은 그대로 int64_t 다
    // 등록한 자리는 where(기본값: 부른 자리)로 HostFunction::source 에 남긴다. source 를 이미 채웠으면 그대로 둔다
    int Add(HostFunction function, std::string* error = nullptr, std::source_location where = std::source_location::current());

    // C++ 함수를 걸면 인자·반환 타입을 함수의 시그니처에서 읽는다:
    //   host.Bind("Max", [](double a, double b) { return a > b ? a : b; });
    // 인자에 쓸 수 있는 C++ 타입: bool, int64_t, double, std::string_view, Value(Any).
    // 반환: bool, int64_t, double, std::string, std::string_view, void(Value 는 안 된다)
    template <typename F>
    int Bind(std::string name, F function, std::string* error = nullptr, std::source_location where = std::source_location::current());

    // 괄호 없이 읽는 속성을 건다. 인자 없는 C++ 함수여야 한다:
    //   host.Property("Position", [&]() { return world.position; });
    template <typename F>
    int Property(std::string name, F function, std::string* error = nullptr, std::source_location where = std::source_location::current());

    // object 핸들의 속성을 건다. ObjectHandle 하나(또는 HostSelf, ObjectHandle)를 받는 C++ 함수여야 한다
    template <typename F>
    int ObjectProperty(std::string name, F function, std::string* error = nullptr, std::source_location where = std::source_location::current());

    // object 핸들의 메서드를 건다. HostSelf 를 제외한 첫 인자(HostSelf 제외)가 ObjectHandle 이어야 한다
    template <typename F>
    int ObjectBind(std::string name, F function, std::string* error = nullptr, std::source_location where = std::source_location::current());

    // 멈추는 호스트 함수를 건다. WaitResult<T> 를 돌려주는 C++ 함수여야 하며 이름은 Wait 로 시작해야 한다
    template <typename F>
    int BindWait(std::string name, F function, std::string* error = nullptr, std::source_location where = std::source_location::current());

    // object 핸들의 멈추는 메서드를 건다. HostSelf 제외 첫 인자가 ObjectHandle, 반환은 WaitResult<T> 여야 한다
    template <typename F>
    int ObjectBindWait(std::string name, F function, std::string* error = nullptr, std::source_location where = std::source_location::current());

    const HostFunction* Find(std::string_view name) const;
    int IndexOf(std::string_view name) const;  // 없으면 -1
    const HostFunction* FindObjectMember(std::string_view name) const;
    int IndexOfObjectMember(std::string_view name) const;  // 없으면 -1
    std::string DisplayName(int index) const;
    // 인자·반환 타입과 가변 인자·멈춤·속성·포맷 인자 여부를 한 줄로 적는다. 바이트코드를 돌릴 호스트가 컴파일한 호스트와 같은지 맞춰 본다.
    // 호출 규칙만 적는다. enum 타입(paramEnums·returnEnum)은 넘어가는 값이 같은 정수라 적지 않는다
    std::string Signature(int index) const;
    const HostFunction& At(int index) const { return functions_[index]; }
    const HostFunction* Data() const { return functions_.data(); }
    const HostDispatch* DispatchData() const { return dispatch_.data(); }
    size_t Size() const { return functions_.size(); }

    // 컴파일 타임 호스트 enum 을 등록한다. 스크립트에서 선언 없이 `이름.멤버` 로 읽는다
    bool AddEnum(HostEnum def, std::string* error = nullptr, std::source_location where = std::source_location::current());
    bool Enum(std::string name, std::initializer_list<HostEnumMember> members, std::string* error = nullptr,
              std::source_location where = std::source_location::current());
    const HostEnum* FindEnum(std::string_view name) const;
    int IndexOfEnum(std::string_view name) const;  // Enums() 의 번호. 없으면 -1
    const std::vector<HostEnum>& Enums() const { return enums_; }

    // 매니페스트에는 시그니처와 함께 호스트가 컴파일·실행하는 틱 레이트(tickRate)를 적는다. 호스트 앱 없이 검사하는
    // `loom check`·언어 서버가 초 리터럴과 TickRate 를 호스트와 같은 값으로 계산하게 하려는 것이다.
    // sourceBase(UTF-8 폴더 경로, 보통 매니페스트 폴더)를 주면 함수·enum 의 등록 파일을 그 기준 상대 경로로 바꿔 source 로 적는다.
    // 비었으면 source 를 그대로 적고, 상대 경로로 바꿀 수 없는 파일(다른 드라이브, 상대 경로로 기록된 파일)은 적지 않는다
    std::string ExportManifestJson(int tickRate = kDefaultTickRate, std::string_view sourceBase = {}) const;
    // tickRate 가 널이 아니면 매니페스트의 틱 레이트를 넣는다(필드가 없으면 kDefaultTickRate). 실패하면 건드리지 않는다
    bool ImportManifestJson(std::string_view json, std::string* error = nullptr, int* tickRate = nullptr);

private:
    // Add·AddEnum 의 본체. source 를 건드리지 않는다(매니페스트에서 읽은 항목은 기록된 source 를 그대로 둔다)
    int Register(HostFunction function, std::string* error);
    bool RegisterEnum(HostEnum def, std::string* error);

    template <typename F>
    static HostFunction MakeBinding(std::string name, F function);

    template <typename F>
    static HostFunction MakeWaitBinding(std::string name, F function);

    std::vector<HostFunction> functions_;
    std::vector<HostDispatch> dispatch_;
    std::vector<HostEnum> enums_;
};

// ---- HostTypeTraits: 엔진·커스텀 타입 바인딩 확장점 ----------------------------------------------------------------

template <typename T, typename Enable = void>
struct HostTypeTraits {
    static constexpr bool kSupported = false;
    static constexpr bool kCanReturn = false;
};

template <>
struct HostTypeTraits<bool> {
    static constexpr bool kSupported = true;
    static constexpr bool kCanReturn = true;
    static constexpr HostType kType = HostType::Bool;
    static bool FromValue(const Value& v, const StringPool&) { return v.boolean; }
    static Value ToValue(bool v, StringPool&) { return Value::Bool(v); }
};

template <>
struct HostTypeTraits<int64_t> {
    static constexpr bool kSupported = true;
    static constexpr bool kCanReturn = true;
    static constexpr HostType kType = HostType::Int;
    static int64_t FromValue(const Value& v, const StringPool&) { return v.integer; }
    static Value ToValue(int64_t v, StringPool&) { return Value::Int(v); }
};

template <>
struct HostTypeTraits<double> {
    static constexpr bool kSupported = true;
    static constexpr bool kCanReturn = true;
    static constexpr HostType kType = HostType::Float;
    static double FromValue(const Value& v, const StringPool&) { return v.number; }
    static Value ToValue(double v, StringPool&) { return Value::Float(v); }
};

template <>
struct HostTypeTraits<std::string_view> {
    static constexpr bool kSupported = true;
    static constexpr bool kCanReturn = true;
    static constexpr HostType kType = HostType::String;
    static std::string_view FromValue(const Value& v, const StringPool& strings) { return strings.Get(v.stringId); }
    static Value ToValue(std::string_view v, StringPool& strings) { return Value::String(strings.InternDynamic(v)); }
};

template <>
struct HostTypeTraits<std::string> {
    static constexpr bool kSupported = true;
    static constexpr bool kCanReturn = true;
    static constexpr HostType kType = HostType::String;
    static std::string FromValue(const Value& v, const StringPool& strings) { return strings.GetString(v.stringId); }
    static Value ToValue(const std::string& v, StringPool& strings) {
        return Value::String(strings.InternDynamic(v));
    }
};

template <>
struct HostTypeTraits<ObjectHandle> {
    static constexpr bool kSupported = true;
    static constexpr bool kCanReturn = true;
    static constexpr HostType kType = HostType::Object;
    static ObjectHandle FromValue(const Value& v, const StringPool&) {
        return v.type == ValueType::Handle ? v.handle : ObjectHandle::Null();
    }
    static Value ToValue(ObjectHandle v, StringPool&) { return Value::Handle(v); }
};

template <>
struct HostTypeTraits<Vec2> {
    static constexpr bool kSupported = true;
    static constexpr bool kCanReturn = true;
    static constexpr HostType kType = HostType::Vec2;
    static Vec2 FromValue(const Value& v, const StringPool&) { return v.vec2; }
    static Value ToValue(Vec2 v, StringPool&) { return Value::Vec2(v); }
};

template <>
struct HostTypeTraits<Vec3> {
    static constexpr bool kSupported = true;
    static constexpr bool kCanReturn = true;
    static constexpr HostType kType = HostType::Vec3;
    static Vec3 FromValue(const Value& v, const StringPool&) { return v.vec3; }
    static Value ToValue(Vec3 v, StringPool&) { return Value::Vec3(v); }
};

template <>
struct HostTypeTraits<Vec4> {
    static constexpr bool kSupported = true;
    static constexpr bool kCanReturn = true;
    static constexpr HostType kType = HostType::Vec4;
    static Vec4 FromValue(const Value& v, const StringPool&) { return v.vec4; }
    static Value ToValue(Vec4 v, StringPool&) { return Value::Vec4(v); }
};

template <>
struct HostTypeTraits<Quat> {
    static constexpr bool kSupported = true;
    static constexpr bool kCanReturn = true;
    static constexpr HostType kType = HostType::Quat;
    static Quat FromValue(const Value& v, const StringPool&) { return v.quat; }
    static Value ToValue(Quat v, StringPool&) { return Value::Quat(v); }
};

template <>
struct HostTypeTraits<Color> {
    static constexpr bool kSupported = true;
    static constexpr bool kCanReturn = true;
    static constexpr HostType kType = HostType::Color;
    static Color FromValue(const Value& v, const StringPool&) { return v.color; }
    static Value ToValue(Color v, StringPool&) { return Value::Color(v); }
};

template <>
struct HostTypeTraits<Value> {
    static constexpr bool kSupported = true;
    static constexpr bool kCanReturn = false;
    static constexpr HostType kType = HostType::Any;
    static Value FromValue(const Value& v, const StringPool&) { return v; }
};

// ---- Bind 의 속: C++ 타입과 스크립트 값을 잇는다 ------------------------------------------------------------------

namespace host_detail {

// 함수(람다·함수 포인터)의 반환 타입과 인자 타입을 꺼낸다
template <typename F>
struct FunctionTraits : FunctionTraits<decltype(&F::operator())> {};
template <typename C, typename R, typename... A>
struct FunctionTraits<R (C::*)(A...) const> {
    using Return = R;
    using Args = std::tuple<std::decay_t<A>...>;
};
template <typename C, typename R, typename... A>
struct FunctionTraits<R (C::*)(A...)> : FunctionTraits<R (C::*)(A...) const> {};
template <typename R, typename... A>
struct FunctionTraits<R (*)(A...)> {
    using Return = R;
    using Args = std::tuple<std::decay_t<A>...>;
};

template <typename T>
constexpr HostType TypeOf() {
    using U = std::decay_t<T>;
    static_assert(HostTypeTraits<U>::kSupported, "호스트 함수에 쓸 수 없는 C++ 타입이다");
    return HostTypeTraits<U>::kType;
}

// 컴파일러가 인자 타입을 검사했으므로(float 자리의 int 도 바꿔 넘긴다) 여기서는 꺼내기만 한다
template <typename T>
T FromValue(const Value& value, const StringPool& strings) {
    return HostTypeTraits<std::decay_t<T>>::FromValue(value, strings);
}

template <typename T>
Value ToValue(T&& result, StringPool& strings) {
    return HostTypeTraits<std::decay_t<T>>::ToValue(std::forward<T>(result), strings);
}

template <typename F, typename Args, bool HasSelf, size_t... I>
auto Invoke(F& function, const HostCall& call, std::index_sequence<I...>) {
    if constexpr (HasSelf) {
        return function(HostSelf{call.self, call.selfHandle},
                        FromValue<std::tuple_element_t<I + 1, Args>>(call.args[I], call.strings)...);
    } else {
        return function(FromValue<std::tuple_element_t<I, Args>>(call.args[I], call.strings)...);
    }
}

template <typename R>
struct WaitResultTraits {
    static constexpr bool kIsWaitResult = false;
};

template <typename T>
struct WaitResultTraits<WaitResult<T>> {
    static constexpr bool kIsWaitResult = true;
    using ValueType = T;
};

}  // namespace host_detail

template <typename F>
int Host::Bind(std::string name, F function, std::string* error, std::source_location where) {
    HostFunction entry = MakeBinding(std::move(name), std::move(function));
    entry.source = where.file_name();
    return Register(std::move(entry), error);
}

template <typename F>
int Host::Property(std::string name, F function, std::string* error, std::source_location where) {
    using Args = typename host_detail::FunctionTraits<std::decay_t<F>>::Args;
    constexpr bool kValid =
        std::is_same_v<Args, std::tuple<>> || std::is_same_v<Args, std::tuple<HostSelf>>;
    static_assert(kValid, "속성은 인자가 없거나 HostSelf 하나만 받는 함수여야 한다");
    HostFunction entry = MakeBinding(std::move(name), std::move(function));
    entry.property = true;
    entry.source = where.file_name();
    return Register(std::move(entry), error);
}

template <typename F>
int Host::ObjectProperty(std::string name, F function, std::string* error, std::source_location where) {
    using Args = typename host_detail::FunctionTraits<std::decay_t<F>>::Args;
    constexpr bool kValid =
        std::is_same_v<Args, std::tuple<ObjectHandle>> || std::is_same_v<Args, std::tuple<HostSelf, ObjectHandle>>;
    static_assert(kValid, "object 속성은 ObjectHandle 하나(또는 HostSelf, ObjectHandle)를 받는 함수여야 한다");
    HostFunction entry = MakeBinding(std::move(name), std::move(function));
    entry.objectMember = true;
    entry.property = true;
    entry.source = where.file_name();
    return Register(std::move(entry), error);
}

template <typename F>
int Host::ObjectBind(std::string name, F function, std::string* error, std::source_location where) {
    using Args = typename host_detail::FunctionTraits<std::decay_t<F>>::Args;
    constexpr size_t kArity = std::tuple_size_v<Args>;
    constexpr bool kValid = []() constexpr {
        if constexpr (kArity == 0) {
            return false;
        } else if constexpr (std::is_same_v<std::tuple_element_t<0, Args>, HostSelf>) {
            if constexpr (kArity < 2) {
                return false;
            } else {
                return std::is_same_v<std::tuple_element_t<1, Args>, ObjectHandle>;
            }
        } else {
            return std::is_same_v<std::tuple_element_t<0, Args>, ObjectHandle>;
        }
    }();
    static_assert(kValid, "object 메서드는 첫 인자(HostSelf 제외)가 ObjectHandle 이어야 한다");
    HostFunction entry = MakeBinding(std::move(name), std::move(function));
    entry.objectMember = true;
    entry.source = where.file_name();
    return Register(std::move(entry), error);
}

template <typename F>
int Host::BindWait(std::string name, F function, std::string* error, std::source_location where) {
    HostFunction entry = MakeWaitBinding(std::move(name), std::move(function));
    entry.source = where.file_name();
    return Register(std::move(entry), error);
}

template <typename F>
int Host::ObjectBindWait(std::string name, F function, std::string* error, std::source_location where) {
    using Args = typename host_detail::FunctionTraits<std::decay_t<F>>::Args;
    constexpr size_t kArity = std::tuple_size_v<Args>;
    constexpr bool kValid = []() constexpr {
        if constexpr (kArity == 0) {
            return false;
        } else if constexpr (std::is_same_v<std::tuple_element_t<0, Args>, HostSelf>) {
            if constexpr (kArity < 2) {
                return false;
            } else {
                return std::is_same_v<std::tuple_element_t<1, Args>, ObjectHandle>;
            }
        } else {
            return std::is_same_v<std::tuple_element_t<0, Args>, ObjectHandle>;
        }
    }();
    static_assert(kValid, "object 메서드는 첫 인자(HostSelf 제외)가 ObjectHandle 이어야 한다");
    HostFunction entry = MakeWaitBinding(std::move(name), std::move(function));
    entry.objectMember = true;
    entry.source = where.file_name();
    return Register(std::move(entry), error);
}

template <typename F>
HostFunction Host::MakeWaitBinding(std::string name, F function) {
    using Traits = host_detail::FunctionTraits<std::decay_t<F>>;
    using Args = typename Traits::Args;
    using Return = std::decay_t<typename Traits::Return>;
    using WaitTraits = host_detail::WaitResultTraits<Return>;
    static_assert(WaitTraits::kIsWaitResult, "BindWait 함수는 WaitResult<T> 를 돌려줘야 한다");
    using ResultType = typename WaitTraits::ValueType;
    static_assert(!std::is_same_v<std::decay_t<ResultType>, Value>, "호스트 함수는 아무 값(Value)을 돌려줄 수 없다");

    constexpr size_t kArity = std::tuple_size_v<Args>;
    constexpr bool kHasSelf = []() constexpr {
        if constexpr (kArity > 0) {
            return std::is_same_v<std::tuple_element_t<0, Args>, HostSelf>;
        }
        return false;
    }();
    constexpr size_t kParamCount = kHasSelf ? kArity - 1 : kArity;
    constexpr size_t kOffset = kHasSelf ? 1 : 0;

    HostFunction entry;
    entry.name = std::move(name);
    entry.waits = true;
    [&]<size_t... I>(std::index_sequence<I...>) {
        (entry.params.push_back(host_detail::TypeOf<std::tuple_element_t<I + kOffset, Args>>()), ...);
    }(std::make_index_sequence<kParamCount>{});
    if constexpr (!std::is_void_v<ResultType>) {
        entry.returns = host_detail::TypeOf<std::decay_t<ResultType>>();
    }
    entry.waitCallback = [function = std::move(function)](HostWaitCall& call) mutable -> std::optional<std::string> {
        auto res = [&]() {
            if constexpr (kHasSelf) {
                return [&]<size_t... I>(std::index_sequence<I...>) {
                    return function(HostSelf{call.self, call.selfHandle},
                                    host_detail::FromValue<std::tuple_element_t<I + 1, Args>>(call.args[I],
                                                                                              call.strings)...);
                }(std::make_index_sequence<kParamCount>{});
            } else {
                return [&]<size_t... I>(std::index_sequence<I...>) {
                    return function(
                        host_detail::FromValue<std::tuple_element_t<I, Args>>(call.args[I], call.strings)...);
                }(std::make_index_sequence<kParamCount>{});
            }
        }();
        if (res.error) {
            return std::move(*res.error);
        }
        if (!res.poll) {
            if constexpr (!std::is_void_v<ResultType>) {
                if (res.immediate) {
                    call.result = host_detail::ToValue(std::move(*res.immediate), call.strings);
                }
            }
            return std::nullopt;
        }
        StringPool* strings = &call.strings;
        if constexpr (std::is_void_v<ResultType>) {
            call.waitUntil = [poll = std::move(res.poll)](Value&) { return poll(); };
        } else {
            call.waitUntil = [poll = std::move(res.poll), strings](Value& result) {
                if (auto val = poll()) {
                    result = host_detail::ToValue(std::move(*val), *strings);
                    return true;
                }
                return false;
            };
        }
        call.onCancel = std::move(res.onCancel);
        return std::nullopt;
    };
    return entry;
}

template <typename F>
HostFunction Host::MakeBinding(std::string name, F function) {
    using Traits = host_detail::FunctionTraits<std::decay_t<F>>;
    using Args = typename Traits::Args;
    using Return = typename Traits::Return;
    constexpr size_t kArity = std::tuple_size_v<Args>;
    constexpr bool kHasSelf = []() constexpr {
        if constexpr (kArity > 0) {
            return std::is_same_v<std::tuple_element_t<0, Args>, HostSelf>;
        }
        return false;
    }();
    constexpr size_t kParamCount = kHasSelf ? kArity - 1 : kArity;
    constexpr size_t kOffset = kHasSelf ? 1 : 0;

    HostFunction entry;
    entry.name = std::move(name);
    [&]<size_t... I>(std::index_sequence<I...>) {
        (entry.params.push_back(host_detail::TypeOf<std::tuple_element_t<I + kOffset, Args>>()), ...);
    }(std::make_index_sequence<kParamCount>{});
    static_assert(!std::is_same_v<std::decay_t<Return>, Value>, "호스트 함수는 아무 값(Value)을 돌려줄 수 없다");
    if constexpr (!std::is_void_v<Return>) {
        entry.returns = host_detail::TypeOf<std::decay_t<Return>>();
    }
    entry.callback = [function = std::move(function)](HostCall& call, std::string&) mutable -> bool {
        if constexpr (std::is_void_v<Return>) {
            host_detail::Invoke<F, Args, kHasSelf>(function, call, std::make_index_sequence<kParamCount>{});
        } else {
            call.result = host_detail::ToValue(
                host_detail::Invoke<F, Args, kHasSelf>(function, call, std::make_index_sequence<kParamCount>{}),
                call.strings);
        }
        return true;
    };
    return entry;
}

LOOM_API const char* HostTypeName(HostType type);

}  // namespace loom
