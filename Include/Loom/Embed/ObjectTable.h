#pragma once

// 스크립트 인스턴스와 게임 오브젝트(값 구조체)를 짝지어 두고 순회·조회와 호스트 바인딩 도우미만 제공한다.
// ECS 라이브러리의 저장소처럼 넣기·빼기·순회·조회만 하며, 컴포넌트 없이 테이블 하나에 값 구조체 한 종류를 담는다.
// 오브젝트 필드의 의미(위치·체력 등)는 모르고 게임이 정한다. 엔진과 상관없는 임베딩 도구다(Docs/host.md "호스트 쪽 도구")

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "Loom/Host.h"
#include "Loom/Scheduler.h"
#include "Loom/ScriptRuntime.h"
#include "Loom/Value.h"

namespace loom {

// ObjectTable 에 넣는 게임 오브젝트의 계약. 상속 없이 int instance 필드 하나만 있으면 된다.
// instance 는 테이블이 채운다(스크립트가 없으면 -1)
template <typename T>
concept TableObject = std::movable<T> && std::same_as<decltype(T::instance), int>;

// 스크립트 인스턴스와 짝지은 게임 오브젝트 묶음.
// - 칸 순서는 넣은 순서다. 해시·주소에 기대지 않으므로 순회가 결정적이다
// - Despawn 은 칸을 비우기만 하고 인덱스를 그대로 둔다. Compact 가 순서를 지키며 빈 칸을 걷어 낸다
// - 원소는 deque 에 있어 Spawn·Add 로 뒤에 붙여도 기존 원소의 참조·포인터가 살아 있다. Compact·Clear 는 무효화한다
// - range-for 는 살아 있는 칸만 돈다. 시작할 때의 칸 수까지만 돌므로 도는 중에 새로 넣은 오브젝트는 이번에 돌지 않는다
template <TableObject T>
class ObjectTable {
public:
    // 스크립트 인스턴스를 띄우고 obj 를 붙인다. 성공하면 인덱스, 실패하면 -1 과 error. enter 는 다음 Tick 에 돈다
    int Spawn(loom::Scheduler& sched, std::string_view script, std::span<const loom::FieldInit> fields, T obj,
              std::string* error = nullptr) {
        loom::SpawnResult spawned = sched.SpawnScript(script, fields);
        if (!spawned.Ok()) {
            if (error) {
                *error = std::move(spawned.error);
            }
            return -1;
        }
        obj.instance = spawned.instance;
        return Insert(std::move(obj));
    }

    // 스크립트 없이 넣는다(instance = -1). 핸들로는 찾을 수 없다
    int Add(T obj) {
        obj.instance = -1;
        return Insert(std::move(obj));
    }

    // 스크립트 인스턴스를 없애고 칸을 비운다. 번호 대응은 Despawn 뒤에 지워서 exit 안의 HostSelf 동사(Find(self.id))가
    // 이 오브젝트를 찾게 한다. 핸들 조회(self.Pos 등)는 Core 가 Despawn 시작과 함께 무효로 보므로 exit 에서 실패한다.
    // exit 안에서 같은 오브젝트를 또 Despawn 해도 된다
    void Despawn(loom::Scheduler* sched, size_t index) {
        if (!IsLive(index)) {
            return;
        }
        live_[index] = 0;
        ReleaseScript(sched, index);
    }

    // 스크립트 인스턴스만 없애고 오브젝트는 칸에 남긴다(시체·잔해처럼 그리기만 하는 것). instance 를 -1 로 바꾼다.
    // 스케줄러는 빈 인스턴스 번호를 다시 쓰므로 옛 번호를 들고 있으면 새로 띄운 인스턴스와 엮인다
    void DetachScript(loom::Scheduler* sched, size_t index) {
        if (!IsLive(index)) {
            return;
        }
        ReleaseScript(sched, index);
        objects_[index].instance = -1;
    }

