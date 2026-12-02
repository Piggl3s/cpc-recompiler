/* Amstrad CPC 464: memory, Gate Array, CRTC (HD6845 type 0 style), PPI 8255,
   AY-3-8912, keyboard, interrupts, video output and the CPU run loop. */
#include "cpc.h"
#include "z80.h"
#include <string.h>
#ifdef IRQ_DEBUG
#include <stdio.h>
#endif

uint8_t ram[131072];
uint8_t *rd_map[4], *wr_map[4];
uint32_t pgen[256];
uint32_t fb[FB_W * FB_H];
int frame_ready;
uint32_t frame_count;
block_exec_fn block_exec;
trace_fn trace_hook;
const uint8_t *rom_os, *rom_basic, *rom_amsdos;

/* ---------------- Gate Array ---------------- */
static uint8_t ga_pen, ga_ink[17], ga_mode_req, ga_mode, ga_rom_cfg = 0, upper_sel, ram_cfg;
static int ga_r52, ga_irq, ga_vsync_delay;
static const uint32_t hw_palette[32] = {
    0x6E7D6B, 0x6E7B6D, 0x00F36B, 0xF3F36D, 0x00026B, 0xF00268, 0x007868, 0xF37D6B,
    0xF30268, 0xF3F36B, 0xF3F30D, 0xFFF3F9, 0xF30506, 0xF302F4, 0xF37D0D, 0xFA80F9,
    0x000268, 0x02F36B, 0x02F001, 0x0FF3F2, 0x000201, 0x0C02F4, 0x027801, 0x0C7BF4,
    0x690268, 0x71F36B, 0x71F504, 0x71F3F4, 0x6C0201, 0x6C02F2, 0x6E7B01, 0x6E7BF6};

static void update_map(void) {
    /* 128K RAM configurations (Gate Array / PAL function 3) */
    static const uint8_t banks[8][4] = {{0, 1, 2, 3}, {0, 1, 2, 7}, {4, 5, 6, 7}, {0, 3, 2, 7},
                                        {0, 4, 2, 3}, {0, 5, 2, 3}, {0, 6, 2, 3}, {0, 7, 2, 3}};
    for (int i = 0; i < 4; i++) wr_map[i] = rd_map[i] = ram + banks[ram_cfg & 7][i] * 0x4000;
    if (!(ga_rom_cfg & 4)) rd_map[0] = (uint8_t *)rom_os;
    if (ga_rom_cfg & 8) { /* upper ROM disabled: keep RAM */ }
    else if (upper_sel == 7 && rom_amsdos) rd_map[3] = (uint8_t *)rom_amsdos;
    else rd_map[3] = (uint8_t *)rom_basic;
}
int code_source(uint16_t a) {
    uint8_t *p = rd_map[a >> 14];
    if (p == rom_os) return SRC_OS;
    if (p == rom_basic) return SRC_BASIC;
    if (rom_amsdos && p == rom_amsdos) return SRC_AMSDOS;
    return SRC_RAM;
}

/* ---------------- CRTC ---------------- */
static uint8_t crtc_sel, crtc_r[18];
static int hcc, vlc, vcc, vadj_active, vadj_cnt, hsync_cnt, vsync_cnt, in_hsync, in_vsync;
static uint16_t ma_row;
static int beam_x, beam_y;      /* chars since monitor hsync, lines since monitor vsync */
static uint64_t hw_cyc;

/* ---------------- PPI / PSG / keyboard ---------------- */
static uint8_t ppi_a, ppi_c, ppi_ctrl = 0x82;
static uint8_t kbd[10];
static uint8_t psg_sel, psg_reg[16];
static int tape_motor;

