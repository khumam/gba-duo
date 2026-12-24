#include <math.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>

#include "bus.h"
#include "script.h"

/* GBADUO_HOST_TEST builds this file on the desktop for the test harness
 * (app/src/test/native): no JNI, logs to stderr. */
#ifdef GBADUO_HOST_TEST
#define LOG_PRINT(level, tag, ...) (fprintf(stderr, "%s %s: ", level, tag), fprintf(stderr, __VA_ARGS__), fputc('\n', stderr))
#define LOG_INFO "I"
#define LOG_ERROR "E"
#else
#include <jni.h>
#include <android/log.h>
#define LOG_PRINT(level, tag, ...) __android_log_print(level, tag, __VA_ARGS__)
#define LOG_INFO ANDROID_LOG_INFO
#define LOG_ERROR ANDROID_LOG_ERROR
#endif

#define LOG_TAG "GBADuoScript"
#define LOGE(...) LOG_PRINT(LOG_ERROR, LOG_TAG, __VA_ARGS__)

#define SCRIPT_MEMORY_LIMIT (16u * 1024u * 1024u)
/*
 * Each update(), action and ui change runs on the emu thread between frames, so it gets
 * a budget: Lua instructions plus charged C work (charge()), and wall-clock time. The
 * revamp packs use about 50K and under 1 ms on a desktop; 1M and 25 ms (one or two
 * frames) leave room for heavier packs while a runaway one costs at most a hitch.
 * Loading (top level + init(), once per game start) gets more: it parses data tables.
 */
#define INSTRUCTION_BUDGET_PER_TICK 1000000L
#define TIME_BUDGET_PER_TICK_MS 25
/* game.lua's frame() and wide() run every frame, each with its own small budget. */
#define INSTRUCTION_BUDGET_PER_FRAME 100000L
#define TIME_BUDGET_PER_FRAME_MS 2
/* Hook errors in a row (per hook) after which game.lua is switched off. */
#define GAME_MAX_ERROR_STREAK 5
#define INSTRUCTION_BUDGET_LOAD 5000000L
#define TIME_BUDGET_LOAD_MS 250
/* How often the count hook checks the budget: often enough that a loop of slow single
 * instructions (string.rep of megabytes) overshoots the time limit by little. */
#define HOOK_INSTRUCTION_INTERVAL 200
#define JSON_MAX_DEPTH 32
/* Decoded images kept at once, and their total size: a pack showing a full item
 * grid (each icon its own image) plus a map stays cached instead of re-decoding
 * every tick, and the pixels stay bounded (4M px = 16 MB). */
#define IMAGE_CACHE_SIZE 96
#define IMAGE_CACHE_MAX_PIXELS (4u * 1024u * 1024u)
/* Caps on pack-controlled sizes: these buffers live outside the Lua memory limit
 * and are filled by C loops the instruction budget doesn't count. */
#define LZ77_MAX_OUTPUT (1024u * 1024u)
#define IMAGE_MAX_DIMENSION 256


struct CachedImage {
    bool used;
    uint32_t key;
    int width;
    int height;
    uint32_t* pixels; /* ARGB8888, width*height */
};

struct GbaDuoScript {
    lua_State* L;
    size_t memUsed;
    long instructionsLeft;
    long instructionBudget; /* what instructionsLeft started at */
    struct timespec deadline;
    char packDir[1024];
    char lastError[512];
    struct CachedImage images[IMAGE_CACHE_SIZE];
    int nextImageSlot;
    /* mem.write*: open only for the length of one action call made with may_write
     * (see gbaduo_script_action); tapBytesLeft is that call's remaining allowance. */
    bool writeWindow;
    bool requestedConfirm;
    unsigned confirmFrames;
    uint32_t tapBytesLeft;
    /* game.lua: consecutive errors of frame() / wide(); five of either switch it off. */
    int errorStreak[3];
    bool disabled;
    bool loggedWrite;
};

/* Two independent sandboxes: main.lua's (the companion) and game.lua's. Both run on the
 * emu thread; each public entry point selects its own with activate(), and the Lua C
 * callbacks work on whichever is active. The selection is per thread, so nativeImage on
 * the UI thread (always the companion's) can't disturb a game hook mid-call. */
enum { SCRIPT_COMPANION = 0, SCRIPT_GAME = 1 };

static struct GbaDuoScript g_scripts[2];
static __thread struct GbaDuoScript* g_active = &g_scripts[SCRIPT_COMPANION];
#define g_script (*g_active)

static void activate(int which) {
    g_active = &g_scripts[which];
}

/* Guards g_script.images: gfx.decode/unloadScript run on the emu thread while
 * nativeImage is called from the UI thread. */
static pthread_mutex_t g_imageLock = PTHREAD_MUTEX_INITIALIZER;

/* ------------------------------------------------------------------------ */
/* Capped allocator + instruction-count hook                                */
/* ------------------------------------------------------------------------ */

static bool past_deadline(void);
static void instruction_hook(lua_State* L, lua_Debug* ar);

static void* script_alloc(void* ud, void* ptr, size_t osize, size_t nsize) {
    struct GbaDuoScript* s = (struct GbaDuoScript*) ud;
    if (nsize == 0) {
        if (ptr) {
            s->memUsed -= osize;
            free(ptr);
        }
        return NULL;
    }
    size_t oldAccounted = ptr ? osize : 0;
    size_t newUsed = s->memUsed - oldAccounted + nsize;
    if (newUsed > SCRIPT_MEMORY_LIMIT) {
        return NULL; /* Lua treats this as LUA_ERRMEM */
    }
    void* newPtr = realloc(ptr, nsize);
    if (!newPtr) {
        return NULL;
    }
    s->memUsed = newUsed;
    /* A big allocation past the deadline (string.rep, table.concat of megabytes): have
     * the count hook check on the very next instruction rather than up to
     * HOOK_INSTRUCTION_INTERVAL slow ones later. lua_sethook is safe at any point. */
    if (nsize >= 65536 && s->L && past_deadline()) {
        lua_sethook(s->L, instruction_hook, LUA_MASKCOUNT, 1);
    }
    return newPtr;
}

/* Starts a call's budget: [instructions] and [ms] of wall-clock time from now. */
static void start_budget(long instructions, long ms) {
    if (g_script.L) {
        lua_sethook(g_script.L, instruction_hook, LUA_MASKCOUNT, HOOK_INSTRUCTION_INTERVAL);
    }
    g_script.instructionsLeft = instructions;
    g_script.instructionBudget = instructions;
    clock_gettime(CLOCK_MONOTONIC, &g_script.deadline);
#ifdef GBADUO_TEST_CLOCK
    // The sanitizer harness can isolate the instruction limit from scheduler stalls.
    extern bool gbaduo_test_instruction_limit;
    if (gbaduo_test_instruction_limit) ms = 5000;
#endif
    g_script.deadline.tv_sec += ms / 1000;
    g_script.deadline.tv_nsec += (ms % 1000) * 1000000L;
    if (g_script.deadline.tv_nsec >= 1000000000L) {
        g_script.deadline.tv_sec++;
        g_script.deadline.tv_nsec -= 1000000000L;
    }
}

static bool past_deadline(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return now.tv_sec > g_script.deadline.tv_sec ||
           (now.tv_sec == g_script.deadline.tv_sec && now.tv_nsec > g_script.deadline.tv_nsec);
}

static void check_budget(lua_State* L) {
    if (g_script.instructionsLeft <= 0) {
        luaL_error(L, "script exceeded its per-tick instruction budget");
    }
    if (past_deadline()) {
        luaL_error(L, "script exceeded its per-tick time limit");
    }
}

/* Called by Lua's pattern matcher (lstrlib.c, LUA_PATTERN_STEP_HOOK) on every match
 * step: a pattern like ".-.-.-.-x" on a long string is one C call that could run for
 * minutes, out of the count hook's reach. Checks the clock every 1024 steps. */
void gbaduo_pattern_step(lua_State* L) {
    static unsigned steps;
    if ((++steps & 1023u) == 0 && past_deadline()) {
        luaL_error(L, "script exceeded its per-tick time limit");
    }
}

static void instruction_hook(lua_State* L, lua_Debug* ar) {
    (void) ar;
    g_script.instructionsLeft -= HOOK_INSTRUCTION_INTERVAL;
    check_budget(L);
}

/*
 * C work a call does for the script (bytes read, pixels drawn) comes out of the same
 * budget, one instruction per unit: otherwise a loop of a few Lua instructions around
 * mem.read(addr, 65536) or an uncached gfx.* call could hold the emu thread for minutes.
 * Call before allocating anything: on an empty budget this raises a Lua error.
 */
static void charge(lua_State* L, size_t units) {
    long cost = units > (size_t) INSTRUCTION_BUDGET_LOAD ? INSTRUCTION_BUDGET_LOAD : (long) units;
    g_script.instructionsLeft -= cost;
    check_budget(L);
}

/* ------------------------------------------------------------------------ */
/* mem.* API                                                                */
/* ------------------------------------------------------------------------ */

static int l_mem_u8(lua_State* L) {
    uint32_t addr = (uint32_t) luaL_checkinteger(L, 1);
    lua_pushinteger(L, gbaduo_bus_read8(addr));
    return 1;
}

static int l_mem_s8(lua_State* L) {
    uint32_t addr = (uint32_t) luaL_checkinteger(L, 1);
    int8_t v = (int8_t) gbaduo_bus_read8(addr);
    lua_pushinteger(L, v);
    return 1;
}

static int l_mem_u16(lua_State* L) {
    uint32_t addr = (uint32_t) luaL_checkinteger(L, 1);
    lua_pushinteger(L, gbaduo_bus_read16(addr));
    return 1;
}

static int l_mem_s16(lua_State* L) {
    uint32_t addr = (uint32_t) luaL_checkinteger(L, 1);
    int16_t v = (int16_t) gbaduo_bus_read16(addr);
    lua_pushinteger(L, v);
    return 1;
}

static int l_mem_u32(lua_State* L) {
    uint32_t addr = (uint32_t) luaL_checkinteger(L, 1);
    lua_pushinteger(L, (lua_Integer) gbaduo_bus_read32(addr));
    return 1;
}

static int l_mem_s32(lua_State* L) {
    uint32_t addr = (uint32_t) luaL_checkinteger(L, 1);
    int32_t v = (int32_t) gbaduo_bus_read32(addr);
    lua_pushinteger(L, v);
    return 1;
}

/* Bigger reads error rather than come back short: read in chunks. */
#define MEM_READ_MAX 65536

static int l_mem_read(lua_State* L) {
    uint32_t addr = (uint32_t) luaL_checkinteger(L, 1);
    lua_Integer n = luaL_checkinteger(L, 2);
    if (n < 0) n = 0;
    if (n > MEM_READ_MAX) {
        return luaL_error(L, "mem.read: %d bytes at most per call (asked for %I)", MEM_READ_MAX, n);
    }
    charge(L, (size_t) n);
    if (n == 0) {
        lua_pushliteral(L, "");
        return 1;
    }
    char* buf = malloc((size_t) n);
    if (!buf) {
        return luaL_error(L, "mem.read: out of memory");
    }
    for (lua_Integer i = 0; i < n; i++) {
        buf[i] = (char) gbaduo_bus_read8(addr + (uint32_t) i);
    }
    lua_pushlstring(L, buf, (size_t) n);
    free(buf);
    return 1;
}

/* ------------------------------------------------------------------------ */
/* mem.write* — only from a tap, only RAM, capped (bus.h, memwrite.c)       */
/* ------------------------------------------------------------------------ */

/* Every refusal returns false plus why, so a pack can show it on the companion screen. */
static int write_refused(lua_State* L, const char* why) {
    lua_pushboolean(L, 0);
    lua_pushstring(L, why);
    return 2;
}

static int l_input_confirm(lua_State* L) {
    if (g_active != &g_scripts[SCRIPT_COMPANION] || !g_script.writeWindow) {
        return write_refused(L, "confirmation requires Game Changes permission and a companion tap");
    }
    if (g_script.requestedConfirm || g_script.confirmFrames) {
        return write_refused(L, "confirmation is already queued");
    }
    g_script.requestedConfirm = true;
    lua_pushboolean(L, 1);
    return 1;
}

bool gbaduo_script_take_confirm(void) {
    struct GbaDuoScript* companion = &g_scripts[SCRIPT_COMPANION];
    if (!companion->confirmFrames) return false;
    --companion->confirmFrames;
    return true;
}

void gbaduo_script_cancel_confirm(void) {
    g_scripts[SCRIPT_COMPANION].confirmFrames = 0;
}

static int write_checked(lua_State* L, lua_Integer address, const uint8_t* bytes, size_t size) {
    if (!g_script.writeWindow) {
        return write_refused(L, "writing is only allowed from a tap, with the player's permission");
    }
    if (address < 0 || address > (lua_Integer) UINT32_MAX) {
        return write_refused(L, "address out of range");
    }
    if (size == 0 || size > SCRIPT_WRITE_MAX_PER_CALL) {
        return write_refused(L, "a write must be 1 to 64 bytes");
    }
    if (size > g_script.tapBytesLeft) {
        return write_refused(L, "at most 256 bytes per tap");
    }
    if (!gbaduo_write_bytes((uint32_t) address, bytes, size)) {
        return write_refused(L, "not writable RAM");
    }
    g_script.tapBytesLeft -= (uint32_t) size;
    /* game.lua can write every frame: log the first write, not sixty a second. */
    if (g_active != &g_scripts[SCRIPT_GAME] || !g_script.loggedWrite) {
        g_script.loggedWrite = true;
        LOG_PRINT(LOG_INFO, "Companion", "pack wrote %u byte(s) at 0x%08X", (unsigned) size, (unsigned) address);
    }
    lua_pushboolean(L, 1);
    return 1;
}

static int l_mem_write8(lua_State* L) {
    lua_Integer address = luaL_checkinteger(L, 1);
    lua_Integer value = luaL_checkinteger(L, 2);
    uint8_t b[1] = {(uint8_t) value};
    return write_checked(L, address, b, sizeof(b));
}

static int l_mem_write16(lua_State* L) {
    lua_Integer address = luaL_checkinteger(L, 1);
    lua_Integer value = luaL_checkinteger(L, 2);
    uint8_t b[2] = {(uint8_t) value, (uint8_t) (value >> 8)};
    return write_checked(L, address, b, sizeof(b));
}

static int l_mem_write32(lua_State* L) {
    lua_Integer address = luaL_checkinteger(L, 1);
    lua_Integer value = luaL_checkinteger(L, 2);
    uint8_t b[4] = {(uint8_t) value, (uint8_t) (value >> 8), (uint8_t) (value >> 16), (uint8_t) (value >> 24)};
    return write_checked(L, address, b, sizeof(b));
}

/* mem.write(addr, bytes): a short Lua string of raw bytes. */
static int l_mem_write(lua_State* L) {
    lua_Integer address = luaL_checkinteger(L, 1);
    size_t size = 0;
    const char* bytes = luaL_checklstring(L, 2, &size);
    return write_checked(L, address, (const uint8_t*) bytes, size);
}

bool gbaduo_script_writes_open(void) {
    activate(SCRIPT_COMPANION);
    return g_script.writeWindow;
}

/* ------------------------------------------------------------------------ */
/* log()                                                                    */
/* ------------------------------------------------------------------------ */

static int l_log(lua_State* L) {
    const char* msg = luaL_tolstring(L, 1, NULL);
    LOG_PRINT(LOG_INFO, "GBADuoPack", "%s", msg);
    lua_pop(L, 1); /* pop the string luaL_tolstring pushed */
    return 0;
}

/* ------------------------------------------------------------------------ */
/* LZ77 (GBA BIOS type-0x10 compression)                                    */
/* ------------------------------------------------------------------------ */

