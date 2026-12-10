# 탑다운 샘플

Loom과 `loom_runtime` + `game_framework` 위에서 만드는 고전 판타지 지하묘지 테마의 탑다운 방 단위 미니 던전 액션이다. 시드 기반 프로시저럴 층 구성에 SNES 스타일 실시간 전투와 방패 패링을 결합한다. 렌더링은 레트로 샘플이다: HDR 없이 제한 팔레트의 LDR 캔버스를 CRT 출력으로 보인다(아래 "아트·렌더링").

## 화면 및 아트 규격

| 항목 | 규격 |
|---|---|
| 가상 해상도 | `320×180` (16:9, `16×16` 타일) |
| 화면 배치 | 상단 `320×20` HUD(하트·방어막·강화 구슬·골드·미니맵·유물 슬롯) + 하단 `320×160` 방 영역(`20×10` 타일) |
| 문 배치 | 외벽 상·하·좌·우 중앙 2타일 폭 |
| 아트 방향성 | 주인공 3방향(하·상·좌 + 좌우 반전), 일반 적 쿼터뷰 2방향(앞대각·뒤대각 + 좌우 반전), 보스 정면 + 좌우 반전 |

## 핵심 조작 및 전투 규칙

- **이동**: 8방향 이동, 4방향 바라보기 스냅
- **A (`Action`)**: 근접 검 베기(전방 사각형 판정을 짧은 스윕 동안 유지·넉백, 칼끝이 벽·기둥에 닿으면 튕김, 판정 안의 항아리·해골 더미는 부숨), 최대 체력 시 짧은 검기 발사, 패링 카운터 버프 활성 시 근접 피해 +1 및 강화 검기 발사, 보물 방·보스 보상 받침대 근처에서 줍기, 상점 진열대 앞에서 흥정·상인에게 말 걸기. 검은 휘두른 뒤 A 를 누르고 있으면 차지(바라보기 고정·느린 이동)로 가고, 다 찬 뒤 떼면 플레이어 중심 회전 베기(배율 피해·사방 넉백)를 쓴다(`combat.json` 의 `charge.*`)
- **B (`Secondary`)**: 누르고 있으면 느리게 이동하며 정면 방패 가드(가드 스태미나 소모, 0이 되면 가드 브레이크). 누르는 첫 순간 짧은 저스트 패링 창이 열리며, 투사체 반사 또는 근접 적 경직과 히트스톱·카운터 버프를 유발한다. 연속 입력 시 패링 창이 줄어들고, 패링 성공 또는 일정 대기 후 복구된다
- **C (`Roll`)**: 구르기(초반 무적 구간에는 투사체·가시를 통과하고, 후반 후딜 뒤 쿨타임이 돈다. 길이는 `Data/combat.json` 의 `roll.*`). 패링 불가(`Unparryable`) 공격 회피에 사용한다
- **S (`Skill`)**: 장착된 액티브 스킬 발동(E/V 키, 쿨타임 기반). `Data/skills.json`(`id`·`name`·`script`·`cooldownTicks`·`atlasCol` 아이콘 칸, 0~15 필수) 및 `Skill*.loom`으로 정의한다

## 런 및 맵 생성 규칙

- **로그라이트 런**: 사망하거나 던전을 클리어하면 결과 화면에서 같은 시드 재도전과 새 시드 중 하나로 1층부터 다시 시작한다. 스크립트 난수(`RandomInt` 등)도 `World::Reset` 이 런 시드로 맞추므로(던전 생성기와 겹치지 않게 고정 상수를 XOR 한다) 같은 시드·같은 입력이면 같은 런이고, 새 시드면 적 스크립트의 무작위 선택도 달라진다
- **층 구성**: 시드 기반 결정적 던전 트리(시작 방, 전투 방, 막다른 보물 방, 가장 먼 막다른 보스 방, 층마다 상점 방 하나)로 구성한다
- **방 템플릿**: `20×10` 기본 1×1 방(성소·팔각형 등 내부 `#` 실루엣 변주 포함)과 최대 `40×20` 가변 크기 대형 방(`30×10`·`30×12` 전투 방, `30×16` 보스 방)을 지원하며, `320×160` 뷰포트에서 플레이어 중심 카메라 추적과 문 슬라이드 전환을 수행한다
- **지형 및 유물**: 지형은 외벽·기둥과 `.loom`으로 제어하는 주기적 가시 함정으로 구성한다. 보물 방 유물은 받침대 중 하나에 다가가 A로 직접 줍는다
- **보스 처치 보상**: 계단 옆에 하트 2개와 스킬 교체·무기 교체·체급 강화 받침대 셋이 나오고, 셋 중 하나만 집는다
- **드랍 아이템**: 체력이 가득 찬 채 노히트로 방을 끝내면 하트 대신 파란 하트(방어막)가 나오고, 적은 낮은 확률로 강화 구슬(공격력 또는 이동 속도)을 떨어뜨린다
- **골드와 상점**: 적이 죽으면 골드를 떨어뜨리고, 상점 방의 상인에게서 소모품·소형 강화·유물을 골드로 산다. 골드는 층을 넘어가도 남고 새 런에서 0 이 된다
- **저주 제단**: 2층부터 층 시작 방에 제단이 하나 있고, 최대 체력을 바쳐 유물이나 골드를 한 번 받는다
- **메타 성장**: 런이 끝나면 영혼 조각을 받고, 1층 시작 방의 해금 제단에서 조각을 바쳐 유물·무기·스킬을 보상 풀에 더한다. 영구 스탯은 오르지 않는다

## 적·보스 구성 (목표)

| 대상 | 행동 및 패링 리턴 |
|---|---|
| **슬라임** | 리듬 추적 후 근접 박치기(`Normal`). 패링 시 튕겨 나가며 기절한다 |
| **해골 궁수** | 거리를 유지하며 조준 사격한다(`Normal`). 패링 시 화살을 반사한다 |
| **해골 기사** | 일반 베기(`Normal`)와 내려찍기(`Unparryable`)를 교대로 사용하며 공격 중 슈퍼아머를 갖는다 |
| **보스: 지하묘지 수호자** | 2페이즈 구성(`watch` 전환 + 병렬 `track` 패턴). 2페이즈 돌진은 `Unparryable`이며 기둥 충돌 시 파괴·대그로기(`PillarGroggy`)에 빠진다 |

## 나눠 맡는 것

| Loom 스크립트 (`.loom`) | C++ (`Game/TopView/`) |
|---|---|
| 방 연출(문 잠금, 스폰, 해제) | 시드 기반 층 생성, 방 슬라이드 전환 |
| 주기적 가시 함정 사이클 | 타일 충돌, 히트박스, 넉백, 히트스톱, 패링 판정 |
| 적 AI, 보스 페이즈 | 물리 이동, 렌더링, 입력, 사운드, 호스트 동사 |
| 플레이어 상태 머신(`Player.loom`·무기별 상속) | 플레이어 물리·입력 에지 감지 |

---

## 현재 구현 상태

현재 저장소에는 `320×180` 가상 해상도(상단 `20px` HUD + 하단 `20×10` 방) 기반의 3층 던전(1층 지하묘지·2층 침수 동굴·3층 심연 성소)과 전투·패링·투사체·히트스톱 시스템, 방 연출·가시/물/용암 함정·상점 방(상인 대화·진열대)과 골드·저주 제단·해금 제단과 영혼 조각(메타 성장)·적 7종(`Slime`·`SkeletonArcher`·`SkeletonKnight`·`BogToad`·`SporeMage`·`CinderImp`·`AbyssalWarden`)·보스 3종(`CryptGuardian`·`MireHydra`·`AbyssalLord`)·유물 14종(6칸 슬롯)·스킬 3종(`WhirlwindSlash`·`DashStrike`·`FlameWave`)·클리어/사망 및 재시작 흐름이 구현되어 있다.