/* ---------------- AY-3-8912 ---------------- */
static int ay_tone_cnt[3], ay_tone_out[3], ay_noise_cnt, ay_noise_out = 1, ay_env_cnt, ay_env_step, ay_env_hold;
static uint32_t ay_lfsr = 1;
static double ay_acc;
static uint64_t ay_cyc;
static int16_t *au_out; static int au_n, au_max;
static double au_sum_l, au_sum_r; static int au_sum_n;
static const double ay_level[16] = {0, 0.0106, 0.0150, 0.0222, 0.0320, 0.0466, 0.0665, 0.1039,
                                    0.1237, 0.1986, 0.2803, 0.3548, 0.4702, 0.6030, 0.7530, 1.0};
static int ay_env_vol(void) {
    int shape = psg_reg[13] & 15, s = ay_env_step;   /* 0..31 */
    if (ay_env_hold) {
        int att = (shape & 4) != 0;
        if (shape < 8) return 0;
        if (shape == 8 + 3 || shape == 8 + 5) return att ? 0 : 15;   /* hold patterns */
        if (shape == 8 + 1 || shape == 8 + 7) return att ? 15 : 0;
        return 0;
    }
    int att = (shape & 4) != 0;
    int alt = (shape & 2) != 0;
    int v = s & 15;
    int up = att;
    if (alt && (s & 16)) up = !up;
    return up ? v : 15 - v;
}
static void ay_env_tick(void) {
    int shape = psg_reg[13] & 15;
    if (ay_env_hold) return;
    ay_env_step++;
    if (ay_env_step == 16) {
        if (!(shape & 8) || (shape & 1)) {
            ay_env_hold = 1;
            /* shapes 0-7 and hold shapes end at 0 or at the final level */
            if (!(shape & 8)) { ay_env_step = 15; return; }
            ay_env_step = 15;
        } else if (!(shape & 2)) ay_env_step = 0;
    }
    if (ay_env_step >= 32) ay_env_step = 0;
}
static void ay_step(void) {           /* one tick at 125 kHz (1 MHz / 8) */
    for (int c = 0; c < 3; c++) {
        int per = psg_reg[c * 2] | ((psg_reg[c * 2 + 1] & 15) << 8);
        if (per == 0) per = 1;
        if (++ay_tone_cnt[c] >= per) { ay_tone_cnt[c] = 0; ay_tone_out[c] ^= 1; }
    }
    int np = psg_reg[6] & 31; if (!np) np = 1;
    if (++ay_noise_cnt >= np * 2) {
        ay_noise_cnt = 0;
        ay_noise_out = ay_lfsr & 1;
        ay_lfsr = (ay_lfsr >> 1) | ((((ay_lfsr >> 0) ^ (ay_lfsr >> 3)) & 1) << 16);
    }
    int ep = psg_reg[11] | (psg_reg[12] << 8); if (!ep) ep = 1;
    if (++ay_env_cnt >= ep * 2) { ay_env_cnt = 0; ay_env_tick(); }
    double out[3];
    for (int c = 0; c < 3; c++) {
        int tdis = (psg_reg[7] >> c) & 1, ndis = (psg_reg[7] >> (c + 3)) & 1;
        int on = (ay_tone_out[c] | tdis) & (ay_noise_out | ndis);
        int vr = psg_reg[8 + c];
        int vol = (vr & 16) ? ay_env_vol() : (vr & 15);
        out[c] = on ? ay_level[vol] : 0;
    }
    au_sum_l += out[0] + out[1] * 0.6 + out[2] * 0.2;
    au_sum_r += out[2] + out[1] * 0.6 + out[0] * 0.2;
    au_sum_n++;
}
static void ay_run_to(uint64_t c) {
    /* 125000 Hz internal ticks, 44100 Hz output */
    while (ay_cyc + 8 <= c) {
        ay_cyc += 8;
        ay_step();
        ay_acc += AUDIO_RATE;
        if (ay_acc >= 125000.0) {
            ay_acc -= 125000.0;
            if (au_out && au_n < au_max) {
                double l = au_sum_n ? au_sum_l / au_sum_n : 0, r = au_sum_n ? au_sum_r / au_sum_n : 0;
                au_out[au_n * 2] = (int16_t)(l * 11000);
                au_out[au_n * 2 + 1] = (int16_t)(r * 11000);
                au_n++;
            }
            au_sum_l = au_sum_r = 0; au_sum_n = 0;
        }
    }
}
static void psg_write(uint8_t r, uint8_t v) {
    ay_run_to(cyc);
    r &= 15;
    static const uint8_t mask[16] = {255, 15, 255, 15, 255, 15, 31, 255, 31, 31, 31, 255, 255, 15, 255, 255};
    psg_reg[r] = v & mask[r];
    if (r == 13) { ay_env_step = 0; ay_env_hold = 0; ay_env_cnt = 0; }
}
static uint8_t psg_read(uint8_t r) {
    r &= 15;
    if (r == 14) {   /* port A input: keyboard row */
        int line = ppi_c & 15;
        return line < 10 ? kbd[line] : 0xFF;
    }
    return psg_reg[r];
}
static void psg_function(void) {
    switch (ppi_c >> 6) {
    case 3: psg_sel = ppi_a & 15; break;           /* latch address */
    case 2: psg_write(psg_sel, ppi_a); break;      /* write */
    default: break;                                 /* read handled on port A read */
    }
}