/** Decompresses GBA LZ77 data starting at [addr]; returns a malloc'd buffer and sets *outSize. */
static uint8_t* lz77_decompress(uint32_t addr, size_t* outSize) {
    bool core = gbaduo_bus_platform() != GBADUO_BUS_NONE;
    if (!core) {
        *outSize = 0;
        return NULL;
    }
    uint32_t header = gbaduo_bus_read32(addr);
    if ((header & 0xFF) != 0x10) {
        *outSize = 0;
        return NULL;
    }
    size_t size = (header >> 8) & 0xFFFFFF;
    if (size > LZ77_MAX_OUTPUT) {
        *outSize = 0;
        return NULL;
    }
    uint8_t* out = malloc(size > 0 ? size : 1);
    if (!out) {
        *outSize = 0;
        return NULL;
    }
    size_t outPos = 0;
    uint32_t src = addr + 4;

    while (outPos < size) {
        uint8_t flags = (uint8_t) gbaduo_bus_read8(src++);
        for (int bit = 7; bit >= 0 && outPos < size; bit--) {
            if ((flags & (1 << bit)) == 0) {
                out[outPos++] = (uint8_t) gbaduo_bus_read8(src++);
            } else {
                uint8_t b0 = (uint8_t) gbaduo_bus_read8(src++);
                uint8_t b1 = (uint8_t) gbaduo_bus_read8(src++);
                int length = (b0 >> 4) + 3;
                size_t disp = (size_t) ((b0 & 0x0F) << 8 | b1) + 1;
                if (disp > outPos) {
                    /* Back-reference before the start of the output: not LZ77 data. */
                    free(out);
                    *outSize = 0;
                    return NULL;
                }
                for (int i = 0; i < length && outPos < size; i++) {
                    out[outPos] = out[outPos - disp];
                    outPos++;
                }
            }
        }
    }
    *outSize = size;
    return out;
}

/** The output size an LZ77 block at [addr] claims (capped), 0 if it isn't one: for charge(). */
static size_t lz77_claimed_size(uint32_t addr) {
    uint32_t header = gbaduo_bus_read32(addr);
    if ((header & 0xFF) != 0x10) return 0;
    size_t size = (header >> 8) & 0xFFFFFF;
    return size > LZ77_MAX_OUTPUT ? LZ77_MAX_OUTPUT : size;
}

static int l_lz77(lua_State* L) {
    uint32_t addr = (uint32_t) luaL_checkinteger(L, 1);
    charge(L, lz77_claimed_size(addr));
    size_t size = 0;
    uint8_t* data = lz77_decompress(addr, &size);
    if (!data) {
        /* lua_pushfstring has no %x/%u, so format the message first. */
        char message[96];
        snprintf(message, sizeof(message), "lz77: no valid LZ77 data at 0x%08x (or larger than %u bytes)", addr, LZ77_MAX_OUTPUT);
        return luaL_error(L, "%s", message);
    }
    lua_pushlstring(L, (const char*) data, size);
    free(data);
    return 1;
}

/* ------------------------------------------------------------------------ */
/* gfx.decode{tiles=, palette=, width=, height=, bpp=4, lz77=}              */
/* ------------------------------------------------------------------------ */

static uint32_t fnv1a(const void* data, size_t len) {
    const uint8_t* p = (const uint8_t*) data;
    uint32_t hash = 0x811C9DC5u;
    for (size_t i = 0; i < len; i++) {
        hash ^= p[i];
        hash *= 0x01000193u;
    }
    return hash;
}

static struct CachedImage* image_cache_find(uint32_t key) {
    for (int i = 0; i < IMAGE_CACHE_SIZE; i++) {
        if (g_script.images[i].used && g_script.images[i].key == key) {
            return &g_script.images[i];
        }
    }
    return NULL;
}

static struct CachedImage* image_cache_store(uint32_t key, int width, int height, uint32_t* pixels) {
    /* Over the pixel budget: drop the oldest entries first (the slots after the next one). */
    size_t total = (size_t) width * height;
    for (int i = 0; i < IMAGE_CACHE_SIZE; i++) {
        if (g_script.images[i].used) total += (size_t) g_script.images[i].width * g_script.images[i].height;
    }
    for (int k = 0; k < IMAGE_CACHE_SIZE && total > IMAGE_CACHE_MAX_PIXELS; k++) {
        struct CachedImage* old = &g_script.images[(g_script.nextImageSlot + k) % IMAGE_CACHE_SIZE];
        if (!old->used) continue;
        total -= (size_t) old->width * old->height;
        free(old->pixels);
        old->used = false;
        old->pixels = NULL;
    }
    int slot = g_script.nextImageSlot;
    g_script.nextImageSlot = (slot + 1) % IMAGE_CACHE_SIZE;
    if (g_script.images[slot].used) {
        free(g_script.images[slot].pixels);
    }
    g_script.images[slot].used = true;
    g_script.images[slot].key = key;
    g_script.images[slot].width = width;
    g_script.images[slot].height = height;
    g_script.images[slot].pixels = pixels;
    return &g_script.images[slot];
}

/** A GBA BGR555 colour as ARGB8888; [transparent] gives alpha 0. */
static uint32_t gba_argb(uint16_t entry, bool transparent) {
    uint32_t r = (entry & 0x1F) << 3;
    uint32_t g = ((entry >> 5) & 0x1F) << 3;
    uint32_t b = ((entry >> 10) & 0x1F) << 3;
    uint32_t a = transparent ? 0 : 0xFFu;
    return (a << 24) | (r << 16) | (g << 8) | b;
}

static void push_image_key(lua_State* L, uint32_t key) {
    char keyStr[32];
    snprintf(keyStr, sizeof(keyStr), "gfx:%08x", key);
    lua_pushstring(L, keyStr);
}

/*
 * gfx.decode{ tiles, palette, width, height, bpp, lz77 } -> "gfx:..." key.
 *
 * [tiles] is an address of 4bpp tiles laid out row by row, or a Lua string holding those bytes (for art a pack
 * decompresses itself, e.g. Mystery Dungeon's AT4PX). [palette] is an address of 16 BGR555 colours, or a 32-byte
 * string of them. Strings take part in the cache key, so a different string is a different image.
 */
static int l_gfx_decode(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_getfield(L, 1, "tiles");
    const char* tilesStr = NULL;
    size_t tilesLen = 0;
    uint32_t tilesAddr = 0;
    if (lua_type(L, -1) == LUA_TSTRING) {
        tilesStr = lua_tolstring(L, -1, &tilesLen);
    } else {
        tilesAddr = (uint32_t) luaL_checkinteger(L, -1);
    }
    lua_getfield(L, 1, "palette");
    const char* paletteStr = NULL;
    size_t paletteLen = 0;
    uint32_t paletteAddr = 0;
    if (lua_type(L, -1) == LUA_TSTRING) {
        paletteStr = lua_tolstring(L, -1, &paletteLen);
        if (paletteLen < 32) {
            return luaL_error(L, "gfx.decode: a palette string needs 32 bytes (16 BGR555 colours)");
        }
    } else {
        paletteAddr = (uint32_t) luaL_checkinteger(L, -1);
    }
    lua_getfield(L, 1, "width");
    int width = (int) luaL_checkinteger(L, -1);
    lua_getfield(L, 1, "height");
    int height = (int) luaL_checkinteger(L, -1);
    lua_getfield(L, 1, "bpp");
    int bpp = lua_isnil(L, -1) ? 4 : (int) luaL_checkinteger(L, -1);
    lua_getfield(L, 1, "lz77");
    bool useLz77 = lua_toboolean(L, -1);
    lua_pop(L, 4); /* keep tiles and palette on the stack: the string pointers stay valid */

    if (bpp != 4) {
        return luaL_error(L, "gfx.decode: only bpp=4 is supported");
    }
    if (tilesStr && useLz77) {
        return luaL_error(L, "gfx.decode: lz77 needs a tiles address, not a string");
    }
    if (width <= 0 || height <= 0 || width % 8 != 0 || height % 8 != 0) {
        return luaL_error(L, "gfx.decode: width/height must be positive multiples of 8");
    }
    if (width > IMAGE_MAX_DIMENSION || height > IMAGE_MAX_DIMENSION) {
        return luaL_error(L, "gfx.decode: width/height must be at most %d", IMAGE_MAX_DIMENSION);
    }

    struct {
        uint32_t tilesAddr, paletteAddr;
        int width, height, bpp;
        bool lz77;
    } descriptor = {tilesAddr, paletteAddr, width, height, bpp, useLz77};
    uint32_t key = fnv1a(&descriptor, sizeof(descriptor));
    charge(L, tilesLen / 4);   /* hashing the string */
    if (tilesStr) {
        key = (key ^ fnv1a(tilesStr, tilesLen)) * 16777619u ^ 0x7115u;
    }
    if (paletteStr) {
        key = (key ^ fnv1a(paletteStr, 32)) * 16777619u ^ 0x9a1eu;
    }

    pthread_mutex_lock(&g_imageLock);
    bool cached = image_cache_find(key) != NULL;
    pthread_mutex_unlock(&g_imageLock);
    if (cached) {
        char keyStr[32];
        snprintf(keyStr, sizeof(keyStr), "gfx:%08x", key);
        lua_pushstring(L, keyStr);
        return 1;
    }

    bool core = gbaduo_bus_platform() != GBADUO_BUS_NONE;
    if (!core && !(tilesStr && paletteStr)) {
        return luaL_error(L, "gfx.decode: no ROM loaded");
    }
    charge(L, (size_t) width * height + (useLz77 ? lz77_claimed_size(tilesAddr) : 0));

    int tilesWide = width / 8;
    int tilesHigh = height / 8;
    size_t tileBytes = (size_t) tilesWide * tilesHigh * 32; /* 32 bytes per 8x8 4bpp tile */

    uint8_t* tileData;
    size_t decodedSize = 0;
    if (tilesStr) {
        if (tilesLen < tileBytes) {
            return luaL_error(L, "gfx.decode: tiles string is %d bytes, %d x %d needs %d", (int) tilesLen, width, height,
                              (int) tileBytes);
        }
        tileData = malloc(tileBytes);
        if (!tileData) {
            return luaL_error(L, "gfx.decode: out of memory");
        }
        memcpy(tileData, tilesStr, tileBytes);
    } else if (useLz77) {
        tileData = lz77_decompress(tilesAddr, &decodedSize);
        if (!tileData || decodedSize < tileBytes) {
            free(tileData);
            return luaL_error(L, "gfx.decode: LZ77 tile data missing or shorter than expected");
        }
    } else {
        tileData = malloc(tileBytes);
        if (!tileData) {
            return luaL_error(L, "gfx.decode: out of memory");
        }
        for (size_t i = 0; i < tileBytes; i++) {
            tileData[i] = (uint8_t) gbaduo_bus_read8(tilesAddr + (uint32_t) i);
        }
    }

    uint16_t palette[16];
    for (int i = 0; i < 16; i++) {
        palette[i] = paletteStr
            ? (uint16_t) ((uint8_t) paletteStr[i * 2] | ((uint8_t) paletteStr[i * 2 + 1] << 8))
            : (uint16_t) gbaduo_bus_read16(paletteAddr + (uint32_t) i * 2);
    }

    uint32_t* pixels = malloc((size_t) width * height * sizeof(uint32_t));
    if (!pixels) {
        free(tileData);
        return luaL_error(L, "gfx.decode: out of memory");
    }
    for (int ty = 0; ty < tilesHigh; ty++) {
        for (int tx = 0; tx < tilesWide; tx++) {
            int tileIndex = ty * tilesWide + tx;
            const uint8_t* tile = tileData + (size_t) tileIndex * 32;
            for (int row = 0; row < 8; row++) {
                for (int col = 0; col < 8; col += 2) {
                    uint8_t byte = tile[row * 4 + col / 2];
                    int lo = byte & 0x0F;
                    int hi = (byte >> 4) & 0x0F;
                    int px = tx * 8 + col;
                    int py = ty * 8 + row;
                    for (int k = 0; k < 2; k++) {
                        int paletteIndex = k == 0 ? lo : hi;
                        pixels[(size_t) py * width + (px + k)] = gba_argb(palette[paletteIndex], paletteIndex == 0);
                    }
                }
            }
        }
    }

    free(tileData);
    pthread_mutex_lock(&g_imageLock);
    image_cache_store(key, width, height, pixels);
    pthread_mutex_unlock(&g_imageLock);

    char keyStr[32];
    snprintf(keyStr, sizeof(keyStr), "gfx:%08x", key);
    lua_pushstring(L, keyStr);
    return 1;
}

/* Most tilemap entries per row (a GBA screen block is 32; wider maps exist in ROM data). */
#define TILEMAP_MAX_STRIDE 256

/*
 * gfx.tilemap{ tiles, palette, map, stride, x, y, width, height, opaque, lz77 } -> "gfx:..." key.
 *
 * Composes a picture the way the GBA draws a 4bpp text background: [map] holds u16
 * entries ([stride] per row; bits 0-9 tile number, 10 h-flip, 11 v-flip, 12-15 palette
 * bank), [tiles] the 8x8 tiles (32 bytes each), and [palette] palette bank 0 (bank n is
 * 32 bytes further each). The picture is [width] x [height] px starting at map cell
 * ([x], [y]). Colour 0 of every bank is transparent unless [opaque].
 * Everything is read from emulated memory (normally the ROM), raw, or with [lz77]
 * both [tiles] and [map] GBA LZ77-compressed (BIOS type 0x10), as many games store them.
 * [tiles], [map] and [palette] may also be Lua strings of those bytes (art a pack unpacks itself, e.g. Mystery
 * Dungeon's AT-compressed world map); a tile or cell past the end of a string reads as 0, and a bank past the end of
 * a palette string (32 bytes a bank, 512 for all 16) is black. Strings take part in the cache key.
 */
static const char* tilemap_bytes_arg(lua_State* L, size_t* len, uint32_t* addr) {
    if (lua_type(L, -1) == LUA_TSTRING) {
        return lua_tolstring(L, -1, len);
    }
    *addr = (uint32_t) luaL_checkinteger(L, -1);
    *len = 0;
    return NULL;
}

/*
 * gfx.tilemap{ layers = { {tiles, map, palette, stride, opaque, x, y, bpp}, ... }, x, y, width, height, scale, palette,
 *              stride, opaque, bpp } -> "gfx:..." key.
 *
 * Several background layers composed into one picture, bottom first (the top-most layer with a pixel wins), and
 * shrunk by [scale] (1-8, each picture pixel averages 2 x 2 samples of its scale x scale block): a whole area as a map,
 * e.g. Battle Network's areas (u16 tile entries for up to three BGs in EWRAM, tiles in VRAM, the BG palette).
 * [width] x [height] are map pixels (multiples of 8, up to 4096) from map cell ([x], [y]); the picture is
 * width/scale x height/scale, at most 512 x 512. A layer's fields default to the call's (palette, stride; the
 * bottom layer's opaque); a layer's own x / y shift its cells. [bpp] 8 (a layer's own or the call's; default 4; anything
 * else is an error) reads 64-byte tiles of one palette index a pixel (the GBA's 256-colour backgrounds, e.g. Battle Network 4's
 * areas), the palette is then 256 colours from [palette] and a cell's bits 12-15 are ignored. Tiles, map and palette are addresses or byte strings.
 * A map outside the ROM (RAM) is hashed into the key, so a changed map gives a new picture and an unchanged one
 * costs a hash. Tiles and palette given by address are not: the picture keeps the tiles it was first drawn with
 * (animated VRAM tiles don't redraw it), so draw it while the game shows that area (not over a menu).
 */
#define TILEMAP_LAYERS_MAX 4
#define TILEMAP_LAYERS_MAX_SOURCE 4096
#define TILEMAP_LAYERS_MAX_OUT 512
#define TILEMAP_LAYERS_MAX_CELL 4096
#define TILEMAP_LAYERS_MAX_MAP_BYTES (1024 * 1024)

struct TmLayer {
    const char* tilesStr; size_t tilesLen; uint32_t tilesAddr;
    const char* mapStr; size_t mapLen; uint32_t mapAddr;
    const char* palStr; size_t palLen; uint32_t palAddr;
    int32_t stride, x, y, opaque, bpp;   /* bpp 4 (32-byte tiles, palette bank per cell) or 8 (64-byte tiles, 256 colours) */
    uint8_t* tiles; size_t tileSize;   /* filled before drawing */
    uint8_t* map; size_t mapSize;
    uint16_t pal[16][16];
};

static uint32_t hash_bus(uint32_t hash, uint32_t addr, size_t len) {   /* bytes off the bus, FNV-1a */
    for (size_t i = 0; i < len; i++) {
        hash ^= gbaduo_bus_read8(addr + (uint32_t) i);
        hash *= 0x01000193u;
    }
    return hash;
}

