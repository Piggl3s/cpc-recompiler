/* CDT / TZX tape images converted to a list of level segments and played
   back while the cassette motor runs. Timings are TZX T-states (3.5 MHz). */
#include "cpc.h"
#include <stdlib.h>
#include <string.h>

static uint32_t *seg_len; static uint8_t *seg_lvl;
static size_t nseg, cap;
static int level;
static size_t pos; static double left;   /* T-states left in current segment */
static uint64_t last_us; static int playing_inited;

static void add(uint32_t len, int lvl) {
    if (!len) return;
    if (nseg == cap) {
        cap = cap ? cap * 2 : 65536;
        seg_len = (uint32_t *)realloc(seg_len, cap * sizeof *seg_len);
        seg_lvl = (uint8_t *)realloc(seg_lvl, cap);
    }
    seg_len[nseg] = len; seg_lvl[nseg] = (uint8_t)lvl; nseg++;
}
static void pulse(uint32_t len) { level ^= 1; add(len, level); }
static void pause_ms(uint32_t ms) {
    if (!ms) return;
    pulse(3500);                     /* finish the last edge */
    level = 0; add(ms * 3500, 0);
}
static void data_bits(const uint8_t *d, size_t n, int lastbits, uint32_t zero, uint32_t one) {
    for (size_t i = 0; i < n; i++) {
        int bits = (i == n - 1) ? lastbits : 8;
        for (int b = 0; b < bits; b++) {
            uint32_t l = (d[i] & (0x80 >> b)) ? one : zero;
            pulse(l); pulse(l);
        }
    }
}
static uint32_t r16(const uint8_t *p) { return p[0] | (p[1] << 8); }
static uint32_t r24(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16); }
static uint32_t r32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }

int tape_insert(const uint8_t *d, size_t len) {
    nseg = 0; level = 0;
    if (len < 10 || memcmp(d, "ZXTape!\x1A", 8)) return 0;
    add(3500 * 2000, 0);   /* 2 s lead-in while the motor spins up */
    size_t p = 10;
    size_t loop_start = 0; int loop_count = 0;
    while (p < len) {
        uint8_t id = d[p++];
        const uint8_t *b = d + p;
        size_t need = 0;
        switch (id) {
        case 0x10: {
            uint32_t ps = r16(b), n = r16(b + 2);
            int hdr = n && b[4] < 128;
            for (uint32_t i = 0; i < (hdr ? 8063u : 3223u); i++) pulse(2168);
            pulse(667); pulse(735);
            data_bits(b + 4, n, 8, 855, 1710);
            pause_ms(ps); need = 4 + n; break; }
        case 0x11: {
            uint32_t pil = r16(b), s1 = r16(b + 2), s2 = r16(b + 4), z = r16(b + 6), o = r16(b + 8), pc = r16(b + 10);
            int ub = b[12]; uint32_t ps = r16(b + 13), n = r24(b + 15);
            for (uint32_t i = 0; i < pc; i++) pulse(pil);
            pulse(s1); pulse(s2);
            data_bits(b + 18, n, ub ? ub : 8, z, o);
            pause_ms(ps); need = 18 + n; break; }
        case 0x12: { uint32_t l = r16(b), c = r16(b + 2); for (uint32_t i = 0; i < c; i++) pulse(l); need = 4; break; }
        case 0x13: { int c = b[0]; for (int i = 0; i < c; i++) pulse(r16(b + 1 + i * 2)); need = 1 + (size_t)c * 2; break; }
        case 0x14: {
            uint32_t z = r16(b), o = r16(b + 2); int ub = b[4]; uint32_t ps = r16(b + 5), n = r24(b + 7);
            data_bits(b + 10, n, ub ? ub : 8, z, o); pause_ms(ps); need = 10 + n; break; }
        case 0x15: {
            uint32_t ts = r16(b), ps = r16(b + 2); int ub = b[4]; uint32_t n = r24(b + 5);
            for (uint32_t i = 0; i < n; i++) {
                int bits = (i == n - 1) ? (ub ? ub : 8) : 8;
                for (int k = 0; k < bits; k++) { level = (b[8 + i] >> (7 - k)) & 1; add(ts, level); }
            }
            pause_ms(ps); need = 8 + n; break; }
        case 0x18: case 0x19: need = 4 + r32(b); break;
        case 0x20: { uint32_t ps = r16(b); if (ps) pause_ms(ps); else { level = 0; add(3500 * 2000, 0); } need = 2; break; }
        case 0x21: need = 1 + b[0]; break;
        case 0x22: need = 0; break;
        case 0x23: need = 2; break;
        case 0x24: loop_count = (int)r16(b); need = 2; loop_start = p + 2; break;
        case 0x25: if (loop_count > 1) { loop_count--; p = loop_start; continue; } need = 0; break;
        case 0x26: need = 1 + r16(b) * 2; break;
        case 0x27: need = 0; break;
        case 0x28: need = 2 + r16(b); break;
        case 0x2A: need = 4; break;
        case 0x2B: level = b[4] & 1; need = 5; break;
        case 0x30: need = 1 + b[0]; break;
        case 0x31: need = 2 + b[1]; break;
        case 0x32: need = 2 + r16(b); break;
        case 0x33: need = 1 + b[0] * 3; break;
        case 0x35: need = 20 + r32(b + 16); break;
        case 0x5A: need = 9; break;
        default: need = 4 + r32(b); break;   /* unknown: TZX extension rule */
        }
        p += need;
    }
    tape_reset();
    return nseg > 0;
}
void tape_reset(void) { pos = 0; left = nseg ? seg_len[0] : 0; playing_inited = 0; }
int tape_level(uint64_t now_us, int motor) {
    if (!playing_inited) { last_us = now_us; playing_inited = 1; }
    if (motor && pos < nseg) {
        double t = (double)(now_us - last_us) * 3.5;
        while (t > 0 && pos < nseg) {
            if (t < left) { left -= t; t = 0; }
            else { t -= left; pos++; if (pos < nseg) left = seg_len[pos]; }
        }
    }
    last_us = now_us;
    return pos < nseg ? seg_lvl[pos] : 0;
}
int tape_progress_permille(void) { return nseg ? (int)(pos * 1000 / nseg) : 0; }
