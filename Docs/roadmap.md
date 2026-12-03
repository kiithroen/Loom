# 로드맵

Loom 스크립트 엔진과 raylib 기반 Pyxel 스타일 레트로 게임(PC·웹·안드로이드) 출시를 목표로 한다([`architecture.md`](architecture.md), [`game.md`](game.md)).

## 스크립트 언어 개선

끊김 경로가 보이고, 정적 타입이고, 힙·클로저가 없고, 결정적이라는 장점은 그대로 두고 적 스크립트의 중복을 줄인다. 단계마다 적 4종과 보스를 다시 쓴 뒤 `Game/*` 테스트가 그대로 통과해야 한다.

- 레코드 행 참조. 상수 레코드 배열의 행을 읽기 전용으로 가리키는 값이다(`Step s = PHASE1[i];`, `void RunStep(Step s)`, `RunStep(PHASE2[i])`).
  같은 레코드 타입의 표들을 필드별 상수 배열 하나로 이어 두고, 행은 그 안의 번호(레지스터 한 칸)로 다룬다. `PHASE2[i]` 는 그 표의 시작 번호 + `i` 이고 그 표의 길이로 범위를 검사한다.
  필드 읽기는 지금처럼 `LOADELEM` 하나다. 런타임에 행을 만들거나 고칠 수 없고, 초기값 없는 선언(`Step s;`)은 오류다.
  enum 타입 필드(`Move move;`)와 레코드 하나짜리 상수(`const Step HEAVY = { … };`)도 함께 넣는다. 보스 패턴표를 짤 때 한다

## 스크립트 엔진 남은 일

- `UNWATCH` 의 빈 목록 가드. 지금 VM 은 걸린 watch 가 없어도 꺼내서(`watches_.pop_back()`) 조작된 바이트코드로 미정의 동작을 일으킬 수 있다.
  `UNDEFER` 처럼 목록이 비면 넘어가게 한다
- 바이트코드 검증의 watch·defer 짝 흐름 분석. 명령 위치마다 그 함수에서 건 watch·defer 수를 따져 갈림길에서 맞는지 보고,
  `UNWATCH` 가 걸린 watch 없이, `UNDEFER k` 가 그 함수에서 건 것보다 많이 꺼내지 못하게 한다. 지금은 `UNDEFER` 가 부른 쪽이 건 defer 를 꺼내 먼저 돌릴 수 있다.
  외부에서 만든 바이트코드(모드 등)를 받게 될 때 한다
- 웹 빌드에서 `kMaxNestedTracks` 단까지 겹친 defer·watch 조건이 Emscripten 기본 스택 안에 드는지 확인한다. PC Debug 빌드에서만 돌려 봤다

## 2단계: 아트·오디오·도구 (다음 작업)

- 칩튠 효과음·BGM 추가
- ASCII 방 템플릿을 출력하는 단독 웹 기반 심플 맵 에디터 제작

## 3단계: 콘텐츠 확장 및 3플랫폼 출시 준비

- 2~3층 테마 변주, 추가 적·유물·보스
- 웹(Emscripten)·안드로이드 터치 조작 점검 및 패키징

## 참고

- 구조는 Uncharted 2 의 상태 스크립트(Jason Gregory, GDC 2009 "State-Based Scripting in Uncharted 2")를 따른다. 원본은 Scheme 문법이다
- VM 은 "The Implementation of Lua 5.0"(Ierusalimschy, de Figueiredo, Celes)의 레지스터 방식을 따른다
