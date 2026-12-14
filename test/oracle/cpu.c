/* Minimal 8086/80186 real-mode CPU emulator used as a reference oracle. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cpu.h"

unsigned char mem[MEMSIZE];
CPU c;

#define CF 0x0001
#define PF 0x0004
#define AF 0x0010
#define ZF 0x0040
#define SF 0x0080
#define TF 0x0100
#define IF_ 0x0200
#define DF 0x0400
#define OF 0x0800

#define AX c.r[0]
#define CX c.r[1]
#define DX c.r[2]
#define BX c.r[3]
#define SP c.r[4]
#define BP c.r[5]
#define SI c.r[6]
#define DI c.r[7]
#define ES c.s[0]
#define CS c.s[1]
#define SS c.s[2]
#define DS c.s[3]

static int seg_ovr; /* -1 none */
static int rep_mode; /* 0 none, 1 rep/repe, 2 repne */
static u32 ea_addr; static int ea_isreg; static int ea_reg;
static u16 ea_off; static int ea_seg;

unsigned char *rdmap, *wrmap; u32 watch_lo=0, watch_hi=0; int watch_n=0;
static u16 cur_cs, cur_ip;
static void watchrd(u32 a){ if(a>=watch_lo && a<watch_hi && watch_n<200 && !(wrmap&&wrmap[a])){ watch_n++; wrmap[a]=1; fprintf(stderr,"WATCH rd %05x at %04x:%04x\n",a,cur_cs,cur_ip);} }
u8 rd8(u32 a){ if(watch_hi) watchrd(a&0xFFFFF); if(rdmap) rdmap[a&0xFFFFF]=1; return mem[a & 0xFFFFF]; }
u16 rd16(u32 a){ if(watch_hi) watchrd(a&0xFFFFF); if(rdmap){ rdmap[a&0xFFFFF]=1; rdmap[(a+1)&0xFFFFF]=1;} return mem[a&0xFFFFF] | (mem[(a+1)&0xFFFFF]<<8); }
void wr8(u32 a,u8 v){ if(wrmap) wrmap[a&0xFFFFF]=1; mem[a&0xFFFFF]=v; }
void wr16(u32 a,u16 v){ if(wrmap){wrmap[a&0xFFFFF]=1;wrmap[(a+1)&0xFFFFF]=1;} mem[a&0xFFFFF]=v&0xff; mem[(a+1)&0xFFFFF]=v>>8; }
u32 lin(u16 s,u16 o){ return (((u32)s<<4)+o)&0xFFFFF; }

static u8 fetch8(void){ u8 v=rd8(lin(CS,c.ip)); c.ip++; return v; }
static u16 fetch16(void){ u16 v=rd16(lin(CS,c.ip)); c.ip+=2; return v; }

void push16(u16 v){ SP-=2; wr16(lin(SS,SP),v); }
u16 pop16(void){ u16 v=rd16(lin(SS,SP)); SP+=2; return v; }

static u8 getr8(int r){ return r<4 ? (c.r[r]&0xff) : (c.r[r-4]>>8); }
static void setr8(int r,u8 v){ if(r<4) c.r[r]=(c.r[r]&0xff00)|v; else c.r[r-4]=(c.r[r-4]&0xff)|(v<<8); }

static int parity(u8 v){ v^=v>>4; v^=v>>2; v^=v>>1; return !(v&1); }

static void setszp8(u8 v){ c.fl&=~(SF|ZF|PF); if(!v)c.fl|=ZF; if(v&0x80)c.fl|=SF; if(parity(v))c.fl|=PF; }
static void setszp16(u16 v){ c.fl&=~(SF|ZF|PF); if(!v)c.fl|=ZF; if(v&0x8000)c.fl|=SF; if(parity(v&0xff))c.fl|=PF; }

