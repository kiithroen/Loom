# 로드맵

Loom 스크립트 엔진과 raylib 기반 Pyxel 스타일 레트로 게임(PC·웹·안드로이드) 출시를 목표로 한다([`architecture.md`](architecture.md), [`game.md`](game.md)).

## 3단계: 3플랫폼 출시 준비 (다음 작업)

- 웹(Emscripten)·안드로이드 터치 조작 점검 및 패키징
- 2계층 프레임워크 모듈화 및 횡스크롤 샘플 추가([`sample_sideview.md`](sample_sideview.md))
- 큰 소스 파일을 역할별로 나눈다: `Source/Loom/Compiler.cpp`(식·문·스크립트/상태 방출), `Source/Loom/Serializer.cpp`, `Game/World.cpp`(런·층 관리, 받침대·보상, 플레이어 틱), `Game/WorldHost.cpp`(액터·전투·방·대기 바인딩), `Tests/Runner.cpp`(묶음별)

## 참고

- 구조는 Uncharted 2 의 상태 스크립트(Jason Gregory, GDC 2009 "State-Based Scripting in Uncharted 2")를 따른다. 원본은 Scheme 문법이다
- VM 은 "The Implementation of Lua 5.0"(Ierusalimschy, de Figueiredo, Celes)의 레지스터 방식을 따른다
