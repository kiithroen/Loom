#pragma once

#include "raylib.h"

namespace framework {

// 프레임워크가 싣는 한글 디버그 글꼴(Neo둥근모 neodgm.ttf, 16px 도트, Framework/Assets/Fonts). 오류 띠처럼 개발 중에 보는 글자에
// 쓰고, 게임 화면의 글꼴은 게임마다 따로 고른다(횡스크롤 샘플은 고르기 전까지 UI 레이어 한글 글자에 쓴다). ASCII·라틴-1·일반 구두점·화살표·한글 호환 자모·한글 음절 11172자 중 글꼴에 있는
// 글자를 싣고, 없는 글자는 '?' 로 그린다. 도트가 흐려지지 않게 kDebugFontSize 의 정수 배로만 그린다. 메인 스레드에서만 쓴다
inline constexpr int kDebugFontSize = 16;
// 글꼴 아틀라스 텍스처의 폭(픽셀). GLES 3.1·WebGL 2 가 보장하는 최대 텍스처 크기라 이보다 넓게 만들지 않는다
inline constexpr int kDebugFontAtlasWidth = 2048;

// 창을 연 뒤 한 번 부른다(RunApp 이 그래픽 기준 검사 뒤에 부른다). 이미 실었으면 아무 일도 하지 않는다.
// 파일을 못 읽으면 경고를 남기고 false 를 내며, 그때 아래 그리기 함수는 raylib 기본 글꼴(ASCII, 10px)로 그린다
bool LoadDebugFont();
// 실은 글꼴을 내린다. 창을 닫기 전에 부른다
void UnloadDebugFont();
bool IsDebugFontLoaded();
// 실은 글꼴(raylib Font, 크기 kDebugFontSize, 점 필터). 싣지 않았거나 실패했으면 raylib 기본 글꼴이다
Font GetDebugFont();

// text(UTF-8)를 왼쪽 위 (x, y)에 글자 높이 kDebugFontSize × scale 픽셀, 글자 사이 간격 0으로 그린다
void DrawDebugText(const char* text, int x, int y, Color color, int scale = 1);
// DrawDebugText 로 그린 text 의 폭(픽셀). 여러 줄이면 가장 긴 줄의 폭이다
int MeasureDebugText(const char* text, int scale = 1);
// DrawDebugText 한 줄의 높이(픽셀). 글꼴을 못 실었으면 기본 글꼴 크기다
int DebugTextHeight(int scale = 1);

}  // namespace framework
