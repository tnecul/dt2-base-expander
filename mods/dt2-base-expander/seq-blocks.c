/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Base Expander: generic per-pattern block registry.
 *
 * See asq-blocks.h. The base owns the reserved tail and the lifecycle; a
 * module supplies a descriptor and its block callbacks. There is no
 * feature-specific layout in this file.
 */
#include <stdint.h>

#include "asq/core.h"
#include "asq-blocks.h"

#define PATTERN_COUNT 128u
#define ROW_POOL_OFF 0x6A50u
#define ROW_BYTES 6u
#define ROW_COUNT 0x2000u
#define TAIL_END_OFF (ROW_POOL_OFF + ROW_COUNT * ROW_BYTES)
#define BITMAP_OFF 0x17A50u
#define ACTIVE_PATTERN (*(void **)0x4316501Cu)

#define DIR_MAGIC 0x42444952u /* 'BDIR' */
#define DIR_VERSION 1u
#define DIR_ENTRY_SIZE 12u
#define DIR_BYTES (8u + CORE_BLOCKS_MAX * DIR_ENTRY_SIZE)
#define DIR_DATA_SIZE ((DIR_BYTES + 3u) & ~3u)

/* The largest block union the loader can stage in module RAM. The full
 * composition is ASQ1 (0x3A50 physical) + FX01 (0x108) + FXL1 (0x3012). A
 * larger layout is not rejected; its blocks are reinitialized after the load
 * instead of staged. */
#define STAGE_MAX 0x8000u

#define ENTRY_ACTIVE 0x0001u
#define ENTRY_LINKED 0x0002u
#define ENTRY_PERSISTED 0x0004u

typedef struct {
    uint32_t tag;
    uint32_t off;
    uint32_t size;
    uint16_t version;
    uint16_t flags;
    const core_block_t *desc;
} block_entry;

/* Module descriptors registered at runtime by core_blocks_register(). */
static const core_block_t *s_linked[CORE_BLOCKS_MAX];
static uint32_t s_linked_count;

static block_entry s_block[CORE_BLOCKS_MAX];
static uint32_t s_block_count;
static uint8_t s_resolved;
static uint8_t s_project_ready;
static uint8_t s_checked[4];

static block_entry s_saved[CORE_BLOCKS_MAX];
static uint32_t s_saved_count;
static uint8_t s_has_dir;
static uint8_t s_dir[DIR_DATA_SIZE];

static void dir_serialize(void);

static uint8_t s_stage[STAGE_MAX];
static uint8_t s_stage_used[CORE_BLOCKS_MAX];
static uint32_t s_stage_base;
static uint32_t s_stage_end;
static void *s_stage_pattern;

void poc_mram_mark(void);

static void fill(uint8_t *p, uint8_t v, uint32_t n);

static void clear_stage(void)
{
    s_stage_pattern = 0;
    s_stage_base = 0;
    s_stage_end = 0;
    fill(s_stage_used, 0, sizeof(s_stage_used));
}

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 |
           (uint32_t)p[2] << 8 | p[3];
}

static uint16_t get16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static void fill(uint8_t *p, uint8_t v, uint32_t n)
{
    while (n--)
        *p++ = v;
}

static void copy_bytes(uint8_t *d, const uint8_t *s, uint32_t n)
{
    while (n--)
        *d++ = *s++;
}

/* A descriptor owns its block header format.  The generic registry only
 * reads the fourcc at offset zero when no descriptor is bound (an absent
 * module keeping a saved entry); with a descriptor, header_ok decides whether
 * the block is present. */
static int entry_present(const block_entry *e, const void *pattern)
{
    const uint8_t *b = (const uint8_t *)pattern + e->off;

    if (e->desc && e->desc->header_ok)
        return e->desc->header_ok(pattern, b);
    return get32(b) == e->tag;
}

static int in_pattern_array(const void *pattern)
{
    uintptr_t base = (uintptr_t)ASQ_FW_PATTERNS;
    uintptr_t p = (uintptr_t)pattern;
    uint32_t stride = (uint32_t)(uintptr_t)ASQ_FW_PATTERN_SIZE;

    return p >= base && stride && (p - base) % stride == 0 &&
           (p - base) / stride < PATTERN_COUNT;
}

