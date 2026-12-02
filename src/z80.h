/* Z80 CPU state and ALU helpers shared by the interpreter and by
   recompiled blocks. Timing is counted in CPC "NOP" units (1 us). */
#ifndef Z80_H
#define Z80_H
#include <stdint.h>

extern uint8_t rA, rF, rB, rC, rD, rE, rH, rL, rI, rR;
extern uint8_t xA, xF, xB, xC, xD, xE, xH, xL;
extern uint16_t rIX, rIY, rSP, pc;
extern uint8_t iff1, iff2, im_mode, halted, ei_delay;
extern uint64_t cyc, ev_cyc;
extern uint8_t sz[256], szp[256];

/* memory: 4 windows of 16K. Reads may come from ROM; writes always go to
   RAM. 128K of RAM: the main 64K (what the screen shows) plus a 64K
   expansion banked in the 6128 / DK'tronics way. */
extern uint8_t *rd_map[4], *wr_map[4];
extern uint8_t ram[131072];
extern uint32_t pgen[256];
#define RD(a) (rd_map[(uint16_t)(a) >> 14][(uint16_t)(a) & 0x3FFF])
#define WR(a, v) do { uint16_t _a = (uint16_t)(a); wr_map[_a >> 14][_a & 0x3FFF] = (uint8_t)(v); pgen[_a >> 8]++; } while (0)
static inline uint16_t RD16(uint16_t a) { return (uint16_t)(RD(a) | (RD((uint16_t)(a + 1)) << 8)); }
#define WR16(a, v) do { uint16_t _w = (uint16_t)(v), _b = (uint16_t)(a); WR(_b, _w & 0xff); WR(_b + 1, _w >> 8); } while (0)
#define PUSH16(v) do { uint16_t _p = (uint16_t)(v); rSP -= 2; WR16(rSP, _p); } while (0)
static inline uint16_t POP16(void) { uint16_t v = RD16(rSP); rSP += 2; return v; }

uint8_t io_in(uint16_t port);
void io_out(uint16_t port, uint8_t v);

#define FS 0x80
#define FZ 0x40
#define FY 0x20
#define FH 0x10
#define FX 0x08
#define FP 0x04
#define FN 0x02
#define FC 0x01

#define BC ((uint16_t)((rB << 8) | rC))
#define DE ((uint16_t)((rD << 8) | rE))
#define HL ((uint16_t)((rH << 8) | rL))
#define AF ((uint16_t)((rA << 8) | rF))
#define SETBC(v) do { uint16_t _v = (uint16_t)(v); rB = (uint8_t)(_v >> 8); rC = (uint8_t)_v; } while (0)
#define SETDE(v) do { uint16_t _v = (uint16_t)(v); rD = (uint8_t)(_v >> 8); rE = (uint8_t)_v; } while (0)
#define SETHL(v) do { uint16_t _v = (uint16_t)(v); rH = (uint8_t)(_v >> 8); rL = (uint8_t)_v; } while (0)
#define SETAF(v) do { uint16_t _v = (uint16_t)(v); rA = (uint8_t)(_v >> 8); rF = (uint8_t)_v; } while (0)
/* R (refresh) counts opcode fetches; kept as a plain counter added to the
   last value written, which is cheaper than updating R on every fetch */
extern uint32_t m1cnt;
#define R_ADD(n) (m1cnt += (n))
#define R_VALUE() ((uint8_t)((rR & 0x80) | ((rR + m1cnt) & 0x7F)))

