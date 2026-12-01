# 로드맵

## 다음 작업

1. **문법 확정.** [`language.md`](language.md) 의 "정하지 않은 것" 을 정하고, HD2DSoul 스크립트 몇 개(근접 잡몹, 보스, 프롤로그 방,
   다이얼로그)를 옮겨 적어 본다. 정하면 `language.md` 에 문법 절을 쓴다
2. **C++ 프로젝트 뼈대.** CMake, CLI 러너(`loom run file --ticks N`), 테스트 러너
3. **렉서·파서·AST.** 오류 메시지에 줄·열을 단다
4. **레지스터 VM 과 컴파일러.** 디스어셈블러를 먼저 만들고, 값·함수·호스트 함수 호출부터, 그다음 대기와 작업 트리
5. **상태·핸들러·트랙·시그널·`go`.** 가짜 월드로 틱 단위 테스트
6. **틱당 명령 예산과 오류 보고.** 스택 트레이스
7. **임베딩 API.** 호스트 함수 바인딩, 다시 읽기
8. **에디터 지원.** VS Code 문법 하이라이트

## 참고

- 구조는 Uncharted 2 의 상태 스크립트(Jason Gregory, GDC 2009 "State-Based Scripting in Uncharted 2")를 따른다. 원본은 Scheme 문법이다
- 기준 사용처는 HD2DSoul 의 `Game/Data/Scripts/` (QuickJS 제너레이터 기반)이다. 그 스크립트를 옮겨 적어 보는 것이 문법·기능의 검증이다
