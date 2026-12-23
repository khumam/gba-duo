#pragma once
#include <SDL3/SDL.h>
#ifdef __cplusplus
extern "C" {
#endif
enum { TOUCH_MENU=1<<16 };
struct Layout { SDL_FPoint pos[8]; };
struct Contacts { SDL_FingerID ids[11]; unsigned bits[11]; };
unsigned touch_hit(const struct Layout *,float w,float h,float x,float y);
unsigned touch_input(struct Contacts *,const struct Layout *,SDL_Renderer *,SDL_Event *);

#ifdef __cplusplus
}
#include <string>
struct PixelCanvas;
void draw_touch(PixelCanvas &,const Layout &,float w,float h,unsigned mask,int selected,float scale=1,float top=0);
Layout decode_layout(const std::string &value);
std::string encode_layout(const Layout &layout);
void move_button(Layout &,int index,float w,float h,float dx,float dy);
int touched_button(const Layout &,float w,float h,float x,float y);
#endif
