/* Opcode tables used by the recompiler's decoder and block emitter. */
#ifndef Z80_TABLES_H
#define Z80_TABLES_H
#include <stdint.h>

enum { F_NONE, F_JP, F_JR, F_CALL, F_RST, F_RET, F_JPIND, F_END };
enum { L_NONE, L_N, L_NN, L_D, L_DN };

typedef struct {
    uint8_t valid, layout, nops, nops_x, flow, cond, writes, m1;
    const char *name, *tmpl;
} ZOp;

extern const ZOp zt_base[256], zt_cb[256], zt_ed[256], zt_dd[256], zt_fd[256], zt_ddcb[256], zt_fdcb[256];

/* decoded instruction */
typedef struct {
    uint16_t addr, next;
    uint8_t len;
    const ZOp *op;
    int n, nn, d;
    int target;    /* static branch target or -1 */
} ZIns;

/* fetch(addr) returns the byte at addr in the code image being decoded */
int z80_decode(uint8_t (*fetch)(void *, uint16_t), void *ctx, uint16_t addr, ZIns *out);
#endif
