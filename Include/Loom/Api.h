#pragma once

// 공개 기호 표시. 공개 헤더의 클래스와 .cpp 에 정의가 있는 자유 함수에 단다.
// 기본은 비어 있어 정적 라이브러리 빌드(CMake 샘플·테스트)는 그대로다. Loom 을 DLL 경계 너머로 쓰는 임베더가
// 컴파일 정의로 채운다. 예: Unreal 은 Loom 을 컴파일하는 모듈에서 DLLEXPORT, 그 모듈을 쓰는 모듈에서 DLLIMPORT
#ifndef LOOM_API
#define LOOM_API
#endif
