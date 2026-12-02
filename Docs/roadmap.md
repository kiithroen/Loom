# 로드맵

언어와 샘플 게임([`game.md`](game.md))을 같이 키운다. 학습용이라 단계를 작게 자르고, 단계마다 그 부분의 구현 설명 문서를 같이 쓴다.
단계 하나는 "돌려 볼 수 있는 것 + 골든 테스트 + 설명 문서" 로 끝난다.

## 다음 작업

1. **스크립트 사용성 개선.** 실제 게임 스크립트 작성 마찰을 줄인다.
   - **정수 수학 함수** (`Source/Loom/StdLib.cpp`): 정수판 함수 `AbsInt`·`MinInt`·`MaxInt`·`ClampInt`를 추가한다.
   - **`track` 블록 위치 완화** (`Source/Loom/Compiler.cpp`): `if`·`while`·`for`·일반 블록 안에서 `track` 블록과 합류를 허용한다(`watch`·함수·중첩 `track`은 금지 유지).
   - **현재 상태 확인** (`Docs/scripts.md`): `state == 상태이름`·`state != 상태이름` 비교식을 도입해 컴파일 타임에 상태 이름을 검사한다.
   - **`const` 선언과 `switch`**: 전역·스크립트·지역에서 타입을 명시하는 컴파일 타임 `const`를 구현하고, C# 스타일 `switch`(암시적 fallthrough 금지, 빈 `case` 묶기 허용, `int`·`string`·`bool` 상수 `case`)를 추가한다.
   - **포맷 문자열 컴파일 타임 검사**: `HostFunction`에 포맷 인자 위치를 표시하고, 상수 포맷 문자열이 전달될 때 `{n}` 문법과 인자 개수를 컴파일 타임에 검사한다(변수는 기존 런타임 검사 유지).
2. **기본 문자열 라이브러리와 문자열 GC.**
   - `string + string` 연산자(암시적 변환 금지, `ToString`으로 명시 변환)와 UTF-8 코드 포인트(글자) 단위의 기본 문자열 함수(`StrLen`·`Substr`·`Find` 등)를 추가한다.
   - 인터닝을 유지하고 영구(상수)·동적 문자열을 분리한 잎(leaf) 전용 표시-청소 GC를 도입한다(`Value` POD 유지, 틱 끝 임계치 초과 시 자동 실행 및 수동 `CollectGarbage`).
3. **장기 확장 대비.**
   - **`object` 핸들 멤버 바인딩**: `ally.Hp`, `target.Damage(10)`처럼 핸들에 `.` 속성·메서드를 연결한다.
   - **값 타입 확장**: `vec3`·`vec4`·`quat`·`color` 등 16바이트 이하 수학·색상 값을 힙 할당 없이 연산할 수 있도록 `Value` 24바이트 확장과 호스트 등록 POD 값 타입을 검토한다.

## 참고

- 구조는 Uncharted 2 의 상태 스크립트(Jason Gregory, GDC 2009 "State-Based Scripting in Uncharted 2")를 따른다. 원본은 Scheme 문법이다
- VM 은 "The Implementation of Lua 5.0"(Ierusalimschy, de Figueiredo, Celes)의 레지스터 방식을 따른다
- 스크립트 패턴의 기준은 HD2DSoul 의 `Game/Data/Scripts/` (QuickJS 제너레이터 기반)이다
