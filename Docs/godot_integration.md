# Godot 통합 (GDExtension) 설계

상태: 설계(미구현). 코드는 아직 없고, 이 문서는 구현의 기준이다. 구현하면서 이 문서를 현재 상태로 고쳐 쓴다.

관련 코드: [`Include/Loom/Host.h`](../Include/Loom/Host.h)(`Host`, `FastHostCallback`, `WaitResult`), [`Include/Loom/Scheduler.h`](../Include/Loom/Scheduler.h),
[`Include/Loom/ScriptRuntime.h`](../Include/Loom/ScriptRuntime.h), [`Framework/ObjectTable.h`](../Framework/ObjectTable.h)(`ObjectTable`, `BindSelf`, `BindObjectProperty`),
[`Framework/WorldSpace.h`](../Framework/WorldSpace.h). 관련 문서: [`host.md`](host.md), [`scheduler.md`](scheduler.md), [`handles.md`](handles.md), [`events.md`](events.md), [`editor.md`](editor.md), [`serialization.md`](serialization.md).

## 범위와 원칙

| 항목 | 정한 것 |
|---|---|
| 통합 방식 | GDExtension 노드 하나(`LoomWorld`)가 Loom 런타임과 World 를 품는다. `ScriptLanguageExtension` 으로 Godot 스크립트 언어를 만들지 않는다. `.loom` 은 노드에 붙는 스크립트가 아니라 World 엔티티의 스크립트다 |
| 게임 로직 소유 | 직접 구현한 C++ World 가 엔티티(값 구조체)와 규칙을 갖는다. Loom 스크립트는 호스트 함수를 거쳐 World 만 다루고, Godot 노드·`Variant`·`Object` 를 직접 보지 않는다 |
| 위임 | 충돌 해소(`move_and_slide`), 길찾기(`NavigationAgent`), 애니메이션 재생(`AnimationPlayer`), 겹침 감지(`Area`)는 Godot 에 맡긴다. 엔티티마다 프록시 노드를 두고 `PlayAnim`·`MoveSlide` 같은 얇은 호스트 함수로 감싼다 |
| 결정성 | 월드 전체의 결정성은 포기한다(물리 결과·시그널 도착 순서는 Godot 이 정한다). 대신 이 통합이 직접 도는 반복(엔티티 순회, 이벤트 큐 처리)은 넣은 순서로 돌아 같은 입력이면 최대한 같은 순서가 되게 한다. Loom 스케줄러 자체의 결정성은 그대로다 |
| 스레드 | 새 스레드를 쓰지 않는다. Loom 틱·World·프록시 조작은 모두 Godot 메인 스레드의 `_physics_process` 안에서 돈다. `WorkerThreadPool` 을 쓰지 않는다 |
| 첫 대상 | 2D(`CharacterBody2D`, `NavigationAgent2D`, `AnimationPlayer`, `Area2D`). 좌표는 `WorldSpace.h` 규약(월드 픽셀, +y 아래, 충돌 모양 가운데 기준, 초당 비율)이 Godot 2D 와 맞는다. 3D 는 같은 구조에 3D 클래스와 `Vec3` 를 쓰되, 미터·+y 위 좌표 규약을 따로 정한 뒤 시작한다 |

## 계층과 폴더

기존 3계층에서 2계층(raylib 프레임워크) 자리에 Godot 어댑터가 들어간다. 핵심은 **World 를 godot-cpp 없이 빌드되는 헤드리스 라이브러리로 두는 것**이다.
World 는 프록시의 상태를 비춘 거울(`ProxyState`)을 읽고 프록시에 줄 요청(`ProxyIntent`)을 쓸 뿐이고, Godot API 호출은 전부 어댑터가 한다.

```mermaid
flowchart TD
    Ext["loom_godot (GDExtension, godot-cpp)<br/>LoomWorld 노드 · 프록시 어댑터 · 스크립트 로더 · 에디터 내보내기 플러그인"] --> World
    World["<게임>_world (헤드리스 C++)<br/>엔티티 · 규칙 · 호스트 등록 · 이벤트 큐 · ProxyState/ProxyIntent"] --> Core["Loom::Core + loom_runtime"]
    World --> FW["Framework 헤드리스 헤더<br/>ObjectTable · WorldSpace"]
    Dump["<게임>_world_dump (CLI)<br/>--dump-host · 헤드리스 테스트"] --> World
    Ext --> GodotCpp["godot-cpp"]
```

