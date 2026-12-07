# 로드맵

Loom 스크립트 엔진과 raylib 기반 Pyxel 스타일 레트로 게임(PC·웹·안드로이드) 출시를 목표로 한다([`architecture.md`](architecture.md)).
출시할 게임은 횡스크롤 샘플을 바탕으로 만든 LoomZero(`Game/LoomZero/`, 아래 "출시 게임")다. 샘플 게임은 셋이고 프레임워크 기능을 더하고 검증하는 데 쓴다. 탑다운 던전([`sample_topview.md`](sample_topview.md), `Game/TopView/`)은 진행 저장·소리·출시 준비까지 게임 형식을 가장 많이 갖춘 샘플, 횡스크롤([`sample_sideview.md`](sample_sideview.md), `Game/SideView/`)은 엔진 계층을 다른 장르로 검증하는 샘플이자 출시 게임의 바탕, 서바이버([`sample_survivor.md`](sample_survivor.md), `Game/Survivor/`)는 스킬 스크립트와 대량 몬스터의 스크립트·C++ 층 나누기를 검증하는 샘플이다.
렌더링은 샘플마다 결을 나눠 프레임워크가 낼 수 있는 화면의 폭을 보인다. 탑다운은 레트로 샘플(HDR 없는 LDR 캔버스와 CRT 출력), 횡스크롤은 모던 샘플(HDR 캔버스·블룸에 점광원 림 라이트와 확산), 서바이버는 기본 샘플(HDR 캔버스와 블룸)이다. 렌더링 기능을 더할 때는 이 결에 맞는 샘플에 붙인다.

## 공통: Loom 언어·VM (`Include/Loom/`, `Source/Loom/`)

지금 잡힌 작업은 없다. 미뤄 둔 기능은 각 문서의 "아직 안 하는 것" 표에 있다(멤버·첨자는 [`compiler.md`](compiler.md), 오버로드는 [`host.md`](host.md), 태그는 [`scripts.md`](scripts.md), 실행 중에 수가 정해지는 선택지는 [`dialogue.md`](dialogue.md)). 게임 스크립트에서 필요해지면 그 표에서 꺼내 여기에 올린다.

## 공통: 편집기 지원 (`Source/Lsp/`, `Tools/vscode-loom/`)

- **다른 엔진에 붙일 때 언어 서버 맞추기**(잡힌 작업 아님): 언어 서버는 지금 런타임처럼 스크립트 폴더 하나를 한 프로젝트로 묶고, 틱 레이트를 기본값으로 둔다([`editor.md`](editor.md)). 언리얼 같은 다른 호스트에 Loom 을 붙일 때 그 런타임의 스크립트 읽기 방식에 맞춘다: 틱 레이트와 스크립트 폴더 구성(하위 폴더 포함 여부)을 매니페스트에 넣고 서버가 읽게 하며, 작업 영역을 훑을 때 그 엔진의 빌드 산출물 폴더를 건너뛰게 한다

## 공통: 게임 프레임워크 (`Framework/`)

- **렌더링 후보**(잡힌 작업 아님): 2D 조명(방향광 하나, 점광원, 림 라이트, 확산)은 HDR 캔버스에 있다. 그 위에 붙일 후보는 노멀맵 조명(여러 방향광 포함)이다. 화면 흔들림과 연출 세기는 프레임워크(`Framework/ScreenFx.h`)에, 색수차·비네트·색 보정 LUT 는 HDR 출력 패스에 있고(샘플 게임은 비네트·LUT 를 쓰지 않는다), 히트스톱은 멈추는 대상이 게임 틱 순서에 얽혀 있어 탑다운 게임 코드(`World::Step`)에 둔다. 지금 렌더링 구조는 [`architecture.md`](architecture.md) 그래픽 기준·HDR 캔버스·HDR 후처리·CRT 출력에 있다
- **타일 충돌 후속 후보**(잡힌 작업 아님): 공용 타일 격자 충돌(`Framework/TileCollision.h`, [`tile_collision.md`](tile_collision.md))은 횡스크롤·LoomZero 가 쓴다. 후보는 부서지거나 한 방향으로 밀리는 프랍을 이 모듈 위에서 게임이 하는 것과, 탑다운·서바이버의 충돌을 이 모듈로 옮길지 정하는 것이다. 모듈에 해답기를 들이지 않고, 물리 엔진으로 넘어가는 기준은 그 문서에 있다
- **저장소 분리**: 두 번째 게임을 시작할 때 엔진(`loom_core`·`loom_runtime`)과 프레임워크를 별도 저장소로 뺀다([`architecture.md`](architecture.md) "저장소 전략")

