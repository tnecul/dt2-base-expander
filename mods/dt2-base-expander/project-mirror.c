/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Base Expander: stock note-pool mirror.
 *
 * The stock note pool is mirrored into the arena before power-off. A block
 * write marks the live pool dirty; the frame or key path flushes it with the
 * stock copy call. This file is base code because the generic block lifecycle
 * marks the pool after init and commit. Feature modules share the same API.
 */
#include <stdint.h>

#define RAM_LO 0x40000000u
#define RAM_HI 0x48000000u

/* The stock note-pool mirror: live project + 0x6A6C -> arena + 0x4D14. */
#define STOCK_MIRROR_SYNC ((void (*)(void *, uint32_t))0x401A3FE0u)
#define STOCK_MIRROR_OBJ 0x44FBE904u
#define ARENA_LO 0x4099D588u
#define ARENA_HI 0x41776C9Cu

static uint8_t s_mram_pending;

static uint32_t rd32(uintptr_t a)
{
    return *(volatile uint32_t *)a;
}

/* Mark the live note pool dirty for the stock arena mirror. The caller flushes
 * it once per frame, before a power cycle, or on trig release. */
void poc_mram_mark(void)
{
    s_mram_pending = 1;
}

/* Copy the live note pool into the arena mirror, exactly as a stock note edit
 * does. The power-off path flushes the arena. */
void poc_mram_sync(void)
{
    uint32_t src, dst;

    if (!s_mram_pending)
        return;
    src = rd32(STOCK_MIRROR_OBJ + 16u);
    dst = rd32(STOCK_MIRROR_OBJ + 32u);
    if (src < RAM_LO || src >= RAM_HI || dst < ARENA_LO || dst >= ARENA_HI)
        return;
    s_mram_pending = 0;
    STOCK_MIRROR_SYNC((void *)(uintptr_t)STOCK_MIRROR_OBJ, 0);
}