| 대상 | 내용 | 의존 |
|---|---|---|
| `Godot/Adapter/` → `loom_godot_adapter` | 게임 공통 어댑터: `LoomWorld` 노드 바탕, 프록시 등록·해석, 시그널 연결, `.loom` 로더, `StringName` 캐시, 내보내기 플러그인 | godot-cpp, `Loom::Core`, `loom_runtime` |
| `Game/<게임>/World/` → `<게임>_world` | 게임 World. 기존 `*_sim` 라이브러리와 같은 위치·성격 | `Loom::Core`, `loom_runtime`, `Framework/` 헤드리스 헤더 |
| `Game/<게임>/Extension/` → `<게임>_godot` | 게임 GDExtension 진입점(`register_types`). 어댑터와 World 를 묶는다. 게임 전용 프록시 동작이 있으면 여기 둔다 | 위 둘 |
| `Game/<게임>/Project/` | Godot 프로젝트(`project.godot`, `host_manifest.json`, `scripts/`, 프록시 씬) | - |

이렇게 나누면 얻는 것:

- `host_manifest.json` 을 기존 게임과 같은 방식(`<게임>_world_dump --dump-host`, `build.bat`)으로 Godot 없이 갱신한다
- World 규칙을 가짜 어댑터(속도를 그대로 적분하는 거울)로 틱 단위 헤드리스 테스트한다. 이 테스트는 결정적이다
- 호스트 함수 핫 패스가 Godot API 를 부르지 않으므로 `FastHostCallback` 경로에 그대로 올라간다(아래 "자주 쓰는 호출")

## 엔티티와 프록시

엔티티는 `ObjectTable<T>` 에 넣는 값 구조체다(`int instance` 필드, ECS·상속 없음). 프록시 관련 필드는 하위 `struct` 로 묶는다.

```cpp
// 프록시 노드 하나에 대한 거울과 요청. World 는 이것만 읽고 쓴다. Godot 호출은 어댑터가 틱의 정해진 단계에서만 한다
struct ProxyLink {
    uint64_t body = 0;   // godot::ObjectID 값(CharacterBody2D). 0 이면 아직 없다(생성 대기)
    uint64_t nav = 0;    // NavigationAgent2D. 없으면 0
    uint64_t anim = 0;   // AnimationPlayer. 없으면 0
    bool lost = false;   // 프록시가 바깥에서 지워졌다. 다음 틱 처음에 World 가 엔티티를 정리한다
};

struct ProxyState {      // SyncIn·Apply 가 프록시에서 읽어 채운다. 스크립트가 읽는 값의 원본
    loom::Vec2 pos;      // global_position. 진짜 위치는 늘 프록시 쪽이다
    loom::Vec2 velocity; // move_and_slide 가 남긴 velocity
    bool onFloor = false, onWall = false, onCeiling = false;
};

struct ProxyIntent {     // 호스트 함수가 쓰고 Apply 가 소비한다
    loom::Vec2 velocity;            // MoveSlide 가 정한 속도. 다시 정할 때까지 유지한다
    std::optional<loom::Vec2> teleport;
    AnimRequest anim;               // 아래 "애니메이션"
    NavRequest nav;                 // 아래 "내비게이션"
};

struct Enemy {
    int instance = -1;   // ObjectTable 계약
    ProxyLink proxy;
    ProxyState state;
    ProxyIntent intent;
    AsyncOps ops;        // 진행 중인 비동기 요청의 완료 기록(아래)
    Combat combat;       // 게임 규칙 필드
};
```

### 위치 권한

- **진짜 위치는 `move_and_slide` 가 끝난 프록시의 `global_position` 이다.** World 와 스크립트는 `state.pos` 로 읽기만 한다
- 스크립트는 위치를 직접 쓰지 못한다. 옮기는 길은 둘뿐이다: `MoveSlide(velocity)`(물리를 거침), `Teleport(pos)`(Apply 에서 `global_position` 을 쓰고 거울을 바로 갱신)
- 거울은 두 번 채운다. 틱 처음 `SyncIn` 에서 모든 프록시를 읽고(움직이는 발판, GDScript·에디터가 옮긴 경우를 잡는다), Apply 에서 그 엔티티의 `move_and_slide` 직후에 다시 읽는다
- World 의 C++ 규칙(맞음 판정 등)도 거울을 읽는다. Godot 에 위치를 묻는 코드는 어댑터의 SyncIn·Apply 두 곳뿐이다
- 충돌 모양은 프록시 원점 가운데에 둔다. 그래야 `global_position` 이 `WorldSpace.h` 의 "충돌 모양 가운데" 기준과 같다. 어댑터가 프록시를 등록할 때 모양 오프셋이 0 이 아니면 경고한다

### 수명과 ObjectID

