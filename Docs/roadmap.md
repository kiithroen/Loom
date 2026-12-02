# 로드맵

언어와 샘플 게임([`game.md`](game.md))을 같이 키운다. 학습용이라 단계를 작게 자르고, 단계마다 그 부분의 구현 설명 문서를 같이 쓴다.
단계 하나는 "돌려 볼 수 있는 것 + 골든 테스트 + 설명 문서" 로 끝난다.

## 다음 작업

1. **`var` 인자·반환 금지.** C# 처럼 `var` 는 지역 변수에만 쓴다(인자·반환 타입은 적는다). `var x = nil;` 은 추론할 타입이 없어 오류다.
   테스트의 `var Any(var x)` 도우미는 호스트 `Echo` 로 바꾼다
2. **대기와 트랙.** `wait n`, 트랙마다 값 스택, 틱 루프. 가짜 월드로 틱 단위 테스트. `Docs/scheduler.md`.
   멈추는 호스트 함수(`WaitMove`)도 여기서 다룬다
3. **스크립트와 상태.** `script`·`state`·`enter`·`update`·`exit`·`go`, 호스트 속성(괄호 없이 읽는 게터)
4. **이벤트, 시그널, 시간 제한 대기, `watch`**
5. **틱당 명령 예산과 오류 보고**
6. **게임 연결.** raylib 창, 탑다운 이동, 적 하나를 스크립트로
7. **기본 문자열 라이브러리.** 잇기·자르기·찾기 같은 함수. 실행 중 문자열이 생기므로 문자열 전용 표시-청소 GC 를 같이 넣는다
   (문자열은 다른 값을 가리키지 않는 잎이라 표시가 단순하다. 틱 사이에 돌린다)

## 참고

- 구조는 Uncharted 2 의 상태 스크립트(Jason Gregory, GDC 2009 "State-Based Scripting in Uncharted 2")를 따른다. 원본은 Scheme 문법이다
- VM 은 "The Implementation of Lua 5.0"(Ierusalimschy, de Figueiredo, Celes)의 레지스터 방식을 따른다
- 스크립트 패턴의 기준은 HD2DSoul 의 `Game/Data/Scripts/` (QuickJS 제너레이터 기반)이다
