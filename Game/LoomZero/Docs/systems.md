# LoomZero

## 목적

`Game/LoomZero/` 는 출시용 횡스크롤 액션 게임이다. 횡스크롤 샘플(`Game/SideView/`, [`sample_sideview.md`](../../../Docs/sample_sideview.md))을 바탕으로 한다. 렌더링은 HDR 캔버스와 블룸 위에 어두운 배경, 점광원(횃불), 림 라이트·확산 같은 조명을 얹는다(아래 "아트"의 렌더링). 코드 네임스페이스는 `loomzero` 이다.

## 계층 분리 기준

| 구분 | 2계층 (공통 프레임워크) | 3계층 (게임별 독립 유지) |
|---|---|---|
| 실행·입출력 | 가상 해상도 캔버스, 고정 틱 루프, 통합 입력(`game_framework`) | 게임별 입력 의미 |
| 디버그 UI | Loom 스크립트·상태·트랙·틱 통계 인스펙터, 블룸·CRT 슬라이더 | 게임 탭(Practice·Player·Tuning, `DebugUi.*`) |
| 런타임 연동 | 핫 리로드, `host_manifest` 덤프, 헤드리스 테스트 헬퍼 | 게임별 호스트 바인딩(`WorldHost`) |
| 게임 오브젝트 | `framework::ObjectTable`, 바인딩 도우미(`BindSelf`·`BindObjectProperty`) | 오브젝트 값 구조체의 필드, 호스트 함수 이름과 동작 |
| 에셋·개발 도구 | 에셋 뿌리(`GameAssetRoot`)와 폴더 읽기(`ReadAssetFolder`), 캡처 프레임 시트(`FrameSheet`) | 캡처 장면 |
| 시뮬레이션 | — | `World`, 장르별 물리(중력·점프·벽타기·원웨이 플랫폼), 충돌 모양, 맵·카메라 |

## 구성

| 타깃 | 파일 | 내용 |
|---|---|---|
| `loomzero_sim` | `Room.*`, `Entities.h`(엔티티 값 구조체), `World.h`·`World.cpp`(읽기·틱 진행·조회), `WorldPhysics.cpp`(몸통 물리·지형 판정·기믹 이동과 태우기), `WorldCombat.cpp`(샷·베기·피격), `WorldRooms.cpp`(문 전환·잡몹 정리와 스폰·기믹 띄우기와 지우기), `WorldDev.cpp`(테스트·디버그 패널·연습 방용 API, 개발 구성 전용), `WorldHost.cpp`(호스트 등록), `WorldInternal.h`(분할 파일 공용 도우미), `Feedback.*`(폭발·불꽃·먼지·잔상·효과음·색수차·흔들림·히트스톱), `CameraRig.*`(화면 크기, 로직·연출 카메라), `CharacterAnim.*`, `Sound.*`, `Tuning.h`(튜닝 구조체와 전역 저장소), `TuningData.*`(튜닝 필드 표, `Data/tuning.json` 읽기·쓰기), `DevVars.*`(개발 변수 표, `dev.cfg`·`--set`) | 헤드리스 시뮬레이션(효과음 레시피 포함). 테스트 실행 파일 `loom_tests_loomzero`(`Tests/LoomZeroTests.cpp`)도 링크한다 |
| `loom_loomzero` | `Main.cpp`, `Controls.h`, `Renderer.*`, `Art.*`, `AtlasLayout.h` | 데스크톱 실행 파일, 웹 페이지(`loom_loomzero.html`), 안드로이드 공유 라이브러리(`loomzero` 플레이버, 앱 ID `com.loom.loomzero`) |
| `loom_loomzero_capture` | `Capture.cpp`(main·장면 고르기·그리기와 시트 조립), `CaptureScript.*`(장면 스크립트 호스트 `SceneHost`, Step 전후 측정, 장면 스크립트·월드 읽기와 턴·Step 진행 `RunScene`. 테스트 `loom_tests_loomzero` 도 링크한다), `CaptureScenes/`(장면 스크립트 `*.loom`·고정 방 `Rooms/*.txt`·캡처 호스트 매니페스트, 아래 "캡처 장면 스크립트"), `Renderer.*`, `Art.*` | 개발 구성 전용(테스트 `loom_tests_loomzero` 도 같다, [`build.md`](../../../Docs/build.md) 구성). 숨긴 창에서 정해진 입력으로 월드를 돌려 정해진 틱의 화면을 PNG 시트로 남긴다. 게임과 같은 HDR 캔버스·블룸과 UI 레이어로 그리고 화면 배율(`kFrameScale`)에서 최종 패스를 거친 화면을 찍는다. 사용은 `loom_loomzero_capture [장면] <출력.png>` 이다. 장면은 장면 스크립트에서 찾고, 모르는 장면이면 장면 스크립트 이름을 보이고 종료 코드 2 로 끝난다. 장면은 아래와 같다 |

캡처 장면:

- 기본(장면 스크립트 `Default.loom`): 시작 방을 오른쪽으로 달린다(막히면 점프·벽점프, 정해진 틱에 대시, 바로 앞에 잡몹이 있으면 베기를 연달아 누른다. `Bots.loom` 의 `RunRightBot`). 정한 틱마다 찍는다
- `slash`(`Slash.loom`): `S1Hall` 왼쪽 문 앞에서 다가오는 잡몹을 땅 베기 2연타로 쓰러뜨린 뒤 뛰어 공중 베기를 한다. 베기 태그·프레임이 바뀌거나 잡몹이 맞을 때마다 판정 테두리(`RenderOverlay::hitBoxes`: 몸통은 초록, 피격 판정은 노랑(잡몹은 시트 피격 상자로 몸통과 달라졌을 때만), 켜진 베기·공격 상자는 빨강, 적 탄 판정 원은 하늘색, 기믹 사각형은 분홍)를 덧그려 찍는다. 틱 한도 안에 땅 베기 2타가 나와 잡몹을 쓰러뜨리고 공중 베기를 끝내지 못하면 실패다
- `saber`(`Saber.loom`, 고정 방 `Rooms/Saber.txt`): 고정한 작은 방(오른쪽에 벽 턱)에서 땅 베기 3연타, 대시 베기, 오른쪽 벽에 붙어 미끄러지는 중의 벽 베기를 차례로 쓴다. 3타를 누른 베기 키는 3타가 끝난 뒤에도 오래 누르고 있다가 뗀다. 베는 동안 태그·프레임이 바뀔 때와 마지막 단계를 끝낸 틱에 판정 테두리를 덧그려 찍는다. 틱 한도 안에 마지막 단계까지 끝내지 못했거나, 세 베기(3타·대시 베기·벽 베기)가 모두 나오지 않았거나, 오래 누른 베기 키를 뗄 때 베기가 나가면 실패다
- `shot`(`Shot.loom`): `S1Hall` 왼쪽 문 앞에서 일반 샷을 몇 발 쏜 뒤 샷 키를 눌러 모았다가 떼어 차지샷을 내고, 오른쪽으로 조금 걸어가 돌아서서 왼쪽으로 한 발 쏘는 모습을 정해진 틱에 찍는다. 첫 샷·차지샷·왼쪽 샷은 낸 틱부터 두 틱마다 세 장(머즐 플래시 세 프레임과 자라는 꼬리)을 찍는다. 일반 샷, 차지샷, 왼쪽으로 날아가는 샷 가운데 하나라도 화면에 나오지 않으면 실패다
- `hurt`(`Hurt.loom`): 시작점에서 베기 없이 오른쪽으로 달려 잡몹과 부딪히고, 처음 맞은 틱부터 정해진 틱 뒤의 화면(히트스톱으로 멈춘 모습, 화면 흔들림과 피격 색수차가 줄어드는 모습)을 찍는다. 라벨에 흔들림 오프셋과 남은 히트스톱 틱을 적는다. 틱 한도 안에 맞지 않으면 실패다
- `turret`(`Turret.loom`, 고정 방 `Rooms/Turret.txt`): 고정한 작은 방(프로젝트 방을 읽지 않는다)에서 포대가 닫혀 있는 동안 일반 샷을 몇 발 쏴 튕기게 하고, 포대가 열릴 때까지 오른쪽으로 걸어 열린 포대가 부채꼴 탄을 쏘고 그 탄에 맞는 모습을 찍는다. 샷이 처음 튕긴 틱(과 조금 뒤), 포대가 열린 뒤, 적 탄이 처음 나온 틱(과 조금 뒤), 처음 맞은 틱을 찍고, 적 탄이 나온 뒤 두 장과 맞은 장에는 판정 테두리를 덧그린다. 샷이 튕기지 않았거나, 포대가 열리지 않았거나, 포대가 탄을 쏘지 않았거나, 그 탄에 맞지 않으면 실패다
- `flyer`(`Flyer.loom`, 고정 방 `Rooms/Flyer.txt`): 고정한 작은 방(프로젝트 방을 읽지 않는다)에서 무적을 켜고, 공중에 뜬 `Flyer` 쪽으로 걸어 덤비는 거리에 막 든 자리에 선다. `Flyer` 가 머리 위 비스듬한 자리로 와서 쏘면, 머무는 자리에 막 멈춘 `Flyer` 쪽을 보고 끝까지 눌러 뛰어 꼭대기에서 샷을 쏘고, 다음 자리에서는 같은 식으로 뛰어 꼭대기에서 벤다. 첫 장, 처음 쏜 틱(과 조금 뒤), 점프 샷이 맞은 틱, 공중 베기 상자가 처음 켜진 틱, 쓰러진 틱(과 조금 뒤)을 찍고, 처음 쏜 장과 공중 베기 상자가 켜진 장은 판정 테두리와 함께 찍는다. `Flyer` 가 처음 쏠 때 플레이어 머리보다 위에 있지 않았거나, 점프 샷이 맞지 않았거나, 쓰러지지 않으면 실패다
- `shield`(`Shield.loom`, 고정 방 `Rooms/Shield.txt`): 고정한 작은 방(프로젝트 방을 읽지 않는다)에서 무적을 켜고, 방패병(`ShieldGuard`)이 쏘는 거리 밖에서 일반 샷을 쏴 앞쪽 방패에 튕기게 한다. 이어 방패병 앞으로 걸어가 방패병이 방패를 내리고 쏜 뒤 다시 들 때까지 기다리고, 바로 앞까지 다가가 든 방패를 앞에서 벤다(막힌 베기가 방패를 부순다). 그 뒤 방패를 잃은 방패병 쪽을 보고 쓰러질 때까지 벤다. 첫 장, 샷이 튕긴 틱(과 조금 뒤, 방패 반짝임과 튕김 불꽃), 방패병이 처음 쏜 틱, 베기가 막힌 틱과 그 뒤 휘청이는 두 장, 방패를 잃은 방패병이 처음 맞은 틱, 쓰러진 틱(과 조금 뒤)을 찍고, 막힌 장과 처음 맞은 장은 판정 테두리와 함께 찍는다. 라벨은 틱, 방패병 체력, 막는 중(`G`), 튕긴 샷이 있음(`B`)이다. 샷이 튕기지 않았거나, 베기가 막히지 않았거나, 막힌 베기가 피해를 주거나 다음 틱에 막기가 꺼지지 않았거나, 방패를 잃은 뒤 다시 막았거나, 쓰러뜨리지 못하면 실패다
- `boss`(`Boss.loom`): `S1Boss` 방 왼쪽 문 앞에서 실제 `VoltHunter`(보스 1)와 싸운다. 쉬는 틈마다 보스에게서 멀리 서서 첫 세 기술이 멀 때의 순서 표대로 전기 구슬, 번개 돌진, 벽 내려찍기가 되게 한다. 전기 구슬은 날아오는 구슬(`Normal`)과 파동(`Hard`)이 가까이 오면 뛰어넘는다(`IncomingShotGap`·`IncomingShotKind`). 바닥을 따라오는 낮은 탄은 더 가까이 왔을 때 뛰어, 첫 파동을 넘기 전에 쏜 구슬이 땅에 선 플레이어를 겨눈다. 번개 돌진 전에는 왼쪽 벽 가까이에 서서 돌진해 오는 보스를 뛰어넘고, 바로 뒤 벽에서 숨을 고르는 보스를 돌아서서 벤다. 벽 내려찍기는 매달림과 조준 예고를 지켜보다 급강하가 시작되면 보스 반대쪽으로 대시해 피하고 착지 불꽃을 뛰어넘는다. 그다음 붙어서 땅 3연타를 되풀이해 브레이크에 빠뜨리고, 러시가 비틀거리는 보스를 처음 맞힌 뒤 정해진 틱에 보스를 쓰러뜨린다(`FinishBoss`). 피하는 구간에만 무적을 끈다. 등장 줌, 구슬·파동·돌진·불꽃을 뛰어넘는 모습, 돌진 예고, 숨 고르기 중 명중, 매달림, 조준 예고, 급강하, 착지 불꽃, 브레이크에 빠진 틱, 러시 명중, 쓰러진 뒤 폭발, 문이 열린 뒤를 찍고, 뛰어넘기·숨 고르기 명중·급강하·러시 장에는 판정 테두리를 덧그린다. 돌진 숨 고르기와 착지의 확정 딜 타임은 창이 열리고 조금 지나 보스가 번쩍이지 않는 틱(숨 고르기 김과 어두운 색)과, 김을 끊는 예고 구간이 시작되고 김이 다 사라진 때를 찍는다. 라벨은 틱, 보스 애니메이션 태그, 보스 체력/최대 체력, 게이지/최대, 문 잠김(`L`), 적 탄 수, 플레이어 체력, 남은 딜 타임 틱(예고 중이면 `W`)이다. 틱 한도 안에 위 사건이 다 나오지 않거나, 첫 세 기술이 그 순서가 아니거나, 땅에 서 있을 때 쏜 구슬을 뛰어넘지 않았거나, 착지 불꽃이 두 발이 아니거나, 피하는 구간에 맞거나, 살아 있는 동안 문이 늘 잠기지는 않았거나, 돌진 숨 고르기·착지에 딜 타임이 열리지 않거나 그 김 장·예고 장을 찍지 못했거나, 쓰러뜨린 뒤 처치가 적히고 문이 열리지 않거나, 보상인 Volt 칩이 해금되어 끼워지지 않거나(문이 열린 뒤 장의 HUD 에 칩 아이콘이 보인다), 보스가 쓰러지기 전에 플레이어가 쓰러지면 실패다
- `break`(`Break.loom`, 고정 방 `Rooms/Break.txt`): 플레이어와 실제 `VoltHunter` 만 있는 고정한 작은 방에서 무적과 잡몹 무적을 켜(보스 체력이 줄지 않는다) 싸운다. 등장 연출이 끝나 브레이크 게이지가 달리면 일반 샷을 매 틱 새로 눌러 몇 발 쏘고(발사 간격마다 한 발씩 나가 모두 보스를 맞는다), 다가가 땅 3연타를 되풀이한다(3타가 맞을 때마다 게이지가 깎인다). 브레이크에 빠져도 예고가 켜질 때까지 계속 베고, 예고부터는 손을 놓고 회복을 기다린다. 연타의 두 번째 샷이 나간 틱(발사 간격만큼 벌어진 두 발), 연타 샷이 처음 보스를 맞힌 틱, 브레이크에 빠진 틱(판정 테두리 포함)과 그 뒤 러시, 예고가 켜진 틱과 깜빡임 반주기 뒤(흰 실루엣과 브레이크 색), 회복한 틱과 그 뒤 거리 맞추기로 움직인 모습을 찍는다. 라벨은 틱, 보스 게이지/최대치, 남은 브레이크 틱, 예고 중(`W`), 화면의 플레이어 샷 수, 보스 애니메이션 태그다. 연타 샷이 `shotFireInterval` 보다 촘촘히 나가거나 한 발이라도 보스를 맞히지 않거나, 게이지 0 의 브레이크·예고·게이지가 다 차는 회복이 나오지 않거나, 브레이크가 `breakTicks` 보다 짧거나, 브레이크 중(히트스톱으로 멈춘 틱은 빼고) 보스가 비틀거리지(`stagger`, 그 전에는 떨어지는 `air` 만) 않거나, 회복 뒤 거리 맞추기로 다시 움직이지 않으면 종료 코드 1이다
- `overcharge`(`Overcharge.loom`): `S1Boss` 방 왼쪽 문 앞에서 무적을 켜고 가만히 서서 실제 `VoltHunter` 의 2페이즈 진입을 본다. 등장 연출이 끝나 브레이크 게이지가 달리면 보스 체력을 1 까지 깎아(`DamageBoss`) 2페이즈 체력 아래로 내리고, 보스가 하던 기술을 마친 뒤 과충전하게 한다. 과충전(`overcharge`)이 시작된 틱과 전기 불꽃이 깜빡인 몇 틱 뒤, 방전(`wave_slam`)이 시작된 틱과 양옆 불꽃이 퍼진 뒤, 그 뒤 처음 쓰는 기술의 예고가 시작된 틱을 찍는다. 라벨은 틱, 보스 애니메이션 태그, 보스 체력/최대 체력, 적 탄 수다. 틱 한도 안에 과충전·방전·다음 기술 예고가 차례로 나오지 않거나, 방전한 틱에 적 탄이 두 발 나오지 않으면 종료 코드 1이다
- `midboss`(`MidBoss.loom`): `S1Cannon` 방 왼쪽 문 앞에서 실제 `WallCannon` 과 싸운다. 대시로 다가가 등장 연출을 보고 포대 몸통 바로 앞에 붙어 장갑에 일반 샷을 튕기게 한 뒤, 탄막으로 코어가 열리면 점프해 버스터 높이가 코어 아래 끝까지 오른 틱에 쏜다. 탄막이 끝나면 무적을 끄고 붙은 채 벽 가까운 자리 내려치기를 끌어내, 팔을 드는 예고가 보이면 두 자리 사이로 물러나 피하고 바닥에 놓인 주먹을 땅 3연타로 벤다. 브레이크에 빠질 때까지 이를 되풀이하고, 브레이크 동안 다시 붙어 열린 코어에 점프 베기를 퍼부은 뒤(러시) 남은 체력을 없앤다(`FinishBoss`). 내려치기를 피하는 동안 말고는 무적이다. 등장 줌, 샷이 튕긴 틱(과 조금 뒤), 점프 샷이 코어를 맞힌 틱과 번쩍임이 끝난 뒤(판정 테두리 포함), 팔을 드는 예고(바닥 표시), 내려치기 공격 상자가 켜진 틱(판정 테두리 포함), 주먹 3타가 게이지를 깎고 번쩍임이 끝난 뒤, 주먹이 바닥에 놓인 확정 딜 타임(창이 열리고 조금 지나 포대가 번쩍이지 않는 틱, 김을 끊는 예고 구간이 시작되고 김이 다 사라진 때), 브레이크 자세, 러시가 코어를 맞힌 틱, 쓰러진 뒤 폭발, 문이 열린 뒤를 찍는다. 라벨은 틱, 포대 애니메이션 태그, 포대 체력/최대, 게이지/최대, 남은 브레이크 틱, 문이 잠김(`L`), 플레이어 체력, 남은 딜 타임 틱(예고 중이면 `W`)이다. 포대가 나와 등장 줌을 하지 않거나, 살아 있는 동안 문이 늘 잠기지는 않거나, 샷이 피해 없이 튕기지 않거나, 점프 샷이 코어를 맞히지 않거나, 내려치기에 맞거나, 주먹 3타가 게이지를 깎지 않거나, 주먹이 바닥에 놓인 동안 딜 타임이 열리지 않거나 그 김 장·예고 장을 찍지 못했거나, 브레이크 중 러시가 코어를 맞히지 않거나, 쓰러뜨린 뒤 처치가 적히고 문이 열리지 않거나, 그 전에 플레이어가 쓰러지면 종료 코드 1이다
- `practice`(`Practice.loom`): `Practice` 방으로 워프해(`WarpToRoom`) 무적·표적 무적을 켜고, 표적이 조준 탄을 쏘게 두고, 디버그 잡몹(Walker·Turret)을 띄운다. 플레이어가 Walker 쪽으로 걸으며 샷과 베기를 정해진 주기로 눌러, 표적·잡몹의 탄과 맞는 피해가 이어지는 모습을 찍는다. 워프·디버그 스폰이 실패하거나 적 탄·잡몹 피격이 한 번도 없으면 종료 코드 1이다
- `justdash`(`JustDash.loom`, 고정 방 `Rooms/JustDash.txt`): 플레이어와 표적만 있는 고정한 작은 방에서 저스트 대시를 켜고 표적이 플레이어 쪽으로 곧은 탄을 쏘게 둔다. 땅에 선 채 탄이 피격 판정 앞에 가까이 오면 탄 쪽으로 대시해 회피 창 안에 겹치게 한다(성공). 대시·성공 무적·창 간격·히트스톱이 끝난 뒤 다음 탄에는 일찍 대시해 창이 지난 뒤 겹치게 한다(맞음). 첫 대시 틱, 성공한 틱, 히트스톱 가운데, 잔상이 옅어지는 세 장(성공 무적 반짝임이 켜진 장과 꺼진 장), 둘째 대시 틱, 그 창이 닫힌 틱, 맞은 틱을 찍고, 성공한 틱과 맞은 틱은 판정 테두리를 함께 그린다. 성공이 꼭 한 번이 아니거나, 성공한 틱에 성공 무적·히트스톱이 튜닝 값대로 걸리지 않았거나, 성공 뒤 버스터 충전이 생겼거나, 둘째 대시 전에 체력이 줄었거나, 둘째 대시에 창이 열리지 않았거나, 둘째 대시의 창이 지나기 전에 맞았거나 끝내 맞지 않으면 종료 코드 1이다
- `chip`(`Chip.loom`, 고정 방 `Rooms/Chip.txt`): 플레이어와 표적만 있는 고정한 작은 방에서 잡몹 무적을 켜고(표적이 쓰러지지 않는다) 속성 칩 없이 버스터를 다 모아 표적에게 차지샷을 쏜 뒤, Volt 칩을 해금해 끼우고(`SetChip`) 다시 다 모아 쏜다. 차지샷마다 다 모은 충전(Volt 칩이면 번개 조각 충전 불꽃), 낸 틱과 두 틱 뒤(머즐 플래시), 날아가는 샷, 표적에 맞은 틱(판정 테두리), 히트스톱이 끝난 뒤 맞힌 자리 불꽃의 둘째·셋째 프레임을 찍고, 끝에 HUD 의 칩 아이콘이 보이는 장을 한 장 더 찍는다. 라벨은 틱, 버스터 충전 단계, 화면의 차지샷 수, 첫 차지샷의 속성, 끼운 칩, 맞힌 차지샷 수다. 두 차지샷이 다 표적에 맞지 않거나, 칩 없이 쏜 차지샷의 속성이 `None` 이 아니거나, Volt 칩을 끼우고 쏜 차지샷이 `Volt` 가 아니거나, 끝에 Volt 칩이 해금되어 끼워져 있지 않으면 실패다
- `climb`(`Climb.loom`): `S1Start` 오른쪽 문 앞에서 달려 `S1Climb` 으로 넘어가고, 굴뚝 오른쪽 벽을 벽점프로 올라 위쪽 턱에 선 뒤 턱에서 굴뚝으로 떨어져 바닥으로 내려온다. 전환 스크롤, 턱에 선 틱, 카메라 y 가 지난 장면보다 일정 거리 움직인 틱, 내려선 뒤를 찍는다. 오르고 내리며 카메라 y 가 각각 화면 높이의 절반 이상 움직이지 않으면 실패(종료 코드 1)다
- `tutorial`(`Tutorial.loom`): 도입 튜토리얼 방 `S1Dash` 왼쪽 문 앞에서 시작해 의도한 기술로 지나간다. 첫 도랑을 대시 점프로 건너고, 둘째 도랑 앞에 서서 일반 샷을 쏴 건너편 부서지는 벽에 막히게 한 뒤 다 모은 차지샷으로 부수고, 선 자리에서 대시 점프로 건넌다. 낮은 통로를 걷다 포대 탄이 피격 판정 앞에 가까이 오면 탄 쪽으로 대시해 저스트 대시로 피하고, 성공 무적으로 포대 몸통을 지나 오른쪽 문으로 `S1Hall` 에 들어간다. 도랑 자리는 방 설계의 칸 열과 바닥 줄을 장면 상수로 둔다. 처음, 도랑마다 뛴 틱과 그 뒤, 일반 샷이 사라진 틱, 다 모인 틱, 벽이 부서진 틱과 그 뒤, 포대가 처음 쏜 틱, 저스트 대시에 성공한 틱(판정 테두리 포함)과 그 뒤, 전환 스크롤을 찍는다. 라벨은 틱, 방, 벽 상태(`solid`·`none`), 체력, 적 탄 수, 남은 성공 무적, 충전 단계, 몸통 x 다. 기믹이 하나가 아니거나 벽이 서 있는 채 시작하지 않거나, 도랑에 빠지거나, 일반 샷이 튕김 소리와 함께 사라지며 벽이 남지 않거나, 다 모은 차지샷이 벽을 부수지 않거나, 벽이 부서지기 전에 둘째 도랑을 뛰었거나, 포대가 쏘지 않거나, 저스트 대시에 성공하지 않거나, 체력이 줄거나 쓰러지거나, `S1Hall` 에 들어가지 않으면 실패다
- `pit`(`Pit.loom`): `S1Hall` 오른쪽 문 앞에서 달려 `S1Lift` 로 넘어가고, 문 앞 바닥 끝에서 구덩이로 떨어져 쓰러진 뒤 방 입구에서 다시 시작한다. 전환 스크롤, 떨어지는 동안, 쓰러진 뒤, 다시 시작한 뒤를 찍는다. 체력이 가득한 채 구덩이로 쓰러지고 `S1Lift` 에서 체력을 채워 다시 시작하지 않으면 실패다
- `spike`(`Spike.loom`, 고정 방 `Rooms/Spike.txt`): 고정한 작은 방(프로젝트 방을 읽지 않는다)의 바닥 줄에 가시 띠, 천장에 가시 띠, 오른쪽 벽에 가시 띠가 있다. 플레이어가 오른쪽으로 달리다 바닥 가시 앞에서 뛰어 가시 위에 내려앉아 쓰러지고 다시 시작한다. 처음(가시 세 방향), 뛰는 동안, 쓰러진 틱과 폭발이 퍼지는 모습, 다시 시작한 뒤를 찍는다. 체력이 가득한 채 방 안에서 쓰러지고 다시 시작하지 않으면 실패다
- `checkpoint`(`Checkpoint.loom`): `S1Hall` 왼쪽 문 앞에서 무적을 켜고 기본 장면처럼 오른쪽으로 달려(`RunRightInput`) 첫 체크포인트를 밟는다. 밟고 정한 틱이 지나면 무적을 끄고 체력을 1 로 줄이고(`SetPlayerHp`) 몇 칸 앞에 `Walker` 를 띄우고(`SpawnDebugMob`) 베지 않고 멈춰 서서 다가온 그 잡몹에게 맞아 쓰러지고, 체크포인트 자리에서 다시 시작한다. 처음, 꺼진 등이 처음 화면 안쪽에 든 틱, 밟은 틱(판정 테두리와 체크포인트 판정 구역 포함)과 그 뒤(켜진 등과 점광원), 쓰러진 틱과 그 뒤, 다시 시작한 틱과 그 뒤를 찍는다. 라벨은 체크포인트 켜짐(`cp on`·`off`), 재도전 횟수, 체력이다. `S1Hall` 에 체크포인트가 없거나, 꺼진 등을 보지 못했거나, 체크포인트를 밟지 않았거나, 무적을 끈 뒤 방 안에서 쓰러지지 않았거나, 다시 시작한 틱에 체크포인트 자리에 서지 않았거나, 끝에 체크포인트가 꺼졌거나 재도전 횟수가 1 이 아니면 실패다
- `wallshot`(`WallShot.loom`): `S1Hall` 왼쪽 문 앞에서 무적으로 오른쪽으로 걸으며(막히면 점프) 바로 앞에 온 잡몹을 베고, 세 칸 기둥 왼쪽 면에 붙어 선다. 기둥 너머 골의 `Walker` 가 정한 거리 안에 들면 서서 일반 샷을 주기마다 쏴 기둥 너머로 쓰러뜨린다. 기둥 자리는 방 설계의 칸 열을 장면 상수로 둔다. 처음, 기둥 앞에 선 뒤 첫 턴, 첫 샷을 쏜 틱, `Walker` 가 처음 맞은 틱, 쓰러진 틱(판정 테두리 포함)과 그 뒤를 찍는다. 라벨은 틱, 남은 잡몹 수, 화면의 샷 수, `Walker` 몸통까지 틈(`ScriptMobGap`)이다. 기둥 앞에 서지 못하거나, 쏘는 동안 기둥을 넘거나 베거나, 샷을 쏘지 않거나, 기둥 오른쪽 면 너머에 있던 `Walker` 를 쓰러뜨리지 못하면 실패다
- `zoom`(`Zoom.loom`): 시작 방에서 연출 카메라를 로직 화면 테두리(`RenderOverlay::logicFrame`)와 함께 찍는다. 축소 배율에서 원래 화면으로 들어오는 스테이지 입장 연출, 달리다 첫 잡몹(없으면 플레이어)을 당겨 보고 되돌아오는 연출, 방 밖까지 보이는 큰 축소를 차례로 찍는다. 축소로 시작하지 않았거나, 들어온 뒤·되돌아온 뒤 그리기 카메라가 로직 카메라와 같지 않거나, 당긴 배율에 닿지 않으면 실패다
- `outdoor`(`Outdoor.loom`): 원경이 있는 야외 방 `Outdoor` 로 워프해 원경을 찍는다. 축소 배율에서 원래 화면으로 들어온 뒤 오른쪽으로 달려 언덕을 넘고(레이어가 깊이마다 다른 빠르기로 흐르고 카메라를 따라 위아래로 움직인다), 달리는 채로 크게 줄였다가 돌아온다. 워프하지 못했거나, 언덕에서 로직 카메라가 처음보다 올라가지 않았거나, 줄인 배율에 닿지 않았거나, 돌아온 뒤 그리기 카메라가 로직 카메라와 같지 않으면 실패다
- `platform`(`Platform.loom`, 고정 방 `Rooms/Platform.txt`): 고정한 작은 방에서 구덩이 위를 오가는 가로 발판을 타고 건너 기둥에 내리고, 오르내리는 세로 발판이 처음 자리로 돌아오면 올라타 경로 끝까지 올라간 뒤 턱으로 걸어 나간다. 세로 발판이 경로 절반을 지나면 샷을 한 번 쏜다. 처음, 가로 발판이 경로 절반을 지난 틱, 샷을 쏜 뒤(둘 다 판정 테두리와 함께), 턱에 선 뒤를 찍는다. 라벨은 서 있는 기믹 번호(`g`, 없으면 -1), 몸통 x, 발 높이다. 기믹이 둘이 아니거나, 두 발판에 올라서지 않았거나, 타는 동안 발이 발판 윗면에서 떨어졌거나, 오르며 샷을 쏘지 않았거나, 쓰러졌거나, 턱 위에 서지 않으면 실패다
- `crumble`(`Crumble.loom`, 고정 방 `Rooms/Crumble.txt`): 고정한 작은 방의 바닥 위 공중에 무너지는 발판 하나가 있다. 오른쪽으로 걷다 뛰어 발판 위에 내려서고 서 있는다. 처음, 발판에 선 틱(판정 테두리와 함께), 흔들리는 두 장(좌우로 떠는 모습), 충돌이 꺼져 발판과 플레이어가 함께 떨어지는 중, 숨겨진 뒤, 다시 나타난 틱(판정 테두리와 함께)과 그 뒤를 찍는다. 라벨은 서 있는 기믹 번호(`g`), 발판 충돌(`oneway`·`none`), 보임(`shown`·`hidden`), 흔들림(`shake`), 발 높이다. 기믹이 하나가 아니거나 처음 상태가 아니거나, 발판에 서지 않았거나, 선 뒤 흔들리지 않았거나, 흔들린 뒤 충돌이 꺼지지 않았거나, 꺼진 뒤 발판과 플레이어가 함께 떨어지지 않았거나, 숨겨진 뒤 처음 자리에 원웨이로 다시 나타나지 않았거나, 쓰러지면 실패다
- `breakable`(`Breakable.loom`, 고정 방 `Rooms/Breakable.txt`): 고정한 작은 방에 바닥부터 천장까지 막는 부서지는 벽 A 와 바닥에 놓인 부서지는 블록 B 가 있다. 벽 A 앞까지 걸어가 일반 샷을 쏘고(벽에 막혀 사라진다), 샷을 눌러 다 모은 차지샷으로 벽 A 를 부순 뒤, 블록 B 앞까지 걸어가 베어 부수고 그 너머로 걸어간다. 처음, 일반 샷이 날아가는 중, 일반 샷이 사라진 틱(튕김 불꽃), 다 모인 틱, 차지샷이 날아가는 중, 벽마다 부서진 틱과 그 뒤(폭발), 베기 상자가 켜진 틱(판정 테두리와 함께), B 를 지난 뒤를 찍는다. 라벨은 벽 A·B 상태(`solid`·`none`), 샷 수(괄호 안은 차지샷 수), 충전 단계, 몸통 오른쪽 x 다. 기믹이 둘이 아니거나 둘 다 서 있는 상태로 시작하지 않거나, 일반 샷이 튕김 소리와 함께 사라지며 벽 A 가 남지 않았거나, 차지샷이 벽 A 를·베기가 블록 B 를 부수지 않았거나, 서 있는 벽을 몸통이 넘었거나, B 너머로 지나가지 않았거나, 쓰러지면 실패다
- `camera`(`Camera.loom`): 로직 카메라의 선행 오프셋과 고정 구역을 로직 화면 테두리(고정 구역 사각형 포함)와 함께 찍는다. 시작 방(무적)에서 서 있다가 오른쪽으로 달리고(카메라가 앞서 간다), 선행 방향을 바꾸지 않을 만큼 톡 쳐서 뒤돌아 왼쪽으로 쏜 뒤, 왼쪽으로 이어 달려 오프셋이 반대쪽으로 넘어가기 시작한 틱·0 을 지난 틱·반대쪽에 닿은 틱과 그 뒤를 찍는다. 이어 개발 방 `Arena` 로 워프해 복도를 걸어 아레나로 들어가고, 고정 구역에 든 틱·섞기 가운데·섞기가 끝난 틱, 아레나 안에서 좌우로 달린 뒤를 찍는다. 라벨은 로직 카메라, 선행 오프셋, 지금 고정 구역(`z`, 없으면 -1), 섞는 중(`blend`)이다. 시작·달린 뒤 오프셋이 바라보는 쪽 크기가 아니거나, 뒤돌아 쏜 뒤 오프셋이 바뀌었거나, 뒤돌기 틱 전에 넘어가기 시작했거나, 오프셋이 한 틱에 빠르기보다 많이 움직였거나, 구역 밖에서 카메라가 (몸통 x + 오프셋) 기준이 아니거나, 섞지 않고 구역에 들었거나, 섞기가 끝난 틱에 구역 카메라(들기 직전과 다른 화면)가 아니거나, 아레나 안에서 두 칸 이상 움직이는 동안 카메라가 움직였으면 실패다