| 항목 | 내용 |
|---|---|
| 엔진 | C++ + raylib (FetchContent 6.2) |
| 자리 | `Game/TopView/` (`Art.*`, `Audio.*`, `Dungeon.*`, `GameData.*`, `MetaProgress.*`, `Renderer.*`, `DialogueLayout.h`(대화창 자리와 터치로 선택지 고르기), `Controls.h`(키보드·마우스·패드 배치), `World.h`, `World*.cpp`(틱·스크립트 로드 `World`, 런·층·방 진행 `WorldRun`, 받침대·보상·유물 `WorldRewards`, 상점·골드·대화창 `WorldShop`, 플레이어 틱 `WorldPlayer`, 스폰·액터 조회 `WorldActors`, 전투 판정 `WorldCombat`, 이동·충돌·방 전환 `WorldPhysics`, 연출 `WorldFx`, 호스트 바인딩 `WorldHost*`), `Main.cpp`, `Assets/atlas.png`, `Data/*.json`, `Rooms/*.txt`, `Scripts/**/*.loom`) |
| 아트·렌더링 | 지하묘지 20색 제한 팔레트(`game::palette`), `512×512` 스프라이트 아틀라스(`Game/TopView/Assets/atlas.png`, `Tools/generate_atlas.py` 생성, 왼쪽 위 `256×256` 이 `16×16` 셀이고 나머지는 연출 스프라이트): 던전 타일셋(바닥 4변형·벽 오토타일링·수평/수직 문·가시 함정 3단계·받침대·스폰 마법진), 주인공 3방향(하·상·좌 + 좌우 반전), 적 3종 쿼터뷰 2방향(앞대각·뒤대각 + 좌우 반전), 2·3층 잡몹 4종(12·13행, 8칸 묶음마다 앞대각 0~2·사망 3·뒤대각 4~6), 보스 `32×32` 정면, 유물 아이콘(7행, `relics.json` `atlasCol`)·하트 HUD, 상점(상인·금화 각 2프레임, 진열대, 8행 5~7열 상점 물건과 14열 깃털), 체급 강화 아이콘 3종(돌판 테두리, 10×10 축소에서 남는 줄·열에 맞춰 그림), 드랍 아이콘(8행 11열 파란 하트, 12·13열 공격·속도 구슬), 부서지는 타일(9행 0열 항아리, 1열 해골 더미), 영혼 조각(9행 2열, 금화와 같은 자리 크기), 무기 아이콘(9행 3~5열 검·창·활, 7·8열 대검·버클러, 받침대·제단에 10×10 으로 줄여 그린다), 저주 제단(9행 6열), 스킬 아이콘(9행 9~11열 회전 베기·돌진 베기·불꽃 파도, `skills.json` `atlasCol`, 받침대·제단·HUD 스킬 칸에 10×10 으로 그린다). 캔버스는 LDR 이고 창에는 CRT 출력(`CrtLook`, [`architecture.md`](architecture.md) CRT 출력)으로 늘려 그린다. 캡처 도구도 같은 설정으로 화면 배율에서 찍는다 |
| 연출 스프라이트 | `Tools/atlas_fx.py` 가 기준점(플레이어·적·투사체 중심) 둘레 캔버스에 픽셀로 그린 뒤 그린 만큼 잘라 아틀라스 빈자리에 채우고, 사각형과 기준점 표를 `AtlasFx.h`(`fx::k*`, 손으로 고치지 않는다)로 쓴다. 렌더러는 게임 화면의 연출을 선·원·삼각형으로 그리지 않고 `SpriteAtlas::DrawRegion` 으로만 그린다(UI 상자·막대·미니맵은 사각형). 칼 휘두르기(검·대검 초승달 3 장, 버클러 찌르기, 칼 색 흰·청록·금 변형), 회전 베기 8 장, 차지 칼과 칼끝 빛, 창·활, 가드 방패 막대·버클러, 원(반지름 2 픽셀 간격, 스킬·패링·카운터·적 예고에 `tint` 로 색을 입힌다), 적 근접 초승달, 패링 불가 느낌표, 파티클(불꽃 줄·타격 별·먼지·패링 십자), 검기, 화살(적 화살과 되받아친 금빛 화살), 대화창 넘김 화살표다. 방향이 있는 것은 동·남으로 그리고 서·북은 기준점을 축으로 뒤집으며, 임의 방향(적 공격·불꽃·검기·화살)은 8 방향으로 맞춘 그림을 고른다. 구르기 잔상은 몸 스프라이트를 옅게 한 번 더 그린다 |
| 오디오 | `Game/TopView/Audio.*` 가 `SfxId` 마다 효과음 레시피와 BGM 곡 데이터(층별 던전 테마·보스 테마)를 갖고, 프레임워크 칩튠 합성(`Framework/Synth.h`)으로 만들어 `Framework/AudioPlayer.h` 로 튼다. 월드는 헤드리스로 `SfxId` 이벤트만 쌓는다 |
| 로직 | 고정 틱(`framework::kTickRate`). 헤드리스 `game::World` 를 창 루프와 테스트 러너가 같이 쓴다 |
| 좌표·단위 | [`coordinates.md`](coordinates.md) 규약을 따른다. 위치·길이(반경·거리·사거리)는 방 왼쪽 위가 원점인 월드 픽셀(칸 하나가 `kTileSize`), 속도는 px/s, 시간은 틱이다. 액터 `x`·`y` 는 충돌 원의 가운데다. 칸 번호와 월드 픽셀은 `Dungeon.h` 의 `TileOrigin`·`TileCenter`·`WorldToTile` 로 바꾼다 |
| 던전 및 방 | 시드 기반 1층 던전 트리(`Start`·`Combat`·막다른 `Treasure`·가장 먼 막다른 `Boss`·`Shop`), `20×10` ASCII 방 템플릿 로더, 슬라이드 방 전환, `CombatRoom.loom` 문 잠금/스폰/해제 연출, `SpikeTrap.loom` 주기 가시 함정, 상단 `20px` HUD(하트·골드·유물 슬롯 5칸·미니맵: 다녀간 방은 유형 색, 남겨 둔 바닥 하트·파란 하트는 왼쪽 분홍 점, 골드는 오른쪽 노란 점(`LeftoversInRoom`), 현재 방은 가운데 흰 점) |
| 전투·패링·적 | 4방향 스냅 근접 부채꼴 베기·넉백·풀피 검기(`SwordBeam`), B 가드 유지 + 연타 감쇠 저스트 패링(`ParryWindowForDecay`), 투사체(`Arrow`) 및 반사, 히트스톱(`hitstopTicks_`), 적 3종(`Slime`·`SkeletonArcher`·`SkeletonKnight`), 보스(`CryptGuardian`) 2페이즈·`BossRoom.loom` |
| 유물·런 상태 | 보스 처치 보상 묶음(스킬·무기·체급 택1, `Data/upgrades.json`), 보물 방·보상 전투 방 받침대 택1 및 유물 10종(`HeartVessel`·`KeenEdge`·`SwiftBoots`·`AegisCrest`·`VampiricFang`·`PrismShield`·`ShockBuckler`·`IronBoots`·`ShadowCloak`·`CrushingGauntlet`), 전투 방 하트 드랍(노히트 확정, 체력이 가득 차면 파란 하트), 강화 구슬 드랍, 저주 제단(`Data/curse.json`), 해금 제단과 영혼 조각(`Data/unlocks.json`, 저장 파일 `progress.txt`), `RunState`(`Playing`·`Dead`·`Victory`), 런 결과 화면(통계·같은 시드 재도전·새 시드) |

### 전투·패링 및 투사체 규칙 (`game::World`)