static uint32_t hash_bytes(uint32_t hash, const void* data, size_t len) {
    const uint8_t* p = (const uint8_t*) data;
    for (size_t i = 0; i < len; i++) {
        hash ^= p[i];
        hash *= 0x01000193u;
    }
    return hash;
}

static int tilemap_layers(lua_State* L) {
    lua_settop(L, 1);
    lua_getfield(L, 1, "width");
    lua_Integer width = luaL_checkinteger(L, -1);
    lua_getfield(L, 1, "height");
    lua_Integer height = luaL_checkinteger(L, -1);
    lua_getfield(L, 1, "scale");
    lua_Integer scale = lua_isnil(L, -1) ? 1 : luaL_checkinteger(L, -1);
    lua_getfield(L, 1, "x");
    lua_Integer x0 = lua_isnil(L, -1) ? 0 : luaL_checkinteger(L, -1);
    lua_getfield(L, 1, "y");
    lua_Integer y0 = lua_isnil(L, -1) ? 0 : luaL_checkinteger(L, -1);
    lua_getfield(L, 1, "stride");
    lua_Integer stride0 = lua_isnil(L, -1) ? 32 : luaL_checkinteger(L, -1);
    lua_getfield(L, 1, "opaque");
    bool opaque0 = lua_toboolean(L, -1);
    lua_getfield(L, 1, "bpp");
    lua_Integer bpp0 = lua_isnil(L, -1) ? 4 : luaL_checkinteger(L, -1);
    lua_pop(L, 8);
    if (width <= 0 || height <= 0 || width % 8 != 0 || height % 8 != 0 ||
        width > TILEMAP_LAYERS_MAX_SOURCE || height > TILEMAP_LAYERS_MAX_SOURCE) {
        return luaL_error(L, "gfx.tilemap: width/height must be multiples of 8, at most %d", TILEMAP_LAYERS_MAX_SOURCE);
    }
    if (scale < 1 || scale > 8) {
        return luaL_error(L, "gfx.tilemap: scale must be 1 to 8");
    }
    int w = (int) ((width + scale - 1) / scale), h = (int) ((height + scale - 1) / scale);
    if (w > TILEMAP_LAYERS_MAX_OUT || h > TILEMAP_LAYERS_MAX_OUT) {
        return luaL_error(L, "gfx.tilemap: the picture (width/scale x height/scale) must be at most %d", TILEMAP_LAYERS_MAX_OUT);
    }
    if (x0 < 0 || y0 < 0 || x0 > 4096 || y0 > 4096) {
        return luaL_error(L, "gfx.tilemap: x/y outside the map");
    }

    struct TmLayer layers[TILEMAP_LAYERS_MAX];
    memset(layers, 0, sizeof(layers));
    lua_getfield(L, 1, "layers");                       /* stack: 1 args, 2 layers */
    luaL_checktype(L, 2, LUA_TTABLE);
    int count = (int) lua_rawlen(L, 2);
    if (count < 1 || count > TILEMAP_LAYERS_MAX) {
        return luaL_error(L, "gfx.tilemap: layers needs 1 to %d tables", TILEMAP_LAYERS_MAX);
    }
    /* strings stay valid while they are on the stack: keep every layer table there */
    for (int i = 0; i < count; i++) {
        lua_rawgeti(L, 2, i + 1);                        /* stack index 3 + i */
        if (!lua_istable(L, -1)) {
            return luaL_error(L, "gfx.tilemap: layer %d is not a table", i + 1);
        }
    }
    for (int i = 0; i < count; i++) {
        struct TmLayer* ly = &layers[i];
        int t = 3 + i;
        lua_getfield(L, t, "tiles");
        if (lua_type(L, -1) == LUA_TSTRING) ly->tilesStr = lua_tolstring(L, -1, &ly->tilesLen);
        else ly->tilesAddr = (uint32_t) luaL_checkinteger(L, -1);
        lua_pop(L, 1);
        lua_getfield(L, t, "map");
        if (lua_type(L, -1) == LUA_TSTRING) ly->mapStr = lua_tolstring(L, -1, &ly->mapLen);
        else ly->mapAddr = (uint32_t) luaL_checkinteger(L, -1);
        lua_pop(L, 1);
        lua_getfield(L, t, "palette");
        if (lua_isnil(L, -1)) { lua_pop(L, 1); lua_getfield(L, 1, "palette"); }
        if (lua_type(L, -1) == LUA_TSTRING) ly->palStr = lua_tolstring(L, -1, &ly->palLen);
        else ly->palAddr = (uint32_t) luaL_checkinteger(L, -1);
        lua_pop(L, 1);
        lua_getfield(L, t, "stride");
        ly->stride = (int32_t) (lua_isnil(L, -1) ? stride0 : luaL_checkinteger(L, -1));
        lua_pop(L, 1);
        lua_getfield(L, t, "x");
        ly->x = (int32_t) (lua_isnil(L, -1) ? 0 : luaL_checkinteger(L, -1));
        lua_pop(L, 1);
        lua_getfield(L, t, "y");
        ly->y = (int32_t) (lua_isnil(L, -1) ? 0 : luaL_checkinteger(L, -1));
        lua_pop(L, 1);
        lua_getfield(L, t, "opaque");
        ly->opaque = lua_isnil(L, -1) ? (i == 0 && opaque0) : lua_toboolean(L, -1);
        lua_pop(L, 1);
        lua_getfield(L, t, "bpp");
        ly->bpp = (int32_t) (lua_isnil(L, -1) ? bpp0 : luaL_checkinteger(L, -1));
        lua_pop(L, 1);
        if (ly->bpp != 4 && ly->bpp != 8) {
            return luaL_error(L, "gfx.tilemap: layer %d bpp must be 4 or 8", i + 1);
        }
        if (ly->stride < 1 || ly->stride > TILEMAP_MAX_STRIDE) {
            return luaL_error(L, "gfx.tilemap: layer %d stride must be 1 to %d", i + 1, TILEMAP_MAX_STRIDE);
        }
        if (ly->x < -TILEMAP_LAYERS_MAX_CELL || ly->x > TILEMAP_LAYERS_MAX_CELL ||
            ly->y < -TILEMAP_LAYERS_MAX_CELL || ly->y > TILEMAP_LAYERS_MAX_CELL) {
            return luaL_error(L, "gfx.tilemap: layer %d x/y must be within %d cells", i + 1, TILEMAP_LAYERS_MAX_CELL);
        }
        long rows = (long) y0 + ly->y + (long) (height / 8);
        if (rows < 0) rows = 0;
        if ((size_t) rows * (size_t) ly->stride * 2 > TILEMAP_LAYERS_MAX_MAP_BYTES) {
            return luaL_error(L, "gfx.tilemap: layer %d map is larger than %d bytes", i + 1, TILEMAP_LAYERS_MAX_MAP_BYTES);
        }
    }
    /* Strings hold their own pointers now (the layer tables stay on the stack); palettes are read below. */

    int cellsH = (int) (height / 8);
    struct {
        int32_t x, y, width, height, scale, count;
    } descriptor = {(int32_t) x0, (int32_t) y0, (int32_t) width, (int32_t) height, (int32_t) scale, count};
    uint32_t key = fnv1a(&descriptor, sizeof(descriptor)) ^ 0x6a7e2u;
    bool core = gbaduo_bus_platform() != GBADUO_BUS_NONE;
    for (int i = 0; i < count; i++) {
        struct TmLayer* ly = &layers[i];
        int32_t meta[5] = {ly->stride, ly->x, ly->y, ly->opaque, ly->bpp};
        key = hash_bytes(key, meta, sizeof(meta));
        long mapRowsL = (long) y0 + ly->y + cellsH;
        size_t mapRows = mapRowsL > 0 ? (size_t) mapRowsL : 0;
        size_t mapBytes = mapRows * (size_t) ly->stride * 2;
        /* hashing is C work the instruction count can't see: pay for it first */
        charge(L, (ly->tilesStr ? ly->tilesLen : 0) / 4 + (ly->mapStr ? ly->mapLen : mapBytes) / 4 +
                  (ly->palStr ? ly->palLen : 0) / 4);
        /* Tiles and palette by address (or their bytes when strings): animated tiles in VRAM don't redraw the map. */
        if (ly->tilesStr) key = hash_bytes(key, ly->tilesStr, ly->tilesLen);
        else key = hash_bytes(key, &ly->tilesAddr, 4);
        if (ly->mapStr) key = hash_bytes(key, ly->mapStr, ly->mapLen);
        else if (ly->mapAddr < 0x08000000u) { if (core) key = hash_bus(key, ly->mapAddr, mapBytes); }
        else key = hash_bytes(key, &ly->mapAddr, 4);
        if (ly->palStr) key = hash_bytes(key, ly->palStr, ly->palLen);
        else key = hash_bytes(key, &ly->palAddr, 4);
    }

    pthread_mutex_lock(&g_imageLock);
    bool cached = image_cache_find(key) != NULL;
    pthread_mutex_unlock(&g_imageLock);
    if (cached) {
        push_image_key(L, key);
        return 1;
    }
    bool allStrings = true;
    for (int i = 0; i < count; i++) {
        if (!layers[i].tilesStr || !layers[i].mapStr || !layers[i].palStr) allStrings = false;
    }
    if (!core && !allStrings) {
        return luaL_error(L, "gfx.tilemap: no ROM loaded");
    }
    charge(L, (size_t) w * h * (size_t) count + (size_t) width * height / 16);

    /* Copy every source once: the drawing below samples scale x scale pixels per picture pixel. */
    bool oom = false;
    for (int i = 0; i < count && !oom; i++) {
        struct TmLayer* ly = &layers[i];
        ly->tileSize = ly->tilesStr ? ly->tilesLen : (size_t) 1024 * (ly->bpp == 8 ? 64 : 32);
        ly->tiles = malloc(ly->tileSize ? ly->tileSize : 1);
        long needRows = (long) y0 + ly->y + cellsH;
        size_t need = (needRows > 0 ? (size_t) needRows : 0) * (size_t) ly->stride * 2;
        ly->mapSize = ly->mapStr && ly->mapLen > need ? ly->mapLen : need;
        ly->map = calloc(ly->mapSize ? ly->mapSize : 1, 1);
        if (!ly->tiles || !ly->map) { oom = true; break; }
        if (ly->tilesStr) memcpy(ly->tiles, ly->tilesStr, ly->tilesLen);
        else for (size_t k = 0; k < ly->tileSize; k++) ly->tiles[k] = gbaduo_bus_read8(ly->tilesAddr + (uint32_t) k);
        if (ly->mapStr) memcpy(ly->map, ly->mapStr, ly->mapLen);
        else for (size_t k = 0; k < need; k++) ly->map[k] = gbaduo_bus_read8(ly->mapAddr + (uint32_t) k);
        for (int bank = 0; bank < 16; bank++) {
            for (int c = 0; c < 16; c++) {
                size_t at = (size_t) (bank * 32 + c * 2);
                if (ly->palStr) {
                    ly->pal[bank][c] = at + 1 < ly->palLen
                        ? (uint16_t) ((uint8_t) ly->palStr[at] | ((uint8_t) ly->palStr[at + 1] << 8)) : 0;
                } else {
                    ly->pal[bank][c] = gbaduo_bus_read16(ly->palAddr + (uint32_t) at);
                }
            }
        }
    }
    uint32_t* pixels = oom ? NULL : malloc((size_t) w * h * sizeof(uint32_t));
    if (!pixels) {
        for (int i = 0; i < count; i++) { free(layers[i].tiles); free(layers[i].map); }
        return luaL_error(L, "gfx.tilemap: out of memory");
    }

    /* Each picture pixel averages up to 2 x 2 samples spread over its scale x scale block: smooth enough for a map,
       and a 1632 x 896 area costs ~0.4M samples instead of 1.5M per layer. */
    int sc = (int) scale;
    int per = sc < 2 ? sc : 2;
    for (int oy = 0; oy < h; oy++) {
        if ((oy & 15) == 0 && past_deadline()) {   /* the up-front charge is an estimate: the clock is the real limit */
            for (int i = 0; i < count; i++) { free(layers[i].tiles); free(layers[i].map); }
            free(pixels);
            return luaL_error(L, "script exceeded its per-tick time limit");
        }
        for (int ox = 0; ox < w; ox++) {
            uint32_t r = 0, g = 0, b = 0, n = 0, samples = 0;
            for (int sy = 0; sy < per; sy++) {
                int py = oy * sc + (sy * 2 + 1) * sc / (per * 2);
                if (py >= height) break;
                for (int sx = 0; sx < per; sx++) {
                    int px = ox * sc + (sx * 2 + 1) * sc / (per * 2);
                    if (px >= width) break;
                    samples++;
                    for (int i = count - 1; i >= 0; i--) {   /* top layer first */
                        const struct TmLayer* ly = &layers[i];
                        int cx = (int) x0 + ly->x + px / 8, cy = (int) y0 + ly->y + py / 8;
                        if (cx < 0 || cy < 0 || cx >= ly->stride) continue;
                        size_t cell = ((size_t) cy * (size_t) ly->stride + (size_t) cx) * 2;
                        if (cell + 1 >= ly->mapSize) continue;
                        uint16_t e = (uint16_t) (ly->map[cell] | ly->map[cell + 1] << 8);
                        int tx = (e >> 10) & 1 ? 7 - (px & 7) : (px & 7);
                        int ty = (e >> 11) & 1 ? 7 - (py & 7) : (py & 7);
                        int index;
                        uint16_t c;
                        if (ly->bpp == 8) {   /* 256 colours: one byte a pixel, no palette bank */
                            size_t at = (size_t) (e & 0x3FF) * 64 + (size_t) ty * 8 + (size_t) tx;
                            index = at < ly->tileSize ? ly->tiles[at] : 0;
                            if (index == 0 && !ly->opaque) continue;
                            c = ly->pal[index >> 4][index & 0xF];
                        } else {
                            size_t at = (size_t) (e & 0x3FF) * 32 + (size_t) ty * 4 + (size_t) (tx >> 1);
                            index = at < ly->tileSize ? (ly->tiles[at] >> ((tx & 1) * 4)) & 0xF : 0;
                            if (index == 0 && !ly->opaque) continue;
                            c = ly->pal[(e >> 12) & 0xF][index];
                        }
                        r += (c & 0x1F); g += (c >> 5) & 0x1F; b += (c >> 10) & 0x1F; n++;
                        break;
                    }
                }
            }
            uint32_t out = 0;
            if (n * 2 >= samples && n > 0) {   /* mostly drawn: the average colour; else clear */
                uint32_t rr = (r << 3) / n, gg = (g << 3) / n, bb = (b << 3) / n;   /* as gba_argb: 5 bits << 3 */
                out = 0xFF000000u | rr << 16 | gg << 8 | bb;
            }
            pixels[(size_t) oy * w + ox] = out;
        }
    }
    for (int i = 0; i < count; i++) { free(layers[i].tiles); free(layers[i].map); }
    pthread_mutex_lock(&g_imageLock);
    image_cache_store(key, w, h, pixels);
    pthread_mutex_unlock(&g_imageLock);
    push_image_key(L, key);
    return 1;
}

