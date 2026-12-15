#include <SDL.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <vector>

struct SDL_Texture {
    int w = 0;
    int h = 0;
    uint32_t format = 0;
    std::vector<uint8_t> pixels; // always RGBA8888 byte-order [R, G, B, A]
    SDL_BlendMode blend = SDL_BLENDMODE_NONE;
    uint8_t modR = 255;
    uint8_t modG = 255;
    uint8_t modB = 255;
    uint8_t modA = 255;
};

struct SDL_Renderer {
    SDL_Surface* target = nullptr;
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
    uint8_t a = 255;
    SDL_BlendMode blend = SDL_BLENDMODE_NONE;
    bool hasClip = false;
    SDL_Rect clip{};
};

namespace {

inline void blendPixel(SDL_Renderer* ren, int x, int y, uint8_t sr, uint8_t sg, uint8_t sb, uint8_t sa) {
    if (!ren || !ren->target || !ren->target->pixels) return;
    if (x < 0 || y < 0 || x >= ren->target->w || y >= ren->target->h) return;
    if (ren->hasClip) {
        if (x < ren->clip.x || y < ren->clip.y ||
            x >= ren->clip.x + ren->clip.w || y >= ren->clip.y + ren->clip.h) {
            return;
        }
    }
    uint32_t* dst = reinterpret_cast<uint32_t*>(
        static_cast<uint8_t*>(ren->target->pixels) + static_cast<size_t>(y) * ren->target->pitch + x * 4);
    if (sa == 0) return;
    if (sa == 255 || ren->blend == SDL_BLENDMODE_NONE) {
        *dst = (static_cast<uint32_t>(sr) << 16) |
               (static_cast<uint32_t>(sg) << 8) |
               static_cast<uint32_t>(sb);
        return;
    }
    uint32_t dv = *dst;
    uint8_t dr = static_cast<uint8_t>((dv >> 16) & 0xFFu);
    uint8_t dg = static_cast<uint8_t>((dv >> 8) & 0xFFu);
    uint8_t db = static_cast<uint8_t>(dv & 0xFFu);
    uint32_t inv = 255u - sa;
    uint8_t rr = static_cast<uint8_t>((sr * sa + dr * inv) / 255u);
    uint8_t rg = static_cast<uint8_t>((sg * sa + dg * inv) / 255u);
    uint8_t rb = static_cast<uint8_t>((sb * sa + db * inv) / 255u);
    *dst = (static_cast<uint32_t>(rr) << 16) | (static_cast<uint32_t>(rg) << 8) | static_cast<uint32_t>(rb);
}

} // namespace

