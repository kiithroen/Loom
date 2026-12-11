# 엔진 통합 설계 (Unreal · Godot)

상태: 설계(미구현). 코드는 아직 없고, 이 문서는 구현의 기준이다. 구현하면서 이 문서를 현재 상태로 고쳐 쓴다.

Loom 런타임과 게임 World 를 상용 엔진에 붙이는 공통 구조다. 엔진마다 다른 것은 끝의 "엔진별 대응"에 모은다.
첫 대상은 별도 저장소의 Unreal 5 3D 쿼터뷰 액션 게임 LoomSoul(탑다운 샘플 World 를 옮긴다)이고, Godot 은 같은 구조의 두 번째 대응이다.

관련 코드: [`Include/Loom/Host.h`](../Include/Loom/Host.h)(`Host`, `FastHostCallback`, `WaitResult`), [`Include/Loom/Scheduler.h`](../Include/Loom/Scheduler.h),
[`Include/Loom/ScriptRuntime.h`](../Include/Loom/ScriptRuntime.h), [`Framework/ObjectTable.h`](../Framework/ObjectTable.h)(`ObjectTable`, `BindSelf`, `BindObjectProperty`),
[`Framework/WorldSpace.h`](../Framework/WorldSpace.h), [`Framework/FixedLoop.h`](../Framework/FixedLoop.h), [`Framework/HitShapes.h`](../Framework/HitShapes.h).
관련 문서: [`host.md`](host.md), [`scheduler.md`](scheduler.md), [`handles.md`](handles.md), [`events.md`](events.md), [`editor.md`](editor.md), [`serialization.md`](serialization.md), [`sprite_animation.md`](sprite_animation.md), [`coordinates.md`](coordinates.md).

## 범위와 원칙

| 항목 | 정한 것 |
|---|---|
| 통합 방식 | 엔진 쪽 월드 관리자 하나가 Loom 런타임과 World 를 품는다. 엔진의 스크립트 언어 확장(블루프린트 노드 생성, Godot `ScriptLanguageExtension`)은 만들지 않는다. `.loom` 은 엔진 오브젝트에 붙는 스크립트가 아니라 World 엔티티의 스크립트다 |
| 게임 로직 소유 | 직접 구현한 C++ World 가 엔티티(값 구조체)와 규칙을 갖는다. Loom 스크립트는 호스트 함수를 거쳐 World 만 다루고, 엔진 오브젝트(`UObject`·`Node`·`Variant`)를 직접 보지 않는다 |
| 엔진이 하는 것 | 이동 충돌 해소(스윕과 미끄러짐), 길 계산(내비메시), 트리거 겹침, 렌더링·애니메이션 재생·조명·VFX·소리·UI·카메라, 입력 수집. 엔티티마다 프록시(액터·노드)를 하나 두고 얇은 호스트 함수로 감싼다 |
| World 가 하는 것 | 엔티티 상태와 규칙, 애니메이션 시계와 타이밍(판정 창·무적·캔슬·루트 모션), 공격 판정, 길 따라가기와 도착 판정 |
| 결정성 | 월드 전체의 결정성은 포기한다(이동 충돌 결과는 엔진이 정한다). 이 통합이 직접 도는 반복(엔티티 순회, Inbox 처리)은 넣은 순서로 돈다. Loom 스케줄러와 World 규칙(애니 타이밍·공격 판정)은 엔진에 기대지 않아 결정적이고, 가짜 어댑터 위에서 틱 단위로 테스트한다 |
| 스레드 | 새 스레드를 쓰지 않는다. Loom 틱·World·프록시 조작은 모두 엔진의 게임(메인) 스레드에서 돈다. 엔진의 작업 스레드와 비동기 물리 틱에 올리지 않는다 |
| 좌표 | 시간 단위(초당 비율, 틱 길이, `PerTick`·`SecondsToTicks`)는 `WorldSpace.h` 를 쓴다. 3D 게임의 길이 단위와 축은 그 엔진 것을 그대로 쓰고(Unreal cm·Z 위, Godot 미터·Y 위), World 와 엔진 사이에 좌표 변환 계층을 두지 않는다. 2D 게임은 `WorldSpace.h` 규약 그대로다(Godot 2D 와 맞는다). 프록시 원점은 충돌 모양 가운데다 |

## 계층과 폴더

핵심은 **World 를 엔진 없이 빌드되는 헤드리스 라이브러리로 두는 것**이다.
World 는 프록시 상태를 비춘 거울(`ProxyState`)을 읽고 프록시에 줄 요청(`ProxyIntent`)을 쓸 뿐이고, 엔진 API 호출은 전부 어댑터가 한다.

```mermaid
flowchart TD
    UE["Unreal 플러그인 Loom<br/>LoomRuntime: 월드 서브시스템 · 고정 틱 · 프록시 어댑터 · 스크립트 로더<br/>LoomEditor: 애니 표 내보내기"] --> World
    GD["loom_godot (GDExtension, godot-cpp)<br/>LoomWorld 노드 · 프록시 어댑터 · 스크립트 로더 · 내보내기 플러그인"] --> World
    World["<게임>_world (헤드리스 C++)<br/>엔티티 · 규칙 · 호스트 등록 · Inbox · ProxyState/ProxyIntent · 애니 시계"] --> Core["Loom::Core + loom_runtime"]
    World --> FW["Framework 헤드리스 헤더<br/>ObjectTable · WorldSpace · FixedLoop · HitShapes"]
    Dump["<게임>_world_dump (CLI)<br/>--dump-host · 바이트코드 굽기 · 헤드리스 테스트"] --> World
```

