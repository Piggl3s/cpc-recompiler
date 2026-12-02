/* Portable parts of the builder: media detection, start command, tracing,
   payload encoding. Used by the Windows builder and by tests. */
#include "build_core.h"
#include "cpc.h"
#include "recomp.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

int detect_media(const uint8_t *d, size_t n) {
    if (n >= 8 && (!memcmp(d, "MV - CPC", 8) || !memcmp(d, "EXTENDED", 8))) return MEDIA_DSK;
    if (n >= 8 && !memcmp(d, "ZXTape!\x1A", 8)) return MEDIA_TAPE;
    return MEDIA_NONE;
}

/* --- DSK directory reading (standalone, read-only) --- */
static int rd16(const uint8_t *p) { return p[0] | (p[1] << 8); }
static const uint8_t *find_sector(const uint8_t *d, size_t n, int track, int sid, int *len) {
    int ext = !memcmp(d, "EXTENDED", 8);
    int nt = d[0x30], ns = d[0x31]; if (ns < 1) ns = 1;
    size_t off = 0x100;
    for (int t = 0; t < nt; t++)
        for (int s = 0; s < ns; s++) {
            size_t tsize = ext ? (size_t)d[0x34 + t * ns + s] * 256 : (size_t)rd16(d + 0x32);
            if (!tsize) continue;
            if (off + 256 > n) return 0;
            const uint8_t *ti = d + off;
            if (t == track && s == 0) {
                size_t doff = off + 256;
                for (int i = 0; i < ti[0x15] && i < 29; i++) {
                    const uint8_t *si = ti + 0x18 + i * 8;
                    int sl = ext ? rd16(si + 6) : (128 << (si[3] & 7));
                    if (si[2] == sid) { if (doff + (size_t)sl > n) return 0; *len = sl; return d + doff; }
                    doff += (size_t)sl;
                }
                return 0;
            }
            off += tsize;
        }
    return 0;
}
static int first_sector_id(const uint8_t *d, size_t n) {
    if (n < 0x200) return -1;
    const uint8_t *ti = d + 0x100;
    if (memcmp(ti, "Track-Info", 10)) return -1;
    if (!ti[0x15]) return -1;
    int m = 255;
    for (int i = 0; i < ti[0x15] && i < 29; i++) if (ti[0x18 + i * 8 + 2] < m) m = ti[0x18 + i * 8 + 2];
    return m;
}

int dsk_directory(const uint8_t *d, size_t n, char names[][16], int max, int *system_fmt) {
    int base = first_sector_id(d, n), track = 0;
    *system_fmt = 0;
    if (base < 0) return 0;
    if ((base & 0xC0) == 0x40) { track = 2; *system_fmt = 1; base = 0x41; }
    else if ((base & 0xC0) == 0xC0) base = 0xC1;
    else { track = 1; base = 1; }
    int cnt = 0;
    for (int s = 0; s < 4; s++) {
        int len; const uint8_t *sec = find_sector(d, n, track, base + s, &len);
        if (!sec) continue;
        for (int e = 0; e + 32 <= len && e < 512; e += 32) {
            const uint8_t *de = sec + e;
            if (de[0] > 15 || de[12] != 0) continue;     /* deleted / not first extent */
            char nm[16]; int k = 0;
            for (int i = 1; i <= 8; i++) { char c = (char)(de[i] & 0x7F); if (c != ' ') nm[k++] = c; }
            int has_ext = 0;
            for (int i = 9; i <= 11; i++) if ((de[i] & 0x7F) != ' ') has_ext = 1;
            nm[k++] = '.';
            if (has_ext) for (int i = 9; i <= 11; i++) { char c = (char)(de[i] & 0x7F); if (c != ' ') nm[k++] = c; }
            nm[k] = 0;
            if (k <= 1) continue;
            int dup = 0;
            for (int i = 0; i < cnt; i++) if (!strcmp(names[i], nm)) dup = 1;
            if (!dup && cnt < max) strcpy(names[cnt++], nm);
        }
    }
    return cnt;
}