빌드와 실행:

| 대상 | 명령 |
|---|---|
| 빌드·테스트·호스트 매니페스트 갱신 | `build.bat loomzero` |
| 데스크톱 실행 | `run-loomzero.bat` |
| 웹 실행·패키징 | `run-web.bat loomzero`, `package-web.bat loomzero` |
| 안드로이드 | `build-android.bat loomzero` |

- 에셋은 `Scripts/**/*.loom`(아래 "스크립트"), `Rooms/*.ldtk`(LDtk 프로젝트, 아래 "방 데이터"), 튜닝 `Data/tuning.json`(아래 "물리"), `Assets/atlas.png`·`Assets/tileset.png`, 캐릭터 시트 `Assets/<이름>.png`·`Assets/<이름>.json` 이다(아래 "아트"). Aseprite 원본은 캐릭터가 `Sprites/<이름>.aseprite`, 원경 그림이 `Backdrops/<그림 이름>.aseprite` 이다. 실행 파일은 `Rooms/` 의 `*.ldtk` 를 파일 이름 순서로 읽어 파일마다 레벨 순서대로 방을 이어 한 묶음으로 쓰고, 시작점이 있는 방에서 시작한다. 웹은 네 폴더를 가상 파일 시스템의 `/Scripts`·`/Rooms`·`/Data`·`/Assets` 에 미리 싣고, 안드로이드는 빌드 때 APK 에 복사한 목록을 읽는다. 실행 파일은 세 플랫폼 모두 같은 코드로 `GameAssetRoot` 아래 폴더를 `framework::ReadAssetFolder` 로 읽는다
- 호스트 매니페스트는 `Game/LoomZero/host_manifest.json` 이고 `build.bat` 이 `loom_loomzero.exe --dump-host` 로 갱신한다
- 화면 크기는 `kVirtualWidth` x `kVirtualHeight`(16:9) 이고, 캔버스 전체(`kVirtualWidth` x `kViewHeight`)를 카메라가 비춘다(아래 "카메라와 잡몹 수명"). 가로는 `kTileSize` 픽셀 타일 `kViewTilesX` 칸이고, 세로는 칸으로 나누어떨어지지 않는다. HUD(왼쪽 위 플레이어 세로 체력 게이지와 그 바로 아래 끼운 속성 칩 아이콘, 개발 구성에서만 게이지 오른쪽에 지금 방 이름, 보스가 살아 있으면 오른쪽 위에 보스 세로 체력 게이지)는 띠 없이 방 위에 겹쳐 그린다
- HUD·일시정지 문구·오류 띠는 `kUiScale` 배 UI 레이어([`architecture.md`](../../../Docs/architecture.md) UI 레이어)에 `RenderUi` 가 그리고, 방과 캐릭터는 HDR 캔버스에 `RenderWorld` 가 그린다. 글자는 한글 글꼴(프레임워크 디버그 글꼴) 한 줄이다. 방 위에서 읽히게 글자 밑에 그림자를, 게이지 뒤에 반투명 받침을 깐다. 게이지는 칸(`kHpPip*`, 게임 픽셀 기준)을 아래부터 쌓는다. 플레이어는 칸 하나가 체력 1 이라 최대 체력만큼 길어지고, 보스 게이지도 같은 칸 크기다. UI 는 블룸과 피격 색수차를 받지 않는다

## 캡처 장면 스크립트

캡처 도구의 장면은 모두 `Game/LoomZero/CaptureScenes/*.loom`(장면 스크립트)이다. 장면 이름은 스크립트 이름의 ASCII 소문자이고(`Slash` → `slash`), 장면을 주지 않으면 `Default` 가 돈다.

- **런타임:** 장면 스크립트는 게임 월드의 스크립트 런타임과 따로 도는 캡처 도구 자신의 `loom::ScriptRuntime` 에서 돈다. 호스트는 표준 라이브러리와 캡처 호스트(`CaptureScript.*` 의 `SceneHost`)뿐이라 게임 매니페스트와 섞이지 않는다. 폴더의 `.loom` 을 모두 한 모듈로 컴파일하고(틱 레이트는 게임과 같다), 고른 장면 스크립트의 인스턴스 하나를 띄운다
- **구조:** 장면 하나가 스크립트 하나이고, 모두 뼈대 스크립트 `Scene`(`Scene.loom`)을 상속해(`script 이름 : Scene`) `Setup`·`Monitor`·`Bot` 을 덮어쓴다. `Scene` 의 `initial` 상태 `enter` 가 `Setup()` 으로 준비(덧그림 설정, 방·연습 설정·튜닝 준비)를 한 뒤 `track` 둘을 띄운다. 앞 트랙 `Monitor()` 는 화면을 보고 찍고 검사를 남기고 장면을 끝내는 지켜보는 트랙이고, 뒤 트랙 `Bot()` 은 입력을 정하는 봇 트랙이다. 같은 턴에서 지켜보는 트랙이 먼저 돌아, 봇이 적은 스크립트 필드는 다음 턴에 본다. 자손이 있는 스크립트(조상)는 장면 목록에 들지 않는다(원문의 `script 이름 : 조상` 으로 찾고 주석·문자열 안은 보지 않는다). 봇은 단계를 `wait until` 으로 이어 쓰고, 입력은 바꿀 때만 정한다(`Move`·`Hold` 는 이어지고 `Press` 는 Step 마다 비워진다)
- **도우미:** 여러 장면이 쓰는 봇·찍기 도우미는 `Bots.loom` 의 맨 바깥 함수다. `WaitTick(t)` 는 `Tick` 이 t 가 될 때까지 기다리고, `At(from, after)`·`AtAny(from, offsets)` 는 사건 틱 `from`(-1 이면 아직 없음)에서 몇 틱 뒤인지, `OneOf(value, values)` 는 표에 든 값인지, `First(tick, happened)` 는 사건이 처음 난 틱을 적고, `IndexOf(table, value)` 는 문자열 표의 자리(없으면 -1)다. `Tap(button)` 은 다음 Step 한 번만 누르고 떼며, `Stalled()` 는 지난 Step 에 오른쪽으로 나아가지 못했는지다. `RunRightInput(dashTicks)`·`RunRightBot(dashTicks)` 는 기본 달리기 봇이고 대시할 턴은 장면이 표로 넘긴다. `CaptureCamera()` 는 연출 카메라 장면의 라벨이다. 장면 연출 상수(찍을 틱, 지연 틱, 틱 한도)는 스크립트 상수이고, 다른 상수에서 나오는 값은 상수 식으로 적는다
- **한 턴:** 캡처 도구는 턴(장면 런타임 `Tick` 한 번) → 끝났는지 보기 → 월드 `Step` 을 되풀이한다. 턴은 늘 Step 바로 전에 돌아 지난 Step 뒤의 월드를 보고, 턴에서 정한 입력은 다음 Step 에 들어간다. 스크립트의 `Tick` 은 이 장면에서 진행한 Step 수다. 첫 턴은 `Tick` 0(Step 전 월드)이고, 턴의 입력은 Step `Tick + 1` 에 들어가 그 결과가 다음 턴(`Tick + 1`)에 보인다
- **트랙 순서:** 한 턴에서 트랙은 만든 순서로 돈다. 지켜보는 트랙이 봇 트랙보다 앞이라 지켜보는 트랙은 봇이 지난 턴까지 정한 것의 결과만 본다(봇 → Step → 지켜보기). 봇이 필드로 알린 것(`saber` 의 `_botDone`)은 다음 턴에 보인다
- **찍기:** `Capture(format, args...)` 는 부른 그 순간의 월드를 그려 라벨과 함께 시트에 더한다. 지켜보는 트랙이 찍으면 그 화면은 Step `Tick` 뒤의 월드이고 라벨의 `t` 는 `Tick` 이다. 판정 테두리(`SetHitBoxes`)와 로직 화면 테두리(`SetLogicFrame`)는 켠 뒤에 찍는 화면에 그린다. 라벨 포맷은 `{n}`(Loom 표시 꼴), `{n:F자릿수}`·`{n:+F자릿수}`(고정 소수점, `+` 는 부호를 늘 붙인다), `{{`·`}}` 이고 잘못된 포맷은 런타임 오류다
- **끝:** `EndScene()` 을 부른 턴이 끝나면 더 Step 하지 않는다. 장면의 트랙이 모두 끝나도 끝난다. 틱 한도는 지켜보는 트랙이 정한다(`Tick` 이 한도에 이르면 검사를 남기고 `EndScene`). `EndScene` 없이 `kMaxSceneTicks` 번 Step 하면 실패다
- **검사:** `Check(name, ok)` 로 장면 끝 검사를 남긴다. 하나라도 `false` 면 남긴 순서대로 `<장면> 장면: 이름(예)·이름(아니오)` 한 줄을 stderr 에 찍고 종료 코드 1 이다. 모두 참이면 아무것도 찍지 않는다. 장면 스크립트 런타임 오류(호스트 함수가 거부한 호출 포함)는 그 턴에서 장면을 멈추고 종료 코드 1 이다. 어느 경우든 모은 장은 시트로 저장한다
- **고정 방:** 장면 스크립트 폴더의 `Rooms/<스크립트 이름>.txt` 가 있으면 프로젝트 방 대신 그 방 텍스트(아래 "방 텍스트") 하나를 쓴다. 방 이름은 스크립트 이름이다
- **매니페스트와 검증:** 캡처 호스트 매니페스트는 `CaptureScenes/host_manifest.json` 이고 `build.bat`(`loomzero` 대상과 전체)이 `loom_loomzero_capture.exe --dump-host` 로 갱신한다. 테스트 `LoomZero/capture_scene_scripts` 가 그 매니페스트로 장면 스크립트를 컴파일하고(문법·타입 오류면 실패), 조상이 장면 목록에서 빠지는지, 장면 이름이 겹치지 않는지, `Default` 가 있는지, 고정 방마다 같은 이름의 장면 스크립트가 있고 방으로 읽히는지 본다. `LoomZero/capture_scene_checks` 는 모든 장면을 캡처 도구와 같은 순서로 화면 없이 끝까지 돌려(장면마다 새 월드, 튜닝은 장면 사이에 되돌린다) 장면 스크립트 오류·안전 한도 초과·아니오인 검사·게임 월드 런타임 오류·한 장도 찍지 않은 장면을 실패로 모은다. 그래서 장면 스크립트나 게임을 고쳐 장면이 보여 주려는 사건이 사라지면 빌드 테스트가 실패한다. 편집기와 `loom check --host Game/LoomZero/CaptureScenes/host_manifest.json Game/LoomZero/CaptureScenes/` 도 이 매니페스트를 쓴다

캡처 호스트 함수의 이름·인자·반환 타입의 원본은 매니페스트이고(등록은 `CaptureScript.cpp`), 묶음과 계약은 아래와 같다. 인자 없는 조회는 괄호 없이 읽는 속성이다.

| 묶음 | 이름 | 계약 |
|---|---|---|
| 진행 | `Tick`, `EndScene()`, `Check(name, ok)` | 위 "한 턴"·"끝"·"검사" |
| 찍기 | `Capture(format, args)`, `SetHitBoxes(on)`, `SetLogicFrame(on)` | 위 "찍기". 덧그림은 처음에 둘 다 꺼져 있다 |
| 입력 | enum `Button`(`Jump`·`Dash`·`Shot`·`Attack`·`Down`), `Move(dx)`, `Press(button)`, `Hold(button)`, `Release(button)`, `ClearInput()` | 다음 Step 의 입력. `Move`·`Hold`·`Release` 는 바꿀 때까지 이어지고, `Press` 는 다음 Step 한 번만 누른 사건을 보낸다(누르고 있는 것과 따로라 누르고 있는 키를 다시 누를 수 있다). `ClearInput` 은 모두 놓는다. `Dash` 는 누르기만, `Down` 은 누르고 있기만 있고, 없는 조합과 -1·0·1 밖의 `dx` 는 런타임 오류다 |
| 지난 Step | `HpBeforeStep`, `DeadBeforeStep`, `DodgeInvulnBeforeStep`, `ChargedShotsBeforeStep`, `PlayerXBeforeStep`, `PlayerYBeforeStep`, `PlayerChargeBeforeStep`, `SwingTagBeforeStep`, `AnimFrameBeforeStep`, `HitstopTicksBeforeStep`, `CameraLeadBeforeStep`, `EnemyShotCountBeforeStep`, `FirstMobHpBeforeStep`, `FirstMobXBeforeStep`, `FirstMobYBeforeStep`, `BossHpBeforeStep`, `BossPoiseBeforeStep`, `BossBreakTicksBeforeStep`, `BossAnimTagBeforeStep`, `StepHit`, `StepKilled`, `ScrollShot` | `*BeforeStep` 은 지난 Step 바로 전(그 턴이 끝난 뒤)에 잰 값이고 아직 Step 이 없으면 지금 값이다. 이름에서 `BeforeStep` 을 뗀 지금 값 속성과 뜻이 같고(`HpBeforeStep` 은 `PlayerHp`, `DeadBeforeStep` 은 `PlayerDead`, `DodgeInvulnBeforeStep` 은 `PlayerDodgeInvulnTicks`, `ChargedShotsBeforeStep` 은 `ChargedShotCount`), 턴 안에서 값을 바꾸는 호출(워프·`SetPlayerHp`·`FinishBoss` 등)이 없으면 지난 턴에 읽은 값과 같다. `StepHit` 은 지난 Step 에 잡몹 번쩍임이 새로 켜졌거나 잡몹이 쓰러졌는지, `StepKilled` 는 폭발이 늘었는지(아직 Step 이 없으면 둘 다 false), `ScrollShot` 은 전환 스크롤의 첫 틱부터 일정 틱마다와 전환이 끝난 틱인지다 |
| 월드 조회 | `PlayerX`, `PlayerY`, `PlayerTop`, `PlayerRight`, `PlayerFeetY`, `PlayerFacing`, `PlayerGrounded`, `PlayerWallSliding`, `PlayerDashTicks`, `PlayerHp`, `PlayerDead`, `PlayerDeadTicks`, `PlayerDodgeTicks`, `PlayerDodgeInvulnTicks`, `PlayerDodgeCooldownTicks`, `PlayerCharge`, `IsSwinging`, `SwingTag`, `AnimTag`, `AnimFrame`, `AttackBoxOn`, `Motion`, `MobCount`, `GapToMobAhead`, `ShotCount`, `ChargedShotCount`, `DeflectedShotCount`, `LeftwardShotCount`, `Aberration`, `ShakeX`, `ShakeY`, `HitstopTicks` | 부른 그 순간의 값이다. `SwingTag` 는 베는 중일 때만 베기 태그(아니면 빈 문자열), `AnimTag`·`AnimFrame` 은 플레이어 애니메이션 태그와 그 태그 안 프레임, `AttackBoxOn` 은 베기 상자가 켜졌는지, `Motion` 은 라벨 끝 움직임 표식(" D" 대시, " W" 벽 미끄럼, " X" 베는 중, 전환 중이면 " O"·" S"·" C", 없으면 빈 문자열), `GapToMobAhead` 는 바라보는 쪽 앞에서 높이가 겹치는 가장 가까운 잡몹 몸통까지의 틈(없으면 큰 값), `Aberration` 은 피격 색수차 세기, `ShakeX`·`ShakeY` 는 반올림한 흔들림 오프셋(캔버스 픽셀)이다. `PlayerY` 는 몸통 가운데 y, `PlayerTop`·`PlayerFeetY` 는 위·아래 끝 y, `PlayerRight` 는 오른쪽 끝 x, `PlayerFacing` 은 바라보는 쪽(-1·1), `PlayerDeadTicks` 는 쓰러진 뒤 다시 시작까지 남은 틱(살아 있으면 0), `LeftwardShotCount` 는 왼쪽으로 날아가는 플레이어 샷 수, `PlayerCharge` 는 버스터 충전 단계(enum `ChargeLevel` 의 `None`·`Charging`·`Full`)다 |
| 방·화면 | `RoomName`, `RoomWidth`, `RoomHeight`, `RoomHasBackdrop`, `InTransition`, `TileSize`, `ViewWidth`, `ViewHeight` | 부른 그 순간의 값이다. `Room*` 은 지금 방(월드 픽셀, `RoomHasBackdrop` 은 원경이 있는 야외 방인지), `InTransition` 은 문 전환(열림·스크롤·닫힘) 중인지, `TileSize` 는 칸 크기, `ViewWidth`·`ViewHeight` 는 카메라가 비추는 화면 크기다 |
| 로직 카메라 | `CameraX`, `CameraY`, `CameraLead`, `CameraFollowsLead`, `CameraLockZone`, `CameraLockBlending`, `CameraLockCount`, `CameraLockX(zone)`, `CameraLockY(zone)`, `CameraLockWidth(zone)`, `CameraLockHeight(zone)` | 월드 픽셀이다. `CameraLead` 는 선행 오프셋(바라보는 쪽 크기가 양수), `CameraFollowsLead` 는 고정 구역 밖에서 카메라가 (몸통 x + 선행 오프셋, 몸통 y)를 화면 가운데에 두고 방 끝에서 자른 자리에 있는지, `CameraLockZone` 은 지금 든 고정 구역 번호(없으면 -1), `CameraLockBlending` 은 구역 카메라로 섞는 중인지, `CameraLockCount` 는 지금 방의 고정 구역 수, `CameraLock*(zone)` 은 `zone` 번 구역 사각형이고 없는 번호는 런타임 오류다 |
| 연출 카메라 | `ViewZoom`, `ViewX`, `ViewY`, `ViewOnLogicCamera`, `ZoomCamera(zoom, ticks)`, `FocusCamera(x, y, ticks)`, `FollowCamera(ticks)` | `View*` 는 그리기 카메라의 배율과 화면 왼쪽 위(월드 픽셀)이고 `ViewOnLogicCamera` 는 연출이 없어 배율 1 에 로직 카메라와 같은 자리인지다(배율은 float 라 비교는 오차를 둔다). `ZoomCamera` 는 배율을 `ticks` 틱 동안 옮기고(0 이면 바로), `FocusCamera` 는 화면 가운데를 월드 (x, y) 로 옮기며, `FollowCamera` 는 `ticks` 틱 동안 다시 로직 카메라를 따라간다 |
| 체크포인트 | `CheckpointCount`, `CheckpointActive(index)`, `CheckpointSpotX(index)`, `CheckpointSpotFeetY(index)`, `RetryCount`, `SetPlayerHp(hp)` | 지금 방의 `index` 번 체크포인트다(`CheckpointCount` 는 지금 방의 수, `CheckpointActive` 는 켜졌는지, `CheckpointSpot*` 은 다시 시작 자리의 몸통 가운데 x·발 높이이고 없는 번호는 런타임 오류). `RetryCount` 는 쓰러져 다시 시작한 횟수, `SetPlayerHp` 는 살아 있는 플레이어 체력을 1..최대 체력으로 잘라 정한다 |
| 기믹 | `GimmickCount`, `GimmickX(index)`, `GimmickY(index)`, `GimmickWidth(index)`, `GimmickHeight(index)`, `GimmickHomeX(index)`, `GimmickHomeY(index)`, `GimmickTargetX(index)`, `GimmickTargetY(index)`, `GimmickOneWay(index)`, `GimmickSolid(index)`, `GimmickVisible(index)`, `GimmickShaking(index)`, `PlayerGimmick` | 지금 방의 `index` 번 기믹이다(번호는 방 데이터의 기믹 순서). `GimmickCount` 는 기믹 칸 수, `GimmickX`·`Y` 는 지금 사각형 가운데, `Width`·`Height` 는 크기, `Home*`·`Target*` 은 처음 자리와 경로 끝 사각형 가운데(월드 픽셀), `GimmickOneWay` 는 충돌 모양이 원웨이인지, `GimmickSolid` 는 Solid 인지, `GimmickVisible` 은 그려지는지, `GimmickShaking` 은 그리기 상태가 흔들림인지이고 없는 번호는 런타임 오류다. `PlayerGimmick` 은 플레이어가 서 있는 기믹 번호(아니면 -1)다 |
| 준비 | `WarpToDoor(room, side)` | 이름이 `room` 인 방의 `side`(-1 왼쪽, 1 오른쪽) 문 앞으로 옮기고 그 자리를 다시 시작 자리로 삼는다. 방이나 그쪽 문이 없으면 런타임 오류다 |
| 적 탄·잡몹·보스 | `EnemyShotCount`, `EnemyShotsOfKind(kind)`, `EnemyShotGapFromBody`, `EnemyShotGapFromHurtBox`, `IncomingShotGap`, `IncomingShotKind`, enum `ShotKind`, `FirstMobPresent`, `FirstMobHp`, `FirstMobGuarded`, `FirstMobHurtGap`, `FirstMobX`, `FirstMobY`, `ScriptMobGap(script)`, `BossPresent`, `BossHp`, `BossMaxHp`, `BossGuarded`, `BossAttackBoxOn`, `BossAnimTag`, `BossHurtOn`, `BossHurtBottom`, `BossGapX`, `BossPoise`, `BossPoiseMax`, `BossBreakTicks`, `BossBreakWarning`, `BossPunishTicks`, `BossPunishWarning`, `DoorsLocked`, `BossDefeatedHere` | 부른 그 순간의 값이다. `*GapFromBody`·`*GapFromHurtBox` 는 플레이어 몸통(피격 판정) 오른쪽 끝에서 오른쪽 앞에 있는 적 탄 앞끝까지 가장 작은 틈(지나친 탄은 빼고 없으면 큰 값), `IncomingShotGap`·`IncomingShotKind` 는 양쪽에서 피격 판정 쪽으로 가로로 날아오는 적 탄 가운데 피격 판정까지 틈이 가장 작은 탄의 그 틈(없으면 큰 값)과 종류(`ShotKind`, 없으면 -1), `FirstMob*` 은 지금 방의 첫 살아 있는 잡몹(없으면 `FirstMobHp` 는 -1, `FirstMobGuarded` 는 false, `FirstMobHurtGap` 은 큰 값, `FirstMobX`·`FirstMobY`(몸통 가운데, 월드 픽셀)는 0)이고 `FirstMobHurtGap` 은 그 피격 판정 왼쪽 끝에서 플레이어 몸통 오른쪽 끝까지의 틈, `ScriptMobGap` 은 이름이 `script` 인 잡몹(여럿이면 마지막으로 찾은 것)의 몸통 왼쪽 끝에서 플레이어 몸통 오른쪽 끝까지의 틈(없으면 -1e9), `Boss*` 는 `FindBoss` 의 보스(없으면 `BossHp`·`BossMaxHp`·`BossPoise`·`BossPoiseMax`·`BossBreakTicks`·`BossPunishTicks` 는 -1, `BossGapX`(보스 x - 플레이어 x)는 큰 값, 나머지는 false·빈 문자열)이고 `BossPoise`·`BossPoiseMax` 는 브레이크 게이지와 최대치, `BossBreakTicks` 는 남은 브레이크 틱(0 이면 브레이크가 아니다), `BossBreakWarning` 은 브레이크 예고 구간인지, `BossPunishTicks`·`BossPunishWarning` 은 확정 딜 타임의 남은 틱과 그 예고 구간인지다(아래 "보스"). `BossHurtOn` 은 보스에게 지금 맞는 부위(`World::MobHurtRegion`, 아래 "샷과 잡몹 체력" 장갑)가 있는지, `BossHurtBottom` 은 그 아래 끝 y(없으면 큰 값)다 |
| 효과음·튜닝 | enum `Sfx`, `StepSfxCount(sfx)`, `TuningInt(name)`, `TuningFloat(name)`, `SetTuningBool(name, on)` | `StepSfxCount` 는 지난 Step 에 난 효과음 수다(Step 마다 대기열을 비워 센다). 튜닝은 `TuningGroups()` 표의 필드 이름(표 순서 첫 일치)으로 찾고, 종류가 다르거나 없는 이름은 런타임 오류다. `SetTuningBool` 은 켜고 끄는 필드를 이 장면이 도는 동안만 바꾼다 |
| 속성 칩 | enum `Element`, `EquippedChip`, `ChipUnlocked(element)`, `ChargedShotElement` | 부른 그 순간의 값이다. `EquippedChip` 은 끼운 칩(칩이 없으면 `None`), `ChipUnlocked` 는 `element` 칩을 해금했는지, `ChargedShotElement` 는 화면의 첫 차지샷(쏜 순서)에 실린 속성이고 차지샷이 없으면 -1 이다. 없는 `element` 는 런타임 오류다 |
| 개발 API | `WarpToRoom(room)`, `SpawnDebugMob(script, tileX)`, `SetGodMode(on)`, `SetMobsInvincible(on)`, `SetDummyHp(hp)`, enum `DummyFire`, `SetDummyFire(mode)`, `SetDummyFireInterval(ticks)`, `SetDummyShotSpeed(speed)`, `SetDummyShotKind(kind)`, `FinishBoss()`, `DamageBoss(amount)`, `SetChip(element)`, `Warn(message)` | `WarpToRoom` 은 이름이 `room` 인 방으로 옮기고 그 자리를 다시 시작 자리로 삼는다(없으면 런타임 오류). `SpawnDebugMob` 은 `script` 잡몹을 지금 방 맨 아래 칸 줄 윗면의 `tileX` 칸 열 가운데에 띄운다(못 띄우면 런타임 오류). 나머지는 연습 설정(`PracticeSettings`)을 바꾼다. `FinishBoss` 는 살아 있는 보스에게 남은 체력만큼, `DamageBoss` 는 `amount` 만큼(0 이하면 아무것도 하지 않는다) 피해를 주고, `SetChip` 은 `element` 칩을 해금하고 끼우며(`None` 은 칩을 뺀다, 없는 값은 런타임 오류), `Warn` 은 stderr 에 한 줄을 적는다(실패가 아니다) |

## 아트

