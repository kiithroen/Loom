# 탑다운 샘플

지하묘지 테마의 방 단위 탑다운 던전 액션(로그라이트)이다. 층 생성·전투·패링·상점·메타 해금을 스크립트로 돌려 언어·VM·프레임워크를 검증한다.

코드: `Game/TopView/`(시뮬레이션 `World*.cpp`·`Dungeon.*`·`GameData.*`·`MetaProgress.*`, 창 `Main.cpp`·`Renderer.*`, 캡처 `Capture.cpp`), `Scripts/`·`Data/`·`Rooms/`
테스트: `Tests/TopViewBundle.cpp`(묶음 `dungeon`·`combat`·`progress`·`feel`·`shop`), `Tests/Game*Tests.cpp`. `game::World` 를 헤드리스로 틱 단위로 돌린다

## 화면·아트

- 320×180, 16×16 타일. 위 20px 이 HUD, 아래가 기본 방(20×10 타일) 크기의 방 영역이다. 큰 방은 카메라가 플레이어를 따라가고, 각 변 가운데 2칸 문을 지나면 옆 방으로 슬라이드한다.
- 제한 팔레트(`game::palette`) LDR 캔버스를 CRT 출력(`CrtLook`)으로 늘려 그린다. 글자는 raylib 기본 글꼴이라 문구·대사는 영어로 쓴다.
- 아틀라스(`Assets/atlas.png`)는 `Tools/generate_atlas.py` 가 만든다(왼쪽 위 256×256 은 16×16 셀, 나머지는 `Tools/atlas_fx.py` 의 연출 스프라이트). 영역 표 `AtlasFx.h` 는 생성 파일이다. 연출은 `SpriteAtlas::DrawRegion` 으로만 그리고 사각형·선은 UI 에만 쓴다.
- 방향은 좌우 반전으로 줄인다(주인공 하·상·좌, 적 앞대각·뒤대각, 보스 정면). 적 예고·공격 연출은 그림만 옮기고 판정 위치는 그대로다.
- 그리기 순서(`RenderWorld`): 방, 시체, 산 액터, 몸 위 표시, 투사체, 파티클. 산 액터는 발밑(`y + radius`)이 작은 것부터, 같으면 상인·적·플레이어 순이다.

## 조작과 전투

전투 수치의 원본은 `Data/combat.json`(`섹션.키`)이고 C++ 은 `data_.combat` 만 읽는다. 데이터 없는 헤드리스 월드는 `CombatConfig` 기본값을 쓴다.

- 버튼 배치는 `Controls.h` 다. 8방향 이동·4방향 바라보기, A 공격·상호작용, B 가드·패링, C 구르기, S 스킬(`Data/skills.json`, `Skills/`).
- A: 근처에 줍기·계단·상점이 있으면 그것을, 없으면 공격한다. 근접 판정(`PlayerMeleeBox`)은 `attack.sweepTicks` 동안 틱마다 지금 위치에서 다시 보고 같은 스윙(`attackSerial`)에 맞은 적은 건너뛴다. 체력이 가득 차거나 패링 카운터 중이면 검기도 쏜다(`StandardMode.loom`). 검·대검은 누르고 있으면 차지 뒤 회전 베기다.
- B: 누른 첫 틱에 패링 창(`ParryWindowForDecay`)이 열리고, 연타하면 줄었다가 패링 성공이나 대기로 복구된다. 계속 누르면 정면 가드이고 스태미나가 바닥나면 가드 브레이크다. 패링한 근접 적은 넉백·기절과 `Parried` 를 받고 투사체는 반사된다.
- C: 구르기 앞 구간은 무적이고 끊겨도 쿨타임을 받는다. 패링 불가(`Unparryable`) 공격은 구르기로 피한다.
- 무기(`Data/weapons.json`)는 `Player/Player*.loom` 이 `Player.loom` 을 상속해 공격 상태를 `override` 로 바꾼다. 입력의 기본 처리(가능하면 바로, 아니면 버퍼)는 스크립트 바로 아래 `on` 이고 상태는 다를 때만 바꾼다. 공격 시작은 `StartAttack()` 을 거친다.
- 적 기절 길이의 원본은 C++ `Actor::stunTicks` 하나다(패링 `parryStunTicks`, 기둥 충돌·벽꿍은 `knockback.*`). 기절 동안 C++ 이 이동·공격 호스트 함수를 막고, 스크립트는 길이 없이 `wait until !self.IsStunned` 로 기다린다.
- 적 피격은 체력이 남으면 `Hit(damage)`, 0 이 되면 `Died` 하나만 보낸다. 보스는 `Hit` 을 받지 않는다.
- 플레이어 피해는 모두 `World::ApplyPlayerDamage` 를 거친다. 방어막에서 먼저 빼고, 게임 모드·유물에 `PlayerDamaged`, 0 이면 `Died`(가드 브레이크면 `GuardBroken` 먼저)를 보낸다. 디버그 무적은 이 경로를 막는다.
- 히트스톱 동안 이동·타이머·투사체·스크립트 틱이 멈추고 입력 에지만 버퍼에 쌓인다.
- 한 틱 이동은 반지름 절반 이하 조각으로 나눠 축별로 충돌을 본다. 적 넉백이 막히면 벽꿍이다.
- 흔들림·파티클은 판정에 쓰지 않고 게임 난수와 다른 난수를 쓴다.

