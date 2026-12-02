# 로드맵

Loom 스크립트 엔진과 raylib 기반 Pyxel 스타일 레트로 게임(PC·웹·안드로이드) 출시를 목표로 한다([`architecture.md`](architecture.md)).

## 다음 작업

2계층(raylib 게임 프레임워크) 구축:
1. 가상 해상도 캔버스(`RenderTexture2D` + `TEXTURE_FILTER_POINT` + 정수 스케일링/레터박스)
2. 플랫폼별 메인 루프 분리(PC / Emscripten `emscripten_set_main_loop` / 안드로이드 라이프사이클)
3. 입력 추상화(키보드·게임패드·화면 터치 통합) 및 오디오/리소스 로더(`.loomc` 및 헤더 임베드 로드)
4. 공통 엔티티-`ObjectHandle` 브리지 및 헤드리스 고정 틱 런타임 분리

## 참고

- 구조는 Uncharted 2 의 상태 스크립트(Jason Gregory, GDC 2009 "State-Based Scripting in Uncharted 2")를 따른다. 원본은 Scheme 문법이다
- VM 은 "The Implementation of Lua 5.0"(Ierusalimschy, de Figueiredo, Celes)의 레지스터 방식을 따른다
