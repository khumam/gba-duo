#pragma once
#include <SDL3/SDL.h>

#ifdef __cplusplus
extern "C" {
#endif

struct Frontend {
    SDL_Window *window;
    SDL_Renderer *renderer;
    SDL_Gamepad *pad;
    SDL_Surface *companion;
    const char *save_dir;
    int limit;
    Uint64 played_ms;
};

void handle_pad(struct Frontend *app, const SDL_Event *event);
enum Result { FINISHED, FAILED, CLOSED };
enum Result run_rom(struct Frontend *app, const char *rom);
enum Result run_external(struct Frontend *, const char *rom);
int launcher_start(const char *dir,const char *rom);
bool launcher_pending(void);
char *launcher_next(void);
void launcher_stop(void);
int library(struct Frontend *app, const char *folder);

#ifdef __cplusplus
}
#endif
