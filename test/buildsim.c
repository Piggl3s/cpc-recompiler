/* Linux simulation of the Windows builder pipeline: trace, emit, write embedded runtime files, payload. */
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
  /* buildsim outdir minutes title img1 [img2 ...] */
  const char *dir=v[1]; int minutes=atoi(v[2]);
  extern const unsigned char rom_os464[],rom_basic10[],rom_amsdos_img[];
  cpc_init(rom_os464,rom_basic10,rom_amsdos_img);
  static GameCfg g; strcpy(g.title,v[3]);
  for(int i=4;i<c;i++){FILE*f=fopen(v[i],"rb");fseek(f,0,2);size_t n=ftell(f);fseek(f,0,0);uint8_t*b=malloc(n);fread(b,1,n,f);fclose(f);g.img[g.nimg]=b;g.img_len[g.nimg]=n;g.nimg++;g.media=detect_media(b,n);}
  detect_command(g.media,g.img[0],g.img_len[0],g.cmd,sizeof g.cmd);
  printf("cmd: %s",g.cmd);
  int nb=trace_game(&g,minutes,3,lg); printf("blocks %d  disk swaps in last session %d\n",nb,fdc_swap_count);
  mkdir(dir,0755); char p[1024]; snprintf(p,sizeof p,"%s/inc",dir); mkdir(p,0755);
  for(int i=0;embedded_files[i].name;i++){snprintf(p,sizeof p,"%s/%s",dir,embedded_files[i].name);FILE*o=fopen(p,"wb");fwrite(embedded_files[i].data,1,embedded_files[i].len,o);fclose(o);}
  int np=rc_emit(dir,1200); printf("parts %d, emitted %d of %d blocks\n",np,rc_emitted,nb);
  uint32_t pl; uint8_t*pay=payload_build(&g,&pl); snprintf(p,sizeof p,"%s/payload.bin",dir); FILE*o=fopen(p,"wb"); fwrite(pay,1,pl,o); fclose(o);
  GameCfg chk; printf("payload %u bytes, parses: %d, disks %d\n",pl,payload_parse(pay,pl-12,&chk),chk.nimg);
  return 0;
}