static inline void add8(uint8_t v, int c) {
    unsigned r = rA + v + (c ? 1 : 0);
    rF = (uint8_t)(sz[r & 0xff] | ((r >> 8) & 1) | ((rA ^ v ^ r) & FH) | (((rA ^ ~v) & (rA ^ r) & 0x80) ? FP : 0));
    rA = (uint8_t)r;
}
static inline uint8_t sub8r(uint8_t v, int c) {
    unsigned r = (unsigned)rA - v - (c ? 1 : 0);
    rF = (uint8_t)(sz[r & 0xff] | ((r >> 8) & 1) | FN | ((rA ^ v ^ r) & FH) | (((rA ^ v) & (rA ^ r) & 0x80) ? FP : 0));
    return (uint8_t)r;
}
static inline void sub8(uint8_t v, int c) { rA = sub8r(v, c); }
static inline void cp8(uint8_t v) { sub8r(v, 0); rF = (uint8_t)((rF & ~(FX | FY)) | (v & (FX | FY))); }
static inline void and8(uint8_t v) { rA &= v; rF = szp[rA] | FH; }
static inline void or8(uint8_t v) { rA |= v; rF = szp[rA]; }
static inline void xor8(uint8_t v) { rA ^= v; rF = szp[rA]; }
static inline uint8_t inc8(uint8_t v) {
    uint8_t r = (uint8_t)(v + 1);
    rF = (uint8_t)((rF & FC) | sz[r] | ((r & 0xf) == 0 ? FH : 0) | (r == 0x80 ? FP : 0));
    return r;
}
static inline uint8_t dec8(uint8_t v) {
    uint8_t r = (uint8_t)(v - 1);
    rF = (uint8_t)((rF & FC) | FN | sz[r] | ((r & 0xf) == 0xf ? FH : 0) | (r == 0x7f ? FP : 0));
    return r;
}
static inline uint16_t add16(uint16_t a, uint16_t b) {
    uint32_t r = (uint32_t)a + b;
    rF = (uint8_t)((rF & (FS | FZ | FP)) | ((r >> 16) & 1) | (((a ^ b ^ r) >> 8) & FH) | ((r >> 8) & (FX | FY)));
    return (uint16_t)r;
}
static inline uint16_t adc16(uint16_t a, uint16_t b) {
    uint32_t r = (uint32_t)a + b + (rF & FC);
    rF = (uint8_t)(((r >> 8) & (FS | FX | FY)) | ((r & 0xffff) ? 0 : FZ) | (((a ^ b ^ r) >> 8) & FH) |
         (((a ^ ~b) & (a ^ r) & 0x8000) ? FP : 0) | ((r >> 16) & 1));
    return (uint16_t)r;
}
static inline uint16_t sbc16(uint16_t a, uint16_t b) {
    uint32_t r = (uint32_t)a - b - (rF & FC);
    rF = (uint8_t)(((r >> 8) & (FS | FX | FY)) | ((r & 0xffff) ? 0 : FZ) | (((a ^ b ^ r) >> 8) & FH) |
         (((a ^ b) & (a ^ r) & 0x8000) ? FP : 0) | ((r >> 16) & 1) | FN);
    return (uint16_t)r;
}
#define KEEP_SZP (FS | FZ | FP)
static inline void rlca(void) { rA = (uint8_t)((rA << 1) | (rA >> 7)); rF = (uint8_t)((rF & KEEP_SZP) | (rA & (FC | FX | FY))); }
static inline void rrca(void) { uint8_t c = rA & 1; rA = (uint8_t)((rA >> 1) | (c << 7)); rF = (uint8_t)((rF & KEEP_SZP) | c | (rA & (FX | FY))); }
static inline void rla(void) { uint8_t c = rA >> 7; rA = (uint8_t)((rA << 1) | (rF & FC)); rF = (uint8_t)((rF & KEEP_SZP) | c | (rA & (FX | FY))); }
static inline void rra(void) { uint8_t c = rA & 1; rA = (uint8_t)((rA >> 1) | ((rF & FC) << 7)); rF = (uint8_t)((rF & KEEP_SZP) | c | (rA & (FX | FY))); }
static inline void cpl(void) { rA = (uint8_t)~rA; rF = (uint8_t)((rF & (FS | FZ | FP | FC)) | FH | FN | (rA & (FX | FY))); }
static inline void scf(void) { rF = (uint8_t)((rF & KEEP_SZP) | FC | (rA & (FX | FY))); }
static inline void ccf(void) { rF = (uint8_t)((rF & KEEP_SZP) | ((rF & FC) ? FH : FC) | (rA & (FX | FY))); }
static inline void daa(void) {
    uint8_t a = rA, corr = 0, c = rF & FC, h;
    if ((rF & FH) || (a & 0x0f) > 9) corr |= 0x06;
    if (c || a > 0x99) { corr |= 0x60; c = FC; }
    if (rF & FN) { h = ((rF & FH) && (a & 0x0f) < 6) ? FH : 0; rA = (uint8_t)(a - corr); }
    else { h = ((a & 0x0f) > 9) ? FH : 0; rA = (uint8_t)(a + corr); }
    rF = (uint8_t)((rF & FN) | h | szp[rA] | c);
}
static inline void neg(void) { uint8_t v = rA; rA = 0; sub8(v, 0); }
#define ROTF(r, c) (rF = (uint8_t)(szp[(uint8_t)(r)] | (c)))
static inline uint8_t rot0(uint8_t v) { uint8_t c = v >> 7; uint8_t r = (uint8_t)((v << 1) | c); ROTF(r, c); return r; }
static inline uint8_t rot1(uint8_t v) { uint8_t c = v & 1; uint8_t r = (uint8_t)((v >> 1) | (c << 7)); ROTF(r, c); return r; }
static inline uint8_t rot2(uint8_t v) { uint8_t c = v >> 7; uint8_t r = (uint8_t)((v << 1) | (rF & FC)); ROTF(r, c); return r; }
static inline uint8_t rot3(uint8_t v) { uint8_t c = v & 1; uint8_t r = (uint8_t)((v >> 1) | ((rF & FC) << 7)); ROTF(r, c); return r; }
static inline uint8_t rot4(uint8_t v) { uint8_t c = v >> 7; uint8_t r = (uint8_t)(v << 1); ROTF(r, c); return r; }
static inline uint8_t rot5(uint8_t v) { uint8_t c = v & 1; uint8_t r = (uint8_t)((v >> 1) | (v & 0x80)); ROTF(r, c); return r; }
static inline uint8_t rot6(uint8_t v) { uint8_t c = v >> 7; uint8_t r = (uint8_t)((v << 1) | 1); ROTF(r, c); return r; }
static inline uint8_t rot7(uint8_t v) { uint8_t c = v & 1; uint8_t r = (uint8_t)(v >> 1); ROTF(r, c); return r; }
static inline void bit_(int n, uint8_t v, uint8_t xy) {
    rF = (uint8_t)((rF & FC) | FH | ((v & (1 << n)) ? 0 : (FZ | FP)) | ((n == 7 && (v & 0x80)) ? FS : 0) | (xy & (FX | FY)));
}
static inline void ldi_(void) {
    uint8_t v = RD(HL); WR(DE, v); SETDE(DE + 1); SETHL(HL + 1); SETBC(BC - 1);
    uint8_t n = (uint8_t)(v + rA);
    rF = (uint8_t)((rF & (FS | FZ | FC)) | (BC ? FP : 0) | (n & FX) | ((n << 4) & FY));
}
static inline void ldd_(void) {
    uint8_t v = RD(HL); WR(DE, v); SETDE(DE - 1); SETHL(HL - 1); SETBC(BC - 1);
    uint8_t n = (uint8_t)(v + rA);
    rF = (uint8_t)((rF & (FS | FZ | FC)) | (BC ? FP : 0) | (n & FX) | ((n << 4) & FY));
}
static inline void cpi_(int dir) {
    uint8_t v = RD(HL); uint8_t r = (uint8_t)(rA - v);
    SETHL(HL + dir); SETBC(BC - 1);
    rF = (uint8_t)((rF & FC) | FN | (sz[r] & (FS | FZ)) | ((rA ^ v ^ r) & FH) | (BC ? FP : 0));
}
static inline void ini_(int dir) {
    uint8_t v = io_in(BC); WR(HL, v); SETHL(HL + dir); rB = (uint8_t)(rB - 1);
    rF = (uint8_t)((sz[rB] & (FS | FZ | FX | FY)) | FN);
}
static inline void outi_(int dir) {
    uint8_t v = RD(HL); rB = (uint8_t)(rB - 1); io_out(BC, v); SETHL(HL + dir);
    rF = (uint8_t)((sz[rB] & (FS | FZ | FX | FY)) | FN);
}
static inline void rrd_(void) {
    uint8_t m = RD(HL);
    WR(HL, (uint8_t)((rA << 4) | (m >> 4)));
    rA = (uint8_t)((rA & 0xF0) | (m & 0x0F));
    rF = (uint8_t)((rF & FC) | szp[rA]);
}
static inline void rld_(void) {
    uint8_t m = RD(HL);
    WR(HL, (uint8_t)((m << 4) | (rA & 0x0F)));
    rA = (uint8_t)((rA & 0xF0) | (m >> 4));
    rF = (uint8_t)((rF & FC) | szp[rA]);
}
void z80_init_tables(void);
void z80_reset(void);
void interp_one(void);
#endif
