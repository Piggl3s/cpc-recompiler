#include <stdio.h>
#include <string.h>
#include "padmap.h"
#include "runner.h"
static int keys[80]; static int ev_disk, ev_view, ev_pause, ev_quit, ev_turbo;
void cpc_key(int k, int d){ if(k>=0&&k<80) keys[k]=d; printf("  key %d %s\n",k,d?"down":"up"); }
void pad_host_disk(void){ev_disk++; puts("  DISK");} void pad_host_view(void){ev_view++; puts("  VIEW");}
void pad_host_pause(void){ev_pause++; puts("  PAUSE");} void pad_host_quit(void){ev_quit++; puts("  QUIT");}
void pad_host_turbo(int on){ev_turbo=on; printf("  TURBO %d\n",on);}
int fail=0; unsigned frame_count; long long cyc_total;
#define CHECK(c,m) do{ if(!(c)){printf("FAIL: %s\n",m);fail++;} }while(0)
int main(){
  pad_set_map("A=FIRE B=FIRE2 X=SPACE Y=RETURN LB=Z RB=\\ LT=Y RT=N START=G BACK=DISK");
  puts("RB press/release (Xbox name for R):"); pad_button(PB_R,1); CHECK(keys[22]==1,"RB -> \\ down"); pad_button(PB_R,0); CHECK(keys[22]==0,"\\ up");
  puts("A -> both fire:"); pad_button(PB_A,1); CHECK(keys[76]&&keys[77],"fire"); pad_button(PB_A,0);
  puts("BACK tap -> disk on release:"); pad_button(PB_MINUS,1); CHECK(ev_disk==0,"not yet"); pad_button(PB_MINUS,0); CHECK(ev_disk==1,"disk");
  puts("BACK + RB -> view, no \\ key:"); pad_button(PB_MINUS,1); pad_button(PB_R,1); CHECK(ev_view==1,"view"); CHECK(keys[22]==0,"no backslash"); pad_button(PB_R,0); pad_button(PB_MINUS,0); CHECK(ev_disk==1,"no disk after combo");
  puts("BACK + START -> quit:"); pad_button(PB_MINUS,1); pad_button(PB_PLUS,1); CHECK(ev_quit==1,"quit"); CHECK(keys[52]==0,"no G"); pad_button(PB_PLUS,0); pad_button(PB_MINUS,0);
  puts("START then BACK -> quit:"); pad_button(PB_PLUS,1); pad_button(PB_MINUS,1); CHECK(ev_quit==2,"quit2"); pad_button(PB_MINUS,0); pad_button(PB_PLUS,0); CHECK(keys[52]==0,"G released");
  puts("X held, BACK pressed, X released during BACK:"); pad_button(PB_X,1); pad_button(PB_MINUS,1); pad_button(PB_X,0); CHECK(keys[47]==0,"space released"); pad_button(PB_MINUS,0);
  puts("BACK mapped to a key (tap held 4 frames):"); pad_set_map("BACK=Q");
  pad_button(PB_MINUS,1); pad_button(PB_MINUS,0); CHECK(keys[67]==1,"Q down"); for(int i=0;i<3;i++) pad_tick(); CHECK(keys[67]==1,"still"); pad_tick(); CHECK(keys[67]==0,"Q up");
  puts("Switch names still work:"); pad_set_map("ZR=SCREEN PLUS=P"); pad_button(PB_ZR,1); CHECK(ev_view==2,"ZR screen"); pad_button(PB_ZR,0);
  /* payload round trip */
  static GameCfg g, h; strcpy(g.title,"T"); strcpy(g.cmd,"run\"x\n"); strcpy(g.buttons,"A=FIRE RB=\\"); g.media=1; g.nimg=1; static unsigned char img[100]; g.img[0]=img; g.img_len[0]=100;
  unsigned n; unsigned char *p=payload_build(&g,&n); int ok=payload_parse(p,n-12,&h);
  CHECK(ok && !strcmp(h.buttons,g.buttons) && !strcmp(h.cmd,g.cmd) && h.img_len[0]==100,"payload roundtrip");
  printf(fail?"%d FAILED\n":"ALL OK\n",fail); return fail; }
