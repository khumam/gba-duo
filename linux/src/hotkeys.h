#pragma once
#include "options.h"

// Decide each binding at key-down. Releasing the modifier first must never
// turn a swallowed key into an ordinary game button.
struct Hotkeys {
    Uint64 held, swallowed;
    unsigned actions, edges;
    int tap;
    bool used;
};

static inline Uint64 key_mask(int button) {
    return button >= 0 && button <= RIGHT_TRIGGER ? (Uint64)1 << button : 0;
}

static inline void hotkey_event(struct Hotkeys *keys, const struct Options *o, int button, bool down) {
    Uint64 bit = key_mask(button);
    if (!bit || !!(keys->held & bit) == down) return;
    if (!down) {
        keys->held &= ~bit;
        keys->swallowed &= ~bit;
        if (button == o->modifier && !keys->used) keys->tap = 3;
        for (int i = 0; i < 9; ++i)
            if (o->actions[i] == button) keys->actions &= ~(1u << i);
        return;
    }
    bool chord = (keys->held & key_mask(o->modifier)) != 0;
    keys->held |= bit;
    if (button == o->modifier) {
        keys->used = false;
        keys->swallowed |= bit;
        return;
    }
    if (chord) {
        keys->used = true;
        keys->swallowed |= bit;
    }
    for (int i = 0; i < 9; ++i) {
        unsigned action = 1u << i;
        if (o->actions[i] != button || !!(o->chords & action) != chord) continue;
        keys->swallowed |= bit;
        keys->actions |= action;
        keys->edges |= action;
    }
}

static inline Uint64 game_buttons(struct Hotkeys *keys, const struct Options *o) {
    Uint64 mask = keys->held & ~keys->swallowed;
    if (keys->tap > 0) {
        --keys->tap;
        mask |= key_mask(o->modifier);
    }
    return mask;
}
