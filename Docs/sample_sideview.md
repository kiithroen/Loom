# 횡스크롤 샘플

록맨식 횡스크롤 액션에 최소한의 메트로바니아 요소(셔터 문으로 이은 방, 보스, 어빌리티로 여는 길)를 얹은 샘플이다. 물리 축이 다른 게임으로 2계층 프레임워크의 경계를 검증하고, 렌더링은 조명 샘플이다(HDR 캔버스·블룸 위에 점광원, 확산, 림 라이트).

코드: `Game/SideView/`
테스트: `Tests/SideviewTests.cpp`

## 계층 분리

앱 루프·입력·핫 리로드·디버그 UI 공통 탭, 타일 충돌, LDtk 읽기, 스프라이트 애니메이션, 캡처 시트는 프레임워크 것을, 오브젝트 테이블은 `loom::ObjectTable` 을 쓴다. `World`, 장르 물리, 방 규칙, 카메라, 호스트 함수, 캡처 장면은 이 게임에 둔다.

## 구성

| 타깃 | 파일 | 내용 |
|---|---|---|
| `sideview_sim` | `Room.*`, `World.*`, `WorldHost.cpp`, `CharacterAnim.*`, `Tuning.h` | 헤드리스 시뮬레이션. 테스트도 링크한다 |
| `loom_sideview` | `Main.cpp`, `Controls.h`, `Renderer.*`, `Art.*`, `AtlasLayout.h` | 데스크톱·웹·안드로이드(`sideview` 플레이버) |
| `loom_sideview_capture` | `Capture.cpp`, `Renderer.*`, `Art.*` | 캡처 도구 |

- 에셋은 `Scripts/**/*.loom`, `Rooms/*.ldtk`, `Assets/`(`atlas.png`, `tileset.png`, 캐릭터 시트 `<이름>.png`·`.json`)이고 세 플랫폼 모두 `framework::ReadAssetFolder` 로 읽는다. Aseprite 원본 `Sprites/` 는 싣지 않는다
- 화면은 320x180 이다. 방과 캐릭터는 HDR 캔버스에 `RenderWorld` 가, HUD·알림·오류 띠는 2배 UI 레이어(`kUiScale`)에 `RenderUi` 가 그린다. UI 는 블룸과 피격 색수차를 받지 않는다

## 아트

- 캐릭터는 Aseprite 로 그리고 고치면 `python Tools/export_aseprite.py Game/SideView/Sprites Game/SideView/Assets` 로 내보내 함께 커밋한다(규약은 [`framework.md`](framework.md))
- 나머지는 `Tools/generate_sideview_atlas.py` 가 `atlas.png`(탄·폭발·문·횃불), 16px 격자 `tileset.png`, 사각형 표 `AtlasLayout.h` 를 함께 만든다. 셋을 같이 커밋한다. 그림 크기가 표와 다르면 `SpriteSheet::Load` 가 실패한다
- 림 라이트가 텍셀 둘레 이웃을 읽으므로 아틀라스는 스프라이트 사이를 `SPRITE_GAP` 만큼 비우고, 이어 까는 타일은 띠(`with_apron`)를 둘러 이어지는 쪽 가장자리를 늘려 채운다. 그래서 타일 경계가 아니라 덩어리 윤곽만 림을 받는다
- `tileset::Tile::id` 는 LDtk 타일 번호(열 + 행 × `kColumns`)이고 LDtk 파일에 저장된다. 열 수와 넣는 순서를 바꾸지 않고 새 타일은 뒤에 붙인다
- 스프라이트는 오른쪽을 보고 그리고 왼쪽은 뒤집는다. 캐릭터 시트의 `pivot`(발밑 가운데)을 몸통 아래 가운데에 맞추고, 발 높이는 `World::DrawnFootY` 가 빗면을 따라 구해 경사에서 1픽셀씩 떴다 앉지 않는다
- 그림을 못 읽으면 오류 띠를 띄우고 판정 사각형을 그린다. 다시 읽기에 실패하면 돌던 그림을 쓴다