| 상황 | 순서 |
|---|---|
| 스크립트·C++ 가 엔티티를 만든다 | `ObjectTable::Spawn`(스케줄러 인스턴스 생성, enter 는 다음 틱) → 엔티티는 `proxy.body == 0` 인 생성 대기 상태로 들어가고 `state.pos` 는 스폰 인자로 채운다 → 같은 틱 Apply 단계에서 어댑터가 프록시 씬을 `instantiate`·`add_child` 하고 `ObjectID` 를 기록하고 시그널을 잇는다 |
| 에디터에 배치한 프록시 | 프록시 씬 루트에 `loom_script`(스크립트 이름) 메타데이터를 둔다. `LoomWorld` 가 준비될 때 자식 트리를 트리 순서로 훑어 엔티티를 만들고 그 노드를 프록시로 입양한다 |
| 스크립트·C++ 가 엔티티를 없앤다 | 호스트 함수는 `pendingDespawn` 만 표시한다 → 틱(`runtime.Tick()`)이 끝난 뒤 World 가 넣은 순서대로 `ObjectTable::Despawn` → exit 가 돈다(이때 프록시는 아직 살아 있어 exit 의 호스트 함수가 쓸 수 있다) → 시그널 연결을 끊고 `queue_free` |
| 프록시가 바깥에서 지워진다(GDScript `queue_free`, 씬 교체) | 프록시의 `tree_exiting` 시그널이 `proxy.lost` 를 기록한다 → 다음 틱 처음에 World 가 엔티티를 Despawn(또는 게임이 정하면 `DetachScript`) |
| 스크립트 다시 읽기 | 지금 샘플과 같이 월드 리셋이다. 모든 프록시를 지우고 `ObjectTable::Clear` 뒤 다시 만든다 |

규칙:

- **노드 포인터를 멤버로 들고 있지 않는다.** `ObjectID` 만 저장하고 쓸 때마다 `ObjectDB::get_instance(id)` 로 풀고 `Object::cast_to` 로 맞춘다. 풀리지 않으면 지워진 것이다. 이 조회는 상수 시간 슬롯 확인이라 틱마다 해도 된다(구현 전 프로파일러로 확인)
- 한 단계 안에서 풀어 둔 포인터를 이어 쓰는 것은, 그 사이에 사용자 GDScript 로 이어지는 Godot 호출(시그널을 내는 호출)이 없을 때만 한다
- **시그널 콜백에는 엔티티 키를 묶는다.** `callable_mp(world, &LoomWorld::OnAnimFinished).bind(key)` 의 `key` 는 `(월드 세대, ObjectHandle.id, ObjectHandle.generation)` 을 하나의 `int64` 로 묶은 값이다. 콜백은 `Scheduler::ResolveHandle` 과 `ObjectTable::Find` 로 엔티티를 찾고, 월드 세대가 다르거나 핸들이 무효면 버린다. 핸들 세대 번호가 슬롯 재사용을 막고([`handles.md`](handles.md)), 월드 세대가 리셋 직후 `queue_free` 가 끝나지 않은 옛 프록시의 시그널을 막는다
- 엔티티 하나에 프록시 하나다. 여러 엔티티가 노드 하나를 공유하지 않는다

## 한 틱: `_physics_process` 안의 순서

Loom 틱은 `LoomWorld::_physics_process` 에서 Godot 물리 틱마다 한 번 돈다. `delta` 는 쓰지 않고 틱으로 잰다.
한 프레임에 물리 틱이 여러 번 돌면 Loom 틱도 그만큼 돈다.

- 시작할 때 `Engine::get_physics_ticks_per_second()` 가 모듈을 컴파일한 틱 레이트(`LoadSource`·`LoadUnits` 의 `tickRate`, `WorldSpace.h` 의 `kTickRate`)와 같은지 보고, 다르면 오류를 내고 돌지 않는다. `wait 0.5s`·`Seconds()` 가 컴파일 타임에 틱 수로 바뀌기 때문이다
- 프록시 노드는 자기 `_physics_process` 를 쓰지 않는다. 움직임은 `LoomWorld` 가 엔티티 순서대로 몬다
- `LoomWorld` 의 `process_physics_priority` 를 카메라·UI 같은 다른 노드보다 앞으로 둔다. 그래야 그 노드들이 이번 틱의 결과를 본다

