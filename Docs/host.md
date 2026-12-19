# 호스트 바인딩

호스트(C++ 게임)가 스크립트에 함수·속성·enum 을 거는 방법과 호스트 쪽 도구다. 스크립트는 호스트 함수를 이름으로 부른다.

코드: `Include/Loom/Host.h`, `Source/Loom/Host.cpp`, `Source/Loom/StdLib.cpp`, `Source/Loom/Debug.cpp`, `Include/Loom/ScriptRuntime.h`, `Include/Loom/RuntimeTools.h`
테스트: `Tests/Compiler/host.loom`·`host_errors.loom`·`host_enum.loom`·`host_enum_errors.loom`, `Tests/Vm/host.loom`·`host_enum.loom`, `Tests/Tracks/host_wait.loom`·`host_enum.loom`, `Tests/CoreApiTests.cpp`, `Tests/CoreRuntimeTests.cpp`

## 개념

- `Host` 는 `HostFunction`(이름, 인자·반환 타입, 콜백) 목록이다. 컴파일러는 이름과 타입을 보고, VM 은 번호(건 순서, 65536 개까지)로 부른다([`vm.md`](vm.md))
- 컴파일할 때와 돌릴 때 같은 `Host` 를 쓴다. 스케줄러는 모듈에 담긴 표시 이름·시그니처(`Host::Signature`)를 돌리는 호스트와 맞춰 보고(`CheckHost`) 다르면 거부한다
- 호스트 함수는 프레임을 쌓지 않고 그 자리에서 끝난다. 콜백 안에서 부른 인스턴스를 Despawn 해도 되고, 그러면 VM 이 그 트랙을 끝낸다
- 호스트가 스크립트 멤버를 소스의 이름으로 다루는 길(필드의 `FieldInit`·`GetField`·`SetField`·`ScriptInfo::FindField`, 상수의 `ScriptInfo::FindConstant`)은 `public` 멤버만 찾는다. 스크립트 멤버는 기본이 private 이고 내부 이름으로 들어간다([`language.md`](language.md) "스크립트와 상태", [`vm.md`](vm.md) "인스턴스와 상태 전환"). 데이터 파일이 이름으로 덮어쓰는 필드도 같다

## 거는 법

| 함수 | 거는 것 |
|---|---|
| `Bind(name, fn)` | 함수. 인자·반환 타입을 C++ 시그니처에서 읽는다 |
| `Property` | 괄호 없이 읽는 속성. 인자가 없거나 `HostSelf` 하나 |
| `ObjectBind`·`ObjectProperty` | `object` 핸들의 메서드·속성(`target.Damage(10)`). `HostSelf` 다음 첫 인자가 `ObjectHandle` |
| `BindWait`·`ObjectBindWait` | 멈추는 호스트 함수. `WaitResult<T>` 를 돌려준다 |
| `Enum`·`AddEnum` | 호스트 enum |
| `Add(HostFunction)` | 시그니처로 나타낼 수 없는 함수(가변 인자, 포맷 인자) |

등록 함수는 번호를, 잘못된 등록이면 -1 을 돌려주고 `error` 에 까닭을 적는다.

| C++ 타입 | 스크립트 타입 |
|---|---|
| `bool`·`int64_t`·`double` | `bool`·`int`·`float` |
| `std::string_view`·`std::string`, `ObjectHandle` | `string`, `object` |
| `Vec2`·`Vec3`·`Vec4`·`Quat`·`Color` | `vec2`·`vec3`·`vec4`·`quat`·`color` |
| `Value`(인자만) | 아무 값(`Any`) |
| `HostSelf`(첫 인자만, 스크립트 인자가 아니다) | 부른 트랙의 인스턴스 번호(`id`, 스크립트 밖이면 -1)와 핸들 |

- 그 밖의 C++ 타입(`int`, `float`)과 `Value` 반환은 `static_assert` 로 막는다. 스크립트의 식은 모두 컴파일 타임에 타입이 정해진다
- 호스트 enum 값을 주고받는 자리는 C++ 에서 `int64_t` 이고, 등록 이름에 enum 타입을 적어 스크립트 쪽 타입을 그 enum 으로 정한다("enum 타입 인자·반환")
- `loom::BindSelf`(`Loom/Embed/ObjectTable.h`)는 부른 스크립트의 게임 오브젝트를 찾아 첫 인자로 넘긴다
- `Add` 콜백은 일반 함수면 `HostCallback`(`HostCall&`, `std::string& error` → `bool`), 멈추는 함수(`waits = true`)면 `HostWaitCallback`(`HostWaitCall&` → `std::optional<std::string>`)을 쓴다. `args` 는 VM 레지스터를 복사 없이 보여 준다

