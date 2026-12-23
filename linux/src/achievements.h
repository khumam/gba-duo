#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <SDL3/SDL.h>
#ifdef __cplusplus
#include "providers.h"
bool ra_hardcore(bool requested);
Entries ra_login(const string &user, const string &password, std::atomic_bool &cancel);
struct Achievement {
    string name, value;
    bool enabled = false;
    int points = 0;
    string progress;
    string score(bool spanish = false) const;
};
struct AchievementSet {
    std::vector<Achievement> items;
    string warning, detail;
    int unlocked = 0, earned = 0, points = 0;
    void add(Achievement item);
    string summary(bool spanish = false) const;
};
AchievementSet ra_list(const fs::path &dir, const string &id, const string &user);
extern "C" {
#endif
struct Achievements;
struct Achievements *ra_start(const char *dir, uint32_t crc, const char *rom, int gba, void *core,
                              uint8_t (*read_byte)(void *, uint32_t));
void ra_frame(struct Achievements *);
void ra_draw(struct Achievements *, SDL_Renderer *);
void ra_snapshot(struct Achievements *);
bool ra_pause_now(struct Achievements *, bool requested, bool holding);
void ra_time_jumped(struct Achievements *);
void ra_idle(struct Achievements *);
void ra_stop(struct Achievements *);
#ifdef __cplusplus
}
#endif