```
LoomWorld::_physics_process
 1. Inbox      지난 물리 단계 뒤로 쌓인 기록(충돌·프록시 소실·회피 속도)을 넣은 순서대로 꺼낸다.
               죽은 엔티티 것은 버리고, 남은 것을 Scheduler::SendEvent 로 보내거나 World 가 처리한다
 2. Input      입력·GDScript 가 보낸 이벤트를 SendEvent 로 보낸다
 3. SyncIn     엔티티 순서대로 프록시를 풀어 ProxyState 를 채운다. 풀리지 않으면 proxy.lost
 4. Tick       runtime.Tick(). 쌓인 이벤트 처리 → update → 트랙. 호스트 함수는 거울을 읽고 Intent 를 쓴다.
               멈춘 호스트 함수의 poll 은 AsyncOps 기록만 본다
 5. Lifecycle  pendingDespawn 처리(exit 를 돈다) → 생성 대기 엔티티의 프록시 instantiate·add_child
 6. Apply      엔티티 순서대로:
                 애니 요청 적용(play/stop) → AnimationPlayer::advance(틱 길이)
                 내비 요청 적용 → 다음 경로점으로 원하는 속도 계산
                 teleport 또는 velocity → move_and_slide → ProxyState 다시 읽기 → 미끄럼 충돌을 Inbox 에
 7. Free       Despawn 한 엔티티의 프록시 queue_free
(Godot 물리 서버 단계: Area 겹침 시그널 → 콜백이 Inbox 에 넣는다 → 다음 틱 1 에서 처리)
```

- [`scheduler.md`](scheduler.md) 의 "스크립트 다음에 월드" 순서 그대로다. 스크립트가 낸 요청은 같은 틱의 Apply 에서 반영되고, 그 결과는 다음 틱의 스크립트가 본다
- **`runtime.Tick()` 동안 Godot API 를 부르지 않는다.** 호스트 함수는 Intent 만 쓴다. 그래서 틱 도중에 사용자 GDScript 로 이어지는 시그널이 생기지 않고, 스케줄러가 재진입되지 않는다. 예외는 `onCancel` 이다(아래). `onCancel` 도 Intent·기록만 고치게 하는 것이 기본이다
- `MoveSlide` 를 호스트 함수 안에서 바로 `move_and_slide` 로 부르지 않는다. 그러면 결과가 트랙 실행 순서에 따라 달라지고, 한 틱에 여러 번 부르면 여러 번 움직인다. 한 틱 늦게 보이는 대신 엔티티마다 한 틱에 정확히 한 번 움직인다
- `AnimationPlayer` 는 `callback_mode_process` 를 수동(MANUAL)으로 두고 Apply 가 `advance` 한다. 애니 시간이 Loom 틱에 묶이고(히트스톱 때 멈추기도 쉽다), `animation_finished` 가 Apply 안에서 정해진 엔티티 순서로 난다. 다른 모드로 두면 Godot 이 언제 진행할지가 `LoomWorld` 와 따로 놀아 완료가 한 틱 흔들린다

## 비동기 완료: 시그널 → Loom 코루틴 재개

멈추는 호스트 함수(`Wait*`)는 Loom 의 기존 계약을 그대로 쓴다. `BindWait` 가 `WaitResult::Pending(poll, onCancel)` 을 돌려주면 트랙이 `HostWaiting` 으로 멈추고,
스케줄러가 틱마다 `poll` 을 부른다. `poll` 은 묻기만 하고 월드를 바꾸지 않는다([`host.md`](host.md) "멈추는 호스트 함수").
Godot 시그널은 이 `poll` 이 볼 **완료 기록**을 채우는 역할만 한다.

```cpp
// 엔티티 하나의 비동기 요청 기록. 요청마다 일련번호를 매겨 끝난 옛 요청의 시그널이 새 요청을 끝내지 못하게 한다
struct AsyncOp {
    uint32_t serial = 0;      // 지금 요청의 번호. 새 요청마다 1 씩 올린다
    uint32_t doneSerial = 0;  // 시그널이 끝났다고 기록한 요청 번호. serial 과 같으면 끝났다
    int64_t result = 0;       // 돌려줄 값(내비: 도착 1, 갈 수 없음 0)
};
struct AsyncOps {
    AsyncOp anim;
    AsyncOp nav;
};
```

흐름(`WaitAnim("attack")`):

1. 호스트 함수가 이름을 검사하고(아래 애니 표) `intent.anim` 에 재생을 요청하고 `ops.anim.serial` 을 올린다. 번호를 잡아 둔 `poll` 을 돌려준다
2. Apply 가 `play` 하고 `advance` 한다. 애니가 끝나면 `animation_finished(name)` 콜백이 이름이 지금 요청과 같을 때 `doneSerial = serial` 을 쓴다. 다른 애니로 바뀌면(`current_animation_changed`) 지금 요청을 끝난 것으로 쓴다(LoomZero `WaitAnim` 과 같은 "다른 태그로 바뀌면 끝" 규칙)
3. 다음 틱 Tick 에서 스케줄러가 `poll` 을 부르면 `doneSerial == 잡아 둔 번호` 라서 true, 트랙이 이어 돈다

