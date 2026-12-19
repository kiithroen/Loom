# 로드맵

Loom 은 게임 스크립트용 코루틴 미니언어와 C++20 VM 이다. 이 저장소에는 언어(`Include/Loom/`, `Source/Loom/`), 언어 서버(`Source/Lsp/`, `Tools/vscode-loom/`), raylib 프레임워크(`Framework/`), 샘플 셋이 있다([`architecture.md`](architecture.md)).

| 샘플 | 검증하는 것 | 렌더링 결 |
|---|---|---|
| 탑다운 [`sample_topview.md`](sample_topview.md) | 진행 저장·소리·터치 조작까지 갖춘 게임 형식 | 레트로: LDR 캔버스, CRT 출력 |
| 횡스크롤 [`sample_sideview.md`](sample_sideview.md) | 다른 장르에서의 계층 분리, LDtk 방, 타일 충돌 | 모던: HDR 캔버스, 블룸, 점광원 림 라이트·확산 |
| 서바이버 [`sample_survivor.md`](sample_survivor.md) | 스킬 스크립트, 대량 몬스터의 스크립트·C++ 층 나누기 | 기본: HDR 캔버스, 블룸 |

렌더링 기능을 더할 때는 결이 맞는 샘플에 붙인다.

## 다음 작업

샘플 셋은 목표 범위가 다 들어갔고, 셋 다 PC·웹·안드로이드 빌드가 있다.

- **호스트 함수의 인자와 반환이 호스트 enum 타입을 받게 한다.** 지금 `HostType` 에는 enum 이 없어 `host.Enum` 으로 건 enum 을 받는 함수에 다른 enum 이나 정수를 넘겨도 통과한다

## 후보

잡힌 작업이 아니다. 필요해지면 "다음 작업"으로 올린다.

- **언어**: 미뤄 둔 기능은 각 문서 끝의 "아직 안 하는 것" 표에 있다
- **렌더링**: HDR 캔버스 위의 노멀맵 조명(여러 방향광 포함)
- **타일 충돌**: 부서지거나 한 방향으로 밀리는 프랍을 게임이 이 모듈 위에서 하는 것, 탑다운·서바이버의 충돌을 이 모듈로 옮길지 정하는 것([`framework.md`](framework.md) "타일 충돌")

## 참고

- 구조는 Uncharted 2 의 상태 스크립트(Jason Gregory, GDC 2009 "State-Based Scripting in Uncharted 2")를 따른다. 원본은 Scheme 문법이다
- VM 은 "The Implementation of Lua 5.0"(Ierusalimschy, de Figueiredo, Celes)의 레지스터 방식을 따른다