### 렌더링

- 빛은 횃불과 폭발의 점광원뿐이다(`framework::SetPointLights`, `kMaxPointLights` 개까지 폭발 → 지금 방 횃불 → 옛 방 횃불 순). 같은 틱에 가까이 생긴 폭발은 빛 하나로 합친다. 자잘한 효과는 생성기 `SPRITE_GLOW` 의 발광 텍셀과 블룸으로만 빛낸다
- 뒷벽·타일·문은 빛을 확산으로, 타일과 캐릭터는 림 라이트로 받는다(`Renderer.cpp` 상수). 문은 조각을 이어 그리므로 림을 받지 않는다

### 캐릭터 애니메이션

- 시트 하나가 캐릭터 하나이고 이름은 `Player` 나 잡몹 스크립트 이름이다. `World::LoadSprites` 가 헤드리스로 읽고 렌더러가 시트마다 텍스처를 올린다
- 재생기(`CharacterAnim`)는 틱 끝마다 상태로 고른 태그(`PlayerAnimTag`·`MobAnimTag`)를 튼다. 플레이어 시트는 그 태그를 모두, 잡몹 시트는 `idle` 을 가져야 한다
- 스크립트가 `PlayAnim`·`LoopAnim`·`WaitAnim` 으로 튼 태그는 상태 태그를 덮는다. 재생기가 스크립트 뒤에 돌므로 `WaitAnim` 은 태그가 끝난 다음 틱에 이어 돈다. 시트가 없으면 동사가 아무것도 하지 않고 `WaitAnim` 이 바로 끝나므로, 게임과 같은 진행을 보는 테스트는 시트를 읽는다
- 잡몹 시트의 `cracks` 태그는 체력 절반 이하에서 몸 위에 겹친다. `attack` 슬라이스(`kAttackBox`)는 같은 이름 이벤트가 있는 프레임에서만 켜지는 공격 상자다
- 렌더러는 텍스처를 올린 시트와 재생기의 시트가 같을 때만 그린다(다시 읽기 실패로 어긋나면 판정 사각형)

## 한 틱의 순서 (`World::Step`)

문 전환 중에는 전환 한 단계와 애니메이션만 돈다. 전환 중 누른 키는 버리되 키의 이전 상태는 두어, 스크립트가 받는 누름·뗌이 짝을 이룬다. 쓰러져 있는 동안은 입력·플레이어 물리·피격을 건너뛴다.

1. 입력 이벤트를 플레이어 스크립트에 보낸다(`JumpPressed`·`JumpReleased`·`DashPressed`·`ShotPressed`·`ShotReleased`)
2. 스크립트 틱. 끝나면 스크립트 시계 `Now` 가 1 는다
3. 몸통 물리(플레이어, 잡몹 테이블 순서), 문 진입, 카메라
4. 효과 틱. 샷보다 먼저라 이번 틱에 생긴 번쩍임·폭발이 온전한 틱 수만큼 그려진다
5. 샷·적 탄 이동과 맞히기, 피격
6. 화면 밖 잡몹 정리와 스폰, 다시 시작 카운트
7. 캐릭터 애니메이션

## 방 데이터

방 묶음은 LDtk 프로젝트 `Rooms/SideView.ldtk` 다. `Rooms/*.ldtk` 를 파일 이름 순, 레벨 순으로 읽어 한 묶음으로 쓴다. 옮기는 규칙 전체는 `Room.h` 의 `RoomFromLdtk` 주석이다.