static int l_gfx_tilemap(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    if (lua_getfield(L, 1, "layers") == LUA_TTABLE) {
        lua_pop(L, 1);
        return tilemap_layers(L);
    }
    lua_pop(L, 1);
    size_t tilesLen = 0, paletteLen = 0, mapLen = 0;
    uint32_t tilesAddr = 0, paletteAddr = 0, mapAddr = 0;
    lua_getfield(L, 1, "tiles");
    const char* tilesStr = tilemap_bytes_arg(L, &tilesLen, &tilesAddr);
    lua_getfield(L, 1, "palette");
    const char* paletteStr = tilemap_bytes_arg(L, &paletteLen, &paletteAddr);
    lua_getfield(L, 1, "map");
    const char* mapStr = tilemap_bytes_arg(L, &mapLen, &mapAddr);
    lua_getfield(L, 1, "stride");
    lua_Integer stride = lua_isnil(L, -1) ? 32 : luaL_checkinteger(L, -1);
    lua_getfield(L, 1, "x");
    lua_Integer x0 = lua_isnil(L, -1) ? 0 : luaL_checkinteger(L, -1);
    lua_getfield(L, 1, "y");
    lua_Integer y0 = lua_isnil(L, -1) ? 0 : luaL_checkinteger(L, -1);
    lua_getfield(L, 1, "width");
    lua_Integer width = luaL_checkinteger(L, -1);
    lua_getfield(L, 1, "height");
    lua_Integer height = luaL_checkinteger(L, -1);
    lua_getfield(L, 1, "opaque");
    bool opaque = lua_toboolean(L, -1);
    lua_getfield(L, 1, "lz77");
    bool useLz77 = lua_toboolean(L, -1);
    lua_pop(L, 7); /* keep tiles, palette and map on the stack: the string pointers stay valid */

    if (useLz77 && (tilesStr || mapStr)) {
        return luaL_error(L, "gfx.tilemap: lz77 needs tiles and map addresses, not strings");
    }
    if (width <= 0 || height <= 0 || width % 8 != 0 || height % 8 != 0) {
        return luaL_error(L, "gfx.tilemap: width/height must be positive multiples of 8");
    }
    if (width > IMAGE_MAX_DIMENSION || height > IMAGE_MAX_DIMENSION) {
        return luaL_error(L, "gfx.tilemap: width/height must be at most %d", IMAGE_MAX_DIMENSION);
    }
    if (stride < 1 || stride > TILEMAP_MAX_STRIDE) {
        return luaL_error(L, "gfx.tilemap: stride must be 1 to %d", TILEMAP_MAX_STRIDE);
    }
    if (x0 < 0 || y0 < 0 || x0 + width / 8 > stride || y0 > 4096) {
        return luaL_error(L, "gfx.tilemap: x/y outside the map");
    }

    struct {
        uint32_t tilesAddr, paletteAddr, mapAddr;
        int32_t stride, x, y, width, height;
        int32_t opaque, lz77;
    } descriptor = {tilesAddr, paletteAddr, mapAddr, (int32_t) stride, (int32_t) x0, (int32_t) y0,
                    (int32_t) width, (int32_t) height, opaque ? 1 : 0, useLz77 ? 1 : 0};
    /* Distinct from gfx.decode keys: different descriptor size and a salt. */
    uint32_t key = fnv1a(&descriptor, sizeof(descriptor)) ^ 0x7417u;
    charge(L, (tilesLen + paletteLen + mapLen) / 4);   /* hashing the strings */
    if (tilesStr) {
        key = (key ^ fnv1a(tilesStr, tilesLen)) * 16777619u ^ 0x7115u;
    }
    if (paletteStr) {
        key = (key ^ fnv1a(paletteStr, paletteLen)) * 16777619u ^ 0x9a1eu;
    }
    if (mapStr) {
        key = (key ^ fnv1a(mapStr, mapLen)) * 16777619u ^ 0x3a9du;
    }

    pthread_mutex_lock(&g_imageLock);
    bool cached = image_cache_find(key) != NULL;
    pthread_mutex_unlock(&g_imageLock);
    if (cached) {
        push_image_key(L, key);
        return 1;
    }
    if (gbaduo_bus_platform() == GBADUO_BUS_NONE && !(tilesStr && paletteStr && mapStr)) {
        return luaL_error(L, "gfx.tilemap: no ROM loaded");
    }
    charge(L, (size_t) width * height + (useLz77 ? lz77_claimed_size(tilesAddr) + lz77_claimed_size(mapAddr) : 0));

    /* Compressed: unpack both once; a tile or cell past the end reads as 0. */
    uint8_t* tileData = NULL;
    uint8_t* mapData = NULL;
    size_t tileSize = 0, mapSize = 0;
    if (useLz77) {
        tileData = lz77_decompress(tilesAddr, &tileSize);
        mapData = lz77_decompress(mapAddr, &mapSize);
        if (!tileData || !mapData) {
            free(tileData);
            free(mapData);
            return luaL_error(L, "gfx.tilemap: no valid LZ77 data at tiles or map");
        }
        if ((size_t) ((y0 + height / 8) * stride) * 2 > mapSize) {
            free(tileData);
            free(mapData);
            return luaL_error(L, "gfx.tilemap: x/y outside the map");
        }
    }
    /* Strings: copied so the drawing below reads them like unpacked data; cells past the end read as 0. */
    if (tilesStr) {
        tileSize = tilesLen;
        tileData = malloc(tilesLen ? tilesLen : 1);
        if (tileData) memcpy(tileData, tilesStr, tilesLen);
    }
    if (mapStr) {
        size_t need = (size_t) ((y0 + height / 8) * stride) * 2;
        mapSize = mapLen > need ? mapLen : need;
        mapData = calloc(mapSize, 1);
        if (mapData) memcpy(mapData, mapStr, mapLen);
    }
    if ((tilesStr && !tileData) || (mapStr && !mapData)) {
        free(tileData);
        free(mapData);
        return luaL_error(L, "gfx.tilemap: out of memory");
    }

    uint16_t palettes[16][16];
    for (int bank = 0; bank < 16; bank++) {
        for (int i = 0; i < 16; i++) {
            size_t at = (size_t) (bank * 32 + i * 2);
            if (paletteStr) {
                palettes[bank][i] = at + 1 < paletteLen
                    ? (uint16_t) ((uint8_t) paletteStr[at] | ((uint8_t) paletteStr[at + 1] << 8)) : 0;
            } else {
                palettes[bank][i] = gbaduo_bus_read16(paletteAddr + (uint32_t) at);
            }
        }
    }

    int w = (int) width, h = (int) height;
    uint32_t* pixels = malloc((size_t) w * h * sizeof(uint32_t));
    if (!pixels) {
        free(tileData);
        free(mapData);
        return luaL_error(L, "gfx.tilemap: out of memory");
    }
    for (int ty = 0; ty < h / 8; ty++) {
        for (int tx = 0; tx < w / 8; tx++) {
            uint32_t cell = (uint32_t) ((y0 + ty) * stride + x0 + tx);
            uint16_t entry = mapData ? (uint16_t) (mapData[cell * 2] | mapData[cell * 2 + 1] << 8)
                                     : (uint16_t) gbaduo_bus_read16(mapAddr + cell * 2);
            uint32_t tile = entry & 0x3FF;
            bool hflip = (entry >> 10) & 1;
            bool vflip = (entry >> 11) & 1;
            const uint16_t* palette = palettes[(entry >> 12) & 0xF];
            for (int row = 0; row < 8; row++) {
                int sy = vflip ? 7 - row : row;
                uint32_t at = tile * 32 + (uint32_t) sy * 4;
                uint32_t rowBits;
                if (tileData) {
                    rowBits = at + 4 <= tileSize ? (uint32_t) (tileData[at] | tileData[at + 1] << 8 | tileData[at + 2] << 16 |
                                                               (uint32_t) tileData[at + 3] << 24)
                                                 : 0;
                } else {
                    rowBits = gbaduo_bus_read32(tilesAddr + at);
                }
                for (int col = 0; col < 8; col++) {
                    int sx = hflip ? 7 - col : col;
                    int index = (int) ((rowBits >> (sx * 4)) & 0xF);
                    pixels[(size_t) (ty * 8 + row) * w + tx * 8 + col] = gba_argb(palette[index], index == 0 && !opaque);
                }
            }
        }
    }

    free(tileData);
    free(mapData);
    pthread_mutex_lock(&g_imageLock);
    image_cache_store(key, w, h, pixels);
    pthread_mutex_unlock(&g_imageLock);
    push_image_key(L, key);
    return 1;
}

static bool read_world(lua_State* L, struct WideWorld* out);

/* A whole area map is taller than a sprite sheet: gfx.layers pictures can be larger than the other gfx ones. */
#define LAYERS_MAX_DIMENSION 512

/*
 * gfx.layers{ x, y, width, height, scale, palette, layers = {...} } -> "gfx:..." key.
 *
 * A picture of a game's live map, the same description wide() returns (see game-script.md), either a
 * single grid (the Gen 3 Pokemon overworld) or `layers`: the
 * layers' grids are read from emulated memory now, so the picture follows the game. It shows
 * [width] x [height] px (at most 512 each), each the world pixel at the centre of a [scale] x [scale] block (scale 1..8,
 * default 1), the first block's top-left at world ([x], [y]). Outside the grids it is transparent.
 * The key depends on the pixels, so an unchanged map gives the same key.
 */
static int l_gfx_layers(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_settop(L, 1);
    lua_getfield(L, 1, "width");
    lua_Integer width = luaL_checkinteger(L, -1);
    lua_getfield(L, 1, "height");
    lua_Integer height = luaL_checkinteger(L, -1);
    lua_getfield(L, 1, "scale");
    lua_Integer scale = lua_isnil(L, -1) ? 1 : luaL_checkinteger(L, -1);
    lua_pop(L, 3);
    if (width <= 0 || height <= 0 || width > LAYERS_MAX_DIMENSION || height > LAYERS_MAX_DIMENSION) {
        return luaL_error(L, "gfx.layers: width/height must be 1 to %d", LAYERS_MAX_DIMENSION);
    }
    if (scale < 1 || scale > 8) {
        return luaL_error(L, "gfx.layers: scale must be 1 to 8");
    }
    if (gbaduo_bus_platform() == GBADUO_BUS_NONE) {
        return luaL_error(L, "gfx.layers: no game loaded");
    }
    struct WideWorld world;
    lua_pushvalue(L, 1);
    bool ok = read_world(L, &world);
    lua_pop(L, 1);
    if (!ok) {
        return luaL_error(L, "gfx.layers: %s", g_script.lastError);
    }
    if (!wide_world_valid(&world)) {
        return luaL_error(L, "gfx.layers: the layers' grid sizes are out of range");
    }
    charge(L, (size_t) width * (size_t) height * 4u);
    int w = (int) width, h = (int) height;
    uint32_t* pixels = malloc((size_t) w * h * sizeof(uint32_t));
    if (!pixels) {
        return luaL_error(L, "gfx.layers: out of memory");
    }
    wide_render(&world, pixels, w, h, (int) scale);
    uint32_t key = fnv1a(pixels, (size_t) w * h * sizeof(uint32_t)) ^ ((uint32_t) w << 16 | (uint32_t) h) ^ 0x1a7e55u;
    pthread_mutex_lock(&g_imageLock);
    if (image_cache_find(key)) {
        pthread_mutex_unlock(&g_imageLock);
        free(pixels);
    } else {
        image_cache_store(key, w, h, pixels);
        pthread_mutex_unlock(&g_imageLock);
    }
    push_image_key(L, key);
    return 1;
}

#define SPRITE_MAX_PARTS 32

/*
 * gfx.sprite{ tiles, palette, width, height, parts = { {x, y, w, h, tile, bank, hflip, vflip}, ... } }
 *
 * Composes a picture the way the GBA draws a multi-part sprite (OAM objects, 1D tile
 * mapping): each part is a [w] x [h] px object (8, 16, 32 or 64) placed at ([x], [y])
 * in the picture, whose 8x8 tiles start at tile number [tile] counted from [tiles] and
 * run row by row, coloured with palette bank [bank] (32 bytes each from [palette]).
 * As on the GBA, an earlier part is drawn over a later one. Colour 0 is transparent.
 * [tiles] and [palette] may also be Lua strings of those bytes (art a pack unpacks or gathers itself); a tile past
 * the end of a tiles string reads as colour 0, a bank past the end of a palette string is an error.
 */
static int l_gfx_sprite(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_getfield(L, 1, "tiles");
    const char* tilesStr = NULL;
    size_t tilesLen = 0;
    uint32_t tilesAddr = 0;
    if (lua_type(L, -1) == LUA_TSTRING) {
        tilesStr = lua_tolstring(L, -1, &tilesLen);
    } else {
        tilesAddr = (uint32_t) luaL_checkinteger(L, -1);
    }
    lua_getfield(L, 1, "palette");
    const char* paletteStr = NULL;
    size_t paletteLen = 0;
    uint32_t paletteAddr = 0;
    if (lua_type(L, -1) == LUA_TSTRING) {
        paletteStr = lua_tolstring(L, -1, &paletteLen);
    } else {
        paletteAddr = (uint32_t) luaL_checkinteger(L, -1);
    }
    lua_getfield(L, 1, "width");
    lua_Integer width = luaL_checkinteger(L, -1);
    lua_getfield(L, 1, "height");
    lua_Integer height = luaL_checkinteger(L, -1);
    lua_pop(L, 2); /* keep tiles and palette on the stack: the string pointers stay valid */
    if (width <= 0 || height <= 0 || width > IMAGE_MAX_DIMENSION || height > IMAGE_MAX_DIMENSION) {
        return luaL_error(L, "gfx.sprite: width/height must be 1 to %d", IMAGE_MAX_DIMENSION);
    }

    struct Part {
        int32_t x, y, w, h, tile, bank, hflip, vflip;
    } parts[SPRITE_MAX_PARTS];
    int count = 0;
    if (lua_getfield(L, 1, "parts") != LUA_TTABLE) {
        return luaL_error(L, "gfx.sprite: parts must be a list");
    }
    lua_Integer n = (lua_Integer) lua_rawlen(L, -1);
    if (n < 1 || n > SPRITE_MAX_PARTS) {
        return luaL_error(L, "gfx.sprite: 1 to %d parts", SPRITE_MAX_PARTS);
    }
    for (lua_Integer i = 1; i <= n; i++) {
        if (lua_rawgeti(L, -1, i) != LUA_TTABLE) {
            return luaL_error(L, "gfx.sprite: part %d must be a table", (int) i);
        }
        struct Part* p = &parts[count++];
        const char* intFields[] = {"x", "y", "w", "h", "tile", "bank"};
        int32_t* targets[] = {&p->x, &p->y, &p->w, &p->h, &p->tile, &p->bank};
        for (int f = 0; f < 6; f++) {
            lua_getfield(L, -1, intFields[f]);
            *targets[f] = (f < 2 && lua_isnil(L, -1)) ? 0 : (int32_t) luaL_checkinteger(L, -1);
            lua_pop(L, 1);
        }
        lua_getfield(L, -1, "hflip");
        p->hflip = lua_toboolean(L, -1);
        lua_getfield(L, -2, "vflip");
        p->vflip = lua_toboolean(L, -1);
        lua_pop(L, 3);
        bool sizeOk = (p->w == 8 || p->w == 16 || p->w == 32 || p->w == 64) && (p->h == 8 || p->h == 16 || p->h == 32 || p->h == 64);
        if (!sizeOk || p->tile < 0 || p->tile > 0xFFFF || p->bank < 0 || p->bank > 15 ||
            p->x < -64 || p->x > IMAGE_MAX_DIMENSION || p->y < -64 || p->y > IMAGE_MAX_DIMENSION) {
            return luaL_error(L, "gfx.sprite: part %d is invalid (w/h 8-64, tile 0-65535, bank 0-15)", (int) i);
        }
        if (paletteStr && (size_t) (p->bank + 1) * 32 > paletteLen) {
            return luaL_error(L, "gfx.sprite: part %d uses bank %d, the palette string has %d bytes", (int) i, (int) p->bank,
                              (int) paletteLen);
        }
    }
    lua_pop(L, 1);

    struct {
        uint32_t tilesAddr, paletteAddr;
        int32_t width, height, count;
        struct Part parts[SPRITE_MAX_PARTS];
    } descriptor;
    memset(&descriptor, 0, sizeof(descriptor));
    descriptor.tilesAddr = tilesAddr;
    descriptor.paletteAddr = paletteAddr;
    descriptor.width = (int32_t) width;
    descriptor.height = (int32_t) height;
    descriptor.count = count;
    memcpy(descriptor.parts, parts, sizeof(struct Part) * (size_t) count);
    uint32_t key = fnv1a(&descriptor, sizeof(descriptor)) ^ 0x5b17u;
    charge(L, (tilesLen + paletteLen) / 4);   /* hashing the strings */
    if (tilesStr) {
        key = (key ^ fnv1a(tilesStr, tilesLen)) * 16777619u ^ 0x7115u;
    }
    if (paletteStr) {
        key = (key ^ fnv1a(paletteStr, paletteLen)) * 16777619u ^ 0x9a1eu;
    }

    pthread_mutex_lock(&g_imageLock);
    bool cached = image_cache_find(key) != NULL;
    pthread_mutex_unlock(&g_imageLock);
    if (cached) {
        push_image_key(L, key);
        return 1;
    }
    if (gbaduo_bus_platform() == GBADUO_BUS_NONE && !(tilesStr && paletteStr)) {
        return luaL_error(L, "gfx.sprite: no ROM loaded");
    }
    size_t work = (size_t) width * height;
    for (int pi = 0; pi < count; pi++) work += (size_t) parts[pi].w * parts[pi].h;
    charge(L, work);

    int w = (int) width, h = (int) height;
    uint32_t* pixels = calloc((size_t) w * h, sizeof(uint32_t));
    if (!pixels) {
        return luaL_error(L, "gfx.sprite: out of memory");
    }
    for (int pi = 0; pi < count; pi++) {
        const struct Part* p = &parts[pi];
        uint16_t palette[16];
        for (int i = 0; i < 16; i++) {
            size_t at = (size_t) p->bank * 32 + (size_t) i * 2;
            palette[i] = paletteStr ? (uint16_t) ((uint8_t) paletteStr[at] | ((uint8_t) paletteStr[at + 1] << 8))
                                    : gbaduo_bus_read16(paletteAddr + (uint32_t) at);
        }
        int tilesWide = p->w / 8;
        for (int py = 0; py < p->h; py++) {
            for (int px = 0; px < p->w; px++) {
                int dx = p->x + (p->hflip ? p->w - 1 - px : px);
                int dy = p->y + (p->vflip ? p->h - 1 - py : py);
                if (dx < 0 || dy < 0 || dx >= w || dy >= h) continue;
                uint32_t* out = &pixels[(size_t) dy * w + dx];
                if (*out >> 24) continue; /* an earlier part is already here */
                uint32_t tile = (uint32_t) p->tile + (uint32_t) ((py / 8) * tilesWide + px / 8);
                size_t at = (size_t) tile * 32 + (size_t) ((py % 8) * 4 + (px % 8) / 2);
                uint8_t byte = tilesStr ? (at < tilesLen ? (uint8_t) tilesStr[at] : 0)
                                        : gbaduo_bus_read8(tilesAddr + (uint32_t) at);
                int index = (px & 1) ? byte >> 4 : byte & 0xF;
                if (index) *out = gba_argb(palette[index], false);
            }
        }
    }

    pthread_mutex_lock(&g_imageLock);
    image_cache_store(key, w, h, pixels);
    pthread_mutex_unlock(&g_imageLock);
    push_image_key(L, key);
    return 1;
}

