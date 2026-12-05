# 오브젝트 핸들

코드: [`Include/Loom/Value.h`](../Include/Loom/Value.h)(`ObjectHandle`), [`Source/Loom/Scheduler.cpp`](../Source/Loom/Scheduler.cpp)(`HandleOf`, `ResolveHandle`, `SendEvent`),
[`Source/Loom/CompilerDetail.h`](../Source/Loom/CompilerDetail.h)(`StaticType::Object`), [`Source/Loom/CompilerExpr.cpp`](../Source/Loom/CompilerExpr.cpp)(`ExprKind::Self`), [`Source/Loom/Vm.cpp`](../Source/Loom/Vm.cpp)(`Op::Self`).
테스트: `Tests/Compiler/handles.loom`, `Tests/Tracks/handles.loom`, `Tests/CoreRuntimeTests.cpp`(`Api/object_handles`).

## 개념

스크립트 인스턴스가 다른 인스턴스를 가리키고 이벤트를 보내려면 `object` 타입의 **오브젝트 핸들**을 쓴다.

```
script Ping {
    object partner = nil;

    initial state Idle {
        on Start(object target) {
            partner = target;
            SendTo(partner, "Echo", self);
        }
    }
}
```

- **`object` 타입**: 인스턴스 핸들을 담는 정적 타입이다. 기본값은 빈 핸들(`nil`)이다
- **`self`**: 현재 스크립트 인스턴스 자신의 핸들(`Op::Self`)이다. 스크립트 밖(`main`이나 자유 함수)에서 쓰면 컴파일 오류다
- **`nil` 비교·대입**: `object` 변수·필드·인자·삼항에 `nil`을 넣거나 `==`/`!=`로 비교할 수 있다. 빈 핸들과 `nil`은 같다

## 세대 번호와 슬롯 재사용

`ObjectHandle`은 32비트 슬롯 번호(`id`)와 32비트 세대 번호(`generation`)로 이루어진다. `generation == 0`이면 빈 핸들이다.

- `Scheduler`는 파괴된(`Despawn`) 인스턴스 슬롯을 `Sweep`에서 비워 두고, 다음 `SpawnScript` 때 가장 앞 빈 슬롯을 재사용하면서 `generation`을 1 올린다. 넘쳐서 0 이 되면 1 로 건너뛴다
- `ResolveHandle`은 슬롯이 살아 있고 `slot.generation == handle.generation`일 때만 유효한 인스턴스 번호를 돌려준다. 파괴된 인스턴스의 옛 핸들은 슬롯이 재사용된 뒤에도 무효다

## 호스트와 이벤트 연동

- C++ 호스트 바인딩(`Host::Bind`, `Host::Property`, `Host::ObjectBind`, `Host::ObjectProperty`)에서 `loom::ObjectHandle`이 `HostType::Object`로 매핑된다
- `Host::ObjectProperty("Hp", ...)`·`Host::ObjectBind("Damage", ...)`로 `object` 핸들의 `.` 속성(`self.Hp`, `ally.IsAlive`)과 메서드(`ally.Send(...)`)를 등록한다
- `HostSelf::handle`과 `HostCall::selfHandle`로 호출한 트랙의 인스턴스 핸들을 바로 받을 수 있다
- `Scheduler::SendEvent(ObjectHandle, ...)`는 핸들이 무효이면 `SendStatus::Error`를 돌려준다
- 테스트 호스트는 `IsAlive`, `Id`, `SameAs`, `Send`, `WaitPing`을 `object` 멤버로 제공한다

## 오류

| 오류 | 언제 |
|---|---|
| `self 는 스크립트 안에서만 쓸 수 있다` | 컴파일. 스크립트 밖(`main`, 자유 함수)에서 `self`를 쓸 때 |
| `object 에 없는 멤버다: X` / `object 에 없는 메서드다: X` | 컴파일. 등록되지 않은 `object` 속성·메서드 접근 |
| `속성은 괄호 없이 읽는다: X` / `메서드는 괄호를 붙여 불러야 한다: X` | 컴파일. `object` 속성에 괄호를 붙이거나 메서드에 괄호를 생략할 때 |
| `계산할 수 없다: object + int` | 컴파일. `object`에 산술·대소 비교 등을 쓸 때 |
| `nil 로는 var 의 타입을 정할 수 없다` | 컴파일. `var x = nil;` |
| `없는 인스턴스다: #id:gen` | 보낼 때. 무효하거나 이미 파괴된 `ObjectHandle`로 `Scheduler::SendEvent`를 부를 때 |
