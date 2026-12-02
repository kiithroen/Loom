# Loom

게임 스크립트용 코루틴 미니언어와 C++20 VM. raylib 기반 Pyxel 스타일 레트로 게임(PC·웹·안드로이드) 출시를 목표로 사용한다.

- 일하기 전에 [`Docs/architecture.md`](Docs/architecture.md)(계층 구조), [`Docs/language.md`](Docs/language.md)(언어·실행 모델), [`Docs/game.md`](Docs/game.md)(샘플 게임), [`Docs/roadmap.md`](Docs/roadmap.md)(다음 작업)를 읽는다
- 시스템별 문서는 `Docs/` 아래에 두고 최신 상태만 간결하게 유지한다
- 빌드와 테스트는 `build.bat` 하나다([`Docs/build.md`](Docs/build.md)). 끝 줄 `N 통과, 0 실패` 를 확인한다. `--update` 로 기대 파일을 다시 썼으면 `git diff` 로 눈으로 본다
- 테스트의 시간은 틱 수로 잰다. 벽시계를 쓰지 않는다
- 실행 순서는 결정적이어야 한다. 해시 순서·포인터 주소·디렉터리 순회 순서에 기대는 반복을 쓰지 않는다
