# 로드맵

Loom 스크립트 엔진과 raylib 기반 Pyxel 스타일 레트로 게임(PC·웹·안드로이드) 출시를 목표로 한다([`architecture.md`](architecture.md), [`game.md`](game.md)).

## 1단계: 플레이 가능한 1층 프로토타입 (도형·색상 플레이스홀더)

1. 시드 기반 1층 던전 트리 생성기 + `20×10` ASCII 방 템플릿 로더(F5 핫 리로드 포함) + 슬라이드 방 전환 + 상단 20px HUD(하트·미니맵·유물)
2. 전투·패링 시스템(4방향 스냅 근접 베기·넉백·풀피 검기, B 가드 유지 + 연타 감쇠 저스트 패링, 투사체 및 반사, 히트스톱)
3. `.loom` 방 연출·주기 가시 함정·적 3종(슬라임·해골 궁수·해골 기사) 스크립트 및 호스트 바인딩
4. 보물 방 유물 받침대(유물 5종) + 보스 2페이즈(`CryptGuardian`) `.loom` 스크립트 + 클리어/사망 및 새 시드 재시작
5. 헤드리스 틱 단위 자동 테스트(`Tests/Runner.cpp`) 확장

## 2단계: 아트·오디오·도구

- 지하묘지 제한 팔레트 확정, `16×16` 스프라이트 시트(주인공 3방향·적 쿼터뷰 2방향·보스 정면) 및 던전 타일셋 적용
- 칩튠 효과음·BGM 추가
- ASCII 방 템플릿을 출력하는 단독 웹 기반 심플 맵 에디터 제작

## 3단계: 콘텐츠 확장 및 3플랫폼 출시 준비

- 2~3층 테마 변주, 추가 적·유물·보스
- 웹(Emscripten)·안드로이드 터치 조작 점검 및 패키징

## 참고

- 구조는 Uncharted 2 의 상태 스크립트(Jason Gregory, GDC 2009 "State-Based Scripting in Uncharted 2")를 따른다. 원본은 Scheme 문법이다
- VM 은 "The Implementation of Lua 5.0"(Ierusalimschy, de Figueiredo, Celes)의 레지스터 방식을 따른다
