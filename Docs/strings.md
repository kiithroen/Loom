# 문자열과 GC

코드: [`Include/Loom/Value.h`](../Include/Loom/Value.h)·[`Value.cpp`](../Source/Loom/Value.cpp)(`StringPool`), [`Source/Loom/StdLib.cpp`](../Source/Loom/StdLib.cpp), [`Source/Loom/Scheduler.cpp`](../Source/Loom/Scheduler.cpp)(`CollectGarbage`).
테스트: `Tests/Vm/strings.loom`, `Tests/CoreApiTests.cpp`(`Api/string_gc`).

## 연산과 표준 함수

- **`string + string`**: `CONCAT` 명령으로 두 문자열을 잇는다. 암시적 형변환은 없으며, 다른 타입을 붙일 때는 `ToString(x)` 를 쓴다. 컴파일 타임 상수끼리의 `+` 는 상수 접기로 `Intern` 된다.
- **UTF-8 코드 포인트 단위**: `StrLen`, `Substr`, `Find` 는 바이트가 아니라 UTF-8 코드 포인트(글자) 단위로 센다.

| 함수 | 타입 | 설명 |
|---|---|---|
| `StrLen(s)` | `string → int` | UTF-8 코드 포인트 수 |
| `Substr(s, start, len)` | `string, int, int → string` | `start` 번째 글자부터 최대 `len` 글자 |
| `Find(s, needle)` | `string, string → int` | 처음 나오는 글자 위치(없으면 -1, 빈 문자열은 0) |
| `Contains(s, needle)` | `string, string → bool` | 포함 여부 |
| `StartsWith(s, prefix)` | `string, string → bool` | 접두사 일치 여부 |
| `EndsWith(s, suffix)` | `string, string → bool` | 접미사 일치 여부 |
| `ToString(x)` | `any → string` | `ToDisplayString` 결과 문자열 |

## 표시-청소(Mark-Sweep) GC

- **영구·동적 분리**: `Value` 는 `const std::string*` 대신 `StringId(uint32_t)` 핸들을 가진다. 컴파일 타임 상수 문자열은 `StringPool::Intern` 으로 영구(`pinned`) 등록되어 회수되지 않는다. 실행 중 `CONCAT` 이나 호스트 함수(`ToValue`, `ToString` 등)가 만든 문자열은 `InternDynamic` 으로 등록된다.
- **잎(leaf) 전용 스윕**: 문자열은 다른 VM 값을 가리키지 않으므로 그래프 추적 없이 루트만 선형 스캔한다.
  - 살아있는 트랙(`!killed`, `Finished`/`Failed` 제외)의 값 스택(`Track::MarkStrings`)
  - `Spawn` 으로 띄워 끝난 트랙의 결과(`Track::Result`, 호스트가 `At(id)` 로 읽는다)
  - 살아있는 스크립트 인스턴스의 필드(`Instance::fields`)
  - 이벤트 큐에 대기 중인 인자(`PendingEvent::args`)
- **실행 시점**: `Scheduler::Tick()` 끝에서 `DynamicCount() >= gcThreshold_`이면 자동으로 회수한다. `SetGcThreshold(0)` 으로 끄고 `CollectGarbage()` 를 수동으로 부를 수도 있다.
  틱 도중(호스트 함수 안, `FlushEvents` 중)에 부르면 회수하지 않고 0 을 돌려준 뒤 그 틱 끝에 회수한다. 도는 `update`·`exit`·defer 의 임시 트랙과 꺼내 둔 이벤트 인자는 루트에 없기 때문이다.
- **호스트가 든 StringId 는 루트가 아니다**: 회수된 칸은 세대 번호 없이 다시 쓰이므로, `GetField` 따위로 받은 동적 문자열을 틱을 넘겨 쓰려면 그 자리에서 `std::string` 으로 복사하거나 `Intern` 으로 영구 등록한다.
