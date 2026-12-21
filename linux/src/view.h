#pragma once
#include "settings.h"
#include "frontend.h"
#include "pixels.h"

class View : private PixelCanvas {
    int width = 0, height = 0, firstRow = 0;
    struct Target { SDL_Rect rect; Action action; int index; };
    std::vector<Target> targets;
    void target(int x,int y,int w,int h,Action action,int index=-1) {
        targets.push_back({{x,y,w,h},action,index});
    }
    SDL_Point origin{};
    SDL_FingerID fingerId=0;
    bool tracking=false;
    int previous = -1, previousFilter = -1;
    float startCursor=0, position=0, anchor=0, velocity=0;
    bool dragging=false, browserMoving=false;
    Uint64 sampleTime=0, duration=220;
    Uint64 started = 0;
    bool spanish = false;
    void outline(int x,int y,const string &value,int size,int font,float radius);
    string label(const string &value) const;
    void actions(int left, int top, int span, bool split, bool favorite);
    void header(const Shelf &s);
    void footer(const Shelf &s);
    void list(const Shelf &s);
    void carousel(const Shelf &s);
    void cart(float x, float y, float height, const Game &game, bool selected, float scale=1);
    void clockPage(const Shelf &,const Preferences &);
    void packPage(const Shelf &,Settings &);
    void settingsPage(const Shelf &s, Settings &menu);
    void draw(const Shelf &s, const Picker &picker);
public:
    bool clockVisible=false;
    SDL_Surface *companion(const Game &,bool blank);
    bool animating() const { return browserMoving || (!dragging && previous >= 0 && startCursor != previous && SDL_GetTicks()-started < duration); }
    bool pointer(SDL_Renderer *,const SDL_Event &,Shelf &,Picker &,Settings &,Action &);
    bool present(SDL_Renderer *renderer, const Shelf &s, const Picker &picker, Settings *menu=nullptr);
};