/* For tests: a copy of the decoded image for [key] ("gfx:..."), or NULL. Caller frees. */
uint32_t* gbaduo_script_image(const char* key, int* width, int* height) {
    activate(SCRIPT_COMPANION);
    if (strncmp(key, "gfx:", 4) != 0) return NULL;
    uint32_t wanted = (uint32_t) strtoul(key + 4, NULL, 16);
    pthread_mutex_lock(&g_imageLock);
    struct CachedImage* image = image_cache_find(wanted);
    uint32_t* copy = NULL;
    if (image) {
        size_t n = (size_t) image->width * image->height;
        copy = malloc(n * sizeof(uint32_t));
        if (copy) {
            memcpy(copy, image->pixels, n * sizeof(uint32_t));
            *width = image->width;
            *height = image->height;
        }
    }
    pthread_mutex_unlock(&g_imageLock);
    return copy;
}

/* ------------------------------------------------------------------------ */
/* pack.require(name) — loads <packDir>/<name>.lua once, caches the result  */
/* ------------------------------------------------------------------------ */

#define PACK_CACHE_REGISTRY_KEY "gbaduo.pack.cache"

static int l_pack_require(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    /* Module names are plain names (letters, digits, '_', '-', '.'): no path separators,
     * no "..", so a pack can only load .lua files from its own folder. */
    if (name[0] == '\0' || strstr(name, "..") != NULL) {
        return luaL_error(L, "pack.require: invalid module name '%s'", name);
    }
    for (const char* c = name; *c; c++) {
        bool ok = (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') ||
                  *c == '_' || *c == '-' || *c == '.';
        if (!ok) {
            return luaL_error(L, "pack.require: invalid module name '%s'", name);
        }
    }

    lua_getfield(L, LUA_REGISTRYINDEX, PACK_CACHE_REGISTRY_KEY);
    lua_getfield(L, -1, name);
    if (!lua_isnil(L, -1)) {
        return 1; /* cached result already on top of the stack */
    }
    lua_pop(L, 1); /* pop nil */

    char path[1280];
    snprintf(path, sizeof(path), "%s/%s.lua", g_script.packDir, name);
    FILE* f = fopen(path, "rb");
    if (!f) {
        return luaL_error(L, "pack.require: no such module '%s'", name);
    }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    char* source = size >= 0 ? malloc((size_t) size + 1) : NULL;
    if (!source) {
        fclose(f);
        return luaL_error(L, "pack.require: could not read module '%s'", name);
    }
    size_t read = fread(source, 1, (size_t) size, f);
    fclose(f);

    if (luaL_loadbuffer(L, source, read, name) != LUA_OK) {
        free(source);
        return lua_error(L);
    }
    free(source);

    if (lua_pcall(L, 0, 1, 0) != LUA_OK) {
        return lua_error(L);
    }

    lua_pushvalue(L, -1);
    lua_setfield(L, -3, name); /* cache[name] = result */
    return 1;
}

/* ------------------------------------------------------------------------ */
/* Lua value -> JSON serialization (for update()'s return value)            */
/* ------------------------------------------------------------------------ */

struct JsonBuf {
    char* data;
    size_t len;
    size_t cap;
    bool failed;
};

static bool json_reserve(struct JsonBuf* b, size_t extra) {
    if (b->failed) return false;
    if (b->len + extra + 1 <= b->cap) return true;
    size_t newCap = b->cap == 0 ? 256 : b->cap;
    while (b->len + extra + 1 > newCap) newCap *= 2;
    char* data = realloc(b->data, newCap);
    if (!data) {
        b->failed = true;
        return false;
    }
    b->data = data;
    b->cap = newCap;
    return true;
}

static void json_append(struct JsonBuf* b, const char* s, size_t n) {
    if (!json_reserve(b, n)) return;
    memcpy(b->data + b->len, s, n);
    b->len += n;
    b->data[b->len] = '\0';
}

static void json_append_str(struct JsonBuf* b, const char* s) {
    json_append(b, s, strlen(s));
}

/**
 * Length of the valid UTF-8 sequence starting at s[i] (1-4), or 0 if invalid
 * (bad lead/continuation byte, overlong form, surrogate, or above U+10FFFF).
 * *codepoint receives the decoded value.
 */
static size_t utf8_sequence(const unsigned char* s, size_t n, size_t i, uint32_t* codepoint) {
    unsigned char c = s[i];
    size_t len;
    uint32_t cp;
    if (c < 0x80) {
        *codepoint = c;
        return 1;
    } else if ((c & 0xE0) == 0xC0) {
        len = 2;
        cp = c & 0x1F;
    } else if ((c & 0xF0) == 0xE0) {
        len = 3;
        cp = c & 0x0F;
    } else if ((c & 0xF8) == 0xF0) {
        len = 4;
        cp = c & 0x07;
    } else {
        return 0;
    }
    if (i + len > n) return 0;
    for (size_t k = 1; k < len; k++) {
        if ((s[i + k] & 0xC0) != 0x80) return 0;
        cp = (cp << 6) | (s[i + k] & 0x3F);
    }
    static const uint32_t minimum[5] = {0, 0, 0x80, 0x800, 0x10000};
    if (cp < minimum[len] || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return 0;
    *codepoint = cp;
    return len;
}

/**
 * Appends [s] as a JSON string. The result is handed to JNI's NewStringUTF, which
 * aborts on anything but (modified) UTF-8: invalid bytes (e.g. raw game memory a
 * pack returned as a string) become U+FFFD, and 4-byte sequences are written as
 * escaped surrogate pairs.
 */
static void json_append_escaped(struct JsonBuf* b, const char* str, size_t n) {
    const unsigned char* s = (const unsigned char*) str;
    json_append(b, "\"", 1);
    for (size_t i = 0; i < n;) {
        unsigned char c = s[i];
        if (c == '"' || c == '\\') {
            char esc[2] = {'\\', (char) c};
            json_append(b, esc, 2);
            i++;
        } else if (c == '\n') {
            json_append_str(b, "\\n");
            i++;
        } else if (c < 0x20) {
            char buf[8];
            snprintf(buf, sizeof(buf), "\\u%04x", c);
            json_append_str(b, buf);
            i++;
        } else if (c < 0x80) {
            json_append(b, (const char*) &s[i], 1);
            i++;
        } else {
            uint32_t cp = 0;
            size_t len = utf8_sequence(s, n, i, &cp);
            if (len == 0) {
                json_append_str(b, "\\ufffd");
                i++;
            } else if (len == 4) {
                char buf[16];
                uint32_t v = cp - 0x10000;
                snprintf(buf, sizeof(buf), "\\u%04x\\u%04x", 0xD800 + (v >> 10), 0xDC00 + (v & 0x3FF));
                json_append_str(b, buf);
                i += 4;
            } else {
                json_append(b, (const char*) &s[i], len);
                i += len;
            }
        }
    }
    json_append(b, "\"", 1);
}

static bool table_is_array(lua_State* L, int idx) {
    lua_Integer n = (lua_Integer) lua_rawlen(L, idx);
    if (n == 0) return false;
    lua_Integer count = 0;
    lua_pushnil(L);
    while (lua_next(L, idx) != 0) {
        count++;
        lua_pop(L, 1);
    }
    return count == n;
}

static void json_serialize(lua_State* L, int idx, struct JsonBuf* b, int depth) {
    idx = lua_absindex(L, idx);
    if (depth > JSON_MAX_DEPTH) {
        json_append_str(b, "null");
        return;
    }
    switch (lua_type(L, idx)) {
        case LUA_TNIL:
            json_append_str(b, "null");
            break;
        case LUA_TBOOLEAN:
            json_append_str(b, lua_toboolean(L, idx) ? "true" : "false");
            break;
        case LUA_TNUMBER: {
            char buf[64];
            if (lua_isinteger(L, idx)) {
                snprintf(buf, sizeof(buf), "%lld", (long long) lua_tointeger(L, idx));
            } else {
                double d = lua_tonumber(L, idx);
                if (isnan(d) || isinf(d)) {
                    snprintf(buf, sizeof(buf), "null");
                } else {
                    snprintf(buf, sizeof(buf), "%.17g", d);
                }
            }
            json_append_str(b, buf);
            break;
        }
        case LUA_TSTRING: {
            size_t len;
            const char* s = lua_tolstring(L, idx, &len);
            json_append_escaped(b, s, len);
            break;
        }
        case LUA_TTABLE: {
            if (table_is_array(L, idx)) {
                json_append(b, "[", 1);
                lua_Integer n = (lua_Integer) lua_rawlen(L, idx);
                for (lua_Integer i = 1; i <= n; i++) {
                    if (i > 1) json_append(b, ",", 1);
                    lua_geti(L, idx, i);
                    json_serialize(L, -1, b, depth + 1);
                    lua_pop(L, 1);
                }
                json_append(b, "]", 1);
            } else {
                json_append(b, "{", 1);
                bool first = true;
                lua_pushnil(L);
                while (lua_next(L, idx) != 0) {
                    if (lua_type(L, -2) == LUA_TSTRING) {
                        if (!first) json_append(b, ",", 1);
                        first = false;
                        size_t keyLen;
                        const char* key = lua_tolstring(L, -2, &keyLen);
                        json_append_escaped(b, key, keyLen);
                        json_append(b, ":", 1);
                        json_serialize(L, -1, b, depth + 1);
                    }
                    lua_pop(L, 1);
                }
                json_append(b, "}", 1);
            }
            break;
        }
        default:
            json_append_str(b, "null");
            break;
    }
}

/* ------------------------------------------------------------------------ */
/* Sandbox setup + JNI entry points                                        */
/* ------------------------------------------------------------------------ */

static void remove_global(lua_State* L, const char* name) {
    lua_pushnil(L);
    lua_setglobal(L, name);
}

/* [n] header bytes from [address] as printable ASCII, stopping at the first NUL, trailing spaces trimmed. */
static void push_header_text(lua_State* L, uint32_t address, int n) {
    char text[17];
    int len = 0;
    for (int i = 0; i < n && i < 16; i++) {
        uint8_t c = gbaduo_bus_read8(address + (uint32_t) i);
        if (c == 0) break;
        text[len++] = (c >= 0x20 && c < 0x7F) ? (char) c : '?';
    }
    while (len > 0 && text[len - 1] == ' ') len--;
    lua_pushlstring(L, text, (size_t) len);
}

/*
 * `game`: which ROM is running, so one pack can serve several regions, revisions and patched copies (pick an
 * address table by game.code / game.version, check game.crc32 in probe()). Read once, when the script loads:
 *   code     "BPRE" (GBA) / "CGB-BXTJ" (GB), what manifests match on; "" with no game
 *   title    the header's internal title ("POKEMON FIRE")
 *   version  the header's software version byte (GBA 0xBC, GB 0x14C): 0 = 1.0, 1 = 1.1 / Rev 1, ...
 *   crc32    the whole ROM's CRC32 (a patched ROM has its own)
 *   platform "gba", "gbc" or "gb"; "" with no game
 *   wideTileGrid true when wide() accepts direct 4bpp tile grids
 *   wideLayers   how many layers wide() may return (absent before this field: 3)
 *   variant  id of the manifest's `match.variants` entry the app picked for this ROM; nil when none fits
 */
/* The manifest variant the app picked for the running ROM ("" = none); see gbaduo_script_set_variant. */
static char g_variant[65];

void gbaduo_script_set_variant(const char* id) {
    size_t n = 0;
    if (id) {
        for (; id[n] && n < sizeof(g_variant) - 1; n++) {
            char c = id[n];
            bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
            if (!ok) { n = 0; break; } /* the manifest parser only lets [a-z0-9-] through; anything else: none */
        }
        memcpy(g_variant, id, n);
    }
    g_variant[n] = '\0';
}

static void register_game(lua_State* L) {
    char code[9];
    gbaduo_bus_game_code(code);
    int platform = gbaduo_bus_platform();

    lua_createtable(L, 0, 8);
    lua_pushboolean(L, 1);
    lua_setfield(L, -2, "wideTileGrid");
    lua_pushinteger(L, WIDE_MAX_LAYERS);
    lua_setfield(L, -2, "wideLayers");
    lua_pushstring(L, code);
    lua_setfield(L, -2, "code");
    if (platform == GBADUO_BUS_GBA) {
        push_header_text(L, 0x080000A0u, 12);
        lua_setfield(L, -2, "title");
        lua_pushinteger(L, gbaduo_bus_read8(0x080000BCu));
        lua_setfield(L, -2, "version");
        lua_pushstring(L, "gba");
    } else if (platform == GBADUO_BUS_GB) {
        bool cgb = (gbaduo_bus_read8(0x0143u) & 0x80u) != 0;
        push_header_text(L, 0x0134u, cgb ? 15 : 16);
        lua_setfield(L, -2, "title");
        lua_pushinteger(L, gbaduo_bus_read8(0x014Cu));
        lua_setfield(L, -2, "version");
        lua_pushstring(L, cgb ? "gbc" : "gb");
    } else {
        lua_pushliteral(L, "");
        lua_setfield(L, -2, "title");
        lua_pushinteger(L, 0);
        lua_setfield(L, -2, "version");
        lua_pushliteral(L, "");
    }
    lua_setfield(L, -2, "platform");
    lua_pushinteger(L, (lua_Integer) gbaduo_bus_crc32());
    lua_setfield(L, -2, "crc32");
    if (g_variant[0]) {
        lua_pushstring(L, g_variant);
        lua_setfield(L, -2, "variant");
    }
    lua_setglobal(L, "game");
}

static void register_api(lua_State* L) {
    register_game(L);

    static const luaL_Reg memFuncs[] = {
        {"u8", l_mem_u8}, {"s8", l_mem_s8},
        {"u16", l_mem_u16}, {"s16", l_mem_s16},
        {"u32", l_mem_u32}, {"s32", l_mem_s32},
        {"read", l_mem_read},
        {"write8", l_mem_write8}, {"write16", l_mem_write16},
        {"write32", l_mem_write32}, {"write", l_mem_write},
        {NULL, NULL},
    };
    luaL_newlib(L, memFuncs);
    lua_setglobal(L, "mem");

    if (g_active == &g_scripts[SCRIPT_COMPANION]) {
        static const luaL_Reg inputFuncs[] = {
            {"confirm", l_input_confirm}, {NULL, NULL},
        };
        luaL_newlib(L, inputFuncs);
        lua_setglobal(L, "input");
    }

    static const luaL_Reg gfxFuncs[] = {
        {"decode", l_gfx_decode},
        {"tilemap", l_gfx_tilemap},
        {"sprite", l_gfx_sprite},
        {"layers", l_gfx_layers},
        {NULL, NULL},
    };
    luaL_newlib(L, gfxFuncs);
    lua_setglobal(L, "gfx");

    static const luaL_Reg packFuncs[] = {
        {"require", l_pack_require},
        {NULL, NULL},
    };
    luaL_newlib(L, packFuncs);
    lua_setglobal(L, "pack");

    lua_pushcfunction(L, l_lz77);
    lua_setglobal(L, "lz77");

    lua_pushcfunction(L, l_log);
    lua_setglobal(L, "log");
}

static bool script_setup(lua_State** outL) {
    lua_State* L = lua_newstate(script_alloc, &g_script);
    if (!L) return false;

    luaL_requiref(L, LUA_GNAME, luaopen_base, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_TABLIBNAME, luaopen_table, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_STRLIBNAME, luaopen_string, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_MATHLIBNAME, luaopen_math, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_UTF8LIBNAME, luaopen_utf8, 1);
    lua_pop(L, 1);

    remove_global(L, "dofile");
    remove_global(L, "loadfile");
    remove_global(L, "load");
    remove_global(L, "collectgarbage");
    remove_global(L, "require");
    remove_global(L, "print");

    lua_getglobal(L, "string");
    lua_pushnil(L);
    lua_setfield(L, -2, "dump");
    lua_pop(L, 1);

    register_api(L);

    lua_newtable(L);
    lua_setfield(L, LUA_REGISTRYINDEX, PACK_CACHE_REGISTRY_KEY);

    lua_sethook(L, instruction_hook, LUA_MASKCOUNT, HOOK_INSTRUCTION_INTERVAL);

    *outL = L;
    return true;
}

static void free_images(void) {
    pthread_mutex_lock(&g_imageLock);
    for (int i = 0; i < IMAGE_CACHE_SIZE; i++) {
        if (g_script.images[i].used) {
            free(g_script.images[i].pixels);
        }
    }
    memset(g_script.images, 0, sizeof(g_script.images));
    g_script.nextImageSlot = 0;
    pthread_mutex_unlock(&g_imageLock);
}

/* ---- the sandbox without JNI (script.h) ---------------------------------- */

static void set_error(const char* message) {
    strncpy(g_script.lastError, message ? message : "unknown error", sizeof(g_script.lastError) - 1);
    g_script.lastError[sizeof(g_script.lastError) - 1] = '\0';
}

const char* gbaduo_script_last_error(void) {
    activate(SCRIPT_COMPANION);
    return g_script.lastError;
}

long gbaduo_script_budget_used(void) {
    activate(SCRIPT_COMPANION);
    return g_script.instructionBudget - g_script.instructionsLeft;
}

static bool load_active(const char* source, const char* packDir) {
    if (g_script.L) {
        lua_close(g_script.L);
        g_script.L = NULL;
    }
    free_images();
    g_script.memUsed = 0;
    g_script.lastError[0] = '\0';
    g_script.writeWindow = false;
    g_script.requestedConfirm = false;
    g_script.confirmFrames = 0;
    g_script.tapBytesLeft = 0;
    memset(g_script.errorStreak, 0, sizeof(g_script.errorStreak));
    g_script.disabled = false;
    g_script.loggedWrite = false;

    strncpy(g_script.packDir, packDir ? packDir : "", sizeof(g_script.packDir) - 1);

    lua_State* L;
    if (!script_setup(&L)) {
        set_error("could not create Lua state (out of memory)");
        return false;
    }

    start_budget(INSTRUCTION_BUDGET_LOAD, TIME_BUDGET_LOAD_MS);
    if (luaL_loadstring(L, source) != LUA_OK || lua_pcall(L, 0, 0, 0) != LUA_OK) {
        set_error(lua_tostring(L, -1));
        lua_close(L);
        return false;
    }

    g_script.L = L;

    /* Optional init(), run once after load. */
    lua_getglobal(L, "init");
    if (lua_isfunction(L, -1)) {
        start_budget(INSTRUCTION_BUDGET_LOAD, TIME_BUDGET_LOAD_MS);
        if (lua_pcall(L, 0, 0, 0) != LUA_OK) {
            const char* err = lua_tostring(L, -1);
            set_error(err ? err : "init() failed");
            lua_close(L);
            g_script.L = NULL;
            return false;
        }
    } else {
        lua_pop(L, 1);
    }
    return true;
}

bool gbaduo_script_load(const char* source, const char* packDir) {
    activate(SCRIPT_COMPANION);
    return load_active(source, packDir);
}

int gbaduo_script_probe(char* reason, size_t size) {
    activate(SCRIPT_COMPANION);
    if (size > 0) reason[0] = '\0';
    if (!g_script.L) return 1;
    lua_State* L = g_script.L;
    g_script.lastError[0] = '\0';
    if (lua_getglobal(L, "probe") != LUA_TFUNCTION) {
        lua_pop(L, 1);
        return 1; /* no probe(): the pack claims every ROM its manifest matches */
    }
    /* Read-only, like update(): the write window stays shut. */
    start_budget(INSTRUCTION_BUDGET_LOAD, TIME_BUDGET_LOAD_MS);
    if (lua_pcall(L, 0, 2, 0) != LUA_OK) {
        const char* err = lua_tostring(L, -1);
        char message[512];
        snprintf(message, sizeof(message), "probe(): %s", err ? err : "failed");
        set_error(message);
        lua_pop(L, 1);
        return -1;
    }
    bool ok = lua_toboolean(L, -2);
    if (!ok && size > 0 && lua_type(L, -1) == LUA_TSTRING) {
        strncpy(reason, lua_tostring(L, -1), size - 1);
        reason[size - 1] = '\0';
    }
    lua_pop(L, 2);
    return ok ? 1 : 0;
}

bool gbaduo_game_load(const char* source, const char* packDir) {
    activate(SCRIPT_GAME);
    wide_forget(); /* chunk layers keep unpacked ROM chunks by address: another game, other data */
    return load_active(source, packDir);
}

bool gbaduo_game_loaded(void) {
    return g_scripts[SCRIPT_GAME].L != NULL;
}

const char* gbaduo_game_last_error(void) {
    return g_scripts[SCRIPT_GAME].lastError;
}

/* ---- game.lua hooks ----------------------------------------------------------- */

enum { HOOK_FRAME = 0, HOOK_WIDE = 1, HOOK_AMBIENT = 2 };

bool gbaduo_game_has(const char* hook) {
    activate(SCRIPT_GAME);
    if (!g_script.L) return false;
    bool defined = lua_getglobal(g_script.L, hook) == LUA_TFUNCTION;
    lua_pop(g_script.L, 1);
    return defined;
}

bool gbaduo_game_enabled(void) {
    activate(SCRIPT_GAME);
    return g_script.L != NULL && !g_script.disabled;
}

/* A hook failed: remember why, and switch game.lua off after too many in a row. */
static void hook_failed(int hook, const char* what, const char* err) {
    char message[512];
    snprintf(message, sizeof(message), "%s: %s", what, err ? err : "failed");
    set_error(message);
    if (++g_script.errorStreak[hook] >= GAME_MAX_ERROR_STREAK) {
        g_script.disabled = true;
        LOGE("game.lua switched off after %d %s errors in a row: %s", GAME_MAX_ERROR_STREAK, what, message);
    }
}

static void push_view(lua_State* L, lua_Integer frame, int width, int height, int left, int top, bool withMatch, float match) {
    lua_createtable(L, 0, 6);
    if (frame >= 0) {
        lua_pushinteger(L, frame);
        lua_setfield(L, -2, "frame");
    }
    lua_pushinteger(L, width);
    lua_setfield(L, -2, "width");
    lua_pushinteger(L, height);
    lua_setfield(L, -2, "height");
    lua_pushinteger(L, left);
    lua_setfield(L, -2, "left");
    lua_pushinteger(L, top);
    lua_setfield(L, -2, "top");
    if (withMatch) {
        lua_pushnumber(L, (lua_Number) match);
        lua_setfield(L, -2, "match");
    }
}

bool gbaduo_game_frame(int64_t frameCounter, int width, int height, int left, int top, bool may_write) {
    activate(SCRIPT_GAME);
    if (!g_script.L || g_script.disabled) return false;
    lua_State* L = g_script.L;
    g_script.lastError[0] = '\0';
    if (lua_getglobal(L, "frame") != LUA_TFUNCTION) {
        lua_pop(L, 1);
        return true;
    }
    push_view(L, (lua_Integer) frameCounter, width, height, left, top, false, 0.0f);
    start_budget(INSTRUCTION_BUDGET_PER_FRAME, TIME_BUDGET_PER_FRAME_MS);
    g_script.writeWindow = may_write;
    g_script.tapBytesLeft = SCRIPT_WRITE_MAX_PER_FRAME;
    int status = lua_pcall(L, 1, 0, 0);
    g_script.writeWindow = false;
    g_script.tapBytesLeft = 0;
    if (status != LUA_OK) {
        hook_failed(HOOK_FRAME, "frame()", lua_tostring(L, -1));
        lua_pop(L, 1);
        return false;
    }
    g_script.errorStreak[HOOK_FRAME] = 0;
    return true;
}

/* An integer field of the table on top of the stack, within [min, max]. */
static bool world_field(lua_State* L, const char* name, lua_Integer min, lua_Integer max, lua_Integer* out) {
    char message[96];
    lua_getfield(L, -1, name);
    if (!lua_isinteger(L, -1)) {
        lua_pop(L, 1);
        snprintf(message, sizeof(message), "result needs an integer field '%s'", name);
        set_error(message);
        return false;
    }
    lua_Integer v = lua_tointeger(L, -1);
    lua_pop(L, 1);
    if (v < min || v > max) {
        snprintf(message, sizeof(message), "field '%s' is out of range", name);
        set_error(message);
        return false;
    }
    *out = v;
    return true;
}

/* Like world_field, but a missing field is [fallback] (a present one still has to be a valid integer). */
static bool world_field_or(lua_State* L, const char* name, lua_Integer min, lua_Integer max, lua_Integer fallback, lua_Integer* out) {
    lua_getfield(L, -1, name);
    bool absent = lua_isnil(L, -1);
    lua_pop(L, 1);
    if (absent) {
        *out = fallback;
        return true;
    }
    return world_field(L, name, min, max, out);
}

/* The `layers` array on top of the stack into [w]'s layers, bottom first; false (error set) for a bad one. */
static bool read_layers(lua_State* L, struct WideWorld* w) {
    lua_Integer v;
    int n = (int) lua_rawlen(L, -1);
    if (n < 1 || n > WIDE_MAX_LAYERS) {
        set_error("field 'layers' needs 1 to 4 tables");
        return false;
    }
    for (int i = 0; i < n; i++) {
        lua_rawgeti(L, -1, i + 1);
        if (!lua_istable(L, -1)) {
            lua_pop(L, 1);
            set_error("field 'layers' needs 1 to 4 tables");
            return false;
        }
        struct WideLayer* l = &w->layers[i];
        lua_getfield(L, -1, "chunks");
        bool chunked = !lua_isnil(L, -1);
        lua_pop(L, 1);
        if (chunked) {
            l->tileMode = 1;
            if (!world_field(L, "chunks", 0, UINT32_MAX, &v)) { lua_pop(L, 1); return false; }
            l->chunks = (uint32_t) v;
            if (!world_field(L, "chunkW", 1, 64, &v)) { lua_pop(L, 1); return false; }
            l->chunkW = (int) v;
            if (!world_field(L, "chunkH", 1, 64, &v)) { lua_pop(L, 1); return false; }
            l->chunkH = (int) v;
            if (!world_field(L, "tiles", 0, UINT32_MAX, &v)) { lua_pop(L, 1); return false; }
            l->tiles = (uint32_t) v;
            if (!world_field_or(L, "chunkCodec", 0, 1, 0, &v)) { lua_pop(L, 1); return false; }
            l->chunkCodec = (int) v;
            if (!world_field_or(L, "dx", INT32_MIN, INT32_MAX, 0, &v)) { lua_pop(L, 1); return false; }
            l->dx = (int) v;
            if (!world_field_or(L, "dy", INT32_MIN, INT32_MAX, 0, &v)) { lua_pop(L, 1); return false; }
            l->dy = (int) v;
            if (!world_field_or(L, "trimBounds", 0, 1, 0, &v)) { lua_pop(L, 1); return false; }
            l->trimBounds = (int) v;
            lua_pop(L, 1);
            continue;
        }
#define LAYER_FIELD(name, lo, hi, dst) if (!world_field(L, name, lo, hi, &v)) { lua_pop(L, 1); return false; } dst = v
        LAYER_FIELD("grid", 0, UINT32_MAX, l->grid);
        LAYER_FIELD("stride", INT32_MIN, INT32_MAX, l->stride);
        LAYER_FIELD("gridW", INT32_MIN, INT32_MAX, l->gridW);
        LAYER_FIELD("gridH", INT32_MIN, INT32_MAX, l->gridH);
        LAYER_FIELD("tiles", 0, UINT32_MAX, l->tiles);
        if (!world_field_or(L, "tileSize", 8, 16, 16, &v) || (v != 8 && v != 16)) {
            if (!g_script.lastError[0]) set_error("field 'tileSize' must be 8 or 16");
            lua_pop(L, 1);
            return false;
        }
        if (v == 8) {
            l->tileMode = 2;
            if (!world_field_or(L, "dx", -32768, 32767, 0, &v)) { lua_pop(L, 1); return false; }
            l->dx = (int) v;
            if (!world_field_or(L, "dy", -32768, 32767, 0, &v)) { lua_pop(L, 1); return false; }
            l->dy = (int) v;
            if (!world_field_or(L, "alphaA", -1, 16, -1, &v)) { lua_pop(L, 1); return false; }
            l->alphaA = (int) v;
            if (!world_field_or(L, "alphaB", 0, 16, 0, &v)) { lua_pop(L, 1); return false; }
            l->alphaB = (int) v;
            if (!world_field_or(L, "blendTarget", 0, 1, 0, &v)) { lua_pop(L, 1); return false; }
            l->blendTarget = (int) v;
            lua_pop(L, 1);
            continue;
        }
        LAYER_FIELD("idMask", 0, 0xFFFF, l->idMask);
        LAYER_FIELD("metatiles", 0, UINT32_MAX, l->metatiles);
#undef LAYER_FIELD
        if (!world_field_or(L, "special", 0, UINT32_MAX, 0, &v)) { lua_pop(L, 1); return false; }
        l->special = (uint32_t) v;
        if (!world_field_or(L, "cellBytes", 2, 4, 2, &v) || (v != 2 && v != 4)) {
            if (!g_script.lastError[0]) set_error("field 'cellBytes' must be 2 or 4");
            lua_pop(L, 1);
            return false;
        }
        l->cellBytes = (int) v;
        if (!world_field_or(L, "idShift", 0, 4, 0, &v)) { lua_pop(L, 1); return false; }
        l->idShift = (int) v;
        lua_pop(L, 1);
    }
    w->layerCount = n;
    return true;
}

/* The optional `markers` list ({ x =, y =, kind = } each) of the world table on top of the stack into [w]. */
static bool read_markers(lua_State* L, struct WideWorld* w) {
    lua_getfield(L, -1, "markers");
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        return true;
    }
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        set_error("field 'markers' must be a list");
        return false;
    }
    int n = (int) lua_rawlen(L, -1);
    if (n > WIDE_MAX_MARKERS) {
        lua_pop(L, 1);
        set_error("field 'markers' holds at most 64 entries");
        return false;
    }
    for (int i = 0; i < n; i++) {
        lua_rawgeti(L, -1, i + 1);
        lua_Integer x, y, kind, tiles = 0, palette = 0, mw = 0, mh = 0, flip = 0, vflip = 0, bpp = 4;
        bool ok = lua_istable(L, -1) && world_field(L, "x", INT32_MIN, INT32_MAX, &x) &&
                  world_field(L, "y", INT32_MIN, INT32_MAX, &y) && world_field(L, "kind", 1, WIDE_MARKER_KIND_COUNT - 1, &kind) &&
                  world_field_or(L, "tiles", 0, UINT32_MAX, 0, &tiles) && world_field_or(L, "palette", 0, UINT32_MAX, 0, &palette) &&
                  world_field_or(L, "w", 0, 64, 0, &mw) && world_field_or(L, "h", 0, 64, 0, &mh) && world_field_or(L, "hflip", 0, 1, 0, &flip) &&
                  world_field_or(L, "vflip", 0, 1, 0, &vflip) && world_field_or(L, "bpp", 4, 8, 4, &bpp);
        if (ok && bpp != 4 && bpp != 8) {
            set_error("a marker's 'bpp' is 4 or 8");
            ok = false;
        }
        if (ok && tiles != 0 && (palette == 0 || mw < 8 || mh < 8 || (mw & 7) || (mh & 7))) {
            set_error("a marker with 'tiles' needs 'palette' and 'w', 'h' (multiples of 8, 8 to 64)");
            ok = false;
        }
        lua_pop(L, 1);
        if (!ok) {
            lua_pop(L, 1);
            if (!g_script.lastError[0]) set_error("field 'markers' needs { x, y, kind } tables");
            return false;
        }
        w->markers[i].x = (int32_t) x;
        w->markers[i].y = (int32_t) y;
        w->markers[i].kind = (int) kind;
        w->markers[i].tiles = (uint32_t) tiles;
        w->markers[i].palette = (uint32_t) palette;
        w->markers[i].w = (int) mw;
        w->markers[i].h = (int) mh;
        w->markers[i].hflip = (int) flip;
        w->markers[i].vflip = (int) vflip;
        w->markers[i].bpp8 = bpp == 8;
    }
    w->markerCount = n;
    lua_pop(L, 1);
    return true;
}

