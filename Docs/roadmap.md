# 로드맵

Loom 스크립트 엔진과 raylib 기반 Pyxel 스타일 레트로 게임(PC·웹·안드로이드) 출시를 목표로 한다([`architecture.md`](architecture.md)).
샘플 게임은 셋이다. 탑다운 던전([`sample_topview.md`](sample_topview.md), `Game/TopView/`)이 출시 대상이고, 횡스크롤([`sample_sideview.md`](sample_sideview.md), `Game/SideView/`)은 엔진 계층을 다른 장르로 검증하는 샘플, 서바이버([`sample_survivor.md`](sample_survivor.md), `Game/Survivor/`)는 스킬 스크립트와 대량 몬스터의 스크립트·C++ 층 나누기를 검증하는 샘플이다.

## 공통: Loom 언어·VM (`Include/Loom/`, `Source/Loom/`)

지금 잡힌 작업은 없다. 미뤄 둔 기능은 각 문서의 "아직 안 하는 것" 표에 있다(멤버·첨자는 [`compiler.md`](compiler.md), 오버로드는 [`host.md`](host.md), 태그는 [`scripts.md`](scripts.md), 가변 배열은 [`dialogue.md`](dialogue.md)). 게임 스크립트에서 필요해지면 그 표에서 꺼내 여기에 올린다.

## 공통: 게임 프레임워크 (`Framework/`)

- **한글 글꼴**: 세 샘플 모두 화면 글자를 raylib 기본 글꼴(ASCII)로 그린다. 한국어 대사·UI 를 쓰려면 비트맵 글꼴 로드와 그리기를 프레임워크에 더하고 웹·안드로이드 에셋 묶음에도 넣는다
- **서바이버 아틀라스를 `AtlasTexture` 로 옮기기**: 횡스크롤·탑다운은 `framework::AtlasTexture` 가 불러올 때 붙이는 실루엣 사본을 쓴다. 서바이버는 아직 `SpriteSheet` 가 PNG 를 직접 읽고, 생성기가 스프라이트별 흰 실루엣 사본을 따로 패킹한다(`atlas::Sprite::flashX`·`flashY`). `Art.*` 를 `AtlasTexture` 위로 옮기고(사본 색은 팔레트 `kWhite` 를 넘긴다), 생성기에서 사본 패킹과 두 필드를 뺀 뒤 아틀라스를 다시 만든다. 캡처 장면 픽셀 비교로 그림이 같은지 본다
- **저장소 분리**: 두 번째 게임을 시작할 때 엔진(`loom_core`·`loom_runtime`)과 프레임워크를 별도 저장소로 뺀다([`architecture.md`](architecture.md) "저장소 전략")

## 탑다운 (`Game/TopView/`)

### 출시 준비: 안드로이드·모바일 브라우저 (다음 작업)

수명주기 일시정지, 안드로이드 저장 위치, 서명한 릴리스 AAB(`build-android.bat --release`), 터치 일시정지 버튼, 웹 멀티터치 추적, 세로 화면 안내, 웹 캔버스의 기기 픽셀 정수 배율은 들어가 있다. 남은 일은 실기기가 있어야 확인할 수 있는 것이다.

- **실기기 점검**: 안드로이드와 모바일 브라우저(`dist\web`)에서 터치 버튼 배치·크기(논리 픽셀 기준, `DisplayScale`)와 멀티터치(이동하며 공격·가드)를 손으로 본다. 홈 버튼·앱 전환 뒤 일시정지 화면으로 가는지, 음소거 설정이 앱을 다시 켜도 남는지, 릴리스 APK 가 설치·실행되는지 본다. raylib 은 포커스를 잃어도 오디오 장치를 멈추지 않으므로(게임은 BGM 스트림만 멈춘다) 백그라운드에서 소리가 새지 않는지도 본다
- **실기기 프로파일링**: 프로파일러(세 손가락 터치, [`profiler.md`](profiler.md))를 켜고 부하 시험 적(터치 S)을 깔아 구역별 시간을 잰다. 데스크톱 Release `stress` 장면에서는 적이 천 마리여도 바쁜 시간이 틱 예산보다 훨씬 작고, 가장 큰 구역은 `Render` / `Actors`, 그다음이 `Script` 다. 보고서는 끌 때 logcat 에 남는다
- **웹 도트 확인**: `devicePixelRatio` 가 정수가 아닌 폰(예: 2.625)에서 도트 크기가 고른지, 주소창이 접히고 펴질 때 캔버스가 따라가는지 본다

