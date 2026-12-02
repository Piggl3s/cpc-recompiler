/* Runtime interface for recompiled Z80 blocks. */
#ifndef BLOCKS_RT_H
#define BLOCKS_RT_H
#include <stdint.h>
#include "z80.h"

typedef struct {
    uint16_t addr;
    uint8_t src, len;
    uint32_t bytes;          /* offset into the part's byte pool */
    int entry;               /* instruction index inside the block function */
    void (*fn)(int);
} BlockDesc;

typedef struct {
    const BlockDesc *blocks;
    int count;
    const uint8_t *bytes;
} BlockPart;

extern const BlockPart *const blk_parts[];   /* NULL-terminated */

void blocks_init(void);   /* builds the lookup index; installs block_exec */
int blocks_loaded(void);
extern uint64_t blk_hits, blk_misses;

#define Z_JUMP(t) do { pc = (uint16_t)(t); return; } while (0)
#endif