/* ---------------- keyboard ---------------- */
void cpc_key(int key, int down) {
    if (key < 0 || key >= 80) return;
    if (down) kbd[key >> 3] &= (uint8_t)~(1 << (key & 7));
    else kbd[key >> 3] |= (uint8_t)(1 << (key & 7));
}
void cpc_keys_clear(void) { memset(kbd, 0xFF, sizeof kbd); }

/* autotype */
static char at_buf[256];
static int at_pos, at_len, at_timer, at_phase, at_key, at_shift;
static int char_to_key(int ch, int *shift) {
    static const char *row = 0; (void)row;
    *shift = 0;
    if (ch >= 'a' && ch <= 'z') ch -= 32;
    if (ch >= 'A' && ch <= 'Z') {
        static const uint8_t L[26] = {69, 54, 62, 61, 58, 53, 52, 44, 35, 45, 37, 36, 38, 46, 34, 27, 67, 50, 60, 51, 42, 55, 59, 63, 43, 71};
        return L[ch - 'A'];
    }
    if (ch >= '0' && ch <= '9') { static const uint8_t D[10] = {32, 64, 65, 57, 56, 49, 48, 41, 40, 33}; return D[ch - '0']; }
    switch (ch) {
    case '\n': return 18;
    case ' ': return 47;
    case '"': *shift = 1; return 65;
    case '!': *shift = 1; return 64;
    case '|': *shift = 1; return 26;
    case '@': return 26;
    case ':': return 29;
    case '*': *shift = 1; return 29;
    case ';': return 28;
    case '+': *shift = 1; return 28;
    case ',': return 39;
    case '.': return 31;
    case '/': return 30;
    case '?': *shift = 1; return 30;
    case '-': return 25;
    case '=': *shift = 1; return 25;
    case '&': *shift = 1; return 48;
    case '\'': *shift = 1; return 41;
    case '(': *shift = 1; return 40;
    case ')': *shift = 1; return 33;
    case '$': *shift = 1; return 56;
    case '#': *shift = 1; return 57;
    case '%': *shift = 1; return 49;
    case '_': *shift = 1; return 32;
    case '\\': return 22;
    case '^': return 24;
    case '[': return 17;
    case ']': return 19;
    case '<': *shift = 1; return 39;
    case '>': *shift = 1; return 31;
    case '\x01': return 18;   /* RETURN used as "any key" */
    }
    return -1;
}
void cpc_autotype(const char *t) {
    size_t n = strlen(t);
    if (n > sizeof at_buf - 1 - (size_t)at_len) n = sizeof at_buf - 1 - (size_t)at_len;
    memcpy(at_buf + at_len, t, n); at_len += (int)n; at_buf[at_len] = 0;
}
int cpc_autotype_busy(void) { return at_pos < at_len; }
static void autotype_frame(void) {
    if (at_pos >= at_len) return;
    if (at_timer > 0) { at_timer--; return; }
    if (at_phase == 0) {
        int ch = (unsigned char)at_buf[at_pos];
        if (ch == '~') { at_pos++; at_timer = 50; return; }        /* '~' = pause 1 s */
        at_key = char_to_key(ch, &at_shift);
        if (at_key >= 0) { if (at_shift) cpc_key(21, 1); cpc_key(at_key, 1); }
        at_phase = 1; at_timer = 2;
    } else {
        if (at_key >= 0) { cpc_key(at_key, 0); if (at_shift) cpc_key(21, 0); }
        at_phase = 0; at_timer = 2; at_pos++;
    }
}