| 대상 | 내용 | 의존 |
|---|---|---|
| Unreal 플러그인 `Loom` 의 `LoomRuntime` 모듈 | 게임 공통 어댑터: 월드 서브시스템, 고정 틱, 프록시 컴포넌트·등록·해석, 델리게이트 연결, `.loom` 로더. `Loom::Core`·`loom_runtime` 소스를 이 모듈이 직접 컴파일한다(아래 "빌드와 배포") | Unreal |
| `LoomEditor` 모듈 | 애니 표 내보내기(아래 "애니메이션") | `LoomRuntime`, Unreal 에디터 |
| `Godot/Adapter/` → `loom_godot_adapter` | Godot 공통 어댑터: `LoomWorld` 노드, 프록시 등록·해석, 시그널 연결, `.loom` 로더, `StringName` 캐시, 내보내기 플러그인, 애니 표 내보내기 | godot-cpp, `Loom::Core`, `loom_runtime` |
| `Game/<게임>/World/` → `<게임>_world` | 게임 World. 기존 `*_sim` 라이브러리와 같은 성격이다. CMake(헤드리스 테스트·덤프)와 엔진 빌드가 같은 소스를 각각 컴파일한다 | `Loom::Core`, `loom_runtime`, `Framework/` 헤드리스 헤더 |
| `<게임>_world_dump` | `--dump-host`, 출시 바이트코드 굽기, 헤드리스 테스트 실행 | `<게임>_world` |
| 게임 엔진 모듈 | Unreal 게임 모듈이나 GDExtension 진입점(`register_types`). 어댑터와 World 를 묶고, 게임 전용 프록시 동작을 둔다 | 위 둘 |
| 엔진 프로젝트 | `.uproject` 나 `project.godot`, `host_manifest.json`, 스크립트 폴더, 프록시 애셋 | - |

게임을 Loom 저장소 밖에 두면(LoomSoul) 위 표의 `Game/<게임>/` 자리는 그 게임 저장소의 같은 구성이 된다. Loom 소스를 게임 저장소로 가져가는 방법은 아래 "아직 정하지 않은 것"에 있다.

이렇게 나누면 얻는 것:

- `host_manifest.json` 을 기존 게임과 같은 방식(`<게임>_world_dump --dump-host`, `build.bat`)으로 엔진 없이 갱신한다
- World 규칙을 가짜 어댑터로 틱 단위 헤드리스 테스트한다. 애니 표는 실제로 내보낸 것을 읽으므로 판정 타이밍까지 실제 값으로 테스트한다
- 호스트 함수 핫 패스가 엔진 API 를 부르지 않으므로 `FastHostCallback` 경로에 그대로 올라간다(아래 "자주 쓰는 호출")

## 엔티티와 프록시

엔티티는 `ObjectTable<T>` 에 넣는 값 구조체다(`int instance` 필드, ECS·상속 없음). 프록시 관련 필드는 하위 `struct` 로 묶는다.
World 는 엔진 타입을 모른다. 프록시는 어댑터가 가진 프록시 표의 칸 번호로만 가리킨다.

```cpp
// 프록시 하나를 가리키는 링크. 어댑터 프록시 표가 칸마다 엔진 오브젝트의 약한 참조를 든다
struct ProxyLink {
    uint32_t slot = 0;        // 어댑터 프록시 표의 칸 번호(1부터). 0 이면 아직 없다(생성 대기)
    uint32_t generation = 0;  // 칸 세대. 칸을 다시 쓰면 어댑터가 올려 옛 링크가 새 프록시를 가리키지 않게 한다
    bool lost = false;        // 프록시가 바깥에서 지워졌다. 다음 틱 처음에 World 가 엔티티를 정리한다
};

struct ProxyState {           // SyncIn·Apply 가 프록시에서 읽어 채운다. 스크립트가 읽는 위치의 원본
    loom::Vec3 pos;           // 진짜 위치는 늘 프록시 쪽이다
    loom::Vec3 velocity;      // 마지막 이동 스윕이 실제로 낸 속도
    loom::Vec3 facing;        // 바라보는 방향(단위 벡터)
    bool onFloor = false;
};

struct ProxyIntent {          // 호스트 함수가 쓰고 Apply 가 소비한다
    loom::Vec3 velocity;      // MoveSlide 가 정한 속도. 다시 정할 때까지 유지한다
    std::optional<loom::Vec3> teleport;
    std::optional<loom::Vec3> face;
    NavRequest nav;           // 아래 "내비게이션"
};

struct Enemy {
    int instance = -1;        // ObjectTable 계약
    ProxyLink proxy;
    ProxyState state;
    ProxyIntent intent;
    AnimClock anim;           // 아래 "애니메이션"
    NavState nav;             // 경로점과 진행
    Combat combat;            // 게임 규칙 필드
};
```

2D 게임은 `Vec3` 자리에 `Vec2` 를 쓴다.

### 위치 권한

- **진짜 위치는 Apply 의 이동 스윕이 끝난 프록시 위치다.** World 와 스크립트는 `state.pos` 로 읽기만 한다
- 옮기는 길은 셋뿐이다: `MoveSlide(velocity)`(스윕을 거침), `Teleport(pos)`(Apply 에서 위치를 쓰고 거울을 바로 갱신), 루트 모션(재생 중인 클립의 이동량을 그 틱 속도에 더해 스윕을 거침, 아래 "애니메이션")
- 거울은 두 번 채운다. 틱 처음 `SyncIn` 에서 모든 프록시를 읽고(움직이는 발판, 엔진 쪽 코드·에디터가 옮긴 경우를 잡는다), Apply 에서 그 엔티티의 이동 스윕 직후에 다시 읽는다
- World 의 C++ 규칙(공격 판정 등)도 거울을 읽는다. 엔진에 위치를 묻는 코드는 어댑터의 SyncIn·Apply 두 곳뿐이다
- 충돌 모양은 프록시 원점 가운데에 둔다. 그래야 프록시 위치가 `WorldSpace.h` 의 "충돌 모양 가운데" 기준과 같다. 어댑터가 프록시를 등록할 때 어긋나 있으면 경고한다

### 수명