/* Read a 4bpp screenblock used for blending or for masking foreground UI during the seam check. */
static bool read_screenblock(lua_State* L, const char* key, struct WideOverlay* block, bool blending) {
    lua_getfield(L, -1, key);
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        return true;
    }
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        set_error(blending ? "field 'overlay' must be a table" : "field 'seamMask' must be a table");
        return false;
    }
    lua_Integer v;
#define BLOCK_FIELD(name, lo, hi, dst) if (!world_field(L, name, lo, hi, &v)) { lua_pop(L, 1); return false; } dst = v
    BLOCK_FIELD("map", 0, UINT32_MAX, block->map);
    BLOCK_FIELD("tiles", 0, UINT32_MAX, block->tiles);
    BLOCK_FIELD("scrollX", -0x10000, 0x10000, block->scrollX);
    BLOCK_FIELD("scrollY", -0x10000, 0x10000, block->scrollY);
    if (blending) {
        BLOCK_FIELD("eva", 0, 16, block->eva);
        BLOCK_FIELD("evb", 0, 16, block->evb);
    }
#undef BLOCK_FIELD
    block->present = 1;
    lua_pop(L, 1);
    return true;
}

/* The world table on top of the stack into [out]; false (error set) for a bad field. */
static bool read_world(lua_State* L, struct WideWorld* out) {
    lua_Integer v;
    struct WideWorld w;
    memset(&w, 0, sizeof(w));
#define INT_FIELD(name, lo, hi, dst) if (!world_field(L, name, lo, hi, &v)) return false; dst = v
    INT_FIELD("x", INT32_MIN, INT32_MAX, w.x);
    INT_FIELD("y", INT32_MIN, INT32_MAX, w.y);
    INT_FIELD("palette", 0, UINT32_MAX, w.palette);
    if (!read_markers(L, &w)) return false;
    if (!read_screenblock(L, "overlay", &w.overlay, true)) return false;
    if (!read_screenblock(L, "seamMask", &w.seamMask, false)) return false;
    lua_getfield(L, -1, "bounds");
    if (!lua_isnil(L, -1)) {
        lua_Integer bx, by, bw, bh;
        bool ok = lua_istable(L, -1) && world_field(L, "x", INT32_MIN / 2, INT32_MAX / 2, &bx) &&
                  world_field(L, "y", INT32_MIN / 2, INT32_MAX / 2, &by) && world_field(L, "w", 1, 1 << 20, &bw) &&
                  world_field(L, "h", 1, 1 << 20, &bh);
        lua_pop(L, 1);
        if (!ok) {
            if (!g_script.lastError[0]) set_error("field 'bounds' needs { x, y, w, h }");
            return false;
        }
        w.hasBounds = 1;
        w.bx0 = (int32_t) bx;
        w.by0 = (int32_t) by;
        w.bx1 = (int32_t) (bx + bw);
        w.by1 = (int32_t) (by + bh);
    } else {
        lua_pop(L, 1);
    }
    lua_getfield(L, -1, "layers");
    if (lua_istable(L, -1)) {
        bool ok = read_layers(L, &w);
        lua_pop(L, 1);
        if (!ok) return false;
        *out = w;
        return true;
    }
    lua_pop(L, 1);
    INT_FIELD("grid", 0, UINT32_MAX, w.grid);
    INT_FIELD("gridW", INT32_MIN, INT32_MAX, w.gridW);
    INT_FIELD("gridH", INT32_MIN, INT32_MAX, w.gridH);
    INT_FIELD("idMask", 0, 0xFFFF, w.idMask);
    INT_FIELD("border", 0, UINT32_MAX, w.border);
    INT_FIELD("borderW", INT32_MIN, INT32_MAX, w.borderW);
    INT_FIELD("borderH", INT32_MIN, INT32_MAX, w.borderH);
    if (!world_field_or(L, "borderShift", INT32_MIN, INT32_MAX, 0, &v)) return false;
    w.borderShift = (int) v;
    if (!world_field_or(L, "undefinedId", -1, 0xFFFF, -1, &v)) return false;
    w.undefinedId = (int) v;
    if (!world_field_or(L, "finite", 0, 1, 0, &v)) return false;
    w.finite = (int) v;
    if (!world_field_or(L, "overscan", 0, 1024, 0, &v)) return false;
    w.overscan = (int) v;
    INT_FIELD("metatiles", 0, UINT32_MAX, w.metatiles);
    INT_FIELD("metatiles2", 0, UINT32_MAX, w.metatiles2);
    INT_FIELD("split", INT32_MIN, INT32_MAX, w.split);
    if (!world_field_or(L, "metatileLayers", 2, 3, 2, &v)) return false;
    w.metatileLayers = (int) v;
    INT_FIELD("tiles", 0, UINT32_MAX, w.tiles);
#undef INT_FIELD
    *out = w;
    return true;
}

