# 로드맵

Loom 스크립트 엔진과 raylib 기반 Pyxel 스타일 레트로 게임(PC·웹·안드로이드) 출시를 목표로 한다([`architecture.md`](architecture.md)).
샘플 게임은 셋이다. 탑다운 던전([`sample_topview.md`](sample_topview.md), `Game/TopView/`)이 출시 대상이고, 횡스크롤([`sample_sideview.md`](sample_sideview.md), `Game/SideView/`)은 엔진 계층을 다른 장르로 검증하는 샘플, 서바이버([`sample_survivor.md`](sample_survivor.md), `Game/Survivor/`)는 스킬 스크립트와 대량 몬스터의 스크립트·C++ 층 나누기를 검증하는 샘플이다.

## 공통: Loom 언어·VM (`Include/Loom/`, `Source/Loom/`)

지금 잡힌 작업은 없다. 미뤄 둔 기능은 각 문서의 "아직 안 하는 것" 표에 있다(멤버·첨자는 [`compiler.md`](compiler.md), 오버로드는 [`host.md`](host.md), 태그는 [`scripts.md`](scripts.md), 가변 배열은 [`dialogue.md`](dialogue.md)). 게임 스크립트에서 필요해지면 그 표에서 꺼내 여기에 올린다.

## 공통: 게임 프레임워크 (`Framework/`)

- **한글 글꼴**: 세 샘플 모두 화면 글자를 raylib 기본 글꼴(ASCII)로 그린다. 한국어 대사·UI 를 쓰려면 비트맵 글꼴 로드와 그리기를 프레임워크에 더하고 웹·안드로이드 에셋 묶음에도 넣는다
- **저장소 분리**: 두 번째 게임을 시작할 때 엔진(`loom_core`·`loom_runtime`)과 프레임워크를 별도 저장소로 뺀다([`architecture.md`](architecture.md) "저장소 전략")

## 탑다운 (`Game/TopView/`)

### 완성도 (다음 작업)

- **런 결과 화면**: 지금 사망·클리어 화면에는 제목, 받은 영혼 조각, 시드만 나온다. 도달 층·처치 수·패링 성공 수·유물 목록·플레이 시간을 요약하고 "같은 시드 재도전 / 새 시드" 를 고르게 한다. 같은 시드 재도전은 그 런이 시작 방을 떠날 때의 해금 목록을 함께 기록해 같은 보상 풀을 만든다(해금 제단에서 더 해금하면 풀이 바뀐다). 통계는 `World` 의 런 카운터로 센다
- **미니맵 아이콘**: 다녀간 방의 유형 색(상점·보상 전투 포함)은 있다. 남겨 둔 바닥 하트·골드를 점으로 표시한다
- **시작 로드아웃**: 시작 방 무기 거치대 맞교환과 해금(`Data/unlocks.json` 의 `weapon`)으로 거치대 후보를 늘리는 길은 있다. 대검·버클러 같은 변형 장비를 더해 해금 목록에 올린다

### 출시 준비: 안드로이드·모바일 브라우저 (마지막)

수명주기 일시정지, 안드로이드 저장 위치, 서명한 릴리스 AAB(`build-android.bat --release`), 터치 일시정지 버튼, 웹 멀티터치 추적, 세로 화면 안내, 웹 캔버스의 기기 픽셀 정수 배율은 들어가 있다. 남은 일은 실기기가 있어야 확인할 수 있는 것이다.

- **실기기 점검**: 안드로이드와 모바일 브라우저(`dist\web`)에서 터치 버튼 배치·크기(논리 픽셀 기준, `DisplayScale`)와 멀티터치(이동하며 공격·가드)를 손으로 본다. 홈 버튼·앱 전환 뒤 일시정지 화면으로 가는지, 음소거 설정이 앱을 다시 켜도 남는지, 릴리스 APK 가 설치·실행되는지 본다. raylib 은 포커스를 잃어도 오디오 장치를 멈추지 않으므로(게임은 BGM 스트림만 멈춘다) 백그라운드에서 소리가 새지 않는지도 본다
- **웹 도트 확인**: `devicePixelRatio` 가 정수가 아닌 폰(예: 2.625)에서 도트 크기가 고른지, 주소창이 접히고 펴질 때 캔버스가 따라가는지 본다

## 횡스크롤 (`Game/SideView/`)

샘플 타깃(셔터 문으로 이은 방 5개, 달리기·점프·점프 버퍼, 대시·대시 점프, 벽 미끄럼·벽점프, 원웨이 발판과 내려가기, 샷·차지샷, 플레이어 체력·피격·다시 시작, 잡몹 2종(순찰·포탑)과 적 탄·막기, `watch` 로 페이즈를 바꾸는 보스와 잠긴 보스 방, 보스 처치로 얻는 슬라이드와 한 칸 높이 통로, 가로 추적 카메라, 화면 밖 잡몹 정리와 스폰, 핫 리로드, 캡처 도구, 웹 페이지와 안드로이드 `sideview` 플레이버)은 있다. 목표 스코프는 모두 들어갔다. 현재 구조와 계층 분리 기준은 [`sample_sideview.md`](sample_sideview.md)를 따른다.

### 실기기 점검 (다음 작업)

- 안드로이드 APK(`build-android.bat sideview`)와 모바일 브라우저(`package-web.bat sideview` 의 `dist\web-sideview`)에서 터치 버튼으로 달리기·점프·대시·샷·차지샷·슬라이드(아래 + C)를 손으로 해 보고, 방향 패드 아래와 C 를 함께 누르기 편한지 본다

## 서바이버 (`Game/Survivor/`)

설계와 지금 구현은 [`sample_survivor.md`](sample_survivor.md)다. 단계마다 빌드·테스트·캡처로 확인하고 문서의 "지금 구현" 내용을 갱신한다.

### 4단계 마무리: 웹·안드로이드 빌드 (다음 작업)

웹·안드로이드 빌드는 게임마다 대상·플레이버를 두는 구조이고 탑다운·횡스크롤이 들어가 있다([`build.md`](build.md)). 서바이버를 같은 방식으로 더한다.

- `Game/Survivor/Main.cpp` 가 웹·안드로이드에서 스크립트를 `framework::LoadManifestAssets("Scripts", ...)` 로 읽게 하고, CMake 웹·안드로이드 대상과 `build.gradle.kts` 의 `loomGames` 에 `survivor` 를 더한다
- `package-web.bat`·`run-web.bat`·`build-android.bat` 의 게임 인자에 `survivor` 를 더한다
- 터치 조작: 이동 스틱과 선택 화면·결과 화면의 확정 버튼
- 웹에서 층 비교 벤치를 한 번 돌려 데스크톱 결과와 견준다

## 참고

- 구조는 Uncharted 2 의 상태 스크립트(Jason Gregory, GDC 2009 "State-Based Scripting in Uncharted 2")를 따른다. 원본은 Scheme 문법이다
- VM 은 "The Implementation of Lua 5.0"(Ierusalimschy, de Figueiredo, Celes)의 레지스터 방식을 따른다
