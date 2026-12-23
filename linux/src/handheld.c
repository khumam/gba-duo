#include "handheld.h"
#include <signal.h>
#include <stdio.h>
#include <string.h>
#ifdef __linux__
#include <dlfcn.h>
#endif

// Handheld firmware supplies a board-specific SDL2 display driver. Keep its
// stable C ABI isolated from SDL3, which owns rendering, audio and controllers.
static struct {
    void *library, *window, *renderer, *texture;
    SDL_Surface *surface;
    SDL_Renderer *software;
    int (*Init)(Uint32);
    void (*Quit)(void);
    const char *(*GetError)(void);
    void *(*CreateWindow)(const char *, int, int, int, int, Uint32);
    void (*GetWindowSize)(void *, int *, int *);
    void *(*CreateRenderer)(void *, int, Uint32);
    void *(*CreateTexture)(void *, Uint32, int, int, int);
    int (*UpdateTexture)(void *, const void *, const void *, int);
    int (*RenderCopy)(void *, void *, const void *, const void *);
    void (*RenderPresent)(void *);
    int (*PollEvent)(void *);
    int (*ShowCursor)(int);
    void (*DestroyTexture)(void *);
    void (*DestroyRenderer)(void *);
    void (*DestroyWindow)(void *);
} video;
static bool enabled, trimui, asleep;
static volatile sig_atomic_t sleep_request;
static void request_sleep(int sig) { sleep_request = sig == SIGUSR1; }
bool handheld_active(void) { return enabled; }

static bool firmware_video(int *w, int *h) {
#ifdef __linux__
    video.library = dlopen("libSDL2-2.0.so.0", RTLD_NOW | RTLD_LOCAL | RTLD_DEEPBIND);
    if (!video.library) video.library = dlopen("libSDL2.so", RTLD_NOW | RTLD_LOCAL | RTLD_DEEPBIND);
    if (!video.library) return SDL_SetError("Firmware SDL2: %s", dlerror());
#define LOAD(name) do { *(void **)(&video.name) = dlsym(video.library, "SDL_" #name); \
    if (!video.name) return SDL_SetError("Missing SDL2 function " #name); } while (0)
    LOAD(Init); LOAD(GetError); LOAD(CreateWindow); LOAD(GetWindowSize);
    LOAD(CreateRenderer); LOAD(CreateTexture); LOAD(UpdateTexture);
    LOAD(RenderCopy); LOAD(RenderPresent); LOAD(PollEvent); LOAD(ShowCursor);
    LOAD(DestroyTexture); LOAD(DestroyRenderer); LOAD(DestroyWindow); LOAD(Quit);
#undef LOAD
    // SDL2 VIDEO, NOPARACHUTE and FULLSCREEN_DESKTOP. Never take over signals.
    if (video.Init(0x20 | 0x100000)) goto error;
    video.window = video.CreateWindow("GBADuo", 0, 0, *w, *h, 0x1001);
    if (!video.window) goto error;
    video.ShowCursor(0);
    video.GetWindowSize(video.window, w, h);
    video.renderer = video.CreateRenderer(video.window, -1, 0);
    if (!video.renderer) goto error;
    // ARGB8888 has the same packed pixel format ID in SDL2 and SDL3.
    video.texture = video.CreateTexture(video.renderer, SDL_PIXELFORMAT_ARGB8888, 1, *w, *h);
    if (!video.texture) goto error;
    return SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE);
error:
    return SDL_SetError("Firmware SDL2: %s", video.GetError());
#else
    return SDL_SetError("Firmware display requires Linux");
#endif
}

