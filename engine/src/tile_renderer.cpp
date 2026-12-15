#include "tile_renderer.hpp"

#include <algorithm>

namespace inotia3 {

TileRenderer::~TileRenderer() {
    shutdown();
}

void TileRenderer::shutdown() {
    if (minimapTex_) {
        SDL_DestroyTexture(minimapTex_);
        minimapTex_ = nullptr;
    }
    minimapRen_ = nullptr;
    cachedMapPtr_ = nullptr;
    cachedTilesPtr_ = nullptr;
    cachedPortalCount_ = 0;
    minimapW_ = 0;
    minimapH_ = 0;
}

void TileRenderer::renderMinimapBottom(SDL_Renderer* ren, const MapData& map,
                                       int mmX, int mmY, int mmScale,
                                       int camX, int camY, int viewW, int viewH,
                                       int playerTileX, int playerTileY, bool showPlayer) {
    if (!ren || map.width <= 0 || map.height <= 0) return;

    const uint16_t* tilesPtr = map.baseLayer.empty() ? nullptr : map.baseLayer.data();
    const size_t portalCount = map.portals.size();
    const bool cacheMiss = !minimapTex_ || minimapRen_ != ren ||
                           cachedMapPtr_ != &map || cachedTilesPtr_ != tilesPtr ||
                           minimapW_ != map.width || minimapH_ != map.height ||
                           cachedPortalCount_ != portalCount;
    if (cacheMiss) {
        if (minimapTex_) {
            SDL_DestroyTexture(minimapTex_);
            minimapTex_ = nullptr;
        }
        std::vector<uint8_t> rgba(static_cast<size_t>(map.width) * static_cast<size_t>(map.height) * 4u, 0);
        for (int y = 0; y < map.height; ++y) {
            for (int x = 0; x < map.width; ++x) {
                size_t off = (static_cast<size_t>(y) * static_cast<size_t>(map.width) + static_cast<size_t>(x)) * 4u;
                if (map.isBlocked(x, y)) {
                    bool edge = !map.isBlocked(x - 1, y) || !map.isBlocked(x + 1, y) ||
                                !map.isBlocked(x, y - 1) || !map.isBlocked(x, y + 1);
                    if (edge) {
                        rgba[off] = 76; rgba[off + 1] = 66; rgba[off + 2] = 54; rgba[off + 3] = 255;
                    } else {
                        rgba[off] = 26; rgba[off + 1] = 22; rgba[off + 2] = 19; rgba[off + 3] = 255;
                    }
                } else if (((x ^ y) & 1) == 0) {
                    rgba[off] = 118; rgba[off + 1] = 134; rgba[off + 2] = 88; rgba[off + 3] = 255;
                } else {
                    rgba[off] = 110; rgba[off + 1] = 126; rgba[off + 2] = 82; rgba[off + 3] = 255;
                }
            }
        }
        for (const auto& pt : map.portals) {
            if (pt.x < map.width && pt.y < map.height) {
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        int px = static_cast<int>(pt.x) + dx;
                        int py = static_cast<int>(pt.y) + dy;
                        if (px < 0 || py < 0 || px >= map.width || py >= map.height) continue;
                        size_t off = (static_cast<size_t>(py) * static_cast<size_t>(map.width) + static_cast<size_t>(px)) * 4u;
                        if (dx == 0 && dy == 0) {
                            rgba[off] = 112; rgba[off + 1] = 236; rgba[off + 2] = 255; rgba[off + 3] = 255;
                        } else if (!map.isBlocked(px, py)) {
                            rgba[off] = 64; rgba[off + 1] = 178; rgba[off + 2] = 205; rgba[off + 3] = 255;
                        }
                    }
                }
            }
        }
        minimapTex_ = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, map.width, map.height);
        if (minimapTex_) {
            SDL_UpdateTexture(minimapTex_, nullptr, rgba.data(), map.width * 4);
            minimapRen_ = ren;
            cachedMapPtr_ = &map;
            cachedTilesPtr_ = tilesPtr;
            cachedPortalCount_ = portalCount;
            minimapW_ = map.width;
            minimapH_ = map.height;
        }
    }

    if (minimapTex_) {
        SDL_Rect dst{mmX, mmY, map.width * mmScale, map.height * mmScale};
        SDL_RenderCopy(ren, minimapTex_, nullptr, &dst);
    }

    // Hero marker: crisp gold-rimmed crimson diamond/square (at least 6x6 so it stands out on large maps)
    if (showPlayer) {
        int pxCenter = mmX + playerTileX * mmScale + mmScale / 2;
        int pyCenter = mmY + playerTileY * mmScale + mmScale / 2;
        int sz = std::max(6, mmScale + 2);
        SDL_Rect outer{pxCenter - sz / 2 - 1, pyCenter - sz / 2 - 1, sz + 2, sz + 2};
        SDL_SetRenderDrawColor(ren, 20, 14, 10, 255);
        SDL_RenderFillRect(ren, &outer);
        SDL_Rect goldRim{pxCenter - sz / 2, pyCenter - sz / 2, sz, sz};
        SDL_SetRenderDrawColor(ren, 245, 205, 86, 255);
        SDL_RenderFillRect(ren, &goldRim);
        SDL_Rect core{pxCenter - sz / 2 + 1, pyCenter - sz / 2 + 1, std::max(2, sz - 2), std::max(2, sz - 2)};
        SDL_SetRenderDrawColor(ren, 230, 62, 62, 255);
        SDL_RenderFillRect(ren, &core);
    }

    // Camera viewport rect (crisp 2px Carnia gold outline)
    SDL_Rect camRect{
        mmX + (camX * mmScale) / 16,
        mmY + (camY * mmScale) / 16,
        (viewW * mmScale) / 16,
        (viewH * mmScale) / 16
    };
    SDL_SetRenderDrawColor(ren, 229, 169, 60, 255);
    SDL_RenderDrawRect(ren, &camRect);
    SDL_Rect camInner{camRect.x + 1, camRect.y + 1, std::max(0, camRect.w - 2), std::max(0, camRect.h - 2)};
    SDL_RenderDrawRect(ren, &camInner);
}

} // namespace inotia3
