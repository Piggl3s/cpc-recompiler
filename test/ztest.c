#include "../src/z80.h"
#include <stdio.h>
#include <string.h>
uint8_t ram[65536]; uint8_t *rd_map[4]; uint32_t pgen[256];
uint8_t io_in(uint16_t p){(void)p;return 0xFF;} void io_out(uint16_t p,uint8_t v){(void)p;(void)v;}
static int fails;
static void run(const uint8_t *prog,int n,int steps){memset(ram,0,sizeof ram);memcpy(ram+0x100,prog,(size_t)n);pc=0x100;rSP=0xF000;for(int i=0;i<steps&&pc!=0x0000;i++)interp_one();}
#define CHECK(c,msg) do{ if(!(c)){printf("FAIL %s\n",msg);fails++;} }while(0)
int main(void){
 z80_init_tables(); for(int i=0;i<4;i++) rd_map[i]=ram+i*0x4000;
 /* LD A,15h; ADD A,27h; DAA -> 42h */
 { uint8_t p[]={0x3E,0x15,0xC6,0x27,0x27,0x76}; run(p,sizeof p,4); CHECK(rA==0x42,"daa add"); }
 /* LD A,42h; SUB 15h; DAA -> 27h */
 { uint8_t p[]={0x3E,0x42,0xD6,0x15,0x27}; run(p,sizeof p,3); CHECK(rA==0x27,"daa sub"); }
 /* LD HL,1234; LD BC,4321; SCF; ADC HL,BC -> 5556 */
 { uint8_t p[]={0x21,0x34,0x12,0x01,0x21,0x43,0x37,0xED,0x4A}; run(p,sizeof p,4); CHECK(HL==0x5556,"adc16"); }
 /* LD HL,0; LD DE,1; AND A; SBC HL,DE -> FFFF, C set, S set */
 { uint8_t p[]={0x21,0,0,0x11,1,0,0xA7,0xED,0x52}; run(p,sizeof p,4); CHECK(HL==0xFFFF&&(rF&FC)&&(rF&FS),"sbc16"); }
 /* LDIR copy 5 bytes 0x200->0x300 */
 { uint8_t p[]={0x21,0,2,0x11,0,3,0x01,5,0,0xED,0xB0}; memset(ram,0,sizeof ram); memcpy(ram+0x100,p,sizeof p);
   for(int i=0;i<5;i++) ram[0x200+i]=(uint8_t)(i+1); pc=0x100; ev_cyc=~0ull; for(int i=0;i<4;i++) interp_one();
   CHECK(ram[0x304]==5&&BC==0&&pc==0x10B,"ldir"); }
 /* LD B,10; LD A,0; loop: ADD A,3; DJNZ loop -> 30 */
 { uint8_t p[]={0x06,10,0x3E,0,0xC6,3,0x10,0xFC}; run(p,sizeof p,2+20); CHECK(rA==30&&rB==0,"djnz"); }
 /* CALL 0x110; ... 0x110: LD A,7; RET ; after return LD B,A */
 { uint8_t p[16+4]={0}; p[0]=0xCD;p[1]=0x10;p[2]=0x01; p[3]=0x47; p[16]=0x3E;p[17]=7;p[18]=0xC9; run(p,sizeof p,4); CHECK(rB==7&&rSP==0xF000,"call/ret"); }
 /* LD IX,0x200; LD (IX+5),0x99; LD A,(IX+5); INC (IX+5); BIT 0,(IX+5) */
 { uint8_t p[]={0xDD,0x21,0,2,0xDD,0x36,5,0x99,0xDD,0x7E,5,0xDD,0x34,5,0xDD,0xCB,5,0x46}; run(p,sizeof p,5);
   CHECK(rA==0x99&&ram[0x205]==0x9A&&(rF&FZ),"ix ops"); }
 /* LD A,1; NEG -> FF, C set */
 { uint8_t p[]={0x3E,1,0xED,0x44}; run(p,sizeof p,2); CHECK(rA==0xFF&&(rF&FC)&&(rF&FN),"neg"); }
 /* LD HL,0x200;(HL)=0x34 ; LD A,0x12; RLD -> A=13, (HL)=42 */
 { uint8_t p[]={0x21,0,2,0x36,0x34,0x3E,0x12,0xED,0x6F}; run(p,sizeof p,4); CHECK(rA==0x13&&ram[0x200]==0x42,"rld"); }
 /* LD A,0x80; RLCA; -> 01 C ; LD B,0x81; SRA B -> C0 C */
 { uint8_t p[]={0x3E,0x80,0x07,0x06,0x81,0xCB,0x28}; run(p,sizeof p,4); CHECK(rA==1&&rB==0xC0&&(rF&FC),"rot"); }
 /* LD IX,0x1234; LD A,IXH (DD 7C); prefix-ignored DD 00 */
 { uint8_t p[]={0xDD,0x21,0x34,0x12,0xDD,0x7C,0xDD,0x00,0x47}; run(p,sizeof p,5); CHECK(rA==0x12&&rB==0x12&&pc==0x109,"ixh+prefix"); }
 /* CP sets carry: LD A,5; CP 6 -> C,N; JR C,+2; LD A,0; HALT */
 { uint8_t p[]={0x3E,5,0xFE,6,0x38,2,0x3E,0,0x76}; run(p,sizeof p,4); CHECK(rA==5,"cp/jr c"); }
 /* PUSH AF/POP BC */
 { uint8_t p[]={0x3E,0xAB,0x37,0xF5,0xC1}; run(p,sizeof p,4); CHECK(rB==0xAB&&(rC&1),"push/pop af"); }
 /* timing: NOP(1) LD A,n(2) PUSH(4) CALL nn(5) RET(3) */
 { uint8_t p[32]={0}; p[0]=0x00;p[1]=0x3E;p[2]=1;p[3]=0xC5;p[4]=0xCD;p[5]=0x10;p[6]=1; p[16]=0xC9; run(p,0,0); memcpy(ram+0x100,p,32); pc=0x100; cyc=0; for(int i=0;i<5;i++) interp_one(); CHECK(cyc==15,"timing"); printf("cyc=%llu\n",(unsigned long long)cyc);}
 printf("%s (%d failures)\n", fails?"FAILED":"all passed", fails); return fails;
}