- 캐릭터(플레이어·잡몹)는 Aseprite 로 그린다. 원본은 `Sprites/<이름>.aseprite` 이고, 지금 캐릭터는 모두 부위별 단색 임시 마네킹이라 원본을 `Sprites/<이름>.poses.json` 에서 `Tools/mannequin_sprite.py` 로 만든다([`build.md`](../../../Docs/build.md) 도구). 원본을 고치면 `python Tools/export_aseprite.py Game/LoomZero/Sprites Game/LoomZero/Assets` 로 시트 PNG·JSON 을 `Assets/` 에 내보낸다(내보내기 설정은 [`sprite_animation.md`](../../../Docs/sprite_animation.md)). 아래 "캐릭터 애니메이션"
- 아틀라스 `Assets/atlas.png`, 타일셋 `Assets/tileset.png`, 사각형 표 `AtlasLayout.h`(아틀라스 `loomzero::atlas::k이름`, 팔레트 `atlas::palette`, 타일셋 `loomzero::tileset::k이름`)는 `Tools/generate_loomzero_atlas.py` 가 만든다. 그림을 고치면 이 생성기를 돌려 셋을 함께 바꾼다(`--preview 경로` 로 4배 미리보기). 그리는 법(타일 띠, 발광 텍셀, 여백)은 횡스크롤 샘플 생성기([`sample_sideview.md`](../../../Docs/sample_sideview.md) 아트)와 같다. 타일셋은 LDtk 타일셋이기도 하므로 타일 순서·격자를 바꾸면 방 묶음의 타일 번호가 어긋난다. 그림 크기가 `AtlasLayout.h` 와 다르면 `SpriteSheet::Load` 가 실패한다. 탄·효과 그림의 크기는 생성기의 배율 `EFFECT_SCALE` 하나로 정하고, 탄 판정 반지름(`shotRadius`·`chargedShotRadius`·`enemyShotRadius`)은 그 그림에 맞춘다
- 아틀라스는 샷·차지샷과 그 꼬리, 머즐 플래시(일반·차지샷)·맞힌 자리 불꽃(세이버·일반 샷·차지샷·튕김)·Volt 속성 차지샷 묶음(차지샷·꼬리·머즐 플래시·맞힌 자리 불꽃·다 모은 충전 불꽃, 아래 "속성 칩")·속성 칩 HUD 아이콘·움직임 먼지(대시·착지·벽차기 흙먼지, 벽 불꽃)·적 탄(둥근 탄, 가시 별 탄, 전기 구슬, 낮은 전기 불꽃)·폭발·버스터 충전 불꽃·문(기둥, 셔터, 보스 방 잠금 때 쓰는 붉은 셔터와 테두리)·횃불·무너지는 발판(금 간 판자의 왼쪽 끝·가운데·오른쪽 끝 조각, 타일처럼 이어지는 쪽에 띠를 두른다)·부서지는 벽(돌 타일과 같은 재질에 위에서 아래로 갈라진 금과 깨진 모서리로 가른 한 칸짜리 돌 블록, 칸마다 따로 깔아 띠가 없다)이다. 타일셋은 칸에 까는 고체·뒷벽·그림자·발판·경사·완만한 경사·반칸 블록·가시(위·아래·왼쪽·오른쪽을 가리키는 넷) 타일을 `kTileSize` 격자에 둔 것이다. 림 라이트가 텍셀마다 두 칸 안의 이웃을 읽으므로 스프라이트 사이와 가장자리를 비우고, 이어 까는 타일은 둘레에 같은 폭의 띠를 두른다. 타일셋 가장자리 여백(`tileset::kPadding`)과 타일 사이 간격(`tileset::kSpacing`)은 이 띠가 들어가는 폭이다. 그래서 타일 경계가 아니라 덩어리 바깥 윤곽만 림을 받는다. `tileset::Tile::id` 는 LDtk 타일 번호(열 + 행 × `kColumns`)다
- 렌더링: HDR 캔버스와 블룸(`BloomSettings`)을 켠다([`architecture.md`](../../../Docs/architecture.md) HDR 캔버스·HDR 후처리). 뒷벽은 어둡게(`kBackWallBrightness`) 깔고, 빛은 뒷벽 횃불마다 하나인 점광원(`kTorchLight*`, 불꽃 가운데에 두고 횃불마다 위상이 다르게 깜빡인다), 폭발 점광원(`kExplosionLight*`, 폭발 가운데에 두고 생길 때 가장 밝다가 남은 틱 비율의 제곱으로 줄어든다), 차지샷 머즐 플래시 점광원(`kMuzzleLight*`, 버스터 끝 조금 앞에 두고 같은 식으로 줄어든다. Volt 속성 차지샷이면 노란 `kVoltMuzzleLightColor`)이다. 일반 샷 머즐 플래시처럼 자잘한 효과에는 점광원을 붙이지 않는다. 같은 틱에 `kExplosionMergeDistance` 안에 생긴 폭발은 처음 폭발 자리의 빛 하나로 합치고 합친 수의 제곱근만큼 반지름을 넓힌다. 뒷벽(`kBackWallDiffuse`)과 고체·발판·문(`kTileBrightness`, `kTileDiffuse`)은 그 빛을 확산으로 받는다. 고체·발판은 림 라이트(`kTileRim`·`kTileRimWidth`)도 받고, 문은 조각을 이어 그리므로 림을 받지 않는다. 캐릭터(플레이어·잡몹) 스프라이트는 확산 없이 림 라이트(`kCharacterRim`, `kCharacterRimWidth`)로만 받는다. 횃불 스프라이트는 빛을 받지 않는다. 체크포인트(아래 "플레이어 체력과 피격")는 다시 시작 자리에 선 임시 기둥(받침·기둥·갓)과 그 위의 등으로 그린다(`DrawCheckpoints`, 아틀라스가 없어도 같은 도형). 방 위, 캐릭터 뒤에 그리고 스크롤 중이면 옛 방 것도 그린다. 기둥은 고체와 같은 재질로 빛을 받고, 꺼진 등은 어두운 색이며, 켜진 등은 밝기 배율(`kCheckpointLampBrightness`)로 블룸이 번지고 점광원(`kCheckpointLight*`, 등 가운데) 하나를 단다. 화면에 빛이 닿는 점광원을 폭발, 차지샷 머즐 플래시, 지금 방의 켜진 체크포인트 등, 지금 방 횃불, 스크롤 중이면 옛 방의 켜진 체크포인트 등과 옛 방 횃불 순서로 `kMaxPointLights` 개까지 쓴다. 보스의 금·대시 잔상·충전 불꽃·머즐 플래시·샷과 꼬리·적 탄·폭발·맞힌 자리 불꽃·움직임 먼지는 림을 받지 않는다. 횃불 불꽃과 샷과 꼬리·머즐 플래시·적 탄·폭발·맞힌 자리 불꽃·벽 불꽃·충전 불꽃, 플레이어의 베기 칼날과 궤적은 발광 텍셀이라 제 색으로 빛난다
- 원경: 야외 방(아래 "방 데이터")은 방보다 먼저 원경을 깐다. 원경 표는 `Backdrop.h` 의 `Backdrops`(이름, 하늘 그라데이션 위·아래 색, 먼 것부터의 레이어 목록)이고 레이어(`BackdropLayer`)는 그림 파일, 깊이 계수 `depth`, 아래끝 자리 `bottomGap` 이다. 렌더러는 방 영역에 하늘 그라데이션을 깔고 레이어마다 `PlaceBackdropLayer` 로 배치해 가로로 반복해 그리며, 레이어 아래끝 밑은 그림 맨 아래 줄을 늘여 방 영역 아래끝까지 채운다
  - 배치: 레이어 배율은 `1 + (줌 - 1)·depth`, 화면 가운데에 오는 레이어 점은 그리기 카메라 가운데 × `depth` 를 따라간다(카메라 이동과 배율에 같은 계수). 그래서 `depth` 1 은 방 타일과 똑같이, 0 은 화면에 붙어 움직인다. 세로는 그리기 카메라가 배율 1 로 방 맨 아래에 있을 때 레이어 아래끝이 방 영역 아래끝에서 `bottomGap` 위에 오는 자리를 기준으로 같은 계수로 움직인다. 배율 1 이면 원점을 정수 픽셀로 내린다
  - 원경은 기본 재질이라 점광원을 받지 않는다. 스크롤 중에는 지금 방, 없으면 옛 방의 원경을 깔고, 방 밖 칸을 메울 때 야외 방의 뚫린 칸은 비워 둔다
  - 레이어 그림은 `Assets/backdrop_*.png` 이고(`Assets/` 바로 아래, 안드로이드 에셋 동기화가 하위 폴더를 따라가지 않는다) `SpriteSheet::Load` 가 표 순서로 한 번씩 읽는다. 하나라도 불러오지 못하면 아틀라스와 같이 실패로 다룬다. 가로로 반복하므로 좌우 끝이 이어져야 하고, 맨 아래 줄을 늘이므로 맨 아래 줄은 불투명해야 하며, 알파는 0·255 만 쓴다(그 사이는 발광 텍셀). 지금 원경 `Hills` 는 임시 그림(먼 산, 언덕, 전나무 숲)이다
  - 레이어 그림은 Aseprite 로 그린다. 원본은 `Backdrops/<그림 이름>.aseprite`(RGB, 팔레트는 그림에 쓴 색, 부분마다 레이어)이고, 고치면 `python Tools/export_aseprite.py Game/LoomZero/Backdrops Game/LoomZero/Assets --image` 로 첫 프레임의 보이는 레이어를 합친 PNG 를 캔버스 크기 그대로 `Assets/` 에 내보낸다(숨긴 레이어는 빠진다). 좌우 이음매는 View > Tiled Mode 의 X 축 반복을 켜고 보며 그린다
- 맞은 순간은 흰 실루엣 사본을 그린다. 사본은 불러올 때 `framework::AtlasTexture` 가 그림 아래에 붙인다
- 움직임 먼지는 생긴 틱부터 지난 틱 수로 세 프레임을 고르게 나눠 고른다. 대시 먼지는 발 뒤로 피어올라 밀리는 흙먼지, 착지 먼지는 좌우로 퍼지는 흙먼지, 벽차기 먼지는 벽에서 위로 피어오르는 흙먼지, 벽 불꽃은 벽에서 위로 튀는 노란 불티다. 대시·착지 먼지는 그림 아래끝 가운데를, 벽 먼지·불꽃은 그림의 벽 쪽 아래 모서리를 기준점에 맞추고, 왼쪽을 보면 뒤집는다. 흙먼지는 캐릭터 뒤에, 벽 불꽃은 몸통 위로 튀므로 캐릭터 앞에 그린다
- 맞힌 자리 불꽃(`HitSpark`)은 그림 가운데를 닿은 자리에 맞추고, 생긴 틱부터 지난 틱 수로 세 프레임을 고르게 나눠 고른다. 세이버 불꽃은 위 뒤에서 앞 아래로 긋는 흰 심지에 노랑·주황 테두리를 두른 빛줄기라(박하색 칼 궤적과 맞은 잡몹의 흰 번쩍임 위에서도 보인다) 플레이어가 보는 쪽으로 뒤집고, 일반 샷은 노란 별, 차지샷은 큰 청록 별과 퍼지는 고리(Volt 속성 차지샷은 흰·노란 별에 사방으로 갈라지는 번개), 튕김은 흰 십자와 은빛 X 다.
- 팔레트는 이끼 낀 유적 색이다(`atlas::palette`). 캐릭터는 모두 오른쪽을 보고 그려 왼쪽은 그릴 때 뒤집는다
- 캐릭터 시트는 피벗(`pivot` 슬라이스, 발밑 가운데)을 몸통 아래 가운데에 맞춰 그린다. 발 높이는 `World::DrawnFootY` 로 그린 x 에 맞춘다(땅에 선 몸통은 `framework::StandingSlopeDy` 기울기로 `SnapFootY`, [`coordinates.md`](../../../Docs/coordinates.md) 반올림). 그래서 경사를 오르내릴 때 발이 1픽셀씩 떴다 앉지 않는다
- 플레이어: 대시·대시 점프 중에는 지나온 쪽에 잔상 둘(옅은 단색 실루엣 사본), 버스터 충전 중에는 몸통 둘레의 타원(몸통 반너비·반높이에 여백을 더한 반지름)을 시계 방향으로 도는 노란 불꽃 셋(다 모으면 모양·색과 속도가 바뀐다. Volt 칩을 끼우고 있으면 다 모은 불꽃이 작은 번개 조각이다)을 그린다. 샷을 낸 틱부터 `muzzleFlashTicks` 틱 동안 버스터 끝(`BusterX`·`BusterY`: 바라보는 쪽 몸통 끝에서 `busterReach` 앞, 버스터 높이)에 머즐 플래시(일반 샷은 노란 별, 차지샷은 청록 빛살과 퍼지는 고리, Volt 속성 차지샷은 노란 빛살과 갈라지는 번개)를 그린다. 세 프레임을 지난 틱 수로 고르게 나눠 고르고, 그림 뒤끝이 버스터 끝 바로 안쪽 텍셀(사격 자세의 손끝)에 한 텍셀 겹친다. 샷을 낸 틱부터 `shootPoseTicks` 틱 동안은 상태 태그 대신 그 사격 변형(아래 "캐릭터 애니메이션")을 그린다. 변형은 다리·몸통·뒤팔이 원래 태그 프레임과 같고 앞팔(버스터 팔)만 어깨에서 바라보는 쪽으로 뻗은 자세이고, 손끝이 머즐 플래시 뒤끝이 겹치는 텍셀(피벗에서 `playerWidth`/2 + `busterReach` - 1 열, 버스터 높이 행)에 오며 그보다 앞으로 나가지 않는다(`LoomZero/player_shoot_hand` 가 시트 픽셀로 본다). `busterReach` 는 어깨가 가장 뒤에 있는 태그(서기·벽)에서 팔을 거의 다 편 길이로 정하므로, 그 태그는 팔이 곧게 뻗고, 어깨가 더 앞에 있는 태그(달리기·점프, 앞으로 숙인 대시는 더)는 팔꿈치를 굽혀 손끝을 맞춘다. 벽 사격은 벽 반대쪽(바라보는 쪽)으로 뻗는다. 포즈 파일에서는 변형 태그가 `base` 로 원래 태그 프레임을 깔고 앞팔 각도만 덮어쓴다(`Sprites/Player.poses.json`). 무적인 동안 깜박이고 맞은 직후 몇 틱은 흰 실루엣이다. 저스트 대시의 성공 무적과 잔상은 아래 "저스트 대시"에 있다. 시트 피벗은 발밑 가운데다(`Assets/Player.json`)
- 잡몹: `Walker` 는 걷는 딱정벌레, `Turret`(포대)은 늘 플레이어 쪽을 보는 조개 포대(막는 동안 닫힌 뚜껑, 열리면 붉은 눈), `Flyer` 는 날개를 퍼덕이는 작은 박쥐(`idle` 은 날갯짓, 겨누는 `aim` 은 붉은 눈이 커진다), `ShieldGuard` 는 몸을 가리는 큰 방패를 앞에 든 보병(방패를 든 걷기 `guard`, 방패를 든 채 선 `guardidle`, 방패를 내리고 겨누는 `shoot`, 방패 조각이 흩어지며 휘청이는 `stagger`, 방패가 없는 `idle`·`walk`, 막을 때 방패만 흰빛으로 덮는 `guardflash`)다. 방패를 내렸거나 잃었을 때는 방패가 없는 태그가 같이 쓰인다. 비행 중에는 공중이지만 시트에 `air` 가 없어 날갯짓 `idle` 을 튼다. 보스 1 `VoltHunter`(전격 사냥꾼)는 바이저를 쓰고 등에 끝이 빛나는 전기 막대 두 개를 멘 푸른 인간형 기계다(`idle`·`walk`·`air`, 웅크린 돌진 예고 `crouch`·번개 돌진 `dash`·숨 고르기 `recover`, 두 손에 구슬을 모으는 `orb_charge`·쏘는 `orb_shoot`, 팔을 드는 `wave_charge`·바닥을 내려치는 `wave_slam`, 뛰어오르는 `leap`·벽 매달림 `cling`·조준 `aim`·급강하 `dive`·착지 `land`, 비틀거리는 `stagger`, 두 팔을 V 자로 들고 몸 둘레에 전기를 두르는 과충전 `overcharge`). 예고 태그와 `overcharge` 는 전기 불꽃이 깜빡인다. 중간 보스 `WallCannon` 은 벽 받침에 박힌 대형 포대다(평소 `idle`, 덮개가 밀려나 붉은 코어가 드러나는 `core_open`·연 채 쏘는 `core_fire`·닫는 `core_close`, 팔을 들며 바닥 표시를 깜빡이는 `raise_near`·`raise_far`, 내려치는 `slam_*`, 주먹을 바닥에 둔 `recover_*`, 거두는 `return_*`, 코어를 연 채 떠는 `break`). 피격 상자는 코어 태그는 코어, `recover_*` 는 주먹으로 잰다(마네킹 포즈의 태그별 `box_layers`). 모두 부위별 단색 도형으로 그린 임시 그림이다. 시트가 없는 잡몹은 판정 사각형으로 그린다
- 타일 그림은 방의 두 목록(`Room::backTiles` 뒷벽 패스, `Room::frontTiles` 칸 패스)이다. LDtk 레벨에 타일 레이어가 있으면 그 타일을, 없으면 방을 읽을 때 칸으로 정한 코드 오토타일(`AutoBackTiles`·`AutoFrontTiles`)을 패스마다 따로 쓴다(아래 "방 데이터"). 렌더러는 타일셋 칸 하나를 통째로 그리고 화면에 걸친 타일만 목록 순서대로 그린다. 횃불은 두 패스 사이에, 문은 칸 패스 뒤에 렌더러가 타일 없이 그린다(금속 기둥과 아래 테두리부터 위로 쌓은 셔터 판). 문이 잠겨 있는 동안(`DoorsLocked`)에는 닫힌 셔터와 테두리를 붉은 잠금 스프라이트로 바꿔 그리고, 처치로 열리면 보통 셔터로 돌아온다
- 코드 오토타일: 고체는 위·오른쪽·아래·왼쪽 이웃이 비었는지로 고른 칸과 무늬 변형(위가 비면 이끼 덮개, 방 위쪽 바깥은 막힌 것으로 본다. 경사 이웃은 칸 높이 전체인 변을 맞댈 때만 막혔다), 경사는 빗면 아래만 돌이고 빗면을 따라 이끼 덮개가 덮인다. 반칸 블록은 아래 반칸이 돌이고, 옆 칸이 맞댄 변의 높이가 0 인 쪽을 트인 쪽으로 본 변형(`tileset::kHalfBlock`)이다. 빈칸·원웨이·문·경사 뒤는 어두운 뒷벽(가끔 덩굴과 창살 낀 아치 창, 고체 바로 밑에는 그림자), 원웨이는 양 끝에 받침이 달린 나무 판이다. 가시는 돌이 아닌 고체 칸이라 돌 마스크 계산에서 막힌 쪽으로 보고(가시에 붙은 돌은 가시 쪽에 이끼 덮개나 테두리가 없다), 뒷벽을 깔고 그 위에 쇠판 위에 선 은색 뿔을 얹는다. 뿔은 가시가 아닌 고체(문, 방 위쪽 바깥 포함)에 붙은 반대쪽을 가리킨다(아래, 위, 왼쪽, 오른쪽 이웃 순서로 먼저 맞는 것, 없으면 위, `SpikeOrientation`). 무늬 고르기는 칸 좌표의 해시(`CellHash`)라 같은 방은 늘 같게 보인다
- 아틀라스·타일셋·캐릭터 시트 PNG 중 하나라도 불러오지 못하면 화면 아래에 오류를 띄우고 판정 사각형을 도형으로 그린다. 다시 읽기에 실패하면 돌던 그림을 그대로 쓴다

### 캐릭터 애니메이션

- 시트 하나가 캐릭터 하나다. 이름은 플레이어가 `Player`, 잡몹은 띄우는 스크립트 이름(`Walker`·`Turret`·`Flyer`·`ShieldGuard`·`VoltHunter`·`WallCannon`, 부하 시험 잡몹은 `Walker`)이다. `World::LoadSprites` 가 `Assets/` 의 시트 JSON 을 헤드리스로 읽고(`LoadCharacterSheets`), 렌더러의 `SpriteSheet` 는 그 시트마다 PNG 텍스처를 올린다
- 재생기(`framework::SpriteAnimator`)는 `Player`·`Mob` 의 `anim`(`CharacterAnim`)에 있다. 플레이어는 다시 시작할 때, 잡몹은 띄울 때 제 시트로 묶고, 틱 끝마다 지금 상태로 고른 태그를 `Play` 하고 한 틱 `Step` 한다(아래 "한 틱의 순서"). 렌더러는 지금 프레임만 그린다
- 스크립트가 `PlayAnim`·`LoopAnim`·`WaitAnim`·`WaitAttack` 으로 태그를 틀면 그 태그가 상태로 고른 태그를 덮는다(`AnimOverride`). 한 번 도는 태그는 끝난 다음 틱 끝에 풀리고 `LoopAnim` 은 `StopAnim` 해야 풀린다. 시트를 다시 읽다 태그가 사라져도 풀린다. 재생기가 스크립트 뒤에 진행하므로 `WaitAnim` 은 태그가 끝난 다음 틱에 이어 돈다. 시트를 읽지 않은 헤드리스 시뮬레이션에서는 동사가 아무것도 하지 않고 `WaitAnim`·`WaitAttack` 은 바로 끝나므로(베기 판정도 생기지 않는다), 게임과 같은 진행을 보려면 테스트도 시트를 읽는다
- 플레이어 시트는 태그 `idle`·`run`·`jump`·`fall`·`wall`·`dash`·`hurt`·`slash1`·`slash2`·`slash3`·`airslash`·`dashslash`·`wallslash`, 사격 변형 `shoot`·`runshoot`·`jumpshoot`·`fallshoot`·`wallshoot`·`dashshoot` 와 슬라이스 `pivot`·`attack` 을 갖는다(피격 상자 `hurtbox` 는 없어도 된다). 상태로 고르는 태그(`PlayerAnimTag`)는 피격 `hurt` → 대시 `dash` → 벽 미끄럼 `wall` → 공중(오르면 `jump`, 내리면 `fall`) → 달리기 `run` → 서기 `idle` 순으로 먼저 맞는 것이다. 샷이 나간 틱(`Player::muzzleTick`, `World::Fire` 가 적는다)부터 `shootPoseTicks` 틱 동안(`PlayerShootPose`)은 상태 태그 대신 그 사격 변형(`PlayerShootTag`: `idle` 은 `shoot`, `run`·`jump`·`fall`·`wall`·`dash` 는 이름 뒤에 `shoot`, `hurt` 는 변형이 없다)을 틀고, 시트에 변형이 없으면 상태 태그를 튼다(`StepPlayerAnim`). 스크립트가 덮은 태그(베기)와 `hurt` 가 변형보다 먼저다. 상태 태그와 그 변형 사이를 오갈 때는 `SpriteAnimator::PlayInPhase` 로 태그 안 프레임 위치와 프레임 안 경과를 이어 다리 주기가 처음으로 돌아가지 않는다. 그래서 변형은 원래 태그와 프레임 수·방향·반복과 프레임마다 길이·이벤트가 같아야 한다(`LoomZero/player_shoot_sheet` 가 본다). `LoadCharacterSheets` 는 사격 변형을 검사하지 않고 이 일곱 태그와 스크립트가 트는 베기 태그(`kPlayerAttackTags`: `slash1`·`slash2`·`slash3`·`airslash`·`dashslash`·`wallslash`), `attack` 슬라이스와 같은 이름 이벤트를 검사하고 하나라도 없으면 시트를 읽지 않는다. 어느 시트든 `hurtbox` 슬라이스와 같은 이름 이벤트는 함께 있거나 함께 없어야 한다
- 잡몹 태그(`MobAnimTag`): 막는 중(`guarded`)이면 걷기 속도가 0 일 때 `guardidle`, 아니면 `guard` → 공중 `air` → 걷기(`walkSpeed` 가 0 이 아님) `walk` → 서기 `idle` 순으로 조건이 맞고 시트에 있는 첫 태그다. 잡몹 시트는 `idle` 을 가져야 하고 나머지는 없어도 된다. 그림을 뒤집는 쪽(`World::MobDrawnFlipped`)은 `Turret` 이 늘 플레이어 쪽이고 나머지 잡몹은 바라보는 쪽이다
- 잡몹 시트에 `cracks` 태그가 있으면 체력이 절반 이하이고 번쩍이지 않을 때 그 첫 프레임을 림 없이 몸 위에 겹친다(금 간 몸. 지금 이 태그를 쓰는 시트는 없다)
- 잡몹 시트에 `guardflash`(`kGuardFlashTag`) 태그가 있으면 막는 중이고 막기 반짝임(`Mob::guardFlashTicks`, 아래 "샷과 잡몹 체력")이 남은 동안 그 첫 프레임을 림 없이 흰 실루엣으로 몸 위에 겹친다(막은 방패만 번쩍인다)
- 잡몹 시트의 `attack` 슬라이스(`kAttackBox`)는 공격 상자다. 셀 사용자 데이터에 `attack` 이벤트가 있는 프레임에서만 켜지고([`sprite_animation.md`](../../../Docs/sprite_animation.md)), 켜진 상자는 몸통처럼 플레이어를 맞힌다(아래 "플레이어 체력과 피격"). `VoltHunter` 의 `dash`·`dive` 와 `WallCannon` 의 `slam_*` 이 쓴다. 상자는 피벗(몸통 아래 가운데) 기준이고 그림과 같이 뒤집는다(`World::MobAttackBox`). 잡몹 시트는 `attack`·`cracks` 가 없어도 읽는다
- 플레이어·잡몹 시트의 `hurtbox` 슬라이스(`kHurtBox`)는 피격 상자다. `attack` 과 같은 규약으로 셀 사용자 데이터에 `hurtbox` 이벤트가 있는 프레임에서만 켜지고, 피벗(몸통 아래 가운데) 기준이며 그림과 같이 뒤집는다. 켜진 프레임에서는 기본 피격 판정(플레이어는 튜닝 크기 상자, 잡몹은 몸통)을 갈음하고 몸통보다 커도 된다(`World::PlayerHurtBox`·`MobHurtBox`). 잡몹이 주는 접촉 피해는 그대로 몸통과 공격 상자로 잰다. 장갑 잡몹은 켜진 프레임에서만 맞는다(아래 "샷과 잡몹 체력" 장갑). 앉기·슬라이드·변형처럼 모양이 바뀌는 프레임에 달고, 한 프레임에 `attack hurtbox` 처럼 두 이벤트를 함께 달 수 있다. 무적·막기는 상자로 나타내지 않는다(`invulnTicks`·`SetGuard`)
- 플레이어 시트의 `attack` 슬라이스(`kAttackBox`)는 베기 상자다. 셀 사용자 데이터에 `attack` 이벤트가 있는 프레임에서만 켜진다([`sprite_animation.md`](../../../Docs/sprite_animation.md)). 상자는 피벗(몸통 아래 가운데) 기준이고 그림과 같이 뒤집는다(`World::PlayerAttackBox`). 슬라이스 키가 베기마다 따로 있어(`slash1` 은 첫 키, 나머지 베기는 그 태그 첫 프레임의 키) 베기마다 크기가 다르다. 원칙은 몸보다 큰 초승달 궤적이 앞과 위를 넉넉히 덮는 것이다. 1·2타와 대시 베기는 몸 앞을 머리 위 높이까지, 3타는 가장 크게 등 뒤 위에서 앞 아래까지(몸 뒤쪽도 조금), 공중 베기는 머리 뒤에서 앞 아래로 도는 호 전체를, 벽 베기는 벽 반대쪽(바라보는 쪽) 앞만 덮는다. 상자는 포즈 생성기가 `attack` 이벤트 프레임의 칼날·궤적 픽셀을 합쳐 만들고, 태그마다 몸통 가운데 뒤쪽으로 넘는 픽셀을 `box_min_x` 로 자른다(`Sprites/Player.poses.json`). 궤적은 칼을 쥔 어깨를 중심으로 가운데가 두껍고 양 끝이 가는 초승달 띠이고, 발보다 낮게 내린 칼날·궤적은 몸을 들어 올리지 않고 캔버스 밖으로 잘린다. 키는 Aseprite UI 에서 그 태그의 프레임을 골라 슬라이스를 고치면 생긴다. 배치 스크립트(Lua)의 `slice.bounds` 는 고른 프레임과 상관없이 첫 키만 고치므로 첫 키가 아닌 베기 상자는 스크립트로 고칠 수 없다. 쓰는 곳은 아래 "베기"
- 시트가 없거나 필요한 태그가 빠지면 읽기에 실패하고(`파일 이름: 까닭`) 돌던 시트를 그대로 둔다. 시트를 다시 읽으면 재생기를 새 시트로 다시 묶어 같은 이름 태그를 처음부터 튼다. 렌더러는 텍스처를 올린 시트 객체와 재생기의 시트가 같을 때만 그려서, 텍스처 다시 읽기에 실패해 둘이 어긋나면 판정 사각형을 그린다

## 한 틱의 순서 (`World::Step`)

게임 틱 수, 피격 색수차, 화면 흔들림, 연출 카메라 보간은 문 전환·히트스톱과 상관없이 틱 맨 앞에서 한 틱 옮긴다.
문 전환 중에는 아래 대신 전환만 한 단계 진행한다(아래 "방 전환"). 전환 중에 누른 키 이벤트는 버리고, 키의 이전 상태는 그대로 두어 전환 중에 뗀 키는 전환 뒤 첫 틱에 뗀 이벤트로 간다. 그래서 스크립트가 받는 누름·뗌은 짝이 맞는다. 전환이 진행되는 틱에는 남은 히트스톱과 모아 둔 키를 버린다.
히트스톱이 남아 있으면(`HitstopTicks`) 아래 대신 그 값만 하나 줄인다(아래 "히트스톱과 화면 흔들림"). 아래 단계가 모두 멈추므로 틱으로 재는 규칙(무적·밀림·충전·번쩍임·폭발·다시 시작까지 남은 틱)도 그동안 흐르지 않는다. 그동안 누른 키는 모아 두었다가 끝난 첫 틱에 누른 이벤트로 보내고, 그 틱은 누르고 있는 것으로 친다. 그동안 뗀 키는 다음 틱에 뗀 이벤트로 가서 짧게 두드린 점프도 한 틱 누른 낮은 점프가 된다. 누르고 있던 키를 떼었다 다시 눌렀으면 뗌을 먼저 보낸다. 그래서 누름·뗌은 짝이 맞는다.
플레이어가 쓰러져 있는 동안은 입력 이벤트·플레이어 물리·문·체크포인트·피격을 건너뛰고 나머지는 그대로 돈다.

1. 앞 샷의 발사 간격이 끝났으면 기억해 둔 샷을 낸다(아래 "샷과 잡몹 체력"). 이어 입력 이벤트를 플레이어 스크립트에 보낸다(`JumpPressed`, 점프 키를 뗀 틱에 `JumpReleased`, `DashPressed`, `ShotPressed`, 샷 키를 뗀 틱에 `ShotReleased`, `AttackPressed`, 베기 키를 뗀 틱에 `AttackReleased`)
2. 스크립트 틱(`ScriptRuntime::Tick`). 동사는 몸통의 속도·방향(원웨이 내려가기는 위치)과 기믹의 이동 목표, 플레이어의 대시·밀림 틱, 벽 미끄럼 여부, 충전 단계, 베기 상태, 잡몹 체력·접촉 피해, 애니메이션 덮어쓰기만 바꾸고 샷을 낸다
3. 효과 틱: 잡몹 번쩍임·막기 반짝임·플레이어 발사 간격·브레이크·확정 딜 타임과 폭발·맞힌 자리 불꽃·움직임 먼지의 남은 틱을 줄인다. 브레이크 틱이 0 이 되면 게이지를 다 채우고 `Recovered` 를 보낸다(아래 "보스"). 효과를 만드는 단계(물리의 움직임 먼지, 구덩이 낙사·가시, 샷, 베기)보다 먼저라서 이번 틱에 생긴 효과는 온전한 틱 수만큼 그려진다
4. 몸통 물리: 기믹(테이블 순서로 옮기고 이번 틱 이동량을 남긴다, 아래 "기믹"), 플레이어(타고 있던 기믹의 이동량만큼 함께 옮기고 움직임 먼지를 남긴다, 아래 "물리"), 그다음 잡몹 테이블 순서
5. 문: 플레이어가 문에 들어가는지 본다(보스가 살아 있는 방은 잠겨 있다)
6. 카메라: 선행 오프셋을 한 틱 옮기고 로직 카메라를 정한다(연출 카메라의 보간은 이 순서 밖에서 틱 맨 앞에 한 틱 옮긴다. 아래 "카메라와 잡몹 수명")
7. 체크포인트: 이번 틱에 문 전환이 시작되지 않았으면 플레이어 지형 몸통이 겹친 지금 방 체크포인트로 다시 시작 자리를 옮긴다(아래 "플레이어 체력과 피격"). 구덩이·가시보다 먼저라서 밟은 틱에 쓰러져도 그 체크포인트에서 다시 시작한다
8. 구덩이 낙사와 가시: 플레이어 몸통이 방 아래로 다 빠지면 그 자리에서 쓰러진다. 이어 무적이 아닌 플레이어 몸통이 가시 칸의 면에 닿으면 쓰러진다(아래 "플레이어 체력과 피격")
9. 샷: 이번 틱에 낸 플레이어 샷은 먼저 몸통 끝에서 버스터 끝까지의 틈을 지나며 잰다(아래 "샷과 잡몹 체력"). 이어 플레이어 샷을 옮기고, 화면 밖에서 지우고(지형은 지나간다), Solid 기믹에 닿으면 지우며 그 기믹에 `Struck` 을 보내고, 잡몹을 맞힌다(막기가 막으면 튕기고 그 잡몹에 `Guarded` 를, 맞고 살아남은 잡몹에는 `Hit` 을 보낸다). 이어 적 탄을 옮기고 화면 밖이거나 고체 칸(칸 덮어쓰기 포함)에 닿으면 지운다(아래 "적 탄")
10. 베기: 피해가 있는 베기면 켜진 베기 상자에 겹친 Solid 기믹에 `Struck(StrikeKind.Slash)` 를 보내고 상자에 겹친 잡몹을 맞힌다(아래 "베기". 앞쪽 막기가 막으면 피해 없이 그 잡몹에 `Guarded(StrikeKind.Slash)` 를, 맞고 살아남은 잡몹에는 `Hit(StrikeKind.Slash)` 를 보낸다). 콤보 마지막 타는 살아남은 잡몹의 브레이크 게이지를 깎고, 0 이 되면 그 잡몹이 브레이크에 빠지며 `Broken` 을 보낸다(아래 "보스")
11. 피격: 플레이어 피격 판정이 잡몹(몸통이나 켜진 공격 상자)이나 적 탄과 겹치면 맞는다. 브레이크·확정 딜 타임 중이거나 그것이 끝난 뒤 아직 겹쳐 있는 잡몹은 맞히지 않는다(아래 "보스"). 저스트 대시 창이 열려 있으면 맞는 대신 성공한다(아래 "저스트 대시")
12. 범위 밖·방 아래 잡몹 정리(보스는 지우지 않는다)와 스폰(아래 "카메라와 잡몹 수명")
13. 쓰러져 있으면 다시 시작까지 남은 틱을 줄이고, 다 되면 다시 시작한다
14. 캐릭터 애니메이션: 플레이어·잡몹 재생기에 지금 상태의 태그(스크립트가 덮었으면 그 태그)를 틀고 한 틱 진행한다(위 "캐릭터 애니메이션"). 문 전환 중에도 전환 단계 뒤에 돈다