## 이름 규칙

- 등록 이름에 인자 이름을 붙인다: `"SetHp(hp)"`. `Add` 가 `HostFunction::paramNames` 로 나눈다. 스크립트에 보이는 인자만 적고(`HostSelf`, `BindSelf` 의 오브젝트, `object` 멤버의 받는 쪽은 뺀다) 가변 인자는 이름 하나다. 수가 다르거나 식별자가 아니면 거부한다. 매니페스트·편집기 표시에만 쓴다
- 멈출 수 있는 함수(`waits`)는 이름이 `Wait` 로 시작하고, `Wait` 로 시작하면 멈출 수 있어야 한다. 트랙이 멈추는 자리가 이름으로 보인다
- 스크립트의 함수·변수·인자는 호스트 함수 이름을 쓸 수 없다(`이미 있는 이름이다`). `object` 멤버는 이름 공간이 따로이고 표시 이름이 `object.이름` 이다. `TickRate`·`Seconds` 는 언어 내장이라([`language.md`](language.md)) 호스트 이름으로 쓸 수 없다

## 인자 타입 검사

호출 자리에서 변수 대입과 같은 규칙(`Assignable`)으로 인자마다 맞춘다(`Compiler::EmitArgument`). `Any` 자리는 record·배열이 아니면 받고, `float` 자리의 `int`·enum 은 인자 레지스터만 `TOFLOAT` 로 바꾼다. 그 밖에 다르면 `인자 타입이 맞지 않는다(기대: X, 받은 값: Y)` 다. 불린 쪽은 다시 보지 않으므로 바인딩은 받은 값을 검사 없이 꺼낸다. 반환 타입도 컴파일러가 안다(`int i = Sqrt(4);` 는 오류).

## enum 타입 인자·반환

등록 이름에서 인자 이름 앞과 함수·속성 이름 앞에 호스트 enum 이름을 적으면 그 자리가 그 enum 타입이 된다. 스크립트의 선언 문법과 같은 순서다(타입, 이름).

```cpp
host.Enum("GuardSide", {{"Left", 0}, {"Right", 1}});
host.Bind("SetGuard(active, GuardSide side)", [](bool active, int64_t side) { … });
host.Bind("GuardSide Opposite(GuardSide side)", [](int64_t side) -> int64_t { … });
host.Property("GuardSide Side", []() -> int64_t { … });
```

- 컴파일러는 그 인자에 그 enum 의 값만 받는다. 그 enum 타입 변수에 넣는 것과 같은 규칙이라 정수와 다른 enum 은 `인자 타입이 맞지 않는다(기대: GuardSide, 받은 값: int)` 다. 반환은 그 enum 타입의 값이다(다른 enum 과 견줄 수 없고 `int`·`float` 자리에는 들어간다)
- C++ 쪽 값은 그대로 정수다. 적은 자리의 C++ 타입은 `int64_t`(`HostType::Int`)여야 하고 enum 은 그 함수보다 먼저 등록돼 있어야 한다. 아니면 등록을 거부한다(`등록된 호스트 enum 이 아니다('X'): 이름`, `enum 타입(X)을 적은 인자는 Int 여야 한다(받은 타입: float): 이름`). 스크립트가 선언한 enum 과 기본 타입 이름(`int`)은 적을 수 없다
- 적지 않은 `int` 인자·반환은 그대로 `int` 다(인자는 정수와 모든 enum 을 받는다). 함수마다 따로 적는다
- 가변 인자에 적으면 되풀이되는 인자가 모두 그 enum 이다. `object` 멤버는 받는 쪽 뒤의 인자와 반환에 적는다
- `Add` 로 걸 때는 같은 표기를 이름에 적거나 `HostFunction::paramEnums`(`params` 와 같은 자리, 적지 않은 인자는 빈 문자열)·`returnEnum` 을 채운다. 둘 다 적었는데 다르면 거부한다
- 호출 규칙은 그대로라 `Host::Signature` 와 바이트코드에 끼지 않는다. enum 타입을 적기 전에 컴파일한 모듈도 적은 뒤의 호스트에서 돈다

## 이벤트 핸들러의 인자 타입

