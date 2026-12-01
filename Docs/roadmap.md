# 로드맵

언어와 샘플 게임([`game.md`](game.md))을 같이 키운다. 학습용이라 단계를 작게 자르고, 단계마다 그 부분의 구현 설명 문서를 같이 쓴다.
단계 하나는 "돌려 볼 수 있는 것 + 골든 테스트 + 설명 문서" 로 끝난다.

## 다음 작업

1. **식 파서.** 숫자·문자열·이름·괄호·단항·이항 연산을 Pratt 파서로 AST 로 만든다. `loom ast <파일>` 이 트리를 찍는다. `Docs/parser.md`
2. **레지스터 VM 첫걸음.** 값 표현, 명령 형식(32비트, opcode + A·B·C), 상수 테이블, 디스어셈블러. 식 하나를 레지스터 코드로 컴파일해 돌린다.
   `loom dis`·`loom run`. `Docs/vm.md`, `Docs/compiler.md`
3. **문장과 지역 변수.** 선언, 대입, `if`·`while`·`for`, 레지스터 할당(지역은 고정, 임시는 스택처럼)
4. **함수와 호출.** 값 스택 위의 프레임 창, 인자 전달, 반환
5. **호스트 함수.** C++ 함수를 이름으로 걸고 부른다. 컴파일 타임 이름 검사
6. **대기와 트랙.** `wait n`, 트랙마다 값 스택, 틱 루프. 가짜 월드로 틱 단위 테스트. `Docs/scheduler.md`
7. **스크립트와 상태.** `script`·`state`·`enter`·`update`·`exit`·`go`
8. **이벤트, 시그널, 시간 제한 대기, `watch`**
9. **틱당 명령 예산과 오류 보고**
10. **게임 연결.** raylib 창, 탑다운 이동, 적 하나를 스크립트로

## 참고

- 구조는 Uncharted 2 의 상태 스크립트(Jason Gregory, GDC 2009 "State-Based Scripting in Uncharted 2")를 따른다. 원본은 Scheme 문법이다
- VM 은 "The Implementation of Lua 5.0"(Ierusalimschy, de Figueiredo, Celes)의 레지스터 방식을 따른다
- 스크립트 패턴의 기준은 HD2DSoul 의 `Game/Data/Scripts/` (QuickJS 제너레이터 기반)이다
