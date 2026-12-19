# 서바이버 샘플

뱀파이어 서바이버류 자동 공격 생존 액션이다. 스킬을 모두 `.loom` 으로 짜고 C++ 은 판정 원시 기능만 주는 것, 대량 몬스터를 군체·무리·개체 세 층으로 나눠 비용을 재는 것을 검증한다. 렌더링은 기본 샘플이다(조명 없이 HDR 캔버스와 블룸만).

코드: `Game/Survivor/`, 벤치 `Game/Survivor/Bench*.cpp`·`Game/Survivor/Bench/`·`bench.bat`
테스트: `Tests/SurvivorTests.cpp`

## 구성

| 파일 | 맡은 것 |
|---|---|
| `Tuning.h` | 적 종류 표 `kEnemyKinds`(호스트 enum `EnemyKind` 의 이름과 순서), `HitboxLook`, 월드 수치 `kTuning` |
| `World.*`, `WorldHost.cpp` | 헤드리스 시뮬레이션(`survivor_sim`)과 호스트 등록 |
| `Renderer.*`, `Art.*`, `AtlasLayout.h` | 그리기, 아틀라스 텍스처, 생성된 사각형·팔레트 표 |
| `Main.cpp`, `Controls.h` | `loom_survivor`(데스크톱·웹·안드로이드), 키 배치 |
| `Capture.cpp` | 캡처 도구 `loom_survivor_capture` |
| `Bench.*`, `BenchMain.cpp` | 층 비교 벤치(테스트도 돌린다), 부하 시험 `SpawnStressRing`, `loom_survivor_bench` |

| 스크립트 | 내용 |
|---|---|
| `Common.loom` | 보정치 적용 `Damage`·`Cooldown`·`Area`, `LevelRow`, `ToPlayer`, 스킬 바탕 `RestartingSkill` |
| `Run/Director.loom` | 웨이브 시간표와 런 규칙(엘리트·보스 시각, `ClearRun`) |
| `Run/Progression.loom` | 스킬 표 `SKILLS`, 진화 표 `EVOLUTIONS`, 레벨업 후보, 보물 상자 |
| `Enemies/`, `Bosses/` | 포위 무리 `Encircle`, 엘리트 `Charger`, 보스 `Lich` |
| `Skills/` | 공격 스킬(진화는 원래 스킬 파일 끝에 상속으로 둔다)과 `Passives.loom` |

`Director`·`Progression` 은 런 스크립트로, 리셋과 핫 리로드 때 띄운다. 벤치 스크립트(`Bench/*.loom`)는 게임 모듈과 따로 읽는다.

## 화면과 조작

- 320x180 에 위 HUD 와 끝없는 평지 필드다. 지형 충돌이 없고 카메라는 플레이어를 가운데에 둔다. 원점은 런 시작 자리이고 음수 좌표도 쓴다. 단위는 프레임워크 월드 규약(충돌 원 가운데 기준)이다
- 이동만 직접 하고 공격은 스킬이 저절로 한다. 바라보는 쪽은 마지막으로 움직인 쪽이다
- 키 배치는 `Controls.h` 다. 글자는 raylib 기본 글꼴이라 화면 문구는 ASCII 다
- 개발 구성(`LOOM_DEV`)에서 프로파일러를 켜면 `Skill` 버튼이 좀비를 상한 없이 깐다(`SpawnStressRing`)

## 아트와 렌더링