- **전투 수치의 원본**: 전투 밸런스 수치는 `Data/combat.json`(`GameData::combat`)이 단일 원본이고 C++ 은 `data_.combat` 만 읽는다. 데이터를 읽지 않은 헤드리스 월드는 같은 값을 담은 `CombatConfig` 기본값을 쓴다. 아래 괄호 안 이름은 `combat.json` 의 `섹션.키` 다
- **적 정의의 `fields`**: `enemies.json` 항목의 `fields` 는 스폰할 때 그 항목 `script` 의 필드 초기값을 덮어쓴다. 스크립트 모듈을 바꿀 때(첫 로드·핫 리로드) 지금 데이터의 `fields` 를 정의 스크립트의 필드 이름·타입과 대조하고(`GameData::CheckEnemyFields`, 정수는 float 필드에도 들어간다), 맞지 않으면 모듈을 바꾸지 않고 로드 오류를 낸다. 정의 스크립트가 모듈에 없는 항목은 대조하지 않는다. 데이터를 스크립트보다 먼저 읽으므로 양쪽에서 함께 바꾼 필드 이름도 통과한다
- **플레이어 입력 처리**: `Player.loom` 스크립트 바로 아래의 `on Roll`·`on GuardDown` 이 기본 처리다(구를 수 있으면 바로 구르고, 휘두르기 후반이면 가드로 취소하고, 아니면 입력 버퍼에 남긴다). 상태는 다르게 처리할 때만 같은 이벤트를 덮어쓰고(`Idle`·후딜 상태의 즉시 가드, `Roll` 중 버퍼링), 무기 스크립트는 휘두르기 상태에 입력 핸들러를 따로 두지 않는다. 상태 핸들러와 `update` 는 `Player.loom` 의 입력 함수(`TryAttack`·`TrySkill`·`GuardNow`·`BufferRoll`·버퍼 재시도 `PollBufferedInput` 등)를 부르고, 공격 시작은 덮어쓸 수 있는 `StartAttack()` 을 거친다. 검은 이것을 덮어써 후딜 상태(`Slash1End`·`Slash2End`)의 공격을 다음 타로 잇는다. 근접 휘두르기는 `Swing` 레코드 상수(이동 배율·길이·`PlayerMeleeBox` 인자)를 `MeleeSwing(s)` 에 넘겨 적는다. 공격 쿨타임은 `WeaponCooldownTicks()` 로 `weapons.json` 에서 읽는다
- **근접 베기 및 풀피 검기**: `facing` 기준 전방 사각형 히트박스(`PlayerMeleeBox`. 연 틱부터 `attack.sweepTicks` 틱 동안 히트스톱이 아닌 틱마다 현재 위치에서 같은 상자를 다시 보고, 같은 스윙(`attackSerial`)에 이미 맞은 적은 건너뛴다. 판정 안의 항아리·해골 더미를 먼저 부수고, 그다음 칼끝이 벽·기둥·잠긴 문에 닿으면 스윙마다 한 번 `Clank` 효과음과 불꽃을 낸다. 구르기·가드로 공격을 끊으면 스윕도 끝난다. 휘두르기 연출의 칼 길이는 마지막 상자의 앞쪽 끝(`attack.range`)을 따른다. 플레이어 무기 스크립트는 `Player.loom`을 상속해 `Data/weapons.json`으로 정의(아래 "무기"); 시작 방 거치대 맞교환 및 1·2층 보스 처치 시 무기 받침대 획득) 범위의 적에게 피해와 넉백(`knockback.swordSpeed`)을 준다. 공격 시 `StandardMode.loom`의 `on PlayerAttack`에서 풀피 또는 패링 카운터 조건을 확인해 넓은 소닉붐 형태의 검기(`FireSwordBeam`)를 발사하며, `attackSerial` 로 같은 스윙의 근접 스윕과 검기가 한 적을 두 번 맞히지 않는다
- **무기** (`Data/weapons.json`): 항목은 `id`·`name`·`script`(무기 스크립트)·`cooldownTicks`·`atlasCol`(아틀라스 9행 아이콘 칸, 0~15)·`parryWindowBonusTicks`(든 동안 패링 창에 더하는 틱, 유물 보너스와 더한다, 0 이상)다. 무기는 검(`PlayerSword.loom` 3타 콤보), 창(`PlayerSpear.loom` 길고 좁은 찌르기), 활(`PlayerBow.loom` 원거리), 대검(`PlayerGreatsword.loom` 느리고 넓은 한 방, 휘두르는 동안과 회복 구간에 느리게 움직인다), 버클러(`PlayerBuckler.loom` 짧고 빠른 찌르기와 긴 패링 창, 가드할 때 둥근 방패를 든다)다. 활·버클러·대검은 해금 목록에 있다. 시작 방 무기 거치대(1층 시작 방 두 자리)는 들지 않은 해금 무기를 층 시드로 섞은 순서의 앞에서 고른다
- **가드 유지 및 저스트 패링**: B 를 누른 첫 틱에 `ParryWindowForDecay(parryDecayCount)` 에 유물·무기 보너스(`PlayerParryBonusTicks`)를 더한 틱 길이의 패링 창이 열리고, 연속 입력 시 `guard.parryDecayStepTicks` 씩 `guard.minParryWindowTicks` 까지 줄어든다. 패링에 성공하거나 `guard.parryRecoveryTicks` 동안 재입력 없이 대기하면 기본 창으로 복구된다. 패링 창 뒤 B 를 유지하면 이동 속도가 `guard.moveSpeedScale` 배가 되고 바라보기가 고정되며, 정면(`guard.frontDotMin`) 피격을 피해 없이 막고 플레이어가 밀려난다
- **패링 리턴 및 투사체 반사**: 근접 공격 패링 시 적에게 넉백·기절(`stunTicks`, 아래 "적 기절")과 `Parried` 이벤트를 보내며, 적 투사체 패링 시 진영(`ProjectileFaction::Player`)과 방향을 반전하고 속도(`knockback.reflectedProjectileSpeedScale` 배)·피해(`knockback.reflectedProjectileDamageBonus` 가산)를 높여 되돌린다. 투사체는 벽·기둥·문 타일에 닿으면 소멸한다
- **적 기절**: 기절 길이의 원본은 C++ 의 `Actor::stunTicks` 하나다. 패링(보스가 되받아친 투사체에 맞을 때 포함)은 `enemies.json` 항목의 `parryStunTicks`(없으면 `knockback.parryStunTicks`, `World::ParryStunTicksOf`), 보스 기둥 충돌은 `knockback.pillarCrashStunTicks` 로 기절시키고(남은 기절이 더 길면 그대로), 패링 넉백이나 기절 중 넉백이 벽에 부딪히면 `knockback.wallSlamStunTicks` 만큼 늘린다. 기절 동안 C++ 은 적의 이동·돌진·공격 호스트 함수를 막는다. 스크립트의 기절 상태(`Mob` 의 `Stunned`, `Boss` 의 `Groggy`·`PillarGroggy`)는 길이 필드 없이 `wait until !self.IsStunned` 로 C++ 기절이 끝나는 틱까지 기다린다
- **적 피격 이벤트**: 체력이 남는 피격은 `Hit(damage)`, 체력을 0 으로 만드는 피격은 `Died` 하나만 보낸다. 적 스크립트는 `on Died` 에서 사망 상태로 가고 `on Hit` 은 경직만 다룬다. `Hit` 을 받지 않는 스크립트(보스)는 일반 피격에 패턴이 끊기지 않는다
- **플레이어 피격 이벤트**: 적 공격·가드 브레이크·용암·가시 피격은 모두 `World::ApplyPlayerDamage` 를 거쳐 게임 모드와 장착한 유물 스크립트에 `PlayerDamaged` 를 보내고, 체력이 0 이 되면 플레이어 스크립트에 `Died` 를 보낸다. 가드 브레이크는 `GuardBroken` 을 `Died` 보다 먼저 보낸다. 디버그 무적은 이 경로 전체를 막는다
- **유물 스크립트 수명**: 유물 슬롯마다 유물 스크립트 인스턴스를 하나 둔다. 유물 스크립트는 `enter` 에서 플레이어 플래그·보정치(`PlayerMods`)를 건다. 이벤트만 받는 유물은 상태 없이 스크립트 바로 아래 `on` 만 둔다. 유물을 빼거나 스크립트를 핫 리로드하면 보정치를 모두 지우고 남은 유물 스크립트를 슬롯 순서대로 다시 띄워 다시 건다
- **이동 충돌**: 한 틱 이동(플레이어 이동·구르기·런지·넉백, 적 넉백)은 반지름 절반 이하 조각으로 나눠 조각마다 축별 충돌을 본다. 막힌 축은 벽 앞까지만 가고 다른 축은 계속 간다. 적 넉백은 그 틱에 막힌 축이 있으면 벽꿍으로 처리한다. 플레이어 걷기·구르기(`MovePlayer`)는 거의 한 축으로 움직이다 모서리에 `kCornerNudgeMax` 이하로 걸려 멈추면 한쪽만 열린 수직 방향으로 같은 속도만큼 미끄러진다(코너 슬라이딩). 대각 입력과 평평한 벽에는 걸지 않는다
- **층 이동**: 계단과 디버그 층 점프는 같은 경로로 새 층을 만든다. 플레이어 가드·구르기·공격 연출·런지·넉백·가드 브레이크와 입력 버퍼를 비우고 런 상태를 `Playing` 으로 둔다
- **히트스톱**: 근접 명중·패링 성공·플레이어 피격 시 `hitstopTicks_` 동안 이동·타이머·투사체·`ScriptRuntime::Tick` 을 정지하고(공격·가드 입력 에지는 버퍼에 보관), 틱 종료 후 이어서 진행한다
- **화면 흔들림·파티클** (`WorldFx.cpp`): 연출 전용 상태라 판정에 쓰지 않는다. 사건별 묶음(`FxEnemyHit`·`FxGuard`·`FxParry`·`FxWallSlam`·`FxPillarCrash`·`FxShatter`·`FxRollDust`·`FxClank`·`FxSpin`)이 파티클과 흔들림을 함께 건다. 흔들림은 약(평타 명중)·중(플레이어 피격·가드)·강(패링·벽꿍·기둥 파괴·회전 베기) 세 단계(`kShake*`)이고, 상태와 오프셋 규칙은 `framework::ScreenShake` 다. 남은 세기 이상인 흔들림만 덮어쓰며 히트스톱 중에도 줄어든다. 파티클은 `kMaxParticles` 칸 고정 풀을 돌려 쓰고 히트스톱 동안 멈춘다. 연출 난수는 게임 난수와 따로 둬 판정 결과를 바꾸지 않는다. 렌더러는 흔들림 오프셋을 방 영역에만 더한다
- **피격 섬광·적 예고 연출** (`Renderer.cpp`·`Art.cpp`): 피격 섬광은 `SpriteAtlas::BeginSilhouette`~`EndSilhouette` 사이에서 아틀라스의 흰 실루엣 사본(불러올 때 `framework::AtlasTexture` 가 붙인다)을 tint 색으로 그려 몸 스프라이트를 한 색으로 칠한다. 적은 `hurtFlashTicks` 내내, 플레이어는 앞 절반만 흰색이고 남은 절반은 붉게 물든다. 적 예고는 `telegraphTicks / telegraphTotalTicks` 진행률만큼 플레이어 반대쪽으로 물러나며 발밑을 고정한 채 납작해지고, 예고 링이 줄어들며, 끝 몇 틱은 좌우로 떤다. `MeleeAttack` 직후에는 `strike` 방향으로 튀어 나갔다가 `attackFlashTicks` 가 줄며 돌아오고, 사거리 끝에 짧은 베기 호(패링 불가는 붉은색)를 그린다. 모두 그림만 옮기며 판정 위치는 그대로다
- **그리기 순서** (`Renderer.cpp` `RenderWorld`): 방, 시체(죽은 적, 바닥에 깔림), 산 액터(플레이어·상인·산 적), 몸 위 표시(적 체력 막대·베기 호·패링 불가 느낌표, 플레이어 가드 스태미나 눈금), 투사체, 파티클 순이다. 산 액터는 발밑(`y + radius`)이 작은 것부터 그려 화면 아래에 선 액터가 앞을 가리고, 발밑이 같으면 상인·적·플레이어 순, 같은 종류는 테이블 번호 순이다. 몸 위 표시는 어느 액터에도 가리지 않고 시체에는 그리지 않는다

### 보스 처치 보상 (`WorldRewards.cpp`)

