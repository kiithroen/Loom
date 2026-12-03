# 로드맵

Loom 스크립트 엔진과 raylib 기반 Pyxel 스타일 레트로 게임(PC·웹·안드로이드) 출시를 목표로 한다([`architecture.md`](architecture.md), [`game.md`](game.md)).

## 스크립트 언어 개선

끊김 경로가 보이고, 정적 타입이고, 힙·클로저가 없고, 결정적이라는 장점은 그대로 두고 적 스크립트의 중복을 줄인다. 단계마다 적 4종과 보스를 다시 쓴 뒤 `Game/*` 테스트가 그대로 통과해야 한다.

- 상태 안의 `ignore 이벤트, …;` 선언. 스크립트 전체에 붙은 `on` 을 그 상태에서 막는다(사망 상태의 빈 핸들러 대체). 없는 이벤트 이름은 컴파일 오류
- 컴파일 타임 상속 `script Slime : Enemy`. 컴파일러가 펼치고 런타임 디스패치는 없다. 같은 이름의 상태·핸들러는 덮어쓰고 필드는 초기값만 바꾼다. `language.md` 와 `scripts.md` 의 상속 서술 불일치를 같이 정리한다
- `defer 문장;`. 정상 종료·`watch` 컷·`go`·이벤트 재시작으로 프레임을 버릴 때 역순으로 돈다. 본문은 멈출 수 없다. 직렬화에 defer 목록을 포함한다. 들어오면 `Telegraph` 를 defer 로 바꾸고 상태의 `exit` 정리를 지운다
- 값 레코드(레코드를 함수 인자·지역 변수로 전달). 상속까지 한 뒤에도 옵션 묶음을 넘기는 패턴이 필요할 때만

## 2단계: 아트·오디오·도구 (다음 작업)

- 칩튠 효과음·BGM 추가
- ASCII 방 템플릿을 출력하는 단독 웹 기반 심플 맵 에디터 제작

## 3단계: 콘텐츠 확장 및 3플랫폼 출시 준비

- 2~3층 테마 변주, 추가 적·유물·보스
- 웹(Emscripten)·안드로이드 터치 조작 점검 및 패키징

## 참고

- 구조는 Uncharted 2 의 상태 스크립트(Jason Gregory, GDC 2009 "State-Based Scripting in Uncharted 2")를 따른다. 원본은 Scheme 문법이다
- VM 은 "The Implementation of Lua 5.0"(Ierusalimschy, de Figueiredo, Celes)의 레지스터 방식을 따른다
