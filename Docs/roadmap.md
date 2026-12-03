# 로드맵

Loom 스크립트 엔진과 raylib 기반 Pyxel 스타일 레트로 게임(PC·웹·안드로이드) 출시를 목표로 한다([`architecture.md`](architecture.md), [`game.md`](game.md)).

## 스크립트 엔진 남은 일

- 바이트코드 검증의 watch·defer 짝 흐름 분석. 명령 위치마다 그 함수에서 건 watch·defer 수를 따져 갈림길에서 맞는지 보고,
  `UNWATCH`·`UNDEFER k` 가 그 블록에서 건 것만 풀게 한다. 지금 VM 은 짝이 어긋나도 그 함수에서 건 것만 풀어 메모리는 안전하지만,
  같은 함수 안에서 바깥 블록의 것을 일찍 풀 수는 있다. 외부에서 만든 바이트코드(모드 등)를 받게 될 때 한다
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