```cpp
host.BindWait("WaitAnim(name)", [this](loom::HostSelf self, std::string_view name) -> loom::WaitResult<> {
    Entity* e = FindEntity(self.id);
    if (e == nullptr || e->proxy.anim == 0) {
        return loom::WaitResult<>::Done();                  // 애니 없는 엔티티는 기다리지 않는다
    }
    const AnimInfo* info = e->animTable.Find(name);
    if (info == nullptr) return loom::WaitResult<>::Fail("애니메이션 " + std::string(name) + " 이 없다");
    if (info->loops) return loom::WaitResult<>::Fail("반복 애니메이션 " + std::string(name) + " 은 기다릴 수 없다");
    const uint32_t serial = RequestAnim(*e, *info);         // Intent 에 쓰고 serial 을 올린다
    const int id = self.id;                                 // 대기 중에 엔티티가 사라질 수 있어 번호로 다시 찾는다
    return loom::WaitResult<>::Pending(
        [this, id, serial] {
            const Entity* w = FindEntity(id);
            return w == nullptr || w->ops.anim.doneSerial == serial || w->ops.anim.serial != serial;
        },
        [this, id, serial] {
            if (Entity* w = FindEntity(id); w != nullptr && w->ops.anim.serial == serial) {
                w->intent.anim = AnimRequest::Release();    // 덮어쓰기를 푼다. 실제 stop 은 Apply 가 한다
            }
        });
});
```

규칙:

- **시그널 콜백은 기록만 쓴다.** 스케줄러를 부르지 않고(`SendEvent` 도 Inbox 를 거친다), 엔티티를 만들거나 지우지 않고, Godot 상태를 바꾸지 않는다. 콜백이 Apply 안(애니 `advance`, `get_next_path_position`)에서 동기로 불려도, 물리 서버 단계에서 불려도 안전하다
- `poll` 은 C++ 기록만 본다. Godot 에 묻지 않는다
- 엔티티나 프록시가 사라지면 `poll` 은 끝난 것으로 본다(LoomZero `WaitMoveTo` 와 같다). 실패를 스크립트에 알려야 하는 대기는 값을 돌려준다(`WaitNavTo` 가 `bool`)
- `onCancel`(go·watch·이벤트 재시작·Despawn 으로 끊김)은 `runtime.Tick()` 안이나 Lifecycle 의 Despawn 안에서 불린다. Intent 를 되돌리는 것까지만 한다. 일련번호를 비교해 자기 요청일 때만 되돌린다
- 이미 끝난 일이면(이미 그 자리, 길이 0 애니) `Done` 을 돌려 멈추지 않는다

### 애니메이션

| 호스트 함수 | 동작 |
|---|---|
| `PlayAnim(name)` | 재생을 요청한다. 반복 여부는 애니 리소스 설정을 따른다. 기다리지 않는다 |
| `WaitAnim(name)` | 재생하고 끝나거나 다른 애니로 바뀔 때까지 멈춘다. 반복 애니면 런타임 오류 |
| `StopAnim()` | 스크립트 재생을 풀어 기본 애니로 돌린다 |

- 프록시를 등록할 때 `AnimationPlayer::get_animation_list` 로 이름·반복 여부·길이를 읽어 엔티티의 `animTable` 에 둔다(같은 프록시 씬끼리 공유). 이름 검사는 이 표로 해서 호스트 함수가 Godot 을 부르지 않는다. 없는 이름은 런타임 오류다
- `AnimationTree` 상태 머신은 쓰지 않는다. 상태는 Loom 스크립트가 갖는다

### 내비게이션

| 호스트 함수 | 동작 |
|---|---|
| `WaitNavTo(pos, speed) → bool` | 목표를 정하고 도착하면 true, 갈 수 없으면 false 를 돌려준다 |
| `WaitMoveTo(pos, speed) → bool` | 길찾기 없이 곧게 `move_and_slide` 로 간다. 막혀서 정해진 틱 동안 진척이 없으면 false |
| `StopNav()` | 진행 중인 이동을 끝내고 속도를 0 으로 둔다 |

- Apply 에서 `target_position` 을 바꾸고, 활성 내비가 있으면 `get_next_path_position()` 으로 원하는 속도를 정해 `move_and_slide` 에 쓴다
- `navigation_finished`(도착), 경로 계산 뒤 `is_target_reachable()` 이 거짓(갈 수 없음)을 `ops.nav` 에 기록한다. 시그널이 `get_next_path_position()` 호출 안에서 동기로 나도 콜백은 기록만 쓰므로 괜찮다
- 회피(avoidance)를 켜면 `velocity_computed` 가 뒤늦게 온다. 받은 안전 속도는 Inbox 를 거쳐 엔티티에 두고 다음 틱 Apply 의 `move_and_slide` 에 쓴다(한 틱 지연)
- 대기 시간 상한은 스크립트가 `watch`·`wait` 로 건다. 호스트 함수에 시간 인자를 두지 않는다

## 충돌: 시그널 → 이벤트 큐 → 다음 틱

