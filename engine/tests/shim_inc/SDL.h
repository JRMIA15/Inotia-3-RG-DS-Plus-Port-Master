#pragma once

#include <cstdint>

using Uint8 = uint8_t;
using Uint32 = uint32_t;
using SDL_FingerID = int64_t;

struct SDL_Rect {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
};

struct SDL_Surface {
    int w = 0;
    int h = 0;
    int pitch = 0;
    void* pixels = nullptr;
    void* format = nullptr;
    void* userdata = nullptr;
};

struct SDL_Texture;
struct SDL_Renderer;
struct SDL_Window;
struct SDL_GameController;
struct SDL_Joystick;

enum SDL_BlendMode {
    SDL_BLENDMODE_NONE = 0,
    SDL_BLENDMODE_BLEND = 1,
};

constexpr Uint32 SDL_PIXELFORMAT_RGBA8888 = 1;
constexpr Uint32 SDL_PIXELFORMAT_RGBA32 = 2;
constexpr Uint32 SDL_PIXELFORMAT_XRGB8888 = 3;
constexpr int SDL_TEXTUREACCESS_STATIC = 0;
constexpr Uint32 SDL_INIT_VIDEO = 0x00000020u;

extern "C" {
int SDL_Init(Uint32 flags);
void SDL_Quit(void);
const char* SDL_GetError(void);
Uint32 SDL_GetTicks(void);
SDL_Surface* SDL_CreateRGBSurfaceWithFormat(Uint32 flags, int width, int height, int depth, Uint32 format);
void SDL_FreeSurface(SDL_Surface* surface);
SDL_Renderer* SDL_CreateSoftwareRenderer(SDL_Surface* surface);
void SDL_DestroyRenderer(SDL_Renderer* renderer);
SDL_Texture* SDL_CreateTexture(SDL_Renderer* renderer, Uint32 format, int access, int w, int h);
void SDL_DestroyTexture(SDL_Texture* texture);
int SDL_SetTextureBlendMode(SDL_Texture* texture, SDL_BlendMode blendMode);
int SDL_SetTextureColorMod(SDL_Texture* texture, Uint8 r, Uint8 g, Uint8 b);
int SDL_SetTextureAlphaMod(SDL_Texture* texture, Uint8 alpha);
int SDL_UpdateTexture(SDL_Texture* texture, const SDL_Rect* rect, const void* pixels, int pitch);
int SDL_SetRenderDrawColor(SDL_Renderer* renderer, Uint8 r, Uint8 g, Uint8 b, Uint8 a);
int SDL_SetRenderDrawBlendMode(SDL_Renderer* renderer, SDL_BlendMode blendMode);
int SDL_RenderSetClipRect(SDL_Renderer* renderer, const SDL_Rect* rect);
int SDL_RenderFillRect(SDL_Renderer* renderer, const SDL_Rect* rect);
int SDL_RenderFillRects(SDL_Renderer* renderer, const SDL_Rect* rects, int count);
int SDL_RenderDrawLine(SDL_Renderer* renderer, int x1, int y1, int x2, int y2);
int SDL_RenderDrawRect(SDL_Renderer* renderer, const SDL_Rect* rect);
int SDL_RenderCopy(SDL_Renderer* renderer, SDL_Texture* texture, const SDL_Rect* srcrect, const SDL_Rect* dstrect);
}