호스트가 보내는 이벤트(`SendEvent`)의 인자는 스크립트의 `on` 핸들러가 정한다. 컴파일한 모듈은 스크립트마다 받는 이벤트를 `ScriptInfo::events`(`EventInfo`)로 남기므로, 호스트는 스크립트를 읽은 뒤 자기 이벤트 목록과 맞춰 이름·인자가 다른 핸들러를 거부할 수 있다.

- `ScriptInfo::FindEvent(이름)` 이 그 이벤트의 `EventInfo` 를 돌려준다(on 핸들러가 없으면 `nullptr`). `params` 는 인자의 `ValueType`, `paramEnums` 는 같은 자리의 enum 타입 이름이다. enum 이 아닌 인자는 빈 문자열이고 enum 인자의 `params` 는 `Int` 다
- enum 이름은 모듈 안 이름이다. 호스트 enum 은 등록 이름, 네임스페이스의 enum 은 `"Ns.이름"`, private enum 은 `"__private#<파일 번호>#이름"`(표시는 `DisplaySymbolName`)이다. 스크립트 enum 은 호스트 enum 과 같은 이름을 쓸 수 없으므로, 문자열이 호스트 enum 이름과 같으면 그 호스트 enum 이다
- 한 스크립트에서 같은 이벤트는 모든 상태와 상속한 핸들러에서 인자의 타입과 enum 타입이 같아야 한다. `on Hit(StrikeKind k)` 와 `on Hit(int k)` 를 함께 두면 컴파일 오류(`이벤트 Hit 의 인자가 다른 상태의 것과 다르다`)다

```cpp
// Hit(StrikeKind kind, string chip) 을 받는 스크립트만 통과시킨다
const loom::EventInfo* hit = script.FindEvent("Hit");
const bool ok = !hit || (hit->params == std::vector{loom::ValueType::Int, loom::ValueType::String} &&
                         hit->paramEnums == std::vector<std::string>{"StrikeKind", ""});
```

## 속성

- 인자 없이 값을 돌려주는 호스트 함수다(`property`). 괄호 없이 읽는다(`int here = Position;`). 이름은 지역 변수 → 상수 → 필드 → 속성 순서로 찾는다
- 속성에 넣거나 괄호를 붙이면 컴파일 오류다. 받는 쪽 없는 속성(`Health`)은 스크립트가 붙은 오브젝트의 것이므로 콜백이 `HostSelf` 로 고른다

## 멈추는 호스트 함수

일을 시작하고 "끝났나?" 를 묻는 함수를 맡긴 채 돌아온다. 트랙은 끝날 때까지 멈춘다.

```cpp
host.BindWait("WaitMoveTo(target)", [world](HostSelf self, int64_t target) -> WaitResult<int64_t> {
    if (world->At(self.id, target)) return WaitResult<int64_t>::Done(0);  // 멈추지 않는다
    world->StartMove(self.id, target);
    return WaitResult<int64_t>::Pending([world, self] { return world->Arrived(self.id); });  // 끝나면 값
});
```

- `Pending(poll, onCancel)` 은 `poll` 이 값을 돌려줄 때(`WaitResult<void>` 는 `true`) 그 값으로 이어 돈다. `Fail` 은 런타임 오류다. `Add` 로 걸 때는 `waits = true` 에 `waitCallback` 을 두고 `HostWaitCall::waitUntil`·`onCancel` 을 채운다
- 스케줄러가 틱마다(한 틱에 여러 번일 수도 있다) 묻는다. 묻는 함수는 월드를 바꾸지 않는다
- `onCancel` 은 끝나기 전에 트랙이 끊길 때(`go`, `watch` 끊김, 같은 `on` 이벤트 재시작, Despawn)만 부른다
- 식 한가운데서 불러도 트랙 전체가 멈췄다가 이어 계산한다. 멈출 수 없는 자리(`update`·`exit`, `watch`·`until` 조건, `defer`)에서 부르면 컴파일 오류다

## 호출 경로

- 일반 함수(`waits == false`, `Add` 로 건 가변 인자 함수 포함)는 모두 `HostCall`(POD)과 64바이트 SBO 기반 `HostCallback` 으로 호출해 `std::function`·`std::optional` 할당 비용이 없다.
- 멈추는 함수(`waits == true`)만 `HostWaitCall` 과 `HostWaitCallback` 을 쓴다.

## 문자열, 포맷, 커스텀 타입, enum

