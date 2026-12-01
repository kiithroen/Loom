# 로드맵

언어와 샘플 게임([`game.md`](game.md))을 같이 키운다. 학습용이라 단계를 작게 자르고, 단계마다 그 부분의 구현 설명 문서를 같이 쓴다.
단계 하나는 "돌려 볼 수 있는 것 + 골든 테스트 + 설명 문서" 로 끝난다.

## 다음 작업

1. **함수와 호출.** 값 스택 위의 프레임 창, 인자 전달, 반환
2. **호스트 함수.** C++ 함수를 이름으로 걸고 부른다. 컴파일 타임 이름 검사. 호스트 포맷 함수(`Log("hp: {0}", x)`)
3. **대기와 트랙.** `wait n`, 트랙마다 값 스택, 틱 루프. 가짜 월드로 틱 단위 테스트. `Docs/scheduler.md`
4. **스크립트와 상태.** `script`·`state`·`enter`·`update`·`exit`·`go`
5. **이벤트, 시그널, 시간 제한 대기, `watch`**
6. **틱당 명령 예산과 오류 보고**
7. **게임 연결.** raylib 창, 탑다운 이동, 적 하나를 스크립트로
8. **기본 문자열 라이브러리.** 잇기·자르기·찾기 같은 함수. 실행 중 문자열이 생기므로 문자열 전용 표시-청소 GC 를 같이 넣는다
   (문자열은 다른 값을 가리키지 않는 잎이라 표시가 단순하다. 틱 사이에 돌린다)

## 참고

- 구조는 Uncharted 2 의 상태 스크립트(Jason Gregory, GDC 2009 "State-Based Scripting in Uncharted 2")를 따른다. 원본은 Scheme 문법이다
- VM 은 "The Implementation of Lua 5.0"(Ierusalimschy, de Figueiredo, Celes)의 레지스터 방식을 따른다
- 스크립트 패턴의 기준은 HD2DSoul 의 `Game/Data/Scripts/` (QuickJS 제너레이터 기반)이다