- **배치**: `OnBossFloorCleared`(보스 방 `MarkFloorCleared` 와 디버그 강제 클리어가 같이 쓴다)가 계단을 열고 계단 왼쪽 아래·오른쪽 아래 칸에 하트, 계단 왼쪽 두 칸에 스킬 받침대, 오른쪽 두 칸에 무기 받침대, 아래 두 칸(막혔으면 위 두 칸, 그다음 아래 한 칸)에 체급 받침대를 놓는다. 마지막 층은 승리로 바로 간다
- **셋 중 하나**: 세 받침대는 보스 방 번호를 `choiceGroup` 으로 갖는 한 묶음이다. 하나를 집으면 `ResolveChoiceGroup` 이 같은 묶음의 나머지를 집은 것으로 둔다. 무기 받침대는 집으면 든 무기와 맞바꾸고 내려놓은 무기가 남아 다시 바꿀 수 있다. 시작 방 무기 거치대는 묶음이 아니다(`choiceGroup` -1)
- **고르는 법**: 스킬은 장착하지 않은 스킬 중 `(시드 + 층) % 개수`, 무기는 들지 않은 무기 중 `(시드 + 층 x 3) % 개수`, 체급은 `upgrades.json` 의 `(시드 + 층 x 5) % 개수` 번째다
- **체급 강화** (`ApplyUpgrade`): `upgrades.json` 의 `attackDamage`(공격력)·`maxHp`(최대 체력, 그 뒤 `heal` 만큼 회복)·`guardStamina`(가드 스태미나 최대치)·`rollCooldownScale`(구르기 쿨타임 배율, 곱해서 쌓인다)를 플레이어 기본 값에 바로 더한다. 구르기 배율은 `Player::rollCooldownScale` 에 두어 유물 보정(`mods`)을 다시 걸 때 지워지지 않는다. 받침대 안내 문구는 효과 필드로 만든다(`DescribeUpgrade`)
- **줍기 순서**: A 와 `TryPlayerInteract` 는 유물, 스킬, 무기, 체급 받침대, 해금 제단, 저주 제단 순으로 시도하고(`TryPickupNearbyReward`), 없으면 계단, 상점 순이다. 화면 안내도 같은 순서로 하나만 띄운다

### 파괴 오브젝트 (`WorldPhysics.cpp`)

- **타일**: 방 템플릿의 `u` 는 `TileKind::Pot`(항아리), `%` 는 `TileKind::Bones`(해골 더미)다. 기둥처럼 이동·투사체·시야·적 길찾기를 막고(`IsWall`), 문 앞 통로에는 둘 수 없다. 부서지면 그 칸이 `Floor` 가 되고 그 층에 있는 동안 그대로 남는다
- **부수는 것**: 근접 스윕 판정 상자(회전 베기는 원) 안의 칸, 벽에 막힌 플레이어 투사체(검기·화살)가 닿은 칸, 구르기 한 틱 이동 앞쪽 원(몸 반경에 작은 여유를 더한 원)에 닿은 칸, 넉백으로 밀린 적이 벽꿍한 자리의 칸. 적 투사체는 부수지 못하고 막힌다. 벽꿍한 적은 벽과 똑같이 벽꿍 피해·튕김을 받는다
- **부서질 때** (`BreakTile`): 바닥으로 바꾸고 `Shatter` 효과음과 조각 파티클(항아리 `Shard`, 해골 더미 `BoneChip`)·약한 흔들림을 내고 게임 모드에 `BreakableBroken(pos)`(칸 가운데)를 보낸다. 한 영역의 여러 칸은 위 줄부터, 왼쪽부터 부순다
- **드랍**: `StandardMode.loom` 의 `on BreakableBroken` 이 `_breakHeartChance` 확률로 하트(체력이 가득 차 있으면 파란 하트)를, 아니면 `_breakGoldChance` 확률로 골드 한 닢을 그 자리에 놓는다

### 드랍 아이템 (`WorldRewards.cpp`)

- **종류** (`DropKind`): `ShieldHeart`(파란 하트), `AttackOrb`(공격 구슬), `SpeedOrb`(속도 구슬). 바닥 픽업은 방 단위로 남고(`DropPickups`), 골드처럼 `kGoldMagnetRange` 안에서 끌려와 `kGoldPickupRange` 에서 줍는 즉시 적용한다. 층을 옮기거나 새 런이면 지운다
- **파란 하트**: 주우면 `Player::shield` 가 1 오르고 `combat.json` `drops.maxShield` 에서 멈춘다. 방어막이 가득 차면 파란 하트는 끌려오지도 주워지지도 않고 그 자리에 남는다. 받는 피해는 방어막에서 먼저 빼고 남은 만큼 체력에서 뺀다(`ApplyPlayerDamage`). 방어막은 층을 넘어가도 남는다
- **강화 구슬**: 한 번에 하나만 걸리고(`Player::orb`), 새로 주우면 바꿔 건다. 공격 구슬은 `PlayerAttackPower()` 에 `drops.orbAttackBonus` 를 더하고(근접·회전 베기·검기와 `PlayerAttackDamage()` 가 이 값을 쓴다), 속도 구슬은 `PlayerMoveSpeed()` 에 `drops.orbSpeedScale` 을 곱한다. 주운 방이 아닌 방을 클리어하면(`OnRoomCleared`) 꺼진다. 층을 옮기면 주운 방 기록을 지워 그 층의 첫 클리어에 꺼진다
- **방 클리어 훅** (`OnRoomCleared`): `UnlockDoors` 와 디버그 강제 클리어가 부른다. 게임 모드에 `RoomCleared` 를 알리고 강화 구슬 만료를 본다
- **스크립트 쪽**: `Common.loom` 의 `SpawnHeartOrShield(pos)` 는 체력이 가득 차 있으면 `SpawnDrop(DropKind.ShieldHeart, ...)` 를, 아니면 하트를 놓는다. `CombatRoom.loom` 의 방 보상과 `StandardMode.loom` 의 부서지는 오브젝트 하트가 이것을 쓴다. `Mob.loom` 의 `Dead` 상태는 `_orbDropChance` 확률로 공격·속도 구슬 중 하나를 반반으로 떨어뜨린다(`enemies.json` `fields` 로 적마다 덮어쓴다)
- **HUD**: 빨간 하트 뒤에 방어막만큼 파란 하트를 잇고, 강화 구슬이 걸려 있으면 하트 줄 오른쪽에 그 구슬 아이콘을 띄운다

### 상점·골드 (`WorldShop.cpp`)

- **상점 방 배정**: 보스·보물·보상 전투 방을 정한 뒤 다음 난수로, 보상이 아닌 전투 방 하나(깊이 2 이상을 먼저)를 `RoomType::Shop` 으로 바꾼다. `shop` 템플릿이 하나도 없으면 상점을 두지 않으며, 다른 방 배정은 상점이 있든 없든 같다. 상점 방은 처음부터 클리어 상태라 문이 잠기지 않는다
- **진열대**: 템플릿의 `$` 를 읽는 순서(위 줄부터, 왼쪽부터)가 진열대 번호(0 부터)다. `Data/shop.json` 의 `items` 중 `shelf` 가 그 번호인 물건을 층·방 시드로 섞어 하나 올리고, 해당 물건이 없는 번호는 유물 진열대로 가지지 않았고 다른 진열대에 없는 유물을 올린다. 물건의 `price` 와 유물의 `relicPrice` 는 1층 가격이고, `ShopPriceOnFloor` 가 한 층 오를 때마다 `floorPriceStep` 비율씩 올려 반올림한다. 진열한 유물을 다른 경로로 얻으면 다른 유물로 바꾸고, 남은 유물이 없으면 팔린 것으로 둔다. 핫 리로드해도 팔린 진열대는 팔린 채다
- **사기** (`BuyShopItem`): 팔린 진열대는 `SoldOut`, 골드가 모자라면 `NotEnoughGold`, 유물 슬롯이 가득 차면 `CannotCarry` 를 돌려주고 아무것도 바꾸지 않는다. 사면 골드를 빼고 진열대를 팔린 것으로 표시한다. 물건 효과는 `shop.json` 의 `maxHp`(최대 체력 증가)·`heal`(회복)·`guardStamina`(가드 스태미나 최대치 증가)·`shield`(파란 하트, `combat.json` 의 `drops.maxShield` 에서 멈춤)·`rollCooldownScale`(체급 강화와 같은 구르기 쿨타임 배율에 곱함, 런 끝까지 남음) 필드다. 진열대 앞 안내는 물건 이름 뒤에 `DescribeShopItem` 효과 문구를 붙인다
- **골드**: `Mob`·`Boss` 의 `Dead` 상태가 `DropGold(_goldDrop)` 을 부른다(`_goldDrop` 은 `enemies.json` 의 `fields` 로 적마다 덮어쓴다). 닢마다 바닥 픽업 하나이고, 플레이어가 `kGoldMagnetRange` 안에 오면 끌려와 `kGoldPickupRange` 에서 줍는다
- **경제 불변식** (`Game/shop_economy`): 골드는 잡몹·보스의 `_goldDrop` 과 부서지는 타일에서만 나온다. 시드 평균으로 첫 상점보다 얕은 방에서 버는 골드는 그 상점의 가장 싼 진열대 값 이상이고, 한 층을 다 돌아 버는 골드는 그 층 진열대 값 합보다 적으며, 1층을 다 돌고 2층 첫 상점까지 모은 골드는 2층 유물 값 이상이어야 한다. 가격을 바꾸면 이 테스트로 확인한다
- **상인**: 상점 방에 들어갈 때 `N` 자리에 `Shopkeeper.loom` 인스턴스를 띄우고 방을 나가면 지운다. 플레이어와 겹치면 플레이어를 밀어낸다. A 를 누르면 진열대 근처에서는 방의 첫 상인에게 `Browse(slot)` 을, 아니면 `kNpcTalkRange` 안의 가장 가까운 상인에게 `Talk` 를 보낸다

### 런 결과 화면 (`WorldRun.cpp`)

