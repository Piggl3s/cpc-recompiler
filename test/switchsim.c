/* Simulates the builder's Switch export: trace, write project files, blocks, game data. */
#include "../src/build_core.h"
#include "../src/recomp.h"
#include "../src/cpc.h"
#include "../src/embedded.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
static void lg(const char *s){puts(s);}
int main(int c,char**v){
  const char *proj=v[1]; int minutes=atoi(v[2]);
  extern const unsigned char rom_os464[],rom_basic10[],rom_amsdos_img[];
  cpc_init(rom_os464,rom_basic10,rom_amsdos_img);
  static GameCfg g; strcpy(g.title,v[3]); const char *buttons=v[4];
  for(int i=5;i<c;i++){FILE*f=fopen(v[i],"rb");fseek(f,0,2);size_t n=ftell(f);fseek(f,0,0);uint8_t*b=malloc(n);fread(b,1,n,f);fclose(f);g.img[g.nimg]=b;g.img_len[g.nimg]=n;g.nimg++;g.media=detect_media(b,n);}
  detect_command(g.media,g.img[0],g.img_len[0],g.cmd,sizeof g.cmd);
  trace_game(&g,minutes,3,lg);
  char p[1024]; mkdir(proj,0755); snprintf(p,sizeof p,"%s/source",proj); mkdir(p,0755);
  for(int i=0;switch_files[i].name;i++){snprintf(p,sizeof p,"%s/%s",proj,switch_files[i].name);FILE*o=fopen(p,"wb");fwrite(switch_files[i].data,1,switch_files[i].len,o);fclose(o);}
  snprintf(p,sizeof p,"%s/source",proj); int np=rc_emit(p,1200);
  snprintf(p,sizeof p,"%s/source/game_data.c",proj); write_game_data_c(&g,buttons,p);
  printf("project: %d block files, %d blocks\n",np,rc_emitted); return 0; }
