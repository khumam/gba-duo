#pragma once
#include "touch.h"
#include <SDL3/SDL.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { LEFT_TRIGGER=SDL_GAMEPAD_BUTTON_COUNT, RIGHT_TRIGGER=SDL_GAMEPAD_BUTTON_COUNT+1 };
struct Options {
    int shader, color, aspect, tilt, integer, perf, auto_save, auto_load;
    int buttons[10];
    int actions[9], modifier, slot;
    int companion;
    unsigned chords;
    bool toggle, touch;
    struct Layout layout;
    bool cheats, hardcore, spanish;
    char library[1024], preset[512];
};
struct Options load_options(const char *dir, Uint32 crc);
struct SaveMirror;
struct SaveMirror *mirror_start(const char *dir,Uint32 crc,const char *rom);
void mirror_request(struct SaveMirror *);
void mirror_frame(struct SaveMirror *);
bool mirror_conflict(struct SaveMirror *);
bool mirror_warning(struct SaveMirror *);
void mirror_finish(struct SaveMirror *);
bool mirror_saves(const char *dir, Uint32 crc,const char *rom,bool outgoing);
void save_slot(const char *dir,Uint32 crc,int slot);
SDL_FRect screen_fit(int width, int height, int w, int h, int aspect, bool integer);
struct Picture;
struct Picture *picture_create(SDL_Renderer *, int w, int h, const struct Options *);
struct Achievements;
struct AmbientFrame;
bool picture_effects(struct Picture *);
void picture_light(struct Picture *,const struct AmbientFrame *);
bool picture_draw(struct Picture *, const Uint32 *, unsigned touch, const char *message,struct Achievements *ra, bool present);
void picture_destroy(struct Picture *);

#ifdef __cplusplus
}
#endif
