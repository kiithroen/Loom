# 로드맵

언어와 샘플 게임([`game.md`](game.md))을 같이 키운다. 학습용이라 단계를 작게 자르고, 단계마다 그 부분의 구현 설명 문서를 같이 쓴다.
단계 하나는 "돌려 볼 수 있는 것 + 골든 테스트 + 설명 문서" 로 끝난다.

## 다음 작업

1. **스크립트 사용성 개선.** 실제 게임 스크립트 작성 마찰을 줄인다.
   - **문맥 키워드 완화** (`Source/Loom/Lexer.cpp`, `Parser.cpp`): `initial`·`enter`·`exit`·`update`·`on`·`until` 등 위치가 정해진 키워드를 전역 예약어에서 풀어 변수·필드 이름으로 쓸 수 있게 한다.
   - **정수 수학 함수** (`Source/Loom/StdLib.cpp`): `Abs`·`Min`·`Max`·`Clamp`가 `float`만 돌려주는 불편을 해소한다(정수판 추가, 오버로드, 또는 형변환 도입).
   - **`track` 블록 위치 완화** (`Source/Loom/Compiler.cpp`): `if`·`while`·`for` 등 일반 블록 안에서도 `track` 블록과 합류를 쓸 수 있게 한다.
   - **현재 상태 확인** (`Docs/scripts.md`): 스크립트 바로 아래의 `update`에서 중복 `bool` 필드 없이 현재 상태를 확인하거나 특정 상태에서 전역 `update`를 끌 수 있게 한다.
   - **`const` 선언과 `switch`**: 렉서에 예약만 된 `const` 구현 및 `switch` 문장 추가.
   - **포맷 문자열 컴파일 타임 검사**: 상수 포맷 문자열을 받는 호스트 함수의 `{n}` 인자 번호 오류를 컴파일 타임에 잡는다.
2. **기본 문자열 라이브러리.** 잇기·자르기·찾기 같은 함수. 실행 중 문자열이 생기므로 문자열 전용 표시-청소 GC 를 같이 넣는다(문자열은 다른 값을 가리키지 않는 잎이라 표시가 단순하다. 틱 사이에 돌린다).

## 참고

- 구조는 Uncharted 2 의 상태 스크립트(Jason Gregory, GDC 2009 "State-Based Scripting in Uncharted 2")를 따른다. 원본은 Scheme 문법이다
- VM 은 "The Implementation of Lua 5.0"(Ierusalimschy, de Figueiredo, Celes)의 레지스터 방식을 따른다
- 스크립트 패턴의 기준은 HD2DSoul 의 `Game/Data/Scripts/` (QuickJS 제너레이터 기반)이다