    // 살아 있는 오브젝트를 넣은 순서대로 Despawn 하고 모두 비운다. exit 가 새로 넣은 오브젝트도 Despawn 한다
    void DespawnAll(loom::Scheduler* sched) {
        for (size_t i = 0; i < objects_.size(); ++i) {
            Despawn(sched, i);
        }
        Clear();
    }

    // Despawn 없이 오브젝트와 번호 대응을 모두 버린다. 스케줄러가 바뀌어 번호가 처음부터 다시 매겨졌을 때 쓴다
    // (옛 번호로 새 스케줄러에 Despawn 하면 엉뚱한 인스턴스가 지워진다)
    void Clear() {
        objects_.clear();
        live_.clear();
        instanceToIndex_.clear();
    }

    // 빈 칸을 걷어 내고 남은 오브젝트를 넣은 순서대로 앞으로 당긴다. 순회·Tick 밖의 안전한 자리(방 전환 등)에서 부른다
    void Compact() {
        size_t write = 0;
        for (size_t read = 0; read < objects_.size(); ++read) {
            if (!live_[read]) {
                continue;
            }
            if (write != read) {
                objects_[write] = std::move(objects_[read]);
            }
            ++write;
        }
        objects_.erase(objects_.begin() + static_cast<std::ptrdiff_t>(write), objects_.end());
        live_.assign(write, 1);
        instanceToIndex_.assign(instanceToIndex_.size(), -1);
        for (size_t i = 0; i < objects_.size(); ++i) {
            Map(objects_[i].instance, i);
        }
    }

    T* Find(int instance) {
        const int index = IndexOf(instance);
        return index >= 0 ? &objects_[static_cast<size_t>(index)] : nullptr;
    }
    const T* Find(int instance) const {
        const int index = IndexOf(instance);
        return index >= 0 ? &objects_[static_cast<size_t>(index)] : nullptr;
    }
    T* Find(const loom::Scheduler& sched, loom::ObjectHandle handle) { return Find(sched.ResolveHandle(handle)); }
    const T* Find(const loom::Scheduler& sched, loom::ObjectHandle handle) const {
        return Find(sched.ResolveHandle(handle));
    }

    // 인스턴스 번호가 붙은 칸의 인덱스. 없거나 비운 칸이면 -1
    int IndexOf(int instance) const {
        if (instance < 0 || static_cast<size_t>(instance) >= instanceToIndex_.size()) {
            return -1;
        }
        return instanceToIndex_[static_cast<size_t>(instance)];
    }

    loom::ObjectHandle HandleOf(const loom::Scheduler& sched, size_t index) const {
        if (!IsLive(index) || objects_[index].instance < 0) {
            return loom::ObjectHandle::Null();
        }
        return sched.HandleOf(objects_[index].instance);
    }

    size_t Size() const { return objects_.size(); }  // 비운 칸을 포함한 칸 수
    bool Empty() const { return objects_.empty(); }
    bool IsLive(size_t index) const { return index < live_.size() && live_[index] != 0; }
    T& operator[](size_t index) { return objects_[index]; }
    const T& operator[](size_t index) const { return objects_[index]; }
    T& At(size_t index) { return objects_.at(index); }
    const T& At(size_t index) const { return objects_.at(index); }

    // 살아 있는 칸만 도는 반복자. deque 반복자 대신 인덱스를 들고 있어 도는 중에 뒤에 붙여도 무효화되지 않는다
    template <bool Const>
    class LiveIterator {
    public:
        using Table = std::conditional_t<Const, const ObjectTable, ObjectTable>;
        using value_type = T;
        using difference_type = std::ptrdiff_t;
        using reference = std::conditional_t<Const, const T&, T&>;

        LiveIterator() = default;
        LiveIterator(Table* table, size_t index, size_t end) : table_(table), index_(index), end_(end) { SkipVacant(); }

