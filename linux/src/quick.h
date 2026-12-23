#pragma once
#include "options.h"
#ifdef __cplusplus
extern "C" {
#endif
enum QuickAction {
    Q_NONE,
    Q_RESUME,
    Q_COMPANION,
    Q_SAVE,
    Q_LOAD,
    Q_FAST,
    Q_REWIND,
    Q_LIST,
    Q_SHADER,
    Q_TILT,
    Q_SCALE,
    Q_QUIT,
    Q_ERROR
};
struct QuickMenu;
struct QuickMenu *quick_open(const char *dir, Uint32 crc, const struct Options *, bool companion, int fast,
                             int rewind);
struct QuickMenu *quick_confirm_exit(const char *dir);
void quick_close(struct QuickMenu *);
enum QuickAction quick_input(struct QuickMenu *, SDL_Renderer *, const SDL_Event *, int *slot);
bool quick_draw(struct QuickMenu *, SDL_Renderer *);
bool quick_picture(const char *dir, Uint32 crc, enum QuickAction, struct Options *);
#ifdef __cplusplus
}
#endif