- `Assets/atlas.png`·`AtlasLayout.h` 는 `python Tools/generate_survivor_atlas.py` 의 생성 파일이다. 스프라이트는 생성기 안에 팔레트 문자 ASCII 줄로 그리고, 생성기가 줄 길이·팔레트·겹침을 검사하며 같은 입력이면 같은 바이트를 쓴다
- 빛나는 픽셀은 `SPRITE_GLOW`(스프라이트 → 팔레트 문자 → 발광 배율)로 정하고 알파를 발광 텍셀 표시(`Framework/SpriteGlow.h`)로 쓴다. 차가운 색은 배율이 높으면 흰색으로 타므로 캡처로 보며 잡는다
- 캐릭터는 오른쪽을 보게 그리고 반전한다. 적은 y 가 큰 것을 나중에 그린다(같은 y 는 테이블 순서). 크기가 바뀌는 범위 효과는 그림을 늘이지 않고 조각을 크기에 비례한 수만큼 황금각 나선으로 흩뿌린다
- 블룸 설정은 앱과 캡처가 같이 쓰는 `BloomSettings()` 다. 반투명 오버레이는 선형 공간에서 블렌딩하므로 알파 상수(`k*Alpha`)는 그 기준이다

## 나눠 맡는 것

스크립트는 스킬 패턴과 레벨별 수치(레코드 표), 진화, 패시브, 레벨업 후보, 상자 보상, 웨이브, 무리 지휘, 엘리트·보스 행동을, C++ 은 판정, 보정치 합산, 선택 화면, 보석·레벨, 적 이동, 피격을 맡는다.

## 한 틱의 순서 (`World::Step`)

런이 끝났거나 선택 화면이 떠 있으면 그 입력만 처리한다(끝난 런은 확정으로 `Reset`). 선택 화면 동안 `RunTicks` 도 멈춘다.

1. 플레이어 이동
2. 스크립트 틱(적 스폰·무리 목표·히트박스)
3. 적 이동: 층별 속도에 넉백을 더하고 공간 격자로 밀어낸다
4. 종류 표 원거리 공격
5. 히트박스. 쓰러진 적은 보석(상자 플래그면 상자도)을 떨어뜨리고 주인에게 `Killed` 를 보낸다
6. 접촉 피해와 스킬에 `PlayerHurt`
7. 보석·상자 줍기
8. 정리(`Cleanup`): 끝난 히트박스의 자리는 다음 틱 `WaitHitboxEnd` 용으로 남기고, 보정치가 바뀌었으면 `StatsChanged` 를 보낸다

결정성 규칙:

- 격자는 칸마다 적 인덱스를 테이블 순서로 담고(계수 정렬) 겹침 후보는 인덱스 순으로 처리한다. 밀어내기는 사본(`GridBody`)을 칸 순서로 돌며 틱 시작 위치로 모두 계산한 뒤 한꺼번에 옮긴다
- C++ 스폰 위치는 월드 난수, 스크립트는 표준 라이브러리 난수를 쓴다. 리셋 때 둘 다 `SetSeed` 시드로 맞추되 스크립트 쪽은 상수를 XOR 해 수열을 가른다

## 적의 세 층

모든 적은 한 `loom::ObjectTable<Enemy>` 에 든다. 군체·무리는 `Add`, 개체는 `Spawn` 으로 넣으므로 판정·밀어내기·보석은 같은 코드다. 층은 움직임을 누가 정하나만 다르다(`Enemy::brain`).

| 층 | 스크립트 | 움직임 | 쓰는 곳 |
|---|---|---|---|
| 군체 `Swarm` | 없음 | C++ 이 종류 표대로 쫓는다(원거리 종류는 멈춰 서서 쏜다) | 화면을 채우는 잡몹 |
| 무리 `Squad` | 무리마다 하나 | 스크립트가 목표(가운데·따라가기·반지름·속도)를 바꾸고 C++ 이 구성원을 대형 자리로 몬다 | 포위 같은 패턴 |
| 개체 `Scripted` | 적마다 하나 | 스크립트가 `SetMove` 로 속도를 정한다 | 엘리트·보스 |

- 구성원 자리 = 가운데 + 자리 쪽 × 반지름이다. 따라가기를 켜면 C++ 이 가운데를 매 틱 플레이어로 옮긴다
- 구성원이 다 쓰러진 무리와 쓰러진 개체 적은 스크립트와 함께 없어진다
- 종류 표 원거리 공격(`ranged`)은 군체·무리만 쓰고, 개체 적은 `Telegraph`·`SpawnShot` 으로 스스로 공격한다
- 층 고르기: 수치만 다른 적은 군체, 집단 패턴은 무리(대형 원시 기능으로 안 되면 C++ 에 더하거나 개체로), 적마다 판단이 달라야 하면 개체다