9·10 단계에서 보낸 기믹 `Struck` 과 잡몹 `Guarded`·`Hit`·`Broken` 이벤트, 3단계에서 보낸 `Recovered` 는 스케줄러 대기열에 쌓였다가 다음에 도는 2단계(스크립트 틱, 히트스톱이 걸렸으면 끝난 뒤) 맨 앞에서 처리된다. 그래서 벽 스크립트가 모양을 `None` 으로 바꾸면 그 틱의 물리부터 지나갈 수 있고, 방패병 스크립트가 막기를 끄면 그 틱의 샷·베기부터 맞는다.

## 방 데이터

방 묶음은 LDtk 1.5.3 프로젝트 `Rooms/LoomZero.ldtk` 다. 프로젝트 읽기는 프레임워크(`framework::ldtk::ParseProject`, [`architecture.md`](../../../Docs/architecture.md) 데이터 읽기)가 하고, 레벨을 방으로 옮기는 규칙(`RoomFromLdtk`, 파일 단위는 `AppendLdtkRooms`)은 이 게임이 정한다. 방은 스테이지 1 의 열세 방이 아래 표 차례로 오른쪽 문으로 이어지고, 시작 방은 `S1Start` 다(스테이지 1 화이트박스). 도입 세 방은 구덩이·가시가 없고 잡몹을 한 종류씩 처음 보이며, 말 없이 기술을 하나씩 익히는 튜토리얼이다(`S1Start` 이동·점프·샷·베기, `S1Climb` 벽점프, `S1Dash` 대시 점프·차지샷·저스트 대시). 1구간은 구덩이(`S1Hall`), 움직이는 발판과 `Flyer`(`S1Lift`), 세로 오르기(`S1Shaft`), 가시와 무너지는 발판(`S1Crumble`)을 차례로 처음 내고, 중간 보스 뒤 2구간은 앞에서 본 잡몹과 지형을 섞는다. 긴 방(`S1Hall`·`S1Shaft`·`S1Guard`·`S1Gauntlet`)에는 체크포인트가 하나씩 있다. `S1Boss` 는 보스 1 방이다. 너비는 한 화면이고 높이는 시야보다 조금 높으며 방 전체를 `CameraLock` 이 덮는다. 안쪽 바닥이 평평하고, 양옆 끝 열은 바닥에서 천장까지 막혀(왼쪽은 벽과 들어오는 문) 보스가 어느 쪽 벽에든 매달리며, 천장은 벽 내려찍기의 매달림 높이에 보스 몸통 키를 더한 것보다 높다(테스트 `volt_room`). `VoltHunter` 가 오른쪽에 하나 있다. 문으로 이어지지 않고 워프로만 가는 개발 전용 방이 넷 더 있다: 연습 방 `Practice`(아래 "연습 방과 디버그 API"), 원경 시험용 야외 방 `Outdoor`(원경 `Hills`, 화면보다 넓고 높으며 언덕·원웨이 발판·계단 블록과 `Walker` 하나가 있다), 카메라 고정 구역 시험용 `Arena`(`Entry` 가 있는 한 화면 남짓한 복도 끝에, 너비는 화면과 같고 높이는 시야보다 낮은 `CameraLock` 이 덮은 아레나가 있고 잡몹·문은 없다), 기믹 시험용 `Lift`(`Entry` 옆 구덩이 위를 오가는 가로 발판과, 바닥에서 오른쪽 턱 높이까지 오르내리는 세로 발판이 있고, 오른쪽 턱 높이에서 왼쪽 위 턱까지 무너지는 발판을 밟아 건넌다. `Entry` 와 구덩이 사이 바닥에 두 칸 높이 부서지는 블록이, 왼쪽 위 턱 복도에 천장까지 막는 부서지는 벽이 있다). 넷은 레벨 필드 `Dev` 가 참이라 출시 구성은 읽지 않는다. 플레이어가 설 수 있는 자리는 위로 몸통이 드는 칸 수(`playerHeight` 를 칸 크기로 올림)보다 한 칸 더 비운다. 몸이 겨우 드는 천장 밑에서는 뛰자마자 머리를 박기 때문이다. 원웨이 발판은 밑을 지나갈 수 있어 막는 칸으로 세지 않고, 위가 방 밖까지 트였으면 된다(테스트 `room_headroom`). 원웨이 칸이 가로로 끊기지 않고 이어진 줄은 기본 잡몹 몸통 너비(`mobWidth` 를 칸 크기로 올림)보다 한 칸 넓어, 잡몹이 올라서서 돌아설 수 있다(테스트 `room_platform_width`). 경사·반칸·고체 블록 위는 이 검사 밖이고, 기믹 발판도 플레이어만 밟아(잡몹은 지나간다) 검사하지 않는다. 걷는 땅 잡몹(`Walker`·`ShieldGuard`)의 순찰 구간(스폰 칸에서 좌우로 걸어갈 수 있는 바닥)은 가시 바닥을 지나지 않고, 양 끝이 벽·턱이거나 바닥에 닿는 낙차다. 플레이어는 구덩이·가시 가장자리에 착지해 서므로, 그 자리까지 걸어오는 잡몹에 부딪혀 밀리면 떨어져 죽는다. 그래서 착지 자리와 순찰 구간 사이에 한 칸 턱을 둔다(테스트 `room_patrol_hazard`). 몸통 높이는 보지 않는다(설 수 있는 자리는 머리 위가 비어 있다). 세 검사는 개발 전용 방을 포함한 방 묶음 전체에 걸린다.

| 방 | 구간 | 짜임 |
|---|---|---|
| `S1Start` | 도입 | 시작점 앞 평지, 한두 칸 계단, 빠져도 걸어 나오는 얕은 도랑, 한 번 뛰어 오르는 세 칸 블록, 끝에 `Walker` |
| `S1Climb` | 도입 | 왼쪽 아래 문에서 들어와 세 칸 폭 굴뚝을 벽점프로 올라 오른쪽 위 턱의 문으로 나간다 |
| `S1Dash` | 도입 | 대시 점프로만 넘는 넓은 도랑 둘(빠지면 한 번 뛰어 나온다). 둘째 도랑 건너편 턱 끝을 바닥부터 천장까지 부서지는 벽이 막아 도랑 앞에서 차지샷으로 부수고 건넌다. 끝은 머리 위가 네 칸뿐인 낮은 통로이고, 안쪽 문 앞에 `Turret` 이 있다 |
| `S1Hall` | 1구간 | 긴 복도. 앞쪽은 구덩이 없이 `Walker`, 블록 앞 평지의 `ShieldGuard` 이고, 그 뒤 세 칸 기둥 너머의 골을 `Walker` 가 순찰한다. 골의 `Walker` 는 기둥에 막혀 넘어오지 못하고, 기둥 앞에 선 채 쏜 샷은 기둥을 지나 맞는다(벽 너머 버스터 구간). 골은 기둥 앞에서 다 보이는 너비다. 골 끝 턱 너머 구덩이 앞에 체크포인트가 있고, 뒤쪽은 두 칸 구덩이와, 가운데 원웨이 발판을 딛고 건너는 넓은 구덩이, 그 너머 턱 뒤 문 앞의 `Walker` |
| `S1Lift` | 1구간 | 구덩이 위를 가로·세로·가로 움직이는 발판 셋과 기둥 둘로 건넌다. 마지막 발판 위에 `Flyer` |
| `S1Shaft` | 1구간 | 왼쪽 아래 문에서 오른쪽 위 문까지 오르는 세로 방. 원웨이 발판과 층을 번갈아 딛고, 오른쪽 벽의 두 칸 틈은 벽점프로 오른다. `Walker`·`Turret`·`Flyer` 둘, 위쪽 층에 체크포인트 |
| `S1Crumble` | 1구간 | 가시 바닥 위 무너지는 발판 다섯과 가운데 쉼터 섬, `Flyer`, 끝 턱 뒤 문 앞의 `Walker` |
| `S1Gate` | 중간 보스 | 쉼터 복도 |
| `S1Cannon` | 중간 보스 | `WallCannon` 아레나. 짧은 복도 끝 아레나 전체를 `CameraLock` 이 덮고 왼쪽 문 앞에 `Entry` 가 있다. 나가는 오른쪽 문은 포대 몸통 뒤에 있어 쓰러뜨려야 지난다 |
| `S1Guard` | 2구간 | 높은 턱에서 내려가는 계단식 방. 턱으로 가시 구덩이 앞과 나뉜 평지의 `ShieldGuard`, 가시 구덩이를 건너는 동안 쏘는 받침 위 `Turret`, 가시 구덩이 너머 체크포인트, 아래층의 `ShieldGuard`·`Walker`·`Flyer` |
| `S1Gauntlet` | 2구간 | 가시 바닥 위 움직이는 발판과 그 끝 기둥 위 `Turret`, 기둥과 턱 사이 골의 `ShieldGuard`, 턱 너머 구덩이 앞의 체크포인트, 구덩이 위 무너지는 발판 둘과 `Flyer`, 끝 턱 뒤 문 앞의 `Walker` |
| `S1BossGate` | 보스 | 쉼터 복도 |
| `S1Boss` | 보스 | 보스 1 `VoltHunter` 방(위) |

| LDtk | 이름 | 뜻 |
|---|---|---|
| 레벨 | 레벨 이름 | 방 이름(문 연결에 쓴다). 칸 크기 `kTileSize`, 너비 `kViewTilesX` 칸 이상, 높이 `kMinRoomTilesY` 칸 이상(시야보다 낮을 수 있다) |
| IntGrid 레이어 | `Collision` | 값 이름 `Solid` 고체, `OneWay` 원웨이 발판, `Door` 문, `Spike` 가시, `SlopeUpRight` 오른쪽이 높은 경사, `SlopeUpLeft` 왼쪽이 높은 경사, `GentleUpRightLow`·`GentleUpRightHigh` 오른쪽이 높은 완만한 경사의 아래·위 칸, `GentleUpLeftLow`·`GentleUpLeftHigh` 왼쪽이 높은 완만한 경사의 아래·위 칸, `HalfBlock` 반칸 블록. 0 은 빈칸이다. 값 번호는 정의가 정하고 이름으로 읽는다 |
| Entities 레이어 | `Entities` | `Player` 플레이어 시작(레벨마다 하나까지), `Torch` 뒷벽 횃불(빈칸이고 그림과 점광원만 있다), `Entry` 디버그 워프 진입점(방마다 하나까지), `Walker`·`Turret`·`Flyer`·`ShieldGuard`·`VoltHunter`·`WallCannon`·`Dummy` 스폰 지점(엔티티 이름이 스크립트 이름, 보스(`VoltHunter`·`WallCannon`)는 방마다 하나까지), `CameraLock` 카메라 고정 구역(크기를 바꿀 수 있는 사각형, 아래), `Checkpoint` 체크포인트(크기를 바꿀 수 있는 사각형, 아래), `MovingPlatform`·`CrumblePlatform`·`BreakableWall` 기믹(크기를 바꿀 수 있는 사각형, 엔티티 이름이 스크립트 이름, 아래) |
| 레벨 필드 | `Left`·`Right`(String) | 왼쪽·오른쪽 문이 이어지는 방(레벨 이름) |
| 레벨 필드 | `Backdrop`(String) | 원경 이름(`Backdrops` 표). 채우면 야외 방이다(`Room::backdrop`): 뒷벽 오토타일을 깔지 않아 빈칸 너머로 원경이 비친다. 표에 없는 이름이면 읽기가 실패한다 |
| 레벨 필드 | `Dev`(Bool, 기본 false) | 개발 전용 방. `AppendLdtkRooms` 는 인자 `includeDevRooms` 가 거짓이면 이 레벨을 방 검사 없이 건너뛴다. World 는 기본으로 개발 구성에서 읽고 출시 구성에서 건너뛴다(`SetIncludeDevRooms`). 필드가 없거나 null 이면 거짓이고, Bool 이 아니면 읽기가 실패한다. 건너뛴 방을 가리키는 문은 방 연결에서 실패하므로 개발 전용 방은 다른 방의 문이 가리키지 않게 둔다 |
| 타일셋 | `Tiles` | `../Assets/tileset.png`(격자 `kTileSize`, 여백·간격은 `tileset::kPadding`·`kSpacing`). 타일 레이어는 이 타일셋(격자·여백·간격·크기가 같은 것)만 쓴다 |
| 타일 레이어 | `Back`, 그 밖의 이름 | 타일셋이 있는 레이어(Tiles 레이어, AutoLayer, 자동 레이어 규칙을 단 IntGrid)는 그리는 타일이다. `Back`(`kBackTileLayer`)은 뒷벽 패스, 나머지는 칸 패스이고 아래 레이어부터 레이어 안의 순서대로 쌓으며 뒤집기를 지킨다. 한 패스에 타일 레이어가 없으면 그 패스는 코드 오토타일이다(비어 있는 타일 레이어는 비어 있는 패스다) |

- 엔티티가 놓인 칸은 엔티티 사각형의 아래 가운데 바로 위 픽셀이 든 칸이다. 기준점(pivot)·크기를 바꿔도 발이 놓인 칸이 그대로다. 그 칸은 빈칸이어야 한다(`CameraLock`·`Checkpoint`·기믹은 칸을 차지하지 않아 이 규칙 밖이다)
- `CameraLock` 은 엔티티 사각형(기준점과 크기로 구한 왼쪽 위와 너비·높이)이 그대로 칸 단위 사각형(`Room::cameraLocks`, `tx ty w h`)이 된다. 왼쪽 위와 크기가 칸 격자(`kTileSize`)에 맞지 않으면 읽기가 실패한다. 구역은 1칸 이상이고 방 안에 들며 서로 겹치지 않아야 하고(맞닿는 것은 된다), 놓은 순서와 상관없이 위에서 아래로, 줄마다 왼쪽에서 오른쪽(왼쪽 위 칸 기준) 순서로 둔다
- `Checkpoint` 도 엔티티 사각형이 그대로 칸 단위 사각형(`Room::checkpoints`, `tx ty w h`)이 되고 칸 격자에 맞지 않으면 읽기가 실패한다(정의의 기준점은 아래 가운데다). 사각형이 밟는 판정 구역이고, 아래 가운데(가운데 x, 아랫변)가 다시 시작 자리다(`Checkpoint::SpotX`·`SpotFeetY`). 1칸 이상이고 방 안에 들며 서로 겹치지 않아야 하고(맞닿는 것은 된다), 자리 칸(엔티티가 놓인 칸과 같은 셈으로 아래 가운데 바로 위 픽셀이 든 칸)은 빈칸, 그 아래 칸은 설 수 있는 칸(고체·원웨이·경사·반칸 블록. 가시·문·빈칸·방 아래 바깥은 안 된다)이어야 한다. 순서는 `CameraLock` 과 같다. 긴 방 안쪽에 두고 보스 방에는 두지 않는다(배치 지침이고 읽기 검사는 아니다)
- 기믹(엔티티 이름이 `Room.cpp` 의 기믹 표 `kGimmickKinds` 에 있는 스크립트 이름)도 엔티티 사각형이 그대로 처음 자리 칸 사각형(`Room::gimmicks` 의 `GimmickSpot`, `tx ty w h`)이 되고 칸 격자에 맞지 않으면 읽기가 실패한다. Point 필드 `To` 는 경로 끝 사각형의 왼쪽 위 칸이고(크기는 처음 자리와 같다), 필드가 없거나 null 이면 경로 끝이 처음 자리다. Point 가 아니면 읽기가 실패한다. 경로 끝을 받는 종류는 기믹 표의 `path` 가 참인 것(`MovingPlatform`)뿐이고, 받지 않는 종류(`CrumblePlatform`·`BreakableWall`, 정의에 `To` 필드가 없다)는 `To` 가 null 이 아니면 읽기가 실패한다. 처음 자리와 경로 끝은 1칸 이상이고 방 안에 들어야 하며, 타일·다른 기믹과 겹쳐도 된다. 다만 띄울 때 Solid 인 종류(`BreakableWall`)는 덮는 칸이 모두 빈칸이어야 하고, 아니면 그 칸을 밝혀 읽기가 실패한다(오토타일이 벽 뒤에 뒷벽을 깔고, 부서진 뒤 방 칸이 그대로 드러난다). 순서는 `CameraLock` 과 같고(처음 자리 왼쪽 위 칸 기준) 이 순서가 띄우는 순서다. 기믹 표의 스크립트도 모듈 검사에 든다(아래)
- 플레이어가 놓이는 자리마다 그 자리에 선 플레이어 지형 몸통(`playerWidth`·`playerHeight`, 발이 자리 높이)이 띄울 때 Solid 인 기믹 종류의 처음 자리 사각형과 넓이 있게 겹치면 방 묶음을 읽지 않는다(`CheckSpawnSpotsClear`, World 가 방 묶음을 받을 때 연결 검사 뒤에 해 방 텍스트와 LDtk 가 같다). 자리는 시작점, 진입점, 체크포인트의 다시 시작 자리, 문으로 들어와 멈추는 자리(문 전환이 걸어 들이는 x, `Room::DoorEntryX`)다. 문으로는 문 높이 안 어디로든 들어오므로 문 자리는 문 첫 줄부터 문 아래끝까지(몸통이 더 길면 몸통 높이)를 본다. 오류는 방 이름, 자리, 기믹 번호와 사각형을 밝힌다
- 보스 스폰은 방마다 하나까지이고(`Room::bossSpawn`), 보스 방은 바닥 줄(맨 아래 줄)에 빈칸이 없어야 한다. 보스가 구덩이로 떨어져 잠긴 방을 풀 수 없게 되는 일을 막으려고 읽을 때 거절한다
- 스폰·횃불은 에디터에 놓은 순서와 상관없이 위에서 아래로, 줄마다 왼쪽에서 오른쪽 순서로 둔다. 스폰 순서가 같은 틱에 띄우는 순서다
- 스폰 엔티티 표(글자, 스크립트, 보스 여부, 캐릭터 시트 여부)는 `Room.cpp` 의 `kSpawnGlyphs` 에 있고, 시트가 없는 항목(`Dummy`)은 캐릭터 시트를 읽지 않고 그림도 임시 사각형이다.  모듈을 바꿀 때 `Player` 와 이 표·기믹 표의 스크립트가 모두 있는지 검사한다(없으면 그 모듈을 쓰지 않는다)
- 타일 레이어의 타일은 번호가 타일셋 안이고, 그림 위치(src)가 번호의 칸과 같으며, 방과 겹쳐야 한다. 타일·레이어 투명도는 읽지 않는다. 지금 `LoomZero.ldtk` 에는 타일 레이어가 없어 모든 방을 코드 오토타일로 그린다
- 타일셋이 없는 다른 레이어와 필드는 읽지 않는다. 문 연결은 필드로만 정하고 월드 보기의 레벨 위치는 쓰지 않는다(에디터에서는 이어지는 두 문의 아래끝이 같은 높이에 오게 레벨을 놓는다). 레벨을 따로 저장하는 설정, 여러 월드, 레이어 오프셋은 읽기가 실패한다
- 그림(`Room::IsSolid`, 코드 오토타일)은 방 왼쪽·오른쪽·아래 바깥을 고체, 위쪽 바깥을 빈칸으로 본다. 가시도 고체이지만 돌(`Room::IsWall`)은 아니다. 물리(`Room::ShapeAt`)는 아래 바깥도 빈칸으로 보므로 바닥 줄의 빈칸이 구덩이다(아래 "물리")
- 완만한 경사의 반칸 높이 변은 옆 칸의 같은 높이 변(완만한 경사·반칸 블록)과 맞닿게 잇는다(`framework::GentleSlopeJoined`). 끊긴 반칸 변이 있으면 방을 읽지 못한다. 반칸 블록은 혼자 놓아도 된다
- 문은 왼쪽·오른쪽 끝 열의 아무 높이에 `Door` 를 `kMinDoorRows` 칸 이상 세로로 끊기지 않게 이어 둔다(쪽마다 하나). 물리에서는 고체이고 잠기지 않는다. 문이 있는 쪽의 연결 필드만, 꼭 채운다
- 방 묶음을 읽을 때(`LinkRooms`) 시작점이 있는 방이 정확히 하나인지, 문이 가리키는 방이 있는지, 그 방의 반대쪽 문이 이 방을 가리키고 칸 수가 같은지 검사한다. 하나라도 어긋나면 묶음을 받지 않는다

### 방 텍스트 (테스트 고정 데이터)

테스트는 방을 텍스트로 적는다(`ParseRoom`, `World::LoadRooms`). LDtk 레벨과 같은 검사를 거쳐 같은 `Room` 이 된다. 첫 빈 줄까지가 지도(`kMinRoomTilesY` 줄 이상)이고, 그 뒤가 연결 줄이다. 끝의 빈 줄은 무시한다.

