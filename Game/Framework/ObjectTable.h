#pragma once

// 스크립트 인스턴스와 게임 오브젝트(값 구조체)를 짝지어 수명·조회·순회를 맡는다. 헤드리스(raylib 없음)라
// 시뮬레이션과 테스트가 같이 쓴다. 오브젝트의 필드는 게임이 정하고, 테이블은 아래 계약만 본다

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "Loom/Host.h"
#include "Loom/Scheduler.h"
#include "Loom/ScriptRuntime.h"
#include "Loom/Value.h"

namespace framework {

// ObjectTable 에 넣는 게임 오브젝트의 계약. 상속 없이 이 세 필드를 가진 값 구조체면 된다.
// instance 는 테이블이 채운다(스크립트가 없으면 -1). x·y 는 공통 속성 Pos 가 읽는 월드 좌표다
template <typename T>
concept TableObject = std::movable<T> && std::same_as<decltype(T::instance), int> &&
                      std::same_as<decltype(T::x), float> && std::same_as<decltype(T::y), float>;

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
        ReleaseScript(sched, index);
        live_[index] = 0;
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

// object 핸들의 월드 좌표를 찾는다. 게임이 자기 오브젝트(플레이어, 테이블들)를 차례로 찾아 돌려준다. 못 찾으면 nullopt
using ObjectPosResolver = std::function<std::optional<loom::Vec2>(loom::ObjectHandle)>;

// 게임들이 같은 이름·시그니처로 쓰는 object 공통 속성 Pos(vec2)·IsAlive(bool)를 건다.
// 등록 순서가 호스트 시그니처 순서이므로 게임은 이 함수를 호스트 등록의 늘 같은 자리에서 부른다
inline void RegisterCommonObjectHost(loom::ScriptRuntime& runtime, ObjectPosResolver resolvePos) {
    loom::Host& host = runtime.Host();
    loom::HostFunction pos{
        "Pos",
        {loom::HostType::Object},
        false,
        loom::HostType::Vec2,
        [resolve = std::move(resolvePos)](loom::HostCall& call) -> std::optional<std::string> {
            const loom::ObjectHandle target =
                call.args[0].type == loom::ValueType::Handle ? call.args[0].handle : loom::ObjectHandle::Null();
            const std::optional<loom::Vec2> p = resolve(target);
            if (!p) {
                return std::string("유효하지 않은 object 핸들의 Pos 에 접근했다");
            }
            call.result = loom::Value::Vec2(*p);
            return std::nullopt;
        },
    };
    pos.objectMember = true;
    pos.property = true;
    host.Add(std::move(pos));

    host.ObjectProperty("IsAlive", [&runtime](loom::ObjectHandle target) -> bool {
        const loom::Scheduler* sched = runtime.Scheduler();
        return sched && sched->IsAlive(target);
    });
}

}  // namespace framework