| 출처 | 받는 곳 |
|---|---|
| `Area2D` 의 `body_entered`·`body_exited`·`area_entered`(감지 영역, 공격 판정) | 시그널 콜백이 Inbox 에 넣는다 |
| `move_and_slide` 뒤 `get_slide_collision` | Apply 가 Inbox 에 넣는다 |
| 프록시 `tree_exiting` | `proxy.lost` 기록과 Inbox |

```cpp
// 다음 틱 처음에 처리할 바깥 일 하나. 받은 순서대로 쌓는다
struct InboxRecord {
    InboxKind kind;          // Touched, Untouched, SlideHit, ProxyLost, NavVelocity
    int64_t self;            // 엔티티 키(월드 세대 + 핸들)
    int64_t other;           // 상대 엔티티 키. 엔티티가 아닌 상대(지형)면 0
    loom::Vec2 point, normal;
};
```

- 콜백은 상대 노드에서 엔티티 키를 찾는다(프록시를 등록할 때 노드 메타데이터에 키를 둔다). 키가 없는 노드(지형, Loom 밖 노드)는 `other = 0` 이다
- 틱 처음 Inbox 단계에서 넣은 순서대로 꺼내 두 쪽이 다 살아 있는지 핸들로 확인하고, 같은 틱에 같은 쌍의 들어옴·나감이 겹치면 마지막 것만 남긴다. 그다음 `SendEvent(self, "Touched", {other 핸들})` 처럼 이벤트로 바꾼다. 스케줄러가 이벤트를 틱 처음에 처리하므로 같은 틱 Tick 에서 핸들러가 돈다
- 다음 틱으로 미루는 까닭: 물리 서버의 겹침 시그널은 쿼리를 비우는 도중에 나서 그 자리에서 충돌 오브젝트를 만들거나 지울 수 없고, Apply 중에 난 기록을 바로 처리하면 엔티티 순회 도중에 엔티티가 사라진다. 월드가 바뀌는 곳을 틱 처음 한 곳으로 모은다
- 데미지 같은 규칙은 이벤트를 받은 스크립트가 아니라 World C++ 가 Inbox 단계에서 먼저 계산해도 된다(LoomZero 의 `WaitAttack` 처럼 판정은 C++, 반응은 스크립트)

## 자주 쓰는 호출: `FastHostCallback` 경로

VM 은 `HostFunction::fastCallback` 이 있으면 `std::function` 없는 `FastHostCall` 로 부른다(`Vm.cpp` `CallHost`). `Host::Bind`·`Property`·`ObjectBind`·`ObjectProperty`·`framework::BindSelf`·`framework::BindObjectProperty` 가 만드는 항목은 모두 이 경로다. `BindWait` 와 `HostCallback` 을 직접 채운 `Add` 는 느린 경로(`HostCall`)다.

| 호출 | 경로 | 하는 일 |
|---|---|---|
| `Pos`, `Velocity`, `OnFloor`, `OnWall`(자기·`object` 속성) | 빠름 | 거울(`ProxyState`) 읽기 |
| `MoveSlide(velocity)`, `Teleport(pos)`, `Face(dir)` | 빠름 | Intent 쓰기 |
| `PlayAnim(name)`, `StopAnim()` | 빠름 | `animTable` 검사, Intent 쓰기 |
| 게임 규칙(`Hp`, `Damage`, `PlayerPos` 등) | 빠름 | World 값 구조체 읽기·쓰기 |
| `Wait*` | 느림(멈출 수 있어 `waitUntil`·`onCancel` 이 필요) | 요청 시작, `WaitResult::Pending` |

빠른 경로를 지키는 규칙:

- **콜백은 Godot API 를 부르지 않는다.** 거울과 Intent 만 만진다. 그래서 `godot::String`·`StringName` 변환, `ObjectDB` 조회, 가상 호출이 핫 패스에 없다
- 캡처는 `World*` 하나(또는 `ObjectTable&` 참조)로 둔다. `FastHostCallback::kBufferSize`(64바이트) 안이라 힙 할당 없이 들어간다
- 엔티티는 `call.self` 로 `ObjectTable` 의 번호표(벡터)에서 찾는다. 해시 조회가 없다. `object` 멤버는 `ResolveHandle` 한 번을 더한다
- 실패를 런타임 오류로 내야 하면 `framework::BindObjectProperty` 처럼 `HostFunction` 을 직접 채우되 `callback` 대신 `fastCallback` 에 넣는다(LoomZero `Pos` 는 지금 `callback` 으로 걸려 있어 느린 경로다. 같은 꼴을 새로 만들 때는 `fastCallback` 을 쓴다)
- 애니 이름처럼 Godot `StringName` 이 필요한 값은 Apply 에서 바꾼다. `animTable` 이 `std::string` 이름과 `godot::StringName` 을 함께 들고, Intent 는 표의 칸 번호만 갖는다. 호스트 함수는 `string_view` 로 표를 찾을 뿐 `StringName` 을 만들지 않는다
- 효과는 구현 뒤 기존 프로파일러([`profiler.md`](profiler.md))와 `TickStats` 로 잰다

