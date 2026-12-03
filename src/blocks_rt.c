/* Dispatch to recompiled blocks. A block runs only if the memory it would
   execute from is the same source (RAM or a given ROM) and, for RAM, holds
   exactly the bytes the block was compiled from. Otherwise the interpreter
   runs instead. */
#include "blocks_rt.h"
#include "cpc.h"
#include <stdlib.h>
#include <string.h>

typedef struct { const BlockDesc *d; const uint8_t *bytes; uint32_t g0, g1; int8_t ok; int32_t next; } Ent;
static Ent *ent; static int nent;
static int32_t *head;   /* [4][65536] */
uint64_t blk_hits, blk_misses;

static int exec(void) {
    int src = code_source(pc);
    int32_t i = head[src * 65536 + pc];
    while (i >= 0) {
        Ent *e = &ent[i];
        if (src != SRC_RAM) { blk_hits++; e->d->fn(e->d->entry); return 1; }
        uint16_t st = e->d->start;
        uint8_t p0 = (uint8_t)(st >> 8), p1 = (uint8_t)((st + e->d->len - 1) >> 8);
        if (e->ok < 0 || pgen[p0] != e->g0 || pgen[p1] != e->g1) {
            e->ok = (int8_t)(memcmp(rd_map[st >> 14] + (st & 0x3FFF), e->bytes, e->d->len) == 0);
            e->g0 = pgen[p0]; e->g1 = pgen[p1];
        }
        if (e->ok) { blk_hits++; e->d->fn(e->d->entry); return 1; }
        i = e->next;
    }
    blk_misses++;
    return 0;
}

void blocks_init(void) {
    nent = 0;
    for (int p = 0; blk_parts[p]; p++) nent += blk_parts[p]->count;
    if (!nent) return;
    ent = (Ent *)calloc((size_t)nent, sizeof *ent);
    head = (int32_t *)malloc(sizeof(int32_t) * 4 * 65536);
    for (int i = 0; i < 4 * 65536; i++) head[i] = -1;
    int k = 0;
    for (int p = 0; blk_parts[p]; p++)
        for (int j = 0; j < blk_parts[p]->count; j++, k++) {
            const BlockDesc *d = &blk_parts[p]->blocks[j];
            ent[k].d = d; ent[k].bytes = blk_parts[p]->bytes + d->bytes; ent[k].ok = -1;
            int32_t *h = &head[(d->src & 3) * 65536 + d->addr];
            ent[k].next = *h; *h = k;
        }
    block_exec = exec;
}
int blocks_loaded(void) { return nent; }