| 상황 | 순서 |
|---|---|
| 스크립트·C++ 가 엔티티를 만든다 | `ObjectTable::Spawn`(스케줄러 인스턴스 생성, enter 는 다음 틱) → 엔티티는 `proxy.slot == 0` 인 생성 대기 상태로 들어가고 `state.pos` 는 스폰 인자로 채운다 → 같은 틱 Lifecycle 단계에서 어댑터가 프록시를 만들어 표에 넣고 콜백을 잇는다 |
| 레벨·씬에 배치한 프록시 | 프록시에 스크립트 이름을 단다. 관리자가 준비될 때 배치된 프록시를 정해진 순서로 훑어 엔티티를 만들고 그 프록시를 입양하며, 처음 위치를 적어 둔다. 순서는 엔진 순회 순서에 기대지 않는다("엔진별 대응") |
| 스크립트·C++ 가 엔티티를 없앤다 | 호스트 함수는 `pendingDespawn` 만 표시한다 → 틱(`runtime.Tick()`)이 끝난 뒤 World 가 넣은 순서대로 `ObjectTable::Despawn` → exit 가 돈다(이때 프록시는 아직 살아 있어 exit 의 호스트 함수가 쓸 수 있다) → 콜백 연결을 끊고 Free 단계에서 프록시를 지운다 |
| 프록시가 바깥에서 지워진다(엔진 쪽 코드, 레벨 교체) | 소실 콜백이 `proxy.lost` 를 기록한다 → 다음 틱 처음에 World 가 엔티티를 Despawn(또는 게임이 정하면 `DetachScript`) |
| 스크립트 다시 읽기 | 월드 리셋이다. World 가 만든 프록시는 지우고, 배치된 프록시는 남겨 처음 위치로 되돌린 뒤 `ObjectTable::Clear` 하고 다시 입양한다 |

규칙:

- **엔진 오브젝트 포인터를 멤버로 들고 있지 않는다.** 프록시 표는 약한 참조만 들고, 쓸 때마다 풀어서 맞는 타입인지 본다. 풀리지 않으면 지워진 것이다
- 한 단계 안에서 풀어 둔 포인터를 이어 쓰는 것은, 그 사이에 사용자 코드(블루프린트·GDScript)로 이어지는 엔진 호출이 없을 때만 한다
- **엔진 콜백에는 엔티티 키를 묶는다.** 키는 `(월드 세대, ObjectHandle.id, ObjectHandle.generation)` 을 하나의 `int64` 로 묶은 값이다. 콜백은 `Scheduler::ResolveHandle` 과 `ObjectTable::Find` 로 엔티티를 찾고, 월드 세대가 다르거나 핸들이 무효면 버린다. 핸들 세대 번호가 슬롯 재사용을 막고([`handles.md`](handles.md)), 월드 세대가 리셋 직후 아직 지워지지 않은 옛 프록시의 콜백을 막는다
- 엔티티 하나에 프록시 하나다. 여러 엔티티가 프록시 하나를 공유하지 않는다

## 한 틱

Loom 틱은 고정 틱이다. 월드 관리자가 엔진 프레임마다 틱이 필요한 만큼 아래 순서를 돌고, `delta` 는 쓰지 않고 틱으로 잰다.

```
월드 관리자의 고정 틱 하나
 1. Inbox      지난 틱 뒤로 쌓인 기록(부딪힘·트리거·공격 명중·프록시 소실)을 넣은 순서대로 꺼낸다.
               죽은 엔티티 것은 버리고, World 가 규칙(피해·경직)을 계산한 뒤 Scheduler::SendEvent 로 보낸다
 2. Input      입력과 엔진 쪽 코드가 보낸 이벤트를 SendEvent 로 보낸다
 3. SyncIn     엔티티 순서대로 프록시를 풀어 ProxyState 를 채운다. 풀리지 않으면 proxy.lost
 4. Tick       runtime.Tick(). 쌓인 이벤트 처리 → update → 트랙. 호스트 함수는 거울과 World 를 읽고 Intent 를 쓴다.
               멈춘 호스트 함수의 poll 은 World 기록만 본다
 5. Lifecycle  pendingDespawn 처리(exit 를 돈다) → 생성 대기 엔티티의 프록시를 만든다
 6. Apply      엔티티 순서대로:
                 애니 시계 진행(구간 배율·히트스톱) → 루트 모션 이동량을 이번 틱 속도에 더한다
                 새 내비 요청이면 경로를 질의해 경로점을 넣고, 경로점을 따라 원하는 속도를 정한다
                 teleport 또는 velocity → 이동 스윕 → ProxyState 다시 읽기 → 부딪힘을 Inbox 에
                 애니 요청과 시계를 엔진 재생에 반영한다
 7. Resolve    판정 창이 열린 공격을 이번 틱의 최종 거울 위치로 판정해 명중을 Inbox 에 넣는다
 8. Free       Despawn 한 엔티티의 프록시를 지운다
(엔진 물리 단계의 트리거 겹침 콜백도 Inbox 에 넣는다 → 다음 틱 1 에서 처리)
```

- 시작할 때 관리자의 틱 레이트가 모듈을 컴파일한 틱 레이트(`LoadSource`·`LoadUnits` 의 `tickRate`, `WorldSpace.h` 의 `kTickRate`)와 같은지 보고, 다르면 오류를 내고 돌지 않는다. `wait 0.5s`·`Seconds()` 가 컴파일 타임에 틱 수로 바뀌기 때문이다
- 프록시는 자기 틱을 쓰지 않는다. 움직임은 관리자가 엔티티 순서대로 몬다
- **화면 보간**: 고정 틱과 화면 프레임은 다르게 돈다. 틱을 다 돈 뒤 남은 누적 시간의 비율로 프록시의 보이는 부분(메시)만 지난 틱과 이번 틱 위치 사이에 놓고, 충돌 모양은 틱 위치에 둔다. `FixedLoop` 에 남은 비율을 읽는 함수를 더해 쓴다
- 관리자는 카메라·UI 보다 먼저 돌아 그 프레임의 결과를 그것들이 보게 한다
- [`scheduler.md`](scheduler.md) 의 "스크립트 다음에 월드" 순서 그대로다. 스크립트가 낸 요청은 같은 틱의 Apply 에서 반영되고, 그 결과는 다음 틱의 스크립트가 본다
- **`runtime.Tick()` 동안 엔진 API 를 부르지 않는다.** 호스트 함수는 Intent 만 쓴다. 그래서 틱 도중에 사용자 코드로 이어지는 콜백이 생기지 않고, 스케줄러가 재진입되지 않는다. 예외는 `onCancel` 이다(아래). `onCancel` 도 Intent·기록만 고치게 하는 것이 기본이다
- `MoveSlide` 를 호스트 함수 안에서 바로 이동시키지 않는다. 그러면 결과가 트랙 실행 순서에 따라 달라지고, 한 틱에 여러 번 부르면 여러 번 움직인다. 한 틱 늦게 보이는 대신 엔티티마다 한 틱에 정확히 한 번 움직인다

## 비동기 완료: 기록 → Loom 코루틴 재개

