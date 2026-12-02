# 샘플 게임

Loom 으로 스크립트를 짜는 탑다운 실시간 액션 로그라이크다. 목적은 언어 검증이다. 게임 기능은 스크립트로 쓸 거리가 생기는 만큼만 늘린다.

## 짜임

| 항목 | 내용 |
|---|---|
| 엔진 | C++ + raylib (FetchContent 5.5) |
| 자리 | 이 저장소의 `Game/` (`World.h`/`World.cpp`, `Main.cpp`, `Scripts/Common.loom`, `Scripts/Enemy.loom`) |
| 시점 | 탑다운. 중력·점프·발판이 없고 타일 충돌만 있다 |
| 아트 | 도형과 색상 코드(피격 번쩍임, 텔레그래프 링, 공격 범위 링) |
| 로직 | 고정 틱(`game::kTickRate`, 스크립트의 `wait` 단위와 같다). 헤드리스 `game::World` 를 창 루프와 테스트 러너가 같이 쓴다. 창 루프는 프레임 시간을 모아 고정 틱만큼 `World::Step` 을 돌리고, 공격 입력은 다음 고정 틱이 소비할 때까지 남겨 둔다 |

## 호스트 바인딩

`game::World` 가 스크립트에 거는 속성과 함수다. 모든 적 바인딩은 `HostSelf` (`call.self`)로 부른 스크립트 인스턴스에 해당하는 적을 찾아 동작한다.

| 이름 | 종류 | 하는 일 |
|---|---|---|
| `obj.Pos` | `object` 속성 | 적의 위치(`vec2`). `self.Pos` 로 읽는다 |
| `obj.Hp` | `object` 속성 | 적의 체력. `self.Hp` 로 읽는다 |
| `obj.IsAlive` | `object` 속성 | 대상 오브젝트 핸들이 아직 살아 있는지 돌려준다 |
| `obj.Send(fmt, ...)` | `object` 메서드 | 대상 오브젝트에 이벤트를 보낸다. 대상이 사라졌으면 `false` |
| `PlayerPos()` | 함수 | 플레이어 위치(`vec2`) |
| `WaitMoveTo(target, speed)` | 멈추는 함수 | 목표 위치(`vec2`)까지 이동한다. 상태 전환 등으로 끊기면 `onCancel` 로 이동을 멈춘다 |
| `MoveTowardPlayer(speed)` | 함수 | 한 틱 동안 플레이어 쪽으로 이동 속도를 준다 |
| `StopMove()` | 함수 | 이동 목표와 속도를 지운다 |
| `SetTelegraph(on)` | 함수 | 공격 예고 표시를 켜고 끈다 |
| `MeleeAttack(range, damage)` | 함수 | 사거리 안에 플레이어가 있으면 피해를 준다 |
| `SetDead()` | 함수 | 적을 사망 상태로 표시한다 |
| `Log(fmt, ...)` | 함수 | 하단 로그 줄에 포맷된 메시지를 남긴다 |

`World::Reset()` 은 `Enemy` 인스턴스 2개를 만들고, `SpawnScript("Enemy", fields)` 로 각 적의 순찰 좌표(`_patrolA`, `_patrolB`), 순찰 속도(`_patrolSpeed`), 감지 거리(`_aggroRange`), 동료 핸들(`_ally`)을 다르게 넘긴다.

## 조작

| 키 | 동작 |
|---|---|
| WASD / 화살표 | 이동 |
| Space | 근접 공격 |
| R | 시뮬레이션 리셋 |
| F5 | `Scripts/` 디렉터리의 `.loom` 파일 전체 다시 읽기. 컴파일 오류나 `Enemy` 스크립트가 없으면 오류만 보이고 돌던 스크립트를 그대로 둔다 |

## 검증

`Tests/Runner.cpp` 의 `Game/enemy_script` 가 `game::World` 를 헤드리스로 돌려 `Patrol → Chase → Attack → Stagger → Dead` 전환과 `WaitMoveTo` 취소, `Attack` `exit` 정리를 틱 단위로 확인한다.

## 나눠 맡는 것

| Loom 스크립트 | C++ |
|---|---|
| 적 AI, 보스 단계 | 렌더링, 입력, 사운드 |
| 방 이벤트(문 잠금, 웨이브, 보상) | 충돌, 이동, 히트박스, 투사체 |
| 상호작용 오브젝트(상자, 문, 레버) | 맵 생성, 길 찾기 |
| | 주인공 조작, 체력과 피해 계산 |
| | 스크립트에 거는 동사 |

## 정하지 않은 것

- 게임 이름
