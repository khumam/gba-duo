#pragma once
#include <SDL3/SDL.h>
#ifdef __cplusplus
extern "C" {
#endif
struct AmbientFrame;
struct mCore;
struct PackRuntime;
void pack_attach(struct mCore *,Uint32 crc);
struct PackRuntime *pack_start(const char *dir,struct mCore *,Uint32 crc);
void pack_backup(struct PackRuntime *,bool (*save)(void *),void *userdata);
const Uint32 *pack_picture(struct PackRuntime *,const Uint32 *,int *width,int *height,int outW,int outH,struct AmbientFrame *);
void pack_stop(struct PackRuntime *);
bool pack_asking(struct PackRuntime *);
bool pack_confirm(struct PackRuntime *);
void pack_frame(struct PackRuntime *,int width,int height);
SDL_Surface *pack_surface(struct PackRuntime *,int width,int height);
void pack_blur(struct PackRuntime *);
bool pack_input(struct PackRuntime *,SDL_Window *,SDL_Event *,bool overlay);
const char *pack_error(struct PackRuntime *);
#ifdef __cplusplus
}
#endif