- 돌려주는 문자열은 `StringPool::InternDynamic` 으로 인터닝하고 틱 끝에 문자열 GC 가 회수한다. `std::string_view` 인자는 풀을 가리키므로 콜백 밖으로 들고 나가려면 `std::string` 으로 받는다
- `FormatValues` 는 `{n}` 자리에 n 번 인자를 넣는다(`{{`·`}}` 는 중괄호). 잘못된 포맷은 런타임 오류이고, `HostFunction::formatParam` 을 주면 상수 포맷 문자열을 컴파일 타임에도 검사한다
- `loom::HostTypeTraits<T>` 를 특수화하면(`kSupported`, `kCanReturn`, `kType`, `FromValue`, `ToValue`) 엔진 타입을 래퍼 없이 쓴다
- `host.Enum("SpikeState", {{"Retracted", SpikePhase::Retracted}, ...})` 는 스크립트 enum 과 같은 전역 enum 이 되어 선언 없이 `SpikeState.Retracted` 로 쓴다

## 표준 함수

`AddStandardLibrary(host)` 가 수학, 정수판(`MinInt` 등), 비트 연산·플래그(`BitAnd`, `HasFlag` 등), 각도·보간(`Rotate2`, `DeltaAngle`, `MoveTowards2` 등), UTF-8 글자 단위 문자열, 벡터·쿼터니언·색 연산, 결정적 난수(`RandomWeighted` 포함)를 건다. 목록은 `Include/Loom/StdLib.h` 머리 주석과 `host_manifest.json` 에 있다.

- 실수판은 인자·결과가 `float` 라서 `int hp = Min(hp, 100);` 은 오류다. 정수 결과는 `*Int` 판을 쓴다
- 난수 상태(`StandardRandom`, SplitMix64)는 호스트에 붙어 스케줄러를 새로 만들어도 이어지므로 판을 다시 시작할 때 `Seed` 로 판 시드를 넣는다. 게임 C++ 난수는 `StandardRandom` 을 따로 만들고, 흐름(스크립트, 월드, 연출)끼리 섞지 않는다

## 테스트 호스트

`loom` CLI, 골든 테스트, 매니페스트 없는 `.loom` 을 여는 언어 서버는 표준 함수에 `AddTestFunctions`(`print`, `Log`, `Assert`, `WaitSay` 등, 목록은 `Source/Loom/Debug.h`)를 더한다. 가짜 월드(`FakeWorld`)는 스케줄러 다음에 한 칸 움직이는 액터 하나라서 틱 0 에 `WaitMoveTo(3)` 하면 틱 3 에 이어 돈다.

## 매니페스트와 `loom check`

- `Host::ExportManifestJson(tickRate, sourceBase)` 은 호스트가 스크립트를 컴파일하는 틱 레이트(`tickRate`)와 enum·함수 시그니처(`paramNames` 포함)를 등록 순서의 JSON 으로 낸다. enum 타입을 적은 함수에만 `paramEnums`(`params` 와 같은 자리, 적지 않은 인자는 빈 문자열)·`returnEnum` 이 붙고, 이 필드가 없는 매니페스트는 적지 않은 것으로 읽는다. 항목마다 등록한 C++ 파일을 `sourceBase` 기준 상대 경로 `source` 로 적는다(언어 서버의 정의로 이동). 등록 함수(`Bind`·`Add`·`Enum` 등)가 `std::source_location` 기본 인자로 부른 자리의 파일을 `HostFunction::source`·`HostEnum::source` 에 남긴다. 그래서 등록을 감싸는 도우미는 `where` 를 받아 넘겨야 한다(`BindSelf`·`BindObjectProperty` 처럼). 줄 번호는 적지 않는다(C++ 를 고칠 때마다 매니페스트가 바뀌지 않게). 게임 실행 파일은 `--dump-host <경로>` 면 `DumpHostManifest(host, 경로, 틱 레이트)` 로 이것만 쓰고 끝나고(`WriteHostManifest` 는 있는 파일과 줄바꿈만 다르면 파일을 건드리지 않는다), `build.bat` 이 이렇게 `Game/<게임>/host_manifest.json` 을 다시 쓴다. 다른 엔진도 덤프할 때 자기 틱 레이트를 넘긴다
- `Host::ImportManifestJson()` 은 호스트에 합치고(`source` 는 적힌 그대로, 없으면 비워 둔다), 받을 자리를 주면 `tickRate` 를 돌려준다(없으면 기본 60, 1 미만은 거부). 있는 이름은 시그니처(enum 타입 포함)가 같아야 하고, 새 함수는 부르면 런타임 오류를 내는 자리표시자다. 함수가 적은 enum 타입은 그 매니페스트나 호스트에 있는 enum 이어야 한다. 실패하면 `Host` 를 바꾸지 않는다
- `loom check --host Game/<게임>/host_manifest.json <파일|폴더>...` 는 게임 빌드 없이 매니페스트의 틱 레이트로 컴파일 검사한다(`--tick-rate N` 이 있으면 그것을 쓴다). `--host` 가 없으면 표준 함수만, `--test-host` 는 테스트 함수를 더한다. `--mod <모드 Scripts 폴더>`(여러 번, `Mods/<모드>/Scripts`)는 기본 스크립트 폴더 하나 위에 게임과 같은 규칙으로 모드를 적은 순서대로 얹어 검사하고, 대소문자 오류가 있으면 모드 폴더와 함께 찍고 종료 코드 1 로 끝난다([`framework.md`](framework.md) "모드"). 스크립트를 고칠 때는 C++ 대신 매니페스트에서 이름을 찾는다