## 런과 맵 생성

- 같은 시드·같은 입력이면 같은 런이다. 스크립트 난수는 `World::Reset` 이 `seed ^ kScriptRandomSalt` 로 맞춘다. 결과 화면에서 같은 시드 재도전(`RetryRun`)이나 다음 시드(`NewRun`)를 고른다.
- 층(`GenerateDungeonFloor`, `kMaxFloors` 층): 격자에 방을 붙여 트리를 만들고, 가장 먼 막다른 방이 보스, 남은 막다른 방이 보물, 가장 깊은 전투 방이 보상 전투 방이다. 상점은 그다음 난수로 보상이 아닌 전투 방 하나를 바꾸므로 다른 배정은 상점 유무와 상관없다.
- 방 템플릿(`Rooms/*.txt`): 접두사 `start`·`combat`·`treasure`·`boss`·`shop` 이 유형이고 `f2_`·`f3_` 가 붙으면 그 층 전용, 안 붙은 전투·보스 방은 1층용이다. 가로 20~40·세로 10~20 짝수, 외곽 벽, 문 앞 통로 비움, 유형별 표시를 로드할 때 검사한다.
- 타일 문자: `.` 바닥, `#` 벽, `O` 기둥, `^` 가시, `~` 물, `*` 용암, `u` 항아리, `%` 해골 더미, `@` 시작, `E` 적, `B` 보스, `P` 받침대, `N` 상인(상점 하나), `$` 진열대(상점).
- 적 스폰(`SpawnRoomEnemies`)은 `Data/encounters.json` 에서 층·등급(방 깊이)·슬롯 수가 맞는 변형을 고르고, 그 층 항목이 없으면 1층 것을 쓴다.
- 부서지는 타일(`u`·`%`)은 근접·플레이어 투사체·구르기·벽꿍한 적에 부서져 그 층 동안 바닥으로 남고 게임 모드에 `BreakableBroken(pos)` 를 보낸다.
- 보상: 전투 방은 하트(체력이 가득 차면 파란 하트), 보물·보상 전투 방은 유물 택1, 보스는 스킬·무기·체급 받침대 택1(`choiceGroup`)과 계단이다. 마지막 층 보스는 바로 승리다. 줍기는 유물, 스킬, 무기, 체급, 제단, 계단, 상점 순으로 하나만 한다.
- 상점 진열대 번호는 `$` 를 위 줄부터, 왼쪽부터 읽은 순서이고 `shop.json` 의 `shelf` 로 물건을 고른다(없으면 유물). 골드는 적의 `_goldDrop`, 부서지는 타일, 저주 제단에서 나온다. 2층부터 층 시작 방에는 최대 체력을 바치는 저주 제단이 있다.
- 사기·제단 함수(`BuyShopItem`·`AcceptCurse`·`UnlockAtAltar`)는 실패하면 아무것도 바꾸지 않는다. 가격·보상을 바꾸면 `Game/shop_economy`·`Game/curse_altar`·`Game/meta_unlocks` 테스트로 경제 불변식을 확인한다.