static void modrm(u8 m){
  int mod=m>>6, rm=m&7; u16 off=0; int seg=3;
  ea_reg=(m>>3)&7;
  if(mod==3){ ea_isreg=1; ea_off=rm; return; }
  ea_isreg=0;
  switch(rm){
    case 0: off=BX+SI; break; case 1: off=BX+DI; break;
    case 2: off=BP+SI; seg=2; break; case 3: off=BP+DI; seg=2; break;
    case 4: off=SI; break; case 5: off=DI; break;
    case 6: if(mod==0){ off=fetch16(); } else { off=BP; seg=2; } break;
    case 7: off=BX; break;
  }
  if(mod==1) off+=(s8)fetch8();
  else if(mod==2) off+=fetch16();
  if(seg_ovr>=0) seg=seg_ovr;
  ea_off=off; ea_seg=seg; ea_addr=lin(c.s[seg],off);
}
static u8 rm8(void){ return ea_isreg? getr8(ea_off): rd8(ea_addr); }
static u16 rm16(void){ return ea_isreg? c.r[ea_off]: rd16(ea_addr); }
static void wrm8(u8 v){ if(ea_isreg) setr8(ea_off,v); else wr8(ea_addr,v); }
static void wrm16(u16 v){ if(ea_isreg) c.r[ea_off]=v; else wr16(ea_addr,v); }
static u16 rm16_hi(void){ return rd16(lin(c.s[ea_seg],ea_off+2)); }

/* ALU */
static u32 alu(int op,u32 a,u32 b,int w){
  u32 r=0, msk=w?0xffff:0xff, sb=w?0x8000:0x80; int cf=c.fl&CF;
  switch(op){
    case 0: case 2: /* add adc */
      { u32 cin=(op==2)?cf:0; r=a+b+cin;
        c.fl&=~(CF|OF|AF); if(r>msk)c.fl|=CF; if(((a^r)&(b^r))&sb)c.fl|=OF; if((a^b^r)&0x10)c.fl|=AF; }
      break;
    case 5: case 3: case 7: /* sub sbb cmp */
      { u32 cin=(op==3)?cf:0; r=a-b-cin;
        c.fl&=~(CF|OF|AF); if((u32)b+cin>a)c.fl|=CF; if(((a^b)&(a^r))&sb)c.fl|=OF; if((a^b^r)&0x10)c.fl|=AF; }
      break;
    case 1: r=a|b; c.fl&=~(CF|OF|AF); break;
    case 4: r=a&b; c.fl&=~(CF|OF|AF); break;
    case 6: r=a^b; c.fl&=~(CF|OF|AF); break;
  }
  r&=msk;
  if(w)setszp16(r); else setszp8(r);
  return r;
}

static u32 shift(int op,u32 v,int cnt,int w){
  u32 msk=w?0xffff:0xff, sb=w?0x8000:0x80; int bits=w?16:8; int i;
  if(cnt==0) return v;
  for(i=0;i<cnt;i++){
    int cf;
    switch(op){
      case 0: cf=(v&sb)?1:0; v=((v<<1)|cf)&msk; c.fl=(c.fl&~CF)|cf; break; /*rol*/
      case 1: cf=v&1; v=(v>>1)|(cf?sb:0); c.fl=(c.fl&~CF)|cf; break; /*ror*/
      case 2: cf=(v&sb)?1:0; v=((v<<1)|(c.fl&CF))&msk; c.fl=(c.fl&~CF)|cf; break; /*rcl*/
      case 3: cf=v&1; v=(v>>1)|((c.fl&CF)?sb:0); c.fl=(c.fl&~CF)|cf; break; /*rcr*/
      case 4: case 6: cf=(v&sb)?1:0; v=(v<<1)&msk; c.fl=(c.fl&~CF)|cf; break; /*shl*/
      case 5: cf=v&1; v=v>>1; c.fl=(c.fl&~CF)|cf; break; /*shr*/
      case 7: cf=v&1; v=(v>>1)|(v&sb); c.fl=(c.fl&~CF)|cf; break; /*sar*/
    }
  }
  (void)bits;
  /* OF */
  c.fl&=~OF;
  switch(op){
    case 0: case 2: case 4: case 6: if((((v&sb)?1:0)^(c.fl&CF))) c.fl|=OF; break;
    case 1: case 3: if(((v^(v<<1))&sb)) c.fl|=OF; break;
    case 5: if(cnt==1 && ((v<<1)&sb)) c.fl|=OF; break; /* original msb */
    case 7: break;
  }
  if(op>=4){ if(w)setszp16(v); else setszp8(v); }
  return v;
}

