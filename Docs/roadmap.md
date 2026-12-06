# 로드맵

Loom 스크립트 엔진과 raylib 기반 Pyxel 스타일 레트로 게임(PC·웹·안드로이드) 출시를 목표로 한다([`architecture.md`](architecture.md)).
샘플 게임은 셋이다. 탑다운 던전([`sample_topview.md`](sample_topview.md), `Game/TopView/`)이 출시 대상이고, 횡스크롤([`sample_sideview.md`](sample_sideview.md), `Game/SideView/`)은 엔진 계층을 다른 장르로 검증하는 샘플, 서바이버([`sample_survivor.md`](sample_survivor.md), `Game/Survivor/`)는 스킬 스크립트와 대량 몬스터의 스크립트·C++ 층 나누기를 검증하는 샘플이다.

## 공통: Loom 언어·VM (`Include/Loom/`, `Source/Loom/`)

지금 잡힌 작업은 없다. 미뤄 둔 기능은 각 문서의 "아직 안 하는 것" 표에 있다(멤버·첨자는 [`compiler.md`](compiler.md), 오버로드는 [`host.md`](host.md), 태그는 [`scripts.md`](scripts.md), 가변 배열은 [`dialogue.md`](dialogue.md)). 게임 스크립트에서 필요해지면 그 표에서 꺼내 여기에 올린다.

## 공통: 게임 프레임워크 (`Framework/`)

- **한글 글꼴**: 세 샘플 모두 화면 글자를 raylib 기본 글꼴(ASCII)로 그린다. 한국어 대사·UI 를 쓰려면 비트맵 글꼴 로드와 그리기를 프레임워크에 더하고 웹·안드로이드 에셋 묶음에도 넣는다
- **렌더링: HDR 포워드와 블룸**: 도트는 각지게 두고 빛만 부드럽게 번지게 한다. HDR 포워드 구조(HDR 씬 버퍼 → 밝기 임계값 블룸 → 채널별 클램프)를 쓴다
  - 그래픽 기준(Unity URP 최소 사양에 맞춘 데스크톱 GL 3.3, 안드로이드 GLES 3.1, 웹 WebGL2 와 RGBA16F 렌더 타깃·`EXT_color_buffer_float`, 못 미치면 안내 화면), HDR 캔버스(RGBA16F 선형 씬 버퍼, 표준 스프라이트 셰이더, 머티리얼 API), 블룸·화면 해상도 최종 패스(`PostFxSettings`)와 GPU 테스트는 들어가 있다([`architecture.md`](architecture.md) 그래픽 기준·HDR 캔버스·HDR 후처리). 서바이버는 HDR 캔버스와 블룸을 켰다([`sample_survivor.md`](sample_survivor.md) 렌더링). 횡스크롤은 HDR 캔버스와 블룸에 뒷벽 횃불의 점광원으로 캐릭터 림 라이트를 켰다([`sample_sideview.md`](sample_sideview.md) 아트). 탑다운은 HDR 대신 LDR 캔버스에 CRT 출력을 쓴다([`architecture.md`](architecture.md) CRT 출력). 낮은 사양용 LDR 대체 경로는 두지 않는다. raylib 에는 Vulkan·WebGPU 백엔드가 없어 GL 계열만 쓴다
  - 그리기는 raylib 의 ES 3.0 API 로 한다. ES 3.1 기능(컴퓨트 셰이더·SSBO)은 raylib 이 데스크톱 GL 4.3 에서만 감싸므로 쓰지 않는다. 셰이더는 공통 기능인 GLSL ES 3.00 으로 쓰고 데스크톱은 버전 머리말만 `330` 으로 바꾼다
  - 무엇이 빛나는지는 값으로 정한다. 팔레트 색과 HUD 는 1.0 이하라 번지지 않고, 아틀라스의 발광 텍셀과 밝기·세기를 1보다 크게 준 머티리얼(스프라이트 밝기·이미시브·외곽선)만 번진다. 발광 전용 버퍼(MRT)는 두지 않는다
  - 톤매핑 곡선 없이 채널마다 자르므로 파랑·보라 같은 차가운 색은 밝기·이미시브 세기가 높으면 흰색으로 탄다. 세기를 낮게 잡고 화면 캡처로 확인한다
  - 그다음: 디버그 UI(블룸·CRT 켜고 끄기와 세기 슬라이더)·게임 옵션 저장. CRT 와 림 라이트는 데스크톱과 웹에서 확인했고 안드로이드 에뮬레이터에서는 아직 셰이더와 화면을 보지 않았다
  - 같은 파이프라인에 나중에 붙일 후보: 포워드 2D 조명(점광원으로 뒷벽·타일 밝히기, 여러 방향광, 노멀맵, 탑다운 던전), 비네트·색 보정(LUT), 피격 색수차·화면 흔들림·히트스톱
- **저장소 분리**: 두 번째 게임을 시작할 때 엔진(`loom_core`·`loom_runtime`)과 프레임워크를 별도 저장소로 뺀다([`architecture.md`](architecture.md) "저장소 전략")

## 탑다운 (`Game/TopView/`)

### 출시 준비: 안드로이드·모바일 브라우저 (다음 작업)

수명주기 일시정지, 안드로이드 저장 위치, 서명한 릴리스 AAB(`build-android.bat --release`), 터치 일시정지 버튼, 웹 멀티터치 추적, 세로 화면 안내, 웹 캔버스의 기기 픽셀 정수 배율은 들어가 있다. 남은 일은 실기기가 있어야 확인할 수 있는 것이다.

