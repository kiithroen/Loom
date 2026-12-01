# Loom

게임 스크립트용 코루틴 미니언어와 C++ VM.

- 일하기 전에 [`Docs/language.md`](Docs/language.md)(언어·실행 모델), [`Docs/game.md`](Docs/game.md)(샘플 게임), [`Docs/roadmap.md`](Docs/roadmap.md)(다음 작업)를 읽는다
- 게임 기능은 스크립트로 쓸 거리가 생기는 만큼만 늘린다. 게임이 언어보다 앞서 커지지 않게 한다
- 테스트의 시간은 틱 수로 잰다. 벽시계를 쓰지 않는다
- 실행 순서는 결정적이어야 한다. 해시 순서·포인터 주소에 기대는 반복을 쓰지 않는다
