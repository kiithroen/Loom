# 로드맵

언어와 샘플 게임([`game.md`](game.md))을 같이 키운다. 학습용이라 단계를 작게 자르고, 단계마다 그 부분의 구현 설명 문서를 같이 쓴다.
단계 하나는 "돌려 볼 수 있는 것 + 골든 테스트 + 설명 문서" 로 끝난다.

## 다음 작업

1. **게임 연결.** raylib 창, 탑다운 이동, 적 하나를 스크립트로([`game.md`](game.md)). 언어 쪽은 대기·트랙·스크립트·이벤트·시그널·조건 대기·`watch`·
   명령 예산·오류 보고가 있다(`Docs/scheduler.md`, `scripts.md`, `events.md`, `signals.md`, `wait_until.md`, `watch.md`, `budget.md`, `errors.md`).
   이 단계에서 정할 것: 스크립트가 다른 오브젝트를 가리키는 법(오브젝트 핸들, `events.md` "아직 안 하는 것"), 멈추는 호스트 함수를 끊을 때 호스트에 알리기(`watch.md` "아직 안 하는 것").
   대화는 테스트 호스트의 `WaitSay`·`WaitChoose` 모양으로 짠다(`Docs/dialogue.md`, 샘플 `Tests/Tracks/dialogue.loom`). 끊긴 대화창 닫기가 위의 "알리기" 의 첫 사례다.
   게임 기능은 스크립트로 쓸 거리가 생기는 만큼만 늘린다
2. **기본 문자열 라이브러리.** 잇기·자르기·찾기 같은 함수. 실행 중 문자열이 생기므로 문자열 전용 표시-청소 GC 를 같이 넣는다
   (문자열은 다른 값을 가리키지 않는 잎이라 표시가 단순하다. 틱 사이에 돌린다)

## 참고

- 구조는 Uncharted 2 의 상태 스크립트(Jason Gregory, GDC 2009 "State-Based Scripting in Uncharted 2")를 따른다. 원본은 Scheme 문법이다
- VM 은 "The Implementation of Lua 5.0"(Ierusalimschy, de Figueiredo, Celes)의 레지스터 방식을 따른다
- 스크립트 패턴의 기준은 HD2DSoul 의 `Game/Data/Scripts/` (QuickJS 제너레이터 기반)이다
