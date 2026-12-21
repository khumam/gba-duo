#pragma once
#include "pack.h"
#include <functional>
#include "pack_store.h"
extern "C" {
#include "script.h"
#include "bus.h"
#include "lua.h"
}

namespace packs {
void translateLayout(Pack &pack,int language);
struct Scope {
    Obj item = nullptr;
    int index = 0;
    const Scope *outer = nullptr;
};
struct Hit {
    SDL_Rect rect{};
    Json action;
    string key, input, tab;
    int limit = 200, index = 0;
    std::function<Json(Obj)> submit;
    string scroll;
    SDL_Rect target{};
};
struct Region {
    SDL_Rect rect{};
    string key, zoom;
    Json payload;
    std::function<Json(Obj)> drop;
    int overflow = 0;
};
struct Zoom {
    float min = 1, max = 4, scale = 1, x = 0, y = 0;
    int w = 0, h = 0;
    void move(float target, float cx, float cy, float dx = 0, float dy = 0);
};
class Canvas {
  public:
    virtual ~Canvas() = default;
    virtual SDL_Surface *render(PackRuntime &, int w, int h) = 0;
};
std::unique_ptr<Canvas> canvas(const Pack &);
} // namespace packs

struct PackRuntime {
    packs::Pack pack;
    string id, permissionKey, consent, reason;
    fs::path dir;
    packs::Json ui = packs::own(json_object_new_object()), snapshot = packs::own(json_object_new_object()),
                pending;
    std::map<string, std::vector<string>> history;
    std::vector<packs::Hit> hits;
    std::vector<packs::Region> regions;
    std::map<string, int> tabs, offsets;
    std::map<string, string> initial;
    std::map<string, packs::Zoom> zooms;
    packs::Hit editing;
    SDL_WindowID keyboard = 0;
    int keyIndex = -1;
    bool upper = false;
    string held, over, pan, scroller;
    packs::Json payload;
    SDL_Point current{}, second{};
    SDL_FingerID other = 0;
    bool pinching = false, dropping = false, animate = false;
    Uint64 downAt = 0;
    void stopEditing();
    void activateHit(int i, SDL_Window *window);
    void hold();
    void cancelPointer();
    void setZoom(const string &key);
    std::unique_ptr<packs::Canvas> canvas;
    bool writable = false, asking = false, dirty = true, hasFrame = false, hasAmbient = false, hasWide = false,
         ambient = false;
    bool promptShown = false, dragging = false, pressed = false;
    SDL_FingerID finger = 0;
    SDL_Point origin{};
    int startScroll = 0;
    float canvasScale=1;
    int focus = -1, scroll = 0, maxScroll = 0, mode = 0, failures = 0;
    Uint64 next = 0, frame = 0, nextLook = 0;
    bool hasLook=false;
    float lookValues[AMB_FIELDS]={};
    SDL_Surface *last = nullptr;
    bool (*backup)(void *) = nullptr;
    void *userdata = nullptr;
    bool protectedSave = false;
    bool mayWrite();
    float match = 0;
    bool integer = false, spanish = false;
    int viewW = 240, viewH = 160, viewX = 0, viewY = 0;
    WideGate gate{};
    std::vector<Uint32> pixels;
    PackRuntime(packs::Pack pack, const fs::path &dir, const string &id);
    packs::Json resolve(string path, const packs::Scope &scope = {}) const;
    packs::Json bind(packs::Obj value, const packs::Scope &scope = {}) const;
    string text(string value, const packs::Scope &scope = {}) const;
    void tick();
    void perform(packs::Obj action, bool trusted);
    void requestConsent(packs::Json action = {});
    void answer(bool allow);
    void click(int index);
};