- **실기기 점검**: 안드로이드와 모바일 브라우저(`dist\web`)에서 터치 버튼 배치·크기(논리 픽셀 기준, `DisplayScale`)와 멀티터치(이동하며 공격·가드)를 손으로 본다. 홈 버튼·앱 전환 뒤 일시정지 화면으로 가는지, 음소거 설정이 앱을 다시 켜도 남는지, 릴리스 APK 가 설치·실행되는지 본다. raylib 은 포커스를 잃어도 오디오 장치를 멈추지 않으므로(게임은 BGM 스트림만 멈춘다) 백그라운드에서 소리가 새지 않는지도 본다
- **실기기 프로파일링**: 프로파일러(네 손가락 터치, [`profiler.md`](profiler.md))를 켜고 부하 시험 적(터치 S)을 깔아 구역별 시간을 잰다. 데스크톱 Release `stress` 장면에서는 적이 천 마리여도 바쁜 시간이 틱 예산보다 훨씬 작고, 가장 큰 구역은 `Render` / `Actors`, 그다음이 `Script` 다. 보고서는 끌 때 logcat 에 남는다
- **웹 도트 확인**: `devicePixelRatio` 가 정수가 아닌 폰(예: 2.625)에서 도트 크기가 고른지, 주소창이 접히고 펴질 때 캔버스가 따라가는지 본다

## 횡스크롤 (`Game/SideView/`)

샘플 타깃(셔터 문으로 이은 방 5개, 달리기·점프·점프 버퍼, 대시·대시 점프, 벽 미끄럼·벽점프, 원웨이 발판과 내려가기, 샷·차지샷, 플레이어 체력·피격·다시 시작, 잡몹 2종(순찰·포탑)과 적 탄·막기, `watch` 로 페이즈를 바꾸는 보스와 잠긴 보스 방, 보스 처치로 얻는 슬라이드와 한 칸 높이 통로, 가로 추적 카메라, 화면 밖 잡몹 정리와 스폰, 핫 리로드, 캡처 도구, 생성기로 만드는 픽셀 아트 아틀라스, 웹 페이지와 안드로이드 `sideview` 플레이버)은 있다. 목표 스코프는 모두 들어갔다. 현재 구조와 계층 분리 기준은 [`sample_sideview.md`](sample_sideview.md)를 따른다.

### 실기기 점검 (다음 작업)

에뮬레이터(x86_64, API 35)에서 APK 실행, 에셋 로드, 터치 오버레이, 한 손가락 터치로 달리기·점프 높이·샷·대시, 앱 전환 뒤 일시정지는 확인했다.

- 실기기에서 멀티터치(달리며 점프·샷, 방향 패드 아래 + C 슬라이드, 샷 길게 눌러 차지샷)를 손으로 해 본다. 모바일 브라우저(`package-web.bat sideview` 의 `dist\web-sideview`)도 같이 본다
- 실기기에서 프로파일러(네 손가락 터치, [`profiler.md`](profiler.md))를 켜고 부하 시험 Walker(터치 S)를 깔아 구역별 시간을 잰다. 데스크톱 Release 에서는 잡몹이 천 마리 가까이 되어도 바쁜 시간이 틱 예산보다 훨씬 작고 가장 큰 구역은 `Script` 다. 보고서는 끌 때 logcat 에 남는다
- 횡스크롤은 S 버튼을 프로파일러 부하 시험에만 쓴다. 게임이 평소에 쓰지 않는 터치 버튼을 숨기는 설정을 `framework::AppConfig` 에 둘지 정한다
- 방향 패드 오른쪽 버튼이 화면 왼쪽 끝 타일을 가린다. 레터박스 폭이 좁은 화면에서 패드 위치를 어떻게 둘지 본다

## 서바이버 (`Game/Survivor/`)

설계와 지금 구현은 [`sample_survivor.md`](sample_survivor.md)다. 단계마다 빌드·테스트·캡처로 확인하고 문서의 "지금 구현" 내용을 갱신한다.

계획한 네 단계가 끝났다. 남은 확인이다.

- **안드로이드 기기 확인**: `build-android.bat survivor` 로 APK(arm64)는 만들어지고 스크립트 에셋이 들어 있지만 기기에서 돌려 보지 않았다. 기기에서 터치 스틱·확정 버튼(선택 화면·결과 화면)을 보고, 프로파일러(네 손가락 터치, [`profiler.md`](profiler.md))를 켠 채 부하 시험 좀비(터치 S)로 적이 많은 프레임의 구역별 시간을 잰다. HUD 의 `gpu sync` 를 켜고 `render` 로 HDR+블룸·HDR·LDR 을 바꿔 가며 블룸과 HDR 캔버스의 GPU 비용을 견준다. 보고서는 끌 때 logcat 에 남는다
- **웹에서 그리기 다시 재기**: 스프라이트로 바꾼 뒤 데스크톱 Release `stress` 장면에서는 `Render` / `Enemies` 가 `Tick` 보다 작아 줄일 곳이 아니다. 웹에서도 같은지 페이지를 앞에 띄운 채 프로파일러(F2)와 부하 시험(E)으로 확인하고, 웹에서도 작으면 다음 부하 후보는 `MoveEnemies` 다
- **픽셀아트 다듬기**: 바닥 타일은 이음새를 피하려고 점 무늬만 있어 넓게 보면 단조롭다. 플레이어·오거 걷기는 다리만 바뀌어 움직임이 작고, 리치 시전 자세는 기본 자세와 차이가 작다

## 참고

- 구조는 Uncharted 2 의 상태 스크립트(Jason Gregory, GDC 2009 "State-Based Scripting in Uncharted 2")를 따른다. 원본은 Scheme 문법이다
- VM 은 "The Implementation of Lua 5.0"(Ierusalimschy, de Figueiredo, Celes)의 레지스터 방식을 따른다
