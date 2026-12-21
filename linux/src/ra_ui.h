#pragma once
#include "achievements.h"
#include "pixels.h"
#include <deque>

struct Badge {
    SDL_Surface *image = nullptr;
    ~Badge() { SDL_DestroySurface(image); }
    void decode(const string &data);
};
struct RaPopup {
    string label, title, detail;
    int points = 0;
    Uint64 duration = 3500;
    std::shared_ptr<Badge> badge;
};
struct PopupQueue {
    std::deque<RaPopup> pending;
    bool spanish = false;
    Uint64 started = 0;
    SDL_Texture *texture = nullptr;
    int screen = 0;
    bool hasImage = false;
    ~PopupQueue() { SDL_DestroyTexture(texture); }
    void draw(SDL_Renderer *renderer, Uint64 now);
};
