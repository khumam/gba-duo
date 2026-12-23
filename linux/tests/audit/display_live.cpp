// Exercise real SDL windows with a simulated second monitor on the dummy video driver.
// Linux test binary only. The application itself never links these wrappers.
#include "frontend.h"
#include "settings.h"
#include <cstdio>
#include <cstdlib>
#include <unistd.h>

static Frontend app{};
static int step, mode;
static bool connected;
static constexpr SDL_DisplayID simulated = 0x7ffffffe;

static void require(bool ok, const char *reason) {
    if (ok) return;
    std::fprintf(stderr, "Display mode %d step %d: %s (%s)\n", mode, step, reason, SDL_GetError());
    std::exit(1);
}

extern "C" SDL_DisplayID *__wrap_SDL_GetDisplays(int *count) {
    *count = connected ? 2 : 1;
    auto list = static_cast<SDL_DisplayID *>(SDL_calloc(3, sizeof(SDL_DisplayID)));
    list[0] = SDL_GetDisplayForWindow(app.window);
    if (connected) list[1] = simulated;
    return list;
}

extern "C" bool __wrap_SDL_GetDisplayBounds(SDL_DisplayID id, SDL_Rect *bounds) {
    if (id != simulated) return false;
    *bounds = {960, 0, 640, 480};
    return true;
}

extern "C" bool __wrap_SDL_PollEvent(SDL_Event *event) {
    int count = 0;
    auto windows = SDL_GetWindows(&count);
    auto second = count == 2 ? windows[windows[0] == app.window ? 1 : 0] : nullptr;
    SDL_free(windows);
    require((app.companion != nullptr) == (mode != 2), "direct launch companion card");
    require(count == (connected && mode != 2 ? 2 : 1), "unexpected number of windows");
    if (second) {
        bool hidden = SDL_GetWindowFlags(second) & SDL_WINDOW_HIDDEN;
        require(hidden == (step == 2), "companion visibility");
    }
    *event = {};
    event->window.windowID = SDL_GetWindowID(app.window);
    switch (step++) {
    case 0:
        connected = true;
        event->type = SDL_EVENT_DISPLAY_ADDED;
        break;
    case 1:
        event->type = SDL_EVENT_WINDOW_FOCUS_LOST;
        break;
    case 2:
        event->type = SDL_EVENT_WINDOW_FOCUS_GAINED;
        break;
    case 3:
        connected = false;
        event->type = SDL_EVENT_DISPLAY_REMOVED;
        break;
    default:
        return false;
    }
    return true;
}

int main(int argc, char **argv) {
    require(argc == 2, "expected a ROM path");
    char dir[] = "/tmp/gbaduo-display-XXXXXX";
    require(mkdtemp(dir) != nullptr, "temporary saves");
    app.save_dir = dir;
    app.limit = 12;
    require(SDL_Init(SDL_INIT_VIDEO), "SDL");
    require(SDL_CreateWindowAndRenderer("Display test", 960, 540, 0, &app.window, &app.renderer), "window");
    for (mode = 0; mode <= 2; ++mode) {
        step = 0;
        Preferences(dir).set("companion", std::to_string(mode));
        require(run_external(&app, argv[1]) == FINISHED && step >= 5, "player");
        std::printf("Display mode %d: attach, background, foreground, detach OK\n", mode);
    }
    SDL_DestroyRenderer(app.renderer);
    SDL_DestroyWindow(app.window);
    SDL_Quit();
    fs::remove_all(dir);
}
