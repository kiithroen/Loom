# 로드맵

언어와 샘플 게임([`game.md`](game.md))을 같이 키운다. 학습용이라 단계를 작게 자르고, 단계마다 그 부분의 구현 설명 문서를 같이 쓴다.
단계 하나는 "돌려 볼 수 있는 것 + 골든 테스트 + 설명 문서" 로 끝난다.

## 다음 작업

1. **게임 연결 전 정비.** 게임 루프를 붙이기 전에 런타임 수명·실행 순서·호스트 API·버그를 정리한다.
   - **`enter`·`update` 실행 순서 수정** (`Source/Loom/Scheduler.cpp`): `SpawnScript` 직후 틱 0, `on` 핸들러의 `go` 직후, `update` 중 `SpawnScript` 호출 시 새 상태의 `enter`보다 `update`(및 `exit`)가 먼저 도는 문제를 고친다.
   - **인스턴스 수명과 트랙 정리** (`Source/Loom/Scheduler.h`, `Scheduler.cpp`): 인스턴스 파괴 API(`Despawn`)를 추가하고, 끝났거나 끊긴 트랙을 정리하며, 끊긴 트랙의 `hostWait_`를 즉시 해제한다.
   - **멈추는 호스트 함수 취소 알림** (`Source/Loom/Host.h`, `Vm.cpp`, `Scheduler.cpp`): `go`, `watch` 끊김, 같은 `on` 이벤트 재시작, 인스턴스 파괴 시 대기 중인 호스트 함수에 취소를 알린다(`watch.md`, `dialogue.md`의 끊긴 대화창 닫기 등).
   - **호스트 바인딩·조회 API 개선** (`Source/Loom/Host.h`, `Scheduler.h`, `Proto.h`): `Host::Bind`·`Host::Property`에서 `self`(인스턴스 번호) 전달을 지원하고, `Host::Bind`의 `std::string` 인자 타입 불일치(`TypeOf`·`FromValue`)를 수정한다. 스크립트·상태 이름 기반 조회 헬퍼를 추가한다.
   - **`SendEvent` 결과 구분** (`Source/Loom/Scheduler.cpp`): 스크립트가 선언하지 않은 이벤트(정상 무시)와 인자 수·타입 불일치(오류)를 호출 쪽에서 구분할 수 있게 반환 형식을 나눈다.
   - **기타 버그 수정**: `AlwaysReturns`에서 `go`를 종료 경로로 인정(`Source/Loom/Compiler.cpp`), `build.bat` 2행 UTF-8 `rem` 주석 깨짐 수정, `ParseLiteral`의 실수·초 리터럴 파싱 및 오버플로우 검사(`Parser.cpp`·`Compiler.cpp`), 테스트 호스트 `WaitChoose` 동시 호출 시 빈 `answers` 참조 방지(`Source/Loom/Debug.cpp`).
2. **게임 연결.** raylib 창, 탑다운 이동, 적 하나를 스크립트로([`game.md`](game.md)). 언어 쪽은 대기·트랙·스크립트·이벤트·시그널·조건 대기·`watch`·명령 예산·오류 보고가 있다(`Docs/scheduler.md`, `scripts.md`, `events.md`, `signals.md`, `wait_until.md`, `watch.md`, `budget.md`, `errors.md`).
   - 이 단계에서 정할 것: 다중 파일 컴파일(또는 다중 모듈 실행), `SpawnScript` 초기 필드값·`tag` 전달, 오브젝트 핸들(다른 오브젝트 참조·이벤트 전송, `events.md`), `vec2` 값 타입, 호스트 함수 256개 상한(`CALLHOST` C 피연산자) 확장 여부, 멈추는 호스트 함수의 `Wait` 접두사 강제 유지 여부.
   - 대화는 테스트 호스트의 `WaitSay`·`WaitChoose` 모양으로 짠다(`Docs/dialogue.md`, 샘플 `Tests/Tracks/dialogue.loom`).
   - 게임 기능은 스크립트로 쓸 거리가 생기는 만큼만 늘린다.
3. **스크립트 사용성 개선.** 실제 게임 스크립트 작성 마찰을 줄인다.
   - **문맥 키워드 완화** (`Source/Loom/Lexer.cpp`, `Parser.cpp`): `initial`·`enter`·`exit`·`update`·`on`·`until` 등 위치가 정해진 키워드를 전역 예약어에서 풀어 변수·필드 이름으로 쓸 수 있게 한다.
   - **정수 수학 함수** (`Source/Loom/StdLib.cpp`): `Abs`·`Min`·`Max`·`Clamp`가 `float`만 돌려주는 불편을 해소한다(정수판 추가, 오버로드, 또는 형변환 도입).
   - **`track` 블록 위치 완화** (`Source/Loom/Compiler.cpp`): `if`·`while`·`for` 등 일반 블록 안에서도 `track` 블록과 합류를 쓸 수 있게 한다.
   - **현재 상태 확인** (`Docs/scripts.md`): 스크립트 바로 아래의 `update`에서 중복 `bool` 필드 없이 현재 상태를 확인하거나 특정 상태에서 전역 `update`를 끌 수 있게 한다.
   - **`const` 선언과 `switch`**: 렉서에 예약만 된 `const` 구현 및 `switch` 문장 추가.
   - **포맷 문자열 컴파일 타임 검사**: 상수 포맷 문자열을 받는 호스트 함수의 `{n}` 인자 번호 오류를 컴파일 타임에 잡는다.
4. **기본 문자열 라이브러리.** 잇기·자르기·찾기 같은 함수. 실행 중 문자열이 생기므로 문자열 전용 표시-청소 GC 를 같이 넣는다(문자열은 다른 값을 가리키지 않는 잎이라 표시가 단순하다. 틱 사이에 돌린다).

## 참고

- 구조는 Uncharted 2 의 상태 스크립트(Jason Gregory, GDC 2009 "State-Based Scripting in Uncharted 2")를 따른다. 원본은 Scheme 문법이다
- VM 은 "The Implementation of Lua 5.0"(Ierusalimschy, de Figueiredo, Celes)의 레지스터 방식을 따른다
- 스크립트 패턴의 기준은 HD2DSoul 의 `Game/Data/Scripts/` (QuickJS 제너레이터 기반)이다