bool gbaduo_game_wide(int width, int height, int left, int top, float match, struct WideWorld* out) {
    activate(SCRIPT_GAME);
    if (!g_script.L || g_script.disabled) return false;
    lua_State* L = g_script.L;
    g_script.lastError[0] = '\0';
    if (lua_getglobal(L, "wide") != LUA_TFUNCTION) {
        lua_pop(L, 1);
        return false;
    }
    push_view(L, -1, width, height, left, top, true, match);
    start_budget(INSTRUCTION_BUDGET_PER_FRAME, TIME_BUDGET_PER_FRAME_MS);
    g_script.writeWindow = false;
    g_script.tapBytesLeft = 0;
    if (lua_pcall(L, 1, 1, 0) != LUA_OK) {
        hook_failed(HOOK_WIDE, "wide()", lua_tostring(L, -1));
        lua_pop(L, 1);
        return false;
    }
    bool ok = false;
    if (lua_isnil(L, -1) || (lua_isboolean(L, -1) && !lua_toboolean(L, -1))) {
        g_script.errorStreak[HOOK_WIDE] = 0; /* "no world": not an error */
    } else if (!lua_istable(L, -1)) {
        hook_failed(HOOK_WIDE, "wide()", "must return a table, nil or false");
    } else if (!read_world(L, out)) {
        char reason[512];
        snprintf(reason, sizeof(reason), "%s", g_script.lastError);
        hook_failed(HOOK_WIDE, "wide()", reason);
    } else {
        g_script.errorStreak[HOOK_WIDE] = 0;
        ok = true;
    }
    lua_pop(L, 1);
    return ok;
}

/* ---- ambient(): the look ---------------------------------------------------------- */

/* Number field [name] of the table on top of the stack into [out] (left as it is when absent); false (error set) when
 * it is not a number in [min, max]. */
static bool look_number(lua_State* L, const char* name, float min, float max, float* out) {
    lua_getfield(L, -1, name);
    bool ok = true;
    if (!lua_isnil(L, -1)) {
        int isNumber = 0;
        lua_Number v = lua_tonumberx(L, -1, &isNumber);
        if (!isNumber || v < min || v > max) {
            char message[128];
            snprintf(message, sizeof(message), "field '%s' must be a number from %g to %g", name, (double) min, (double) max);
            set_error(message);
            ok = false;
        } else {
            *out = (float) v;
        }
    }
    lua_pop(L, 1);
    return ok;
}

/* Colour field [name] ({ r, g, b } multipliers, 0..2 each) of the table on top of the stack into out[0..2]. */
static bool look_color(lua_State* L, const char* name, float* out) {
    lua_getfield(L, -1, name);
    bool ok = true;
    if (!lua_isnil(L, -1)) {
        if (!lua_istable(L, -1) || lua_rawlen(L, -1) != 3) {
            ok = false;
        } else {
            for (int i = 0; i < 3 && ok; i++) {
                lua_rawgeti(L, -1, i + 1);
                int isNumber = 0;
                lua_Number v = lua_tonumberx(L, -1, &isNumber);
                if (!isNumber || v < 0 || v > 2) ok = false;
                else out[i] = (float) v;
                lua_pop(L, 1);
            }
        }
        if (!ok) {
            char message[128];
            snprintf(message, sizeof(message), "field '%s' must be { r, g, b }, each from 0 to 2", name);
            set_error(message);
        }
    }
    lua_pop(L, 1);
    return ok;
}

void gbaduo_look_defaults(float* look) {
    for (int i = 0; i < AMB_FIELDS; i++) look[i] = 0.0f;
    look[AMB_SATURATION] = look[AMB_CONTRAST] = look[AMB_BRIGHTNESS] = 1.0f;
    look[AMB_TINT_R] = look[AMB_TINT_G] = look[AMB_TINT_B] = 1.0f;
    look[AMB_SHADOW_LENGTH] = 8.0f;
    look[AMB_SHADOW_R] = look[AMB_SHADOW_G] = look[AMB_SHADOW_B] = 1.0f;
    look[AMB_RIM_R] = look[AMB_RIM_G] = look[AMB_RIM_B] = 1.0f;
    look[AMB_CLOUD_SIZE] = 150.0f;
    look[AMB_CLOUD_SPEED] = 1.0f;
    look[AMB_SUN_X] = -1.0f;
}

static bool read_look(lua_State* L, float* look) {
    gbaduo_look_defaults(look);
    return look_number(L, "saturation", 0, 3, &look[AMB_SATURATION]) &&
           look_number(L, "contrast", 0, 3, &look[AMB_CONTRAST]) &&
           look_number(L, "brightness", 0, 3, &look[AMB_BRIGHTNESS]) &&
           look_color(L, "tint", &look[AMB_TINT_R]) &&
           look_number(L, "vignette", 0, 1, &look[AMB_VIGNETTE]) &&
           look_color(L, "vignetteColor", &look[AMB_VIGNETTE_R]) &&
           look_number(L, "sunSlope", -1, 1, &look[AMB_SUN_SLOPE]) &&
           look_number(L, "shadow", 0, 1, &look[AMB_SHADOW]) &&
           look_number(L, "shadowLength", 1, 16, &look[AMB_SHADOW_LENGTH]) &&
           look_color(L, "shadowColor", &look[AMB_SHADOW_R]) &&
           look_number(L, "rim", 0, 1, &look[AMB_RIM]) &&
           look_color(L, "rimColor", &look[AMB_RIM_R]) &&
           look_number(L, "crease", 0, 1, &look[AMB_CREASE]) &&
           look_number(L, "bloom", 0, 1, &look[AMB_BLOOM]) &&
           look_number(L, "haze", 0, 1, &look[AMB_HAZE]) &&
           look_number(L, "clouds", 0, 1, &look[AMB_CLOUDS]) &&
           look_number(L, "cloudSize", 16, 1024, &look[AMB_CLOUD_SIZE]) &&
           look_number(L, "cloudSpeed", 0, 10, &look[AMB_CLOUD_SPEED]) &&
           look_number(L, "sunX", -1, 1, &look[AMB_SUN_X]);
}

int gbaduo_game_ambient(float* look) {
    activate(SCRIPT_GAME);
    if (!g_script.L || g_script.disabled) return 0;
    lua_State* L = g_script.L;
    g_script.lastError[0] = '\0';
    if (lua_getglobal(L, "ambient") != LUA_TFUNCTION) {
        lua_pop(L, 1);
        return 0;
    }
    start_budget(INSTRUCTION_BUDGET_PER_FRAME, TIME_BUDGET_PER_FRAME_MS);
    g_script.writeWindow = false;
    g_script.tapBytesLeft = 0;
    if (lua_pcall(L, 0, 1, 0) != LUA_OK) {
        hook_failed(HOOK_AMBIENT, "ambient()", lua_tostring(L, -1));
        lua_pop(L, 1);
        return -1;
    }
    int result = -1;
    if (lua_isnil(L, -1) || (lua_isboolean(L, -1) && !lua_toboolean(L, -1))) {
        g_script.errorStreak[HOOK_AMBIENT] = 0; /* the plain picture here: not an error */
        result = 0;
    } else if (!lua_istable(L, -1)) {
        hook_failed(HOOK_AMBIENT, "ambient()", "must return a table, nil or false");
    } else if (!read_look(L, look)) {
        char reason[512];
        snprintf(reason, sizeof(reason), "%s", g_script.lastError);
        hook_failed(HOOK_AMBIENT, "ambient()", reason);
    } else {
        g_script.errorStreak[HOOK_AMBIENT] = 0;
        result = 1;
    }
    lua_pop(L, 1);
    return result;
}

/* The table on top of the stack as malloc'd JSON, popped; NULL (with [what] in the error) if too large. */
static char* pop_json(lua_State* L, const char* what) {
    struct JsonBuf buf = {0};
    json_serialize(L, -1, &buf, 0);
    lua_pop(L, 1);
    if (buf.failed) {
        free(buf.data);
        char message[128];
        snprintf(message, sizeof(message), "%s result too large (out of memory)", what);
        set_error(message);
        return NULL;
    }
    if (!buf.data) {
        char* empty = malloc(3);
        if (empty) memcpy(empty, "{}", 3);
        return empty;
    }
    return buf.data;
}

struct UiCall { gbaduo_push_args push; void* userdata; };

static int replace_ui(lua_State* L) {
    struct UiCall* call = lua_touserdata(L, 1);
    call->push(L, call->userdata);
    lua_setglobal(L, "ui");
    return 0;
}

bool gbaduo_script_set_ui(gbaduo_push_args push, void* userdata) {
    activate(SCRIPT_COMPANION);
    lua_State* L = g_script.L;
    if (!L || !push) return false;
    struct UiCall call = {push, userdata};
    lua_pushcfunction(L, replace_ui);
    lua_pushlightuserdata(L, &call);
    start_budget(INSTRUCTION_BUDGET_PER_TICK, TIME_BUDGET_PER_TICK_MS);
    if (lua_pcall(L, 1, 0, 0) != LUA_OK) {
        lua_pop(L, 1);
        return false;
    }
    return true;
}

char* gbaduo_script_tick(void) {
    activate(SCRIPT_COMPANION);
    if (!g_script.L) {
        return NULL;
    }
    lua_State* L = g_script.L;
    g_script.lastError[0] = '\0';

    lua_getglobal(L, "update");
    if (!lua_isfunction(L, -1)) {
        lua_pop(L, 1);
        set_error("pack has no update() function");
        return NULL;
    }

    lua_getglobal(L, "ui"); /* update(ui): the companion screen's UI state */
    start_budget(INSTRUCTION_BUDGET_PER_TICK, TIME_BUDGET_PER_TICK_MS);
    if (lua_pcall(L, 1, 1, 0) != LUA_OK) {
        const char* err = lua_tostring(L, -1);
        set_error(err ? err : "update() failed");
        lua_pop(L, 1);
        return NULL;
    }
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        set_error("update() must return a table");
        return NULL;
    }
    return pop_json(L, "update()");
}