int halted;
unsigned char *covmap;
long long icount;

void do_int(int n){
  push16(c.fl); push16(CS); push16(c.ip);
  c.fl&=~(IF_|TF);
  c.ip=rd16(n*4); CS=rd16(n*4+2);
}

static void cond_jmp(int cond){ s8 d=(s8)fetch8(); if(cond) c.ip+=d; }

static int test_cc(int cc){
  int r;
  switch(cc>>1){
    case 0: r=(c.fl&OF)!=0; break;
    case 1: r=(c.fl&CF)!=0; break;
    case 2: r=(c.fl&ZF)!=0; break;
    case 3: r=(c.fl&(CF|ZF))!=0; break;
    case 4: r=(c.fl&SF)!=0; break;
    case 5: r=(c.fl&PF)!=0; break;
    case 6: r=((c.fl&SF)!=0)!=((c.fl&OF)!=0); break;
    default: r=((c.fl&ZF)!=0)||(((c.fl&SF)!=0)!=((c.fl&OF)!=0)); break;
  }
  return (cc&1)?!r:r;
}

static void string_op(u8 op){
  int w=op&1; int d=(c.fl&DF)?-1:1; int srcseg=seg_ovr>=0?seg_ovr:3;
  if(rep_mode && CX==0) return;
  for(;;){
    switch(op){
      case 0xa4: wr8(lin(ES,DI),rd8(lin(c.s[srcseg],SI))); SI+=d; DI+=d; break;
      case 0xa5: wr16(lin(ES,DI),rd16(lin(c.s[srcseg],SI))); SI+=2*d; DI+=2*d; break;
      case 0xa6: alu(7,rd8(lin(c.s[srcseg],SI)),rd8(lin(ES,DI)),0); SI+=d; DI+=d; break;
      case 0xa7: alu(7,rd16(lin(c.s[srcseg],SI)),rd16(lin(ES,DI)),1); SI+=2*d; DI+=2*d; break;
      case 0xaa: wr8(lin(ES,DI),AX&0xff); DI+=d; break;
      case 0xab: wr16(lin(ES,DI),AX); DI+=2*d; break;
      case 0xac: setr8(0,rd8(lin(c.s[srcseg],SI))); SI+=d; break;
      case 0xad: AX=rd16(lin(c.s[srcseg],SI)); SI+=2*d; break;
      case 0xae: alu(7,AX&0xff,rd8(lin(ES,DI)),0); DI+=d; break;
      case 0xaf: alu(7,AX,rd16(lin(ES,DI)),1); DI+=2*d; break;
    }
    (void)w;
    if(!rep_mode) return;
    CX--;
    if(CX==0) return;
    if(op==0xa6||op==0xa7||op==0xae||op==0xaf){
      if(rep_mode==1 && !(c.fl&ZF)) return;
      if(rep_mode==2 && (c.fl&ZF)) return;
    }
  }
}

extern int native_hook(void); /* returns 1 if handled at CS:IP */

