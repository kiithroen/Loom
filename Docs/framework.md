# 게임 프레임워크

2계층 raylib 게임 프레임워크의 규약과 도구다. 동작 세부는 각 헤더 주석에, 계층과 빌드 타깃은 [`architecture.md`](architecture.md) 에 있다.

코드: `Framework/`
테스트: `Tests/FrameworkTests.cpp`, `Tests/FrameworkDataTests.cpp`, `Tests/SpriteAnimTests.cpp`, `Tests/TileCollisionTests.cpp`, `Tests/RenderTests.cpp`

## 월드 좌표와 틱

모든 게임은 `Framework/WorldSpace.h`(헤더만) 규약을 쓴다. C++ 월드 코드, 호스트 바인딩, `.loom` 스크립트, 데이터 파일이 모두 이 단위로 값을 주고받고, 새 게임도 다른 단위를 만들지 않는다.

| 항목 | 규약 |
|---|---|
| 위치 | 월드 픽셀(`float`), 1 이 캔버스 1 픽셀. 원점은 게임이 정한 월드(방·필드)의 왼쪽 위 |
| 축·각도 | +x 오른쪽, +y 아래. 라디안, 0 이 +x, 화면에서 시계 방향이 양수 |
| 기준점 | 충돌 모양(원·사각형)의 가운데. `x`·`y`·`w`·`h` 구조체는 `CenterBox`(`Left`·`Right`·`Top`·`Bottom`·`BoxesOverlap`), `x`·`y`·`radius` 구조체는 `CenterCircle`(`HitShapes.h`). 맞닿기만 하면 겹치지 않는다 |
| 비율 | px/s, px/s², rad/s. 한 틱 양은 `PerTick` 으로 바꾼다(`v += PerTick(a); x += PerTick(v)`) |
| 시간 길이 | 틱(`int`), 레이트는 `framework::kTickRate`. 데이터 파일의 초 값은 읽을 때 `SecondsToTicks` 로 바꾼다 |
| 타일 | 정수 칸 번호. `TileOrigin`·`TileCenter`·`WorldToTile`(음수도 아래로 내림)로 오간다 |
| 화면 | 카메라는 캔버스 왼쪽 위에 오는 월드 정수 픽셀. 그릴 자리는 `ToScreen(월드, 카메라)` |

- `RunApp` 은 흐른 시간을 모아 `loom::FixedLoop` 로 틱을 0번 이상 돌리고, 틱이 돌지 않은 프레임은 캔버스를 다시 그리지 않는다. 틱 레이트보다 자주 그리지 않고(데스크톱·안드로이드 `SetTargetFPS`) 틱 사이를 보간하지 않는다
- `SnapToPixel` 은 `floor(v + 0.5)` 라 0 을 지나도 반올림 방향이 같다. `ToScreen` 은 월드 좌표를 먼저 반올림하므로 카메라가 움직여도 오브젝트끼리의 간격이 흔들리지 않는다
- 경사에 선 발 높이는 `SnapFootY`(기울기는 `StandingSlopeDy`)로 정한다. 두 축을 따로 반올림하면 발이 1픽셀씩 떴다 앉는다
- 칸 크기, 카메라 따라가기, 위치에서 스프라이트를 맞추는 오프셋은 게임이 정한다

## 스프라이트 애니메이션

Aseprite 애니메이션을 태그 이름으로 재생한다. 데이터와 재생기는 `SpriteAnim.h`(raylib 없음), 그리기는 `SpriteAnimDraw.h` 다. 렌더러는 재생기의 지금 프레임만 읽는다.

내보내기는 `python Tools/export_aseprite.py <원본 폴더> <출력 폴더>` 다(설정은 스크립트의 `EXPORT_FLAGS`).

- `--list-tags`·`--list-layers` 가 있어야 태그와 셀 사용자 데이터가 JSON 에 들어간다. 태그 없는 시트는 재생할 수 없으므로 한 동작짜리도 태그로 묶는다
- 림 라이트가 텍셀마다 두 칸 안의 이웃을 읽으므로 스프라이트 둘레 두 텍셀을 비운다(`--border-padding`·`--shape-padding`)
- `pivot` 슬라이스가 그릴 위치에 맞출 점이고, 셀 사용자 데이터가 그 프레임의 이벤트 이름, 그 밖의 슬라이스가 판정 상자다. 상자는 이름이 같은 이벤트가 있는 프레임에서만 켜진다