멈추는 호스트 함수(`Wait*`)는 Loom 의 기존 계약을 그대로 쓴다. `BindWait` 가 `WaitResult::Pending(poll, onCancel)` 을 돌려주면 트랙이 `HostWaiting` 으로 멈추고,
스케줄러가 틱마다 `poll` 을 부른다. `poll` 은 묻기만 하고 월드를 바꾸지 않는다([`host.md`](host.md) "멈추는 호스트 함수").

- World 가 끝을 정하는 일(애니 재생, 길 따라가기)은 `poll` 이 World 상태를 바로 본다. 엔진 콜백이 필요 없다
- 엔진에서 끝나는 일(레벨 스트리밍처럼 엔진이 완료를 알리는 요청)은 엔진 콜백이 **완료 기록**만 쓰고 `poll` 이 그 기록을 본다

```cpp
// 엔진에서 끝나는 비동기 요청 하나의 기록. 요청마다 일련번호를 매겨 끝난 옛 요청의 콜백이 새 요청을 끝내지 못하게 한다
struct AsyncOp {
    uint32_t serial = 0;      // 지금 요청의 번호. 새 요청마다 1 씩 올린다
    uint32_t doneSerial = 0;  // 콜백이 끝났다고 기록한 요청 번호. serial 과 같으면 끝났다
    int64_t result = 0;       // 돌려줄 값
};
```

규칙:

- **엔진 콜백은 기록만 쓴다.** 스케줄러를 부르지 않고(`SendEvent` 도 Inbox 를 거친다), 엔티티를 만들거나 지우지 않고, 엔진 상태를 바꾸지 않는다. 콜백이 Apply 안에서 동기로 불려도, 엔진 물리 단계에서 불려도 안전하다
- `poll` 은 C++ 기록만 본다. 엔진에 묻지 않는다
- 엔티티나 프록시가 사라지면 `poll` 은 끝난 것으로 본다(LoomZero `WaitMoveTo` 와 같다). 실패를 스크립트에 알려야 하는 대기는 값을 돌려준다(`WaitNavTo` 가 `bool`)
- `onCancel`(go·watch·이벤트 재시작·Despawn 으로 끊김)은 `runtime.Tick()` 안이나 Lifecycle 의 Despawn 안에서 불린다. Intent 를 되돌리는 것까지만 한다. 일련번호를 비교해 자기 요청일 때만 되돌린다
- 이미 끝난 일이면(이미 그 자리, 길이 0 애니) `Done` 을 돌려 멈추지 않는다

## 애니메이션

**World 가 애니메이션 시계를 갖는다.** 판정 창·무적·캔슬·루트 모션은 모두 이 시계로 정하고, 엔진 재생은 화면용으로 시계를 따라갈 뿐 판정에 쓰지 않는다.
상태 머신은 Loom 스크립트가 갖는다. 엔진의 애니 상태 머신(Unreal Anim BP 상태 머신, Godot `AnimationTree`)으로 행동을 고르지 않는다.

### 애니 표

엔티티 종류마다 애니 표(`AnimSet`)가 있다. 표는 에디터 도구가 엔진 애셋에서 내보낸 JSON 이고, Aseprite 시트의 프레임 이벤트·슬라이스([`sprite_animation.md`](sprite_animation.md))와 같은 역할을 한다.
엔진 없이 읽히므로 헤드리스 테스트가 실제 타이밍으로 돈다.

| 필드 | 뜻 |
|---|---|
| `name` | 스크립트가 부르는 클립 이름 |
| `ticks` | 길이(배율 1 의 틱 수) |
| `loops` | 반복 여부 |
| `windows` | 이름 붙은 구간 목록(이름, 시작 틱, 끝 틱). 이름의 뜻(`Hit`·`IFrame`·`Cancel`·`Combo` 등)은 게임이 정한다 |
| `rootMotion` | 틱 경계마다 처음부터 쌓인 이동량(프록시가 바라보는 방향 기준, 엔진 길이 단위)과 회전량. 없으면 제자리다 |

- 내보낸 JSON 은 손으로 고치지 않는다. 애셋이 바뀌면 다시 내보낸다
- 구간별 재생 배율(예: 적 종류마다 선딜만 늦추기)은 내보낸 표가 아니라 게임 데이터에 둔다. 다시 내보내도 튜닝이 지워지지 않게 하기 위해서다
- 어댑터는 프록시를 등록할 때 표의 클립 길이를 엔진 애셋 길이와 견줘 어긋나면 경고한다

### 애니 시계

```cpp
// 엔티티 하나의 애니 시계. 시간을 정수로 재 구간 배율·히트스톱이 쌓여도 같은 입력이면 같은 틱에 같은 구간에 든다
struct AnimClock {
    const AnimSet* set = nullptr;  // 이 엔티티 종류의 애니 표(종류끼리 공유)
    int clip = -1;                 // 재생 중인 표의 칸. -1 이면 기본 이동 재생
    int64_t time = 0;              // 클립 처음부터 지난 시간(1 틱 = kAnimTimeScale)
    int rate = 0;                  // 이번 틱에 나아갈 양. 구간 배율이 정하고 히트스톱이면 0
    uint32_t serial = 0;           // 재생 요청마다 1 씩 올린다. WaitAnim 이 자기 요청인지 본다
    bool finished = false;         // 반복하지 않는 클립이 끝에 닿았다
};
```

- Apply 가 엔티티마다 시계를 `rate` 만큼 진행한다. 반복 클립은 길이로 감고, 반복하지 않는 클립은 끝에서 멈추고 `finished` 를 켠다
- 루트 모션은 누적 이동량 곡선에서 이번 틱 진행 전후 시간의 차이를 읽어 바라보는 방향으로 돌린 뒤 이번 틱 속도에 더한다. 그래서 배율과 히트스톱이 이동에도 그대로 걸린다
- 소리·VFX 는 엔진 노티파이가 아니라 World 사건으로 낸다. 엔진 재생 위치를 시계에 맞추는 동안 노티파이가 건너뛰거나 두 번 날 수 있다

