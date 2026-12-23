#pragma once
#include <SDL3/SDL.h>

// Queue sizes are measured in stereo frames, before SDL converts to the device format.
struct AudioControl {
    int rate, target, capacity;
    Uint64 raised;
    double producing;
};
static inline struct AudioControl audio_control(int hz, int minimum) {
    int rate = hz >= 32000 && hz <= 48000 ? hz : 48000;
    int target = SDL_max(rate / 20, minimum);
    struct AudioControl control = {rate, target, 3 * target, 0, (double)rate};
    return control;
}
static inline void audio_stall(struct AudioControl *c, Uint64 now) {
    if (c->raised && now - c->raised < 2000) return;
    c->raised = now;
    c->target = SDL_min(c->capacity * 2 / 3, c->target + c->rate / 100);
}
static inline double audio_rate(const struct AudioControl *c, int queued) {
    double error = SDL_clamp((c->target - queued) / (double)c->target, -1.0, 1.0);
    return c->rate * (1.0 + SDL_floor(error * 50 + .5) / 10000.0);
}
