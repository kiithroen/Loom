#pragma once

#include <string>
#include <vector>

#include "Art.h"
#include "World.h"

namespace game {

inline constexpr int kTileSize = 16;
inline constexpr int kHudHeight = 20;
inline constexpr int kVirtualWidth = kMapWidth * kTileSize;
inline constexpr int kVirtualHeight = kHudHeight + kMapHeight * kTileSize;

struct RenderState {
    int playerWalkTicks = 0;
    bool paused = false;
    bool muted = false;
    bool debugHud = false;
    const std::string& loadError;
    const std::vector<std::string>& traceLogs;
};

void RenderWorld(const SpriteAtlas& atlas, const World& world, int width, int height, const RenderState& state);

}  // namespace game