`ParseAsepriteSheet` 가 JSON 을 `SpriteAnimSet` 으로 읽고(이벤트는 시트마다 `kMaxAnimEvents` 개까지), `SpriteAnimator` 가 재생한다.

- 재생기는 세트를 가리키는 값 타입이라 시뮬레이션 엔티티에 넣고 고정 틱마다 `Step` 을 부른다. 세트를 다시 읽으면 새 세트를 `Bind` 한 뒤 옛 세트를 버린다
- `Play` 는 같은 태그가 돌고 있으면 그대로 둔다(`restart` 면 처음부터). 이어 틀 때는 옵션을 쓰지 않으므로 배속은 `SetSpeed` 로 바꾼다. `PlayInPhase` 는 프레임 수와 방향이 같은 태그로 위상을 이어 바꾸고(달리기와 달리며 쏘기), `Queue` 는 다음에 틀 태그 하나다
- 시간은 정수(ms × 틱 레이트)라 누적 오차가 없다. 시작한 뒤 첫 `Step` 의 첫 틱은 시간을 더하지 않으므로 한 틱 안에서 `Play` 다음 `Step` 을 불러도 첫 프레임이 제 길이만큼 보인다
- `HasEvent`(지금 프레임)는 "이 프레임 동안" 켤 일(판정 상자)에, `JustEntered`(지난 `Step` 에 들어선 모든 프레임, 그려지지 않고 지나간 프레임 포함)는 한 번만 일어날 일(소리, 발사)에 쓴다
- `DrawAnim` 은 피벗이 화면 픽셀 `(x, y)` 에 오게 그린다. 상자 `AnimBoxAt` 은 헤드리스라 시뮬레이션 판정에 쓴다. 월드 위치와 피벗을 맞추는 방법은 게임이 정한다

## 타일 충돌

`TileCollision.h`(raylib 없음)는 회전 없는 사각형 몸통을 칸 모양 격자에 맞대 옮기고(`MoveBox`) 사각형·원·선분으로 격자를 묻는다. 상태가 없다.

- 칸 모양(`TileShape`)은 빈칸, 꽉 찬 칸, 원웨이(윗면만), 바닥 경사(45도, 2:1, 반칸 블록)다. 경사 칸은 빗면 아래가 고체다. 완만한 경사의 반칸 변은 옆 칸의 같은 높이 변과 맞닿아야 하며(`GentleSlopeJoined`, 맵을 읽을 때 확인한다), 끊기면 걷는 몸통을 벽처럼 막는다
- `TileGrid` 는 칸 모양 함수를 받는 보기라 context 를 소유하지 않는다. 맵 밖 칸은 게임이 정한다
- `MoveBox` 는 한 번에 두 축 모두 칸 한 칸보다 짧게 옮겨야 한다. 가로를 먼저 옮기고 세로를 옮긴다(축을 나눠야 바닥을 달리다 모서리에 걸리지 않는다). 막히면 면에 붙이고 `TileMove` 를 돌려주며, 막힌 축의 속도는 게임이 지운다. `stickToFloor` 면 내리막에서 뜨지 않는다. 원웨이는 옮기기 전 발이 윗면 위(같은 높이 포함)에 있었을 때만 바닥이다
- 칸 경계에 딱 닿은 모서리는 다음 칸과 겹치지 않는 것으로 친다(`kTileEdge`). 겹침 질의(`OverlapsSolid`·`OverlapsSolidCircle`)와 시야는 원웨이를 보지 않는다
- `RaycastSolid` 는 선분이 지나는 칸을 차례로 보며 처음 닿는 곳과 바깥쪽 법선을 주고, `LineOfSight` 는 닿지 않는지다. 스치기만 하거나 끝점이 칸 경계에 정확히 있으면 닿지 않는다.

