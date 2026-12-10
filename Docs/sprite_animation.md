# 스프라이트 애니메이션

Aseprite 로 그린 애니메이션을 태그 이름으로 재생하는 2계층 도구다. 데이터와 재생기는 `Framework/SpriteAnim.h`(raylib 없음, `game_framework_data`)에, 시트 PNG 를 읽고 그리는 일은 `Framework/SpriteAnimDraw.h`(`game_framework`)에 있다. 재생기는 헤드리스라 시뮬레이션 엔티티에 둘 수 있고, 렌더러는 재생기의 지금 프레임만 읽어 그린다.

## Aseprite 에서 내보내기

Aseprite 파일 하나를 시트 PNG 하나와 JSON 하나로 내보낸다. `python Tools/export_aseprite.py <원본 폴더> <출력 폴더>` 가 폴더 안의 `*.aseprite` 를 파일 이름 순서로 아래 설정으로 내보낸다(Aseprite 실행 파일은 `--aseprite`, 환경 변수 `ASEPRITE`, `PATH`, 흔한 설치 경로 순서로 찾는다). 파일 하나를 명령줄로 내보내면 이렇다.

```
aseprite -b Hero.aseprite --sheet Hero.png --data Hero.json --format json-hash --list-tags --list-slices --list-layers --sheet-pack --trim --border-padding 2 --shape-padding 4
```

- `--list-tags` 가 있어야 태그(재생할 이름)가 JSON 에 들어간다. 태그가 없는 시트는 재생할 수 없으므로 한 동작짜리 그림도 태그로 묶는다.
- `--list-layers` 가 있어야 셀 사용자 데이터(프레임 이벤트)가 `meta.layers[].cels` 로 들어간다.
- `--border-padding 2 --shape-padding 4` 는 표준 스프라이트 셰이더의 림 라이트를 위한 여백이다. 림 라이트는 텍스처에서 5x5 이웃을 읽으므로 스프라이트 둘레 두 텍셀이 비어 있어야 한다([`architecture.md`](architecture.md) HDR 캔버스).
- `--trim` 은 해도 되고 안 해도 된다. 트림한 프레임은 캔버스 안 오프셋(`spriteSourceSize`)을 따라 원래 자리에 그려진다.
- `--format` 은 `json-hash`·`json-array` 둘 다 읽는다. 해시 형식은 멤버 순서가 프레임 순서다.
- PNG 는 JSON 옆에 둔다. `meta.image` 는 JSON 폴더 기준 상대 경로여야 한다.

Aseprite 에서 정하는 것:

| Aseprite | 뜻 |
|---|---|
| 프레임 길이(ms) | 그 프레임이 보이는 시간 |
| 태그 이름 | `Play` 에 주는 이름. 시트 안에서 겹치면 읽기에 실패한다 |
| 태그 방향 | `forward`·`reverse`·`pingpong`·`pingpong_reverse` |
| 태그 반복(Repeat) | 한 방향 통과(구간)를 몇 번 할지. 무한(∞, JSON 에서 빠짐)이면 끝없이 돈다. 핑퐁은 가는 길과 오는 길을 하나씩 센다 |
| `pivot` 슬라이스 | 그릴 위치에 맞출 점. 슬라이스 속성에서 피벗을 켜야 한다. 없으면 캔버스 가운데(홀수 크기는 내림)다 |
| 셀 사용자 데이터 | 그 프레임의 이벤트 이름. 셀 속성(Cel Properties)의 User Data 에 적고, 공백이나 쉼표로 여럿을 적는다. 어느 레이어의 셀이든 되고, 그림 없는 빈 셀에 적어도 된다 |
| 그 밖의 슬라이스 | 판정 상자. 이름이 같은 이벤트가 있는 프레임에서만 켜진다. 프레임마다 다른 사각형은 슬라이스 키로 정하고, 크기 0 키가 덮는 프레임에는 상자가 없다. Aseprite UI 는 환경 설정 Slices 의 "Prefer slice keyframes" 를 켜야 프레임마다 키를 만든다 |

## 데이터

`ParseAsepriteSheet(json, set, error)` 가 시트 JSON 을 `SpriteAnimSet` 으로 읽는다.

- `frames`: 프레임마다 시트 사각형 `src`, 캔버스 안 오프셋, 길이(ms), 이벤트 묶음 `events`(비트 i 가 세트의 `events[i]`)
- `clips`: 태그마다 이름, `from`·`to`(세트 프레임 번호, 양 끝 포함), 방향, 반복
- `canvasWidth`·`canvasHeight`: 원래 캔버스 크기. 모든 프레임이 같아야 한다
- `pivotX`·`pivotY`: 캔버스 안 피벗(픽셀 모서리 좌표). `pivot` 슬라이스의 첫 키에서 `bounds` 왼쪽 위 + `pivot` 이다
- `image`·`sheetWidth`·`sheetHeight`: 시트 PNG 경로와 크기(`meta.size`)
- `events`: 프레임 이벤트 이름. 레이어 순서, 레이어 안 셀 순서로 처음 나온 순서이고 시트마다 `kMaxAnimEvents`(64) 개까지다. `FindEvent(name)` 이 번호를 찾는다
- `boxes`: `pivot` 이 아닌 슬라이스마다 `AnimBox`(이름, 프레임마다 캔버스 안 사각형, 이름이 같은 이벤트 번호). 프레임 i 의 사각형은 i 이하에서 가장 늦은 키의 `bounds` 이고, 첫 키보다 앞 프레임은 첫 키를 쓴다(Aseprite 와 같다). `FindBox(name)` 이 번호를 찾는다