- 지도는 모든 줄의 길이가 같고 너비는 `kViewTilesX` 이상이다. `#` 고체, `=` 원웨이 발판, `/` 오른쪽이 높은 경사, `\` 왼쪽이 높은 경사, `r`·`R` 오른쪽이 높은 완만한 경사의 아래·위 칸, `l`·`L` 왼쪽이 높은 완만한 경사의 아래·위 칸, `_` 반칸 블록, `^` 가시, `|` 문, `.` 빈칸, `*` 뒷벽 횃불, `P` 플레이어 시작(한 개까지), `w` `Walker`·`t` `Turret`·`f` `Flyer`·`s` `ShieldGuard`·`C` `WallCannon`·`B` `VoltHunter`·`d` `Dummy` 스폰 지점, `E` 디버그 워프 진입점(한 개까지)이다
- 연결 줄은 빈 줄이거나 `left = 방이름`·`right = 방이름`(문이 있는 쪽에만, 꼭)·`backdrop = 원경이름`(한 번까지, LDtk `Backdrop` 필드와 같다)·`lock = tx ty w h`(칸 단위 정수 넷, 여러 번, LDtk `CameraLock` 과 같다)·`checkpoint = tx ty w h`(칸 단위 정수 넷, 여러 번, LDtk `Checkpoint` 와 같다)·`gimmick = 스크립트이름 tx ty w h [toTx toTy]`(처음 자리 칸 사각형과 경로 끝 왼쪽 위 칸, 경로 끝을 빼면 처음 자리, 경로 끝은 받는 종류만, 여러 번, LDtk 기믹 엔티티와 같다)이다. 지도 바로 뒤에 빈 줄 없이 적은 연결 줄은 지도 줄로 읽혀 줄 길이 오류가 난다

## 방 전환

- 몸통 전체가 문 높이 안에 든 채로 문에 붙어 그쪽으로 밀면 전환이 시작된다(맞고 밀려나는 중, 베는 동안, 쓰러져 있는 동안은 시작하지 않는다). 전환 중에는 스크립트·몸통 물리·화면 밖 정리가 멈추고, 입력 이벤트는 버린다
- 단계는 열림(`doorTicks`) → 스크롤(`scrollTicks`) → 닫힘(`doorTicks`)이다
  - 열림: 옛 방 문의 셔터가 올라간다
  - 스크롤: 첫 틱에 옛 방 잡몹을 `DespawnAll` 하고 샷·적 탄·폭발·맞힌 자리 불꽃·움직임 먼지를 지우며, 옛 방 기믹의 마지막 모습을 그리기용으로 남긴 뒤(`Transition::prevGimmicks`) 지우고 지금 방을 새 방으로 바꿔 새 방 기믹을 처음 자리에 띄운다(아래 "기믹"). 플레이어·카메라 좌표를 새 방 기준으로 옮기는데, 오른쪽 문으로 나가면 옛 방이 새 방 왼쪽에(왼쪽 문이면 오른쪽에), 두 문의 아래끝이 같은 높이에 오게 붙어 있다고 본다(`prevOffsetX`·`prevOffsetY`). 그래서 플레이어 y 는 두 문 아래끝의 높이 차만큼 옮겨진다. 이 좌표에서 카메라는 옛 방 화면(`startCameraX`·`startCameraY`)에서 새 방 화면(`endCameraX`·`endCameraY`)까지 두 축을 같은 비율로 옮기고 틱마다 정수 픽셀로 반올림한다. 새 방 화면은 플레이어가 걸어 들어가 멈출 자리(`endX`, 옮긴 몸통 y)에서 로직 카메라와 같은 규칙(선행 오프셋·고정 구역, 아래 "카메라와 잡몹 수명")으로 섞지 않고 정한 화면이고, 이때 고정 구역 상태도 그 자리로 맞춘다. 문 앞에 고정 구역이 없고 선행 오프셋이 문 안쪽 자리에서 화면 가운데까지의 거리보다 짧으면 두 화면 모두 방 끝에서 잘려 가로로 정확히 한 화면 흐른다. 들어와 멈출 자리가 고정 구역 안이면 그 구역 화면에서 끝나므로 정확히 한 화면이 아닐 수 있다. 플레이어는 들어온 문 바로 안쪽까지 걸어간다. 렌더러는 옛 방(남긴 옛 방 기믹 포함)도 함께 그린다. 두 방은 좌우로 맞붙어 화면의 열마다 한 방에 속하므로, 그 방 위아래 밖에 든 칸(문 높이가 다르면 생긴다)은 그 열의 가장 가까운 방 줄(아래 밖은 맨 아래 줄, 위 밖은 맨 위 줄)이 고체(벽·문)인지를 이어 받아 코드 오토타일 규칙으로 메운다. 그래서 구덩이 열 아래는 뒷벽으로 뚫린 채, 나머지는 돌로 찬 채 이어진다
  - 닫힘: 새 방 문의 셔터가 내려온다. 끝나면 다시 시작 자리를 들어온 자리로 정하고, 로직 카메라를 한 틱 따라가게 한 뒤 화면 안 스폰 지점에서 잡몹을 띄운다. 선행 오프셋은 전환 중에 그대로이고 고정 구역 상태는 스크롤 시작에 맞춰 두었으므로 이 카메라는 끝 화면과 같고 섞지도 않는다(닫힘 끝과 그다음 틱에 튀지 않는다)
- 스크립트 인스턴스·상태는 그대로다. 대시·밀림·대시 점프·벽 미끄럼·베기와 속도는 버린다

## 물리

- 좌표·시간 단위는 [`coordinates.md`](../../../Docs/coordinates.md) 규약을 따른다. C++ 월드, 호스트 함수, 스크립트가 같은 단위(위치는 충돌 사각형 가운데의 월드 픽셀, 속도 px/s, 가속도 px/s², 시간 길이는 틱)로 값을 주고받는다
- 몸통(`Body`)은 위치(사각형 가운데), 크기, 속도(px/s), 바라보는 쪽, 바닥 여부다. 플레이어(`Player`)와 잡몹(`Mob`)이 하위 구조체로 갖는다. 샷과 적 탄은 원이고 위치가 원 가운데다. 타일 판정에 쓰는 모서리는 `Left`·`Right`·`Top`·`Bottom`(`Entities.h`)으로 구한다
- 중력을 더한 뒤 공용 타일 충돌(`framework::MoveBox`, [`tile_collision.md`](../../../Docs/tile_collision.md))로 x 축, y 축 순서로 옮겨 막힌 면에 붙인다. 한 틱에 더하는 양은 `framework::PerTick` 으로 바꾼다. 막힌 축의 속도는 0 이 되고, 바닥에 서면 그 틱의 `grounded` 가 참이다. 직전 틱에 서 있던 몸통은 바닥에 붙여 옮긴다. 한 틱 이동은 타일 한 칸보다 짧아야 한다
- 방은 `Room::ShapeAt` 으로 칸 모양을 알린다. 고체·문·가시는 꽉 찬 칸, 경사·완만한 경사·반칸 블록은 같은 이름의 바닥 경사 칸이고, 방 왼쪽·오른쪽 바깥은 꽉 찬 칸, 위쪽·아래 바깥은 빈칸이다. 그래서 바닥 줄의 빈칸은 구덩이이고 몸통은 방 아래로 떨어져 나간다. 잡몹의 낭떠러지 판정은 구덩이 가장자리도 낭떠러지로 본다
- 지형 판정은 방 칸 위에 월드가 가진 지금 방의 칸 덮어쓰기(`World::tileOverrides_`)를 얹은 격자(`World::Grid`)를 본다. 덮어쓰기는 Solid 기믹(아래 "기믹")이 덮은 칸을 꽉 찬 칸으로 바꾸고, 살아 있는 Solid 기믹 모두로 다시 만든다(기믹을 띄우거나 지우거나 모양이 Solid 로 들고 날 때). 몸통 이동(`MoveBox`)·벽·낭떠러지·바닥 질의·벽 옆 판정·원웨이 내려가기·적 탄의 지형 판정·시야(`LineOfSight`)가 모두 이 격자를 쓴다. 오토타일 그리기와 방 데이터 검사(설 자리 위 빈칸, 다시 시작 발밑)는 방 칸만 본다
- 경사: 몸통은 발 가운데가 빗면에 닿게 서서 오르내린다(한쪽 아래 모서리는 빗면에 묻힌다). 직전 틱에 서 있던 몸통은 내리막에서도 바닥에서 떨어지지 않는다. 경사 칸의 옆 변은 그 높이까지 벽이고(반칸 턱은 뛰어서 넘는다), 경사 칸 아랫변은 머리를 막는다. 가로 속도는 평지와 같고 경사에서 미끄러지지 않는다
- 원웨이 타일은 내려가는 몸통의 발이 그 틱에 윗면을 위에서 아래로 지날 때만 막는다. 옆으로는 지나가고, 아래에서 뛰어 오르면 통과한다. 잡몹의 낭떠러지 판정은 원웨이와 경사 빗면도 바닥으로 본다
- 원웨이에서 내려가기(`DropThrough`)는 발밑 줄에 고체·경사가 없고 원웨이가 있을 때만 몸통을 `kDropNudge` 만큼 내려, 다음 물리 단계에서 그 발판을 지나 떨어지게 한다. 기믹 발판에 서 있으면 발밑 줄과 상관없이 같은 만큼 내리고 선 기믹을 놓는다
- 기믹 발판(모양 `GimmickShape::OneWay`, 아래 "기믹")은 플레이어만 밟는다(잡몹·샷·적 탄은 지나간다). 플레이어 물리 단계는 다음 순서다
  - 지난 물리 단계 끝에 기믹 위에 서 있었고(`Player::gimmick`) 그 기믹이 아직 원웨이면 이번 틱 그 기믹의 이동량(`Gimmick::dx`·`dy`)을 플레이어 이동에 더해 함께 `MoveBox` 로 옮긴다. 충돌이 꺼진 기믹은 이동량을 더하지 않아 위에 있던 플레이어가 그 틱부터 중력으로 떨어진다. 그래서 고체에 막히면 함께 가지 못하고 밀려나 발판에서 떨어질 수 있다. 기믹 위에서는 바닥에 붙여 옮기지 않는다(바닥 붙이기는 타일 바닥에 서 있었을 때만)
  - 타일 이동 뒤 원웨이 착지 규칙으로 기믹 윗면을 본다: 가로로 겹치고, 이번 틱 발이 (기믹이 이번 틱 옮긴 만큼 되돌린) 지난 윗면 위에 있다가 지금 윗면 아래로 내려왔으면 그 윗면에 선다. 여럿이면 가장 높은 윗면이고, 그 자리에 몸통이 들지 않으면(`BoxFits`, 천장에 끼면) 서지 않는다. 같은 틱에 타일 바닥에 섰으면 타일 바닥과 같거나 낮은 윗면은 보지 않는다(같은 높이면 타일이 이긴다). 서면 발을 윗면에 붙이고 세로 속도를 0 으로, 바닥 여부를 참으로 두고 선 기믹을 기억한다
  - 아래에서 뛰어 오르면 지나간다. 뛰어서 떠나면 기믹 속도를 물려받지 않는다. 오르는 기믹은 그 경로 안의 타일 바닥에 선 플레이어를 들어 올린다
  - 기믹 위에 가만히 서 있으면(그 틱 플레이어 좌우 속도가 0 이고 벽에 막히지 않았으면) 몸통 가운데와 기믹 왼쪽 끝의 가로 거리를 정수 픽셀로 맞춘다(자리에 몸통이 들 때만). 렌더러가 둘을 따로 반올림해 그려도 화면 거리가 틱마다 같아서, 가로로 움직이는 발판 위에서 발판이나 플레이어가 1픽셀씩 떨리지 않는다
- 플레이어 좌우 속도는 피격 밀림 → 대시 → 벽점프 밀림 → 서서 베기 → 입력 순으로 하나만 쓴다
  - 대시: `dashTicks` 틱 동안 입력 대신 바라보는 쪽으로 `dashSpeed` 로 달린다. 벽에 막히면 남은 틱을 버린다. 중력은 그대로 받는다
  - 공중 대시(`AirDash`): `airDashTicks` 틱 동안 대시처럼 달리되 세로 속도를 0 으로 두고 중력을 더하지 않아 높이를 지킨다(`Player::airDash`). 대시가 끝나거나(다 달림·벽에 막힘) 땅에 서면 공중 대시가 끝나고, 땅에 섰을 때 남은 대시 틱은 땅 대시로 잇는다. 끝난 뒤에는 대시 점프처럼 착지하거나 벽 미끄럼에 들어갈 때까지 공중 좌우 속도가 `dashSpeed` 다
  - 대시 점프: 대시 중에 `Jump` 하면 대시를 끝내고, 착지하거나 벽 미끄럼에 들어갈 때까지 공중 좌우 속도가 `dashSpeed` 다
  - 벽점프 밀림: `wallKickTicks` 틱 동안 입력을 무시하고 벽 반대쪽으로 `wallKickSpeed` 로 밀려난다. 밀림이 끝나고 다시 벽 쪽으로 누르면 더 높은 곳에 붙어 벽을 타고 오를 수 있고, 반대쪽을 누르고 있으면 그쪽으로 이어 가 마주 보는 벽으로 건너간다
  - 서서 베기: 움직임이 `SwingMove::Stand` 인 베기가 도는 동안 좌우 속도는 0 이다. 대시 베기(`SwingMove::Dash`)는 대시 틱이 남은 동안 위 대시로 달리고 대시가 끝나면 서서 벤다(아래 "베기"). 베는 동안은 입력으로 바라보는 쪽을 바꾸지 않는다
- 벽 미끄럼이 켜져 있으면 낙하 속도의 한도가 `maxFallSpeed` 대신 `wallSlideSpeed` 다. 오르는 속도는 자르지 않는다. 벽 미끄럼 중에는 벽 반대쪽을 본다. 벽 미끄럼 중에 붙은 벽의 반대쪽을 누르면 좌우 속도가 0 이라 스크립트가 미끄럼을 끌 때까지 벽에 붙어 있다(아래 "스크립트" `WALL_STICK`)
- 움직임 먼지(`Dust`, 그리기 전용)는 플레이어 물리 단계가 앞뒤 상태로 남긴다. 땅에서 대시하면 대시가 시작된 틱부터 `dashDustInterval` 틱마다 움직이기 전 발 뒤 끝 아래 바닥에(경사에서는 발 가운데보다 높거나 낮은 빗면에 붙인다, `World::FootFloorY`), 벽점프하면 그 틱에 차기 전 벽에 닿은 발에, 공중에서 땅으로 내려앉은 틱에 그 틱 낙하 속도(중력을 더하기 전)가 `landDustSpeed` 이상이면 발밑 가운데에, 벽 미끄럼이 켜진 채 벽에 붙어 내려가는 동안은 첫 틱부터 `wallSlideDustInterval` 틱마다 벽에 닿은 발에(벽 불꽃) 남긴다. 먼지는 그때 플레이어가 보는 쪽을 지니고 `dustTicks` 틱 동안 남는다
- 벽은 옆으로 1픽셀 옮기면 막히는 것이다(`framework::BlockedBeside`). 원웨이는 벽이 아니다
- 비행 잡몹(`Mob::flying`, 스크립트가 `SetFlying` 으로 켠다)은 `World::MoveFlyingMob` 이 옮긴다
  - 중력을 받지 않고 바닥에 붙여 옮기지 않는다. 같은 `MoveBox` 로 옮기므로 고체·경사·문을 지나지 않고, 원웨이는 내려갈 때만 막는다. 막힌 축의 속도는 0 이다. `grounded` 는 그 틱 이동이 바닥 윗면에서 끝났는지다
  - `WaitFlyTo` 이동(`Mob::fly`)이 없으면 가로는 `Walk` 속도로 바라보는 쪽, 세로는 0 이라 제자리에 떠 있다
  - `WaitFlyTo` 이동 중에는 목표 쪽으로 곧게 `speed` 로 옮긴다. 남은 거리가 한 틱 이동 이하인 틱에는 남은 만큼 옮기고 막히지 않았으면 목표 좌표를 그대로 넣어 끝낸다(지나치지 않고 정확히 선다). 그 틱에 벽·천장에 막혔거나 바닥이 세로 이동을 바꿨으면(어느 축이든 막히면) 그 자리에서 끝낸다. 끝나면 속도를 0 으로 둔다
  - 낭떠러지가 없다(`LedgeAhead` 는 거짓)
- 튜닝 값은 `Tuning.h` 의 `kTuning` 이다. `kTuning` 은 전역 저장소(`MutableTuning()`)를 가리키는 읽기 전용 참조이고(프로세스에 하나), 쓰는 곳은 `LoadTuning` 과 디버그 패널뿐이다. 값의 원본은 `Data/tuning.json` 하나이고 C++ 에는 기본값이 없다(읽기 전에는 모든 필드가 0 이다)
  - 파일은 최상위 객체에 묶음 객체(`movement`·`dash`·…·`features`)를 두고 묶음마다 필드 이름과 값을 둔다. 묶음·필드와 그 순서, 종류(Float·Int·Bool), 최솟값, 패널 드래그 폭은 `TuningData.cpp` 의 표(`TuningGroups`) 하나가 정하고, 로더·`FormatTuning`·디버그 패널이 모두 이 표를 쓴다. 필드를 더하면 `Tuning` 필드와 표 한 줄을 더한다(표가 구조체의 float·int 필드를 모두 덮는지는 `static_assert` 가 크기로 본다). 나누는 수로 쓰이거나 0 이 다른 상태를 뜻하는 필드(문·스크롤 틱, 다시 시작 틱, 최대 체력, 샷 수)와 몸통·피격 상자 크기는 최솟값을 1 로 둔다
  - `ParseTuning` 은 표와 정확히 맞아야 읽는다: 묶음·필드가 모두 한 번씩 있어야 하고, 모르는 이름·두 번 나온 이름, 종류가 다른 값(Int 필드는 정수 리터럴만, Float 는 숫자, Bool 은 `true`·`false`), 최솟값 미만은 `dash.dashTicks: 정수가 아니다` 처럼 자리를 붙여 실패하고 돌던 값을 그대로 둔다
  - `FormatTuning` 은 표 순서로 두 칸 들여쓰기, 필드 한 줄씩, LF 줄바꿈으로 적는다. Float 는 다시 읽어 같은 float 가 되는 가장 짧은 `%g` 표기에 소수점·지수가 없으면 `.0` 을 붙인다
  - `LoadTuning(데이터 폴더)` 는 폴더의 `tuning.json` 을 읽어 성공하면 전역 저장소와 마지막으로 읽은 파일 값(`LoadedTuning()`)을 함께 바꾼다. 실행 파일은 방보다 먼저(방을 읽을 때 플레이어를 튜닝 크기로 세운다) `framework::ReadAssetFolder` 로, 캡처 도구는 시작할 때, 테스트는 `RunLoomZeroTests` 맨 앞에서 읽고, 캡처·테스트는 못 읽으면 멈춘다
  - 테스트는 이 값으로 기대(점프 높이, 대시 거리, 밀림 거리 등)를 계산하고, 값을 바꾸는 시험은 끝나면 파일 값으로 되돌리는 보호 객체(`TuningGuard` 등)를 쓴다

## 기믹

기믹(`Gimmick`, `Entities.h`)은 방에 놓인 장치(움직이는 발판, 부서지는 벽 등)의 공통 값 구조체다. 종류마다 구조체를 두지 않고, 종류는 스크립트 이름으로 가르며 움직임·충돌 모양·그리기 상태는 그 스크립트가 호스트 동사로 정한다. 종류 표(스크립트 이름, 띄울 때의 충돌 모양, 그림 `GimmickArt`, 경로 끝을 받는지)는 `Room.cpp` 의 `kGimmickKinds` 이고 `MovingPlatform`(움직이는 발판)·`CrumblePlatform`(무너지는 발판)·`BreakableWall`(부서지는 벽·블록) 셋이다. 발판 둘은 원웨이, 벽은 Solid 로 띄운다.

정지한 원웨이 발판은 타일(`=`, `OneWay`)로 두고, 기믹 원웨이는 움직이거나 상태가 바뀌는 발판에만 쓴다. 타일은 잡몹·낭떠러지 판정·바닥 질의가 모두 보지만 원웨이 기믹은 플레이어만 보기 때문이다. 고체 칸이 바뀌는 장치(부서지는 벽)는 Solid 기믹으로 둔다. 방 칸은 빈칸으로 두고 기믹이 칸 덮어쓰기로 고체를 얹으므로 모든 지형 판정이 보고, 다시 시작·방 재입장 때 기믹 수명대로 되돌아온다.

- 값: 스크립트 인스턴스, 사각형 가운데·크기(월드 픽셀), 속도(px/s), 충돌 모양, 처음 자리·경로 끝 가운데, 방 데이터의 기믹 번호, 스크립트 이름, 진행 중인 이동(`WaitMoveTo` 의 목표와 빠르기), 이번 틱 이동량(`dx`·`dy`), 그림, 보임 여부, 그리기 상태(`GimmickLook`: `Still`·`Shake`)와 그 상태로 바꾼 뒤 지난 물리 단계 수다. 띄울 때는 종류 표의 모양·그림으로 보이고 흔들리지 않는다
- 수명: 방 전체가 단위다. 방에 들어올 때(시작, 워프·다시 읽기, 문 전환 스크롤 시작) 그 방의 기믹을 방 데이터 순서로 모두 처음 자리에 띄우고(`SpawnGimmicks`, 테이블 번호가 방 데이터 순서와 같다), 방을 떠날 때 모두 지운다(`DespawnGimmicks`). 화면 밖이어도 지우지 않는다. 쓰러졌다 다시 시작하면 지웠다가 처음 자리에 새로 띄운다. 스크립트를 다시 읽을 때도 잡몹처럼 새로 띄운다. 스크립트 모듈이 없거나 띄우지 못하면 스크립트 없이 처음 자리에 멈춘 채 둔다
- 이동: 몸통 물리 단계 맨 앞에서 테이블 순서로 옮긴다. 진행 중인 이동이 있으면 목표 쪽으로 빠르기만큼 가고, 남은 거리가 한 틱 이동 이하이면 목표에 딱 놓고 속도를 0 으로 둔 뒤 이동을 끝낸다(넘어가지 않는다). 없으면 속도대로 간다. 지형과 부딪히지 않는다. 문 전환·히트스톱 동안은 멈춘다
- 판정: `OneWay` 는 사각형 윗면이 원웨이 발판이고 플레이어만 밟는다(위 "물리"). `Solid` 는 덮은 칸을 칸 덮어쓰기로 꽉 찬 칸으로 바꿔(위 "물리") 플레이어·잡몹·적 탄·시야를 모두 막는다. 플레이어 샷과 켜진 베기 상자는 Solid 기믹 사각형에 닿으면 기믹 스크립트에 `Struck(kind)` 이벤트를 보낸다(아래 "샷과 잡몹 체력"·"베기"). `None` 은 아무것과도 부딪지 않는다. 판정은 충돌 모양만 보고 보임 여부와 그리기 상태는 보지 않는다
- Solid 규칙: 칸 격자에 맞고(사각형 왼쪽 위·크기가 칸 단위) 멈춘(속도 0, 진행 중인 이동 없음) 기믹만 Solid 가 될 수 있고, Solid 인 기믹은 움직일 수 없다. 어기는 동사(`SetShape(GimmickShape.Solid)`, 0 이 아닌 `SetVelocity`, 처음 자리가 아닐 때의 `WarpHome`, 움직이는 `WaitMoveTo`)는 아무것도 하지 않고 런타임 오류다. 방 데이터의 Solid 종류는 덮는 칸이 모두 빈칸이어야 한다(아래 "방 데이터")
- 그리기: 보이는 기믹을 충돌 모양과 상관없이 칸 패스 위에 그린다. 그림 조각(왼쪽 끝·가운데·오른쪽 끝)을 정수 픽셀 자리에 칸 수만큼 잇고 타일과 같은 재질로 그린다. 움직이는 발판은 타일셋의 원웨이 발판 타일, 무너지는 발판은 아틀라스의 금 간 판자다. 부서지는 벽은 칸마다 아틀라스의 금 간 돌 블록 한 장을 깔고(방 칸이 빈칸이라 뒤에 뒷벽이 그려진다), 숨기면 그리지 않는다. 그리기 상태가 `Shake` 면 그 상태로 바꾼 뒤 지난 틱 수로 몇 틱마다 1픽셀씩 좌우로 번갈아 옮겨 그린다(결정적이고 판정과 상관없다). 스크롤 중에는 옛 방 기믹의 마지막 모습을 옛 방 화면 자리에 함께 그린다. 그림을 불러오지 못하면 윗면 띠 도형(무너지는 발판은 다른 색, 부서지는 벽은 칸마다 금을 그은 사각형)으로 그린다. 판정 테두리 덧그림에서는 충돌 모양이 있는 기믹 사각형을 분홍으로 그린다

## 샷과 잡몹 체력

- 피해 단위: 일반 샷 피해(`shotDamage`)가 단위다. 차지샷(`chargedShotDamage`), 베기(플레이어 스크립트의 베기 피해 상수) 피해와 잡몹·보스 체력(스크립트 `HP`)은 그 배수로 정한다. 땅 3타 한 번은 1·2타를 합친 것보다 크다. 플레이어 체력과 적이 플레이어에게 주는 피해, 브레이크 게이지는 이 단위와 따로다
- 샷(`Shot`)은 스크립트 없는 호스트 오브젝트다. `Fire` 가 버스터 끝(`BusterX`: 바라보는 쪽 몸통 끝에서 `busterReach` 앞, `BusterY`: 발에서 `busterHeight` 위. 사격 자세에서 앞으로 뻗은 팔 끝)에 샷 원의 뒤끝을 붙여 내고, `shotSpeed` 로 간다
- 버스터 틈: 몸통 끝과 버스터 끝 사이(`busterReach`)는 몸 앞으로 뻗은 팔이라서, 낸 틱의 샷 단계가 옮기기 전에 그 틈을 지나며 잰다(`World::CrossBusterGap`, `Shot::reach`). 샷 원을 몸통 끝에 뒤끝을 붙인 자리부터 낸 자리까지 반지름 이하 간격으로 밀며 아래 Solid 기믹·잡몹 판정을 그대로 하므로, 피격 판정이 틈에만 걸친(몸통에 겹친) 잡몹·보스와 붙어 선 부서지는 벽도 그 틱에 맞는다. 지형은 틈 안에서도 지나가므로 벽에 붙어 서서 벽 너머의 잡몹을 쏠 수 있다. 틈을 다 지나면 그 틱 이동을 이어 한다
- 일반 샷은 화면에 `maxShots` 발까지다. 차지샷은 모은 것을 잃지 않게 이 제한을 받지 않고, 크기와 피해가 따로 있다(`chargedShot*`).
- 발사 간격: 플레이어 샷(일반·차지샷)은 앞 샷이 나간 틱부터 `shotFireInterval` 틱이 지나야 나간다(`Player::fireCooldownTicks`, 효과 틱이 줄이고 히트스톱 중에는 멈춘다). 간격 안에 부른 `Fire` 는 샷을 내지 않고 한 발만 기억했다가(`Player::queuedShot`, 일반 샷을 기억한 뒤 차지샷이 오면 차지샷으로 바꾼다) 간격이 끝나는 틱 맨 앞에서 낸다(위 "한 틱의 순서"). 그래서 간격 안에 뗀 차지샷도 간격 끝에 나간다. 그 틱에 베는 중이거나 맞고 밀려나는 중이거나 쓰러져 있으면 기억한 샷을 버린다. 기억한 일반 샷이 `maxShots` 에 막히면 버리고 간격도 채우지 않는다. 문으로 방을 옮기거나 쓰러지거나 스크립트를 다시 읽으면 기억을 지운다(쓰러지면 간격도 지운다)
- 그래서 일반 샷 연타의 초당 피해는 대상과 상관없이 `shotDamage` ÷ `shotFireInterval` 을 넘지 못한다. 이 상한은 세이버 땅 3연타의 초당 피해(베기 피해 합 ÷ 세 베기 태그 길이와 세이버 히트스톱의 합)보다 낮아야 한다(테스트 `buster_below_saber` 가 데이터로 잰다)
- 판정은 반지름이 `shotRadius`(차지샷은 `chargedShotRadius`)인 원이다. 지형(고체·경사·문·원웨이)을 모두 지나가고 화면(카메라 가로·세로) 밖으로 나가야 사라지므로, 벽 너머의 잡몹도 맞는다. 남은 샷은 잡몹 테이블 순서로 처음 겹친(원과 잡몹의 맞는 부위 `World::MobHurtRegion`, 장갑이 아니면 피격 판정 `MobHurtBox`) 잡몹 하나를 맞히고 사라진다. 잡몹의 막기가 막는 샷(아래 막기 규칙)은 피해 없이 가로 속도를 뒤집고 같은 크기의 위쪽 속도(`vy`)를 얻어 뒤쪽 위로 튕겨 나가며(`Shot::deflected`), 튕긴 샷은 잡몹을 더 맞히지 않고 화면 밖에서 사라진다. 맞히거나 튕기면 샷 가운데를 맞은 피격 판정 안으로 당긴 닿은 자리에 그 종류(일반 샷·차지샷·튕김, Volt 속성 차지샷은 `ChargedVolt`)의 불꽃을 `hitSparkTicks` 틱 동안 남기고, 불꽃은 샷이 날아가던 쪽을 본다(그리기 전용)
- 샷은 지형은 지나가지만 Solid 기믹(부서지는 벽)에는 막힌다. 잡몹보다 먼저 기믹 테이블 순서로 원이 처음 겹친 Solid 기믹 사각형 하나에 닿으면 사라지고, 그 기믹 스크립트에 `Struck(StrikeKind.Shot)`(차지샷은 `ChargedShot`)을 보낸다. 일반 샷은 튕김 불꽃과 튕김 소리로 막힌 것을 보이고, 차지샷은 차지샷 불꽃(Volt 속성이면 `ChargedVolt`)과 명중 소리를 낸다(히트스톱은 걸지 않는다). 튕겨 나간 샷은 기믹에도 닿지 않는다. 부서지는지는 기믹 스크립트가 정한다(아래 "스크립트")
- 막기(`Mob::guarded`, `SetGuard`)는 막는 쪽(`Mob::guardSide`, 호스트 enum `GuardSide`, `SetGuardSide`)에 따라 듣는 것이 다르다(`World::GuardBlocksShot`·`GuardBlocksSlash`)
  - `All`(기본): 어느 쪽에서 온 플레이어 샷이든 막는다. 베기(`PlayerAttack`)는 막지 않고 보통대로 맞는다
  - `Front`: 앞쪽만 막는다. 샷은 가로 속도가 잡몹이 바라보는 쪽과 반대일 때(얼굴로 날아올 때), 베기는 플레이어 몸통 가운데가 잡몹 몸통 가운데보다 바라보는 쪽에 있을 때 막는다. 가로 속도가 0 이거나 두 가운데의 가로 자리가 같으면 앞이 아니라서 막지 않는다. 막는 베기는 피해·히트스톱이 없다
  - 막기 밀림: `Front` 막기가 샷을 튕기면 비행하지 않는 그 잡몹을 샷이 날아가던 쪽으로 민다(`Mob::pushTicks`·`pushVx`). 다음 물리 틱부터 일반 샷은 `guardPushTicks`, 차지샷은 `chargedGuardPushTicks` 틱 동안 걷기 대신 `guardPushSpeed` 로 밀린다. 벽에 막히면 그 자리에 서고(`MoveBody`), 땅에 선 채 미는 쪽 몸통 끝 앞이 낭떠러지면(`World::LedgeAt`) 더 밀리지 않는다. 밀리는 동안에도 막기는 그대로라 앞에서 온 샷을 다시 튕기고 밀림을 처음부터 다시 센다. 막힌 베기와 `All` 막기, 장갑 튕김은 밀지 않는다
  - 막을 때마다 그 잡몹 스크립트에 `Guarded(kind)`(호스트 enum `StrikeKind`: 샷은 `Shot`·`ChargedShot`, 베기는 `Slash`)를 보내고 `guardFlashTicks` 동안 막기 반짝임(`Mob::guardFlashTicks`, 위 "아트" `guardflash`)을 켠다. 튕김 불꽃과 `Deflect` 소리를 내고, 불꽃은 `Front` 면 방패 면(바라보는 쪽 피격 판정 끝, 베기는 상자와 겹친 높이 가운데), `All` 이면 샷이 닿은 자리에 둔다. 막힌 베기는 그 잡몹을 맞은 잡몹과 같이 적으므로(`Swing::hitMobs`) 한 베기에 한 번만 막히고 이벤트도 한 번 간다. 막기에 반응하는 일(방패가 부서지는 것 등)은 잡몹 스크립트가 정한다(아래 "스크립트" `ShieldGuard`)
- 장갑(`Mob::armored`, `SetArmor`): 장갑 잡몹은 시트 피격 상자가 켜진 프레임에만 그 상자로 맞고, 꺼진 프레임에는 맞는 부위가 없다(`World::MobHurtRegion`). 맞는 부위와 겹치지 않은 채 몸통에 닿은 플레이어 샷은 피해 없이 막기처럼 뒤쪽 위로 튕겨 나가고 닿은 자리에 튕김 불꽃과 `Deflect` 소리를 낸다(`Guarded` 는 보내지 않는다). 맞는 부위와 몸통에 함께 닿으면 맞는 부위가 먼저다. 베기는 맞는 부위와 겹칠 때만 맞고, 아니면 피해·불꽃·소리 없이 지나간다. 접촉 피해는 장갑과 상관없이 몸통과 공격 상자로 잰다
- 맞은 잡몹은 체력이 피해만큼 줄고 `hitFlashTicks` 동안 번쩍인다. 피격 무적은 없다(보스도 같다). 그래서 다른 공격이나 새 베기는 번쩍이는 동안에도 맞는다. 맞고 살아남은 잡몹에는 플레이어 공격이면 그 스크립트에 `Hit(kind)`(호스트 enum `StrikeKind`: 샷은 `Shot`·`ChargedShot`, 베기는 `Slash`)를 보낸다. 무적 연습 설정으로 체력이 그대로여도 보내고, 디버그 피해와 쓰러뜨린 피해는 보내지 않는다. 맞은 공격에 반응하는 일(약점 등)은 잡몹 스크립트가 정한다(아래 "스크립트" `VoltHunter`). 체력이 0 이하가 되면 가운데에 폭발(그리기 전용, `explosionTicks` 틱)을 남기고 지운다. 체력은 잡몹 스크립트가 `SetHp` 로 정한다
- 벽 미끄럼 중에는 벽 반대쪽을 보므로 샷이 벽 반대쪽으로 나간다
- 샷이 나가면 `Fire` 가 그 틱을 플레이어의 머즐 플래시 틱(`Player::muzzleTick`, 차지샷이면 `muzzleCharged`, 샷에 실린 속성은 `muzzleElement`)으로 적고, 샷은 낸 자리 x(`Shot::startX`, 버스터 끝에 뒤끝을 붙인 가운데)를 지닌다. 둘 다 그리기용이다. 렌더러는 머즐 플래시를 그 틱부터 지난 틱 수로 그려, 효과 틱보다 먼저 쏘아도 정한 틱 수만큼 보인다
- 샷 그림 뒤끝에는 꼬리(일반 샷은 꺼져 가는 불씨 줄, 차지샷은 그림의 꼬리에서 이어지는 가는 청록 줄기, Volt 속성 차지샷은 지그재그 노란 번개)를 한 텍셀 겹쳐 붙인다. 꼬리는 낸 자리에서 간 거리만큼만 샷 쪽 끝부터 보여 버스터 뒤로 늘어나지 않고, 튕겨 나간 샷은 꼬리 없이 그린다.
- 문으로 방을 옮기거나 `Reset`·다시 시작을 하면 샷과 폭발·맞힌 자리 불꽃·움직임 먼지를 지운다

## 속성 칩

- 속성(`Element`, 호스트 enum 도 같은 이름): `None`(칩 없음)·`Volt`. 해금은 속성마다 비트 하나(`1 << 값`)인 월드 상태이고, 끼운 칩은 하나다(기본 `None`). 공개 API 는 `ChipUnlocked(element)`(`None` 은 늘 거짓), `EquippedChip()`, `EquipChip(element)`(`None` 은 늘 받고 그 밖에는 해금한 칩만 받으며 받았는지 돌려준다)다. 개발 API `SetChipUnlocked` 는 아래 "연습 방과 디버그 API"
- 해금: 보상 칩(`Mob::rewardChip`, 잡몹 스크립트 `SetRewardChip`)이 있는 잡몹이 쓰러지면(`World::KillMob`) 그 칩을 해금하고 바로 끼운다. 디버그로 띄운 잡몹(`Mob::debug`)은 주지 않는다. 장비 메뉴가 생기기 전까지는 얻은 칩을 바로 끼우는 것이 유일한 장착 경로다. 지금 보상 칩은 보스 1 `VoltHunter` 의 `Volt` 하나다(아래 "스크립트")
- 수명: 해금과 끼운 칩은 보스 처치 기록과 같다. `Reset` 이 지우고, 다시 시작·문 전환·워프는 그대로 둔다
- 샷 속성: 차지샷은 나가는 틱에 끼운 칩을 싣는다(`Shot::element`, `FireNow`). 발사 간격 안에 떼어 기억한 차지샷도 뗀 틱이 아니라 실제로 나가는 틱의 칩이다. 일반 샷은 늘 `None` 이다. 지금은 그림과 불꽃만 속성을 보고, 피해·히트스톱·흔들림·막기·튕김 규칙은 속성과 상관없다
- 그림: 렌더러가 샷의 속성으로 차지샷 그림·꼬리를, `Player::muzzleElement` 로 차지 머즐 플래시와 그 점광원 색을, 맞힌 자리 불꽃 종류(`HitSparkKind::ChargedVolt`, 잡몹과 Solid 기믹에 맞은 차지샷)로 명중 불꽃을 고른다. 끼운 칩이 `Volt` 면 다 모은 충전 불꽃도 바꾼다. Volt 그림 묶음(`VoltChargedShot`·`VoltChargedTrail`·`VoltChargedMuzzle`·`VoltChargedHit`·`VoltChargeSpark`)은 기본 차지샷 그림과 크기·가운데 줄이 같고, 청록 없이 흰 심지·옅은 노랑(팔레트 `YellowLight`)·황동과 꺾인 번개로 그린다. 튕김 불꽃은 속성과 상관없다
- HUD 아이콘: 칩을 끼우고 있으면 플레이어 세로 체력 게이지 바로 아래 가운데에 그 칩의 아이콘(`VoltChip`, 어두운 칩 판·외곽선·남색 테에 노란 번개)을 `kUiScale` 배로 그리고(`SpriteSheet::DrawScaled`, 아틀라스가 없으면 그리지 않는다) 게이지처럼 반투명 받침을 깐다. UI 레이어는 발광 텍셀을 쓰지 않으므로 아이콘의 알파는 0·255 만 쓰고 `SPRITE_GLOW` 에 넣지 않는다

## 적 탄

- 적 탄(`EnemyShot`)은 스크립트 없는 호스트 오브젝트다. 잡몹 스크립트가 `Shoot(velocity, damage, kind)` 를 부르면 그 잡몹 몸통 가운데에서 `velocity`(px/s)로 곧게 나가고(`ShootLow` 는 탄 원 아래끝이 몸통 아래끝 바로 위에 오는 높이에서 내어, 서 있는 잡몹이 쏘면 바닥을 스치며 날아가고 바닥 칸에 닿아 사라지지 않는다), 쏜 순서로 `World::EnemyShots()` 에 쌓인다. 반지름은 종류와 상관없이 `enemyShotRadius` 로, 그린 탄의 밝은 심지 크기다(바깥 고리·가시와 빛은 판정 밖). 피해는 쏠 때 정한다(음수는 0)
- 종류(`ShotKind`, 호스트 enum 도 같은 이름)는 `Normal` 과 `Hard` 다. 없는 값은 `Normal` 이다. 종류는 그림만 가르고(아래 `ShotLook` 안의 변형) 이동·지형·플레이어 피격은 같다
- 그림(`ShotLook`, 호스트 enum 도 같은 이름)은 쏜 잡몹의 `Mob::shotLook`(스크립트 `SetShotLook`, 기본 `Plain`)을 탄이 받아 정하고(`EnemyShot::look`) 판정에는 쓰지 않는다. `Plain` 은 `Normal` 이 분홍 둥근 탄, `Hard` 가 보라색 네 갈래 가시 별이고, `Volt` 는 `Normal` 이 전기 구슬, `Hard` 가 낮은 전기 불꽃이다
- 탄은 이동한 뒤 화면(카메라 가로·세로) 밖이거나 고체 칸(가시 포함, 경사 칸은 경사면 아래, Solid 기믹이 덮어쓴 칸 포함)과 겹치면 사라진다. 원웨이는 지나간다. 플레이어 샷의 화면 밖 판정(`OutOfView`)을 그대로 쓴다
- 플레이어와 겹치는 판정은 `CheckPlayerHits` 가 한다(아래 "플레이어 체력과 피격"). 문 전환 중에는 스크립트·물리·탄 이동·피격 판정이 모두 멈춘다
- 문으로 방을 옮길 때(스크롤 시작)·`Reset`·다시 시작을 하면 적 탄을 지운다
- 베기는 적 탄을 지우거나 튕기지 않는다. 종류와 상관없이 켜진 베기 상자에 겹쳐도 그대로 날아가 플레이어를 맞힐 수 있다

## 베기

- 플레이어는 근접 베기를 한다. 땅에서는 3연타(`slash1` → 1타 중에 다시 누르면 `slash2` → 2타 중에 다시 누르면 `slash3`), 공중에서는 1타(`airslash`)다. 땅에서 대시 중에 누르면 대시를 이어 달리며 베는 대시 베기(`dashslash`), 벽 미끄럼 중에 누르면 벽에 붙은 채 벽 반대쪽을 베는 벽 베기(`wallslash`)다
- 세이버는 모으지 않는다. 베기는 누른 틱에 나가고, 베기 키를 오래 눌렀다 떼도 아무 일이 없다(충전은 버스터만)
- 베기는 호스트 대기 `WaitAttack(tag, damage)` 로 시작한다. 태그를 스크립트 덮어쓰기(`AnimOverride::Once`)로 한 번 틀고 그 태그가 끝날 때까지 멈춘다. 호스트는 지금 베기(`Swing`: 태그, 피해, 움직임 `SwingMove`, 이미 맞힌 잡몹, 이미 친 기믹)를 적어 둔다. 피해는 베기마다 하나인 스크립트 상수(`SLASH1_DAMAGE` 등)다
- 판정 상자는 플레이어 시트의 `attack` 슬라이스이고, 베기 태그 프레임 가운데 셀 이벤트 `attack` 이 있는 프레임에서만 켜진다. 규약은 잡몹 시트의 `attack` 슬라이스·이벤트와 같다(위 "캐릭터 애니메이션"). 상자는 피벗 기준이고 바라보는 쪽에 따라 뒤집는다
- 켜진 상자와 맞는 부위(`MobHurtRegion`, 장갑이 아니면 피격 판정 `MobHurtBox`)가 겹친 잡몹은 한 베기에 한 번씩 맞는다(`Swing::hitMobs`, 인스턴스 번호로 기록). 판정은 이번 틱 효과 틱과 샷 뒤에 하고(`World::PlayerAttack`), 상자들(베기 상자, 잡몹 시트 피격 상자)은 지난 틱 끝에 그려진 프레임으로 재고 자리는 이번 틱 물리 뒤 몸통 기준이다. 맞힐 때마다 상자와 피격 판정이 겹친 사각형 가운데에 플레이어가 보는 쪽을 보는 세이버 불꽃을 남긴다(위 "샷과 잡몹 체력"과 같은 수명). 잡몹의 `Front` 막기가 막는 베기는 맞히지 않는다(위 "샷과 잡몹 체력" 막기 규칙)
- 피해가 있는 베기의 켜진 상자가 Solid 기믹(부서지는 벽) 사각형과 겹치면 잡몹보다 먼저 기믹 테이블 순서로 그 기믹 스크립트에 `Struck(StrikeKind.Slash)` 를 보낸다. 한 베기에 기믹마다 한 번이고(`Swing::hitGimmicks`, 인스턴스 번호로 기록), 겹친 자리 가운데에 세이버 불꽃과 세이버 명중 소리를 낸다(히트스톱은 걸지 않는다). 베기 상자는 기믹에 막히지 않아 벽 너머 잡몹도 맞는다
- 땅 콤보 마지막 타(`slash3`, `kComboFinishTag`)는 맞고 살아남은 잡몹의 브레이크 게이지를 `poiseComboFinish` 만큼 깎는다(아래 "보스" 브레이크). 1·2타, 공중·대시·벽 베기는 깎지 않는다
- 베는 동안의 움직임(`SwingMove`)은 태그와 상관없이 `WaitAttack` 을 부른 틱의 플레이어 상태로 호스트가 정한다. 바라보는 쪽은 어느 움직임이든 베는 동안 고정이다. 다만 땅에 서서 시작하는 베기(`Stand`, 벽 미끄럼이 아닐 때)는 `WaitAttack` 을 부른 틱에 좌우 입력이 있으면 그쪽으로 돌아선 뒤 벤다. 그래서 땅 콤보는 타 사이에 방향을 바꿀 수 있다
  - `Dash`: 땅에서 대시 중이었다. 대시를 끊지 않아 남은 대시 틱 동안 `dashSpeed` 로 달리며 베고, 대시가 먼저 끝나면 서서 마저 벤다
  - `Stand`: 대시 없이 땅에 있었거나 벽 미끄럼 중이었다. 좌우 속도가 0 이다. 벽 베기는 벽 미끄럼을 켠 채라 벽에 붙어 `wallSlideSpeed` 이하로 미끄러진다
  - `Free`: 공중이었다. 좌우로 입력대로 움직인다
- 스크립트가 끊는 때: 땅에서 시작한 베기는 땅을 벗어나면, 공중에서 시작한 베기와 벽 베기는 땅에 닿으면 끊긴다(아래 "스크립트")
- 맞거나 쓰러지거나 스크립트를 다시 읽으면 베기를 버린다(베는 동안은 문 전환이 시작되지 않는다). 대기가 끊기면(`go`·이벤트 다시 시작) 덮어쓰기를 풀어 베기도 끝난다
- 시트를 읽지 않았거나 플레이어가 아닌 대상이 부르면 `WaitAttack` 은 아무것도 하지 않고 바로 끝난다. 시트에 없는 태그는 런타임 오류다

## 저스트 대시

- 차별점이다. 기능 토글 `justDash`(`Tuning`, `tuning.json` 의 `features` 묶음)가 켜져 있을 때만 돈다. 끄면 대시는 보통대로 맞는다
- 회피 창(`Player::dodgeTicks`): 호스트 동사 `Dash` 가 간격(`dodgeCooldownTicks`)이 0 일 때만 `justDashWindowTicks` 로 연다. 창은 피격 판정마다 하나씩 줄어 `Dash` 를 부른 틱의 판정부터 `justDashWindowTicks` 번이다(히트스톱·문 전환 틱은 판정이 없어 세지 않는다). 대시가 끝나면(다 달림·벽에 막힘·대시 점프·맞음·문 전환) 물리 단계 끝에서, 베기를 시작하면(대시 베기 포함) `WaitAttack` 이 닫는다
- 간격(`dodgeCooldownTicks`): 물리 단계가 대시하는 동안은 `justDashCooldownTicks` 로 채우고, 대시도 성공 무적도 아닐 때 하나씩 줄인다. 그래서 창은 앞 대시가 끝난 뒤 그만큼의 틱이 지나야 다시 열리고, 대시 중에 다시 부른 `Dash` 는 창을 열지 않는다. 대시 점프로 대시를 일찍 끊어도 성공 무적이 끝난 뒤 적어도 간격만큼은 창이 없어 무적을 이어 붙이지 못한다
- 창이 열린 판정에서는 맞지 않는다. 그 판정에 접촉 피해 잡몹(몸통·켜진 공격 상자)이나 적 탄이 피격 판정에 겹치면 성공한다(`JustDodge`). 창을 닫고 `justDashInvulnTicks` 번의 판정 동안 더 맞지 않으며(`dodgeInvulnTicks`), `Dodge` 소리와 `justDashHitstopTicks` 히트스톱을 걸고 성공 자리에 잔상(`DodgeGhost`, 아래)을 남긴다. 겹친 적 탄은 지우지 않고 지나가게 둔다
- 성공 보상은 무적과 연출(소리·히트스톱·잔상·반짝임)뿐이다. 충전이나 스크립트 이벤트는 주지 않는다
- 창과 성공 무적은 적에게만 듣는다. 가시·구덩이는 그대로 쓰러뜨린다. 피격 무적(`invulnTicks`)과 같은 판정 단계에서 함께 줄어든다
- 연습 설정 `godMode` 에서도 성공 판정과 연출은 그대로 난다(타이밍 연습)
- 그림: 성공 무적 동안 플레이어 위에 민트색 실루엣을 4틱 중 2틱씩 덧그려(피격 무적의 깜박임과 구별된다) 반짝이고, 잔상(`World::Ghost`)은 성공한 틱의 몸통과 플레이어 시트 프레임을 민트색 실루엣으로 `dodgeGhostTicks` 틱 동안 남은 틱 비율로 옅게 그린다. 잔상은 맞힌 자리 불꽃과 같은 수명 규칙(효과 틱이 줄이고 히트스톱 중에는 멈추며, 문 전환·다시 시작에 지운다)을 따르고 캐릭터 뒤에 그린다

## 플레이어 체력과 피격

- 피격 판정(`World::PlayerHurtBox`)은 플레이어 시트의 `hurtbox` 상자가 켜진 프레임에서는 그 상자이고(위 "캐릭터 애니메이션"), 아니면 지형 몸통 안의 더 작은 사각형이다. 몸통 가운데 x 에 `playerHurtWidth` x `playerHurtHeight` 로 두고 아래끝을 발에서 `playerHurtFootGap` 위에 둔다(몸통을 넘으면 몸통 크기로 자른다). 그림의 색 실루엣(외곽선 제외) 몸통 안쪽에 맞춰, 잡몹·적 탄이 그림에 눈에 띄게 겹쳐야 맞는다. 잡몹 몸통·공격 상자·적 탄은 이 사각형으로 재고, 가시와 구덩이는 지형 몸통으로 잰다
- 플레이어 체력은 `playerMaxHp` 로 시작한다. 잡몹은 스크립트가 `SetContactDamage` 로 정한 피해가 0 보다 크면 몸통이나 켜진 공격 상자가 피격 판정에 겹친 플레이어를 같은 피해로 맞힌다. 공격 상자는 지난 틱 끝에 그린 프레임으로 잰다. 잡몹 테이블 순서로 처음 겹친 잡몹 하나에만 맞는다. 브레이크 중인 잡몹과 브레이크가 끝난 뒤 아직 겹쳐 있는 잡몹(`Mob::contactHeld`)은 맞히지 않는다(아래 "보스" 브레이크). 겹친 잡몹이 없으면 쏜 순서로 처음 겹친 적 탄 하나에만 맞고, 맞힌 탄은 사라진다
- 연습 설정의 `godMode` 가 켜져 있으면 접촉·적 탄 피격과 가시 즉사를 모두 건너뛴다(구덩이 낙사는 그대로다)
- 저스트 대시의 회피 창과 성공 무적 동안은 접촉·적 탄 피격을 건너뛴다(위 "저스트 대시")
- 맞으면 체력이 그 피해만큼 줄고 맞은 쪽을 보며 위로 `hurtLiftSpeed` 로 튄다. `hurtTicks` 틱 동안 입력 대신 뒤로 `hurtKnockSpeed` 로 밀리고, 대시·벽점프 밀림·벽 미끄럼·베기는 버린다. 스크립트는 다음 틱에 `Hurt` 이벤트를 받는다
- 맞은 뒤 `invulnTicks` 틱 동안은 다시 맞지 않는다(그동안 적 탄은 플레이어를 지나가고 사라지지 않는다). 겹친 채로 있으면 맞은 틱 뒤 `invulnTicks + 1` 번째 틱에 다시 맞는다
- 맞으면(쓰러지는 피격 포함) 피격 히트스톱과 중간 흔들림(아래 "히트스톱과 화면 흔들림")과 함께 화면에 피격 색수차를 건다. 세기는 `hurtAberrationPx` 에서 `hurtAberrationTicks` 틱 동안 0 까지 줄고(`framework::FxPulse`, 문 전환 중에도 줄며 다시 시작하면 지운다), 그릴 때마다 지금 세기를 캔버스 출력에 넘긴다(`framework::SetAberration`)
- 체력이 0 이하가 되면 쓰러진다. 몸통 가운데에 폭발을 남기고 플레이어 스크립트 인스턴스를 지운다. 쓰러진 틱 뒤 `respawnTicks` 번째 틱에 다시 시작한다
- 가시: 몸통이 가시 칸의 면에 닿으면 즉사한다. 몸통을 위아래로 1픽셀(가로 범위는 그대로)이나 좌우로 1픽셀(세로 범위는 그대로) 넓힌 사각형이 가시 칸과 겹치면 닿은 것이다. 그래서 가시 위에 서거나, 가시 벽을 밀거나, 천장 가시에 머리를 부딪치면 쓰러지고, 모서리만 맞닿은 대각선 접촉은 닿은 것이 아니다. 맞고 무적(`invulnTicks > 0`)인 동안은 가시에 닿아도 쓰러지지 않고, 무적이 끝난 다음 틱에 닿은 채면 쓰러진다. 쓰러지는 흐름은 체력이 다한 것과 같다(체력 0, 몸통 가운데에 폭발, 피격 색수차·히트스톱·흔들림, 같은 다시 시작). 구덩이 판정 바로 뒤에 보고, 문 전환 중이거나 이미 쓰러져 있으면 보지 않는다. 잡몹은 가시에 해를 입지 않는다
- 몸통 전체가 방 아래로 빠지면(몸통 위끝이 방 아래끝 아래) 무적이어도 쓰러진다(효과 틱 바로 뒤). 체력을 0 으로 하고 체력이 다한 것과 같은 흐름으로 다시 시작한다(연습 설정의 무적에서도 쓰러진다). 폭발은 보이는 자리인 몸통 x, 방 아래끝에서 반 칸 위에 남기고, 피격 연출(색수차·히트스톱·흔들림)은 걸지 않는다
- 다시 시작은 끝없다(목숨 수가 없다). 다시 시작 자리(`World::CurrentRespawn`, `RespawnPoint`: 방, 몸통 가운데 x, 발 높이, 바라보는 쪽, 체크포인트 번호)는 문과 체크포인트 가운데 마지막에 지난 쪽이다. `Reset` 은 시작점(오른쪽을 본다)으로, 문 전환이 끝나면 들어온 자리로, 체크포인트를 밟으면 그 체크포인트 자리로 정한다. 그래서 문도 체크포인트 구실을 한다. 체크포인트 번호는 체크포인트가 정한 자리면 그 방 `Room::checkpoints` 의 인덱스이고, 시작점·문·개발 API(`WarpTo`·`WarpToRoom`·`SetRespawnHere`)가 정한 자리면 -1 이다
- 체크포인트 밟기: `Step` 의 일반 진행에서 카메라 뒤, 구덩이·가시 앞에 본다(위 "한 틱의 순서", 문 전환·히트스톱 중과 이번 틱에 전환이 시작됐으면 보지 않는다). 살아 있는 플레이어의 지형 몸통이 지금 방 체크포인트 사각형과 겹치고(맞닿기만 하면 아니다) 그 체크포인트가 이미 다시 시작 자리가 아니면, 다시 시작 자리를 그 자리(사각형 아래 가운데, 그 틱에 바라본 쪽)로 옮기고 그 체크포인트를 켠다. 겹친 체크포인트 가운데 하나라도 이미 다시 시작 자리면 아무것도 하지 않고, 아니면 순서상 첫 것을 쓴다. 문을 지난 뒤 같은 체크포인트를 다시 밟으면 자리를 다시 옮긴다
- 켜진 상태는 방마다 체크포인트마다 들고(`World::CheckpointActive(room, index)`) 다시 시작에도 남으며 `Reset` 만 끈다
- 재도전 횟수(`World::RetryCount`)는 쓰러질 때마다(체력·가시·구덩이) 하나 늘고 `Reset` 이 0 으로 되돌린다. 개발 API `RespawnPlayer` 는 세지 않는다. 랭크용 값이고 HUD 에는 그리지 않는다
- 판정 테두리(`RenderOverlay::hitBoxes`)를 켜면 지금 방의 체크포인트 판정 구역 사각형도 보라로 그린다(개발 구성 전용, `kDevBuild`)
- 다시 시작하면 체력을 채우고 스크립트를 새로 띄우며, 잡몹(디버그로 띄운 것 포함)·샷·적 탄·폭발·맞힌 자리 불꽃·움직임 먼지와 흔들림·히트스톱·모아 둔 키를 지우고, 그 방의 스폰 상태를 처음으로 돌려 범위 안 스폰 지점에서 잡몹을 처음 상태로 새로 띄운다
- 체크포인트 켜진 상태를 빼면 다시 시작에도 남는 방 상태는 보스 처치 기록뿐이다(아래 "보스". 수집품을 더하면 그것도 남긴다). 방 기믹(무너지는 발판, 부서진 벽·블록)은 다시 시작할 때 처음 상태로 되돌린다(위 "기믹" 수명). 스위치를 더하면 그것도 되돌린다

## 히트스톱과 화면 흔들림

- 히트스톱은 월드를 정한 틱 수만큼 멈춘다(위 "한 틱의 순서"). 세이버가 잡몹을 맞히면 `saberHitstopTicks` + 그 베기 피해 ÷ `saberHitstopDamagePerTick`(나머지 버림), 차지샷이 잡몹을 맞히면 `chargedShotHitstopTicks`, 저스트 대시에 성공하면 `justDashHitstopTicks`, 플레이어가 맞거나 가시에 쓰러지면 `hurtHitstopTicks`, 보스가 쓰러지면 `bossDefeatHitstopTicks` 를 건다. 일반 샷, 막기에 튕긴 샷, 막기에 막힌 베기, 브레이크에 빠진 것은 걸지 않는다. 남은 틱보다 길 때만 늘리므로 한 틱에 여럿을 맞혀도 가장 긴 것 하나만 남는다
- 화면 흔들림(`Shake`, `framework::ScreenShake`)은 세기(캔버스 픽셀)와 틱 길이로 세 가지를 쓴다. 약(`shakeLight*`)은 차지샷 명중, 중(`shakeMedium*`)은 플레이어 피격(가시 포함), 강(`shakeHeavy*`)은 보스 처치다. 지금 남은 세기 이상일 때만 처음부터 다시 걸고, 약하면 버린다. 오프셋은 남은 틱만으로 정해진다
- 렌더러는 흔들림 오프셋을 정수 캔버스 픽셀로 반올림해 그리기 카메라에만 더한다(HUD·UI 는 흔들지 않는다). 그래서 방 끝에서 흔들려 방 밖이 드러나도 방 밖 칸 메우기(아래 "카메라와 잡몹 수명")가 채운다

## 소리

- 효과음은 `Sound.h` 의 `Sfx`(한 번 나는 소리)와 `SfxLoop`(상태가 이어지는 동안 되풀이하는 소리)다. 파형은 `Sound.cpp` 레시피가 프레임워크 칩튠 합성(`Framework/Synth.h`)으로 만들고(`SfxSamples`·`LoopSamples`, -1~1, 소리끼리의 크기 비율 포함), 월드는 헤드리스로 어떤 소리가 났는지만 쌓는다
- 월드는 난 효과음을 난 순서로 쌓고(`kMaxPendingSfx` 개까지, 넘치면 버린다) 실행 파일이 틱마다 `ConsumeSfxEvents` 로 가져간다. 틱 사이에 디버그 패널이 낸 소리(Kill All 의 폭발 등)도 다음 틱에 함께 나간다. `Reset` 이 비운다
- 내는 곳과 때는 아래와 같다. 같은 틱에 같은 소리가 여럿 나도 그대로 쌓는다

| 소리 | 내는 곳 | 때 |
|---|---|---|
| `Jump` | 호스트 동사 `Jump`·`WallJump` | 부른 틱(벽점프는 찬 경우만) |
| `Dash` | 호스트 동사 `Dash` | 부른 틱 |
| `Land` | 물리 | 착지 먼지가 생기는 틱(낙하 속도 `landDustSpeed` 이상으로 내려앉음) |
| `Shot`·`ChargedShot` | 샷(`Fire`) | 샷이 나간 틱 |
| `ChargeReady` | 호스트 동사 `SetCharge` | 충전 단계가 `Full` 로 바뀌는 틱 |
| `Slash`·`SlashFinish` | 스크립트 `PlaySfx` | 베기를 시작할 때(아래 "스크립트") |
| `ShotHit`·`SaberHit` | 잡몹 피격 | 맞고 살아남은 틱. 샷이면 `ShotHit`, 베기·디버그 피해면 `SaberHit` |
| `Deflect` | 샷, 베기 | 방패·장갑(`ShieldGuard`·`WallCannon` 등)이나 `BreakableWall` 에 샷·베기가 막힌 틱, 앞쪽 막기(`SetGuard`)에 튕긴 틱 |
| `Dodge` | 플레이어 피격 | 저스트 대시에 성공한 틱(위 "저스트 대시") |
| `Explode`·`BossExplode` | 잡몹 처치 | 쓰러진 틱(그 틱에는 명중 소리가 나지 않는다). 보스면 `BossExplode` |
| `EnemyShot` | 호스트 동사 `Shoot` | 적 탄을 낸 틱 |
| `PlayerHurt`·`PlayerDie` | 플레이어 피격 | 맞고 살아남은 틱은 `PlayerHurt`, 쓰러진 틱(체력·가시·구덩이)은 `PlayerDie` 만 |
| `Door` | 문 전환 | 문이 열리기 시작하는 틱 |
| `PoiseBreak` | 브레이크 게이지 | 게이지가 0 이 되어 잡몹이 브레이크에 빠진 틱(아래 "보스") |

- 루프 효과음(`World::CurrentLoop`)은 플레이어의 버스터 충전 단계(`Player::charge`, `ChargeLevel`)를 따른다. 모으는 중이면 `Charging`(낮은 데서 올라가는 떨림), 다 모았으면 `Charged`(두 높이를 빠르게 번갈아 내는 소리), 없으면 `None` 이다. 쓰러지면 충전이 지워져 멈춘다
- 재생(`Main.cpp`): 창이 생기면 모든 효과음·루프 효과음을 합성해 `framework::AudioPlayer` 의 칸(`Sfx`·`SfxLoop` 값)에 마스터 게인(`kSfxGain`)을 곱해 올린다. 틱마다 쌓인 효과음을 틀고 루프 칸을 `CurrentLoop` 로 맞춘다. 일시정지하거나 앱이 화면에서 내려가면(`onSuspend`) 루프 효과음을 멈추고, 풀면 이어서 튼다. 음소거(M)는 프레임워크 공통 옵션이다

## 보스

- 보스 스폰이 있는 방은 그 보스를 쓰러뜨리기 전까지 문이 잠긴다(`DoorsLocked`). 잠긴 방에서는 문에 붙어 밀어도 전환이 시작되지 않는다
- 보스는 잡몹 테이블에 든 잡몹이다(`Mob::boss`). 스폰 규칙은 잡몹과 같고, 카메라 범위(가로·세로) 밖으로 나가도 지우지 않는다. 체력 게이지가 비율로 재는 최대치는 `SetHp` 가 함께 정한 `maxHp` 다
- 보스가 쓰러지면 몸통 가운데와 네 귀퉁이에 폭발을 남기고, 그 방의 보스를 쓰러뜨린 것으로 적어(`BossDefeated`) 문을 열고 남은 적 탄을 지우며, 긴 히트스톱과 강한 흔들림을 건다. 쓰러뜨린 보스는 방을 다시 드나들거나 다시 시작해도 나오지 않는다. `Reset` 은 처치 기록을 지운다
- 보스 방에서 쓰러지면 그 방 입구(문으로 들어온 자리, 다시 시작 자리)에서 다시 시작하고, 보스는 처음 체력으로 다시 나온다. 보스 방은 보스가 살아 있는 동안 나갈 수 없다
- HUD 오른쪽 위에 지금 방에 살아 있는 보스(`FindBoss`)의 세로 체력 게이지가 뜬다. 칸 수는 렌더러가 정한 수(`kBossHpPips`)이고 남은 체력 ÷ `maxHp` 비율을 올림해 아래부터 채운다(체력이 0 보다 크면 적어도 한 칸). 브레이크 게이지가 있는 보스는 체력 게이지 안쪽(왼쪽) 옆에 같은 높이의 가는 세로 막대를 그린다. 평소에는 남은 게이지 비율(주황), 브레이크 중에는 남은 브레이크 틱 비율(하늘색)을 아래부터 채우고 예고 구간에는 깜빡인다
- 피격 무적이 없다. 땅 3연타의 세 타가 모두 맞고, 다른 공격도 번쩍이는 동안 맞는다
- 보스는 보스 1 `VoltHunter`(`S1Boss` 방)와 중간 보스 1 `WallCannon`(`S1Cannon` 방) 둘이고, 이 절의 규칙(문 잠금·체력 게이지·처치 기록·피격 무적 없음·브레이크·확정 딜 타임)은 둘에 같다. 패턴은 아래 "스크립트"

### 브레이크

- 브레이크 게이지는 잡몹 스크립트가 `SetPoise(max)` 로 단다(`Mob::poiseMax`·`poise`, 게이지를 다 채운다). 최대치가 0 이면 브레이크가 없다. 규칙은 게이지가 있는 잡몹 모두에 같고, 지금은 `VoltHunter`·`WallCannon` 이 단다
- 깎는 것: 땅 콤보 마지막 타(`poiseComboFinish`)가 맞고 살아남은 잡몹을, 스크립트 동사 `DamagePoise(amount)`(약점 공격처럼 스크립트가 정하는 감소, 지금은 `VoltHunter` 의 매달림 약점)가 자기 잡몹을 깎는다(`World::DamagePoise`). 다른 공격은 깎지 않는다. 콤보 마지막 타가 깎는 양은 튜닝 `boss` 묶음, `DamagePoise` 의 양은 스크립트가 정한다
- 게이지가 0 이 되면 `breakTicks` 동안 브레이크에 빠진다(`Mob::breakTicks`). 그 틱에 `PoiseBreak` 소리를 내고 잡몹 스크립트에 `Broken` 을 보낸다. 브레이크 중에는 접촉 피해(몸통·공격 상자)가 꺼지고 게이지가 깎이지 않는다. 받는 피해는 평소와 같다
- 브레이크 틱은 효과 틱이 하나씩 줄이고(히트스톱 중에는 멈춘다) 0 이 되면 게이지를 다 채우고 `Recovered` 를 보낸다. 남은 브레이크 틱이 `breakWarnTicks` 이하인 동안이 예고 구간이다(`World::BreakWarning`)
- 브레이크가 끝난 틱에 플레이어 피격 판정과 접촉 판정이 겹쳐 있으면 겹침이 풀릴 때까지 그 잡몹의 접촉 피해를 꺼 둔다(`Mob::contactHeld`). 피격 단계가 무적 틱과 상관없이 판정마다 겹침을 보고 풀린 판정에서 지우므로, 떨어졌다가 다시 닿으면 맞는다
- 패턴을 멈추거나 휘청이는 것은 스크립트가 `Broken`·`Recovered` 로 정한다(아래 "스크립트" `VoltHunter`·`WallCannon`)
- 그림: 브레이크 중인 잡몹은 푸른 기를 곱해 그리고(`kBrokenTint`), 예고 구간에는 남은 브레이크 틱으로 흰 실루엣과 번갈아 그린다(히트스톱 중에는 멈춘다)

### 확정 딜 타임

- 보스 설계 원칙: 큰 패턴 뒤에는 접촉 피해를 끈 확정 딜 타임(숨 고르기)을 둔다. 지금은 `VoltHunter` 의 돌진 숨 고르기·내려찍기 착지와 `WallCannon` 의 주먹이 바닥에 놓인 동안이다(아래 "스크립트")
- 스크립트 동사 `OpenPunishWindow(ticks)` 가 그 틱부터 `ticks` 틱 동안 창을 연다(`Mob::punishTicks`·`punishLength`). 남은 틱은 효과 틱이 줄이고(히트스톱 중에는 멈춘다) `PunishTicks` 로 읽는다. 창이 열린 동안 그 잡몹의 접촉 피해(몸통·공격 상자)가 꺼지고 저스트 대시 성공도 나지 않는다. 받는 피해와 게이지는 평소와 같다
- 창이 닫힌 틱에 겹쳐 있으면 브레이크처럼 겹침이 풀릴 때까지 접촉 피해를 꺼 둔다(`contactHeld`)
- 브레이크와 겹치면 브레이크가 이어받는다: 브레이크에 빠지면 열린 창을 지우고, 브레이크 중에 부른 `OpenPunishWindow` 는 창을 열지 않는다
- 남은 틱이 `punishWarnTicks` 이하인 동안이 예고 구간이다(`World::PunishWarning`)
- 그림: 창이 열린 잡몹은 색은 빼지 않고 밝기만 낮춰 곱해 그린다(`kPunishTint`). 김 자리에서 숨 고르기 김(`atlas::kSteam`, 원 여럿을 겹친 속이 찬 흰 뭉게 덩이)이 정한 틱마다 여러 덩이씩 김 폭 안에 피어올라 커지며 옅어진다. 덩이는 연 뒤 흐른 틱으로 정해 히트스톱에 함께 멈추고, 예고 구간에는 새 덩이를 피우지 않으며 수명이 예고 구간보다 길지 않아 창이 닫히기 전에 김이 끊긴다. 브레이크의 푸른 기·흰 실루엣 깜빡임과 구별된다
- 김 자리(`World::SteamSourceOf`): 기본은 몸통 윗변 가운데이고 폭은 몸통 폭의 2/3 다. 스크립트 동사 `SetSteamSpot(offset, width)` 로 잡몹마다 정하면 몸통 가운데에서 바라보는 쪽·아래쪽으로 `offset` 만큼 옮긴 곳에서 `width` 폭으로 피어오른다(`Mob::steamSpot`). `WallCannon` 은 바닥에 놓인 주먹 윗변에서 주먹 폭으로 피어올라 플레이어 눈높이에 보인다(아래 "스크립트", 테스트 `midboss_punish`·`volt_punish`)

## 카메라와 잡몹 수명

- 로직 카메라(`CameraRig`, `CameraX`·`CameraY`)는 잡몹 범위·스폰·샷과 적 탄의 화면 밖 판정이 쓰는 정수 픽셀 카메라다. 축마다 목표 점(가로는 몸통 가운데 x + 선행 오프셋, 세로는 몸통 가운데 y)을 화면(`kVirtualWidth` x `kViewHeight`)의 가운데에 두고, 지금 고정 구역이 있으면 그 구역 규칙으로 자른 뒤 방 밖을 비추지 않게 자르고 정수 픽셀로 반올림한다(`CameraY` 는 캔버스 맨 위에 오는 월드 y). 방 크기가 화면과 같은 축은 0 이다. 방이 시야보다 낮으면(`CameraRoomAxis`) 방 아래끝을 화면 아래끝에 맞춰(음수) 위쪽 방 밖이 보이고, 그 자리는 방 밖 칸 메우기(아래)가 채우고 HUD 가 덮는다. 스크롤 중에도 틱마다 반올림한다
- 선행 오프셋(`CameraLead`, 가로 월드 픽셀)은 `Step` 의 일반 진행에서만 몸통 물리 뒤에 한 틱 옮긴다(문 전환·히트스톱 중에는 그대로다)
  - 물리 전에 살아 있고 밀리지 않았으며(`hurtTicks` 0, 그래서 밀림 마지막 틱도 밀림이다) 물리 뒤 가로 속력이 `cameraLeadMinSpeed` 이상이면 그 틱은 `vx` 부호 쪽으로 움직인 것이다. 지금 선행 방향과 반대쪽으로 `cameraLeadTurnTicks` 틱 이어 움직이면 선행 방향을 바꾸고, 같은 쪽이거나 움직이지 않은 틱이 끼면 센 틱을 버린다. 좌우 속도는 입력을 누른 틱부터 달리기 속력이라, 이 틱 수가 없으면 톡 쳐서 뒤돌아 쏘기만 해도 화면이 넘어간다
  - 오프셋은 선행 방향 × `cameraLead` 로 틱마다 `PerTick(cameraLeadSpeed)` 만큼까지 선형으로 다가간다
  - `Reset`·다시 시작은 바라보는 쪽 × `cameraLead` 로 바로 맞추고, 문 전환과 연출 카메라는 건드리지 않는다
- 카메라 고정 구역(`Room::cameraLocks`)
  - 몸통 가운데(선행 오프셋 없이)가 든 구역이 지금 구역이다(`Room::CameraLockAt`, 왼쪽·위 끝은 넣고 오른쪽·아래 끝은 뺀다. 겹치지 않으므로 하나뿐이다)
  - 축마다 구역이 화면 이상이면 화면이 구역 안에 머물게 자르고(구역 끝까지는 따라간다), 화면보다 작으면 구역 가운데를 화면 가운데에 둔다. 그다음 방 안으로 자른다
  - 지금 구역이 바뀌면(들기·나기·옆 구역으로 옮기기) 그 순간 카메라 자리(반올림 전)에서 틱마다 다시 구한 목표까지 `cameraLockBlendTicks` 틱 동안 smoothstep 으로 섞는다. 바뀐 틱이 첫 틱이고 마지막 틱에 목표와 같아진다. 섞는 중에 다시 바뀌면 그 순간 자리에서 다시 섞고, 반올림은 섞은 뒤에 한다
  - `Reset`·다시 시작·문 전환 시작(끝 화면)은 섞지 않고 바로 맞춘다(`CameraRig::Snap`)
  - 로직 화면 테두리(`RenderOverlay::logicFrame`)를 켜면 지금 방의 고정 구역 사각형도 그린다(개발 구성 전용, `kDevBuild`)
- World 조회: `CameraLead`(선행 오프셋), `CameraLockZone`(지금 구역 번호, 없으면 -1), `CameraLockBlending`(섞는 중인지)
- 렌더러는 그리기 카메라(`ViewCamera`)로 그린다. 연출 줌·초점이 없으면 그리기 카메라는 로직 카메라(`CameraX`·`CameraY`)와 같고, 렌더러는 카메라 x·y 를 타일·문·횃불·잡몹·샷·폭발과 점광원에 똑같이 빼서 1:1 로 그린다. 방 영역에 걸치지 않은 타일·횃불은 건너뛴다
- 연출 카메라: 스크립트(`CameraZoom`·`CameraFocus`·`CameraFollow`)와 디버그 패널이 배율과 초점을 틱 단위로 옮긴다(`CameraTween`, smoothstep, 끝나면 정확히 목표 값). 그리기 카메라만 바꾸고 잡몹 범위·샷 화면·스폰은 로직 카메라 그대로다
  - 그리기 카메라 가운데는 로직 카메라 가운데와 초점을 섞는 비율(0 추적 ~ 1 초점)로 섞은 점이고, 보이는 크기는 방 영역을 배율로 나눈 것이다. 배율은 `kMinCameraZoom`..`kMaxCameraZoom` 으로 자른다
  - 축마다 방이 보이는 크기보다 크면 방 밖을 비추지 않게 자르고, 작으면 가로는 방을 가운데 두고 세로는 로직 카메라처럼 방 아래끝을 화면 아래끝에 맞춘다(배율 1 근처에서 로직 카메라와 이어진다). 문 전환 스크롤 중에는 자르지 않는다. 방 밖이 보이면(줌 아웃, 시야보다 낮은 방) 방 밖 칸은 문 전환 틈과 같은 규칙(가장 가까운 방 칸이 고체인지 이어 받는다)으로 메운다
  - 렌더러는 그리기 좌표를 정수 원점 기준으로 두고 배율과 소수 원점을 그리기 변환(`Camera2D`)으로 얹는다. 점광원의 위치와 반지름도 같은 변환으로 캔버스에 옮긴다. 배율 1 이고 원점이 정수면 변환을 걸지 않는다. 실수 배율에서는 텍셀 크기가 고르지 않다(연출 중에만 쓴다)
  - 축소하면 화면에 든 횃불이 점광원 칸(`kMaxPointLights`)보다 많아질 수 있고, 넘친 빛은 버린다
  - `Reset`·다시 시작은 배율 1·추적으로 되돌리고, 문 전환에는 그대로 이어 간다. 연출 중에도 월드는 그대로 돈다(입력·잡몹을 멈추지 않는다)
- 잡몹이 사는 범위는 카메라 화면을 좌우로 `cullMargin`, 위아래로 `cullMarginY` 만큼 넓힌 범위다. 보스가 아닌 잡몹 중 밖으로 나간 것(디버그로 띄운 잡몹은 제외)과 몸통 전체가 방 아래로 빠진(구덩이) 것은 폭발 없이 `ObjectTable::Despawn` 하고, 순회를 마친 뒤 `Compact` 로 칸을 걷어 낸다
- 스폰 지점(칸 가운데)은 같은 범위 밖에 있다가 안으로 들어올 때, 그 지점에서 띄운 잡몹이 살아 있지 않으면 잡몹을 하나 띄운다. 지점이 범위 안에 머무는 동안에는 다시 띄우지 않는다. 쓰러뜨린 잡몹의 지점도 범위를 벗어났다가 다시 들어와야 다시 띄운다. 쓰러뜨린 보스의 지점은 띄우지 않는다. 지점은 잡몹을 인스턴스 번호로 가리킨다(`Compact` 가 인덱스를 바꾼다). 잡몹은 나타날 때 플레이어 쪽을 본다
- 문으로 방을 옮기거나, 방 묶음을 바꾸거나, `Reset` 하면 `DespawnAll` 로 잡몹을 모두 지운다. `Reset` 은 시작 방으로 돌아간다

## 연습 방과 디버그 API

디버그 패널과 테스트가 쓰는 `World` 의 공개 API다. 게임 규칙은 바꾸지 않고 연습 설정이 꺼진 기본값에서는 아무 영향이 없다.

- 구성: `World.h` 의 개발용 덩어리(`MutablePractice`·`DamageLog`·`ClearDamageLog`·`SetIncludeDevRooms`, 워프·잡몹 제어 등)와 `WorldDev.cpp` 는 `#ifdef LOOM_DEV` 라 개발 구성에만 있다([`build.md`](../../../Docs/build.md) 구성). 출시 구성의 `Practice()` 는 `PracticeSettings` 기본값 상수를 돌려줘 시뮬레이션의 연습 분기(`godMode`·`mobsInvincible`)가 상수로 접히고, 피해 기록은 없다(`LogDamage` 는 아무것도 하지 않는다). 표적 호스트 getter(`DummyHp` 등)는 매니페스트가 구성마다 같도록 출시 구성에서도 등록하고 기본값을 돌려준다. 어빌리티는 진행 체계용이라 두 구성 모두에 있다
- 연습 방: 레벨 `Practice` 는 문·시작점·보스가 없고 `Entry` 엔티티(`Room::entryTx`·`entryTy`)와 `Dummy` 스폰이 하나씩 있다. 다른 방의 문이 이어지지 않으며 `WarpToRoom` 으로만 간다. 바닥은 전부 고체이고 가시가 없다. 벽점프 통로, 경사, 원웨이 발판, 횃불이 있다
- 방 이동: `FindRoomIndex(name)` 은 이름의 방 번호(없으면 -1), `WarpToRoom(index)` 는 그 방의 `Entry`(없으면 시작점, 문, 바닥 가운데 차례)에 플레이어를 세우고 방을 새로 띄운다. 연습 설정·어빌리티·피해 기록은 남는다
- 어빌리티(`Ability`): `Buster`·`ChargeShot`·`Dash`·`WallJump`·`Saber`·`SaberCombo`·`AirSlash`·`AirDash`. 기본은 모두 켜짐이고 `HasAbility`·`SetAbility` 로 읽고 쓴다. 꺼진 어빌리티는 `Player.loom` 이 그 입력을 받지 않는 것으로 막는다(호스트 함수 `HasAbility(ability)` 와 호스트 enum `Ability`). 충전은 `Buster` 와 `ChargeShot` 이 모두 켜져야 하고, 공중 베기는 `Saber` 와 `AirSlash`, 2·3타는 `SaberCombo` 가 필요하다. 벽 미끄럼은 `WallJump` 를 따르고, 대시 베기·벽 베기는 `Saber` 와 그 동작(대시, 벽 미끄럼)을 따른다. 공중 대시는 `AirDash` 다
- 연습 설정(`PracticeSettings`, `Practice()`·`MutablePractice()`, 이름으로 읽고 쓰는 길은 아래 "입력과 개발 기능"의 개발 변수): `godMode`, `mobsInvincible`(잡몹이 맞아도 체력이 줄지 않고 피해 기록만 남는다), 표적 설정(`dummyHp`, `dummyContactDamage`, `dummyFire`(`DummyFire`: 없음·직선·조준·부채꼴), `dummyFireIntervalTicks`, `dummyShotSpeed`, `dummyShotDamage`, `dummyShotKind`(`ShotKind`, 그림만 다르다), `dummySpreadCount`, `dummySpreadDeg`). 표적 스크립트 `Dummy.loom` 이 호스트 getter(`DummyHp`·`DummyContactDamage`·`DummyFireMode`·`DummyFireIntervalTicks`·`DummyShotSpeed`·`DummyShotDamage`·`DummyShotKind`·`DummySpreadCount`·`DummySpreadDeg`)로 읽으므로 체력은 나타날 때, 나머지는 다음 주기부터 반영된다. 설정은 `Reset`·다시 시작·스크립트 다시 읽기에도 남는다
- 피해 기록(`DamageLog()`, `DamageRecord`: 틱, 피해, 원인(`DamageSource`), 잡몹 인스턴스): 최근 `kDamageLogTicks` 틱의 잡몹 피해다. `Reset`·`ClearDamageLog` 만 지운다. 연습 설정 `mobsInvincible` 로 피해가 막혀도 기록한다
- 잡몹 제어: `SpawnDebugMob(script, x, feetY)`(스크립트가 있는 스폰 항목만, 실패하면 거짓), `DespawnAllMobs`, `KillAllMobs`(보스 처치 처리 포함), `KillBoss()`(지금 방에 살아 있는 보스 하나를 무적과 상관없이 쓰러뜨린다. 보스 처치 처리 포함, 보스가 없으면 거짓), `SetMobHp(index, hp)`(1 이상으로 맞추고 최대 체력이 모자라면 함께 올린다), `BreakMob(index)`(게이지를 남은 만큼 깎아 브레이크에 빠뜨린다. 게이지가 없거나 이미 브레이크 중이면 아무것도 하지 않는다), `SetPlayerHp(hp)`(1 이상 최대 체력 이하로 맞춘다), `SetRespawnHere()`(지금 자리를 다시 시작 자리로, 체크포인트 번호는 -1), `RespawnPlayer()`(다시 시작 자리에서 다시 시작, 재도전 횟수는 세지 않는다), `SetChipUnlocked(element, on)`(속성 칩 해금을 켜고 끈다. `None` 은 무시하고, 끄는 칩을 끼우고 있었으면 뺀다). 디버그 잡몹은 스폰 지점이 없고 카메라 밖에서도 지우지 않는다