해답기(solver)는 두지 않는다. 쌓이거나 무너지는 프랍, 회전하는 충돌 모양, 관절·로프, 서로 부딪히는 동적 몸통 여럿이 필요해지면 이 모듈을 키우지 않고 물리 엔진을 들인다. 칸 격자와 사각형 몸통으로 되는 것(부서지는 프랍, 밀리는 상자)은 게임이 이 모듈 위에서 한다.

## 프로파일러

`Profiler.h`(헤더만)는 프레임 안의 이름 붙은 구역 시간을 계층으로 모아 최근 `Profiler::kHistory` 프레임의 평균·최대·자기 시간과 카운터를 보인다.

- 개발 구성(`LOOM_DEV`)에서 `F2`·네 손가락 터치로 HUD 를 켜고, 끌 때 보고서를 로그에 남긴다. 출시 구성에는 HUD 와 그 조작이 없고, `Profiler` 와 구역 표시는 남아 캡처 도구가 직접 켜서 잰다. 켜져 있을 때 `F4` 는 렌더 모드(`HDR+bloom`·`HDR`·`LDR`, CRT 게임은 `CRT`·`LDR`), `F8` 은 GPU 동기 측정(`GpuSync.h`)을 바꾼다
- 앱 루프 구역은 `Input`, `Update`/`Tick`, `Render`/`Flush`, `PostFx`, `Present`/`ProfilerHud`, 기다리는 구역 `Swap+Wait` 다. 바쁜 시간은 프레임에서 기다리는 구역을 뺀 것이다
- 게임은 `LOOM_PROFILE_SCOPE("이름")`·`LOOM_PROFILE_IDLE_SCOPE`·`SetCounter` 를 쓴다. 이름은 프로그램 끝까지 사는 문자열이다. 구역은 단계 단위로 건다(적 하나마다 걸면 재는 비용이 더 크다)
- 한 스레드에서만 쓴다. `BeginFrame` 을 부르지 않는 테스트·벤치에서는 구역 표시가 아무것도 하지 않는다
- 웹은 시각이 거칠어 평균만 믿을 만하다. GPU 동기 측정은 CPU 와 GPU 가 겹쳐 돌지 못하게 하므로 단계 비교에만 쓰고 프레임 예산은 끈 상태로 본다

## 디버그 UI

Dear ImGui·rlImGui 사이드 패널이다. `DebugUi.h`(`framework::DebugUi`)가 패널과 공통 탭을 갖고 게임은 자기 탭(`DebugTab`)을 앞에 더한다. `loom_topview`·`loom_sideview`·`loom_survivor` 가 링크하고, 게임 탭은 탑다운에만 있다.