static uint32_t pattern_index(const void *pattern)
{
    return (uint32_t)(((uintptr_t)pattern - (uintptr_t)ASQ_FW_PATTERNS) /
                      (uint32_t)(uintptr_t)ASQ_FW_PATTERN_SIZE);
}

static uint32_t checked_bit(uint32_t index)
{
    return 1u << (index & 31u);
}

static void clear_checked(const void *pattern)
{
    uint32_t index = pattern_index(pattern);

    s_checked[index >> 5] &= ~checked_bit(index);
}

static int is_checked(const void *pattern)
{
    uint32_t index = pattern_index(pattern);

    return (s_checked[index >> 5] & checked_bit(index)) != 0;
}

static void set_checked(const void *pattern)
{
    uint32_t index = pattern_index(pattern);

    s_checked[index >> 5] |= checked_bit(index);
}

static int entry_valid(const block_entry *e)
{
    if (!e->tag || e->size < 16u || (e->size % ROW_BYTES))
        return 0;
    if (e->size > TAIL_END_OFF - ROW_POOL_OFF)
        return 0;
    if (e->off < ROW_POOL_OFF || e->off > TAIL_END_OFF - e->size)
        return 0;
    if (((e->off - ROW_POOL_OFF) % ROW_BYTES) != 0)
        return 0;
    return 1;
}

static int overlaps(uint32_t off, uint32_t size)
{
    uint32_t i;

    for (i = 0; i < s_block_count; i++) {
        const block_entry *e = &s_block[i];

        if (e->off && off < e->off + e->size && e->off < off + size)
            return 1;
    }
    return 0;
}

static int find_entry(uint32_t tag)
{
    uint32_t i;

    for (i = 0; i < s_block_count; i++) {
        if (s_block[i].tag == tag)
            return (int)i;
    }
    return -1;
}

static void add_entry(uint32_t tag, uint32_t off, uint32_t size,
                      uint16_t version, uint16_t flags,
                      const core_block_t *desc)
{
    block_entry *e;

    if (s_block_count >= CORE_BLOCKS_MAX)
        return;
    e = &s_block[s_block_count++];
    e->tag = tag;
    e->off = off;
    e->size = size;
    e->version = version;
    e->flags = flags;
    e->desc = desc;
}

static int tag_present_anywhere(const block_entry *e)
{
    uint8_t *p = (uint8_t *)(uintptr_t)ASQ_FW_PATTERNS;
    uint32_t stride = (uint32_t)(uintptr_t)ASQ_FW_PATTERN_SIZE;
    uint32_t i;

    if (!stride || e->off < ROW_POOL_OFF || e->off > TAIL_END_OFF - 4u)
        return 0;
    for (i = 0; i < PATTERN_COUNT; i++, p += stride) {
        if (entry_present(e, p))
            return 1;
    }
    return 0;
}

static void sort_entries(void)
{
    uint32_t i;

    for (i = 1; i < s_block_count; i++) {
        block_entry key = s_block[i];
        uint32_t j = i;

        while (j > 0 && s_block[j - 1].off > key.off) {
            s_block[j] = s_block[j - 1];
            j--;
        }
        s_block[j] = key;
    }
}

static void add_descriptor(const core_block_t *d)
{
    int index;
    block_entry *e;

    if (!d || !d->tag || !d->size || (d->size % ROW_BYTES))
        return;
    index = find_entry(d->tag);
    if (index >= 0) {
        uint32_t off;

        e = &s_block[index];
        /* A format change keeps the slot only when the new size still fits.
         * Clear the entry's own offset before checking the other entries. */
        off = e->off;
        if (e->size != d->size) {
            e->off = 0;
            if (off && !overlaps(off, d->size)) {
                e->off = off;
                e->size = d->size;
            } else {
                e->off = 0;
                e->size = d->size;
            }
        }
        e->version = d->version;
        e->flags |= ENTRY_LINKED;
        e->desc = d;
        return;
    }
    add_entry(d->tag, d->legacy_off, d->size, d->version, ENTRY_LINKED, d);
}