- **통계** (`RunStats`): `kills`(체력을 0 으로 만든 적 피격 수), `parries`(패링 성공 수), `ticks`(Playing 상태로 돈 월드 틱, 일시정지 중에는 월드가 돌지 않아 세지 않는다)다. `NewRun`·`RetryRun` 이 지운다. 화면에는 도달 층, 처치 수, 패링 수, 플레이 시간(분:초), 가진 유물 아이콘, 받은 영혼 조각과 합계를 띄운다
- **고르기** (`StepEndMenu`): 재시작 대기(`kRunEndRestartDelayTicks`)가 끝나면 새로 누른 방향 입력마다 `RetrySeed`(같은 시드 재도전)와 `NewSeed`(다음 시드)를 오가고 A 로 시작한다. 처음 고른 쪽은 `NewSeed` 다. 런이 끝날 때 누르고 있던 방향은 한 번 뗀 뒤부터 받는다. R 은 언제나 다음 시드로 다시 시작한다. 창 루프는 런이 끝난 동안 입력을 `StepEndMenu` 로만 넘긴다
- **재도전** (`RetryRun`): 보상 풀은 끝난 런의 해금 목록(`runUnlocks_`)으로 만들고 해금 제단을 두지 않는다. 그 사이 메타 진행에서 더 해금했어도 같은 런이 나온다. `runUnlocks_` 는 새 런이면 메타 진행의 해금 목록을 복사하고 제단에서 해금할 때 함께 늘며, 보상 풀(`IsUnlocked`)은 이것만 본다

### 저주 제단 (`WorldRewards.cpp`, `Scripts/Objects/CurseAltar.loom`)

- **설정** (`Data/curse.json`): `hpCost`(바칠 최대 체력, 1 이상), `gold`(1층 값, 0 이면 골드를 내놓지 않음), `relics`(내놓을 유물 후보)다. 없는 유물, 빈 ID·중복 ID 는 로드 오류다. `relics` 가 비면 제단을 두지 않는다
- **자리**: 2층부터 층마다 시작 방 정해진 자리에 하나 놓는다(`PopulateCurseAltar`). 바닥이 아닌 자리면 그 층에는 없다. 한 번 쓰면 꺼진 제단으로 남는다
- **내놓는 것**: 유물은 층 시드로 섞은 `relics` 순서(`CurseAltar::relicOrder`)에서 가지지 않았고 해금한 첫째다(`CurseRelicOffer`). 다른 경로로 그 유물을 얻으면 다음 것을 내놓는다. 골드는 `gold` 를 `ShopPriceOnFloor` 로 올린 값이다(`CurseGoldOffer`)
- **바치기**: 제단 앞에서 A 를 누르면 `CurseAltar.loom` 에 `Offer` 를 보내고, 스크립트가 유물·골드·`Leave` 를 묻는다. 받을 수 없는 쪽(내놓은 것이 없거나 유물 슬롯이 가득 참)은 선택지에서 숨는다. `AcceptCurse` 는 최대 체력이 `hpCost` 이하면 `TooWeak`, 내놓은 것이 없거나 쓴 제단이면 `Unavailable`, 유물 슬롯이 가득 차면 `CannotCarry` 를 돌려주고 아무것도 바꾸지 않는다. 받으면 최대 체력을 먼저 빼고(체력은 새 최대치로 자른다) 유물이나 골드를 준 뒤 제단을 끈다. 최대 체력이 모자라면 스크립트는 선택지 없이 거절 대사만 한다
- **화면**: 제단 위에 내놓는 유물(없으면 금화), 아래에 하트와 바칠 체력을 띄운다. 안내는 `A: Blood altar (-<hpCost> max heart)` 다
- **불변식** (`Game/curse_altar`): 1층에는 없고, 같은 시드면 같은 유물을 내놓으며, 골드는 같은 층 상점 유물 값보다 싸야 한다. 값을 바꾸면 이 테스트로 확인한다

### 메타 성장 (`WorldRewards.cpp`, `MetaProgress.*`, `Scripts/Objects/Altar.loom`)

영구 스탯은 오르지 않는다. 런 사이에 남는 것은 영혼 조각과 해금 목록뿐이고, 해금은 보상 풀에 유물·무기·스킬을 더하기만 한다.

- **해금 목록** (`Data/unlocks.json`): `shardsPerRoom`·`shardsPerBoss` 와 `unlocks` 배열이다. 항목은 `id`(유물·무기·스킬 ID), `kind`(`relic`·`weapon`·`skill`), `cost`(영혼 조각, 1 이상)다. 목록에 있는 ID 는 해금하기 전까지 어느 보상 풀(보물 방·보상 전투 방 받침대, 보스 보상 묶음, 상점 유물 진열대, 시작 방 무기 거치대)에도 나오지 않고, 목록에 없는 것은 처음부터 열려 있다. 없는 ID, 중복, 알 수 없는 `kind`, 기본 무기·기본 스킬(`combat.json` 의 `defaultWeapon`·`defaultSkill`)은 로드 오류다
- **영혼 조각**: 런이 끝나면(사망 또는 클리어) `RunShards()`(클리어한 전투 방 수 x `shardsPerRoom` + 잡은 보스 수 x `shardsPerBoss`)를 가진 조각에 더한다(`AwardRunShards`). R 로 런 도중에 다시 시작하면 받지 않는다. 사망·클리어 화면에 받은 조각과 합계를 띄운다
- **해금 제단**: 1층 시작 방에만 있고, 시작 방을 처음 떠나면 사라져 그 런에서는 다시 나오지 않는다. 정해진 제단 자리 둘에 아직 해금하지 않은 항목을 데이터 순서대로 올린다(바닥이 아닌 자리는 건너뛴다). 제단이 있는 방에 들어가면 `Altar.loom` 인스턴스를 하나 띄우고 방을 나가면 지운다
- **해금하기**: 제단 앞에서 A 를 누르면 `Altar.loom` 에 `Offer(제단 번호)` 를 보내고, 스크립트가 값과 가진 조각을 말한 뒤 `Unlock`/`Leave` 를 묻는다. 영구 화폐라 확인 없이 사지 않는다. `UnlockAtAltar` 는 조각이 모자라면 `NotEnoughShards` 를 돌려주고 아무것도 바꾸지 않는다. 해금하면 조각을 빼고 해금 목록에 더한 뒤 1층 보상 풀(받침대·상점·시작 방 무기 거치대)과 제단을 다시 만든다. 그래서 한 런의 풀은 (시드, 시작 방을 떠날 때의 해금 목록)으로 정해진다
- **저장** (`progress.txt`): `Main.cpp` 가 시작할 때 읽어 `SetMetaProgress` 로 넘기고, `ConsumeMetaChanged()` 가 참이면(조각을 받았거나 해금했을 때) `WriteSaveFile` 로 쓴다. 형식은 줄마다 `key=value` 이고 `version`, `shards`, 해금마다 `unlock=<id>` 한 줄이다(`SerializeMetaProgress`). 읽을 때(`ParseMetaProgress`) 모르는 키, `=` 없는 줄, 숫자가 아닌 조각, 빈 ID·중복 ID 는 건너뛰고 음수 조각은 0 으로 둔다
- **HUD·안내**: 제단이 있는 동안 HUD 의 골드 자리에 영혼 조각 수를 띄운다. 제단 위에 해금할 것의 아이콘을, 아래에 값을 띄우고 값은 가진 조각으로 살 수 있으면 보라, 아니면 회색이다. 제단 앞 안내는 `A: Unlock <이름> (<값> shards)` 다
- **불변식** (`Game/meta_unlocks`): 잠긴 ID 는 어느 풀에도 나오지 않고, 제단에서 해금한 뒤의 1층 풀은 같은 시드·같은 해금 목록으로 시작한 새 런의 풀과 같다. 시드 평균으로 1층을 보스까지 다 돌아 받는 조각은 목록 첫 항목의 값 이상이고, 세 층을 다 돈 런 한 번으로 받는 조각은 전체 해금 값의 합보다 적어야 한다. 값을 바꾸면 이 테스트로 확인한다

### 대화창 (`WorldShop.cpp`)

`WaitSay`·`WaitChoose` 를 게임에 건 것이다. 시그니처, 선택지 숨기기, 대화 스크립트 짜는 법은 [`dialogue.md`](dialogue.md) 를 따른다. 글자는 raylib 기본 글꼴이라 대사는 영어(ASCII)로 쓴다.

- **대화창은 하나다.** 화면 아래에 말하는 이 이름표와 대사 상자를 그린다. `WaitSay` 는 대사를 갈고, `WaitChoose` 는 직전 대사를 둔 채 그 위 오른쪽에 선택지 상자를 띄운다
- **대사는 한 틱에 한 글자(UTF-8 코드포인트)씩 나온다.** 다 나오기 전에 A 를 누르면 한 번에 다 보이고, 다 나온 뒤 A 를 누르면 넘긴다
- **선택지는 위아래로 고른다.** 커서는 처음 보이는 선택지에서 시작하고 숨긴 선택지를 건너뛰며 끝에서 반대쪽 끝으로 돈다. 대화창이 뜬 틱에 누르고 있던 방향은 무시하고 다음 방향 입력부터 움직인다. A 로 고른다
- **터치 조작은 대화창이 떠 있는 동안 숨는다.** 일시정지가 아닐 때 터치 탭 모드(`AppHooks::touchTapMode`)를 켜서 일시정지 버튼만 남기고, 화면 어디를 탭해도 A 다. 선택지가 떠 있으면 탭한 줄로 바로 답하고 선택지 상자 밖 탭은 버린다(`DialogueLayout.h` 의 `ApplyDialogueTap`). 줄 자리는 그리기와 같은 `ComputeDialogueLayout` 으로 정한다
- **답한 대화창은 그 틱 끝에 닫힌다.** 같은 틱에 스크립트가 다음 `WaitSay`·`WaitChoose` 를 부르면 닫지 않고 그대로 이어진다
- **다른 질문에 밀려나면 끝난다.** 다른 트랙이 대화창을 열면 먼저 기다리던 `WaitSay` 는 끝나고 `WaitChoose` 는 `-1` 을 돌려준다
- **말하던 트랙이 끊기면 대화창이 닫힌다.** 상태 전환이나 상인 인스턴스 제거(방을 나갈 때)로 트랙이 끊기면 그 트랙이 연 대화창만 닫는다
- **대화창이 떠 있는 동안 플레이어 입력은 대화창만 받는다.** 플레이어는 멈추고 월드 틱은 그대로 돈다. 하단 로그 줄과 줍기 안내는 숨긴다

