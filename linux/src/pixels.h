#pragma once
#include "shelf.h"
#include <SDL3/SDL.h>
#include <ft2build.h>
#include FT_FREETYPE_H

struct PixelCanvas {
    FT_Library ft = nullptr;
    FT_Face face[7] = {};
    SDL_Surface *surface = nullptr;
    int measure(const string &value, int size, int font);
    void rect(int x, int y, int w, int h, unsigned color);
    void box(int x, int y, int w, int h, unsigned color, int border = 3);
    float trackedWidth(const string &value, int size, int font, float emSpacing);
    int text(float x, int y, string value, int size, unsigned color, int font = 0, int maxWidth = 0,
             bool center = true, float emSpacing = 0, float designSize = 0, float scale = 1);
    SDL_Rect picker(int x, const string &title, const std::vector<string> &labels,
                    int selected, std::vector<SDL_Rect> &hits);
    SDL_Rect alert(const string &title, const string &message, const std::vector<string> &actions,
                   int focus, std::vector<SDL_Rect> &hits, int maxWidth=570);
    PixelCanvas();
    ~PixelCanvas();
    PixelCanvas(const PixelCanvas &) = delete;
    PixelCanvas &operator=(const PixelCanvas &) = delete;
    bool resize(int width, int height);
    std::vector<string> wrap(const string &value, int size, int font, int maxWidth, int maxLines);
};
