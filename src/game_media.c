/* Game data: inserting a game's disks/tapes and the data block appended to
   each game .exe. Shared by the game runner and the builder. */
#include "runner.h"
#include "cpc.h"
#include <string.h>
#include <stdlib.h>

/* --- media --- */
void game_insert_media(const GameCfg *g) {
    if (g->media == MEDIA_DSK) {
        dsk_eject_all();
        for (int i = 0; i < g->nimg; i++) dsk_add(g->img[i], g->img_len[i]);
        dsk_select(0);
    } else if (g->media == MEDIA_TAPE && g->nimg) tape_insert(g->img[0], g->img_len[0]);
}

/* --- payload --- */
static void w32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
uint8_t *payload_build(const GameCfg *g, uint32_t *out_len) {
    uint32_t tl = (uint32_t)strlen(g->title), cl = (uint32_t)strlen(g->cmd), bl = (uint32_t)strlen(g->buttons), n = 20 + tl + cl + bl;
    for (int i = 0; i < g->nimg; i++) n += 4 + (uint32_t)g->img_len[i];
    uint8_t *p = (uint8_t *)malloc(n + 12);
    uint32_t o = 0;
    w32(p + o, (uint32_t)g->media); o += 4;
    w32(p + o, tl); o += 4; memcpy(p + o, g->title, tl); o += tl;
    w32(p + o, cl); o += 4; memcpy(p + o, g->cmd, cl); o += cl;
    w32(p + o, bl); o += 4; memcpy(p + o, g->buttons, bl); o += bl;
    w32(p + o, (uint32_t)g->nimg); o += 4;
    for (int i = 0; i < g->nimg; i++) {
        w32(p + o, (uint32_t)g->img_len[i]); o += 4;
        memcpy(p + o, g->img[i], g->img_len[i]); o += (uint32_t)g->img_len[i];
    }
    w32(p + o, o); memcpy(p + o + 4, PAYLOAD_MAGIC, 8);
    *out_len = o + 12;
    return p;
}
static uint32_t rd32_(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
int payload_parse(const uint8_t *p, uint32_t plen, GameCfg *g) {
    uint32_t o = 0;
    if (plen < 16) return 0;
    g->media = (int)rd32_(p + o); o += 4;
    uint32_t tl = rd32_(p + o); o += 4;
    if (tl >= sizeof g->title || o + tl + 4 > plen) return 0;
    memcpy(g->title, p + o, tl); g->title[tl] = 0; o += tl;
    uint32_t cl = rd32_(p + o); o += 4;
    if (cl >= sizeof g->cmd || o + cl + 4 > plen) return 0;
    memcpy(g->cmd, p + o, cl); g->cmd[cl] = 0; o += cl;
    uint32_t bl = rd32_(p + o); o += 4;
    if (bl >= sizeof g->buttons || o + bl + 4 > plen) return 0;
    memcpy(g->buttons, p + o, bl); g->buttons[bl] = 0; o += bl;
    uint32_t n = rd32_(p + o); o += 4;
    if (n < 1 || n > MAX_MEDIA) return 0;
    g->nimg = (int)n;
    for (uint32_t i = 0; i < n; i++) {
        if (o + 4 > plen) return 0;
        uint32_t il = rd32_(p + o); o += 4;
        if (o + il > plen) return 0;
        g->img[i] = (uint8_t *)p + o; g->img_len[i] = il; o += il;
    }
    return 1;
}
