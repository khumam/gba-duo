#include "bus.h"
#include <mgba/core/core.h>
#include <string.h>

// The sandbox runs synchronously between frames, on the thread owning this core.
static struct mCore *current;
static uint32_t checksum;
void pack_attach(struct mCore *core,uint32_t crc) { current=core; checksum=crc; }
int gbaduo_bus_platform(void) {
    return !current?GBADUO_BUS_NONE:current->platform(current)==mPLATFORM_GBA?GBADUO_BUS_GBA:GBADUO_BUS_GB;
}
uint8_t gbaduo_bus_read8(uint32_t a) {return current?current->rawRead8(current,a,-1):0;}
uint16_t gbaduo_bus_read16(uint32_t a) {return current?current->rawRead16(current,a,-1):0;}
uint32_t gbaduo_bus_read32(uint32_t a) {return current?current->rawRead32(current,a,-1):0;}
void gbaduo_bus_write8(uint32_t a,uint8_t v) {if(current) current->rawWrite8(current,a,-1,v);}
uint32_t gbaduo_bus_crc32(void) {return checksum;}
void gbaduo_bus_game_code(char out[9]) {
    memset(out,0,9);
    if(current) current->getGameCode(current,out);
    out[8]=0;
    if(!memcmp(out,"AGB-",4)) memmove(out,out+4,5);
}
