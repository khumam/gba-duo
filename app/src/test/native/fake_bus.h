#ifndef FAKE_BUS_H
#define FAKE_BUS_H

#include <stddef.h>
#include <stdint.h>

extern int fake_platform;
/** Bytes that reached gbaduo_bus_write8 since fake_reset. */
extern unsigned fake_writes;

void fake_reset(int platform);
uint8_t fake_peek(uint32_t address);
/** What gbaduo_bus_crc32 reports while a game is "loaded". */
extern uint32_t fake_crc32;
/** Maps a copy of [bytes] at 0x08000000 (GBA), replacing any ROM. */
void fake_set_rom(const uint8_t* bytes, size_t size);
/** Maps a ROM file at 0x08000000 (GBA); 0 if it can't be read. */
int fake_load_rom(const char* path);

#endif