void step(void){
  u8 op; u16 start_ip;
  seg_ovr=-1; rep_mode=0;
  if(CS==0xF000){ if(native_hook()) return; }
  start_ip=c.ip; cur_cs=CS; cur_ip=c.ip;
  icount++;
  if(covmap) covmap[lin(CS,c.ip)]=1;
  for(;;){
    op=fetch8();
    if(op==0x26){seg_ovr=0;continue;}
    if(op==0x2e){seg_ovr=1;continue;}
    if(op==0x36){seg_ovr=2;continue;}
    if(op==0x3e){seg_ovr=3;continue;}
    if(op==0xf3){rep_mode=1;continue;}
    if(op==0xf2){rep_mode=2;continue;}
    if(op==0xf0){continue;}
    break;
  }
  if(op<0x40 && (op&7)<6){
    int alop=op>>3; u32 r;
    switch(op&7){
      case 0: modrm(fetch8()); r=alu(alop,rm8(),getr8(ea_reg),0); if(alop!=7) wrm8(r); break;
      case 1: modrm(fetch8()); r=alu(alop,rm16(),c.r[ea_reg],1); if(alop!=7) wrm16(r); break;
      case 2: modrm(fetch8()); r=alu(alop,getr8(ea_reg),rm8(),0); if(alop!=7) setr8(ea_reg,r); break;
      case 3: modrm(fetch8()); r=alu(alop,c.r[ea_reg],rm16(),1); if(alop!=7) c.r[ea_reg]=r; break;
      case 4: { u8 b=fetch8(); r=alu(alop,AX&0xff,b,0); if(alop!=7) setr8(0,r); } break;
      case 5: { u16 b=fetch16(); r=alu(alop,AX,b,1); if(alop!=7) AX=r; } break;
    }
    return;
  }
  switch(op){
    case 0x06: push16(ES); break; case 0x07: ES=pop16(); break;
    case 0x0e: push16(CS); break; case 0x0f: CS=pop16(); break;
    case 0x16: push16(SS); break; case 0x17: SS=pop16(); break;
    case 0x1e: push16(DS); break; case 0x1f: DS=pop16(); break;
    case 0x27: { u8 al=AX&0xff; int cf=c.fl&CF; u8 old=al;
      if((al&0xf)>9||(c.fl&AF)){ al+=6; c.fl|=AF; } else c.fl&=~AF;
      if(old>0x99||cf){ al+=0x60; c.fl|=CF; } else c.fl&=~CF;
      setr8(0,al); setszp8(al); } break;
    case 0x2f: { u8 al=AX&0xff; int cf=c.fl&CF; u8 old=al;
      if((al&0xf)>9||(c.fl&AF)){ al-=6; c.fl|=AF; } else c.fl&=~AF;
      if(old>0x99||cf){ al-=0x60; c.fl|=CF; } else c.fl&=~CF;
      setr8(0,al); setszp8(al); } break;
    case 0x37: if((AX&0xf)>9||(c.fl&AF)){ AX+=0x106; c.fl|=AF|CF; } else c.fl&=~(AF|CF); AX&=0xff0f; break;
    case 0x3f: if((AX&0xf)>9||(c.fl&AF)){ AX-=6; setr8(4,getr8(4)-1); c.fl|=AF|CF; } else c.fl&=~(AF|CF); AX&=0xff0f; break;
    default:
    if(op>=0x40&&op<0x48){ int cf=c.fl&CF; c.r[op&7]=alu(0,c.r[op&7],1,1); c.fl=(c.fl&~CF)|cf; break; }
    if(op>=0x48&&op<0x50){ int cf=c.fl&CF; c.r[op&7]=alu(5,c.r[op&7],1,1); c.fl=(c.fl&~CF)|cf; break; }
    if(op>=0x50&&op<0x58){ if(op==0x54){ u16 v=SP; push16(v);} else push16(c.r[op&7]); break; }
    if(op>=0x58&&op<0x60){ c.r[op&7]=pop16(); break; }
    if(op>=0x70&&op<0x80){ cond_jmp(test_cc(op&15)); break; }
    if(op>=0x91&&op<0x98){ u16 t=AX; AX=c.r[op&7]; c.r[op&7]=t; break; }
    if(op>=0xb0&&op<0xb8){ setr8(op&7,fetch8()); break; }
    if(op>=0xb8&&op<0xc0){ c.r[op&7]=fetch16(); break; }
    switch(op){
    case 0x60: { u16 t=SP; push16(AX);push16(CX);push16(DX);push16(BX);push16(t);push16(BP);push16(SI);push16(DI);} break;
    case 0x61: DI=pop16();SI=pop16();BP=pop16();pop16();BX=pop16();DX=pop16();CX=pop16();AX=pop16(); break;
    case 0x68: push16(fetch16()); break;
    case 0x6a: push16((u16)(s16)(s8)fetch8()); break;
    case 0x69: case 0x6b: { s32 a,b,r; modrm(fetch8()); a=(s16)rm16(); b=(op==0x69)?(s16)fetch16():(s8)fetch8(); r=a*b; c.r[ea_reg]=(u16)r; if(r!=(s16)r) c.fl|=CF|OF; else c.fl&=~(CF|OF);} break;
    case 0x80: case 0x82: { u8 m=fetch8(); u32 r; modrm(m); r=alu(ea_reg,rm8(),fetch8(),0); if(ea_reg!=7) wrm8(r);} break;
    case 0x81: { u8 m=fetch8(); u32 r; u16 a; modrm(m); a=rm16(); r=alu(ea_reg,a,fetch16(),1); if(ea_reg!=7) wrm16(r);} break;
    case 0x83: { u8 m=fetch8(); u32 r; u16 a; modrm(m); a=rm16(); r=alu(ea_reg,a,(u16)(s16)(s8)fetch8(),1); if(ea_reg!=7) wrm16(r);} break;
    case 0x84: modrm(fetch8()); alu(4,rm8(),getr8(ea_reg),0); break;
    case 0x85: modrm(fetch8()); alu(4,rm16(),c.r[ea_reg],1); break;
    case 0x86: { u8 t; modrm(fetch8()); t=rm8(); wrm8(getr8(ea_reg)); setr8(ea_reg,t);} break;
    case 0x87: { u16 t; modrm(fetch8()); t=rm16(); wrm16(c.r[ea_reg]); c.r[ea_reg]=t;} break;
    case 0x88: modrm(fetch8()); wrm8(getr8(ea_reg)); break;
    case 0x89: modrm(fetch8()); wrm16(c.r[ea_reg]); break;
    case 0x8a: modrm(fetch8()); setr8(ea_reg,rm8()); break;
    case 0x8b: modrm(fetch8()); c.r[ea_reg]=rm16(); break;
    case 0x8c: modrm(fetch8()); wrm16(c.s[ea_reg&3]); break;
    case 0x8d: modrm(fetch8()); c.r[ea_reg]=ea_off; break;
    case 0x8e: modrm(fetch8()); c.s[ea_reg&3]=rm16(); break;
    case 0x8f: modrm(fetch8()); wrm16(pop16()); break;
    case 0x90: break;
    case 0x98: AX=(u16)(s16)(s8)(AX&0xff); break;
    case 0x99: DX=(AX&0x8000)?0xffff:0; break;
    case 0x9a: { u16 o=fetch16(), s=fetch16(); push16(CS); push16(c.ip); CS=s; c.ip=o; } break;
    case 0x9b: break;
    case 0x9c: push16(c.fl|0xf002); break;
    case 0x9d: c.fl=pop16()&0x0fd5; c.fl|=2; break;
    case 0x9e: c.fl=(c.fl&0xff00)|((AX>>8)&0xd5)|2; break;
    case 0x9f: setr8(4,(c.fl&0xd5)|2); break;
    case 0xa0: { int s=seg_ovr>=0?seg_ovr:3; u16 o=fetch16(); setr8(0,rd8(lin(c.s[s],o)));} break;
    case 0xa1: { int s=seg_ovr>=0?seg_ovr:3; u16 o=fetch16(); AX=rd16(lin(c.s[s],o));} break;
    case 0xa2: { int s=seg_ovr>=0?seg_ovr:3; u16 o=fetch16(); wr8(lin(c.s[s],o),AX&0xff);} break;
    case 0xa3: { int s=seg_ovr>=0?seg_ovr:3; u16 o=fetch16(); wr16(lin(c.s[s],o),AX);} break;
    case 0xa4: case 0xa5: case 0xa6: case 0xa7: case 0xaa: case 0xab: case 0xac: case 0xad: case 0xae: case 0xaf:
      string_op(op); break;
    case 0xa8: alu(4,AX&0xff,fetch8(),0); break;
    case 0xa9: alu(4,AX,fetch16(),1); break;
    case 0xc2: { u16 n=fetch16(); c.ip=pop16(); SP+=n; } break;
    case 0xc3: c.ip=pop16(); break;
    case 0xc4: modrm(fetch8()); c.r[ea_reg]=rm16(); ES=rm16_hi(); break;
    case 0xc5: modrm(fetch8()); c.r[ea_reg]=rm16(); DS=rm16_hi(); break;
    case 0xc6: modrm(fetch8()); wrm8(fetch8()); break;
    case 0xc7: modrm(fetch8()); wrm16(fetch16()); break;
    case 0xc8: { u16 sz=fetch16(); u8 lv=fetch8(); u16 fp; push16(BP); fp=SP;
      if(lv){ int i; for(i=1;i<lv;i++){ BP-=2; push16(rd16(lin(SS,BP))); } push16(fp);} BP=fp; SP-=sz; } break;
    case 0xc9: SP=BP; BP=pop16(); break;
    case 0xca: { u16 n=fetch16(); c.ip=pop16(); CS=pop16(); SP+=n; } break;
    case 0xcb: c.ip=pop16(); CS=pop16(); break;
    case 0xcc: do_int(3); break;
    case 0xcd: do_int(fetch8()); break;
    case 0xce: if(c.fl&OF) do_int(4); break;
    case 0xcf: c.ip=pop16(); CS=pop16(); c.fl=(pop16()&0x0fd5)|2; break;
    case 0xd0: case 0xd1: case 0xd2: case 0xd3: case 0xc0: case 0xc1: {
      u8 m=fetch8(); int w=op&1, cnt; modrm(m);
      if(op>=0xd0){ cnt=(op&2)?(CX&0xff):1; } else cnt=-1;
      if(w){ u16 v=rm16(); if(cnt<0) cnt=fetch8(); wrm16(shift(ea_reg,v,cnt&0x1f,1)); }
      else { u8 v=rm8(); if(cnt<0) cnt=fetch8(); wrm8(shift(ea_reg,v,cnt&0x1f,0)); }
    } break;
    case 0xd4: { u8 b=fetch8(); u8 al=AX&0xff; if(!b){ do_int(0); break;} setr8(4,al/b); setr8(0,al%b); setszp8(AX&0xff);} break;
    case 0xd5: { u8 b=fetch8(); u8 al=(AX&0xff)+(AX>>8)*b; AX=al; setszp8(al);} break;
    case 0xd7: { int s=seg_ovr>=0?seg_ovr:3; setr8(0,rd8(lin(c.s[s],(u16)(BX+(AX&0xff))))); } break;
    case 0xd8: case 0xd9: case 0xda: case 0xdb: case 0xdc: case 0xdd: case 0xde: case 0xdf:
      modrm(fetch8()); fprintf(stderr,"FPU op at %04x:%04x\n",CS,start_ip); break;
    case 0xe0: { s8 d=(s8)fetch8(); CX--; if(CX && !(c.fl&ZF)) c.ip+=d; } break;
    case 0xe1: { s8 d=(s8)fetch8(); CX--; if(CX && (c.fl&ZF)) c.ip+=d; } break;
    case 0xe2: { s8 d=(s8)fetch8(); CX--; if(CX) c.ip+=d; } break;
    case 0xe3: { s8 d=(s8)fetch8(); if(!CX) c.ip+=d; } break;
    case 0xe4: fetch8(); setr8(0,0); break;
    case 0xe5: fetch8(); AX=0; break;
    case 0xe6: case 0xe7: fetch8(); break;
    case 0xec: setr8(0,0xff); break;
    case 0xed: AX=0xffff; break;
    case 0xee: case 0xef: break;
    case 0xe8: { u16 d=fetch16(); push16(c.ip); c.ip+=d; } break;
    case 0xe9: { u16 d=fetch16(); c.ip+=d; } break;
    case 0xea: { u16 o=fetch16(), s=fetch16(); CS=s; c.ip=o; } break;
    case 0xeb: { s8 d=(s8)fetch8(); c.ip+=d; } break;
    case 0xf4: halted=1; break;
    case 0xf5: c.fl^=CF; break;
    case 0xf6: case 0xf7: {
      u8 m=fetch8(); int w=op&1; modrm(m);
      switch(ea_reg){
        case 0: case 1: if(w) alu(4,rm16(),fetch16(),1); else alu(4,rm8(),fetch8(),0); break;
        case 2: if(w) wrm16(~rm16()); else wrm8(~rm8()); break;
        case 3: if(w) wrm16(alu(5,0,rm16(),1)); else wrm8(alu(5,0,rm8(),0)); break;
        case 4: if(w){ u32 r=(u32)AX*rm16(); AX=r; DX=r>>16; if(DX) c.fl|=CF|OF; else c.fl&=~(CF|OF);}
                else { u16 r=(AX&0xff)*rm8(); AX=r; if(r>>8) c.fl|=CF|OF; else c.fl&=~(CF|OF);} break;
        case 5: if(w){ s32 r=(s32)(s16)AX*(s16)rm16(); AX=(u16)r; DX=(u16)((u32)r>>16); if(r!=(s16)r) c.fl|=CF|OF; else c.fl&=~(CF|OF);}
                else { s16 r=(s16)(s8)(AX&0xff)*(s8)rm8(); AX=(u16)r; if(r!=(s8)r) c.fl|=CF|OF; else c.fl&=~(CF|OF);} break;
        case 6: if(w){ u16 d=rm16(); u32 n=((u32)DX<<16)|AX; if(!d||n/d>0xffff){ do_int(0); break;} AX=n/d; DX=n%d; }
                else { u8 d=rm8(); u16 n=AX; if(!d||n/d>0xff){ do_int(0); break;} AX=((n%d)<<8)|(n/d); } break;
        case 7: if(w){ s16 d=(s16)rm16(); s32 n=(s32)(((u32)DX<<16)|AX); s32 q; if(!d){do_int(0);break;} q=n/d; if(q>32767||q<-32768){do_int(0);break;} AX=(u16)q; DX=(u16)(n%d); }
                else { s8 d=(s8)rm8(); s16 n=(s16)AX; s16 q; if(!d){do_int(0);break;} q=n/d; if(q>127||q<-128){do_int(0);break;} AX=((u16)(u8)(n%d)<<8)|(u8)q; } break;
      }
    } break;
    case 0xf8: c.fl&=~CF; break;
    case 0xf9: c.fl|=CF; break;
    case 0xfa: c.fl&=~IF_; break;
    case 0xfb: c.fl|=IF_; break;
    case 0xfc: c.fl&=~DF; break;
    case 0xfd: c.fl|=DF; break;
    case 0xfe: { u8 m=fetch8(); int cf=c.fl&CF; modrm(m);
      if(ea_reg==0) wrm8(alu(0,rm8(),1,0)); else if(ea_reg==1) wrm8(alu(5,rm8(),1,0));
      else { fprintf(stderr,"bad FE /%d at %04x:%04x\n",ea_reg,CS,start_ip); exit(1);} c.fl=(c.fl&~CF)|cf; } break;
    case 0xff: { u8 m=fetch8(); modrm(m);
      switch(ea_reg){
        case 0: { int cf=c.fl&CF; wrm16(alu(0,rm16(),1,1)); c.fl=(c.fl&~CF)|cf; } break;
        case 1: { int cf=c.fl&CF; wrm16(alu(5,rm16(),1,1)); c.fl=(c.fl&~CF)|cf; } break;
        case 2: { u16 t=rm16(); push16(c.ip); c.ip=t; } break;
        case 3: { u16 o=rm16(), s=rm16_hi(); push16(CS); push16(c.ip); CS=s; c.ip=o; } break;
        case 4: c.ip=rm16(); break;
        case 5: { u16 o=rm16(), s=rm16_hi(); CS=s; c.ip=o; } break;
        case 6: push16(rm16()); break;
        default: fprintf(stderr,"bad FF /7\n"); exit(1);
      }
    } break;
    default:
      fprintf(stderr,"unknown opcode %02x at %04x:%04x\n",op,CS,start_ip); exit(1);
    }
  }
}
