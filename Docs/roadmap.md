# 로드맵

언어와 샘플 게임([`game.md`](game.md))을 같이 키운다. 게임 기능은 스크립트로 쓸 거리가 생기는 만큼만 늘린다.

## 다음 작업

1. **문법 확정.** 샘플 게임의 적·방 스크립트를 가정해 옮겨 적어 보고, 어색한 곳을 고친 뒤 [`language.md`](language.md) 의 문법 절을
   빠짐없이 쓴다(선언, 식, 연산자 우선순위, 제어문, 함수, 상수 테이블). 샘플 게임의 시점을 먼저 정한다([`game.md`](game.md))
2. **CMake 뼈대.** VM 라이브러리, CLI 러너(`loom run file --ticks N`, 디스어셈블), raylib 게임 실행 파일 셋을 한 빌드로 묶는다. 테스트 러너
3. **최소 수직 슬라이스.** 상태 하나, `enter`, `wait`, 호스트 함수 호출까지 렉서 → 파서 → 컴파일러 → 레지스터 VM 을 한 줄로 관통한다.
   디스어셈블러를 이때 같이 만든다
4. **상태·핸들러·트랙·시그널·`go`, 시간 제한 대기, `watch`.** 가짜 월드로 틱 단위 테스트
5. **게임에 적 하나.** 다가와서 치고, 맞으면 끊긴다(`update` 에서 `go`). 게임 창에서 돌려 확인한다
6. **틱당 명령 예산과 오류 보고.** 줄·열, 스택 트레이스
7. **그 뒤로는 게임이 끈다.** 적 종류, 방 이벤트, 보스를 더하면서 필요한 언어 기능을 하나씩 더한다
8. **에디터 지원.** VS Code 문법 하이라이트

## 참고

- 구조는 Uncharted 2 의 상태 스크립트(Jason Gregory, GDC 2009 "State-Based Scripting in Uncharted 2")를 따른다. 원본은 Scheme 문법이다
- VM 은 "The Implementation of Lua 5.0"(Ierusalimschy, de Figueiredo, Celes)의 레지스터 방식을 따른다
- 스크립트 패턴의 기준은 HD2DSoul 의 `Game/Data/Scripts/` (QuickJS 제너레이터 기반)이다