        reference operator*() const { return table_->objects_[index_]; }
        LiveIterator& operator++() {
            ++index_;
            SkipVacant();
            return *this;
        }
        void operator++(int) { ++*this; }
        bool operator==(const LiveIterator& other) const { return index_ == other.index_; }

    private:
        void SkipVacant() {
            while (index_ < end_ && !table_->live_[index_]) {
                ++index_;
            }
        }
        Table* table_ = nullptr;
        size_t index_ = 0;
        size_t end_ = 0;
    };

    LiveIterator<false> begin() { return {this, 0, objects_.size()}; }
    LiveIterator<false> end() { return {this, objects_.size(), objects_.size()}; }
    LiveIterator<true> begin() const { return {this, 0, objects_.size()}; }
    LiveIterator<true> end() const { return {this, objects_.size(), objects_.size()}; }

private:
    int Insert(T obj) {
        const size_t index = objects_.size();
        Map(obj.instance, index);
        objects_.push_back(std::move(obj));
        live_.push_back(1);
        return static_cast<int>(index);
    }

    // 스케줄러에서 인스턴스를 없애고 번호 대응을 지운다. exit 가 이 오브젝트를 찾을 수 있게 대응은 나중에 지운다
    void ReleaseScript(loom::Scheduler* sched, size_t index) {
        const int instance = objects_[index].instance;
        if (sched && instance >= 0) {
            sched->Despawn(instance);
        }
        if (instance >= 0 && static_cast<size_t>(instance) < instanceToIndex_.size() &&
            instanceToIndex_[static_cast<size_t>(instance)] == static_cast<int>(index)) {
            instanceToIndex_[static_cast<size_t>(instance)] = -1;
        }
    }

    void Map(int instance, size_t index) {
        if (instance < 0) {
            return;
        }
        const size_t inst = static_cast<size_t>(instance);
        if (inst >= instanceToIndex_.size()) {
            instanceToIndex_.resize(inst + 1, -1);
        }
        instanceToIndex_[inst] = static_cast<int>(index);
    }