## 층 비교 벤치

`bench.bat [적 수...]` 가 `loom_survivor_bench` 를 Release 로 빌드해 돌린다. 웹어셈블리 판은 `build-web.bat` 이 만들고 `node` 로 돌린다.

- 시나리오(`Bench.cpp`): 층마다 같은 수의 좀비가 원을 그리며 걷는 무적 플레이어를 쫓는다. 무리는 `BenchSquad` 가 매 틱 가운데를 옮기는 나쁜 경우, 개체는 `BenchChaser` 가 군체와 같은 추적식으로 `SetMove` 한다
- 출력은 스크립트 수, 틱·스크립트 틱 평균 시간, 틱당 VM 명령 수, 평균 거리다
- 테스트 `bench_tiers` 는 시간을 보지 않고, 세 층이 같은 만큼 쫓는지와 스크립트·명령 수가 층 구조대로이고 결정적인지만 본다

## 스킬 실행 모델

- 스킬 하나 = 스크립트 하나다. 레벨은 호스트가 갖고 스크립트는 `Level` 로 읽는다. `GrantSkill` 은 새 스킬이면 띄우고, 있으면 레벨을 올리고 `Upgraded` 를 보낸다. `Aura`·`Orbit`·`Slash` 는 `RestartingSkill` 을 상속해 `go On` 으로 다시 시작한다
- `EvolveSkill` 은 칸의 스크립트 이름만 바꾸고 레벨은 둔다. 진화 스크립트는 원래 레벨 표를 읽는다
- 스킬이 받는 이벤트는 `Upgraded(int level)`, `StatsChanged`, `Killed(vec2 pos)`, `PlayerHurt(int damage)` 다

### 히트박스

- 스크립트 없는 호스트 오브젝트이고 원으로 판정한다. 띄운 인스턴스가 없어지면(리셋·핫 리로드·진화) 함께 지운다. 끊겨도 남지 않게 오래 사는 히트박스는 `defer` 로 지운다
- 피해가 0 이하면 적을 찾지 않는다(날아가는 병). 맞힌 적은 인덱스가 아니라 적 `id` 로 기억한다(`Compact` 가 인덱스를 바꾼다)
- 적 탄(`SpawnShot`)도 히트박스다. 플레이어만 맞히고 사라지며 무적이면 지나간다

### 보정치

- `Stat` 마다 인스턴스별 기여를 둔다. `SetStat` 은 부른 인스턴스의 기여를 덮어쓰고 합은 살아 있는 기여의 합이다. 그래서 패시브는 `enter` 에서 `SetStat` 만 하면 핫 리로드·레벨업에 두 번 걸리지 않는다
- `Speed`·`Magnet`·`MaxHp` 는 C++ 이, `Might`·`Haste`·`Area`(`IsSkillStat`)는 스크립트가 `Common.loom` 함수로 쓴다
- 스킬 보정치 합이 바뀐 틱 끝과 핫 리로드 뒤 첫 틱 끝에만 `StatsChanged` 를 보낸다. 다른 보정치만 바뀌면 공격 스킬이 주기를 처음부터 다시 돌지 않는다

### 레벨업·진화·상자

- `Progression` 이 `wait until PendingLevelUps > 0 || PendingChests > 0` 으로 기다린다. 레벨업은 후보를 `WaitChooseSkill` 로 묻고 `GrantSkill` 뒤 `ConsumeLevelUp` 한다. 후보 규칙은 스크립트에 있다
- 선택 화면 동안 월드와 스크립트가 멈춘다. 리셋·핫 리로드로 닫히면 -1 을 받는다
- 진화는 원래 스킬이 최대 레벨이고 짝 패시브를 가진 첫 `EVOLUTIONS` 줄이 후보 첫 칸에 나온다. 후보 번호는 스킬 표와 진화 표를 이어 센다
- 상자는 레벨업보다 먼저 열고, 선택 없이 진화 → 레벨업 → 회복 순으로 하나를 주고 `Announce` 로 알린다