static void resolve(void)
{
    uint32_t i;
    uint32_t floor;

    if (s_resolved)
        return;
    s_block_count = 0;

    /* 1. A saved project directory wins. Its entries keep absent modules
     * reserved. */
    if (s_has_dir) {
        for (i = 0; i < s_saved_count && s_block_count < CORE_BLOCKS_MAX; i++) {
            const block_entry *s = &s_saved[i];

            if (!entry_valid(s))
                continue;
            if (overlaps(s->off, s->size))
                continue;
            add_entry(s->tag, s->off, s->size, s->version,
                      ENTRY_ACTIVE | ENTRY_PERSISTED, 0);
        }
    }

    /* 2. Bind the linked descriptors to their saved slots. */
    for (i = 0; i < s_linked_count; i++)
        add_descriptor(s_linked[i]);

    /* 3. A block that is present in any pattern stays active even when its
     * module is disabled in this composition. */
    for (i = 0; i < s_block_count; i++) {
        block_entry *e = &s_block[i];

        if (e->off && tag_present_anywhere(e))
            e->flags |= ENTRY_ACTIVE;
        if (e->desc && e->desc->enabled && e->desc->enabled())
            e->flags |= ENTRY_ACTIVE;
    }

    /* 4. Allocate new blocks below every occupied range. */
    floor = TAIL_END_OFF;
    for (i = 0; i < s_block_count; i++) {
        if (s_block[i].off && s_block[i].off < floor)
            floor = s_block[i].off;
    }
    for (i = 0; i < s_block_count; i++) {
        block_entry *e = &s_block[i];

        if (e->off)
            continue;
        if (floor < ROW_POOL_OFF + e->size) {
            e->flags &= (uint16_t)~ENTRY_ACTIVE;
            continue;
        }
        floor -= e->size;
        e->off = floor;
        if (e->desc && (!e->desc->enabled || e->desc->enabled()))
            e->flags |= ENTRY_ACTIVE;
    }

    /* 5. Drop entries that cannot describe a block. */
    for (i = 0; i < s_block_count;) {
        if (!entry_valid(&s_block[i])) {
            s_block[i] = s_block[--s_block_count];
            continue;
        }
        i++;
    }
    sort_entries();
    s_resolved = 1;
    dir_serialize();
}

static uint32_t first_active_off(void)
{
    uint32_t first = TAIL_END_OFF;
    uint32_t i;

    for (i = 0; i < s_block_count; i++) {
        if ((s_block[i].flags & ENTRY_ACTIVE) && s_block[i].off < first)
            first = s_block[i].off;
    }
    return first;
}

static int has_active(void)
{
    uint32_t i;

    for (i = 0; i < s_block_count; i++) {
        if (s_block[i].flags & ENTRY_ACTIVE)
            return 1;
    }
    return 0;
}

uint8_t *core_block_get(void *pattern, uint32_t tag)
{
    int index;

    if (!in_pattern_array(pattern))
        return 0;
    resolve();
    index = find_entry(tag);
    if (index < 0 || !(s_block[index].flags & ENTRY_ACTIVE))
        return 0;
    return (uint8_t *)pattern + s_block[index].off;
}

const uint8_t *core_block_get_const(const void *pattern, uint32_t tag)
{
    return core_block_get((void *)pattern, tag);
}

uint32_t core_block_offset(uint32_t tag)
{
    int index;

    resolve();
    index = find_entry(tag);
    if (index < 0 || !(s_block[index].flags & ENTRY_ACTIVE))
        return 0;
    return s_block[index].off;
}

/* The live active pattern, or 0 when the stock pointer is outside the pattern
 * array. Feature modules use this instead of reading 0x4316501C directly. */
void *core_active_pattern(void)
{
    void *pattern = ACTIVE_PATTERN;

    return in_pattern_array(pattern) ? pattern : 0;
}