## 적과 보스

일반 적은 `Scripts/Mob.loom`, 보스는 `Scripts/Boss.loom` 을 상속하고 행동은 각 스크립트 첫 줄 주석에 있다. 일반 적(`Enemies/`)은 1층 `Slime`·`SkeletonArcher`·`SkeletonKnight`, 2층 `BogToad`·`SporeMage`, 3층 `CinderImp`·`AbyssalWarden`, 기본 근접 `Enemy` 이고, 보스(`Bosses/`)는 `CryptGuardian`·`MireHydra`·`AbyssalLord` 가 층마다 하나다.

- `Mob`: `Stagger`·`Stunned`·`Dead` 상태와 `MeleeRound`·`KeepDistance` 를 준다.
- `Boss`: `Phase1` 은 `watch` 로 체력 절반을 지켜보며 `RunPhase1()` 을 돌리고, `Phase2` 는 `Phase2Assault()`·`Phase2Barrage()` 를 두 `track` 으로 함께 돌린다. 패링 `Groggy`·기둥 충돌 `PillarGroggy` 는 C++ 기절이 끝날 때까지 선다. 자손은 `public` 패턴 함수만 `override` 로 바꾼다.

## C++ 과 스크립트

- 스크립트는 방 연출(`Rooms/`)·적 AI·보스 페이즈·플레이어 상태 머신·유물(`Relics/`)·스킬·게임 모드(`Modes/`)·대화(`Objects/`)를, C++ 은 층 생성·이동·충돌·판정(히트박스·넉백·히트스톱·패링·기절)·데이터·렌더링·사운드·저장·대화창을 맡는다.
- 하위 폴더는 묶음일 뿐 이름 찾기에 영향이 없다. 공용 `Common.loom`·`Mob.loom`·`Boss.loom` 은 `Scripts/` 바로 아래에 둔다.
- 유물 스크립트는 슬롯마다 하나이고 `enter` 에서 보정치(`PlayerMods`)를 건다. 유물을 빼거나 핫 리로드하면 보정치를 지우고 남은 유물을 슬롯 순서대로 다시 띄운다.
- 호스트 함수·속성·enum 은 `Game/TopView/host_manifest.json` 을 본다(등록은 `WorldHost*.cpp`).
- 대화창(`WaitSay`·`WaitChoose`, [`language.md`](language.md))은 하나다. 떠 있는 동안 플레이어 입력은 대화창만 받고 월드는 돈다. 답한 창은 그 틱 끝에 닫히고, 말하던 트랙이 끊기면 그 트랙이 연 창이 닫힌다.

## 한 틱의 순서 (`World::Step`)

순서가 결정성과 직결되므로 바꾸지 않는다. 굵은 이름은 프로파일러 구역이다.

1. 방 슬라이드 중이면 그것만 진행한다(**Transition**).
2. 대화창이 열려 있으면 입력을 대화창에 넘긴다. 히트스톱 중이면 입력 에지만 쌓고 끝낸다.
3. 파티클, 타이머 감소.
4. **Player**: 입력 이벤트를 플레이어 스크립트에 보내 그 자리에서 처리하고, 물리, 근접 스윕, 차지.
5. 문에 들어섰으면 방 전환을 시작하고 끝낸다.
6. **Projectiles**, **Script**(모든 스크립트 틱), **EnemyMove**(넉백, 기절, 돌진, 목표 이동, 추적 순으로 하나), **Hazards**, **Pickups**, 사망 판정.

## 데이터 파일 (`Data/*.json`)

