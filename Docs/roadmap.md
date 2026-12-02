# 로드맵

언어와 샘플 게임([`game.md`](game.md))을 같이 키운다. 학습용이라 단계를 작게 자르고, 단계마다 그 부분의 구현 설명 문서를 같이 쓴다.
단계 하나는 "돌려 볼 수 있는 것 + 골든 테스트 + 설명 문서" 로 끝난다.

## 다음 작업

1. **`watch (조건) { … }`.** 블록을 돌리다 조건이 참이 되면 그 자리에서 끊는다. 블록에 들어갈 때와 매 틱 재개하기 전에 조건을 보고,
   끊을 때는 프레임 스택을 `watch` 에 들어간 깊이까지 버린다. 겹친 `watch` 는 바깥 것부터 본다. 블록 안에 `track` 은 둘 수 없다
   ([`language.md`](language.md) "실행 모델"). 조건은 멈출 수 없다: `wait until` 의 조건처럼 `NoSuspend` 를 쓴다(`Docs/wait_until.md`)
2. **틱당 명령 예산과 오류 보고**
3. **게임 연결.** raylib 창, 탑다운 이동, 적 하나를 스크립트로
4. **기본 문자열 라이브러리.** 잇기·자르기·찾기 같은 함수. 실행 중 문자열이 생기므로 문자열 전용 표시-청소 GC 를 같이 넣는다
   (문자열은 다른 값을 가리키지 않는 잎이라 표시가 단순하다. 틱 사이에 돌린다)

## 참고

- 구조는 Uncharted 2 의 상태 스크립트(Jason Gregory, GDC 2009 "State-Based Scripting in Uncharted 2")를 따른다. 원본은 Scheme 문법이다
- VM 은 "The Implementation of Lua 5.0"(Ierusalimschy, de Figueiredo, Celes)의 레지스터 방식을 따른다
- 스크립트 패턴의 기준은 HD2DSoul 의 `Game/Data/Scripts/` (QuickJS 제너레이터 기반)이다