/* ---------------- video ---------------- */
#define VIS_X0 14   /* first visible char after monitor hsync */
#define VIS_Y0 36   /* first visible line after monitor vsync */
static uint32_t pal_rgb[17];
int dbg_fixed_palette;
static const uint32_t dbg_pal[17]={0x000080,0xFFFF00,0x00FFFF,0xFF0000,0xFFFFFF,0x00FF00,0xFF00FF,0x808080,0x804000,0x008080,0x800080,0x808000,0x0000FF,0xFF8080,0x80FF80,0x8080FF,0x000040};
static void put_char_pixels(void) {
    const uint32_t *pal_rgb_ = dbg_fixed_palette ? dbg_pal : pal_rgb;
    int x = beam_x - VIS_X0, y = beam_y - VIS_Y0;
    if (x < 0 || x >= 48 || y < 0 || y >= 272) return;
    uint32_t *d0 = fb + (y * 2) * FB_W + x * 16, *d1 = d0 + FB_W;
    if (in_hsync || in_vsync) {
        for (int i = 0; i < 16; i++) d0[i] = d1[i] = 0;
        return;
    }
    if (hcc < crtc_r[1] && vcc < crtc_r[6] && !vadj_active) {
        uint16_t ma = (uint16_t)(ma_row + hcc);
        uint16_t a = (uint16_t)(((ma & 0x3000) << 2) | ((vlc & 7) << 11) | ((ma & 0x3FF) << 1));
        for (int k = 0; k < 2; k++) {
            uint8_t v = ram[(uint16_t)(a + k)];
            uint32_t *o0 = d0 + k * 8, *o1 = d1 + k * 8;
            switch (ga_mode) {
            case 0: {
                int p0 = ((v >> 7) & 1) | ((v >> 2) & 2) | ((v >> 3) & 4) | ((v << 2) & 8);
                int p1 = ((v >> 6) & 1) | ((v >> 1) & 2) | ((v >> 2) & 4) | ((v << 3) & 8);
                for (int i = 0; i < 4; i++) { o0[i] = o1[i] = pal_rgb_[p0]; o0[4 + i] = o1[4 + i] = pal_rgb_[p1]; }
                break; }
            case 1:
                for (int n = 0; n < 4; n++) {
                    uint32_t c = pal_rgb_[((v >> (7 - n)) & 1) | (((v >> (3 - n)) & 1) << 1)];
                    o0[n * 2] = o0[n * 2 + 1] = o1[n * 2] = o1[n * 2 + 1] = c;
                }
                break;
            default:
                for (int n = 0; n < 8; n++) o0[n] = o1[n] = pal_rgb_[(v >> (7 - n)) & 1];
                break;
            }
        }
    } else {
        uint32_t c = pal_rgb_[16];
        for (int i = 0; i < 16; i++) d0[i] = d1[i] = c;
    }
}

static void ga_hsync_end(void) {
    ga_r52++;
    if (ga_vsync_delay > 0) {
        if (--ga_vsync_delay == 0) {
            if (ga_r52 >= 32) ga_irq = 1;
            ga_r52 = 0;
        }
    }
    if (ga_r52 == 52) { ga_r52 = 0; ga_irq = 1; }
}