| 호스트 함수 | 동작 |
|---|---|
| `PlayAnim(name)` | 재생을 요청한다. 기다리지 않는다 |
| `WaitAnim(name)` | 재생하고 끝나거나 다른 클립으로 바뀔 때까지 멈춘다. 반복 클립이면 런타임 오류 |
| `StopAnim()` | 기본 이동 재생으로 돌린다 |
| `InAnimWindow(name) → bool` | 지금 시계가 그 이름의 구간 안인지 |

- 이름 검사는 표로 해서 호스트 함수가 엔진을 부르지 않는다. 없는 이름은 런타임 오류다
- 다른 클립으로 바뀌면 지금 요청을 끝난 것으로 본다(LoomZero `WaitAnim` 과 같은 "다른 태그로 바뀌면 끝" 규칙)

```cpp
host.BindWait("WaitAnim(name)", [this](loom::HostSelf self, std::string_view name) -> loom::WaitResult<> {
    Entity* e = FindEntity(self.id);
    if (e == nullptr || e->anim.set == nullptr) {
        return loom::WaitResult<>::Done();                  // 애니 표 없는 엔티티는 기다리지 않는다
    }
    const int clip = e->anim.set->Find(name);
    if (clip < 0) return loom::WaitResult<>::Fail("애니메이션 " + std::string(name) + " 이 없다");
    if (e->anim.set->clips[clip].loops) return loom::WaitResult<>::Fail("반복 애니메이션 " + std::string(name) + " 은 기다릴 수 없다");
    const uint32_t serial = RequestAnim(*e, clip);          // 시계를 그 클립 처음으로 두고 serial 을 올린다
    const int id = self.id;                                 // 대기 중에 엔티티가 사라질 수 있어 번호로 다시 찾는다
    return loom::WaitResult<>::Pending(
        [this, id, serial] {
            const Entity* w = FindEntity(id);
            return w == nullptr || w->anim.serial != serial || w->anim.finished;
        },
        [this, id, serial] {
            if (Entity* w = FindEntity(id); w != nullptr && w->anim.serial == serial) {
                StopAnimClock(*w);                          // 기본 이동 재생으로 돌린다. 엔진 반영은 Apply 가 한다
            }
        });
});
```

## 내비게이션

| 호스트 함수 | 동작 |
|---|---|
| `WaitNavTo(pos, speed) → bool` | 경로를 구해 따라가고 도착하면 true, 갈 수 없으면 false 를 돌려준다 |
| `WaitMoveTo(pos, speed) → bool` | 길찾기 없이 곧게 간다. 막혀서 정해진 틱 동안 진척이 없으면 false |
| `StopNav()` | 진행 중인 이동을 끝내고 속도를 0 으로 둔다 |

- 경로 계산은 엔진 내비메시에 묻는 동기 질의다. `runtime.Tick()` 동안 엔진을 부르지 않으므로 Apply 에서 질의하고 경로점을 엔티티의 `NavState` 에 넣는다
- 다음 경로점으로 가는 속도와 도착 판정은 World 가 한다. 그래서 완료에 엔진 콜백이 필요 없고 `poll` 은 `NavState` 만 본다
- 경로가 없거나 끝이 목표에 닿지 않는 부분 경로면 갈 수 없음(false)이다
- 엔진의 자동 길 따라가기(Unreal AIController·PathFollowingComponent, Godot `NavigationAgent` 의 이동)는 쓰지 않는다. 자기 틱에서 프록시를 움직여 위치 권한이 깨진다
- 대기 시간 상한은 스크립트가 `watch`·`wait` 로 건다. 호스트 함수에 시간 인자를 두지 않는다

## 충돌과 공격 판정: Inbox → 다음 틱

| 출처 | 받는 곳 |
|---|---|
| Apply 이동 스윕의 부딪힘 | Apply 가 Inbox 에 넣는다 |
| 트리거 겹침(방 입구·함정 영역 같은 감지 영역) | 엔진 겹침 콜백이 Inbox 에 넣는다 |
| 프록시 소실 | `proxy.lost` 기록과 Inbox |
| 공격 명중 | Resolve 단계가 Inbox 에 넣는다 |

```cpp
// 다음 틱 처음에 처리할 일 하나. 받은 순서대로 쌓는다
struct InboxRecord {
    InboxKind kind;          // Touched, Untouched, SlideHit, ProxyLost, AttackHit
    int64_t self;            // 엔티티 키(월드 세대 + 핸들)
    int64_t other;           // 상대 엔티티 키. 엔티티가 아닌 상대(지형)면 0
    loom::Vec3 point, normal;
    uint32_t attackSerial = 0;  // AttackHit 일 때 공격 일련번호
};
```

- **공격 판정은 엔진 겹침이 아니라 World 가 한다.** Resolve 에서 애니 시계가 판정 창 안에 있는 공격의 모양을 이번 틱 최종 거울 위치로 맞춰 본다. 모양과 차원은 게임이 정한다(점프 없는 쿼터뷰면 바닥 평면의 2D 모양, `Framework/HitShapes.h`). 무적 같은 방어 쪽 구간도 같은 시계로 본다. 판정이 애니 시계와 같은 틱에서 정해지므로 헤드리스 테스트로 잰다
- 같은 공격(일련번호)은 한 상대를 한 번만 맞힌다
- 엔진 콜백은 상대 프록시에서 엔티티 키를 찾는다(프록시를 등록할 때 프록시에 키를 둔다). 키가 없는 상대(지형, Loom 밖 오브젝트)는 `other = 0` 이다
- 틱 처음 Inbox 단계에서 넣은 순서대로 꺼내 두 쪽이 다 살아 있는지 핸들로 확인하고, 같은 틱에 같은 쌍의 들어옴·나감이 겹치면 마지막 것만 남긴다. 피해·경직 같은 규칙은 World C++ 가 먼저 계산하고, 그다음 `SendEvent(self, "Touched", {other 핸들})` 처럼 이벤트로 바꾼다. 스케줄러가 이벤트를 틱 처음에 처리하므로 같은 틱 Tick 에서 핸들러가 돈다
- 다음 틱으로 미루는 까닭: 엔진 물리 단계의 겹침 콜백은 그 자리에서 충돌 오브젝트를 만들거나 지울 수 없고, Apply·Resolve 중에 난 기록을 바로 처리하면 엔티티 순회 도중에 엔티티가 사라진다. 월드가 바뀌는 곳을 틱 처음 한 곳으로 모은다

## 자주 쓰는 호출: `FastHostCallback` 경로