## 호스트 함수

| 이름 | 대상 | 동작 |
|---|---|---|
| `obj.Pos` | 플레이어·잡몹·기믹 | 몸통(기믹은 사각형) 가운데(`vec2`, 월드 픽셀) |
| `obj.Facing` | 플레이어·잡몹 | -1 왼쪽, 1 오른쪽 |
| `IsGrounded()` | 플레이어·잡몹 | 지난 물리 단계에서 바닥에 막혔는지 |
| `Jump()` | 플레이어 | 위쪽 속도를 `jumpSpeed` 로 정한다. 대시 중이면 대시 점프가 된다 |
| `CutJump()` | 플레이어 | 오르는 속도를 `jumpCutSpeed` 이하로 줄인다 |
| `Walk(float speed)` | 잡몹 | 바라보는 쪽으로 걷는 속도(px/s)를 정한다 |
| `Turn()` | 잡몹 | 바라보는 쪽을 뒤집는다 |
| `BlockedAhead()` | 잡몹 | 바라보는 쪽 앞 1픽셀이 고체와 겹치는지 |
| `LedgeAhead()` | 잡몹 | 바라보는 쪽 앞 1픽셀 기둥 아래, 발 높이에서 위아래로 몸통 반 너비 + 1픽셀 안에 디딜 바닥(고체·원웨이 윗면, 경사 빗면)이 없는지. 비행 중이면 거짓 |
| `HoldingDown()` | 플레이어 | 이번 틱에 아래를 누르고 있는지 |
| `DropThrough()` | 플레이어 | 원웨이 발판(기믹 발판 포함) 아래로 내려간다. 서 있지 않거나, 기믹이 아닌 발밑에 고체·경사가 섞이면 아무것도 하지 않고 거짓 |
| `Dash()` | 플레이어 | 이번 틱에 누른 좌우 쪽으로, 누르지 않았으면 바라보는 쪽으로 대시를 시작한다. 저스트 대시 창을 연다(위 "저스트 대시") |
| `AirDash()` | 플레이어 | `Dash` 처럼 시작하는 공중 대시다(`airDashTicks`, 저스트 대시 창 포함). 세로 속도를 0 으로 두고 대시 점프 속도를 켠다(위 "물리"). 공중에서 몇 번 쓸지는 스크립트가 정한다 |
| `IsDashing()` | 플레이어 | 대시 틱이 남았는지 |
| `PushingWall()` | 플레이어 | 좌우 입력 쪽에 벽이 붙어 있으면 그쪽(-1, 1), 아니면 0 |
| `TouchingWall()` | 플레이어 | 몸통 바로 옆에 붙은 벽 쪽(-1, 1, 없으면 0). 누르는 쪽, 오른쪽, 왼쪽 순서로 본다 |
| `SetWallSlide(bool on)` | 플레이어 | 벽 미끄럼(낙하 속도 한도)을 켜고 끈다. 켜면 대시 점프 속도를 버린다 |
| `WallJump()` | 플레이어 | 붙은 벽(`TouchingWall` 과 같은 순서) 반대쪽으로 `wallJumpSpeed` 로 차고 오르며 밀림을 시작한다. 벽이 없으면 거짓 |
| `Fire(bool charged)` | 플레이어 | 일반 샷이나 차지샷을 낸다. 발사 간격 안이면 내지 않고 한 발을 기억해 간격 끝에 내며 거짓, 일반 샷이 `maxShots` 발 있으면 내지 않고 거짓(위 "샷과 잡몹 체력") |
| `SetCharge(int level)` | 플레이어 | 그리기용 충전 단계(호스트 enum `ChargeLevel`: `None` 없음·`Charging` 모으는 중·`Full` 다 모음)를 정한다. 범위 밖 값은 가까운 끝 값이다 |
| `HoldingShot()` | 플레이어 | 이번 틱에 샷 키를 누르고 있는지(버스터 충전) |
| `SetHp(int hp)` | 잡몹 | 체력과 최대 체력(`maxHp`)을 정한다 |
| `obj.Hp`·`obj.MaxHp` | 잡몹 | 지금 체력, 최대 체력(보스 페이즈 조건) |
| `SetSize(float w, float h)` | 잡몹 | 발 가운데를 두고 몸통 크기를 바꾼다 |
| `FacePlayer()` | 잡몹 | 플레이어 쪽을 보게 한다 |
| `Hop(float speed)` | 잡몹 | 서 있으면 위쪽 속도를 `speed`(px/s)로 정해 뛰고 참, 공중이거나 비행 중이면 거짓 |
| `SetFlying(bool on)` | 잡몹 | 비행(위 "물리")을 켜고 끈다. 바뀔 때 세로 속도와 진행 중인 `WaitFlyTo` 이동을 버리고, 켜면 바닥 여부를 끈다 |
| `WaitFlyTo(vec2 pos, float speed)` | 잡몹 | 몸통 가운데를 `pos` 쪽으로 곧게 `speed`(px/s)로 날려 정확히 닿거나 지형에 막혀 이동이 끝날 때까지 멈춘다(위 "물리"). 물리 단계가 끝낸 틱의 다음 스크립트 단계에서 돌아온다. `speed` 가 0 이하이거나 이미 `pos` 면 바로 끝난다. 대기가 끊기면 이동을 버리고 속도를 0 으로 둔다. 비행이 꺼진 잡몹이 부르면 런타임 오류다 |
| `SetGuard(bool on)` | 잡몹 | 막기를 켜고 끈다. 켜 두면 막는 쪽(`SetGuardSide`)에 맞게 플레이어 샷을 피해 없이 튕겨 내고, `Front` 면 앞에서 온 베기도 막는다(위 "샷과 잡몹 체력") |
| `SetGuardSide(GuardSide side)` | 잡몹 | 막기가 막는 쪽(호스트 enum `GuardSide`: `All` 어느 쪽 샷이든·`Front` 앞쪽 샷과 베기)을 정한다. 기본은 `All` 이고 범위 밖 값은 `All` 이다 |
| `SetArmor(bool on)` | 잡몹 | 장갑을 켜고 끈다. 켜 두면 시트 피격 상자가 켜진 프레임에만 맞고, 그 밖에 몸통에 닿은 플레이어 샷은 피해 없이 튕기며 베기는 피해가 없다(위 "샷과 잡몹 체력" 장갑) |
| `SetContactDamage(int damage)` | 잡몹 | 플레이어와 겹치면 주는 피해를 정한다(0 이면 맞히지 않는다) |
| `SetPoise(int max)` | 잡몹 | 브레이크 게이지 최대치를 정하고 게이지를 다 채운다. 0 이하는 0 이고 브레이크가 없다(위 "보스" 브레이크) |
| `OpenPunishWindow(int ticks)` | 잡몹 | 그 틱부터 `ticks` 틱 동안 확정 딜 타임을 연다(접촉 피해를 끄고 숨 고르기를 그린다. 0 이하면 바로 닫는다). 브레이크 중이면 아무것도 하지 않는다(위 "보스" 확정 딜 타임) |
| `obj.PunishTicks` | 잡몹 | 확정 딜 타임의 남은 틱(0 이면 딜 타임이 아니다) |
| `SetSteamSpot(vec2 offset, float width)` | 잡몹 | 확정 딜 타임의 김이 피어오르는 자리를 정한다. `offset` 은 몸통 가운데에서 잰 (바라보는 쪽 거리, 아래쪽 거리) 픽셀이고 `width` 는 덩이를 펼칠 폭이다. 부르지 않으면 몸통 윗변에서 피어오른다(위 "보스" 확정 딜 타임) |
| `DamagePoise(int amount)` | 잡몹 | 브레이크 게이지를 깎는다. 게이지가 없거나 브레이크 중이면 아무것도 하지 않고, 0 이 되면 브레이크에 빠진다(위 "보스" 브레이크) |
| `Shoot(vec2 velocity, int damage, ShotKind kind)` | 잡몹 | 몸통 가운데에서 `velocity`(px/s)로 `kind` 적 탄을 낸다(위 "적 탄"). 값은 호스트 enum `ShotKind` 이고 범위 밖 값은 `Normal` 이다 |
| `ShootLow(vec2 velocity, int damage, ShotKind kind)` | 잡몹 | `Shoot` 과 같되 몸통 아래끝 높이(탄 원 아래끝이 몸통 아래끝 바로 위)에서 낸다. 바닥을 따라가는 탄이다(위 "적 탄") |
| `SetShotLook(ShotLook look)` | 잡몹 | 앞으로 쏘는 적 탄의 그림(호스트 enum `ShotLook`: `Plain`·`Volt`)을 정한다. 기본은 `Plain` 이고 범위 밖 값은 `Plain` 이다(위 "적 탄") |
| `SetRewardChip(Element element)` | 잡몹 | 이 잡몹이 쓰러지면 해금하고 끼우는 속성 칩(호스트 enum `Element`: `None`·`Volt`)을 정한다. 기본과 범위 밖 값은 `None`(보상 없음)이다(위 "속성 칩") |
| `PlayerPos()` | 전역 | 플레이어 몸통 가운데(쓰러져 있으면 쓰러진 자리) |
| `LineOfSight(vec2 from, vec2 to)` | 전역 | 지금 방에서 두 점 사이를 가리는 고체(꽉 찬 칸·경사·문·가시)가 없는지. 원웨이는 가리지 않는다 |
| `WallDistance(int side, float reach)` | 잡몹 | 몸통 가운데에서 `side` 쪽(음수 왼쪽, 아니면 오른쪽)으로 가로로 잰 고체(`LineOfSight` 와 같은 격자)까지의 거리(px). `reach` 안에 없으면 -1, 가운데가 고체 안이면 0 이다. 가운데에서 그쪽으로 `d` 만큼 뻗은 `LineOfSight` 는 `d` 가 이 거리보다 크면 막히고 작으면 막히지 않는다(`World::WallDistance`, 레이 하나). 세로 면은 칸 경계에서 바로 빼서 반올림 없이 잰다 |
| `Now` | 전역 | 스크립트 시계(int). 지난 스크립트 틱 수로 첫 스크립트 틱에 0 이고, 스크립트가 돌지 않는 틱(히트스톱·문 전환)에는 늘지 않는다. `Reset` 이 0 으로 되돌리고 다시 시작·스크립트 리로드에서는 이어 간다(`World::ScriptTicks`). 기한은 마감 틱(`Now + 길이`)으로 적어 update 에서 깎지 않는다 |
| `IsHurt()` | 플레이어 | 맞고 밀려나는 중인지 |
| `PlayAnim(string tag)` | 플레이어·잡몹 | 상태로 고른 태그 대신 tag 를 처음부터 한 번(태그 repeat 가 있으면 그만큼) 튼다. 끝나면 상태로 고른 태그로 돌아간다 |
| `LoopAnim(string tag)` | 플레이어·잡몹 | tag 를 끝없이 돌린다. 같은 태그를 돌리는 중이면 처음으로 돌리지 않는다. `StopAnim` 하거나 다른 태그를 틀 때까지 덮는다 |
| `StopAnim()` | 플레이어·잡몹 | 스크립트가 튼 태그를 풀어 상태로 고른 태그로 돌아간다 |
| `WaitAnim(string tag)` | 플레이어·잡몹 | `PlayAnim(tag)` 하고 그 태그가 끝나거나 다른 태그로 바뀔 때까지 멈춘다. 대기가 끊기면(`go`·`watch`·이벤트 다시 시작·Despawn) 덮어쓰기를 푼다 |
| `WaitAttack(string tag, int damage)` | 플레이어 | 베기. 위 "베기" |
| `HasAbility(Ability ability)` | 전역 | 그 어빌리티가 켜져 있는지. 값은 호스트 enum `Ability` |
| `CameraZoom(float zoom, int ticks)` | 전역 | 연출 카메라 배율(1 보다 크면 확대)을 `ticks` 틱 동안 옮긴다. `ticks` 는 초 리터럴(`0.5s`)을 그대로 넘기고 0 이면 바로 바꾼다 |
| `CameraFocus(vec2 pos, int ticks)` | 전역 | 연출 카메라 가운데를 월드 점 `pos` 로 `ticks` 틱 동안 옮긴다 |
| `CameraFollow(int ticks)` | 전역 | 연출 카메라 가운데를 `ticks` 틱 동안 플레이어 추적(로직 카메라 가운데)으로 되돌린다 |
| `PlaySfx(Sfx sfx)` | 전역 | 효과음을 낸다(위 "소리"). 값은 호스트 enum `Sfx` 이고 범위 밖 값은 무시한다 |
| `obj.Home`·`obj.Target` | 기믹 | 처음 자리·경로 끝 사각형 가운데(`vec2`, 월드 픽셀) |
| `WaitMoveTo(vec2 pos, float speed)` | 기믹 | 사각형 가운데를 `pos` 쪽으로 `speed`(px/s)로 옮기고 `pos` 에 딱 멈출 때까지 멈춘다(위 "기믹"). `speed` 가 0 이하이거나 이미 `pos` 면 바로 끝난다. 대기가 끊기면 이동을 버리고 속도를 0 으로 둔다. Solid 기믹이 움직이려 하면 런타임 오류다 |
| `SetVelocity(vec2 velocity)` | 기믹 | 속도(px/s)를 정하고 진행 중인 `WaitMoveTo` 이동을 끝낸다. Solid 기믹에 0 이 아닌 속도를 주면 런타임 오류다 |
| `WarpHome()` | 기믹 | 처음 자리로 옮기고 속도와 진행 중인 이동을 끈다. 처음 자리가 아닌 Solid 기믹이 부르면 런타임 오류다 |
| `SetShape(GimmickShape shape)` | 기믹 | 충돌 모양(호스트 enum `GimmickShape`: `None`·`OneWay`·`Solid`)을 바꾼다. Solid 로 들고 나면 칸 덮어쓰기를 다시 만든다(위 "물리"). 칸 격자에 맞지 않거나 움직이는 기믹을 Solid 로 바꾸려 하거나 범위 밖 값이면 런타임 오류다(위 "기믹" Solid 규칙) |
| `SetVisible(bool on)` | 기믹 | 그릴지를 정한다(판정과 상관없다) |
| `SetLook(GimmickLook look)` | 기믹 | 그리기 상태(호스트 enum `GimmickLook`: `Still`·`Shake`)를 정한다. 바뀌면 그 상태의 틱 수를 0 부터 다시 센다. 범위 밖 값은 런타임 오류다 |
| `PlayerOnTop()` | 기믹 | 살아 있는 플레이어가 지난 물리 단계 끝에 이 기믹 윗면에 서 있었는지(`Player::gimmick`). 원웨이가 아니면 거짓 |
| `Explode()` | 기믹 | 기믹 사각형이 덮는 칸마다 그 가운데에 폭발(그리기 전용)을 남긴다. 소리는 내지 않으니 `PlaySfx` 로 고른다 |
| `on Struck(int kind)` | 기믹(이벤트) | 플레이어 샷이나 베기가 이 Solid 기믹에 닿았다(위 "샷과 잡몹 체력"·"베기"). `kind` 는 호스트 enum `StrikeKind`(`Shot`·`ChargedShot`·`Slash`)다 |
| `on Guarded(int kind)` | 잡몹(이벤트) | 이 잡몹의 막기가 플레이어 샷이나 베기를 막았다(위 "샷과 잡몹 체력"). `kind` 는 호스트 enum `StrikeKind`(`Shot`·`ChargedShot`·`Slash`)다 |
| `on Hit(int kind)` | 잡몹(이벤트) | 플레이어 샷이나 베기에 맞고 살아남았다(위 "샷과 잡몹 체력"). `kind` 는 호스트 enum `StrikeKind`(`Shot`·`ChargedShot`·`Slash`)다. 디버그 피해와 쓰러뜨린 피해는 오지 않는다 |
| `on Broken()` | 잡몹(이벤트) | 브레이크 게이지가 0 이 되어 브레이크에 빠졌다(위 "보스" 브레이크) |
| `on Recovered()` | 잡몹(이벤트) | 브레이크가 끝나 게이지가 다시 찼다(위 "보스" 브레이크) |
| `DummyHp()` 등 `Dummy*` getter | 전역 | 표적 연습 설정을 읽는다(`DummyHp`·`DummyContactDamage`·`DummyFireMode`(호스트 enum `DummyFire`)·`DummyFireIntervalTicks`(1 이상)·`DummyShotSpeed`·`DummyShotDamage`·`DummyShotKind`(호스트 enum `ShotKind`)·`DummySpreadCount`·`DummySpreadDeg`) |