static void crtc_new_frame(void) {
    vcc = 0; vlc = 0; vadj_active = 0;
    ma_row = (uint16_t)(((crtc_r[12] & 0x3F) << 8) | crtc_r[13]);
}

static void crtc_line_end(void) {
    /* vertical sync length counts lines */
    if (in_vsync) {
        int w = crtc_r[3] >> 4; if (!w) w = 16;
        if (++vsync_cnt >= w) in_vsync = 0;
    }
    if (vadj_active) {
        vlc = (vlc + 1) & 31;
        if (++vadj_cnt >= crtc_r[5]) crtc_new_frame();
    } else if (vlc == (crtc_r[9] & 31)) {
        vlc = 0;
        ma_row = (uint16_t)(ma_row + crtc_r[1]);
        if (vcc == (crtc_r[4] & 127)) {
            if (crtc_r[5]) { vadj_active = 1; vadj_cnt = 0; }
            else crtc_new_frame();
        } else vcc = (vcc + 1) & 127;
    } else vlc = (vlc + 1) & 31;
    /* vsync starts on the first line of row R7 */
    if (!in_vsync && vlc == 0 && !vadj_active && vcc == (crtc_r[7] & 127)) {
        in_vsync = 1; vsync_cnt = 0; ga_vsync_delay = 2;
        if (beam_y > 250) { beam_y = 0; frame_ready = 1; }
    }
    beam_y++;
    if (beam_y > 340) { beam_y = 0; frame_ready = 1; }   /* free-running monitor without vsync */
}

static void crtc_char(void) {
    /* hsync begins at R2 */
    if (!in_hsync && hcc == crtc_r[2]) {
        in_hsync = 1; hsync_cnt = 0;
        beam_x = 0;
        ga_mode = ga_mode_req;   /* mode changes take effect at hsync */
    }
    put_char_pixels();
    beam_x++;
    if (in_hsync) {
        int w = crtc_r[3] & 15; if (!w) w = 16;
        if (++hsync_cnt >= w) { in_hsync = 0; ga_hsync_end(); }
    }
    if (hcc == crtc_r[0]) { hcc = 0; crtc_line_end(); }
    else hcc = (hcc + 1) & 255;
}

static void hw_sync(void) {
    while (hw_cyc < cyc) { crtc_char(); hw_cyc++; }
}
static uint64_t next_event(void) {
    /* Predict the next point where an interrupt or a frame boundary can
       happen, so recompiled code can run long stretches between checks. */
    int w = crtc_r[3] & 15; if (!w) w = 16;
    int n;   /* chars until the next hsync end */
    if (in_hsync) n = w - hsync_cnt;
    else {
        int to = crtc_r[2] - hcc;
        if (to < 0) to += crtc_r[0] + 1;
        n = to + w;
    }
    if (n < 1) n = 1;
    if (crtc_r[2] > crtc_r[0]) return hw_cyc + 64;          /* no hsync: poll */
    int lines = 52 - ga_r52;                                   /* r52 interrupt */
    if (ga_vsync_delay > 0 && ga_vsync_delay < lines) lines = ga_vsync_delay;
    int R9 = crtc_r[9] & 31, rows_h = R9 + 1;
    if (!vadj_active && !in_vsync) {                           /* next vsync start */
        int lv;
        int R7 = crtc_r[7] & 127, R4 = crtc_r[4] & 127;
        if (vcc < R7) lv = (R7 - vcc) * rows_h - vlc;
        else lv = (R4 - vcc) * rows_h + (R9 - vlc) + 1 + crtc_r[5] + R7 * rows_h;
        if (lv >= 0 && lv + 1 < lines) lines = lv + 1;
    } else if (vadj_active) lines = 1;
    if (in_vsync && lines > 2) lines = 2;
    if (beam_y > 300 && lines > 2) lines = 2;
    if (lines < 1) lines = 1;
    if (lines > 40) lines = 40;
    return hw_cyc + (uint64_t)n + (uint64_t)(lines - 1) * (uint64_t)(crtc_r[0] + 1);
}