void core_blocks_project_reset(void)
{
    fill(s_dir, 0, DIR_DATA_SIZE);
    s_saved_count = 0;
    s_has_dir = 0;
    s_block_count = 0;
    s_resolved = 0;
    s_project_ready = 0;
    clear_stage();
    fill(s_checked, 0, sizeof(s_checked));
}

int core_blocks_register(const core_block_t *desc)
{
    uint32_t i;

    if (!desc || !desc->tag || !desc->size || (desc->size % ROW_BYTES))
        return 0;
    for (i = 0; i < s_linked_count; i++) {
        if (s_linked[i] == desc || s_linked[i]->tag == desc->tag)
            return 1;
    }
    if (s_linked_count >= CORE_BLOCKS_MAX)
        return 0;
    s_linked[s_linked_count++] = desc;
    s_resolved = 0;
    fill(s_checked, 0, sizeof(s_checked));
    return 1;
}

void core_blocks_storage_changed(void)
{
    s_resolved = 0;
    fill(s_checked, 0, sizeof(s_checked));
}

void core_blocks_pattern_reserve(void *pattern)
{
    uint32_t *bitmap;
    uint32_t first;
    uint32_t word;

    if (!in_pattern_array(pattern))
        return;
    resolve();
    first = first_active_off();
    if (first >= TAIL_END_OFF)
        return;
    first = (first - ROW_POOL_OFF) / ROW_BYTES;
    bitmap = (uint32_t *)((uint8_t *)pattern + BITMAP_OFF);
    word = first / 32u;
    bitmap[word] &= (1u << (first % 32u)) - 1u;
    for (word++; word < ROW_COUNT / 32u; word++)
        bitmap[word] = 0;
}

void core_blocks_adopt_tail(void *pattern)
{
    uint8_t *rows;
    int16_t *index;
    int16_t *chain;
    uint32_t *bitmap;
    uint8_t present[CORE_BLOCKS_MAX];
    uint32_t first;
    uint32_t dst = 0;
    uint32_t row;
    uint32_t i;

    if (!in_pattern_array(pattern))
        return;
    resolve();
    first = first_active_off();
    if (first >= TAIL_END_OFF)
        return;
    first = (first - ROW_POOL_OFF) / ROW_BYTES;
    rows = (uint8_t *)pattern + ROW_POOL_OFF;
    index = (int16_t *)(rows + 0xC000u);
    chain = (int16_t *)(rows + 0xD000u);
    bitmap = (uint32_t *)((uint8_t *)pattern + BITMAP_OFF);
    for (i = 0; i < s_block_count; i++) {
        present[i] = (s_block[i].flags & ENTRY_ACTIVE) &&
                     entry_present(&s_block[i], pattern);
    }
    for (row = first; row < ROW_COUNT; row++) {
        uint8_t *src = rows + row * ROW_BYTES;
        uint8_t *to;
        uint32_t row_off = ROW_POOL_OFF + row * ROW_BYTES;
        int protected = 0;
        int key;
        int priority;
        int prev;
        int cur;

        for (i = 0; i < s_block_count; i++) {
            if (!present[i])
                continue;
            if (row_off >= s_block[i].off &&
                row_off < s_block[i].off + s_block[i].size) {
                protected = 1;
                break;
            }
        }
        if (protected)
            continue;
        if (src[0] == 0xFFu)
            continue;
        if (src[0] >= 16u || src[1] >= 128u) {
            fill(src, 0xFFu, ROW_BYTES);
            bitmap[row >> 5] |= 1u << (row & 31u);
            continue;
        }
        while (dst < first) {
            if (rows[dst * ROW_BYTES] == 0xFFu &&
                (bitmap[dst >> 5] & (1u << (dst & 31u))))
                break;
            dst++;
        }
        if (dst >= first)
            return;
        to = rows + dst * ROW_BYTES;
        copy_bytes(to, src, ROW_BYTES);
        fill(src, 0xFFu, ROW_BYTES);
        bitmap[row >> 5] |= 1u << (row & 31u);
        bitmap[dst >> 5] &= ~(1u << (dst & 31u));
        key = (int)to[0] * 128 + to[1];
        priority = (int)(int8_t)to[5];
        cur = (int)index[key];
        prev = -1;
        while (cur >= 0 && cur < (int)ROW_COUNT) {
            if ((int)(int8_t)rows[(uint32_t)cur * ROW_BYTES + 5] > priority)
                break;
            prev = cur;
            cur = (int)chain[(uint32_t)cur];
        }
        chain[dst] = (int16_t)cur;
        if (prev < 0)
            index[key] = (int16_t)dst;
        else
            chain[(uint32_t)prev] = (int16_t)dst;
        dst++;
    }
}

