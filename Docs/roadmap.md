# 로드맵

Loom 스크립트 엔진과 raylib 기반 Pyxel 스타일 레트로 게임(PC·웹·안드로이드) 출시를 목표로 한다([`architecture.md`](architecture.md), [`game.md`](game.md)).

## 3단계: 3플랫폼 출시 준비 (다음 작업)

- 웹(Emscripten)·안드로이드 터치 조작 점검 및 패키징
- PC 개발용 인게임 디버그 UI(Dear ImGui + rlImGui) 구현([`debug_ui.md`](debug_ui.md))
- 2계층 프레임워크 모듈화 및 횡스크롤 샘플 추가([`sample_sideview.md`](sample_sideview.md))

## 참고

- 구조는 Uncharted 2 의 상태 스크립트(Jason Gregory, GDC 2009 "State-Based Scripting in Uncharted 2")를 따른다. 원본은 Scheme 문법이다
- VM 은 "The Implementation of Lua 5.0"(Ierusalimschy, de Figueiredo, Celes)의 레지스터 방식을 따른다