| LDtk | 뜻 |
|---|---|
| 레벨 이름 | 방 이름. 칸 16px, 높이 `kRoomHeight`, 너비는 화면 이상 |
| IntGrid `Collision` | 값 이름이 `Tile` 이름, 0 은 빈칸 |
| Entities `Entities` | `Player` 시작점(묶음에 하나), `Torch`, 스크립트 이름 엔티티는 스폰 지점(`SpawnGlyphs`, 보스는 방마다 하나) |
| 레벨 필드 | `Left`·`Right` 이어지는 방, `Ability` 보스를 쓰러뜨리면 얻는 어빌리티 |
| 타일셋이 있는 레이어 | 그리는 타일(`backTiles`·`frontTiles`). `Back` 은 뒷벽 패스, 나머지는 칸 패스. 레이어가 없는 패스는 코드 오토타일(`AutoBackTiles`·`AutoFrontTiles`) |

- 엔티티 칸은 사각형 아래 가운데 바로 위 픽셀의 칸이다. 스폰은 위에서 아래, 왼쪽에서 오른쪽 순서이고 이 순서로 같은 틱에 띄운다
- 문은 왼쪽·오른쪽 끝 열에 `kMinDoorRows` 칸 이상 세로로 잇고 물리에서 고체다. 방 좌우·아래 바깥은 고체, 위쪽 바깥은 빈칸이다
- `LinkRooms` 는 시작점이 하나인지, 문이 가리키는 방의 반대쪽 문이 이 방을 가리키고 같은 줄인지 검사하고 어긋나면 묶음을 받지 않는다
- 테스트는 방을 텍스트로 적는다(`ParseRoom`, 글자표는 그 주석). 같은 검사를 거쳐 같은 `Room` 이 된다

## 방 전환

- 몸통 전체가 문 높이 안에 든 채 밀면 열림 → 스크롤 → 닫힘(`TransitionPhase`)이 돈다. 보스를 쓰러뜨리기 전의 보스 방은 문이 잠긴다(`DoorsLocked`)
- 스크롤 첫 틱에 옛 방 잡몹을 지우고 방을 바꾼다. 옛 방을 새 방 옆에 붙인 좌표로 카메라가 한 화면 흐른다. 닫힘이 끝나면 그 자리가 다시 시작 자리다
- 플레이어 y·스크립트 상태·슬라이드는 그대로, 대시·밀림·속도와 샷·적 탄·폭발은 버린다

## 물리

- 단위는 프레임워크 월드 규약이고 튜닝 값은 `Tuning.h` 의 `kTuning` 이다
- 몸통(`Body`)은 중력을 더한 뒤 `framework::MoveBox` 로 x, y 순서로 옮긴다. 한 틱 이동은 타일 한 칸보다 짧아야 한다. 직전 틱에 서 있던 몸통은 바닥에 붙여 옮겨 내리막에서 뜨지 않는다
- 원웨이는 내려오는 발이 윗면을 지날 때만 막는다. 벽은 옆으로 1픽셀 옮기면 막히는 것이고(`framework::BlockedBeside`) 원웨이는 벽이 아니다
- 플레이어 좌우 속도는 피격 밀림 → 슬라이드 → 대시 → 벽점프 밀림 → 입력 순으로 하나만 쓴다. 슬라이드는 발을 둔 채 키를 낮추고, 선 키가 들어갈 때(`framework::BoxFits`)만 일어선다

## 전투

- 샷·적 탄은 스크립트 없는 호스트 오브젝트이고 판정은 원이다. 플레이어 샷은 지형을 지나 화면 밖에서 사라지고, 적 탄은 고체에 막힌다
- 샷은 잡몹 테이블 순서로 처음 겹친 하나를 맞히고, 막는 잡몹(`SetGuard`)에 맞으면 튕겨 나가 더는 맞히지 않는다
- 피격은 접촉 피해가 있는 잡몹 몸통이나 켜진 공격 상자, 적 탄과 겹칠 때 하나만 받는다. 피격이 애니메이션보다 먼저 돌므로 공격 상자는 지난 틱 끝 프레임으로 잰다
- 맞으면 스크립트가 다음 틱에 `Hurt` 를 받고, `invulnTicks` 동안 무적이며 피격 색수차(`framework::FxPulse`)가 걸린다
- 쓰러지면 스크립트 인스턴스를 지우고 `respawnTicks` 뒤 다시 시작 자리(발 높이로 적는다)에서 시작한다. 보스 처치와 어빌리티는 남고 `Reset` 이 지운다
- 보스(`Mob::boss`)는 화면 밖에서도 지우지 않고, 쓰러뜨리면 다시 나오지 않는다. 그 방의 `Ability` 를 얻고 스크립트가 `HasAbility` 로 쓴다. 샘플에서는 `Boss` 방이 `Slide` 를 주고 `Vault` 는 슬라이드로만 들어간다