void core_blocks_rebuild_rows(void *pattern)
{
    uint8_t *rows;
    int16_t *index;
    int16_t *chain;
    uint32_t *bitmap;
    uint32_t row;
    uint32_t i;

    if (!in_pattern_array(pattern))
        return;
    resolve();
    if (!has_active())
        return;
    rows = (uint8_t *)pattern + ROW_POOL_OFF;
    index = (int16_t *)((uint8_t *)pattern + ROW_POOL_OFF + 0xC000u);
    chain = (int16_t *)((uint8_t *)pattern + ROW_POOL_OFF + 0xD000u);
    bitmap = (uint32_t *)((uint8_t *)pattern + BITMAP_OFF);
    fill((uint8_t *)index, 0xFFu, 0x1000u);
    fill((uint8_t *)chain, 0xFFu, 0x4000u);
    fill((uint8_t *)bitmap, 0xFFu, 0x400u);
    for (row = 0; row < ROW_COUNT; row++) {
        uint8_t *src = rows + row * ROW_BYTES;
        uint32_t row_off = ROW_POOL_OFF + row * ROW_BYTES;
        int protected = 0;
        int key;
        int priority;
        int prev;
        int cur;

        for (i = 0; i < s_block_count; i++) {
            if (!(s_block[i].flags & ENTRY_ACTIVE))
                continue;
            if (row_off >= s_block[i].off &&
                row_off < s_block[i].off + s_block[i].size) {
                protected = 1;
                break;
            }
        }
        if (protected) {
            bitmap[row >> 5] &= ~(1u << (row & 31u));
            continue;
        }
        if (src[0] == 0xFFu)
            continue;
        if (src[0] >= 16u || src[1] >= 128u) {
            fill(src, 0xFFu, ROW_BYTES);
            continue;
        }
        bitmap[row >> 5] &= ~(1u << (row & 31u));
        key = (int)src[0] * 128 + src[1];
        priority = (int)(int8_t)src[5];
        cur = (int)index[key];
        prev = -1;
        while (cur >= 0 && cur < (int)ROW_COUNT) {
            if ((int)(int8_t)rows[(uint32_t)cur * ROW_BYTES + 5] > priority)
                break;
            prev = cur;
            cur = (int)chain[(uint32_t)cur];
        }
        chain[row] = (int16_t)cur;
        if (prev < 0)
            index[key] = (int16_t)row;
        else
            chain[(uint32_t)prev] = (int16_t)row;
    }
}

void core_blocks_pattern_init(void *pattern)
{
    uint32_t i;

    if (!in_pattern_array(pattern) || s_stage_pattern)
        return;
    resolve();
    if (!has_active())
        return;
    core_blocks_adopt_tail(pattern);
    for (i = 0; i < s_block_count; i++) {
        block_entry *e = &s_block[i];
        uint8_t *b;

        if (!(e->flags & ENTRY_ACTIVE) || !e->desc)
            continue;
        if (e->desc->enabled && !e->desc->enabled())
            continue;
        b = (uint8_t *)pattern + e->off;
        if (e->desc->init)
            e->desc->init(pattern, b);
        if (e->desc->commit)
            e->desc->commit(pattern, b);
    }
    core_blocks_pattern_reserve(pattern);
    clear_checked(pattern);
    poc_mram_mark();
}

