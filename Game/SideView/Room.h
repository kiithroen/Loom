#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace sideview {

inline constexpr int kTileSize = 16;
// 방 높이는 화면 한 장이다. 너비는 화면 너비 이상에서 방마다 다르다(타일)
inline constexpr int kRoomHeight = 10;
inline constexpr int kViewTilesX = 20;

// 적 스폰 지점. 카메라 범위 밖에 있던 지점이 범위 안으로 들어오면 script 인스턴스를 하나 띄운다
struct SpawnPoint {
    int tx = 0;
    int ty = 0;
    std::string script;

    bool operator==(const SpawnPoint&) const = default;
};

// 방 텍스트의 스폰 글자와 띄울 스크립트
struct SpawnGlyph {
    char glyph;
    const char* script;
};
std::span<const SpawnGlyph> SpawnGlyphs();

// 타일 종류. 원웨이는 위에서 내려오는 몸통만 받치는 발판이고, 옆이나 아래에서는 지나간다
enum class Tile : uint8_t { Empty, Solid, OneWay };

struct Room {
    std::string name;
    int width = 0;
    int height = 0;
    std::vector<Tile> tiles;  // 행 우선
    int playerTx = 0;
    int playerTy = 0;
    std::vector<SpawnPoint> spawns;  // 방 텍스트를 위에서 아래로, 줄마다 왼쪽에서 오른쪽으로 읽은 순서

    // 방 왼쪽·오른쪽·아래 바깥은 고체로 본다(벽과 바닥). 위쪽 바깥은 빈칸이다
    bool IsSolid(int tx, int ty) const;
    // 방 바깥은 원웨이가 아니다
    bool IsOneWay(int tx, int ty) const;
    float PixelWidth() const { return static_cast<float>(width * kTileSize); }

    bool operator==(const Room&) const = default;
};

// 글자는 '#' 고체, '=' 원웨이 발판, '.' 빈칸, 'P' 플레이어 시작(꼭 한 개), 그 밖은 SpawnGlyphs 표의 스폰 지점이다.
// 모든 줄의 길이가 같아야 하고, 줄 수는 kRoomHeight, 너비는 kViewTilesX 이상이다. 끝의 빈 줄은 무시한다
bool ParseRoom(std::string_view name, std::string_view text, Room& out, std::string& error);

}  // namespace sideview