### 데이터 파일 (`GameData.*`)

`Data/*.json` 은 파일 이름으로 종류를 가려 `Loom/Json.h`([`architecture.md`](architecture.md) 데이터 읽기)로 읽는다. 목록에 없는 이름은 무시한다.

- 월드는 데이터 폴더 전체를 내장 기본값(`GameData::BuiltinDefaults`)에서 새로 읽어 모두 성공했을 때만 바꾼다. 실패하면(핫 리로드 포함) 이전 데이터를 그대로 쓴다
- 모르는 키는 건너뛰고, 빠진 키는 정의 구조체의 기본값(`combat.json` 은 내장 기본값)을 쓴다
- 정수 필드는 정수 리터럴만 받고(`3.0`·`1e3` 은 오류), 실수 필드는 정수 리터럴도 받는다. `enemies.json` 의 `fields` 는 값을 쓴 모양(불리언·정수 리터럴·그 밖의 숫자)이 덮어쓸 타입이다
- 문법 오류는 `파일: 줄:칸: 까닭`, 종류 오류는 `파일: [3].fields._x: 까닭` 이다. 필수·범위·중복 검사는 파일마다 정한 문구를 쓴다

### 방 템플릿 (`Game/TopView/Rooms/*.txt`)

파일명 접두사(`start`·`combat`·`treasure`·`boss`·`shop`)로 방 유형을 구분한다. 그 앞에 `f2_`·`f3_` 를 붙이면 그 층 전용 방이고, 붙이지 않은 전투·보스 방은 1층, 시작·보물·상점 방은 모든 층에서 쓴다. 크기는 가로 20~40·세로 10~20 의 짝수이며, 외곽 `#` 테두리와 각 변 가운데 두 칸 문 앞 통로 비움을 검증한다. 방 파일을 고치면 데스크톱은 저절로, 그 밖에는 `F5` 로 핫 리로드된다.

| 문자 | 의미 |
|---|---|
| `.` | 바닥 |
| `#` | 벽 |
| `O` | 기둥 |
| `^` | 가시 함정 |
| `~` | 물(지나가면 느려진다) |
| `*` | 용암(밟으면 피해를 입는다) |
| `u` | 항아리(막지만 부서진다) |
| `%` | 해골 더미(막지만 부서진다) |
| `@` | 플레이어 시작 지점 |
| `E` | 적 스폰 지점 |
| `B` | 보스 스폰 지점 |
| `P` | 유물 받침대 |
| `N` | 상인(상점 방 전용, 정확히 1개) |
| `$` | 상점 진열대(상점 방 전용, 1~3개) |

### 호스트 바인딩 (`game::World`)

| 이름 | 종류 | 하는 일 |
|---|---|---|
| `obj.Pos` | `object` 속성 | 액터(플레이어·적)의 위치(`vec2`, 월드 픽셀). `self.Pos` 로 읽는다. 유효하지 않은 핸들이면 런타임 오류 |
| `obj.MaxHp` / `obj.Speed` / `obj.Damage` / `obj.Facing` | `object` 속성 | 액터의 최대 체력·기본 이속(px/s)·기본 공격력·바라보는 방향(`vec2`). 유효하지 않은 핸들이면 런타임 오류 |
| `obj.IsAlive` | `object` 속성 | 대상 오브젝트 핸들이 아직 살아 있는지 돌려준다 |
| `obj.IsStunned` | `object` 속성 | 액터가 기절 중인지(`stunTicks > 0`) 돌려준다. 스크립트의 기절·그로기 상태가 이것이 꺼질 때까지 기다린다. 유효하지 않은 핸들이면 런타임 오류 |
| `obj.Send(fmt, ...)` | `object` 메서드 | 대상 오브젝트에 이벤트를 보낸다. 대상이 사라졌으면 `false` |
| `PlayerPos()` | 함수 | 플레이어 위치(`vec2`, 월드 픽셀) |
| `WaitMoveTo(target, speed)` | 멈추는 함수 | 목표 위치(`vec2`)까지 `speed`(px/s)로 이동한다. 도착하거나 적이 사라지거나 죽으면 끝나고, 상태 전환 등으로 끊기면 `onCancel` 로 이동을 멈춘다 |
| `MoveTowardPlayer(speed)` | 함수 | 한 틱 동안 플레이어 쪽으로 이동 속도(px/s)를 준다. 벽·기둥에 가려지면 BFS 거리장으로 모서리를 우회한다 |
| `MoveDir(dir, speed)` | 함수 | 한 틱 동안 지정 방향으로 이동 속도(px/s)를 준다 |
| `WaitDash(dir, speed, ticks, damage, unparryable)` | 멈추는 함수 | 지정 방향으로 `speed`(px/s)로 `ticks` 틱 동안 돌진하며 플레이어 접촉 시 가드·패링·피격 판정을 수행한다. 보스가 기둥에 부딪히면 기둥을 파괴하고 기절(`knockback.pillarCrashStunTicks`)시킨 뒤 `PillarCrash` 를 보낸다 |
| `StopMove()` | 함수 | 이동 목표와 속도를 지운다 |
| `TelegraphKind` | 호스트 `enum` | 공격 예고 종류(`None`, `Normal`, `Unparryable`) |
| `SetTelegraph(kind, ticks)` | 함수 | 공격 예고 표시(`TelegraphKind`)와 예고 길이(틱, 모르면 0)를 설정한다. 종류가 바뀔 때 진행 틱을 0 으로 되돌린다 |
| `MeleeAttack(range, damage, unparryable)` | 함수 | 사거리(`range`, px) 안에 플레이어가 있으면 가드·패링·피격 판정을 수행한다. 연출용으로 플레이어 쪽 방향·사거리·패링 가능 여부를 `strike` 에 남긴다 |
| `FireProjectile(dir, speed, damage)` | 함수 | 적 위치에서 `dir` 방향으로 `speed`(px/s)의 적 투사체를 발사한다 |
| `SetDead()` | 함수 | 적을 사망 상태로 표시한다 |
| `SpikeState` | 호스트 `enum` | 가시 함정 단계(`Retracted`, `Warning`, `Active`). C++ `SpikePhase` 와 단일 원본으로 동기화한다 |
| `SetSpikeState(state)` | 함수 | 가시 함정 상태(`SpikeState`)를 설정한다 |
| `LockDoors()` / `UnlockDoors()` | 함수 | 현재 방 문을 잠그거나 해제한다 |
| `SpawnRoomEnemies()` | 함수 | 현재 방 스폰 지점에 깊이(`depth`)·개수 기반 프리셋으로 적을 스폰하고 기사-궁수 `_ally` 를 연결한다 |
| `SetBossPhase(phase)` | 함수 | 보스의 현재 페이즈 표시를 갱신한다 |
| `FireSpread(dir, count, spreadDeg, speed, damage)` | 함수 | 지정 방향 중심 부채꼴(`spreadDeg` 도)로 `speed`(px/s)의 적 투사체 여러 발을 발사한다 |
| `MarkFloorCleared()` | 함수 | 보스 층 클리어를 처리한다. 마지막 층이면 승리로, 아니면 계단을 열고 하트 2개와 스킬·무기·체급 받침대 묶음(셋 중 하나)을 놓는다. 디버그 강제 클리어도 같은 경로를 쓴다 |
| `AliveEnemyCount()` | 함수 | 현재 방에 살아 있는 적 수를 돌려준다 |
| `Log(fmt, ...)` | 함수 | 하단 로그 줄에 포맷된 메시지를 남긴다 |
| `RoomKind` | 호스트 `enum` | 방 종류(`Start`, `Combat`, `Treasure`, `Boss`, `Shop`) |
| `SpawnEnemy(id, pos)` | 함수 | `Data/enemies.json` 정의 ID로 적을 스폰하고 핸들을 돌려준다. 벽 안 좌표면 가까운 빈 칸으로 옮긴다 |
| `RoomKindCurrent()` / `RoomDepth()` / `IsRewardRoom()` | 함수 | 현재 방 종류·깊이·보상 방 여부를 조회한다 |
| `PlayerAttackDamage()` | 함수 | 플레이어 공격력(공격 구슬 보너스 포함)을 돌려준다 |
| `RoomSpawnCount()` / `RoomSpawnPos(i)` | 함수 | 현재 방 일반 적 스폰 지점 개수와 좌표를 조회한다 |
| `RoomBossSpawnCount()` / `RoomBossSpawnPos(i)` | 함수 | 현재 방 보스 스폰 지점 개수와 좌표를 조회한다. 번호가 범위 밖이면 방 가운데 근처 좌표를 돌려준다 |
| `SetPlayerStats(maxHp, hp, atk, speed)` | 함수 | 양수 인자에 한해 플레이어 기본 스탯을 설정한다. `speed` 는 px/s |
| `GrantRelicById(id)` | 함수 | `Data/relics.json` ID로 유물을 지급한다 |
| `SpawnHeart(pos)` | 함수 | 현재 방 지정 위치에 하트 픽업을 생성한다 |
| `DropKind` | 호스트 `enum` | 드랍 아이템 종류(`ShieldHeart`, `AttackOrb`, `SpeedOrb`) |
| `SpawnDrop(kind, pos)` / `PlayerShield()` | 함수 | 현재 방 지정 위치에 드랍 픽업 생성, 플레이어 방어막(파란 하트) 수 조회 |
| `PlayerFlag` / `PlayerMod` | 호스트 `enum` | 플레이어 플래그(`SpikeImmune`, `WaterImmune`, `LavaImmune`)와 누적 보정치(`EnemySpikeDamageBonus`, `KnockbackScaleBonus`, `WallSlamDamageBonus`, `RollCooldownScale`, `SkillCooldownScale`) |
| `SetPlayerFlag(flag, enabled)` / `AddPlayerMod(mod, delta)` | 함수 | 유물 스크립트의 `enter` 에서 플레이어 플래그와 보정치를 건다 |
| `PlayerFacing()` / `HealPlayer(n)` / `GrantParryCounter()` | 함수 | 플레이어 바라보기 벡터 조회, 체력 회복, 패링 카운터 버프 부여 |
| `PlayerShockwave(r, dmg, kb)` / `FirePlayerProjectile(pos, dir, speed, dmg)` / `DashPlayer(dir, dist)` | 함수 | 플레이어 주변 반경 `r`(px) 충격파(`kb` 는 넉백 속도 px/s), `speed`(px/s) 플레이어 투사체 발사, `dist`(px)만큼 방향 돌진 이동 |
| `EquipSkill(id)` | 함수 | `Data/skills.json` ID로 액티브 스킬을 장착한다 |
| `CanAttack()` / `CanRoll()` / `CanPlayerSkill()` / `CanGuardCancel()` | 함수 | 액터의 공격·구르기·스킬·가드 캔슬 가능 여부를 조회한다 |
| `TryPlayerInteract()` | 함수 | 주변 유물·스킬·무기 받침대 줍기, 해금·저주 제단 확인 대화, 계단 이동, 상점 진열대 흥정·상인 말 걸기를 시도한다 |
| `SetMoveScale(scale)` / `SetLockFacing(locked)` | 함수 | 액터 이동 속도 배율과 바라보기 고정을 제어한다 |
| `PlayerBeginAttack(cd, vis)` / `BeginGuard()` / `EndGuard()` / `RegenGuardStamina()` | 함수 | 플레이어 공격 시작, 액터 가드/패링 시작·종료, 가드 스태미나 회복을 처리한다 |
| `IsAttackHeld()` / `BeginCharge()` / `EndCharge()` / `IsChargeReady()` | 함수 | A 홀드 여부 조회, 차지 시작(이동 `charge.moveSpeedScale` 배·바라보기 고정)·종료, 차지 완료 여부. 차지는 히트스톱이 아닌 틱마다 차고 `charge.ticks` 에 닿는 틱에 `ChargeReady` 효과음을 낸다 |
| `WaitSpinAttack()` | 멈추는 함수 | 회전 베기를 열고(새 스윙 번호, 플레이어 중심 반경 `charge.spinRadius`, 피해 `charge.spinDamageScale` 배) `charge.spinTicks` 동안 판정을 유지한 뒤 끝난다. 끊기면 판정도 끝낸다 |
| `WeaponCooldownTicks()` | 함수 | 장착 무기의 공격 쿨타임(`weapons.json` `cooldownTicks`, 정의가 없으면 `combat.json` `attackCooldownTicks`). 무기 스크립트가 `PlayerBeginAttack` 에 넘긴다 |
| `BeginRoll()` / `EndRoll()` / `WaitRoll()` / `PlayerCastSkill()` / `WaitGuardBreak()` | 함수 | 액터 구르기 시작·종료·대기, 스킬 시전, 가드 브레이크 대기를 처리한다. 플레이어 구르기는 다 굴렀을 때도, `EndRoll`·`WaitRoll` 취소로 끊겼을 때도 구르기 쿨타임을 받는다 |
| `WaitSay(speaker, fmt, ...)` | 멈추는 함수 | 대화창에 말하는 이와 포맷된 대사를 띄우고 플레이어가 넘길 때까지 멈춘다. 다른 질문이 대화창을 차지하면 기다리지 않고 끝난다 |
| `WaitChoose(options...)` | 멈추는 함수 | 선택지를 띄우고 고른 선택지의 인자 자리(0 부터)를 돌려준다. 빈 문자열은 숨긴 선택지이고 모두 숨기면 런타임 오류, 다른 질문에 밀려나면 `-1` |
| `PlayerGold()` / `SpawnGold(pos, amount)` / `DropGold(amount)` | 함수 | 플레이어 골드 조회, 지정 위치에 골드 픽업 생성, 적 자신의 위치에 골드 생성 |
| `ShopShelfCount()` / `ShopItemName(slot)` / `ShopItemPrice(slot)` / `IsShopItemSold(slot)` | 함수 | 현재 방 진열대 수와 진열대별 이름·가격·팔림 여부. 없는 번호는 팔린 것으로 본다 |
| `ShopItemLabel(slot)` | 함수 | 선택지에 바로 넘기는 `"이름 - 가격G"`. 없거나 팔린 진열대는 빈 문자열(숨긴 선택지) |
| `BuyResult` | 호스트 `enum` | 사기 결과(`Bought`, `NotEnoughGold`, `SoldOut`, `CannotCarry`) |
| `BuyShopItem(slot)` | 함수 | 현재 방 진열대 물건을 사고 `BuyResult` 를 돌려준다 |
| `UnlockAltarName(index)` / `UnlockAltarCost(index)` / `MetaShards()` | 함수 | 해금 제단 번호별 이름·값(없는 번호는 빈 문자열·0), 가진 영혼 조각 |
| `UnlockResult` | 호스트 `enum` | 해금 결과(`Unlocked`, `NotEnoughShards`, `NotAvailable`) |
| `UnlockAltar(index)` | 함수 | 그 제단의 해금을 사고 `UnlockResult` 를 돌려준다. 해금하면 제단 목록을 다시 만들어 번호가 바뀌므로 이름·값은 그 전에 읽는다 |
| `CurseHpCost()` / `CursePayable()` | 함수 | 저주 제단에 바칠 최대 체력, 지금 바칠 수 있는지(최대 체력이 그보다 큰지) |
| `CurseChoice` / `CurseResult` | 호스트 `enum` | 받을 것(`Relic`, `Gold`)과 결과(`Accepted`, `TooWeak`, `Unavailable`, `CannotCarry`) |
| `CurseOfferLabel(choice)` | 함수 | 선택지에 바로 넘기는 유물 이름·`"N gold"`. 받을 수 없으면 빈 문자열(숨긴 선택지) |
| `AcceptCurse(choice)` | 함수 | 최대 체력을 바치고 고른 것을 받아 `CurseResult` 를 돌려준다 |