## 스킬과 검증하는 Loom 기능

| 스크립트 | 검증하는 것 |
|---|---|
| `Bolt` | `wait until`, `for` 연사와 `wait`, 레벨 표 `const record[]`, 자손(`HolyBolt`)에게 여는 `public` 필드와 열지 않는 상수·함수 |
| `Orbit` | 블록 `defer`, 바탕 스크립트의 `go On` 이 자손의 상태를 가리킨다 |
| `Aura` | 따라가기 히트박스, 재타격 간격, `defer` |
| `Slash` | 병렬 `track` 둘이 `enter` 지역 변수를 함께 읽는다, 레코드 `bool` 필드 |
| `Firebomb` | 멈추는 호스트 함수 `WaitHitboxEnd` 를 스크립트 함수 안에서 기다리는 사슬 |
| 패시브 | 상속(`script Might : Passive`)과 `override` 로 필드 초기값 바꾸기, 인스턴스별 보정치 |
| `HolyBolt`·`SoulAura` | 상속한 진화: `override` 필드, `on Killed` 더하기 |
| `Progression` | 레코드 표 순회, 레코드를 돌려주는 함수(`EvolutionOf`), 표준 난수, 문자열 잇기, 파일 안에서만 쓰는 표·함수의 `private` |
| `Director` | `track` 병렬, 레코드 상수를 받는 `private` 함수 `Wave`, 절대 시각 `wait until RunTicks >= next`(다시 띄워도 시간표가 맞는다) |
| `Encircle` | 무리 스크립트는 상태와 `wait` 로 단계만 바꾼다 |
| `Charger` | 개체 상태 머신, `update` 추적, `wait until` 거리 조건 |
| `Lich` | `watch (self.Hp * 2 < self.MaxHp)` 페이즈 끊기, 병렬 `track`, 적 탄 |

## 호스트 함수

- 시그니처는 `Game/Survivor/host_manifest.json`(`build.bat` 이 `--dump-host` 로 갱신), 동작은 `WorldHost.cpp` 주석이다
- `SpawnRing`·`SpawnSquad` 는 적 상한을 지키고, `SpawnScriptedEnemy` 는 상한을 보지 않는다. `SpawnHitbox`·`SpawnShot` 의 `ticks` 가 0 이하면 지울 때까지 산다. 없는 히트박스 번호에 대한 설정은 무시한다

## 핫 리로드

- 데스크톱은 F5 나 `Scripts/`·`Mods/`·`Assets/` 변경에 다시 읽는다. 플레이어·적·보석·스킬 레벨은 두고 스크립트만 다시 띄운다(옛 히트박스·보정치 기여는 버린다)
- 무리·개체 적은 층과 목표를 지킨 채 스크립트만 다시 띄운다. 그 스크립트가 없어졌으면 무리는 스크립트 없이 남고 개체 적은 군체로 내린다
- 떠 있던 선택 화면은 닫히고 남은 레벨업을 새 `Progression` 이 다시 묻는다

## 캡처 도구

`loom_survivor_capture [skills|boss|stress|stress-skills|stress-render] <출력.png>` 는 시드를 고정하고 걸으며 정해진 틱의 화면을 PNG 시트로 남긴다. `stress` 류는 부하를 깔고 프로파일러 보고서나 렌더 모드별 GPU 시간을 찍는다(Release 로 잰다).

## 테스트

헤드리스 `World` 와 실제 `Scripts/` 로 층·스킬·런 규칙·핫 리로드·결정성을 본다. 기대 수치는 `kTuning`·`kEnemyKinds` 에서 계산한다.