struct ActionCall {
    const char* name;
    gbaduo_push_args push;
    void* userdata;
    int count;
};

/* actions[name](args...), returning its first result. */
static int call_action(lua_State* L) {
    struct ActionCall* c = (struct ActionCall*) lua_touserdata(L, 1);
    lua_settop(L, 0);
    if (lua_getglobal(L, "actions") != LUA_TTABLE) {
        return luaL_error(L, "pack has no 'actions' table (for '%s')", c->name);
    }
    lua_getfield(L, -1, c->name);
    if (!lua_isfunction(L, -1)) {
        return luaL_error(L, "pack has no actions.%s() function", c->name);
    }
    lua_remove(L, 1); /* actions */
    luaL_checkstack(L, c->count, "too many action arguments");
    if (c->push && c->count > 0) {
        c->push(L, c->userdata);
    }
    lua_call(L, c->count, 1);
    return 1;
}

char* gbaduo_script_action(const char* name, gbaduo_push_args push, void* userdata, int nargs, bool may_write) {
    activate(SCRIPT_COMPANION);
    if (!g_script.L) {
        return NULL;
    }
    lua_State* L = g_script.L;
    g_script.lastError[0] = '\0';

    struct ActionCall c = {name, push, userdata, push ? nargs : 0};
    lua_pushcfunction(L, call_action);
    lua_pushlightuserdata(L, &c);
    start_budget(INSTRUCTION_BUDGET_PER_TICK, TIME_BUDGET_PER_TICK_MS);
    /* The write window is open for exactly this protected call: lua_pcall returns on
     * success and on every error (a Lua error, out of memory, the instruction budget),
     * so it's always closed again below. */
    g_script.requestedConfirm = false;
    g_script.writeWindow = may_write;
    g_script.tapBytesLeft = SCRIPT_WRITE_MAX_PER_TAP;
    int status = lua_pcall(L, 1, 1, 0);
    g_script.writeWindow = false;
    g_script.tapBytesLeft = 0;

    bool confirm = g_script.requestedConfirm;
    g_script.requestedConfirm = false;
    if (status != LUA_OK) {
        const char* err = lua_tostring(L, -1);
        set_error(err ? err : "action failed");
        lua_pop(L, 1);
        return NULL;
    }
    // Hold one press briefly so games that poll input on alternate frames see it.
    if (confirm) g_script.confirmFrames = 4;
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1); /* no UI changes requested */
        return NULL;
    }
    return pop_json(L, "action");
}

static void unload_active(void) {
    if (g_script.L) {
        lua_close(g_script.L);
        g_script.L = NULL;
    }
    free_images();
    g_script.memUsed = 0;
    g_script.writeWindow = false;
    g_script.requestedConfirm = false;
    g_script.confirmFrames = 0;
    g_script.tapBytesLeft = 0;
}

void gbaduo_script_unload(void) {
    activate(SCRIPT_COMPANION);
    unload_active();
}

void gbaduo_game_unload(void) {
    activate(SCRIPT_GAME);
    unload_active();
}

/* ---- JNI entry points (NativeCore) ------------------------------------------ */

#ifndef GBADUO_HOST_TEST

JNIEXPORT jboolean JNICALL
Java_com_khumam_gbaduo_emu_NativeCore_loadScript(JNIEnv* env, jobject thiz, jstring source, jstring packDir) {
    const char* packDirChars = (*env)->GetStringUTFChars(env, packDir, NULL);
    const char* sourceChars = (*env)->GetStringUTFChars(env, source, NULL);
    bool ok = packDirChars && sourceChars && gbaduo_script_load(sourceChars, packDirChars);
    if (sourceChars) (*env)->ReleaseStringUTFChars(env, source, sourceChars);
    if (packDirChars) (*env)->ReleaseStringUTFChars(env, packDir, packDirChars);
    return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_com_khumam_gbaduo_emu_NativeCore_setGameVariant(JNIEnv* env, jobject thiz, jstring id) {
    const char* chars = id ? (*env)->GetStringUTFChars(env, id, NULL) : NULL;
    gbaduo_script_set_variant(chars);
    if (chars) (*env)->ReleaseStringUTFChars(env, id, chars);
}

/* null = the pack supports this ROM; else why not ("" when probe() gave no reason). */
JNIEXPORT jstring JNICALL
Java_com_khumam_gbaduo_emu_NativeCore_probeScript(JNIEnv* env, jobject thiz) {
    char reason[256];
    int result = gbaduo_script_probe(reason, sizeof(reason));
    if (result == 1) return NULL;
    return (*env)->NewStringUTF(env, result == 0 ? reason : gbaduo_script_last_error());
}

JNIEXPORT jstring JNICALL
Java_com_khumam_gbaduo_emu_NativeCore_tickScript(JNIEnv* env, jobject thiz) {
    char* json = gbaduo_script_tick();
    if (!json) {
        return NULL;
    }
    jstring result = (*env)->NewStringUTF(env, json);
    free(json);
    return result;
}

/* ------------------------------------------------------------------------ */
/* Companion screen UI state and actions                                    */
/* ------------------------------------------------------------------------ */

#define ACTION_MAX_ARGS 16

/** Pushes a java.lang String/Boolean/Number as a Lua value; null and anything else become nil. */
static void push_java_value(JNIEnv* env, lua_State* L, jobject value) {
    if (value == NULL) {
        lua_pushnil(L);
        return;
    }
    jclass stringClass = (*env)->FindClass(env, "java/lang/String");
    jclass booleanClass = (*env)->FindClass(env, "java/lang/Boolean");
    jclass longClass = (*env)->FindClass(env, "java/lang/Long");
    jclass numberClass = (*env)->FindClass(env, "java/lang/Number");
    if ((*env)->IsInstanceOf(env, value, stringClass)) {
        const char* chars = (*env)->GetStringUTFChars(env, (jstring) value, NULL);
        lua_pushstring(L, chars ? chars : "");
        if (chars) (*env)->ReleaseStringUTFChars(env, (jstring) value, chars);
    } else if ((*env)->IsInstanceOf(env, value, booleanClass)) {
        jmethodID booleanValue = (*env)->GetMethodID(env, booleanClass, "booleanValue", "()Z");
        lua_pushboolean(L, (*env)->CallBooleanMethod(env, value, booleanValue));
    } else if ((*env)->IsInstanceOf(env, value, longClass)) {
        jmethodID longValue = (*env)->GetMethodID(env, numberClass, "longValue", "()J");
        lua_pushinteger(L, (lua_Integer) (*env)->CallLongMethod(env, value, longValue));
    } else if ((*env)->IsInstanceOf(env, value, numberClass)) {
        jmethodID doubleValue = (*env)->GetMethodID(env, numberClass, "doubleValue", "()D");
        lua_pushnumber(L, (lua_Number) (*env)->CallDoubleMethod(env, value, doubleValue));
    } else {
        lua_pushnil(L);
    }
    (*env)->DeleteLocalRef(env, stringClass);
    (*env)->DeleteLocalRef(env, booleanClass);
    (*env)->DeleteLocalRef(env, longClass);
    (*env)->DeleteLocalRef(env, numberClass);
}

/* What the protected helpers below read; Lua errors in them (e.g. out of memory)
 * are caught by lua_pcall instead of aborting the app. */
struct JavaCall {
    JNIEnv* env;
    jobjectArray keys;   /* setScriptUi */
    jobjectArray values; /* setScriptUi: values; callScriptAction: arguments */
    jsize count;
    const char* name;    /* callScriptAction */
};

/* ui = { [keys[i]] = values[i], ... } */
static int build_ui(lua_State* L) {
    struct JavaCall* c = (struct JavaCall*) lua_touserdata(L, 1);
    JNIEnv* env = c->env;
    lua_createtable(L, 0, c->count);
    for (jsize i = 0; i < c->count; i++) {
        jstring key = (jstring) (*env)->GetObjectArrayElement(env, c->keys, i);
        if (!key) continue;
        const char* keyChars = (*env)->GetStringUTFChars(env, key, NULL);
        if (keyChars) {
            lua_pushstring(L, keyChars);
            (*env)->ReleaseStringUTFChars(env, key, keyChars);
            jobject value = (*env)->GetObjectArrayElement(env, c->values, i);
            push_java_value(env, L, value);
            if (value) (*env)->DeleteLocalRef(env, value);
            lua_rawset(L, -3);
        }
        (*env)->DeleteLocalRef(env, key);
    }
    lua_setglobal(L, "ui");
    return 0;
}

JNIEXPORT void JNICALL
Java_com_khumam_gbaduo_emu_NativeCore_setScriptUi(JNIEnv* env, jobject thiz, jobjectArray keys, jobjectArray values) {
    activate(SCRIPT_COMPANION);
    if (!g_script.L) {
        return;
    }
    lua_State* L = g_script.L;
    jsize n = (*env)->GetArrayLength(env, keys);
    jsize nValues = (*env)->GetArrayLength(env, values);
    struct JavaCall c = {env, keys, values, n < nValues ? n : nValues, NULL};
    lua_pushcfunction(L, build_ui);
    lua_pushlightuserdata(L, &c);
    start_budget(INSTRUCTION_BUDGET_PER_TICK, TIME_BUDGET_PER_TICK_MS);
    if (lua_pcall(L, 1, 0, 0) != LUA_OK) {
        const char* err = lua_tostring(L, -1);
        LOGE("could not set ui: %s", err ? err : "?");
        lua_pop(L, 1);
    }
}

struct JniArgs {
    JNIEnv* env;
    jobjectArray values;
    jsize count;
};

static void push_jni_args(lua_State* L, void* userdata) {
    struct JniArgs* a = (struct JniArgs*) userdata;
    for (jsize i = 0; i < a->count; i++) {
        jobject arg = (*a->env)->GetObjectArrayElement(a->env, a->values, i);
        push_java_value(a->env, L, arg);
        if (arg) (*a->env)->DeleteLocalRef(a->env, arg);
    }
}

JNIEXPORT jstring JNICALL
Java_com_khumam_gbaduo_emu_NativeCore_callScriptAction(JNIEnv* env, jobject thiz, jstring name, jobjectArray args,
                                                      jboolean mayWrite) {
    const char* nameChars = (*env)->GetStringUTFChars(env, name, NULL);
    if (!nameChars) {
        return NULL;
    }
    jsize nargs = args ? (*env)->GetArrayLength(env, args) : 0;
    struct JniArgs a = {env, args, nargs < ACTION_MAX_ARGS ? nargs : ACTION_MAX_ARGS};
    char* json = gbaduo_script_action(nameChars, push_jni_args, &a, (int) a.count, mayWrite == JNI_TRUE);
    (*env)->ReleaseStringUTFChars(env, name, nameChars);
    if (!json) {
        return NULL;
    }
    jstring result = (*env)->NewStringUTF(env, json);
    free(json);
    return result;
}

/* Lua error messages can quote script bytes; keep only valid UTF-8 for NewStringUTF. */
static jstring error_string(JNIEnv* env, const char* message) {
    char safe[512];
    const unsigned char* s = (const unsigned char*) message;
    size_t n = strlen(message);
    size_t out = 0;
    for (size_t i = 0; i < n && out < sizeof(safe) - 1;) {
        uint32_t cp;
        size_t len = utf8_sequence(s, n, i, &cp);
        if (len == 0 || len == 4 || out + len > sizeof(safe) - 1) {
            safe[out++] = '?';
            i += len == 0 ? 1 : len;
        } else {
            memcpy(&safe[out], &s[i], len);
            out += len;
            i += len;
        }
    }
    safe[out] = '\0';
    return (*env)->NewStringUTF(env, safe);
}

JNIEXPORT jstring JNICALL
Java_com_khumam_gbaduo_emu_NativeCore_lastScriptError(JNIEnv* env, jobject thiz) {
    return error_string(env, gbaduo_script_last_error());
}

JNIEXPORT jstring JNICALL
Java_com_khumam_gbaduo_emu_NativeCore_lastGameError(JNIEnv* env, jobject thiz) {
    return error_string(env, gbaduo_game_last_error());
}

JNIEXPORT jboolean JNICALL
Java_com_khumam_gbaduo_emu_NativeCore_loadGameScript(JNIEnv* env, jobject thiz, jstring source, jstring packDir) {
    const char* packDirChars = (*env)->GetStringUTFChars(env, packDir, NULL);
    const char* sourceChars = (*env)->GetStringUTFChars(env, source, NULL);
    bool ok = packDirChars && sourceChars && gbaduo_game_load(sourceChars, packDirChars);
    if (sourceChars) (*env)->ReleaseStringUTFChars(env, source, sourceChars);
    if (packDirChars) (*env)->ReleaseStringUTFChars(env, packDir, packDirChars);
    return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_com_khumam_gbaduo_emu_NativeCore_unloadGameScript(JNIEnv* env, jobject thiz) {
    gbaduo_game_unload();
}

JNIEXPORT jboolean JNICALL
Java_com_khumam_gbaduo_emu_NativeCore_gameHas(JNIEnv* env, jobject thiz, jstring hook) {
    const char* hookChars = (*env)->GetStringUTFChars(env, hook, NULL);
    bool has = hookChars && gbaduo_game_has(hookChars);
    if (hookChars) (*env)->ReleaseStringUTFChars(env, hook, hookChars);
    return has ? JNI_TRUE : JNI_FALSE;
}

/* ambient() into [out] (AMB_FIELDS floats): 1 a look, 0 none here (or no hook), -1 an error (the last good look stays). */
JNIEXPORT jint JNICALL
Java_com_khumam_gbaduo_emu_NativeCore_gameAmbient(JNIEnv* env, jobject thiz, jfloatArray out) {
    float look[AMB_FIELDS];
    int r = gbaduo_game_ambient(look);
    if (r == 1 && (*env)->GetArrayLength(env, out) >= AMB_FIELDS) (*env)->SetFloatArrayRegion(env, out, 0, AMB_FIELDS, look);
    return r;
}

JNIEXPORT jboolean JNICALL
Java_com_khumam_gbaduo_emu_NativeCore_gameFrame(JNIEnv* env, jobject thiz, jlong frame, jint width, jint height, jint left, jint top, jboolean mayWrite) {
    return gbaduo_game_frame((int64_t) frame, width, height, left, top, mayWrite == JNI_TRUE) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_com_khumam_gbaduo_emu_NativeCore_unloadScript(JNIEnv* env, jobject thiz) {
    gbaduo_script_unload();
}

JNIEXPORT jintArray JNICALL
Java_com_khumam_gbaduo_emu_NativeCore_nativeImage(JNIEnv* env, jobject thiz, jstring key) {
    activate(SCRIPT_COMPANION);
    const char* keyChars = (*env)->GetStringUTFChars(env, key, NULL);
    uint32_t wanted = 0;
    if (strncmp(keyChars, "gfx:", 4) == 0) {
        wanted = (uint32_t) strtoul(keyChars + 4, NULL, 16);
    }
    (*env)->ReleaseStringUTFChars(env, key, keyChars);

    /* Copy under the lock: the emu thread may evict or free this entry at any time. */
    pthread_mutex_lock(&g_imageLock);
    struct CachedImage* image = image_cache_find(wanted);
    jint* buffer = NULL;
    jsize total = 0;
    if (image) {
        total = 2 + image->width * image->height;
        buffer = malloc((size_t) total * sizeof(jint));
        if (buffer) {
            buffer[0] = image->width;
            buffer[1] = image->height;
            for (int i = 0; i < image->width * image->height; i++) {
                buffer[2 + i] = (jint) image->pixels[i];
            }
        }
    }
    pthread_mutex_unlock(&g_imageLock);
    if (!buffer) {
        return NULL;
    }

    jintArray result = (*env)->NewIntArray(env, total);
    if (result) {
        (*env)->SetIntArrayRegion(env, result, 0, total, buffer);
    }
    free(buffer);
    return result;
}

#endif /* GBADUO_HOST_TEST */