self 동사는 `framework::BindSelf`, 속성은 `framework::BindObjectProperty` 로 건다. 애니메이션 동사는 시트를 읽지 않았으면 아무것도 하지 않고(`WaitAnim` 은 바로 끝난다), 시트에 없는 태그를 받으면 런타임 오류다. 그래서 `PlayAnim`·`LoopAnim` 은 `loom::HostFunction` 을 직접, `WaitAnim`·`WaitAttack` 은 `BindWait` 로 건다. `obj.Pos` 는 몸통과 기믹을 함께 받으려고 `loom::HostFunction` 을 직접 건다(둘 다 아닌 핸들은 런타임 오류). 기믹 self 동사(`WaitMoveTo`·`SetVelocity`·`WarpHome`·`SetShape`·`SetVisible`·`SetLook`·`PlayerOnTop`·`Explode`)는 기믹이 아닌 스크립트가 부르면 아무것도 하지 않고 런타임 오류(`<이름> 는 기믹 스크립트에서만 부를 수 있다`)이고, `WaitMoveTo` 는 `BindWait`, 나머지는 `loom::HostFunction` 으로 직접 건다. 플레이어·잡몹 self 동사(`BindSelf`)는 대상이 아닌 스크립트(기믹 포함)가 부르면 오류 없이 아무것도 하지 않는다. `WaitFlyTo` 도 잡몹이 아닌 스크립트가 부르면 바로 끝나고(`BindWait`), 잡몹이면 비행이 켜져 있어야 한다. 표준 라이브러리(`loom::AddStandardLibrary`)를 먼저 등록한다. 표준 라이브러리의 스크립트 난수(`RandomInt` 등)는 `Reset` 이 `SetSeed` 로 정한 시드로 되돌리고, 쓰러진 뒤 다시 시작할 때는 수열을 이어 간다. 실행 파일은 시작할 때와 리셋할 때 새 시드를 넣고, 테스트·캡처는 기본 시드로 고정한다.

## 스크립트

`Scripts/` 는 종류별 하위 폴더에 스크립트를 두고, 여러 종류가 같이 쓰는 파일은 `Scripts/` 바로 아래에 둔다. 폴더는 묶음일 뿐이라 이름 찾기와 스크립트 이름(`script X`)에 영향이 없다.

| 자리 | 스크립트 |
|---|---|
| `Scripts/` | `Attacks.loom`(공통 조준·사격 도우미) |
| `Scripts/Player/` | `Player` |
| `Scripts/Enemies/` | 잡몹(`Walker`·`Turret`·`Flyer`·`ShieldGuard`) |
| `Scripts/Bosses/` | 보스(`VoltHunter`·`WallCannon`), `BossIntro.loom`(공통 등장 연출) |
| `Scripts/Practice/` | 연습 방 전용(`Dummy`) |
| `Scripts/Gimmicks/` | 기믹(`MovingPlatform`·`CrumblePlatform`·`BreakableWall`) |

