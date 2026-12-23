#pragma once
#include <SDL3/SDL.h>

// Stereo PCM16, same 1024-frame Hann window and 50% overlap as AudioStretch.kt.
// At 2x through 4x the next grain never begins inside the current window.
enum { GRAIN = 1024, HOP = 512 };
struct Stretch {
    int speed, position;
    bool primed;
    float tail[HOP * 2], window[HOP];
};
static inline void stretch_init(struct Stretch *s) {
    for (int i = 0; i < HOP; ++i)
        s->window[i] = .5f - .5f * SDL_cosf(2.f * SDL_PI_F * (i + .5f) / GRAIN);
}
static inline int stretch_pcm(struct Stretch *s, short *samples, int frames, int speed) {
    if (s->speed != speed) {
        s->position = 0;
        s->primed = false;
        s->speed = speed;
    }
    if (speed == 1) return frames;
    int written = 0;
    for (int i = 0; i < frames; i++) {
        int p = s->position;
        if (p < HOP && s->primed) {
            for (int c = 0; c < 2; c++) {
                float value = s->tail[p * 2 + c] + samples[i * 2 + c] * s->window[p];
                samples[written * 2 + c] = (short)SDL_clamp(value, -32768.f, 32767.f);
            }
            written++;
        } else if (p >= HOP && p < GRAIN) {
            for (int c = 0; c < 2; c++)
                s->tail[(p - HOP) * 2 + c] = samples[i * 2 + c] * (1.f - s->window[p - HOP]);
        }
        if (++s->position == speed * HOP) {
            s->position = 0;
            s->primed = true;
        }
    }
    return written;
}
