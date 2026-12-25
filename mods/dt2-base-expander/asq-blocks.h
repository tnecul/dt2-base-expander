/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Base Expander: per-pattern block registry ABI.
 *
 * A feature module owns its block layout and callbacks. The base owns the
 * reserved tail, the offset allocation, adoption of stock rows, the bitmap
 * reservation, the pattern-loader staging and the note-pool mirror mark.
 *
 * A feature module registers its descriptor at runtime with
 * core_blocks_register(); the base owns its own descriptors internally. The
 * module never writes the final pattern offset.
 */
#ifndef ASQ_BLOCKS_H
#define ASQ_BLOCKS_H

#include <stdint.h>

#define CORE_BLOCK_TAG(a, b, c, d) \
    (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | \
     ((uint32_t)(c) << 8) | (uint32_t)(d))

#define CORE_BLOCKS_MAX 8u

typedef struct {
    uint32_t tag;          /* big-endian fourcc, for example 'ASQ1' */
    uint32_t size;         /* bytes in the pattern, a multiple of 6 */
    uint16_t version;      /* block format version */
    uint16_t header_size;  /* fixed header bytes */
    uint32_t legacy_off;   /* pattern-relative; 0 lets the base allocate */
    uint8_t  order;        /* stable allocation order */
    uint8_t  flags;
    void (*init)(void *pattern, uint8_t *block);
    int  (*valid)(const void *pattern, const uint8_t *block);
    int  (*header_ok)(const void *pattern, const uint8_t *block);
    void (*commit)(void *pattern, uint8_t *block);
    int  (*enabled)(void);
} core_block_t;

/* Register a module-owned descriptor before its storage is enabled. The
 * module calls this from its boot path; repeated calls are harmless. Returns
 * nonzero when accepted. */
int core_blocks_register(const core_block_t *desc);

/* A resolved active block, or 0. The returned pointer is inside the pattern. */
uint8_t *core_block_get(void *pattern, uint32_t tag);
const uint8_t *core_block_get_const(const void *pattern, uint32_t tag);
uint32_t core_block_offset(uint32_t tag);

/* The live active pattern, or 0 when the stock pointer is outside the pattern
 * array. Feature modules use this instead of reading the stock address. */
void *core_active_pattern(void);

/* Project lifecycle. */
void core_blocks_project_reset(void);
void core_blocks_storage_changed(void);

/* Per-pattern lifecycle. */
void core_blocks_tick(void *ctrl);
void core_blocks_pattern_init(void *pattern);
void core_blocks_pattern_ready(void *pattern);
void core_blocks_init_all(void);
void core_blocks_pattern_reserve(void *pattern);
void core_blocks_adopt_tail(void *pattern);
void core_blocks_rebuild_rows(void *pattern);
void core_blocks_commit(void *pattern, uint32_t tag);

/* Stock pattern-loader trampoline. */
void core_blocks_loader_pre(void *step_data);
void core_blocks_loader_post(void *step_data, uint32_t verdict);

#endif