회전한 프레임, 시트·캔버스 밖으로 나가는 사각형, 1 ms 미만 길이, 프레임마다 다른 캔버스 크기, 범위를 벗어나거나 이름이 겹치는 태그, 모르는 방향, 피벗이 꺼진 `pivot` 슬라이스, 절대 경로 `image`, 프레임 범위를 벗어난 셀, 64 개를 넘는 이벤트 이름, 이름이 비거나 겹치는 상자 슬라이스, 키가 없거나 프레임 순서가 오름차순이 아닌 키, 음수 크기 `bounds` 는 실패한다. 오류는 `frames[3]: 까닭`·`meta.frameTags[1]: 까닭` 처럼 위치를 붙인다.

## 재생기

`SpriteAnimator` 는 세트를 가리키는 값 타입이다. 엔티티 구조체에 그대로 넣고 고정 틱마다 `Step` 을 부른다. 세트는 재생기보다 오래 살아야 한다.

| 호출 | 하는 일 |
|---|---|
| `Play(name, options)` | 태그를 튼다. 같은 태그가 돌고 있으면 그대로 두고(`restart` 면 처음부터), `Pause`·`Stop` 한 자리면 거기서 이어서, 끝난 태그면 처음부터 튼다. 대기열을 비운다. 모르는 이름이면 `false` 이고 아무것도 바꾸지 않는다 |
| `PlayInPhase(name, options)` | 지금 태그의 위상에 이어 튼다. 지금 태그가 끝나지 않았고 `name` 이 프레임 수와 방향이 같은 다른 태그면 태그 안 프레임 위치, 프레임 안 경과 시간, 진행 쪽, 남은 구간 수, 배속을 그대로 두고 태그만 바꾼다(지금 프레임에 다시 들어서지 않는다). 그 밖에는 `Play` 와 같다. 달리기와 달리며 쏘기처럼 주기가 같은 변형 태그를 오갈 때 쓴다 |
| `Queue(name, options)` | 지금 태그가 끝나면 이어서 틀 태그 하나를 둔다. 끝없이 도는 태그 뒤에서는 틀지 않는다. 재생 중이 아니면 바로 튼다 |
| `Pause()` · `Stop()` | `Pause` 는 지금 프레임에서 멈춘다. `Stop` 은 멈추고 태그 첫 프레임으로 돌아가며 대기열을 비운다 |
| `SetSpeed(speed)` | 배속. 같은 태그를 이어서 틀 때 `Play` 의 옵션은 쓰지 않으므로 배속은 이것으로 바꾼다 |
| `Step(ticks)` | 고정 틱만큼 진행한다 |
| `Bind(set)` | 세트를 바꾼다. 지금 태그와 같은 이름이 새 세트에 있으면 처음부터, 없으면 비운다. 세트를 다시 읽을 때는 새 세트를 만든 뒤 `Bind` 하고 옛 세트를 버린다 |
| `Frame()` · `ClipFrame()` | 그릴 세트 프레임 번호, 태그 안 위치. 태그가 없으면 -1 |
| `Current()` · `IsPlaying()` · `IsFinished()` | 지금 태그 이름, 재생 중인지, 끝이 있는 태그가 끝나 멈췄는지 |
| `JustFinished()` · `JustLooped()` · `FrameChanged()` | 지난 `Step` 동안 태그가 끝났는지(대기열로 넘어갔어도 참), 구간을 넘어 다시 돌았는지, 프레임이 바뀌었는지 |
| `FrameEvents()` · `HasEvent(event)` | 지금 프레임의 이벤트 묶음, 그중 한 번호가 있는지. 상태처럼 "이 프레임 동안" 켜 둘 일(판정 상자)에 쓴다 |
| `EnteredEvents()` · `JustEntered(event)` | 지난 `Step` 동안 들어선 프레임들의 이벤트 묶음, 그중 한 번호가 있는지. 한 번만 일어날 일(소리, 탄 발사)에 쓴다 |

`AnimPlayOptions` 의 `loop` 는 `Default`(태그 반복을 따른다), `Loop`(끝없이), `Once`(한 바퀴, 핑퐁은 갔다 오기)다.

재생 규칙:

- 시간은 정수(ms × 틱 레이트)로 잰다. 틱 길이로 나누어떨어지지 않는 프레임 길이도 남은 시간을 다음 프레임으로 넘겨 누적 오차가 없다.
- `Play`·`Queue`·`Bind` 로 시작한 태그는 그 뒤 첫 `Step` 의 첫 틱에 시간을 더하지 않는다. 한 틱 안에서 로직(`Play`) 다음 `Step` 을 부르면 첫 프레임도 제 길이만큼 보인다.
- 프레임 순서는 Aseprite 재생과 같다. 역방향은 `to` 에서 시작하고, 핑퐁은 끝 프레임을 한 번만 보이고 꺾는다(2..4 핑퐁 반복 2 는 2 3 4 3 2).
- 끝이 있는 태그는 마지막으로 보인 프레임에서 멈춘다. 대기열 태그는 남은 시간을 이어서 쓴다.
- 들어선 이벤트(`EnteredEvents`)에는 그 `Step` 에서 넘어간 프레임이 모두 든다. 틱보다 짧아 그려지지 않고 지나간 프레임과, 다시 돌아 같은 프레임에 들어선 것도 든다. 태그를 처음부터 시작한 뒤(`Play`·`Queue`·`Bind`, `Stop` 뒤 `Play`) 첫 `Step` 에는 첫 프레임이 들고, 대기열 태그가 이어 틀리면 그 첫 프레임도 든다. `Pause` 뒤 이어서 틀 때는 지금 프레임에 다시 들어서지 않는다.

어느 태그를 틀지(시뮬레이션 상태, 스크립트)는 게임이 정한다. 횡스크롤 샘플은 상태로 태그를 고르고, 스크립트 동사(`PlayAnim`·`LoopAnim`·`StopAnim`·`WaitAnim`)가 그 위를 덮는다([`sample_sideview.md`](sample_sideview.md) 캐릭터 애니메이션).

## 그리기

- `LoadSpriteAnim(assetRoot, "Assets/Hero.json", silhouetteColor, set, atlas, error)`: JSON 을 읽어 세트를 채우고 PNG 를 `AtlasTexture` 로 올린다. PNG 크기가 `meta.size` 와 다르면 실패한다. 실패하면 둘 다 그대로다.
- `DrawAnimFrame(atlas, set, frame, x, y, flipX, flipY, silhouette, tint)`: 피벗이 화면 픽셀 `(x, y)` 에 오게 그린다. 뒤집으면 피벗을 지나는 축에 비친 자리에 그린다. 자리 계산은 헤드리스 `AnimFrameDest` 다.
- `DrawAnim(atlas, anim, ...)`: 재생기의 지금 프레임을 그린다.
- `AnimBoxAt(set, box, frame, flipX, flipY, out)`: 상자가 그 프레임에서 켜져 있으면(이름이 같은 이벤트가 있고 크기가 0 이 아니면) 피벗을 (0, 0) 으로 둔 사각형을 준다. 뒤집으면 `AnimFrameDest` 와 같은 축으로 비친 자리다. 헤드리스라 시뮬레이션 판정에 쓴다.

월드 위치(충돌 모양 가운데, [`coordinates.md`](coordinates.md))와 피벗을 어떻게 맞출지는 게임이 정한다. 피벗을 충돌 모양 가운데에 두면 엔티티 위치를 화면 좌표로 바꿔 그대로 넘긴다. 횡스크롤 샘플은 피벗을 캔버스 아래 가운데에 두고 몸통 아래 가운데에 맞춘다([`sample_sideview.md`](sample_sideview.md) 캐릭터 애니메이션).

## 지원하지 않는 것

여러 Aseprite 파일을 시트 하나로 묶기, 태그·레이어·슬라이스 사용자 데이터, 프레임마다 다른 피벗(`pivot` 슬라이스는 첫 키만 읽는다), 상자 슬라이스의 9-slice 중심·피벗, 역재생(음수 배속), 블렌딩.

## 테스트

`Tests/SpriteAnimTests.cpp`(공통)는 Aseprite 가 내보낸 고정 데이터 `Tests/SpriteAnim/hero.json`·`events.json` 을 원래 JSON 과 맞춰 보고, 태그를 프레임 순서로 펼쳐 길이를 누적하는 참조 모델로 재생기의 틱마다 프레임·끝남·대기열·지금 프레임 이벤트·들어선 이벤트를 확인한다. 판정 상자는 고정 데이터에서 이벤트와 같이 켜지고 꺼지는지, 피벗 기준 자리와 뒤집은 자리, 프레임마다 다른 키를 확인한다. `Tests/RenderTests.cpp` 의 `Render/sprite_anim` 은 `LoadSpriteAnim` 으로 읽은 시트를 네 가지 뒤집기로 그려 PNG 픽셀과 비교한다. 고정 데이터는 `Tests/SpriteAnim/make_hero.lua`·`make_events.lua` 로 다시 만든다(명령은 파일 머리말).