bool handheld_init(int *width, int *height) {
    const char *profile = SDL_getenv("GBADUO_HANDHELD");
    if (!profile || !*profile) return true;
    enabled = true;
    trimui = !strcmp(profile, "trimui");
    *width = 1024;
    *height = 768;
    const char *size = SDL_getenv("GBADUO_PANEL");
    char tail;
    if (size && (sscanf(size,"%4dx%4d%c",width,height,&tail)!=2 ||
                 *width<320 || *height<240 || *width>4096 || *height>4096))
        return SDL_SetError("Invalid GBADUO_PANEL");
    signal(SIGUSR1, request_sleep);
    signal(SIGUSR2, request_sleep);
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    const char *driver = SDL_getenv("GBADUO_VIDEO");
    return !driver || strcmp(driver,"firmware") || firmware_video(width,height);
}

bool handheld_window(SDL_Window **window, SDL_Renderer **renderer, int w, int h, bool fullscreen) {
    if (!video.texture)
        return SDL_CreateWindowAndRenderer("GBADuo",w,h,fullscreen ? SDL_WINDOW_FULLSCREEN :
                                           SDL_WINDOW_RESIZABLE,window,renderer);
    *window = SDL_CreateWindow("GBADuo",w,h,0);
    if (!*window) return false;
    video.surface = SDL_CreateSurface(w,h,SDL_PIXELFORMAT_ARGB8888);
    if (!video.surface) return false;
    *renderer = video.software = SDL_CreateSoftwareRenderer(video.surface);
    return *renderer != NULL;
}

bool frontend_present(SDL_Renderer *renderer) {
    if (!video.texture || renderer != video.software) return SDL_RenderPresent(renderer);
    if (!SDL_FlushRenderer(renderer)) return false;
    if (video.UpdateTexture(video.texture,NULL,video.surface->pixels,video.surface->pitch) ||
        video.RenderCopy(video.renderer,video.texture,NULL,NULL))
        return SDL_SetError("Firmware present: %s",video.GetError());
    video.RenderPresent(video.renderer);
    return true;
}

void handheld_pump(void) {
    if (!enabled) return;
    SDL_Event event = {0};
    if (video.texture) {
        union { Uint32 type; Uint64 storage[8]; } e;
        while (video.PollEvent(&e)) {
            if (e.type == 0x100) { event.type = SDL_EVENT_QUIT; SDL_PushEvent(&event); }
            if (e.type == 0x103) sleep_request = 1; // SDL_APP_WILLENTERBACKGROUND
            if (e.type == 0x106) sleep_request = 0; // SDL_APP_DIDENTERFOREGROUND
        }
    }
    if (asleep != !!sleep_request) {
        asleep = !!sleep_request;
        event.type = asleep ? SDL_EVENT_WILL_ENTER_BACKGROUND : SDL_EVENT_DID_ENTER_FOREGROUND;
        SDL_PushEvent(&event);
    }
}

void handheld_map(SDL_JoystickID id) {
    if (!trimui || SDL_IsGamepad(id)) return;
    char guid[33], mapping[512];
    SDL_GUIDToString(SDL_GetJoystickGUIDForID(id),guid,sizeof guid);
    SDL_Joystick *stick = SDL_OpenJoystick(id);
    if (!stick) return;
    bool axes = SDL_GetNumJoystickAxes(stick) >= 6;
    SDL_CloseJoystick(stick);
    SDL_snprintf(mapping,sizeof mapping,
        "%s,TrimUI,a:b1,b:b0,x:b3,y:b2,leftshoulder:b4,rightshoulder:b5,back:b6,start:b7,"
        "guide:b8,dpup:h0.1,dpright:h0.2,dpdown:h0.4,dpleft:h0.8,%s,",guid,
        axes ? "lefttrigger:a2,righttrigger:a5" : "lefttrigger:b10,righttrigger:b11");
    if (SDL_AddGamepadMapping(mapping)<0) SDL_Log("TrimUI input: %s",SDL_GetError());
}

void handheld_shutdown(void) {
    if (video.surface) SDL_DestroySurface(video.surface);
    if (video.texture) video.DestroyTexture(video.texture);
    if (video.renderer) video.DestroyRenderer(video.renderer);
    if (video.window) video.DestroyWindow(video.window);
    if (video.Quit) video.Quit();
#ifdef __linux__
    if (video.library) dlclose(video.library);
#endif
}