    std::deque<T> objects_;
    std::vector<uint8_t> live_;         // objects_ 와 같은 길이. 0 이면 비운 칸
    std::vector<int> instanceToIndex_;  // 인스턴스 번호 -> objects_ 인덱스. 스케줄러 번호가 작고 촘촘해서 벡터로 둔다
};

namespace detail {

// 람다·함수 포인터의 반환 타입과 인자 타입(decay)
template <typename F>
struct Signature : Signature<decltype(&F::operator())> {};
template <typename C, typename R, typename... A>
struct Signature<R (C::*)(A...) const> {
    using Return = R;
    using Args = std::tuple<std::decay_t<A>...>;
};
template <typename C, typename R, typename... A>
struct Signature<R (C::*)(A...)> : Signature<R (C::*)(A...) const> {};
template <typename R, typename... A>
struct Signature<R (*)(A...)> {
    using Return = R;
    using Args = std::tuple<std::decay_t<A>...>;
};

template <typename T>
struct IsObjectTable : std::false_type {};
template <typename T>
struct IsObjectTable<ObjectTable<T>> : std::true_type {};

// 인스턴스 번호 -> 오브젝트 포인터 함수로 맞춘다. 테이블이면 그 Find 를 쓰고(테이블 참조를 잡는다), 아니면 그대로 쓴다
template <typename L>
auto MakeLookup(L&& lookup) {
    if constexpr (IsObjectTable<std::remove_cvref_t<L>>::value) {
        static_assert(std::is_lvalue_reference_v<L>, "ObjectTable lookup must be an lvalue");
        return [table = &lookup](int instance) { return table->Find(instance); };
    } else {
        return std::forward<L>(lookup);
    }
}

template <typename Find, typename F, typename R, typename Obj, typename... A>
int BindSelfAs(loom::Host& host, std::string name, Find find, F fn, std::type_identity<R>, std::tuple<Obj, A...>*,
               std::source_location where) {
    using Ret = std::decay_t<R>;
    return host.Bind(std::move(name),
                     [find = std::move(find), fn = std::move(fn)](loom::HostSelf self, A... args) mutable -> Ret {
                         auto* obj = find(self.id);
                         if (!obj) {
                             if constexpr (std::is_void_v<Ret>) {
                                 return;
                             } else {
                                 return Ret{};
                             }
                         }
                         return fn(*obj, args...);
                     },
                     nullptr, where);
}

}  // namespace detail

// self 동사(괄호로 부르는 전역 호스트 함수)를 건다. fn(T& 오브젝트, 인자...) 로 쓰면 부른 스크립트 인스턴스의 오브젝트를
// lookup(테이블, 또는 인스턴스 번호 -> 포인터 함수)으로 찾아 넘긴다. 찾지 못하면(스크립트 밖 호출, 테이블에 없는 인스턴스)
// fn 을 부르지 않고 반환형의 기본값을 돌려준다. 멈추는 함수(Wait*)는 대기 중에 번호로 다시 찾아야 하므로 이 도우미를 쓰지 않는다.
// 등록 자리(HostFunction::source)는 이 도우미를 부른 자리다
template <typename Lookup, typename F>
int BindSelf(loom::Host& host, std::string name, Lookup&& lookup, F fn,
             std::source_location where = std::source_location::current()) {
    using Sig = detail::Signature<std::decay_t<F>>;
    static_assert(std::tuple_size_v<typename Sig::Args> >= 1, "BindSelf 함수는 첫 인자로 오브젝트를 받아야 한다");
    return detail::BindSelfAs(host, std::move(name), detail::MakeLookup(std::forward<Lookup>(lookup)), std::move(fn),
                              std::type_identity<typename Sig::Return>{}, static_cast<typename Sig::Args*>(nullptr), where);
}

// object 속성(obj.Name)을 건다. get(const T& 오브젝트) 의 반환이 속성 값이다. 핸들을 인스턴스 번호로 풀어 lookup 으로 찾고,
// 찾지 못하면(사라진 핸들, 테이블에 없는 인스턴스) 런타임 오류다. Despawn 의 exit 안에서는 Core 가 자기 핸들도 무효로 본다.
// 등록 자리(HostFunction::source)는 이 도우미를 부른 자리다
template <typename Lookup, typename F>
int BindObjectProperty(loom::ScriptRuntime& runtime, std::string name, Lookup&& lookup, F get,
                       std::source_location where = std::source_location::current()) {
    using Sig = detail::Signature<std::decay_t<F>>;
    using R = std::decay_t<typename Sig::Return>;
    static_assert(std::tuple_size_v<typename Sig::Args> == 1, "속성 함수는 오브젝트 하나만 받아야 한다");
    static_assert(loom::HostTypeTraits<R>::kCanReturn, "호스트 함수가 돌려줄 수 없는 타입이다");
    std::string message = "유효하지 않은 object 핸들의 " + name + " 에 접근했다";
    loom::HostFunction entry{
        std::move(name),
        {loom::HostType::Object},
        false,
        loom::HostTypeTraits<R>::kType,
        [&runtime, find = detail::MakeLookup(std::forward<Lookup>(lookup)), get = std::move(get),
         message = std::move(message)](loom::HostCall& call, std::string& error) -> bool {
            const loom::Scheduler* sched = runtime.Scheduler();
            const loom::ObjectHandle target =
                call.args[0].type == loom::ValueType::Handle ? call.args[0].handle : loom::ObjectHandle::Null();
            auto* obj = sched ? find(sched->ResolveHandle(target)) : nullptr;
            if (!obj) {
                error = message;
                return false;
            }
            call.result = loom::HostTypeTraits<R>::ToValue(get(*obj), call.strings);
            return true;
        },
    };
    entry.objectMember = true;
    entry.property = true;
    return runtime.Host().Add(std::move(entry), nullptr, where);
}

}  // namespace loom