VM 은 `HostFunction::fastCallback` 이 있으면 `std::function` 없는 `FastHostCall` 로 부른다(`Vm.cpp` `CallHost`). `Host::Bind`·`Property`·`ObjectBind`·`ObjectProperty`·`framework::BindSelf`·`framework::BindObjectProperty` 가 만드는 항목은 모두 이 경로다. `BindWait` 와 `HostCallback` 을 직접 채운 `Add` 는 느린 경로(`HostCall`)다.

| 호출 | 경로 | 하는 일 |
|---|---|---|
| `Pos`, `Velocity`, `Facing`, `OnFloor`(자기·`object` 속성) | 빠름 | 거울(`ProxyState`) 읽기 |
| `MoveSlide(velocity)`, `Teleport(pos)`, `Face(dir)` | 빠름 | Intent 쓰기 |
| `PlayAnim(name)`, `StopAnim()`, `InAnimWindow(name)` | 빠름 | 애니 표 검사, 시계 읽기·쓰기 |
| 게임 규칙(`Hp`, `Damage`, `PlayerPos` 등) | 빠름 | World 값 구조체 읽기·쓰기 |
| `Wait*` | 느림(멈출 수 있어 `waitUntil`·`onCancel` 이 필요) | 요청 시작, `WaitResult::Pending` |

빠른 경로를 지키는 규칙:

- **콜백은 엔진 API 를 부르지 않는다.** 거울·Intent·World 값만 만진다. 그래서 엔진 문자열 변환, 오브젝트 조회, 가상 호출이 핫 패스에 없다
- 캡처는 `World*` 하나(또는 `ObjectTable&` 참조)로 둔다. `FastHostCallback::kBufferSize`(64바이트) 안이라 힙 할당 없이 들어간다
- 엔티티는 `call.self` 로 `ObjectTable` 의 번호표(벡터)에서 찾는다. 해시 조회가 없다. `object` 멤버는 `ResolveHandle` 한 번을 더한다
- 실패를 런타임 오류로 내야 하면 `framework::BindObjectProperty` 처럼 `HostFunction` 을 직접 채우되 `callback` 대신 `fastCallback` 에 넣는다
- 엔진 이름 타입(Unreal `FName`, Godot `StringName`)이 필요한 값은 Apply 에서 바꾼다. 애니 표가 `std::string` 이름과 엔진 이름을 함께 들고, 시계는 표의 칸 번호만 갖는다
- 효과는 구현 뒤 기존 프로파일러([`profiler.md`](profiler.md))와 `TickStats` 로 잰다

## `host_manifest.json` 과 엔진 바인딩 생성

결론: **매니페스트에서 엔진 바인딩을 생성하지 않는다.** 일부(enum)만 엔진 쪽 상수로 내보낼 수 있다.

| 생성 방향 | 판단 | 까닭 |
|---|---|---|
| 매니페스트 → World 호스트 함수 C++ | 안 한다 | 매니페스트는 C++ 등록의 결과물(`--dump-host`)이다. 원본에서 원본을 만드는 순환이 된다 |
| 매니페스트 → 엔진 쪽 코드(블루프린트·GDScript)가 Loom 호스트 함수를 부르는 바인딩 | 안 한다 | 호스트 함수는 `call.self`(부른 스크립트 인스턴스)를 전제로 하고, `Wait*` 는 트랙을 멈추는 함수라 엔진 쪽 동기 호출로 옮길 수 없다. `object` 는 스케줄러 핸들이라 엔진 오브젝트와 1:1 이 아니다 |
| 엔진 API 정의(Unreal 리플렉션, godot-cpp `extension_api.json`) → Loom 호스트 함수 자동 노출 | 안 한다 | "얇은 호스트 함수로 감싼다" 는 방향과 반대다. 스크립트가 엔진 오브젝트를 직접 만지면 위치 권한·틱 순서·수명 규칙이 깨지고, Loom 값 타입에 `Variant`·참조가 없다 |
| 매니페스트 `enums` → 엔진 쪽 상수 | 할 수 있다(필요해지면) | 이름과 정수뿐이라 그대로 옮겨진다(GDScript `const` 파일, Unreal `UENUM`) |

매니페스트의 역할은 지금과 같다: `loom check` 와 언어 서버가 쓰는 컴파일·타입 검사 계약이다.

- `<게임>_world_dump --dump-host <프로젝트>/host_manifest.json` 으로 갱신한다(World 가 헤드리스라 엔진 없이 된다). `build.bat` 대상에 다른 게임처럼 넣는다
- 엔진 쪽 코드 → Loom 방향은 관리자의 함수 몇 개로 충분하다: `send_event(entity_key, name, args)`, `get_field(entity_key, name)`, `spawn(script, position)`. 인자 타입은 `SendEvent`·`SetField` 가 런타임에 검사해 오류를 돌려준다. 엔진 값 ↔ `loom::Value` 변환은 이 경계 한 곳에만 둔다

## `.loom` 로딩

Loom 은 파일 하나가 아니라 스크립트 폴더 전체를 한 모듈로 컴파일한다(`LoadUnits`). 그래서 파일마다 다루는 엔진 임포터·애셋 타입(Unreal 애셋 팩토리, Godot `EditorImportPlugin`·`ResourceFormatLoader`)으로 만들지 않는다.

| 실행 | 방식 |
|---|---|
| 에디터·개발 실행 | 스크립트 뿌리 폴더를 하위 폴더까지 훑고(점으로 시작하는 폴더 제외) 읽어 `SourceUnit` 목록을 만들어 `ScriptRuntime::LoadUnits` 로 컴파일한다. 파일 순서는 `ListFolderFiles` 규칙(상대 경로 오름차순)과 같게 정렬하고 엔진의 나열 순서에 기대지 않는다 |
| 핫 리로드(개발) | `LOOM_DEV` 구성에서 일정 틱마다 파일 수정 시각을 보고(`SourceWatcher`) 바뀌면 다시 컴파일한다. 실패하면 지금 모듈을 그대로 둔다(`Load*` 계약). 성공하면 월드 리셋 |
| 출시 | 패키징 전에 `<게임>_world_dump` 가 실제 호스트로 스크립트 폴더를 컴파일해 `SerializeModule` 결과를 바이트코드 파일 하나로 쓰고, 패키지에는 `.loom` 원문 대신 그 파일을 싣는다. 실행 때는 `LoadBytecode` 다. 스케줄러가 만들 때 호스트 시그니처를 맞춰 보므로(`CheckHost`) 엔진 빌드와 바이트코드가 어긋나면 시작할 때 거부된다 |