void core_blocks_pattern_ready(void *pattern)
{
    uint32_t i;
    int complete = 1;

    if (!in_pattern_array(pattern) || s_stage_pattern)
        return;
    resolve();
    if (!has_active())
        return;
    if (is_checked(pattern)) {
        complete = 1;
        for (i = 0; i < s_block_count; i++) {
            block_entry *e = &s_block[i];

            if (!(e->flags & ENTRY_ACTIVE) || !e->desc ||
                !e->desc->header_ok)
                continue;
            if (!e->desc->header_ok(pattern, (uint8_t *)pattern + e->off)) {
                complete = 0;
                break;
            }
        }
        if (complete)
            return;
    }
    clear_checked(pattern);
    core_blocks_adopt_tail(pattern);
    core_blocks_pattern_reserve(pattern);
    complete = 1;
    for (i = 0; i < s_block_count; i++) {
        block_entry *e = &s_block[i];
        uint8_t *b;

        if (!(e->flags & ENTRY_ACTIVE) || !e->desc)
            continue;
        b = (uint8_t *)pattern + e->off;
        if (e->desc->valid && e->desc->valid(pattern, b))
            continue;
        if (e->desc->enabled && !e->desc->enabled()) {
            complete = 0;
            continue;
        }
        if (e->desc->init)
            e->desc->init(pattern, b);
        if (e->desc->commit)
            e->desc->commit(pattern, b);
    }
    if (complete)
        set_checked(pattern);
}

void core_blocks_tick(void *ctrl)
{
    void *pattern = ACTIVE_PATTERN;

    (void)ctrl;
    if (!s_project_ready || !in_pattern_array(pattern))
        return;
    core_blocks_pattern_ready(pattern);
}

void core_blocks_init_all(void)
{
    uint8_t *p = (uint8_t *)(uintptr_t)ASQ_FW_PATTERNS;
    uint32_t stride = (uint32_t)(uintptr_t)ASQ_FW_PATTERN_SIZE;
    uint32_t i;

    resolve();
    if (!stride)
        return;
    if (has_active()) {
        for (i = 0; i < PATTERN_COUNT; i++, p += stride)
            core_blocks_pattern_ready(p);
    }
    /* The created hook runs after all 128 stock patterns exist. Only now may
     * the per-tick fallback touch the active pattern. */
    s_project_ready = 1;
}

void core_blocks_commit(void *pattern, uint32_t tag)
{
    int index;

    if (!in_pattern_array(pattern))
        return;
    resolve();
    index = find_entry(tag);
    if (index < 0 || !s_block[index].desc)
        return;
    if (s_block[index].desc->commit)
        s_block[index].desc->commit(pattern,
                                    (uint8_t *)pattern + s_block[index].off);
    else
        poc_mram_mark();
}

void core_blocks_loader_pre(void *step_data)
{
    uint8_t *pattern;
    uint32_t base;
    uint32_t end;
    uint32_t i;

    if (!step_data) {
        clear_stage();
        return;
    }
    pattern = (uint8_t *)step_data - ROW_POOL_OFF;
    if (!in_pattern_array(pattern)) {
        clear_stage();
        return;
    }
    resolve();
    if (!has_active()) {
        clear_stage();
        return;
    }
    base = first_active_off();
    if (base >= TAIL_END_OFF)
        return;
    end = base;
    for (i = 0; i < s_block_count; i++) {
        if ((s_block[i].flags & ENTRY_ACTIVE) &&
            s_block[i].off + s_block[i].size > end)
            end = s_block[i].off + s_block[i].size;
    }
    clear_stage();
    s_stage_pattern = pattern;
    s_stage_base = base;
    s_stage_end = end;
    if (end - base > STAGE_MAX) {
        /* Too large to stage: keep the stock builder away from the block
         * bytes and let the ready path reinitialize the blocks. */
        s_stage_end = base;
    } else {
        for (i = 0; i < s_block_count; i++) {
            block_entry *e = &s_block[i];

            if (!(e->flags & ENTRY_ACTIVE))
                continue;
            if (!entry_present(e, pattern))
                continue;
            copy_bytes(s_stage + (e->off - base), pattern + e->off, e->size);
            s_stage_used[i] = 1;
        }
    }
    core_blocks_adopt_tail(pattern);
    fill((uint8_t *)step_data + (base - ROW_POOL_OFF), 0xFFu,
         TAIL_END_OFF - base);
}