static int ext_is(const char *nm, const char *ext) {
    const char *dot = strrchr(nm, '.');
    return dot && !strcmp(dot + 1, ext);
}
void detect_command(int media, const uint8_t *img, size_t n, char *cmd, size_t cap) {
    if (media == MEDIA_TAPE) { snprintf(cmd, cap, "~~run\"\n~~\n"); return; }
    char names[64][16]; int sys;
    int cnt = dsk_directory(img, n, names, 64, &sys);
    const char *pick = 0;
    /* CP/M disk: system format with .COM programs -> boot CP/M (its
       configuration sector normally starts the game) */
    int has_com = 0, has_bas = 0;
    for (int i = 0; i < cnt; i++) { if (ext_is(names[i], "COM")) has_com = 1; if (ext_is(names[i], "BAS")) has_bas = 1; }
    if (sys && has_com && !has_bas) { snprintf(cmd, cap, "~~|cpm\n"); return; }
    for (int i = 0; i < cnt && !pick; i++) if (!strncmp(names[i], "DISC.", 5)) pick = names[i];
    for (int i = 0; i < cnt && !pick; i++) if (ext_is(names[i], "BAS")) pick = names[i];
    for (int i = 0; i < cnt && !pick; i++) if (ext_is(names[i], "BIN") || ext_is(names[i], "")) pick = names[i];
    if (!pick && cnt) pick = names[0];
    if (!pick) { snprintf(cmd, cap, sys ? "~~|cpm\n" : "~~cat\n"); return; }
    char nm[16]; strcpy(nm, pick);
    size_t l = strlen(nm);
    if (l && nm[l - 1] == '.') nm[l - 1] = 0;          /* "TERRAMEX." -> TERRAMEX */
    else if (ext_is(nm, "BAS")) nm[l - 4] = 0;         /* AMSDOS finds .BAS itself */
    snprintf(cmd, cap, "~~run\"%s\n", nm);
}

/* --- tracing --- */
static uint32_t rs;
static uint32_t rnd(void) { rs = rs * 1103515245u + 12345u; return rs >> 8; }
/* keys pressed at random while tracing: cursor keys, joystick, fire, and the
   keys menus usually want (SPACE, RETURN, 1-5, Y, fire); no N, Q or ESC,
   which tend to back out of menus or quit */
static const int keyset[] = {0, 1, 2, 8, 47, 47, 47, 18, 18, 72, 73, 74, 75, 76, 77, 76, 77, 71, 63, 22, 69, 34, 27, 38, 44,
                             52, 60, 61, 37, 36, 64, 65, 57, 56, 49, 64, 65, 43, 43, 13, 14, 5, 15, 9};