## `host_manifest.json` 과 godot-cpp 바인딩 생성

결론: **매니페스트에서 godot-cpp 바인딩을 생성하지 않는다.** 일부(enum)만 GDScript 쪽으로 내보낼 수 있다.

| 생성 방향 | 판단 | 까닭 |
|---|---|---|
| 매니페스트 → World 호스트 함수 C++ | 안 한다 | 매니페스트는 C++ 등록의 결과물(`--dump-host`)이다. 원본에서 원본을 만드는 순환이 된다 |
| 매니페스트 → GDScript 가 Loom 호스트 함수를 부르는 `ClassDB` 바인딩 | 안 한다 | 호스트 함수는 `call.self`(부른 스크립트 인스턴스)를 전제로 하고, `Wait*` 는 트랙을 멈추는 함수라 GDScript 의 동기 호출로 옮길 수 없다. `object` 는 스케줄러 핸들이라 Godot `Object` 와 1:1 이 아니다 |
| godot-cpp `extension_api.json` → Loom 호스트 함수(Godot API 자동 노출) | 안 한다 | "얇은 호스트 함수로 감싼다" 는 방향과 반대다. 스크립트가 노드를 직접 만지면 위치 권한·틱 순서·수명 규칙이 깨지고, Loom 값 타입에 `Variant`·참조가 없다 |
| 매니페스트 `enums` → GDScript 상수 | 할 수 있다(필요해지면) | 이름과 정수뿐이라 그대로 옮겨진다. 생성기가 `enums` 를 읽어 `loom_enums.gd`(`const Sfx = {...}`)를 쓰거나, 확장이 `BIND_ENUM_CONSTANT` 로 등록한다 |

매니페스트의 역할은 지금과 같다: `loom check` 와 언어 서버가 쓰는 컴파일·타입 검사 계약이다.

- `<게임>_world_dump --dump-host Game/<게임>/Project/host_manifest.json` 으로 갱신한다(World 가 헤드리스라 Godot 없이 된다). `build.bat` 대상에 다른 게임처럼 넣는다
- GDScript → Loom 방향은 `LoomWorld` 의 몇 개 메서드로 충분하다: `send_event(entity_key, name, args: Array)`, `get_field(entity_key, name)`, `spawn(script, position)`. 인자 타입은 `SendEvent`·`SetField` 가 런타임에 검사해 오류를 돌려준다. `Variant` ↔ `loom::Value` 변환은 이 경계 한 곳에만 둔다

## `.loom` 로딩

Loom 은 파일 하나가 아니라 스크립트 폴더 전체를 한 모듈로 컴파일한다(`LoadUnits`). 그래서 파일마다 따로 다루는 Godot 임포터(`EditorImportPlugin`)는 맞지 않는다.

| 실행 | 방식 |
|---|---|
| 에디터·개발 실행 | `LoomWorld.script_root`(기본 `res://scripts`)를 `DirAccess` 로 하위 폴더까지 훑고(점으로 시작하는 폴더 제외), `FileAccess` 로 읽어 `SourceUnit` 목록을 만들어 `ScriptRuntime::LoadUnits` 로 컴파일한다. 파일 순서는 `ListFolderFiles` 규칙(상대 경로 오름차순)과 같게 정렬한다. `DirAccess` 의 나열 순서에 기대지 않는다 |
| 핫 리로드(개발) | `LOOM_DEV` 구성에서 일정 틱마다 파일 수정 시각을 보고 바뀌면 다시 컴파일한다. 실패하면 지금 모듈을 그대로 둔다(`Load*` 계약). 성공하면 월드 리셋 |
| 출시 내보내기 | 확장이 등록한 `EditorExportPlugin` 이 내보내기 시작 때 스크립트 폴더를 컴파일해 `SerializeModule` 결과를 `res://loom/module.loombc` 로 넣고(`add_file`), `.loom` 원문은 빼낸다. 실행 때는 `LoadBytecode` 다. 스케줄러가 만들 때 호스트 시그니처를 맞춰 보므로(`CheckHost`) 확장과 바이트코드가 어긋나면 시작할 때 거부된다 |