### 스크립트 자리

`Scripts/` 는 종류별 하위 폴더에 스크립트를 두고, 여러 종류가 같이 쓰는 파일은 `Scripts/` 바로 아래에 둔다. 폴더는 묶음일 뿐이라 이름 찾기와 스크립트 이름(`script X`)에 영향이 없다.

| 자리 | 스크립트 |
|---|---|
| `Scripts/` | 공용(`Common.loom`, 일반 적 바탕 `Mob`, 보스 바탕 `Boss`) |
| `Scripts/Player/` | `Player` 와 무기별 상속(`PlayerSword`·`PlayerSpear`·`PlayerBow`·`PlayerGreatsword`·`PlayerBuckler`) |
| `Scripts/Enemies/` | 일반 적(`Mob` 상속) |
| `Scripts/Bosses/` | 보스(`Boss` 상속) |
| `Scripts/Relics/` | 유물(`Relic*`) |
| `Scripts/Skills/` | 액티브 스킬(`Skill*`) |
| `Scripts/Rooms/` | 방 연출과 지형(`CombatRoom`, 그것을 상속해 적 스폰·보상만 바꾸는 `BossRoom`, `SpikeTrap`) |
| `Scripts/Objects/` | 제단과 상인(`Altar`·`CurseAltar`·`Shopkeeper`) |
| `Scripts/Modes/` | 게임 모드(`StandardMode`) |

### 공용 스크립트 (`Scripts/Common.loom`, `Scripts/Mob.loom`, `Scripts/Boss.loom`)

일반 적(`Enemy`·`Slime`·`SkeletonArcher`·`SkeletonKnight`·`BogToad`·`SporeMage`·`CinderImp`·`AbyssalWarden`)은 `Mob` 을 상속하고, 보스(`CryptGuardian`·`MireHydra`·`AbyssalLord`)는 `Boss` 를 상속한다. 둘 다 `Dead` 에서 `_goldDrop` 만큼 골드를 떨어뜨린다.

- **`Mob`**: 피격 경직(`Stagger`)·패링 기절(`Stunned`)·사망(`Dead`) 상태와 `Hit`·`Died`·`Parried` 반응을 갖는다. `Stunned` 는 C++ 기절이 끝날 때까지(`self.IsStunned`) 서 있고, `Hit` 을 버려 기절 중에 맞아도 기절이 짧아지지 않는다. 근접 공격 한 바퀴 `MeleeRound(telegraph, range, dmg, unparryable, recovery)`(예고, 한 번 치기, 후딜, `Chase` 복귀)와 거리 맞추기 한 틱 `KeepDistance(near, far)`(가까우면 물러나고 멀면 다가가며 그 사이면 `true`)를 준다
- **`Boss`**: `Hit` 을 받지 않는다. 골격을 모두 갖고 자손은 패턴 함수만 덮어쓴다. `Phase1` 은 `watch` 로 체력 절반 이하를 지켜보며 `RunPhase1()` 을 돌리다 끊기면 `Phase2Intro`(`_enraged` 를 켜고 페이즈 표시·로그·예고)로 간다. `Phase2` 는 `Phase2Assault()`·`Phase2Barrage()` 두 `track` 을 함께 돌리고 둘 다 끝나면 `_phase2RestTicks` 뒤 다시 돈다. 그로기(`Groggy` 패링, `PillarGroggy` 기둥 충돌)는 C++ 기절이 끝날 때까지 서 있고, 끝나면 `_enraged` 면 `Phase2`, 아니면 `Phase1` 로 돌아가고, 그사이 체력이 절반 이하가 됐으면 `Phase1` 의 `watch` 가 곧바로 `Phase2Intro` 로 넘긴다. 공용 필드는 `_dashSpeed`·`_shotSpeed`·`_shotDamage`(탄 피해, 근접·돌진은 `self.Damage`)다

