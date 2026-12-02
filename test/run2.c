/* run2: [-d dsk|-t tape] -a cmd -f frames -r seed:start [-trace outdir] [-blocks] [-hash] [-p every -o dir] */
#include "../src/cpc.h"
#include "../src/z80.h"
#include "../src/recomp.h"
#include "../src/blocks_rt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static uint8_t *slurp(const char *p, size_t *n){FILE*f=fopen(p,"rb");if(!f){perror(p);exit(1);}fseek(f,0,2);*n=(size_t)ftell(f);fseek(f,0,0);uint8_t*b=malloc(*n);if(fread(b,1,*n,f)!=*n)exit(1);fclose(f);return b;}
static void dump(const char *dir,int fr){char nm[256];snprintf(nm,sizeof nm,"%s/f%06d.ppm",dir,fr);FILE*f=fopen(nm,"wb");fprintf(f,"P6 %d %d 255\n",FB_W,FB_H);for(int i=0;i<FB_W*FB_H;i++){unsigned v=fb[i];fputc(v>>16,f);fputc((v>>8)&255,f);fputc(v&255,f);}fclose(f);}
static uint32_t rs;
static uint32_t rnd(void){rs=rs*1103515245u+12345u;return rs>>8;}
static const int keyset[]={0,1,2,8,47,47,18,72,73,74,75,76,77,76,71,63,22,67,69,34,27,38,46,44,52,60,61,37,36,64,65,57,56,49,32,43,13,14,5,15,9};
static int kf[256],kk[256],kd[256],nk,swapf[16],nsw;
int main(int argc,char**argv){
  size_t n; uint8_t *os=slurp("roms/os464.rom",&n),*ba=slurp("roms/basic1-0.rom",&n),*am=slurp("roms/amsdos.rom",&n);
  cpc_init(os,ba,am);
  int frames=300,every=0,seed=0,rstart=1000000,hash=0,useblocks=0; const char*out="out",*tracedir=0;
  for(int i=1;i<argc;i++){
    if(!strcmp(argv[i],"-d")){size_t l;uint8_t*d=slurp(argv[++i],&l);dsk_insert(d,l);}
    else if(!strcmp(argv[i],"-t")){size_t l;uint8_t*d=slurp(argv[++i],&l);cpc_use_amsdos(0);cpc_reset();tape_insert(d,l);}
    else if(!strcmp(argv[i],"-a")){cpc_autotype(argv[++i]);}
    else if(!strcmp(argv[i],"-f"))frames=atoi(argv[++i]);
    else if(!strcmp(argv[i],"-p"))every=atoi(argv[++i]);
    else if(!strcmp(argv[i],"-o"))out=argv[++i];
    else if(!strcmp(argv[i],"-r"))sscanf(argv[++i],"%d:%d",&seed,&rstart);
    else if(!strcmp(argv[i],"-trace"))tracedir=argv[++i];
    else if(!strcmp(argv[i],"-blocks"))useblocks=1;
    else if(!strcmp(argv[i],"-hash"))hash=1;
    else if(!strcmp(argv[i],"-dbgpal")){extern int dbg_fixed_palette; dbg_fixed_palette=1;}
    else if(!strcmp(argv[i],"-d2")){size_t l;uint8_t*d=slurp(argv[++i],&l);dsk_add(d,l);}
    else if(!strcmp(argv[i],"-k")){sscanf(argv[++i],"%d:%d:%d",&kf[nk],&kk[nk],&kd[nk]);nk++;}
    else if(!strcmp(argv[i],"-swap")){swapf[nsw++]=atoi(argv[++i]);}
  }
  rs=(uint32_t)seed;
  if(useblocks){blocks_init();printf("blocks loaded: %d\n",blocks_loaded());}
  if(tracedir) rc_trace_begin();
  static int16_t au[4000]; int held[8]={-1,-1,-1,-1,-1,-1,-1,-1}; int holdt[8]={0};
  clock_t t0=clock();
  for(int fr=1;fr<=frames;fr++){
    if(fr>=rstart){
      for(int k=0;k<8;k++){ if(held[k]>=0 && --holdt[k]<=0){cpc_key(held[k],0);held[k]=-1;} }
      if(rnd()%6==0){int k=(int)(rnd()%8); if(held[k]<0){held[k]=keyset[rnd()%(sizeof keyset/sizeof keyset[0])]; holdt[k]=2+(int)(rnd()%25); cpc_key(held[k],1);}}
    }
    for(int i=0;i<nk;i++) if(kf[i]==fr) cpc_key(kk[i],kd[i]);
    for(int i=0;i<nsw;i++) if(swapf[i]==fr){ dsk_select((dsk_current()+1)%dsk_count()); printf("frame %d: disk %d\n",fr,dsk_current()+1);}
    { int sc=fdc_swap_count; cpc_run_frame(au,1900); if(fdc_swap_count!=sc) printf("frame %d: auto-swapped to disk %d\n",fr,dsk_current()+1); }
    if(every&&fr%every==0)dump(out,fr);
    if(hash&&fr%50==0){uint64_t h=1469598103934665603ull; for(int i=0;i<65536;i++){h^=ram[i];h*=1099511628211ull;}
      printf("fr %d h %016llx pc %04X cyc %llu A%02X F%02X BC%04X HL%04X SP%04X\n",fr,(unsigned long long)h,pc,(unsigned long long)cyc,rA,rF,BC,HL,rSP);}
  }
  double secs=(double)(clock()-t0)/CLOCKS_PER_SEC;
  if(0)printf("");
  printf("frames %d in %.2fs (%.0fx realtime)\n",frames,secs,frames/50.0/secs);
  if(useblocks) printf("block hits %llu misses %llu\n",(unsigned long long)blk_hits,(unsigned long long)blk_misses);
  if(tracedir){ rc_trace_end(); int np=rc_emit(tracedir,1500); printf("blocks %d (ram %d rom %d) files %d\n",rc_block_count(),rc_ram_blocks,rc_rom_blocks,np); }
  return 0;
}
