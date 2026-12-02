/* Z80 state, flag tables, reset, and the shared decoder. */
#include "z80.h"
#include "z80_tables.h"

uint8_t rA, rF, rB, rC, rD, rE, rH, rL, rI, rR;
uint8_t xA, xF, xB, xC, xD, xE, xH, xL;
uint16_t rIX, rIY, rSP, pc;
uint8_t iff1, iff2, im_mode, halted, ei_delay;
uint32_t m1cnt;
uint64_t cyc, ev_cyc;
uint8_t sz[256], szp[256];

void z80_init_tables(void) {
    for (int i = 0; i < 256; i++) {
        int p = 1;
        for (int b = 0; b < 8; b++) p ^= (i >> b) & 1;
        sz[i] = (uint8_t)((i & (FS | FX | FY)) | (i ? 0 : FZ));
        szp[i] = (uint8_t)(sz[i] | (p ? FP : 0));
    }
}
void z80_reset(void) {
    pc = 0; iff1 = iff2 = 0; im_mode = 0; halted = 0; ei_delay = 0;
    rI = rR = 0; m1cnt = 0; rSP = 0xFFFF; rA = rF = 0xFF;
}

int z80_decode(uint8_t (*fetch)(void *, uint16_t), void *ctx, uint16_t addr, ZIns *o) {
    uint16_t p = addr;
    uint8_t b = fetch(ctx, p++);
    const ZOp *t = 0;
    int ddcb = 0;
    if (b == 0xCB) { t = &zt_cb[fetch(ctx, p++)]; }
    else if (b == 0xED) { t = &zt_ed[fetch(ctx, p++)]; }
    else if (b == 0xDD || b == 0xFD) {
        uint8_t n2 = fetch(ctx, p);
        if (n2 == 0xCB) {
            int8_t d = (int8_t)fetch(ctx, (uint16_t)(p + 1));
            uint8_t op = fetch(ctx, (uint16_t)(p + 2));
            t = b == 0xDD ? &zt_ddcb[op] : &zt_fdcb[op];
            o->d = d; ddcb = 1; p = (uint16_t)(p + 3);
        } else {
            const ZOp *x = b == 0xDD ? &zt_dd[n2] : &zt_fd[n2];
            if (x->valid) { t = x; p++; }
            else {   /* prefix ignored: a 1-byte, 1-us no-op */
                static const ZOp pfx = {1, L_NONE, 1, 0, F_NONE, 0, 0, 1, "DD/FD (ignored)", ""};
                t = &pfx;
            }
        }
    } else t = &zt_base[b];
    o->addr = addr; o->op = t; o->target = -1;
    if (!ddcb) {
        switch (t->layout) {
        case L_N: o->n = fetch(ctx, p++); break;
        case L_NN: o->nn = fetch(ctx, p) | (fetch(ctx, (uint16_t)(p + 1)) << 8); p = (uint16_t)(p + 2); break;
        case L_D: o->d = (int8_t)fetch(ctx, p++); break;
        case L_DN: o->d = (int8_t)fetch(ctx, p++); o->n = fetch(ctx, p++); break;
        }
    }
    o->next = p; o->len = (uint8_t)(uint16_t)(p - addr);
    switch (t->flow) {
    case F_JP: case F_CALL: o->target = o->nn; break;
    case F_JR: o->target = (uint16_t)(p + o->d); break;
    case F_RST: o->target = b & 0x38; break;
    }
    return o->len;
}