- `GameData.*` 가 파일 이름으로 종류를 가린다. 폴더 전체를 `GameData::BuiltinDefaults()` 위에 새로 읽어 모두 성공했을 때만 바꾸고, 실패하면 이전 데이터를 둔다. 리로드는 데이터를 먼저, 스크립트를 나중에 읽고 스크립트가 실패하면 데이터도 되돌린다.
- 모르는 키는 건너뛰고 빠진 키는 기본값이다. 정수 필드는 정수 리터럴만 받는다. 필드 목록은 각 파서(`GameData.cpp`)가 원본이다.
- `enemies.json` 의 `fields` 는 스폰할 때 스크립트의 `public` 필드 초기값을 덮어쓴다. 모듈을 바꿀 때 필드 이름·타입과 대조해(`CheckEnemyFields`) 어긋나면 로드 오류다.
- `curse.json`·`unlocks.json` 이 가리키는 ID 가 없으면 로드 오류다. 기본 무기·스킬은 해금 목록에 못 올린다.
- 모드(`Mods/<모드>/Data/*.json`, [`framework.md`](framework.md) "모드")는 같은 이름 파일을 통째로 바꾼다. 앞선 층과 대소문자만 다른 이름은 데이터 오류처럼 읽기를 실패시킨다(데이터에는 모드 격리가 없다). 모드 파일 오류는 앞에 모드 데이터 폴더를 붙인다. 처음 읽기(`World::LoadDataAndScripts`)에서 모드의 데이터나 스크립트 한쪽이라도 실패하면 둘 다 모드를 빼고 읽는다. 한 모드의 데이터와 스크립트는 서로를 기대할 수 있어서다. `Rooms/` 는 모드로 바꾸지 않는다.

## 메타 진행과 저장

- 영구 스탯은 없다. 런 사이에 남는 것은 영혼 조각과 해금 목록이고, `unlocks.json` 의 ID 는 해금 전까지 어느 보상 풀에도 나오지 않는다.
- 런이 끝나면(사망·클리어) `RunShards()` 를 더한다. R 로 다시 시작하면 받지 않는다.
- 해금 제단은 1층 시작 방에만 있고 처음 떠나면 사라진다. 해금하면 풀을 다시 만들므로 런의 풀은 (시드, 시작 방을 떠날 때의 해금 목록)으로 정해진다. 재도전은 끝난 런의 목록(`runUnlocks_`)을 쓴다.
- 저장 `progress.txt`(`MetaProgress.*`): 줄마다 `key=value`(`version`, `shards`, 해금마다 `unlock=<id>`). 모르는 키·잘못된 줄은 건너뛴다. `ConsumeMetaChanged()` 가 참이면 `Main.cpp` 가 쓴다.

## 도구·테스트

- 검증은 `build.bat topview`(묶음 하나는 `build.bat topview combat`). `.loom` 만 고쳤으면 `build\Debug\loom.exe check --host Game/TopView/host_manifest.json Game/TopView/Scripts/`.
- 캡처: `build\Debug\loom_topview_capture.exe <장면> <출력.png>`(데스크톱). 고른 틱들을 게임과 같은 CRT 설정으로 한 시트에 찍는다. 인자 없이 실행하면 장면 목록이 나온다.
- 핫 리로드: 데스크톱 개발 구성에서 `Scripts/`·`Mods/`·`Rooms/`·`Data/`·`Assets/` 가 바뀌거나 F5 를 누르면 다시 읽고, 실패하면 이전 상태를 둔다.
- 디버그 패널(`DebugUi.*`, [`framework.md`](framework.md))은 개발 구성에만 링크한다. 게임 탭 `Player`·`Gear`·`Combat`·`Dungeon` 이 무적·장비 교체·적 소환·강제 클리어·층 점프를 준다. 프로파일러를 켜면 스킬 버튼이 부하 시험 적을 띄운다(`SpawnStressEnemies`).
- 디버그 HUD(F3, 패널의 오버레이 토글): 공격 판정 상자, 플레이어·적 상태 라벨과 대기 사유, 틱 통계, 추적 로그를 그린다. 개발 구성(`LOOM_DEV`)에서만 켜지고, 추적 훅도 HUD 를 켰을 때만 건다.
