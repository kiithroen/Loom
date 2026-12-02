# 로드맵

언어와 샘플 게임([`game.md`](game.md))을 같이 키운다. 학습용이라 단계를 작게 자르고, 단계마다 그 부분의 구현 설명 문서를 같이 쓴다.
단계 하나는 "돌려 볼 수 있는 것 + 골든 테스트 + 설명 문서" 로 끝난다.

## 다음 작업

1. **오류 보고.** 런타임 오류에 호출 스택(함수 이름과 소스 자리)을 붙인다. 명령마다 소스 자리가 있다(`Proto::positions`, [`language.md`](language.md) "구현").
   어느 스크립트 인스턴스·상태·핸들러에서 났는지도 붙인다. 지금 오류는 맨 위 자리 하나뿐이다(`Docs/vm.md` "런타임 오류").
   대기·트랙·스크립트·이벤트·시그널·조건 대기·`watch`·명령 예산이 있다(`Docs/scheduler.md`, `scripts.md`, `events.md`, `signals.md`, `wait_until.md`, `watch.md`, `budget.md`)
2. **게임 연결.** raylib 창, 탑다운 이동, 적 하나를 스크립트로
3. **기본 문자열 라이브러리.** 잇기·자르기·찾기 같은 함수. 실행 중 문자열이 생기므로 문자열 전용 표시-청소 GC 를 같이 넣는다
   (문자열은 다른 값을 가리키지 않는 잎이라 표시가 단순하다. 틱 사이에 돌린다)

## 참고

- 구조는 Uncharted 2 의 상태 스크립트(Jason Gregory, GDC 2009 "State-Based Scripting in Uncharted 2")를 따른다. 원본은 Scheme 문법이다
- VM 은 "The Implementation of Lua 5.0"(Ierusalimschy, de Figueiredo, Celes)의 레지스터 방식을 따른다
- 스크립트 패턴의 기준은 HD2DSoul 의 `Game/Data/Scripts/` (QuickJS 제너레이터 기반)이다