/* ---------------- I/O ---------------- */
#ifdef IO_DEBUG
#include <stdio.h>
extern uint32_t frame_count;
static int io_dbg_n;
#endif
uint8_t io_in(uint16_t port) {
    hw_sync();
    if (frame_ready || ga_irq) ev_cyc = cyc;
    uint8_t v = 0xFF;
    if (!(port & 0x4000)) {   /* CRTC */
        int f = (port >> 8) & 3;
        if (f == 3) v = (crtc_sel >= 12 && crtc_sel < 18) ? crtc_r[crtc_sel] : 0;
        else if (f == 2) v = 0;
    }
    if (!(port & 0x0800)) {   /* PPI */
        switch ((port >> 8) & 3) {
        case 0:
            if ((ppi_c >> 6) == 1) v &= psg_read(psg_sel);
            else v &= ppi_a;
            break;
        case 1: {
            int tape = tape_level(cyc, tape_motor);
            v &= (uint8_t)(0x7E | (in_vsync ? 1 : 0) | (tape ? 0x80 : 0));
            break; }
        case 2: v &= ppi_c; break;
        default: break;
        }
    }
    if (!(port & 0x0480)) {   /* FDC (DDI-1 / AMSDOS) */
        if (port & 0x0100) v &= (port & 1) ? fdc_read_data() : fdc_read_status();
    }
#ifdef IO_DEBUG
    if (frame_count > 3290 && frame_count < 3310 && !(port & 0x0800) && ((port>>8)&3)==0 && psg_sel==14) { io_dbg_n++; fprintf(stderr, "fr %u IN %04X -> %02X pc=%04X ppiC=%02X kbd5=%02X\n", frame_count, port, v, pc, ppi_c, kbd[5]); }
#endif
    return v;
}

void io_out(uint16_t port, uint8_t v) {
    hw_sync();
    if ((port & 0xC000) == 0x4000) {   /* Gate Array */
        switch (v >> 6) {
        case 0: ga_pen = (v & 16) ? 16 : (v & 15); break;
        case 1: ga_ink[ga_pen] = v & 31; pal_rgb[ga_pen] = hw_palette[v & 31]; break;
        case 3:   /* RAM banking (64K expansion / 6128) */
            if ((v & 7) != ram_cfg) {
                ram_cfg = v & 7;
                update_map();
                for (int i = 0; i < 256; i++) pgen[i]++;   /* code under the windows changed */
            }
            break;
        case 2:
            ga_mode_req = v & 3;
            ga_rom_cfg = v & 0x0C;
            if (v & 16) { ga_r52 = 0; ga_irq = 0; }
            update_map();
            break;
        }
    }
    if (!(port & 0x4000)) {           /* CRTC */
        int f = (port >> 8) & 3;
        if (f == 0) crtc_sel = v & 31;
        else if (f == 1 && crtc_sel < 18) {
            static const uint8_t m[18] = {255, 255, 255, 255, 127, 31, 127, 127, 3, 31, 127, 31, 63, 255, 63, 255, 63, 255};
            crtc_r[crtc_sel] = v & m[crtc_sel];
        }
    }
    if (!(port & 0x2000)) { upper_sel = v; update_map(); }   /* upper ROM select */
    if (!(port & 0x0800)) {           /* PPI */
        switch ((port >> 8) & 3) {
        case 0: ppi_a = v; psg_function(); break;
        case 1: break;
        case 2: ppi_c = v; tape_motor = (v >> 4) & 1; psg_function(); break;
        case 3:
            if (v & 0x80) { ppi_ctrl = v; ppi_a = 0; ppi_c = 0; tape_motor = 0; }
            else {
                int bit = (v >> 1) & 7;
                if (v & 1) ppi_c |= (uint8_t)(1 << bit); else ppi_c &= (uint8_t)~(1 << bit);
                tape_motor = (ppi_c >> 4) & 1;
                psg_function();
            }
            break;
        }
    }
    if (!(port & 0x0480)) {           /* FDC */
        if (port & 0x0100) { if (port & 1) fdc_write_data(v); }
        else fdc_motor(v & 1);
    }
    ev_cyc = cyc;   /* re-evaluate interrupts/events */
}
int tape_motor_on(void) { return tape_motor; }