- `res://` 경로는 `std::filesystem::path` 가 아니므로 `LoadDirectory`·`FolderReader` 대신 `SourceUnit` 을 직접 만든다. 오류 메시지의 파일 이름은 스크립트 뿌리 기준 상대 경로로 둔다(언어 서버·`loom check` 와 같은 이름)
- 런타임 오류는 `ScriptRuntime::SetRuntimeErrorSink` 로 받아 `FormatRuntimeError` 결과를 `push_error` 로 Godot 출력·디버거에 보낸다
- `.loom` 을 Godot 리소스 타입(`ResourceFormatLoader`)으로 만들지 않는다. 컴파일 단위가 폴더라 리소스 하나로 의미 있는 일이 없다

## 편집기: Loom LSP + 외부 편집기

Godot 스크립트 편집기는 쓰지 않는다. `.loom` 은 VS Code(`Tools/vscode-loom`)와 `loom lsp` 로 편집한다([`editor.md`](editor.md)).

- Godot 프로젝트 뿌리(`Game/<게임>/Project/`)에 `host_manifest.json` 을 둔다. 언어 서버는 `.loom` 폴더에서 위로 올라가 매니페스트를 찾고, 매니페스트 폴더 바로 아래 폴더(`scripts/`)를 스크립트 뿌리로 묶는다. 그래서 `.loom` 은 모두 `res://scripts/` 아래에 둔다(다른 맨 위 폴더에 두면 별개 프로젝트로 묶인다)
- `.godot/` 는 점으로 시작해 언어 서버·`ListFolderFiles` 가 건너뛴다
- 호스트 함수 정의로 가기는 매니페스트 폴더의 C++ 를 뒤진다. World 소스는 프로젝트 밖(`Game/<게임>/World/`)이므로 작업 영역 설정 `loom.hostSourceDirs` 에 그 폴더를 넣는다
- `.loom` 만 고쳤을 때 검증은 기존과 같다: `build\Debug\loom.exe check --host Game/<게임>/Project/host_manifest.json Game/<게임>/Project/scripts/`
- Godot 파일시스템 독에서 `.loom` 을 보이게 하고 외부 편집기로 여는 것은 에디터 설정(보일 텍스트 파일 확장자)으로 맞춘다. 정확한 설정 이름과 동작은 쓰는 Godot 판에서 구현 전에 확인한다

## 빌드와 배포

- godot-cpp 를 CMake 로 붙이고 대상 Godot 판에 맞춰 고정한다. `loom_godot_adapter`·`<게임>_godot` 은 `loom_sources_exist` 로 감싸 소스가 있을 때만 등록한다
- `Loom::Core` 는 예외를 쓰지 않는 것이 계층 규칙이다. godot-cpp 기본 구성(예외 끔)으로 `loom_core`·`loom_runtime`·`<게임>_world` 가 빌드되는지 처음에 확인하고, 예외를 던지는 자리가 있으면 그 계약부터 고친다
- 개발 전용 기능(핫 리로드, 디버그 출력, 트랙 인스펙터 연결)은 `LOOM_DEV` 안에 둔다. 확장의 debug·release 빌드를 각각 개발·출시 구성에 대응시킨다
- PC·안드로이드는 플랫폼별 확장 라이브러리를 `.gdextension` 에 적는다. 웹은 GDExtension 을 쓰려면 동적 링크를 지원하는 내보내기 템플릿이 필요하다. 스레드 없는 웹 빌드와 함께 되는지 구현 전에 확인한다
- Godot 물리를 별도 스레드에서 돌리는 프로젝트 설정은 끈 채로 둔다(기본값)

## 테스트

| 단계 | 방법 |
|---|---|
| World 규칙 | `<게임>_world` 를 가짜 어댑터로 돌리는 헤드리스 테스트. 가짜 어댑터는 Apply 에서 속도를 그대로 적분하고 애니·내비 완료를 지정한 틱에 기록한다. 시간은 틱으로 잰다. 결정적이라 기존 골든 테스트 방식을 쓸 수 있다 |
| 매니페스트 | `--dump-host` 결과와 저장소 파일 비교(기존 `build.bat` 흐름) |
| 어댑터 | Godot 을 헤드리스(`--headless`)로 띄워 테스트 씬을 정해진 물리 틱 수만큼 돌리고, 엔티티 위치·이벤트 기록을 허용 오차로 확인한다. Godot 물리가 비결정적이라 정확 비교는 하지 않는다 |

## 아직 정하지 않은 것

| 것 | 정할 때 |
|---|---|
| 3D 좌표 규약(미터, +y 위)과 `WorldSpace.h` 의 관계 | 3D 프로젝트를 시작할 때 |
| 저장·불러오기(엔티티·스크립트 상태 직렬화) | 저장이 필요한 게임을 만들 때 |
| Godot 에디터 디버거에 트랙 인스펙터(`InspectTracks`) 붙이기 | 어댑터가 돈 뒤 |
| 매니페스트 enum 의 GDScript 내보내기 | GDScript 가 enum 값을 써야 할 때 |