## 횡스크롤 (`Game/SideView/`)

샘플 타깃(셔터 문으로 이은 방 5개, 달리기·점프·점프 버퍼, 대시·대시 점프, 벽 미끄럼·벽점프, 원웨이 발판과 내려가기, 샷·차지샷, 플레이어 체력·피격·다시 시작, 잡몹 2종(순찰·포탑)과 적 탄·막기, `watch` 로 페이즈를 바꾸는 보스와 잠긴 보스 방, 보스 처치로 얻는 슬라이드와 한 칸 높이 통로, 가로 추적 카메라, 화면 밖 잡몹 정리와 스폰, 핫 리로드, 캡처 도구, 생성기로 만드는 픽셀 아트 아틀라스, 웹 페이지와 안드로이드 `sideview` 플레이버)은 있다. 목표 스코프는 모두 들어갔다. 현재 구조와 계층 분리 기준은 [`sample_sideview.md`](sample_sideview.md)를 따른다.

### 실기기 점검 (다음 작업)

에뮬레이터(x86_64, API 35)에서 APK 실행, 에셋 로드, 터치 오버레이, 한 손가락 터치로 달리기·점프 높이·샷·대시, 앱 전환 뒤 일시정지는 확인했다.

- 실기기에서 멀티터치(달리며 점프·샷, 방향 패드 아래 + C 슬라이드, 샷 길게 눌러 차지샷)를 손으로 해 본다. 모바일 브라우저(`package-web.bat sideview` 의 `dist\web-sideview`)도 같이 본다
- 실기기에서 프로파일러(세 손가락 터치, [`profiler.md`](profiler.md))를 켜고 부하 시험 Walker(터치 S)를 깔아 구역별 시간을 잰다. 데스크톱 Release 에서는 잡몹이 천 마리 가까이 되어도 바쁜 시간이 틱 예산보다 훨씬 작고 가장 큰 구역은 `Script` 다. 보고서는 끌 때 logcat 에 남는다
- 횡스크롤은 S 버튼을 프로파일러 부하 시험에만 쓴다. 게임이 평소에 쓰지 않는 터치 버튼을 숨기는 설정을 `framework::AppConfig` 에 둘지 정한다
- 방향 패드 오른쪽 버튼이 화면 왼쪽 끝 타일을 가린다. 레터박스 폭이 좁은 화면에서 패드 위치를 어떻게 둘지 본다

## 서바이버 (`Game/Survivor/`)

설계와 지금 구현은 [`sample_survivor.md`](sample_survivor.md)다. 단계마다 빌드·테스트·캡처로 확인하고 문서의 "지금 구현" 내용을 갱신한다.

계획한 네 단계가 끝났다. 남은 확인이다.

- **안드로이드 기기 확인**: `build-android.bat survivor` 로 APK(arm64)는 만들어지고 스크립트 에셋이 들어 있지만 기기에서 돌려 보지 않았다. 기기에서 터치 스틱·확정 버튼(선택 화면·결과 화면)을 보고, 프로파일러(세 손가락 터치, [`profiler.md`](profiler.md))를 켠 채 부하 시험 좀비(터치 S)로 적이 많은 프레임의 구역별 시간을 잰다. 보고서는 끌 때 logcat 에 남는다
- **웹에서 그리기 다시 재기**: 스프라이트로 바꾼 뒤 데스크톱 Release `stress` 장면에서는 `Render` / `Enemies` 가 `Tick` 보다 작아 줄일 곳이 아니다. 웹에서도 같은지 페이지를 앞에 띄운 채 프로파일러(F2)와 부하 시험(E)으로 확인하고, 웹에서도 작으면 다음 부하 후보는 `MoveEnemies` 다
- **픽셀아트 다듬기**: 바닥 타일은 이음새를 피하려고 점 무늬만 있어 넓게 보면 단조롭다. 플레이어·오거 걷기는 다리만 바뀌어 움직임이 작고, 리치 시전 자세는 기본 자세와 차이가 작다

## 참고

- 구조는 Uncharted 2 의 상태 스크립트(Jason Gregory, GDC 2009 "State-Based Scripting in Uncharted 2")를 따른다. 원본은 Scheme 문법이다
- VM 은 "The Implementation of Lua 5.0"(Ierusalimschy, de Figueiredo, Celes)의 레지스터 방식을 따른다