- `Player`: `Ground`·`Dashing`·`Slash1`·`Slash2`·`Slash3`·`DashSlash`·`Air`·`AirDashing`·`AirSlash`·`WallSlide`·`WallSlash`·`Hurt` 상태
  - 시간은 `Now` 로 잰다. 점프 버퍼·코요테 시간은 마감 틱, 충전은 세기 시작한 틱을 적고, 이벤트로 상태가 바뀌어 update 가 건너뛴 틱에도 밀리지 않는다
  - 누른 점프를 누른 틱부터 `JUMP_BUFFER` 동안 기억했다가(점프 버퍼) 땅에 닿으면 뛰고 벽에 붙으면 벽점프한다. 키를 떼면 `CutJump` 한다
  - 걷거나 대시하다 낭떠러지를 나가면 땅을 벗어난 틱 다음부터 `COYOTE - 1` 틱 동안(코요테 시간) 공중에서도 뛴다. 대시로 나갔으면 대시 점프다. 뛰어서 땅을 떠났거나 `Air` 를 나가면(착지·벽 미끄럼·맞음·공중 베기) 코요테 시간은 없다
  - 땅에서 아래를 누른 채 뛰면 `DropThrough` 를 먼저 해 보고, 안 되면 그냥 뛴다
  - 땅에서 대시하면 `Dashing` 이다. 대시 중에 뛰면 대시 점프다
  - `Air` 에서 대시를 누르면 공중 대시(`AirDash`, `AirDashing`)다. 땅에 서거나 벽 미끄럼에 들 때까지 한 번이다. 대시가 끝나면 `Air`, 땅에 닿으면 대시가 남았으면 `Dashing`, 아니면 `Ground` 로 간다. 공중 대시 중에 누른 공격은 공중 베기이고 대시는 이어 난다
  - 공중에서 벽 쪽으로 누르면 `WallSlide` 로 가서 `SetWallSlide` 를 켜고, 나갈 때 끈다. 벽 쪽 입력을 놓으면(반대쪽·중립) `WALL_STICK` 동안 벽에 붙어 있다가 `Air` 로 가고, 붙은 벽이 없어지면(`TouchingWall`) 바로 간다. 붙어 있는 동안 누른 점프도 벽점프라서, 마주 보는 벽으로 건너갈 때 방향을 먼저 바꾸고 뛰어도 된다
  - `AttackPressed` 는 스크립트 전체 `on AttackPressed` 가 지금 상태로 고른다(받지 않는 베기·맞음 상태는 `ignore`). `Ground` 에서 `Slash1`, `Dashing` 에서 `DashSlash`, `Air` 에서 `AirSlash`, `WallSlide` 에서 `WallSlash` 로 간다. `Slash1`·`Slash2` 는 `WaitAttack` 이 끝나기 전에 공격 누름이 있었으면 다음 타(`Slash2`·`Slash3`), 아니면 `Ground` 로 간다. `Slash3` 은 끝나면 `Ground`, `AirSlash` 는 `Air` 로 간다. `DashSlash` 는 끝났을 때 대시가 남았으면 `Dashing`, 아니면 `Ground` 로 간다. `WallSlash` 는 벽 미끄럼을 켠 채 베고, 끝났을 때 벽 쪽으로 누르고 있으면 `WallSlide`, 아니면 `Air` 로 간다
  - 땅에서 시작한 베기 중에 땅을 벗어나면 `Air`, 공중 베기·벽 베기 중에 땅에 닿으면 `Ground` 로 가며 이 `go` 가 대기를 끊어 베기도 끝난다. 베는 동안 점프 누름은 버퍼에 쌓여 돌아간 상태에서 뛴다(대시 베기 뒤 `Dashing` 이면 대시 점프, 벽 베기 뒤 `WallSlide` 면 벽점프)
  - 베기 상태는 `WaitAttack` 직전에 `PlaySfx` 로 베기 소리를 낸다. 1·2타와 공중·대시·벽 베기는 `Slash`, 3타는 `SlashFinish` 다
  - `Hurt` 이벤트를 받으면 `Hurt` 로 가서 밀림이 끝날 때까지(`IsHurt`) 점프 누름·뗌, 샷 누름을 받지 않는다. 모으던 버스터 충전은 이어 간다
  - 어빌리티가 꺼지면 해당 입력을 받지 않는다(위 "연습 방과 디버그 API"). 꺼도 이미 진행 중인 동작은 끝까지 간다
  - 어느 상태에서나 쏜다(베는 동안과 `Hurt` 는 일반 샷 누름을 받지 않는다). 샷 키를 누르면 바로 `Fire(false)` 한다(발사 간격 안이면 간격 끝에 나간다, 위 "샷과 잡몹 체력"). 누르고 있는 것은 스크립트 전체 `update` 가 처음 본 틱부터 센다(`HoldingShot`, `Now`). 그래서 누름을 받지 않는 상태에서 누른 키도 누르고 있으면 찬다. 그 틱을 1 로 센 틱 수가 `CHARGE_START` 부터 충전 단계를 `Charging`, `CHARGE_FULL` 부터 `Full` 로 올리고(`SetCharge`), 다 모인 다음 틱부터 떼면 `Fire(true)` 한다
- `Walker`: 나타날 때 `SetHp`·`SetContactDamage` 로 체력과 접촉 피해(`HP`·`DAMAGE`)를 정하고, 바닥을 걷다가(`SPEED`) 벽(`BlockedAhead`)이나 낭떠러지(`LedgeAhead`) 앞에서 돈다
- `Turret`: 제자리에 있다. `Closed` 에서 막은 채(`SetGuard`) 잠시 기다린 뒤 플레이어가 정해진 거리 안에 오고 고체에 가리지 않으면(`LineOfSight`, 포대 가운데에서 플레이어 몸통 가운데까지) `Open` 으로 가서, 막기를 풀고 여는 태그 `open` 이 끝날 때까지 기다린 뒤(`WaitAnim`) 플레이어 쪽으로 부채꼴 탄을 쏜 다음 다시 `Closed` 로 간다. 쏘기까지의 틈은 시트의 `open` 프레임 길이가 정한다
- `Flyer`: 버스터가 유리한 공중 구간용 잡몹이다. 나타날 때 크기·체력·접촉 피해(`WIDTH`·`HEIGHT`·`HP`·`DAMAGE`)를 정하고 비행을 켠다(`SetFlying`). 나타난 자리가 스폰 자리다
  - `Idle`: 스폰 자리 위아래로 `BOB` 만큼 `BOB_SPEED` 로 떠다닌다. 플레이어 몸통 가운데가 `RANGE` 안에 오고 고체에 가리지 않으면(`LineOfSight`) `Attack` 으로 간다
  - `Attack`: 플레이어 몸통 가운데에서 위로 `HOVER_ABOVE`, 옆으로 `HOVER_SIDE` 떨어진 자리로 `FLY_SPEED` 로 날아가(`WaitFlyTo`, 자리는 날기 시작할 때의 플레이어 자리로 정한다) 플레이어 쪽을 보고 `aim` 을 튼 뒤(`WaitAnim`) 플레이어를 겨냥해 한 발 쏘고(`SHOT_SPEED`·`SHOT_DAMAGE`, `HARD_EVERY` 번째마다 `Hard`), `REST` 기다린 다음 플레이어 반대편 위로 옮기기를 되풀이한다. 처음에는 지금 있는 쪽 위로 간다. 플레이어가 스폰 자리에서 `LEASH`(`RANGE` 보다 크다)보다 멀어지면 하던 일을 끊고 `Return` 으로 간다
  - `Return`: 스폰 자리로 곧게 날아간 뒤 `Idle` 로 간다
  - 머무는 높이 `HOVER_ABOVE` 는 땅에 선 플레이어의 땅 베기 상자(서서·대시 베기, 플레이어 시트 `attack`) 윗끝보다 몸통 아래끝이 높고, 끝까지 누른 점프 꼭대기의 공중 베기 상자와 버스터 높이에는 몸통이 들게 정한다. `HOVER_SIDE` 는 공중 베기 상자 앞끝 안이다(테스트 `flyer_slash_reach`)
- `ShieldGuard`(방패병): 앞에서 오는 샷을 막아 세이버나 뒤잡기를 쓰게 하는 잡몹이다. 나타날 때 크기·체력·접촉 피해(`WIDTH`·`HEIGHT`·`HP`·`DAMAGE`)를 정하고 막는 쪽을 `Front` 로 두고(`SetGuardSide`) 플레이어 쪽을 본다. 몸통은 땅에 선 플레이어의 버스터 높이보다 높다
  - `Advance`: 방패가 남아 있으면 막은 채로(`SetGuard`) 바닥을 `SPEED` 로 걷고, 벽(`BlockedAhead`)이나 낭떠러지(`LedgeAhead`) 앞에서는 멈춰 선다. 플레이어 몸통 가운데가 `TURN_DELAY` 동안 줄곧 등 뒤에 있으면 돌아선다. 걷기 시작하고 `FIRE_COOLDOWN` 이 지난 뒤 플레이어가 앞쪽 `RANGE` 안에 있고 고체에 가리지 않으면(`LineOfSight`) `Fire` 로 간다. 방패에 튕긴 샷은 엔진이 뒤로 밀어내고 밀리는 동안에도 막는다(위 "샷과 잡몹 체력" 막기 밀림)
  - `Fire`: 멈춰 막기를 끄고(방패를 내린다) `shoot` 을 튼 뒤(`WaitAnim`) 플레이어를 겨냥해 한 발 쏘고(`SHOT_SPEED`·`SHOT_DAMAGE`), `LOWERED` 동안 내린 채 머문 뒤 `Advance` 로 간다. 내린 동안은 앞에서 쏜 샷도 맞는다
  - 스크립트 전체 `on Guarded` 가 `Slash` 를 받으면(앞에서 벤 베기가 방패에 막혔다) 방패를 잃고 `Stagger` 로 간다. `Stagger` 는 막기를 끄고 멈춰 `stagger` 를 튼 뒤 `Advance` 로 간다. 그 뒤로는 막지 않고 걷고 쏜다. 다시 시작하거나 방에 다시 들어오면 새로 띄워져 방패가 돌아온다
- `Dummy`: 연습 표적. 나타날 때 `DummyHp()` 로 체력을 정하고, 주기마다 접촉 피해를 다시 정하고 플레이어 쪽을 본 뒤 간격을 기다려 설정한 방식(직선·조준·부채꼴, 없음이면 쏘지 않는다)으로 쏜다
- `VoltHunter`(보스 1 전격 사냥꾼): 플레이어와 같은 대시·점프·벽 매달림을 쓰는 전기 속성 인간형 기계 라이벌이다. `Intro` 에서 크기·체력·접촉 피해와 탄 그림(`SetShotLook(ShotLook.Volt)`), 쓰러지면 주는 보상 칩(`SetRewardChip(Element.Volt)`, 위 "속성 칩")을 정하고, 등장 연출(`BossIntro`: `CameraFocus`·`CameraZoom` 뒤 `CameraFollow`)을 한 뒤 브레이크 게이지를 달고 `Fight` 로 간다
  - `Fight`: 쉬는 틈(`REST`, 2페이즈는 `REST_ANGRY`) 동안 플레이어를 보며 거리를 맞추고(몸통 가운데끼리 가로 거리가 `KEEP_FAR` 보다 멀면 `RUN_SPEED` 로 다가가고, `KEEP_NEAR` 보다 가까우면 틈마다 한 번 뒤로 뛴다) 기술 하나를 쓰기를 되풀이한다. 틈이 끝날 때 공중이면 내려앉을 때까지 기다린다
  - 기술 고르기: 틈이 끝난 순간 가로 거리가 `NEAR_RANGE` 안이면 `NEAR_ORDER`, 아니면 `FAR_ORDER` 에서 차례 번호(`_turn`, 두 표가 같이 쓴다)의 칸을 고른다(테스트 `volt_move_choice`)
  - 번개 돌진: 웅크려 예고한 뒤(`crouch`, `DASH_TELEGRAPH`) 공격 상자를 켜고(`dash`) `DASH_SPEED` 로 달리다 벽에 막히거나(`BlockedAhead`) `DASH_DISTANCE` 를 가면(걸려서 둘 다 닿지 못하면 그 거리를 가는 틱의 `DASH_SLACK` 배가 지나면) `DASH_RECOVER` 동안 숨을 고른다(`recover`, 같은 길이의 확정 딜 타임). 저스트 대시나 점프로 피하고 숨 고르기 동안 벤다(테스트 `volt_dash`·`volt_just_dash`·`volt_punish`). 2페이즈는 숨을 고르기 전에 돌진을 `DASH_CHAIN_ANGRY` 번 잇고, 두 번째부터는 플레이어 쪽으로 돌아 `DASH_CHAIN_TELEGRAPH` 동안 웅크린 뒤 달린다(테스트 `volt_angry_dash`)
  - 전기 구슬: `VOLLEY` 의 칸마다 `Normal` 이면 두 손에 모아 예고한 뒤(`orb_charge`) 플레이어 몸통 가운데로 구슬을 쏘고(`orb_shoot`, `Shoot`), `Hard` 면 팔을 들어 예고한 뒤(`wave_charge`) 보는 쪽 바닥을 따라가는 파동을 쏜다(`wave_slam`, `ShootLow`). 땅에 선 플레이어는 구슬과 파동을 모두 점프로 피한다(테스트 `volt_orb_jump`·`volt_wave`·`volt_wave_jump`·`volt_volley_jump`). 2페이즈는 `VOLLEY_ANGRY` 표를 쓴다(테스트 `volt_angry_volley_jump`)
  - 벽 내려찍기: 가까운 벽(몸통 가운데 높이에서 `WallDistance` 로 잰 양쪽 거리를 `PROBE_STEP` 단위로 올려 견줘 먼저 닿는 쪽, `WALL_REACH` 안에 없거나 같으면 등 뒤)으로 돌아 비행을 켜고 발이 바닥에서 `CLING_HEIGHT` 높이에 오게 뛰어오른 뒤(`leap`) 벽에 막힐 때까지 옆으로 날아 매달린다(`cling`, `CLING`). `AIM` 동안 조준을 예고하고(`aim`) 예고가 끝난 순간의 플레이어 x 로 비스듬히 내리꽂아(`dive`, 공격 상자) 내려앉으면 양옆 바닥으로 낮은 불꽃(`Hard`, `ShootLow`) 두 발을 내고 `LAND_RECOVER` 확정 딜 타임을 연 채 `land` 를 튼 뒤 창이 닫힐 때까지 숨을 고른다(`recover`). 매달림이 버스터 틈이고, 급강하는 옆으로 빠져 피한 뒤 불꽃을 뛰어넘는다(테스트 `volt_wall_slam`·`volt_punish`). 2페이즈는 숨을 고르기 전에 내려찍기를 `SLAM_CHAIN_ANGRY` 번 잇는다. 마지막이 아닌 착지는 불꽃을 낸 뒤 `land` 만 틀고 다시 뛰어오르고, 확정 딜 타임은 마지막 착지에만 열린다(테스트 `volt_angry_slam`)
  - 약점: 매달림·조준 예고 동안(`_exposed`. 예고가 끝나거나 브레이크로 끊기면 `defer` 가 닫는다) 스크립트 전체 `on Hit` 이 `ChargedShot` 을 받으면 `DamagePoise(WEAK_POISE)` 로 브레이크 게이지를 깎는다. 일반 샷·베기와 매달리지 않은 때의 차지샷은 깎지 않는다. 점프 차지샷으로 매달린 보스를 떨어뜨리는 버스터 보상이다(테스트 `volt_weak_point`)
  - 2페이즈: `Fight` 가 기술을 고르기 전에 체력이 최대 체력의 `ANGRY_HP_PERCENT` 퍼센트 이하인지 본다. 그래서 기술·확정 딜 타임·브레이크 중에 체력이 내려가도 그 기술과 틈을 마친 뒤에 넘어간다. 넘어가면 `Overcharge` 가 땅에 내려앉아 플레이어를 보고 `OVERCHARGE` 동안 과충전(`overcharge`, 접촉 피해와 피격은 그대로)한 뒤 양옆 바닥으로 낮은 불꽃(`Hard`, `ShootLow`) 두 발을 내며 바닥을 내려치고(`wave_slam`) 2페이즈(`_angry`)로 `Fight` 에 돌아간다. 과충전이 브레이크로 끊기면 회복 뒤 다시 과충전한다(테스트 `volt_overcharge`)
  - 스크립트 전체 `on Broken` 은 하던 기술을 끊고 `Staggered` 로 간다. 기술이 켠 달리기(`Walk`)·비행(`SetFlying`)은 끊길 때 그 기술의 `defer` 가 끈다. `Staggered` 는 공중이면 `air` 를 붙든 채 떨어진 뒤 바닥에서 `stagger` 를 돌린다. `on Recovered` 는 `Fight` 로 가서 거리 맞추기부터 다시 한다(테스트 `volt_break_ground`·`volt_break_air`)
- `WallCannon`(중간 보스 1): 아레나 한쪽 벽에 박혀 움직이지 않는 대형 포대다. `Intro` 에서 비행(중력을 받지 않는다)·크기·장갑(`SetArmor`)·체력·접촉 피해를 정하고, 플레이어 몸통 가운데가 `ENGAGE_RANGE` 안에 오면 등장 연출(`BossIntro`)을 한 뒤 브레이크 게이지를 달고 `Fight` 로 간다. 몸통 높이는 아레나 안쪽 높이의 절반을 넘는다
  - 맞는 곳은 시트 피격 상자가 켜진 두 부위이고 그 밖의 몸통은 장갑이다. 코어(`core_open` 끝 프레임·`core_fire`·`break`)는 높이 달려 있어 땅에 서서 쏜 샷(일반·차지)과 서서 벤 땅 베기 상자는 닿지 않고, 끝까지 누른 점프의 버스터 높이·공중 베기는 닿는다. 주먹(`recover_*`)은 내려친 뒤 바닥에 놓인 동안 맞아 땅 3연타가 통한다(테스트 `midboss_core`·`midboss_fist_combo`)
  - `Fight`: 쉬기(`REST`) → 탄막 → 쉬기 → 내려치기를 되풀이한다. 탄막은 코어를 열고(`core_open`) 연 채(`core_fire`) `VOLLEY_GAP` 마다 플레이어를 겨냥한 부채꼴(`FireSpread`)을 `VOLLEYS` 번 쏜 뒤 닫는다(`core_close`). 0 부터 세어 홀수 번째 부채꼴은 `Hard` 탄이다
  - 내려치기는 몸통 가운데에서 보는 쪽으로 `NEAR_SPOT`(벽 가까이)·`FAR_SPOT`(아레나 가운데) 떨어진 두 자리 중 플레이어 몸통 가운데에 가까운 쪽(같으면 벽 가까이)을 골라 팔을 들고(`raise_*`, 바닥 표시가 깜빡인다) 내려친 뒤(`slam_*`, 공격 상자) 주먹을 `FIST_DOWN` 동안 바닥에 두었다가(`recover_*` 반복, 같은 길이의 확정 딜 타임) 거둔다(`return_*`, 테스트 `midboss_punish`). 창을 열기 전에 `SetSteamSpot` 으로 김 자리를 바닥에 놓인 주먹 윗변(`FIST_TOP`)·주먹 폭(`FIST_WIDTH`)에 맞추고, 테스트가 시트의 주먹 피격 상자와 대조한다. 벽 가까운 자리 공격 상자와 몸통 사이 틈은 플레이어 몸통 폭보다 좁아 포대에 붙어서는 피할 수 없고, 두 자리 사이에 서면 피한 뒤 바닥의 주먹을 벨 수 있다(테스트 `midboss_slam`). 시트의 `slam_*`·`recover_*` 주먹 자리는 두 상수에 맞춰 그리고 테스트가 시트와 스크립트를 읽어 대조한다
  - 체력이 절반 이하면 쉬기가 `REST_ANGRY` 로 짧아지고 탄막이 `VOLLEYS_ANGRY` 번으로 는다. 페이즈 연출은 없다
  - 스크립트 전체 `on Broken` 은 하던 패턴을 끊고 `Stunned`(코어를 연 `break` 를 돌리며 굳는다)로, `on Recovered` 는 `Fight` 로 처음부터 다시 간다
- `MovingPlatform`: 처음 자리에서 잠깐 멈췄다가(`PAUSE`) 경로 끝까지 `WaitMoveTo` 로 가고(`SPEED`), 다시 멈췄다가 처음 자리로 돌아오기를 되풀이한다
- `CrumblePlatform`: `Idle` 에서 `PlayerOnTop` 이면 `Crumble` 로 간다. `Crumble` 은 흔들리다가(`SetLook(Shake)`, `SHAKE`) 충돌을 끄고(`SetShape(None)`) 아래로 떨어지고(`SetVelocity`, `FALL_SPEED`), `FALL` 뒤 멈춰 숨긴다(`SetVisible(false)`). `REGROW` 뒤 처음 자리로 옮겨(`WarpHome`) 원웨이로 다시 보이고 `Idle` 로 돌아간다. 흔들리기 시작한 뒤에는 플레이어가 떠나도 끝까지 간다. 충돌을 끈 틱에 위에 서 있던 플레이어는 함께 실려 가지 않고 떨어진다(위 "물리")
- `BreakableWall`: `Standing` 에서 Solid 로 서 있다가 `Struck` 이 `ChargedShot`·`Slash` 면 `Broken` 으로 간다(일반 샷은 무시해 샷만 사라진다). `Broken` 은 충돌을 끄고(`SetShape(None)`) 숨기고(`SetVisible(false)`) 덮던 칸마다 폭발을 남기고(`Explode`) 폭발 소리를 낸다. 다시 생기지 않고, 다시 시작·방 재입장 때 기믹 수명대로 처음 상태로 띄워진다
- `Attacks.loom`: 잡몹·보스가 같이 쓰는 조준·사격 도우미. `PlayerInSight`(플레이어 몸통 가운데가 거리 안에 있고 고체에 가리지 않는지), `AimAtPlayer`(플레이어 몸통 가운데로 가는 단위 방향, 겹쳐 있으면 보는 쪽), `FireSpread`(목표 쪽을 가운데로 정해진 간격의 같은 종류 탄 여러 발을 `Shoot` 한다)
- `BossIntro.loom`: 보스 등장 연출(`BossIntro`: 초점을 보스로 옮겨 당긴 채 보여 준 뒤 플레이어를 따라가는 원래 배율로 돌아올 때까지 기다린다)

## 입력과 개발 기능

키보드·마우스·패드 배치는 `Controls.h` 의 `ControlBindings` 이고 `Main.cpp` 가 `AppConfig::bindings` 로 넘긴다.

| 동작 | 키보드·마우스 | 패드 | 터치 | 입력 |
|---|---|---|---|---|
| 좌우 이동 | 방향키·A/D | 왼쪽 면 버튼·스틱(반 이상 기울여야 달린다) | 왼쪽 이동 스틱(좌우 우선) | `moveX` |
| 점프 | Z·Space | A | A | `Button::Action` |
| 샷(누르고 있으면 충전, 떼면 차지샷) | X·마우스 오른쪽 | B | B | `Button::Secondary` |
| 대시 | C·왼쪽 Shift·왼쪽 Ctrl | X·RB | C | `Button::Roll` |
| 베기(누르면 바로 나간다) | V·E·마우스 왼쪽 | Y | S | `Button::Skill` |

- 아래(방향키·S·스틱)를 누른 채 점프하면 원웨이 발판에서 내려간다. 처음부터(R), 일시정지(P·Esc, 패드 Start, 안드로이드 뒤로 가기, 터치 II), 음소거(M, 저장 파일에 남는다). 마우스 버튼은 터치 조작을 띄우지 않았고 디버그 UI 가 마우스를 쓰지 않을 때만 읽는다(디버그 패널의 클릭 스폰을 켠 동안에는 캔버스 클릭도 패널이 쓴다). 터치 조작은 안드로이드와 웹(첫 터치부터)에서 띄운다
- 데스크톱에서는 F5 를 누르거나 `Scripts/`·`Rooms/`·`Assets/` 파일이 바뀌면 튜닝까지 모두 다시 읽는다(캐릭터 시트와 그림도 다시 읽는다). 방 묶음이 그대로면 진행을 두고 스크립트만 바꾼다(`ReloadScripts`: 플레이어 몸통은 두고 인스턴스를 새로 띄우며, 잡몹은 범위 안 스폰 지점에서 새로 띄운다). `Data/` 파일만 바뀌면 따로 살피는 `HotReload` 가 튜닝만 다시 읽어(`Reloaded tuning` 로그) 스크립트 인스턴스를 다시 띄우지 않는다. 몸 크기·`playerMaxHp` 는 다시 시작할 때, 잡몹 크기는 새로 띄울 때 먹는다. 읽기에 실패하면 돌던 상태를 두고 화면 아래에 오류를 띄운다(튜닝 오류를 먼저)
- 디버그 패널(`DebugUi.h`·`.cpp`, 데스크톱 개발 구성, F1·`` ` ``): 공통 Loom / Time·Render 탭 앞에 게임 탭 셋을 더한다. 모든 탭 맨 위에 `Go to Practice Room` 버튼(`FindRoomIndex("Practice")`, 방이 없으면 비활성, 이미 그 방이어도 입구로 다시 옮긴다)과 테스트용 줄이 있다. 테스트용 줄은 `God mode`(연습 설정 `godMode` 체크박스)와 `Kill boss`(`KillBoss`, 지금 방에 살아 있는 보스가 없으면 비활성)다
  - Practice: 방 이동(목록 콤보), 잡몹 띄우기(`SpawnGlyphs` 표의 스크립트 콤보, 플레이어 앞 거리 슬라이더, 클릭 스폰: 패널 밖 캔버스 클릭 자리를 그리기 카메라(`ViewCamera`)로 월드에 옮겨 발 높이로 쓴다), 살아 있는 잡몹 목록(체력 슬라이더 `SetMobHp`, `KillMobAt` 은 무적과 상관없이 쓰러뜨린다), Kill All·Despawn All, Toggles(개발 변수 `Toggles` 묶음 한 줄과 Hitboxes(`RenderOverlay::hitBoxes`) 토글), Chip(속성 칩 라디오 버튼. 고르면 해금하고 끼우고(`SetChipUnlocked`·`EquipChip`) `None` 은 칩을 뺀다), Camera(로직 카메라 자리·선행 오프셋·지금 고정 구역·섞는 중 표시, 배율 슬라이더, 로직 화면 테두리 `RenderOverlay::logicFrame`(고정 구역 사각형 포함), 연출 미리 보기: 축소에서 들어오기·보스(없으면 플레이어) 당겨 보기·되돌리기), Dummy(개발 변수 `Dummy` 묶음), DPS 계기판(`DamageLog` 를 현재 게임 틱 기준 1·5·15초 창으로 출처별 합산, Clear). 개발 변수는 표 순서대로 변수 이름을 위젯 이름으로 그린다(Bool 체크박스, Int·Float 는 표 범위로 자르는 드래그, Enum 콤보, 설명 툴팁)
  - Player: 체력 슬라이더·Full heal·Set respawn here, 어빌리티 체크박스·All on·All off, 방·위치·속도·접지·피격·무적·쓰러짐 틱 등 상태
  - Tuning: 필드 표(`TuningGroups`)대로 묶음(머리말은 JSON 묶음 이름)마다 모든 필드를 `MutableTuning()` 에 바로 쓴다(Float·Int 는 표의 최솟값 이상 드래그, Bool 은 체크박스, 기능 토글은 `features` 묶음). 파일 값(`LoadedTuning()`)과 다른 필드와 그 묶음 머리말은 이름 뒤에 `*` 를 붙이고 색을 바꾸며, 필드에 올려 두면 파일 값을 보인다. Save to file(`FormatTuning` 결과를 에셋 뿌리의 `Data/tuning.json` 에 쓰고 다시 읽는다. 호스트는 Data 감시 기준을 새로 잡아 방금 쓴 파일을 다시 읽지 않는다), Reload from file(`LoadTuning`), Reset to file(`LoadedTuning()` 으로 되돌림), Respawn player(`World::RespawnPlayer`: 몸 크기와 `playerMaxHp` 는 다시 시작할 때, 잡몹 크기는 새로 띄울 때 먹고, 피격 판정 크기는 바로 먹는다). 저장·다시 읽기 결과(실패하면 오류)를 버튼 아래에 띄운다
- 명령줄 `--practice`(개발 구성): 처음 에셋을 읽은 뒤 Practice 방으로 옮긴다(방이 없으면 경고 로그만). 디버그 패널을 끈 빌드에서도 동작한다
- 개발 변수(`DevVars.h`, 개발 구성): 연습 설정(`PracticeSettings`)을 멤버 이름으로 읽고 쓰는 표(`DevVars`)다. 항목은 이름, 종류(Bool·Int·Float·Enum), 멤버 접근자, Int·Float 범위, Enum 이름(호스트 enum 과 같은 `DummyFireName`·`ShotKindName`), 패널 묶음, 한 줄 설명이고 표가 필드를 한 번씩 모두 덮는다(필드 수는 `static_assert`, 겹침은 테스트). `SetDevVar` 는 Bool 을 `true`·`false`·`1`·`0`, Enum 을 멤버 이름으로 받고, 모르는 이름·형식 오류·범위 밖·모르는 enum 이름이면 값을 건드리지 않고 실패한다
  - 실행 파일은 시작할 때 에셋 뿌리의 `dev.cfg` 가 있으면 적용하고(`ApplyDevConfig`: 줄마다 `이름 = 값`, `#` 뒤는 주석, 빈 줄 허용, 잘못된 줄은 `N번째 줄: 까닭` 경고 로그로 남기고 나머지 줄은 적용), 그 뒤 명령줄 `--set 이름=값`(여러 번)을 차례로 적용한다. 잘못된 값은 경고 로그만 남긴다. `dev.cfg` 는 개인 파일이라 저장소에 넣지 않는다(`.gitignore`)
- 프로파일러([`profiler.md`](../../../Docs/profiler.md))를 켜 두면 아래를 누른 채 베기 버튼(`Skill`)을 누를 때 베기 대신 지금 화면에서 잡몹 몸통이 드는 빈자리(몸통이 걸친 열마다 바로 아래가 고체·원웨이)를 왼쪽 위부터 돌아가며 Walker 를 `kStressSpawn` 마리 띄운다(부하 시험, `World::SpawnStressMobs`). 그 누름은 뗄 때까지 누르고 있지 않은 것으로 쳐서 뗀 이벤트(`AttackReleased`)도 가지 않는다. 개발 구성(`LOOM_DEV`)에서만 동작한다. 상한을 보지 않고 스폰 지점에 묶이지 않아서, 범위 밖으로 걸어 나가면 지워진 뒤 다시 나오지 않는다

### 프로파일러 구역

앱 루프 구역 아래에 LoomZero 가 더하는 구역과 카운터다.

| 자리 | 구역 |
|---|---|
| `Tick` 아래 (`World::Step`) | `Transition`(문 전환 중에는 이것과 그 아래 `Animation` 만 돌고, 히트스톱 중에는 `Tick` 아래 아무 구간도 돌지 않는다), `Script`, `Physics`(플레이어·잡몹 몸통), `Shots`(샷의 이동과 맞히기, 적 탄의 이동), `Attack`(베기 판정), `PlayerHits`(잡몹·적 탄과의 피격 판정), `CullSpawn`, `Animation`(캐릭터 재생기). 입력 이벤트·문·카메라·효과 틱은 `Tick` 의 자기 시간이다 |
| `Render` 아래 (`RenderWorld`·`RenderUi`) | `Backdrop`(야외 방 원경), `Room`(스크롤 중에는 옛 방 포함), `Actors`, `Hud`(HUD·일시정지·오류 띠) |
| 카운터 (`Main.cpp`) | `mobs`, `shots`, `enemy shots`, `explosions`, `hit sparks`, `dust`, 스크립트 카운터(`framework::SetScriptCounters`) |
