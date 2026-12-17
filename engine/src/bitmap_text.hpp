#pragma once

#include <SDL.h>
#include <cstdint>
#include <string>

namespace inotia3 {

/// Zero-dependency mixed-case 5x8 ASCII bitmap font renderer using SDL_RenderFillRect.
class BitmapText {
public:
    static void draw(SDL_Renderer* ren, int x, int y, int scale, const std::string& text,
                     uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255);

    static void drawCentered(SDL_Renderer* ren, int cx, int y, int scale, const std::string& text,
                             uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255);

    static void drawShadowed(SDL_Renderer* ren, int x, int y, int scale, const std::string& text,
                             uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255);

    static void drawCenteredShadowed(SDL_Renderer* ren, int cx, int y, int scale, const std::string& text,
                                     uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255);

    static int measureWidth(const std::string& text, int scale);
    static const uint8_t* glyphColumns(char c);
};

} // namespace inotia3