## 출시 게임 LoomZero (`Game/LoomZero/`)

횡스크롤 샘플을 바탕으로 만드는 출시 게임이다. 첫 게임 출시까지 같은 저장소에 둔다([`architecture.md`](architecture.md) "저장소 전략"). 다음 작업과 제작 단계는 [`Game/LoomZero/Docs/plan.md`](../Game/LoomZero/Docs/plan.md), 지금 구현은 [`Game/LoomZero/Docs/systems.md`](../Game/LoomZero/Docs/systems.md) 에 있다.

## 탑다운 (`Game/TopView/`)

### 출시 준비: 안드로이드·모바일 브라우저

수명주기 일시정지, 안드로이드 저장 위치, 서명한 릴리스 AAB(`build-android.bat --release`), 터치 조작(이동 스틱·둥근 버튼·일시정지 버튼, 대사 중 터치 탭 모드), 웹 멀티터치 추적, 세로 화면 안내, 웹 캔버스의 기기 픽셀 정수 배율, 폴더블 창 크기 변경은 들어가 있다. 안드로이드 기기와 모바일 브라우저에서 릴리스 APK·웹 페이지가 돌고 화면(CRT)과 터치 조작에 문제가 없다. 안드로이드에서는 BGM 템포·음질도 데스크톱과 같다. 남은 기기 확인은 LoomZero 제작 계획의 "출시 전 기기 확인"([`plan.md`](../Game/LoomZero/Docs/plan.md))에 모아 둔다.

## 횡스크롤 (`Game/SideView/`)

샘플 타깃(셔터 문으로 이은 방 5개, 달리기·점프·점프 버퍼·코요테 시간, 대시·대시 점프, 벽 미끄럼·벽점프, 원웨이 발판과 내려가기, 45도·완만한 경사와 반칸 블록, 샷·차지샷, 플레이어 체력·피격·다시 시작, 잡몹 2종(순찰·포탑)과 적 탄·막기, `watch` 로 페이즈를 바꾸는 보스와 잠긴 보스 방, 보스 처치로 얻는 슬라이드와 한 칸 높이 통로, 가로 추적 카메라, 화면 밖 잡몹 정리와 스폰, 핫 리로드, 캡처 도구, Aseprite 캐릭터 시트와 생성기로 만드는 픽셀 아트 아틀라스, 웹 페이지와 안드로이드 `sideview` 플레이버)은 있다. 목표 스코프는 모두 들어갔고, 안드로이드 기기와 모바일 브라우저에서 실행, 화면(HDR 캔버스·블룸·점광원 림 라이트·확산), 터치 조작(좌우 우선 이동 스틱과 버튼)도 문제가 없다. 현재 구조와 계층 분리 기준은 [`sample_sideview.md`](sample_sideview.md)를 따른다.

## 서바이버 (`Game/Survivor/`)

설계와 지금 구현은 [`sample_survivor.md`](sample_survivor.md)다. 단계마다 빌드·테스트·캡처로 확인하고 문서의 "지금 구현" 내용을 갱신한다.

계획한 네 단계가 끝났다. 안드로이드 기기에서 실행과 터치 조작(아날로그 이동 스틱·확정 버튼)은 문제가 없고, 실기기에서 적이 250마리 안팎일 때 바쁜 시간이 틱 예산보다 훨씬 작으며 그 절반 이상이 후처리(`PostFx`)·출력(`Present`)이다. 잡힌 작업은 없다.

## 참고

- 구조는 Uncharted 2 의 상태 스크립트(Jason Gregory, GDC 2009 "State-Based Scripting in Uncharted 2")를 따른다. 원본은 Scheme 문법이다
- VM 은 "The Implementation of Lua 5.0"(Ierusalimschy, de Figueiredo, Celes)의 레지스터 방식을 따른다
