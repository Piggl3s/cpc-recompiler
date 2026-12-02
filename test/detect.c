#include "../src/build_core.h"
#include <stdio.h>
#include <stdlib.h>
int main(int c,char**v){for(int i=1;i<c;i++){FILE*f=fopen(v[i],"rb");fseek(f,0,2);size_t n=ftell(f);fseek(f,0,0);uint8_t*b=malloc(n);fread(b,1,n,f);fclose(f);
 char names[64][16];int sys;int k=dsk_directory(b,n,names,64,&sys);char cmd[256];detect_command(detect_media(b,n),b,n,cmd,256);
 printf("%-22s files:",v[i]);for(int j=0;j<k;j++)printf(" %s",names[j]);printf("  -> %s",cmd);}return 0;}