## 호스트 쪽 도구

- `ScriptRuntime` 은 호스트·모듈·스케줄러·런타임 오류를 묶는다. 스크립트 폴더(하위 폴더까지 상대 경로 순서, `LoadDirectory` 의 `mods` 로 모드 폴더를 얹는다)나 바이트코드를 읽어 모듈을 바꾸고, 컴파일이 실패하거나 `ModuleCheck` 가 거절하면 돌던 모듈과 스케줄러를 그대로 둔다. 그래서 핫 리로드가 실패해도 게임은 계속 돈다. 바꾸면 옛 트랙을 끊고 문자열 풀도 새로 만들므로 옛 `StringId` 를 들고 있지 않는다
- `RuntimeTools.h`: `TraceRecorder` 는 상태 전환·이벤트·시그널의 최근 줄을 남긴다(건 스케줄러보다 오래 살아야 한다). `FormatRuntimeError` 는 오류와 호출 스택을 로그 여러 줄로 적는다. `ReadFolderFiles` 는 순회 순서에 기대지 않는 폴더 읽기, `SourceWatcher` 는 핫 리로드 감지, `DumpHostManifest` 는 `--dump-host` 처리다
- `Embed/` 는 엔진과 상관없는 헤더만인 임베딩 도구다. Loom 헤더와 표준 라이브러리에만 기댄다
  - `ObjectTable.h`: `ObjectTable` 은 스크립트 인스턴스와 값 구조체(`int instance` 필드)의 테이블이다. 원소가 `deque` 라 도는 중에 스폰해도 참조가 산다. 스케줄러를 바꾸면 `Clear` 로 Despawn 없이 버린다. `BindSelf`·`BindObjectProperty` 는 부른 인스턴스나 핸들로 오브젝트를 찾아 self 동사와 object 속성을 건다
  - `ScriptSlot.h`: 엔티티 없이 한 칸에 하나만 도는 스크립트(게임 모드, 방 컨트롤러, 유물, 스킬)를 세대 핸들로 붙잡는다. 스크립트가 스스로 끝나 번호가 다른 인스턴스에 다시 쓰여도 그 인스턴스를 지우거나 이벤트를 보내지 않는다. 스크립트를 다시 읽어 스케줄러가 바뀌면 `Forget` 으로 칸만 비운다
  - `ChoicePrompt.h`: 스크립트가 대기 호스트 함수로 띄우고 플레이어 답을 기다리는 질문(대사, 선택지)과 그 대기 함수 `MakeWaitChoose`. 질문마다 `serial` 이 늘어 다른 질문에 밀린 대기는 답을 받지 못한다. 입력과 화면은 게임이 정한다
  - `FixedLoop.h`: 프레임 시간을 모아 고정 틱으로 나눈다. 컴파일에 준 `tickRate` 로 돌리고, 프레임이 튀면 누적을 잘라 따라잡기를 멈춘다. `Alpha()` 는 남은 누적 시간의 틱 비율로, 틱 사이를 보간하는 호스트가 쓴다
- `HeadlessTest.h` 는 테스트 실행 파일의 러너 도우미다. 테스트 함수는 실패하면 `reason` 에 사유를 적고 `false` 를 돌려준다
- `Loom/Json.h` 는 매니페스트·LDtk·데이터 파일을 읽는 DOM 이다(쓰기는 없다). RFC 8259 를 엄격히 따르고 중첩 깊이에 한도가 있으며, 소수점·지수 없는 정수 리터럴은 정확한 int64 로 든다. 오류는 `줄:칸: 까닭`, `JsonReader` 는 `경로: 까닭` 으로 자리를 알린다