- 오류 메시지의 파일 이름은 스크립트 뿌리 기준 상대 경로로 둔다(언어 서버·`loom check` 와 같은 이름)
- 런타임 오류는 `ScriptRuntime::SetRuntimeErrorSink` 로 받아 `FormatRuntimeError` 결과를 엔진 로그로 보낸다

## 편집기: Loom LSP + 외부 편집기

엔진의 스크립트 편집기는 쓰지 않는다. `.loom` 은 VS Code(`Tools/vscode-loom`)와 `loom lsp` 로 편집한다([`editor.md`](editor.md)).

- 엔진 프로젝트 뿌리에 `host_manifest.json` 을 두고 `.loom` 은 모두 그 바로 아래 스크립트 폴더 하나에 둔다. 언어 서버는 `.loom` 폴더에서 위로 올라가 매니페스트를 찾고, 매니페스트 폴더 바로 아래 폴더를 스크립트 뿌리로 묶기 때문이다(다른 맨 위 폴더에 두면 별개 프로젝트로 묶인다)
- 호스트 함수 정의로 가기는 매니페스트 폴더의 C++ 를 뒤진다. World 소스는 엔진 프로젝트 밖(`Game/<게임>/World/`)이므로 작업 영역 설정 `loom.hostSourceDirs` 에 그 폴더를 넣는다
- `.loom` 만 고쳤을 때 검증은 기존과 같다: `build\Debug\loom.exe check --host <프로젝트>/host_manifest.json <프로젝트>/<스크립트 폴더>/`

## 빌드와 배포

- `Loom::Core` 는 예외를 쓰지 않는 것이 계층 규칙이다. 엔진 기본 구성(Unreal 은 예외·RTTI 끔, godot-cpp 는 예외 끔)으로 `loom_core`·`loom_runtime`·`<게임>_world` 가 빌드되는지 처음에 확인하고, 예외를 던지는 자리가 있으면 그 계약부터 고친다
- 개발 전용 기능(핫 리로드, 디버그 출력, 트랙 인스펙터 연결)은 `LOOM_DEV` 안에 둔다. 엔진 빌드 구성과의 대응은 "엔진별 대응" 에 있다
- 엔진 쪽 게임 모듈·어댑터 대상은 `loom_sources_exist` 로 감싸 소스가 있을 때만 등록한다(CMake 로 빌드하는 쪽)

## 테스트

| 단계 | 방법 |
|---|---|
| World 규칙 | `<게임>_world` 를 가짜 어댑터로 돌리는 헤드리스 테스트. 가짜 어댑터는 Apply 에서 속도를 그대로 적분하고, 경로 질의에는 곧은 길(또는 테스트가 준 경로점)을 돌려준다. 애니 표는 실제로 내보낸 JSON 을 읽는다. 시간은 틱으로 잰다. 결정적이라 기존 골든 테스트 방식을 쓸 수 있다 |
| 매니페스트 | `--dump-host` 결과와 저장소 파일 비교(기존 `build.bat` 흐름) |
| 어댑터 | 엔진을 렌더링 없이 띄워 테스트 레벨·씬을 정해진 틱 수만큼 돌리고, 엔티티 위치·이벤트 기록을 허용 오차로 확인한다. 엔진 이동이 비결정적이라 정확 비교는 하지 않는다 |

## 엔진별 대응

| 개념 | Unreal 5 | Godot 4 |
|---|---|---|
| 월드 관리자 | 월드 서브시스템(`UTickableWorldSubsystem`) | GDExtension 노드 `LoomWorld` |
| 고정 틱 | 서브시스템 틱에서 `FixedLoop::Advance` 로 프레임 시간을 모아 필요한 틱 수만큼 돈다 | `_physics_process` 한 번이 한 틱이다. `Engine::get_physics_ticks_per_second()` 가 틱 레이트와 같은지 본다 |
| 관리자를 먼저 돌리기 | 틱 그룹·선행 조건으로 카메라·UI 앞에 둔다 | `process_physics_priority` 를 앞으로 둔다 |
| 프록시 | 액터 + `ULoomProxyComponent`(스크립트 이름, 엔티티 키). 루트는 캡슐 컴포넌트, 메시는 그 자식 | 프록시 씬. 루트에 `loom_script` 메타데이터, 키는 노드 메타데이터 |
| 약한 참조 | `TWeakObjectPtr<AActor>` | `ObjectID` + `ObjectDB::get_instance` + `Object::cast_to` |
| 만들기·지우기 | `SpawnActorDeferred` / `Destroy` | `instantiate`·`add_child` / `queue_free` |
| 소실 감지 | `OnDestroyed`·`EndPlay` | `tree_exiting` 시그널 |
| 배치 프록시 입양 순서 | (레벨 이름, 액터 이름)의 바이트 순으로 정렬한다. 액터 순회 순서는 정해져 있지 않다 | 트리 순서 |
| 이동 스윕 | `UMovementComponent` 의 `SafeMoveUpdatedComponent` + `SlideAlongSurface`, 바닥 붙이기는 아래쪽 스윕 | `CharacterBody` 의 `move_and_slide` |
| 애니 재생 | 행동 클립은 몽타주, 기본 이동은 Anim BP 블렌드스페이스(거울 속도·방향) | `AnimationPlayer`(`callback_mode_process` 수동) |
| 애니 표 내보내기 | `LoomEditor` 가 몽타주·시퀀스의 AnimNotifyState(노티파이 이름이 구간 이름)와 루트 모션을 틱 레이트로 표본을 떠 쓴다 | 에디터 플러그인이 구간 표시 트랙과 루트 모션 트랙을 같은 꼴로 쓴다 |
| 길 계산 | `UNavigationSystemV1::FindPathToLocationSynchronously` | `NavigationServer` 의 `map_get_path` |
| 트리거 겹침 | 오버랩 이벤트 델리게이트 | `Area` 의 `body_entered`·`body_exited`·`area_entered` |
| 콜백에 키 묶기 | 델리게이트 람다·`AddUObject` 에 키를 담는다 | `callable_mp(world, ...).bind(key)` |
| 개발 스크립트 읽기 | 프로젝트 폴더의 스크립트 폴더(`Content` 밖)를 일반 파일 경로로 읽는다. `loom::ReadFolderFiles` 를 그대로 쓴다 | `res://` 는 일반 경로가 아니라 `DirAccess`·`FileAccess` 로 읽어 `SourceUnit` 을 직접 만든다 |
| 출시 바이트코드 | `Content/Loom/` 에 두고 패키징 설정의 비에셋 폴더(Additional Non-Asset Directories to Package)로 싣는다 | `EditorExportPlugin` 이 `res://loom/module.loombc` 로 넣고(`add_file`) `.loom` 원문은 뺀다 |
| 런타임 오류 출력 | `UE_LOG` | `push_error` |
| 엔진 쪽 코드 → Loom | 서브시스템의 블루프린트 호출 함수 | `LoomWorld` 메서드 |
| `LOOM_DEV` | Shipping 구성에서만 끈다 | 확장의 debug 빌드는 개발, release 빌드는 출시 구성 |
| 플랫폼 | PC 를 먼저 한다. 웹 내보내기는 없다 | PC·안드로이드는 플랫폼별 확장 라이브러리를 `.gdextension` 에 적는다. 웹은 동적 링크를 지원하는 내보내기 템플릿이 필요하고, 스레드 없는 웹 빌드와 함께 되는지 구현 전에 확인한다 |
| 스레드 설정 | 비동기 물리 틱(Async Physics Tick)을 쓰지 않는다 | 물리를 별도 스레드에서 돌리는 프로젝트 설정은 끈 채로 둔다(기본값) |

