# Loom

게임 스크립트용 코루틴 미니언어와 C++20 VM. raylib 기반 Pyxel 스타일 레트로 샘플 게임 셋(PC·웹·안드로이드)으로 언어와 프레임워크를 검증한다.

- 일하기 전에 [`Docs/architecture.md`](Docs/architecture.md)(계층 구조), [`Docs/language.md`](Docs/language.md)(언어·실행 모델), [`Docs/roadmap.md`](Docs/roadmap.md)(다음 작업)를 읽고, 고치는 쪽의 문서(`compiler`·`vm`·`host`·`editor`·`framework`·`build`·`sample_topview`·`sample_sideview`·`sample_survivor`)를 읽는다
- 문서는 `Docs/` 아래에 두고 최신 상태만 간결하게 유지한다. 새 문서를 늘리지 말고 있는 문서의 절로 넣는다. 샘플 전용 내용은 `sample_` 접두사 문서에, 접두사 없는 문서(언어·VM·프레임워크·빌드·로드맵)는 샘플 공통이다
- 빌드와 테스트는 `build.bat` 이다([`Docs/build.md`](Docs/build.md)). `build.bat sideview` 처럼 대상(`common`·`topview`·`sideview`·`survivor`)을 주면 그것만 빌드·검증한다. 고친 쪽 대상으로 검증하되, 공통 계층(`Include/`·`Source/`·`Framework/`)이나 테스트 공용 파일(`Tests/TestMain.cpp`·`TestSupport.h`)을 고쳤으면 대상 없이 전체로 검증한다. 고치는 동안에는 `build.bat topview combat` 처럼 테스트 묶음만 골라 돌려도 되지만, 커밋 전 검증은 묶음을 주지 않고 한다. 테스트 실행 파일마다 나오는 `N 통과, 0 실패` 줄과 끝 줄 `build.bat: tests passed` 를 확인한다. `--update` 로 기대 파일을 다시 썼으면 `git diff` 로 눈으로 본다
- 테스트의 시간은 틱 수로 잰다. 벽시계를 쓰지 않는다
- 실행 순서는 결정적이어야 한다. 해시 순서·포인터 주소·디렉터리 순회 순서에 기대는 반복을 쓰지 않는다
- 스레드를 도입하지 않는다. 틱·스크립트 VM·그리기는 메인 스레드 하나에서 돈다([`Docs/architecture.md`](Docs/architecture.md) "스레드"). 결정성, 스레드 없는 웹 배포, 발열 때문이다
- 게임 스크립트(`.loom`)를 수정할 때는 C++ 호스트 코드를 뒤지지 말고 먼저 그 게임의 `host_manifest.json`(`Game/TopView/`, `Game/SideView/`, `Game/Survivor/`)에서 사용 가능한 호스트 함수·속성·enum 시그니처를 확인한다
- `.loom` 파일만 수정했다면 `build.bat` 전에 `build\Debug\loom.exe check --host Game/TopView/host_manifest.json Game/TopView/Scripts/`(횡스크롤은 `Game/SideView/`, 서바이버는 `Game/Survivor/`)로 먼저 문법·타입을 검증한다
- C++에서 호스트 함수·속성·enum을 추가하거나 바꿨다면 `build.bat` 실행 시 그 게임의 `host_manifest.json`이 최신 상태로 갱신되었는지 확인한다. 등록 이름에는 인자 이름을 붙이고(`"SetHp(hp)"`, [`Docs/host.md`](Docs/host.md)), 호스트 enum 을 받거나 돌려주는 자리에는 enum 타입을 적는다(`"SetGuard(active, GuardSide side)"`, `"GuardSide Side()"`). 등록을 감싸는 도우미를 만들면 `std::source_location where` 기본 인자를 받아 `Bind`·`Add` 에 넘긴다(매니페스트 `source` 가 도우미 파일을 가리키지 않게)
- 언어 문법·이름 찾기 규칙(키워드, 문장, 선언, 스코프)을 바꾸면 언어 서버 `Source/Lsp/`(Binder·완성 문맥·키워드 설명)와 `Tools/vscode-loom` 문법 강조도 맞춘다([`Docs/editor.md`](Docs/editor.md))
- 게임 월드의 위치·속도·시간 단위는 `Framework/WorldSpace.h` 규약([`Docs/framework.md`](Docs/framework.md) "월드 좌표와 틱": 월드 픽셀, 충돌 모양 가운데 기준, 초당 비율, 틱 길이)을 따른다. 새 게임도 이 헤더 위에서 시작하고 게임마다 다른 단위를 만들지 않는다
- 게임 엔티티(C++)에 ECS·동적 컴포넌트 시스템이나 깊은 OOP 상속 계층을 도입하지 않는다. 엔티티는 단순 값 구조체(관련 필드는 하위 `struct`로 묶음)로 유지하고, 행동·상태 머신·다형성은 `.loom` 스크립트와 호스트 바인딩으로 제어한다
- 테스트·디버그 패널 전용 기능은 `LOOM_DEV`(개발 구성 Debug·RelWithDebInfo에서 정의) 안에 두어 출시 구성에서 빠지게 한다([`Docs/build.md`](Docs/build.md) "구성")
- 같은 작업 트리에서 여러 세션이 동시에 일할 수 있다. 공용 파일(`CMakeLists.txt`·`build.bat`·`Docs/roadmap.md`·`Docs/build.md`·`AGENTS.md`)은 고치기 전에 `git diff` 로 남의 미커밋 변경이 있는지 보고, 있으면 그 덩어리를 건드리지도 스테이징하지도 않는다(파일째 `git add` 금지, 내 덩어리만 스테이징)
- 코어·런타임 소스(`Source/Loom/`)는 유니티 빌드에서도 컴파일돼야 한다. 익명 네임스페이스·`static` 이름도 파일끼리 겹치지 않게 짓는다(`loom_unity_check`, [`Docs/build.md`](Docs/build.md))
- 새 빌드 대상은 소스 파일을 만든 뒤에 등록하고, 게임·테스트 대상은 `loom_sources_exist` 로 감싼다
- 변형 검사(일부러 깨뜨린 사본)는 짧게 끝내고 바로 원복한 뒤 수정 시각을 갱신한다. 그동안 다른 세션의 전체 빌드가 실패로 보일 수 있다
- 푸시 전에 `git log origin/main..HEAD` 로 남의 커밋이 섞였는지 본다
- C++ 코드를 새로 쓰거나 고칠 때는 공개 타입·함수 계약과 비자명한 알고리즘·불변식·순서 의존성에 해라체 `//` 한두 줄 주석을 함께 남긴다(자명한 줄별 설명·튜닝 상수 값 복붙 금지)
