#include "handheld.h"
#include "frontend.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Frontends may pass an unescaped filesystem path or a local file URI.
// '+' is literal in URI paths. Only decode the URI form, once.
static int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    int n = SDL_tolower((unsigned char)c) - 'a';
    return n >= 0 && n < 6 ? n + 10 : -1;
}
static char *launch_path(const char *value) {
    if (SDL_strncasecmp(value, "file:/", 6) != 0)
        return *value && !strstr(value, "://") ? SDL_strdup(value) : NULL;
    const char *path = value + 5;
    if (!strncmp(path, "//", 2)) {
        path += 2;
        if (!SDL_strncasecmp(path, "localhost/", 10)) path += 9;
        if (*path != '/') return NULL;
    }
    char *result = SDL_strdup(path);
    if (!result) return NULL;
    char *out = result;
    while (*path && *path != '?' && *path != '#') {
        if (*path != '%') {
            *out++ = *path++;
            continue;
        }
        int hi = hex_digit(path[1]), lo = hi < 0 ? -1 : hex_digit(path[2]);
        if (hi < 0 || lo < 0 || (!hi && !lo)) {
            SDL_free(result);
            return NULL;
        }
        *out++ = (char)(hi * 16 + lo);
        path += 3;
    }
    *out = 0;
    return result;
}
static bool launch_key(const char *arg) {
    size_t n = strcspn(arg, "=");
    return (n == 5 && !SDL_strncasecmp(arg, "--rom", n)) ||
           (n == 6 && (!SDL_strncasecmp(arg, "--file", n) || !SDL_strncasecmp(arg, "--path", n)));
}

int main(int argc, char **argv) {
    const char *rom = NULL;
    const char *dir = NULL;
    bool fullscreen = false;
    int limit = 0;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--fullscreen"))
            fullscreen = true;
        else if (!strcmp(argv[i], "--save-dir") && i + 1 < argc)
            dir = argv[++i];
        else if (!strcmp(argv[i], "--frames") && i + 1 < argc) {
            char *end;
            long frames = strtol(argv[++i], &end, 10);
            if (*end || frames <= 0 || frames > INT_MAX) goto usage;
            limit = (int)frames;
        } else if (!rom && launch_key(argv[i])) {
            const char *equal = strchr(argv[i], '=');
            if (equal)
                rom = equal + 1;
            else if (i + 1 < argc)
                rom = argv[++i];
            else
                goto usage;
        } else if (!rom && !strcmp(argv[i], "--") && i + 2 == argc)
            rom = argv[++i];
        else if (!rom && argv[i][0] != '-')
            rom = argv[i];
        else
            goto usage;
    }

    char *path = rom ? launch_path(rom) : NULL;
    if (rom && !path) {
        fprintf(stderr, "Expected a local ROM path or file URI. Mount document providers first.\n");
        return 2;
    }
    rom = path;
    int width=960,height=640;
    if (!handheld_init(&width,&height) || !SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        fprintf(stderr, "SDL: %s\n", SDL_GetError());
        handheld_shutdown();
        SDL_Quit();
        SDL_free(path);
        return 1;
    }
    if (handheld_active()) {
        SDL_HideCursor();
        const char *db = SDL_getenv("GBADUO_CONTROLLER_DB");
        if (db && SDL_AddGamepadMappingsFromFile(db)<0) SDL_Log("Mappings: %s",SDL_GetError());
    }
    char *pref = dir ? NULL : SDL_GetPrefPath("", "gbaduo");
    struct Frontend app = {.save_dir = dir ? dir : pref, .limit = limit};
    SDL_PathInfo info;
    bool browse = !rom || (SDL_GetPathInfo(rom, &info) && info.type == SDL_PATHTYPE_DIRECTORY);
    int result = 1;
    int forwarded = 0;
    if (app.save_dir && SDL_CreateDirectory(app.save_dir))
        forwarded = launcher_start(app.save_dir, browse ? NULL : path);
    if (forwarded) {
        result = forwarded < 0;
        if (result) fprintf(stderr, "Could not forward ROM to the current player.\n");
    } else if (!app.save_dir ||
               !handheld_window(&app.window,&app.renderer,width,height,fullscreen)) {
        fprintf(stderr, "SDL: %s\n", SDL_GetError());
    } else {
        result = browse ? library(&app, rom) : run_external(&app, rom) == FAILED;
        while (launcher_pending()) {
            char *next = launcher_next();
            if (!next) break;
            SDL_RaiseWindow(app.window);
            result = run_external(&app, next) == FAILED;
            SDL_free(next);
        }
    }
    launcher_stop();
    if (app.pad) SDL_CloseGamepad(app.pad);
    SDL_DestroyRenderer(app.renderer);
    SDL_DestroyWindow(app.window);
    handheld_shutdown();
    SDL_free(path);
    SDL_free(pref);
    SDL_Quit();
    return result;
usage:
    fprintf(stderr, "Usage: gbaduo [--fullscreen] [--save-dir DIR] [--frames N] [--rom|--path|--file] "
                    "[ROM|file:///PATH|DIRECTORY]\n");
    return 2;
}
