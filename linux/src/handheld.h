#pragma once
#include <SDL3/SDL.h>
#ifdef __cplusplus
extern "C" {
#endif
bool handheld_init(int *width, int *height);
bool handheld_active(void);
bool handheld_window(SDL_Window **window, SDL_Renderer **renderer, int w, int h, bool fullscreen);
bool frontend_present(SDL_Renderer *renderer);
void handheld_pump(void);
void handheld_map(SDL_JoystickID id);
void handheld_shutdown(void);
#ifdef __cplusplus
}
#endif