| 함수 | 하는 일 |
|---|---|
| `IsWithin(dist, range)` / `IsBeyond(dist, range)` / `IsHalfHp(hp, maxHp)` | 거리·체력 절반 비교 |
| `Telegraph(ticks, unparryable)` | 공격 예고 표시(`unparryable` 이면 패링 불가)를 `ticks` 틱 동안 켰다가 끈다. 끄는 것은 `defer` 라서 도중에 끊겨도 꺼진다 |
| `TelegraphedMelee(ticks, range, dmg, unparryable)` | 예고 뒤 근접 판정 한 번 |
| `ChaseFor(ticks, speed)` / `DashToward(fromPos, speed, ticks, dmg, unparryable)` | 일정 틱 동안 추적 및 플레이어 방향 돌진. 호스트가 추적 속도를 틱마다 지우고 이동 대기(`WaitMoveTo`·`WaitDash`)는 끊길 때 목표를 지우므로 스크립트가 따로 `StopMove` 하지 않는다 |
| `SpawnHeartOrShield(pos)` | 체력이 가득 차 있으면 파란 하트, 아니면 하트를 놓는다 |

### 디버그 UI 탭 (`DebugUi.*`)

`game::DebugUi` 가 `framework::DebugUi` 를 갖고 `World` 를 게임 탭에 넘기며, 캔버스 클릭 배치를 맡는다. 패널 셸·공통 Loom / Time 탭·입력 규칙은 [`debug_ui.md`](debug_ui.md) 다.

| 탭 | 기능 |
|---|---|
| **Player** | 무적(God Mode, 적 공격·가드 브레이크·용암·가시 피해를 모두 막는다), HP/MaxHP 조절·풀회복, 스태미나·스킬·구르기 쿨타임 무시(No Cooldown), 패링 카운터 버프 부여, 플레이어 스크립트 상태·위치·스탯 |
| **Gear** | 무기 교체(`Data/weapons.json`), 스킬 교체(`Data/skills.json`), 체급 강화 바로 적용(`Data/upgrades.json`), 유물 개별 토글·전체 해제(`Data/relics.json`). 제거하면 그 유물 스크립트를 없애고 남은 유물 효과를 다시 건다 |
| **Combat** | 적/보스(`Data/enemies.json`)를 플레이어 앞 안전 위치(벽·기둥 회피)에 소환, `Click to Spawn` 을 켜면 캔버스 클릭 타일에 배치(`Canvas::ScreenToCanvas` + 카메라 오프셋), 살아 있는 적 수, 전체 처치, 문 잠금/해제, 방 강제 클리어(방 컨트롤러 스크립트를 먼저 없애 스폰·보상이 나오지 않는다. 보스 방이면 계단·보상 또는 승리를 바로 처리한다) |
| **Dungeon** | 층·방·시드·월드 틱 표시, 층 점프(1~`kMaxFloors`, 계단과 같은 경로), 현재 층 방 목록 선택 시 텔레포트, 시드 입력 새 런(`NewRun`) |

### 조작 및 검증

- **조작**(`Controls.h` 의 `ControlBindings` 를 `AppConfig::bindings` 로 넘긴다. F11 만 프레임워크 키다): WASD/화살표/패드 방향 버튼/왼쪽 스틱 이동(8방향 이동, 4방향 바라보기 스냅, 대화 선택지 위아래. 터치는 선택지 줄을 탭한다), 마우스 좌클릭/Space/Z/패드 A 공격(A, 소폭 전진 스텝, 검은 누르고 있으면 차지 후 회전 베기), 마우스 우클릭/X/패드 B 방패 가드·저스트 패링(B), Left Shift/C/Left Ctrl/패드 X·RB 구르기·대시(C), E/V/패드 Y 액티브 스킬(S), M 음소거(프레임워크 공통 옵션이라 `settings.txt` 에 남는다), F11 전체 화면(데스크톱, 공통 옵션), P/ESC/패드 Start/안드로이드 뒤로 가기 일시정지(웹은 탭이 숨으면, 안드로이드는 화면에서 내려가면 저절로 일시정지), R 새 시드 1층 재시작, F5 `Scripts/`·`Rooms/`·`Data/`·`Assets/` 핫 리로드(데스크톱은 파일이 바뀌면 저절로 다시 읽는다. 실패 시 기존 상태 유지), F3 디버그 HUD(적 상태·대기 사유, 사각형 히트박스, `TickStats`, 최근 `TraceHooks` 로그)
- **터치 조작**(안드로이드, 첫 터치 뒤의 웹): 왼쪽 이동 스틱(8방향), 오른쪽 아래 A·B·C·S 버튼, 오른쪽 위 II 일시정지. 안드로이드 뒤로 가기 키도 일시정지다. 일시정지·사망 화면 안내 문구는 터치 버튼 이름으로 바뀐다. 웹을 터치 기기에서 세로로 들면 화면 위쪽에 가로로 돌리라는 안내가 뜬다(`Web/shell.html`)
- **일시정지 화면** (`Main.cpp`, `Renderer.cpp` `DrawPauseMenu`): 가운데 상자에 공통 옵션 줄(프레임워크 설정 화면 `framework::OptionsMenu`, [`architecture.md`](architecture.md) 설정 화면)이 있다. 탑다운은 음량·소리·전체 화면(데스크톱)·정수 배율(`PIXEL PERFECT`)·CRT 다. 위아래로 줄을 고르고 좌우로 값을 바꾸며 A 로도 켜고 끈다. 음량은 칸 막대(음소거 중이면 어둡게), 나머지는 ON/OFF 로 그린다. 바꾸면 바로 적용하고 `settings.txt` 에 남는다. 일시정지할 때마다(앱 전환으로 저절로 멈출 때도) 커서는 맨 위다. 캡처 도구 `pause` 장면으로 화면을 본다
- **부하 시험**: 프로파일러([`profiler.md`](profiler.md), F2·네 손가락 터치)를 켜 두면 스킬 버튼(`Skill`: E·V·패드 Y, 터치 S)이 스킬 대신 지금 방에 부하 시험 적 `kStressSpawn` 마리를 띄운다(`World::SpawnStressEnemies`). 플레이어 둘레 `kStressClearRadius` 밖의 바닥 칸을 왼쪽 위부터 돌아가며 보스가 아닌 적을 `Data/enemies.json` 순서대로 번갈아 띄우고, 한 바퀴를 돌 때마다 칸 안에서 조금씩 비켜 세운다. 방 스크립트·적 상한과 상관없이 띄운다
- **호스트 매니페스트**: `loom_topview --dump-host Game/TopView/host_manifest.json` 으로 호스트 시그니처를 덤프하고 `loom check --host Game/TopView/host_manifest.json Game/TopView/Scripts` 로 게임 빌드 없이 스크립트를 검증한다
- **검증**: `Tests/Game*Tests.cpp` 의 `Game/*` 테스트(`Game/enemy_script`, `Game/combat_melee`, `Game/parry_and_guard`, `Game/stun_sync`, `Game/spike_trap`, `Game/run_lifecycle`, `Game/damage_events_and_relics`, `Game/run_flow`, `Game/boss_reward_choice`, `Game/drop_pickups`, `Game/breakables`, `Game/fast_move`, `Game/shop_buy_through_dialogue`, `Game/shop_item_effects`, `Game/shop_economy`, `Game/meta_unlocks`, `Game/curse_altar`, `Game/run_results`, `Game/minimap_leftovers`, `Game/weapon_variants`, `Game/stress_spawn` 등)가 `game::World` 와 `Dungeon` 을 헤드리스 틱 단위로 확인한다

### 프로파일러 구역

앱 루프 구역 아래에 탑다운이 더하는 구역과 카운터다. 히트스톱 틱에는 `Tick` 아래 구역이 돌지 않는다.

| 자리 | 구역 |
|---|---|
| `Tick` 아래 (`World::Step`) | `Transition`(방 슬라이드 중에는 이것만 돈다), `Player`(입력 이벤트를 보내 그 자리에서 도는 플레이어 스크립트 핸들러, 플레이어 물리, 상인 밀어내기, 근접 스윕, 차지), `Projectiles`, `Script`(모든 스크립트 틱과 그 안의 호스트 호출. 시야가 막힌 적의 길찾기 거리장 갱신도 여기다), `EnemyMove`(넉백·기절·돌진·목표 이동·추적), `Hazards`(가시·용암), `Pickups`(하트·골드·드랍). 타이머 감소·파티클·방 전환 시작은 `Tick` 의 자기 시간이다 |
| `Render` 아래 (`RenderWorld`) | `Room`(슬라이드 중에는 두 방), `Actors`(상인·플레이어·적·투사체), `Particles`, `Hud`(HUD 와 그 위 대화창·보스 체력바·결과·일시정지·오류·디버그 오버레이). 상호작용 안내는 `Render` 의 자기 시간이다 |
| 카운터 (`Main.cpp`) | `enemies`(쓰러지지 않은 적), `projectiles`, `particles`, `script instances`, `script instructions`(틱당 VM 명령) |
