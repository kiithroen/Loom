# 값 타입 (vec2 · vec3 · vec4 · quat · color)

코드: [`Include/Loom/Value.h`](../Include/Loom/Value.h), [`Source/Loom/CompilerDetail.h`](../Source/Loom/CompilerDetail.h)(정적 타입), [`Source/Loom/CompilerExpr.cpp`](../Source/Loom/CompilerExpr.cpp)(타입 계산·식 방출), [`Source/Loom/Operations.cpp`](../Source/Loom/Operations.cpp), [`Source/Loom/Vm.cpp`](../Source/Loom/Vm.cpp), [`Source/Loom/StdLib.cpp`](../Source/Loom/StdLib.cpp). 테스트: `Tests/Compiler/vec2.loom`, `Tests/Vm/vec2.loom`, `Tests/Compiler/value_types.loom`, `Tests/Vm/value_types.loom`.

## 개념

2D·3D 게임에서 자주 쓰는 고정 크기 수학·색상 값 타입이다. 모두 16바이트 이하 `float` 기반 POD 구조체이므로 `Value`(24바이트) 안에 힙 할당 없이 그대로 들어간다.
지금 샘플 게임 스크립트는 `vec2` 만 쓴다. `vec3`·`vec4`·`quat` 와 3D 표준 함수는 3D 게임과 3D 엔진 임베드를 위해 둔다(빼도 `Value` 크기는 `color` 때문에 그대로다).

| 타입 | C++ 구조체 | 크기 | 기본값 | 멤버 |
|---|---|---|---|---|
| `vec2` | `loom::Vec2` | 8바이트 | `(0.0, 0.0)` | `x`, `y` |
| `vec3` | `loom::Vec3` | 12바이트 | `(0.0, 0.0, 0.0)` | `x`, `y`, `z` |
| `vec4` | `loom::Vec4` | 16바이트 | `(0.0, 0.0, 0.0, 0.0)` | `x`, `y`, `z`, `w` |
| `quat` | `loom::Quat` | 16바이트 | `(0.0, 0.0, 0.0, 1.0)` | `x`, `y`, `z`, `w` |
| `color` | `loom::Color` | 16바이트 | `(0.0, 0.0, 0.0, 1.0)` | `r`, `g`, `b`, `a` |

## 생성과 연산

- **생성**: `vec2(x, y)`, `vec3(x, y, z)`, `vec4(x, y, z, w)`, `quat(x, y, z, w)`, `color(r, g, b)` 또는 `color(r, g, b, a)`. 각 인자는 `int` 또는 `float` 이며 `float` 로 변환해 저장한다. 3인자 `color` 의 `a` 는 `1.0` 이다.
- **벡터 연산 (`vec2`·`vec3`·`vec4`·`color`)**: `+`, `-`, `* 수`, `수 *`, `/ 수`, `+=`·`-=`·`*=`·`/=`, `==`·`!=`.
- **색상 곱**: `color * color` 는 성분별 곱이다.
- **쿼터니언 연산**: `quat * quat` (해밀턴 곱), `quat * vec3` (벡터 회전), `-quat`, `==`·`!=`.
- **단항 `-`**: `vec2`, `vec3`, `vec4`, `quat` 에서 지원한다(`color` 는 지원하지 않는다).

## 바이트코드와 상수 접기

- `MAKEVEC2 A B C`: `R[A] = vec2(R[B], R[C])`
- `MAKEVEC3 A B`, `MAKEVEC4 A B`, `MAKEQUAT A B`, `MAKECOLOR A B`: 연속 레지스터 `R[B..B+N-1]` 로 생성한다.
- `GETX`·`GETY`·`GETZ`·`GETW`: 성분 읽기(`.x/.r`, `.y/.g`, `.z/.b`, `.w/.a`).
- `ADDV`, `SUBV`, `MULVS`, `DIVVS`, `MULV`, `NEGV`: VM 과 컴파일러 상수 접기가 `Operations.cpp` 의 같은 계산을 쓴다.

## 호스트 바인딩과 표준 함수

- C++ `loom::Vec2`, `loom::Vec3`, `loom::Vec4`, `loom::Quat`, `loom::Color` 가 스크립트 타입과 대응한다(`Host::Bind`, `Host::Property`, `SpawnScript` 초기 필드값).
- 표준 함수: `Lerp`, `Length`/`Distance`/`Normalize`/`Dot`, `Length3`/`Distance3`/`Normalize3`/`Dot3`/`Cross`/`Lerp3`, `Length4`/`Dot4`/`Normalize4`, `QuatIdentity`/`QuatFromAxisAngle`/`QuatNormalize`/`QuatConjugate`/`QuatSlerp`, `LerpColor`.
