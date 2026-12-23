#include "handheld.h"
#include <signal.h>
#include <stdio.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"%s failed: %s\n",#x,SDL_GetError()); return 1; } } while(0)
int main(void) {
    int w=0,h=0;
    CHECK(handheld_init(&w,&h));
    CHECK(handheld_active() && w>=640 && h>=480);
    CHECK(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_GAMEPAD));
    SDL_Window *window=NULL;
    SDL_Renderer *renderer=NULL;
    CHECK(handheld_window(&window,&renderer,w,h,false));
    CHECK(SDL_RenderClear(renderer) && frontend_present(renderer));
    int x,y;
    CHECK(SDL_GetRenderOutputSize(renderer,&x,&y) && x==w && y==h);
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type=SDL_JOYSTICK_TYPE_ARCADE_STICK;
    desc.name="TrimUI test";
    desc.nbuttons=12;
    desc.nhats=1;
    SDL_JoystickID id=SDL_AttachVirtualJoystick(&desc);
    CHECK(id);
    handheld_map(id);
    SDL_Gamepad *pad=SDL_OpenGamepad(id);
    CHECK(pad);
    SDL_Joystick *stick=SDL_GetGamepadJoystick(pad);
    CHECK(SDL_SetJoystickVirtualButton(stick,1,true));
    CHECK(SDL_SetJoystickVirtualButton(stick,8,true));
    CHECK(SDL_SetJoystickVirtualHat(stick,0,SDL_HAT_LEFT));
    CHECK(SDL_SetJoystickVirtualButton(stick,11,true));
    SDL_UpdateJoysticks();
    CHECK(SDL_GetGamepadButton(pad,SDL_GAMEPAD_BUTTON_SOUTH));
    CHECK(!SDL_GetGamepadButton(pad,SDL_GAMEPAD_BUTTON_EAST));
    CHECK(SDL_GetGamepadButton(pad,SDL_GAMEPAD_BUTTON_GUIDE));
    CHECK(SDL_GetGamepadButton(pad,SDL_GAMEPAD_BUTTON_DPAD_LEFT));
    CHECK(SDL_GetGamepadAxis(pad,SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)>16000);
    raise(SIGUSR1);
    handheld_pump();
    CHECK(SDL_HasEvent(SDL_EVENT_WILL_ENTER_BACKGROUND));
    raise(SIGUSR2);
    handheld_pump();
    CHECK(SDL_HasEvent(SDL_EVENT_DID_ENTER_FOREGROUND));
    SDL_CloseGamepad(pad);
    CHECK(SDL_DetachVirtualJoystick(id));
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    handheld_shutdown();
    SDL_Quit();
    return 0;
}