/* ---------------- machine ---------------- */
void cpc_init(const uint8_t *os, const uint8_t *basic, const uint8_t *amsdos) {
    rom_os = os; rom_basic = basic; rom_amsdos = amsdos;
    z80_init_tables();
    cpc_reset();
}
static const uint8_t *amsdos_saved;
void cpc_use_amsdos(int on) { if (!amsdos_saved) amsdos_saved = rom_amsdos; rom_amsdos = on ? amsdos_saved : 0; }
void cpc_reset(void) {
    memset(ram, 0, sizeof ram);
    memset(pgen, 0, sizeof pgen);
    z80_reset();
    cyc = hw_cyc = ay_cyc = 0; ev_cyc = 0;
    ga_rom_cfg = 0; upper_sel = 0; ram_cfg = 0; ga_mode = ga_mode_req = 1; ga_r52 = 0; ga_irq = 0; ga_vsync_delay = 0;
    for (int i = 0; i < 17; i++) { ga_ink[i] = 20; pal_rgb[i] = hw_palette[20]; }
    update_map();
    static const uint8_t crtc_def[18] = {63, 40, 46, 0x8E, 38, 0, 25, 30, 0, 7, 0, 0, 0x30, 0, 0, 0, 0, 0};
    memcpy(crtc_r, crtc_def, sizeof crtc_r);
    hcc = vlc = vcc = 0; in_hsync = in_vsync = 0; vadj_active = 0; ma_row = 0x3000;
    beam_x = beam_y = 0;
    ppi_a = ppi_c = 0; ppi_ctrl = 0x82; psg_sel = 0; tape_motor = 0;
    memset(psg_reg, 0, sizeof psg_reg); psg_reg[7] = 0xFF;
    cpc_keys_clear();
    at_pos = at_len = 0; at_phase = 0; at_timer = 0;
    fdc_reset();
}

static void accept_irq(void) {
#ifdef IRQ_DEBUG
    { extern uint32_t frame_count; if (frame_count >= 530 && frame_count <= 608) fprintf(stderr, "fr %u IRQ pc=%04X sp=%04X vcc=%d vlc=%d hcc=%d r52=%d\n", frame_count, pc, rSP, vcc, vlc, hcc, ga_r52); }
#endif
    halted = 0;
    iff1 = iff2 = 0;
    R_ADD(1);
    PUSH16(pc);
    if (im_mode == 2) { pc = RD16((uint16_t)((rI << 8) | 0xFF)); cyc += 7; }
    else { pc = 0x0038; cyc += 5; }
    ga_r52 &= 0x1F; ga_irq = 0;
}

int cpc_run_frame(int16_t *audio, int max_samples) {
    au_out = audio; au_n = 0; au_max = max_samples;
    frame_count++;
    frame_ready = 0;
    uint64_t limit = cyc + 40000;
    autotype_frame();
    while (!frame_ready && cyc < limit) {
        if (cyc >= ev_cyc) {
            hw_sync();
            ev_cyc = next_event();
            if (ev_cyc > limit) ev_cyc = limit;
            if (frame_ready) break;
        }
        if (ga_irq && iff1 && !ei_delay) accept_irq();
        if (halted) { cyc = ev_cyc; continue; }
        if (ei_delay) { interp_one(); ei_delay = 0; continue; }
        if (trace_hook) trace_hook(pc);
        if (!block_exec || !block_exec()) interp_one();
    }
    hw_sync();
    ay_run_to(cyc);
    au_out = 0;
    return au_n;
}