void core_blocks_loader_post(void *step_data, uint32_t verdict)
{
    uint8_t *pattern;
    uint32_t i;

    if (!step_data) {
        clear_stage();
        return;
    }
    pattern = (uint8_t *)step_data - ROW_POOL_OFF;
    if (!in_pattern_array(pattern) || !verdict) {
        clear_stage();
        return;
    }
    if (s_stage_pattern != pattern) {
        clear_stage();
        return;
    }
    if (s_stage_end > s_stage_base) {
        for (i = 0; i < s_block_count; i++) {
            block_entry *e = &s_block[i];

            if (!s_stage_used[i])
                continue;
            copy_bytes(pattern + e->off, s_stage + (e->off - s_stage_base),
                       e->size);
        }
    }
    clear_stage();
    clear_checked(pattern);
    core_blocks_pattern_ready(pattern);
}

/* ---- project-level directory -------------------------------------------- */

static int saved_overlaps(uint32_t off, uint32_t size)
{
    uint32_t i;

    for (i = 0; i < s_saved_count; i++) {
        if (off < s_saved[i].off + s_saved[i].size &&
            s_saved[i].off < off + size)
            return 1;
    }
    return 0;
}

static void blocks_dir_loaded(int found)
{
    uint32_t count;
    uint32_t i;
    uint8_t *p;

    s_has_dir = 0;
    s_saved_count = 0;
    s_resolved = 0;
    if (!found)
        return;
    if (get32(s_dir) != DIR_MAGIC)
        return;
    if (((uint32_t)s_dir[4] << 8 | s_dir[5]) != DIR_VERSION)
        return;
    count = s_dir[6];
    if (count > CORE_BLOCKS_MAX)
        count = CORE_BLOCKS_MAX;
    p = s_dir + 8;
    for (i = 0; i < count; i++, p += DIR_ENTRY_SIZE) {
        block_entry e;

        e.tag = get32(p);
        e.off = get16(p + 4);
        e.size = get16(p + 6);
        e.version = get16(p + 8);
        e.flags = get16(p + 10);
        e.desc = 0;
        if (!entry_valid(&e))
            continue;
        if (saved_overlaps(e.off, e.size))
            continue;
        s_saved[s_saved_count++] = e;
    }
    s_has_dir = 1;
}

/* The RAM copy core's project-data block saves. It is refreshed whenever the
 * registry resolves, so it is current before the stock project writer runs. */
static void dir_serialize(void)
{
    uint32_t i;
    uint32_t count = 0;
    uint8_t *p;

    fill(s_dir, 0, DIR_DATA_SIZE);
    put32(s_dir, DIR_MAGIC);
    s_dir[4] = 0;
    s_dir[5] = (uint8_t)DIR_VERSION;
    p = s_dir + 8;
    for (i = 0; i < s_block_count && count < CORE_BLOCKS_MAX; i++) {
        block_entry *e = &s_block[i];

        if (!(e->flags & ENTRY_ACTIVE) && !(e->flags & ENTRY_PERSISTED))
            continue;
        if (e->off > 0xFFFFu || e->size > 0xFFFFu)
            continue;
        put32(p, e->tag);
        put16(p + 4, (uint16_t)e->off);
        put16(p + 6, (uint16_t)e->size);
        put16(p + 8, e->version);
        put16(p + 10, e->flags);
        p += DIR_ENTRY_SIZE;
        count++;
    }
    s_dir[6] = (uint8_t)count;
}

/* Contributed to core_projdata from base.json. */
const core_projdata_t core_blocks_projdata = {
    { 'B', 'D', 'I', 'R' },
    DIR_DATA_SIZE,
    s_dir,
    blocks_dir_loaded,
};