extern "C" {

int SDL_Init(Uint32) { return 0; }
void SDL_Quit(void) {}
const char* SDL_GetError(void) { return ""; }
Uint32 SDL_GetTicks(void) { return 1000u; }

SDL_Surface* SDL_CreateRGBSurfaceWithFormat(Uint32, int width, int height, int, Uint32 format) {
    auto* s = new SDL_Surface{};
    s->w = width;
    s->h = height;
    s->pitch = width * 4;
    s->format = nullptr;
    s->userdata = reinterpret_cast<void*>(static_cast<uintptr_t>(format));
    s->pixels = std::calloc(static_cast<size_t>(width) * static_cast<size_t>(height), 4u);
    return s;
}

void SDL_FreeSurface(SDL_Surface* surface) {
    if (!surface) return;
    std::free(surface->pixels);
    delete surface;
}

SDL_Renderer* SDL_CreateSoftwareRenderer(SDL_Surface* surface) {
    auto* r = new SDL_Renderer{};
    r->target = surface;
    return r;
}

void SDL_DestroyRenderer(SDL_Renderer* renderer) {
    delete renderer;
}

SDL_Texture* SDL_CreateTexture(SDL_Renderer*, Uint32 format, int, int w, int h) {
    auto* t = new SDL_Texture{};
    t->w = w;
    t->h = h;
    t->format = format;
    t->pixels.assign(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u, 0u);
    return t;
}

void SDL_DestroyTexture(SDL_Texture* texture) {
    delete texture;
}

int SDL_SetTextureBlendMode(SDL_Texture* texture, SDL_BlendMode blendMode) {
    if (texture) texture->blend = blendMode;
    return 0;
}

int SDL_SetTextureColorMod(SDL_Texture* texture, Uint8 r, Uint8 g, Uint8 b) {
    if (texture) { texture->modR = r; texture->modG = g; texture->modB = b; }
    return 0;
}

int SDL_SetTextureAlphaMod(SDL_Texture* texture, Uint8 alpha) {
    if (texture) texture->modA = alpha;
    return 0;
}

int SDL_UpdateTexture(SDL_Texture* texture, const SDL_Rect*, const void* pixels, int pitch) {
    if (!texture || !pixels) return -1;
    const uint8_t* sp = static_cast<const uint8_t*>(pixels);
    for (int y = 0; y < texture->h; ++y) {
        const uint8_t* srow = sp + static_cast<size_t>(y) * static_cast<size_t>(pitch);
        uint8_t* drow = &texture->pixels[static_cast<size_t>(y) * static_cast<size_t>(texture->w) * 4u];
        if (texture->format == SDL_PIXELFORMAT_RGBA8888) {
            for (int x = 0; x < texture->w; ++x) {
                uint32_t v = reinterpret_cast<const uint32_t*>(srow)[x];
                drow[x * 4 + 0] = static_cast<uint8_t>((v >> 24) & 0xFFu);
                drow[x * 4 + 1] = static_cast<uint8_t>((v >> 16) & 0xFFu);
                drow[x * 4 + 2] = static_cast<uint8_t>((v >> 8) & 0xFFu);
                drow[x * 4 + 3] = static_cast<uint8_t>(v & 0xFFu);
            }
        } else {
            std::memcpy(drow, srow, static_cast<size_t>(texture->w) * 4u);
        }
    }
    return 0;
}

int SDL_SetRenderDrawColor(SDL_Renderer* ren, Uint8 r, Uint8 g, Uint8 b, Uint8 a) {
    if (ren) { ren->r = r; ren->g = g; ren->b = b; ren->a = a; }
    return 0;
}

int SDL_SetRenderDrawBlendMode(SDL_Renderer* ren, SDL_BlendMode blendMode) {
    if (ren) ren->blend = blendMode;
    return 0;
}

int SDL_RenderSetClipRect(SDL_Renderer* ren, const SDL_Rect* rect) {
    if (!ren) return -1;
    if (rect) {
        ren->hasClip = true;
        ren->clip = *rect;
    } else {
        ren->hasClip = false;
    }
    return 0;
}

int SDL_RenderFillRect(SDL_Renderer* ren, const SDL_Rect* rect) {
    if (!ren || !ren->target || !rect) return -1;
    for (int y = rect->y; y < rect->y + rect->h; ++y) {
        for (int x = rect->x; x < rect->x + rect->w; ++x) {
            blendPixel(ren, x, y, ren->r, ren->g, ren->b, ren->a);
        }
    }
    return 0;
}

int SDL_RenderFillRects(SDL_Renderer* ren, const SDL_Rect* rects, int count) {
    if (!ren || !rects) return -1;
    for (int i = 0; i < count; ++i) {
        SDL_RenderFillRect(ren, &rects[i]);
    }
    return 0;
}

int SDL_RenderDrawLine(SDL_Renderer* ren, int x1, int y1, int x2, int y2) {
    if (!ren || !ren->target) return -1;
    int dx = std::abs(x2 - x1), sx = x1 < x2 ? 1 : -1;
    int dy = -std::abs(y2 - y1), sy = y1 < y2 ? 1 : -1;
    int err = dx + dy;
    int x = x1, y = y1;
    while (true) {
        blendPixel(ren, x, y, ren->r, ren->g, ren->b, ren->a);
        if (x == x2 && y == y2) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x += sx; }
        if (e2 <= dx) { err += dx; y += sy; }
    }
    return 0;
}

int SDL_RenderDrawRect(SDL_Renderer* ren, const SDL_Rect* rect) {
    if (!ren || !rect || rect->w <= 0 || rect->h <= 0) return -1;
    int x0 = rect->x, y0 = rect->y, x1 = rect->x + rect->w - 1, y1 = rect->y + rect->h - 1;
    SDL_RenderDrawLine(ren, x0, y0, x1, y0);
    SDL_RenderDrawLine(ren, x0, y1, x1, y1);
    SDL_RenderDrawLine(ren, x0, y0, x0, y1);
    SDL_RenderDrawLine(ren, x1, y0, x1, y1);
    return 0;
}

int SDL_RenderCopy(SDL_Renderer* ren, SDL_Texture* texture, const SDL_Rect* srcrect, const SDL_Rect* dstrect) {
    if (!ren || !ren->target || !texture) return -1;
    SDL_Rect src = srcrect ? *srcrect : SDL_Rect{0, 0, texture->w, texture->h};
    SDL_Rect dst = dstrect ? *dstrect : SDL_Rect{0, 0, ren->target->w, ren->target->h};
    if (src.w <= 0 || src.h <= 0 || dst.w <= 0 || dst.h <= 0) return 0;

    SDL_BlendMode oldBlend = ren->blend;
    ren->blend = texture->blend;
    for (int dy = 0; dy < dst.h; ++dy) {
        int sy = src.y + (dy * src.h) / dst.h;
        if (sy < 0 || sy >= texture->h) continue;
        for (int dx = 0; dx < dst.w; ++dx) {
            int sx = src.x + (dx * src.w) / dst.w;
            if (sx < 0 || sx >= texture->w) continue;
            size_t off = (static_cast<size_t>(sy) * static_cast<size_t>(texture->w) + static_cast<size_t>(sx)) * 4u;
            uint8_t r = static_cast<uint8_t>((texture->pixels[off + 0] * texture->modR) / 255u);
            uint8_t g = static_cast<uint8_t>((texture->pixels[off + 1] * texture->modG) / 255u);
            uint8_t b = static_cast<uint8_t>((texture->pixels[off + 2] * texture->modB) / 255u);
            uint8_t a = static_cast<uint8_t>((texture->pixels[off + 3] * texture->modA) / 255u);
            blendPixel(ren, dst.x + dx, dst.y + dy, r, g, b, a);
        }
    }
    ren->blend = oldBlend;
    return 0;
}

} // extern "C"