- 빌드: CMake 옵션 `LOOM_ENABLE_DEBUG_UI`(데스크톱 기본 켜짐, 웹·안드로이드는 꺼짐)를 켜면 `game_debug_ui` 가 같은 이름의 매크로를 공개로 정의한다. 게임은 개발 구성(`Debug`·`RelWithDebInfo`)에서만 링크하므로 출시 구성에는 패널이 없고, 패널 코드는 `LOOM_DEV` 전용 API 를 따로 가드하지 않고 쓴다. `LOOM_DEV` 는 패널을 끈 빌드에도 정의된다
- 시간 조절 `DebugTime.h`(`DebugTimeControl`)는 패널을 꺼도 쓴다. 게임은 프레임마다 `ConsumeSteps` 로 돌릴 틱 수를 받는다
- **Loom / Time** 탭: 일시정지·1틱 걸음·배속, 게임 디버그 HUD 토글, 틱 통계, 런타임 오류, 인스턴스·트랙 인스펙터, 추적 로그(HUD 를 켰을 때만 모은다)
- **Render** 탭: 블룸·비네트·LUT 비율(HDR)이나 CRT(LDR)를 실행 중에 바꿔 보고, `Copy as C++` 로 기본값과 다른 필드를 C++ 대입 줄로 복사한다
- `F1`·`` ` `` 로 열면 창을 패널 폭만큼 넓히고 캔버스가 비킨다. 게임 루프는 계속 돌고, ImGui 가 마우스·키보드를 쓰는 동안만 게임 입력을 막는다(`AppHooks::shouldBlockMouse`·`shouldBlockKeyboard`)

## 플랫폼 셸 파일

raylib 을 쓰는 `game_framework` 파일이다.

| 파일 | 역할과 규칙 |
|---|---|
| `App.*` | `RunApp`(플랫폼별 메인 루프), `AppConfig`·`AppHooks`, `Canvas`(가상 해상도, 정수 배율 출력, UI 레이어). 프레임이 멈추기 전(웹 탭 숨김, 안드로이드 포커스 잃음)에 `onSuspend` 를 부른다. `ApplyPostFx` 는 캔버스 패스 밖에서 부른다(raylib 렌더 텍스처 모드는 겹칠 수 없다). UI 레이어는 CRT 를 받지 않으므로 CRT 게임은 UI 를 캔버스에 그린다 |
| `GraphicsBaseline.*` | 데스크톱 GL 3.3, 안드로이드 GLES 3.1, 웹 WebGL 2 와 RGBA16F 렌더 타깃이 기준이고 대체 경로는 없다(못 미치면 안내 화면과 `GRAPHICS:` 로그) |
| `SceneShader.*`, `SpriteGlow.h` | HDR 캔버스(`AppConfig::hdr`)의 표준 스프라이트 셰이더, `SpriteMaterial`, 빛. HDR 캔버스는 `ClearCanvas` 로 지우고 캔버스 패스 안에서 `BeginShaderMode` 를 쓰지 않는다. `SetSpriteMaterial` 은 배치를 끊으므로 같은 머티리얼끼리 모아 그린다. 알파 `255 - n` 은 발광 텍셀로 예약해 반투명에 쓰지 않는다 |
| `PostFx.*`, `Crt.*` | HDR 블룸·비네트·색수차·색 보정 LUT(`ColorLut`, 스트립 형식은 헤더, 색 보정에 쓸 항등 스트립은 `Tools/make_color_lut.py` 가 만든다)와 LDR 캔버스의 CRT 출력. 톤매핑이 없어 1.0 이하 팔레트 색은 그대로 나온다 |
| `AudioPlayer.*` | 효과음과 BGM·루프 효과음(메모리 WAV 의 `Music`). BGM 을 `AudioStream` 에 직접 채우지 않는다(raylib 하위 버퍼가 장치 주기만큼 커져 모자란 몫이 무음이 된다) |
| `AssetDir.h`, `Storage.*` | 에셋 뿌리(`GameAssetRoot`·`FrameworkAssetRoot`)와 저장 파일(`AppConfig::storageId`). 안드로이드는 APK 에셋을 순회할 수 없어 빌드가 적은 `manifest.txt` 순서로 읽는다. 웹은 IndexedDB 를 다 불러온 뒤 `onInit` 을 부른다 |
| `AtlasTexture.*`, `DebugFont.*`, `ErrorStrip.h` | 실루엣 사본을 붙인 아틀라스 텍스처, 한글 디버그 글꼴, 오류 띠. 띠는 첫 줄만 보이므로 전문은 `LogScriptError` 가 로그에 남긴다 |
| `GpuSync.*`, `FrameSheet.*`, `AndroidGlue.h` | GPU 동기 측정, 캡처 도구의 프레임 시트 PNG, 안드로이드 네이티브 앱 구조체 접근 |

## 헤드리스 도구 파일

raylib 없이 돌아 `*_sim` 과 헤드리스 테스트도 쓸 수 있다.

| 파일 | 역할과 규칙 |
|---|---|
| `HotReload.h`, `ScriptCounters.h`, `Synth.*`, `Silhouette.h`, `TextFit.h` | 데스크톱 개발 구성의 핫 리로드 판단, 스크립트 통계 카운터, 결정적 칩튠 합성, 실루엣 사본, 글줄 자르기 |
| `Input.h`, `InputBindings.h` | `InputState`·`Button` 과 바인딩 표(`AppConfig::bindings`). 기본 배치가 없어 표가 비면 키보드·마우스·패드 입력이 없다. 개발 키(`F1`·`F2`·`F4`·`F8`·`F11`)는 표와 상관없다 |
| `TouchStick.h`, `TouchTaps.h` | 터치 스틱·버튼 배치와 탭 모드(`AppHooks::touchTapMode`). 스틱으로 고르는 화면에서는 탭 모드를 끈다 |
| `Options.h`, `OptionsMenu.h` | 공통 옵션(`settings.txt`, 모르는 키를 남겨 게임이 같은 파일에 키를 더할 수 있다)과 설정 화면 규칙 |
| `Ldtk.*` | LDtk 프로젝트 읽기(`ldtk::ParseProject`, 레벨 따로 저장·여러 월드·레이어 오프셋은 실패). JSON 은 `Loom/Json.h` 로 읽는다 |
| `HitShapes.h` | 가운데 기준 원·사각형 겹침과 선분 진입 비율. 밀어내지 않는다 |
| `ScreenFx.h` | 남은 틱에 비례해 줄어드는 세기 `FxPulse`·`ScreenShake`. 난수를 쓰지 않는다 |

## 모드

- 모드는 게임 에셋 폴더의 `Mods/<모드>/Scripts/` 에 둔 `.loom` 이다. 기본 `Scripts/` 위에 모드를 순서대로 얹어 한 모듈로 컴파일한다(`loom::ListModDirs`·`framework::ModDirs(assetRoot, "Scripts")`, `ScriptRuntime::LoadDirectory` / `LoadDirectoryWithReport`, `loom::CheckModOverlay`, `loom::OverlayByName`)
- 얹는 순서는 모드 폴더 이름의 UTF-8 바이트 오름차순이다. 순서를 정하려면 폴더 이름 앞에 자릿수를 맞춘 숫자 접두사를 붙인다(예: `010_A`, `020_B`). 자릿수가 다르면 `10_A` 가 `9_B` 보다 앞선다
- 같은 상대 경로의 파일은 뒤 층 것으로 바뀌고 새 경로의 파일은 더해진다. 두 모드가 같은 파일을 바꾸면 뒤 모드 것이 남고 오류도 경고도 없다. 바꾼 기록은 두 모드 모두 리포트의 `replacedFiles` 에 남는다
- 앞선 층과 대소문자만 다른 경로는 그 모드의 오류다. 메시지는 `앞선 층의 파일과 대소문자만 다르다: <경로> (앞선 층: <앞선 경로>)` 이고 경로는 모드 하위 폴더 기준이다. 오류로 빠진 모드는 뒤 모드를 검사할 때 없는 것으로 본다. 같은 층 안에서 대소문자만 다른 파일(대소문자 구분 파일 시스템)은 오류가 아니고 따로 둔다
- 대소문자 오류와 폴더 읽기 실패는 컴파일 오류와 같이 다룬다. 첫 로드 또는 `isolateOnReload = true` 이면 그 모드만 빼고 읽는다. 남은 모드를 얹은 읽기가 실패하면(컴파일 오류, `ModuleCheck` 거절, 스케줄러 생성 실패) 모드를 순서대로 하나씩 얹어 정상 모드는 살리고 문제 모드만 격리한다. 하나씩 얹을 때마다 받아들인 층만으로 대소문자를 다시 보므로, 컴파일로 빠진 모드와 대소문자만 달라 빠졌던 모드는 살아난다. 일반 핫 리로드(`isolateOnReload = false`)에서는 대소문자 오류든 컴파일 오류든 실패하고 돌던 모듈을 그대로 둔다. 기본 `Scripts/` 만으로도 실패하면 모드와 상관없이 실패한다. 모드 파일 오류의 위치는 모드 폴더를 붙인 경로다
- `ScriptLoadReport` 는 모드별 포함 여부(`loaded`)·격리 사유(`error`)·같은 경로로 바꾼 앞선 층 파일(`replacedFiles`)을 담는다. `error` 는 실패하면 오류 전문이고(대소문자 오류로 실패했으면 원인 모드마다 `모드 <번호>(<폴더>): <오류>`), 성공해도 뺀 모드가 있으면 모드마다 `모드 <번호>(<폴더>): <오류>` 덩어리를 잇고 첫 줄 머리말은 `모드를 빼고 읽었다: ` 또는 `일부 모드를 빼고 읽었다: ` 다. 경고 줄은 없다. `LoadDirectory` 의 `error` 도 같은 문자열이고, 샘플 게임은 성공해도 비어 있지 않은 `error` 를 로그와 오류 띠로 보인다. `anyModFailed` 는 모드를 빼고 성공한 로드에서만 참이고, 실패한 로드는 원인을 가리지 않는다
- `LastLoadReport()` 는 지금 돌고 있는 모듈을 만든 로드의 리포트다. 돌던 모듈을 그대로 두는 실패는 `LoadDirectoryWithReport` 의 `report` 로만 알리고 바꾸지 않는다. 모듈이 없을 때의 실패는 그 실패 리포트로, 디렉터리가 아닌 `Load*` 로 바꾸면 모드 없는 성공 리포트로 바뀐다
- 데스크톱만 읽는다. 배포 묶음은 실행 파일 옆 `Mods/`, 개발 중에는 `Game/<게임>/Mods/` 이다. 웹·안드로이드는 에셋이 묶여 있어 읽지 않는다. 개발 구성의 핫 리로드는 `Mods/` 도 보고, 다시 읽을 때 모드 목록도 다시 만든다
- 스크립트 밖의 파일은 게임이 같은 규칙으로 얹는다(`framework::ModDirs(assetRoot, "Data")`, `loom::CheckModOverlay`, `loom::OverlayByName`). 탑다운은 `Data/` 를 얹는다([`sample_topview.md`](sample_topview.md) "데이터 파일")
- 모드가 쓰는 API 는 그 게임의 `host_manifest.json` 이다. 모드는 `loom check --host <매니페스트> --mod Mods/<모드>/Scripts [--mod ...] Scripts` 로 검사한다. `--mod` 는 모드의 `Scripts` 폴더이고 적은 순서대로 얹는다(게임과 같게 하려면 폴더 이름 순서로 적는다). 대소문자 오류는 `<모드 폴더>: <오류>` 로 찍고 종료 코드 1 로 끝난다. 언어 서버는 모드 파일을 기본 `Scripts` 위에 그 모드를 얹은 프로젝트로 묶는다([`editor.md`](editor.md) "프로젝트 묶기")
- 모드 스크립트 작성 규칙:
  - 기본 스크립트는 `namespace` 없이 전역에 두고, 한 파일 안에서만 쓰는 맨 바깥 선언(함수·상수·표·`enum`·`record`)은 `private` 로 둔다. 호스트가 이름으로 찾는 `script` 는 공용으로 둔다
  - 스크립트 멤버(필드·함수·상수·시그널)는 기본이 private 라 모드의 자손 스크립트가 같은 이름을 선언해도 기본 스크립트의 코드가 바뀌지 않는다. 자손이 쓰거나 바꿀 멤버와 호스트·데이터가 이름으로 읽고 쓰는 필드·상수에만 `public` 을 붙인다. 자손은 조상의 공용 필드·공용 함수·상태·핸들러를 `override` 로 바꾼다
  - 모드의 새 파일은 `Scripts/<모드 이름>/` 아래에 두고 `namespace <모드 이름>;` 을 적으며, 파일 안에서만 쓰는 선언은 `private` 로 둔다. 새 파일이 기본 파일이나 다른 모드 파일을 같은 경로로 실수로 바꾸지 않고, 이름도 겹치지 않는다
  - 기본 파일을 바꾸는 모드 파일은 기본과 똑같은 경로에 두고, 원래 파일의 공용 선언(이름·`namespace`·시그니처)을 지킨다. 다른 파일이 그 선언을 부르기 때문이다. `private` 선언은 자유롭게 바꾼다

## 지원하지 않는 것

| 기능 | 빠진 것 |
|---|---|
| 스프라이트 | 여러 파일을 시트 하나로 묶기, 태그·레이어·슬라이스 사용자 데이터, 프레임마다 다른 피벗, 역재생, 블렌딩 |
| 타일 충돌 | 천장 경사, 그 밖의 기울기, 사각형이 아닌 몸통의 이동, 회전, 몸통끼리 밀어내기, 연속 충돌 |
| 모드 | 에셋 덮어쓰기, 모드 켜고 끄기 목록, 모드끼리의 의존과 순서 지정(폴더 이름 순서뿐이다), 파일 일부만 바꾸기 |
