#ifndef RUNNER_H
#define RUNNER_H
#include <stdint.h>
#include <stddef.h>
#define PAYLOAD_MAGIC "CPCRPAY3"
#define MAX_MEDIA 8
enum { MEDIA_NONE = 0, MEDIA_DSK = 1, MEDIA_TAPE = 2 };
typedef struct {
    int media;
    char title[128];
    char cmd[256];
    char buttons[256];            /* controller map, e.g. "A=FIRE X=SPACE" (padmap.h) */
    int nimg;                     /* disks (or tapes) of the game, in order */
    uint8_t *img[MAX_MEDIA];
    size_t img_len[MAX_MEDIA];
} GameCfg;
void game_insert_media(const GameCfg *g);   /* insert all disks / the first tape */
extern const unsigned char osd_font[256][8];
int payload_read(GameCfg *g);
int payload_parse(const uint8_t *p, uint32_t len, GameCfg *g);
uint8_t *payload_build(const GameCfg *g, uint32_t *out_len);   /* includes trailer */
void runner_main(GameCfg *g);
extern const uint8_t rom_os464[16384], rom_basic10[16384], rom_amsdos_img[16384];
#endif