## 카메라와 잡몹 수명

- 카메라는 플레이어를 가운데에 두고 방 안으로 가로를 자른 뒤 정수 픽셀로 반올림한다
- 잡몹은 카메라를 `cullMargin` 만큼 넓힌 범위 밖으로 나가면 지운다. 스폰 지점은 범위 밖에서 안으로 들어올 때 제 잡몹이 없으면 띄우고, 잡몹을 인스턴스 번호로 가리킨다(`Compact` 가 인덱스를 바꾼다)

## 스크립트

`Scripts/` 는 `Player/`·`Enemies/`·`Bosses/` 와 공용 사격 패턴 `Attacks.loom` 이다. 폴더는 이름 찾기에 영향이 없다.

- `Player`: 시간은 `Now` 로 잰다. 기한(점프 버퍼·코요테 시간)은 마감 틱을, 누른 샷은 누른 틱을 적고 견주므로 `go` 로 `update` 를 거른 틱도 시간에 든다
- `Turret`: `LineOfSight` 가 트이면 열고 `WaitAnim("open")` 뒤 쏜다. 쏘기까지의 틈은 시트 프레임 길이가 정한다
- `Boss`: `Phase1` 을 `watch (self.Hp * 2 <= self.MaxHp)` 로 감싸 절반에서 끊고 `Enrage` 를 거쳐 두 `track` 이 함께 도는 `Phase2` 로 간다

## 호스트 바인딩

- 시그니처는 `Game/SideView/host_manifest.json`(`build.bat` 이 `--dump-host` 로 갱신), 동작은 `WorldHost.cpp` 다
- self 동사는 `loom::BindSelf`, 속성은 `BindObjectProperty` 로 건다. 애니메이션 동사는 없는 태그면 런타임 오류라 `loom::HostFunction`·`BindWait` 로 직접 건다
- 스크립트 난수는 `Reset` 이 `SetSeed` 시드로 되돌리고 다시 시작은 수열을 잇는다. 테스트·캡처는 기본 시드다

## 입력과 개발 기능

- 키 배치는 `Controls.h` 다. 안드로이드·웹은 좌우 우선 터치 스틱을 띄운다
- 데스크톱은 F5 나 에셋 폴더 변경에 다시 읽는다. 방 묶음이 그대로면 진행을 두고 스크립트만 바꾼다(`ReloadScripts`)
- 개발 구성(`LOOM_DEV`)에서 프로파일러를 켜면 `Skill` 버튼이 Walker 를 상한 없이 띄운다(`SpawnStressMobs`). 프로파일러 구역은 `LOOM_PROFILE_SCOPE`, 카운터는 `Main.cpp` 다

## 캡처 도구

`loom_sideview_capture [boss|slide|hurt|ram] <출력.png>` 는 숨긴 창에서 정해진 입력으로 돌려 정해진 틱의 화면을 PNG 시트로 남긴다. 기본은 달리기·점프·대시·샷, `boss` 는 보스전, `slide` 는 `Vault` 통로, `hurt` 는 피격 색수차, `ram` 은 보스 뿔 찌르기와 판정 테두리(`RenderOverlay::hitBoxes`)다.

## 테스트

헤드리스 `World` 에 방 텍스트나 샘플 LDtk 를 읽혀 돌린다. 기대 수치는 `kTuning` 과 스크립트 상수(`World::ScriptModule`)에서 계산한다.
