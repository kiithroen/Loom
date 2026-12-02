# vec2

코드: [`Source/Loom/Value.h`](../Source/Loom/Value.h)(`Vec2`, `Value`), [`Source/Loom/Compiler.cpp`](../Source/Loom/Compiler.cpp), [`Source/Loom/Operations.cpp`](../Source/Loom/Operations.cpp), [`Source/Loom/Vm.cpp`](../Source/Loom/Vm.cpp), [`Source/Loom/StdLib.cpp`](../Source/Loom/StdLib.cpp). 테스트: `Tests/Compiler/vec2.loom`, `Tests/Vm/vec2.loom`.

## 개념

2차원 위치와 방향을 나타내는 값 타입이다. `float` 성분 둘(`x`, `y`)을 묶어 8바이트로 표현하므로 `Value`(16바이트) 안에 힙 할당 없이 그대로 들어간다.

## 문법과 연산

- **선언·기본값**: `vec2 v;` 의 기본값은 `(0.0, 0.0)` 이다.
- **생성**: `vec2(x, y)`. 각 인자는 `int` 또는 `float` 이며 `float` 로 변환해 저장한다.
- **성분 읽기**: `v.x`, `v.y` (`float`).
- **연산**: `vec2 + vec2`, `vec2 - vec2`, `vec2 * 수`, `수 * vec2`, `vec2 / 수`, `-vec2`, `+=`·`-=`·`*=`·`/=`, `==`·`!=`.

## 바이트코드와 상수 접기

- `MAKEVEC2 A B C`: `R[A] = vec2(R[B], R[C])`
- `GETX A B`, `GETY A B`: `R[A] = R[B].x` / `R[B].y`
- `ADDV`, `SUBV`, `MULVS`, `DIVVS`, `NEGV`: VM 과 컴파일러 상수 접기가 `Operations.cpp` 의 같은 계산을 쓴다.

## 호스트 바인딩과 표준 함수

- C++ `loom::Vec2` 가 스크립트의 `vec2` 와 대응한다(`Host::Bind`, `Host::Property`, `SpawnScript` 초기 필드값).
- 표준 함수: `Length(vec2) -> float`, `Distance(vec2, vec2) -> float`, `Normalize(vec2) -> vec2`, `Dot(vec2, vec2) -> float`.
