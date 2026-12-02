/* mkgamedata out.c "Title" "buttons" img1 [img2...] : writes compiled-in game data */
#include "../src/build_core.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(int c, char **v) {
  static GameCfg g; strcpy(g.title, v[2]);
  for (int i = 4; i < c; i++) { FILE *f = fopen(v[i], "rb"); fseek(f, 0, 2); size_t n = ftell(f); fseek(f, 0, 0);
    uint8_t *b = malloc(n); fread(b, 1, n, f); fclose(f); g.img[g.nimg] = b; g.img_len[g.nimg] = n; g.nimg++; g.media = detect_media(b, n); }
  detect_command(g.media, g.img[0], g.img_len[0], g.cmd, sizeof g.cmd);
  printf("cmd %s", g.cmd);
  return !write_game_data_c(&g, v[3], v[1]);
}
