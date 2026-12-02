# 로드맵

Loom 스크립트 엔진과 raylib 기반 Pyxel 스타일 레트로 게임(PC·웹·안드로이드) 출시를 목표로 한다.

## 다음 작업

- raylib 3플랫폼 게임 레이어: 가상 해상도 캔버스(저해상도 정수 스케일링/레터박스), Emscripten 웹 메인루프, 입력 추상화(키보드·게임패드·터치), 안드로이드 패키징 및 오디오/라이프사이클 대응

## 참고

- 구조는 Uncharted 2 의 상태 스크립트(Jason Gregory, GDC 2009 "State-Based Scripting in Uncharted 2")를 따른다. 원본은 Scheme 문법이다
- VM 은 "The Implementation of Lua 5.0"(Ierusalimschy, de Figueiredo, Celes)의 레지스터 방식을 따른다