### Unreal

- **`UCharacterMovementComponent` 를 쓰지 않는다.** 가변 프레임 시간으로 자기 틱에서 움직이고, 쓰지 않는 상태(네트워크 예측, 점프·낙하)가 많다. Apply 가 고정 틱 길이로 부르는 얇은 이동 컴포넌트를 둔다: 수평 이동을 `SafeMoveUpdatedComponent` 로 스윕하고, 막히면 `SlideAlongSurface` 로 미끄러뜨리고, 아래쪽 스윕으로 바닥(계단·경사)에 붙인다
- 액터와 그 컴포넌트의 틱은 끈다. 화면 보간은 서브시스템이 틱을 다 돈 뒤 메시 컴포넌트의 상대 위치로 한다
- 몽타주는 Apply 가 요청이 바뀐 것을 `Montage_Play` 하고, 틱마다 몽타주 위치를 World 시계와 견줘 허용치를 넘으면 `Montage_SetPosition` 으로 맞춘다. 화면 프레임 사이는 엔진이 재생 배율대로 진행한다. 메시는 루트를 제자리에 두고 엔진은 루트 모션으로 액터를 옮기지 않는다. 이에 필요한 애셋과 애님 인스턴스의 루트 모션 설정은 구현 전에 확인한다
- 서브시스템이 카메라·UI 보다 먼저 도는지, 카메라가 그 프레임의 보간 위치를 보는지 구현 전에 확인한다
- `Loom::Core`·`loom_runtime`·`<게임>_world` 소스는 Unreal 모듈이 직접 컴파일한다. 미리 빌드한 정적 라이브러리를 링크하지 않는다: Unreal 은 모든 구성에서 릴리스 CRT 를 쓰고 컴파일 옵션이 달라 어긋나기 쉽다. CMake 는 같은 소스로 헤드리스 테스트와 덤프를 빌드한다
- 첫 빌드에서 Unreal 매크로(`check`·`verify`·`TEXT` 등)와 Loom 헤더의 이름이 겹치지 않는지, Unreal 경고 설정에서 빌드되는지 확인한다
- 스크립트 폴더는 `Content` 밖에 둔다. 콘텐츠 브라우저에 애셋으로 잡히지 않고, 외부 편집기로만 연다
- Unreal 프로젝트의 `Binaries`·`Intermediate`·`Saved`·`DerivedDataCache` 는 점으로 시작하지 않는다. 언어 서버가 작업 영역을 훑을 때 건너뛰는 폴더([`editor.md`](editor.md) 개요·작업 영역 기호)에 이것들을 더한다

### Godot

- `AnimationPlayer` 는 `callback_mode_process` 를 수동으로 두고 Apply 가 World 시계 위치로 맞춘다(`seek`). `AnimationTree` 는 쓰지 않는다
- 화면 보간은 엔진의 물리 보간 기능이나 위와 같은 메시 보간으로 한다. 쓰는 Godot 판의 지원 범위를 구현 전에 확인한다
- godot-cpp 를 CMake 로 붙이고 대상 Godot 판에 맞춰 고정한다
- `.godot/` 는 점으로 시작해 언어 서버·`ListFolderFiles` 가 건너뛴다. 스크립트 폴더는 `res://scripts/` 다
- 파일시스템 독에서 `.loom` 을 보이게 하고 외부 편집기로 여는 것은 에디터 설정(보일 텍스트 파일 확장자)으로 맞춘다. 정확한 설정 이름과 동작은 쓰는 Godot 판에서 구현 전에 확인한다

## 아직 정하지 않은 것

| 것 | 정할 때 |
|---|---|
| Loom 소스를 게임 저장소로 가져가는 방법(서브모듈 등)과 Loom 저장소를 나눌지([`architecture.md`](architecture.md) "저장소 전략") | LoomSoul 0단계 전에 |
| 높낮이 이동(점프·낙하·사다리). 지금 이동 스윕은 바닥에 붙어 걷는 것만 다룬다 | 그런 이동이 있는 게임을 만들 때 |
| 엔티티끼리 비켜 가기(내비 회피) | 적이 많아 서로 겹치는 문제가 보일 때 |
| 저장·불러오기(엔티티·스크립트 상태 직렬화) | 저장이 필요한 게임을 만들 때 |
| 엔진 에디터 디버거에 트랙 인스펙터(`InspectTracks`) 붙이기 | 어댑터가 돈 뒤 |
| 매니페스트 enum 의 엔진 쪽 내보내기 | 엔진 쪽 코드가 enum 값을 써야 할 때 |