int trace_game(const GameCfg *g, int minutes, int sessions, void (*log)(const char *)) {
    char msg[256];
    static int16_t au[4096];
    rc_reset();
    rc_trace_begin();
    for (int s = 0; s < sessions; s++) {
        cpc_use_amsdos(g->media != MEDIA_TAPE);
        cpc_reset();
        game_insert_media(g);
        cpc_autotype(g->cmd);
        int last_swap = 0;
        rs = 0x1234567u + (uint32_t)s * 7919u;
        int held[8], holdt[8];
        for (int k = 0; k < 8; k++) held[k] = -1;
        int quiet = 0, frames = 0, play_frames = minutes * 60 * 50, guard = 0;
        int started = 0;
        while (frames < play_frames) {
            int loading = (g->media == MEDIA_TAPE && tape_motor_on()) || fdc_active_recently() || cpc_autotype_busy();
            if (!started) { if (loading) quiet = 0; else if (++quiet > 100) started = 1; }
            if (started) {              /* loaded: random play */
                for (int k = 0; k < 8; k++) if (held[k] >= 0 && --holdt[k] <= 0) { cpc_key(held[k], 0); held[k] = -1; }
                if (rnd() % 5 == 0) {
                    int k = (int)(rnd() % 8);
                    if (held[k] < 0) { held[k] = keyset[rnd() % (sizeof keyset / sizeof keyset[0])]; holdt[k] = 2 + (int)(rnd() % 40); cpc_key(held[k], 1); }
                }
                frames++;
                /* multi-disk/tape games: if the game never asked for another disk
                   by itself, rotate media now and then so its code is found too */
                if (g->nimg > 1 && s > 0 && frames - last_swap > 60 * 50 && fdc_swap_count == 0) {
                    last_swap = frames;
                    if (g->media == MEDIA_DSK) dsk_select((dsk_current() + 1) % dsk_count());
                }
            }
            cpc_run_frame(au, 2000);
            if (++guard > play_frames * 4) break;
        }
        snprintf(msg, sizeof msg, "  session %d/%d: played %d s, %d blocks so far (%d RAM, %d ROM)%s", s + 1, sessions,
                 frames / 50, rc_block_count(), rc_ram_blocks, rc_rom_blocks,
                 fdc_swap_count ? ", game switched disks" : "");
        if (log) log(msg);
    }
    rc_trace_end();
    return rc_block_count();
}


/* --- compiled-in game data for the SDL / Switch build --- */
int write_game_data_c(const GameCfg *g, const char *buttons, const char *path) {
    FILE *f = fopen(path, "w");
    if (!f) return 0;
    fprintf(f, "/* Game data (generated): %s */\n#include \"sdl_game.h\"\n", g->title);
    for (int i = 0; i < g->nimg; i++) {
        fprintf(f, "static const unsigned char img%d[%u] = {", i, (unsigned)g->img_len[i]);
        for (size_t k = 0; k < g->img_len[i]; k++) fprintf(f, "%s%u", k ? (k % 40 ? "," : ",\n") : "", g->img[i][k]);
        fprintf(f, "};\n");
    }
    fprintf(f, "static const char title_[] = \"");
    for (const char *c = g->title; *c; c++) fprintf(f, (*c == '"' || *c == '\\') ? "\\%c" : "%c", *c);
    fprintf(f, "\";\nstatic const char cmd_[] = \"");
    for (const char *c = g->cmd; *c; c++) {
        if (*c == '\n') fprintf(f, "\\n");
        else if (*c == '"' || *c == '\\') fprintf(f, "\\%c", *c);
        else fprintf(f, "%c", *c);
    }
    fprintf(f, "\";\nstatic const char buttons_[] = \"");
    for (const char *c = buttons ? buttons : ""; *c; c++) {
        if (*c == '"' || *c == '\\') fprintf(f, "\\%c", *c);
        else if ((unsigned char)*c >= 32) fprintf(f, "%c", *c);
    }
    fprintf(f, "\";\n");
    fprintf(f, "const char *game_buttons(void) { return buttons_; }\n");
    fprintf(f, "void game_builtin(GameCfg *g) {\n    int i = 0;\n    g->media = %d;\n", g->media);
    fprintf(f, "    for (i = 0; title_[i] && i < (int)sizeof g->title - 1; i++) g->title[i] = title_[i];\n    g->title[i] = 0;\n");
    fprintf(f, "    for (i = 0; cmd_[i] && i < (int)sizeof g->cmd - 1; i++) g->cmd[i] = cmd_[i];\n    g->cmd[i] = 0;\n");
    fprintf(f, "    g->nimg = %d;\n", g->nimg);
    for (int i = 0; i < g->nimg; i++) fprintf(f, "    g->img[%d] = (uint8_t *)img%d; g->img_len[%d] = sizeof img%d;\n", i, i, i, i);
    fprintf(f, "}\n");
    fclose(f);
    return 1;
}
