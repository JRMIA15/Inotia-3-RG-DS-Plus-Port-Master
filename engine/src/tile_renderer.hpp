#pragma once

#include "asset_formats.hpp"

#include <SDL.h>
#include <cstddef>
#include <cstdint>

namespace inotia3 {

/// Renders and caches the bottom-screen minimap from parsed `MapData`.
class TileRenderer {
public:
    ~TileRenderer();

    void shutdown();

    void renderMinimapBottom(SDL_Renderer* ren, const MapData& map,
                             int mmX, int mmY, int mmScale,
                             int camX, int camY, int viewW, int viewH,
                             int playerTileX, int playerTileY, bool showPlayer);

private:
    SDL_Texture* minimapTex_ = nullptr;
    SDL_Renderer* minimapRen_ = nullptr;
    const MapData* cachedMapPtr_ = nullptr;
    const uint16_t* cachedTilesPtr_ = nullptr;
    size_t cachedPortalCount_ = 0;
    int minimapW_ = 0;
    int minimapH_ = 0;
};

} // namespace inotia3
