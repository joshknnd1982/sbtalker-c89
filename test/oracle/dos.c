/* DOS/BIOS host environment + SBTALKER harness (reference oracle). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "cpu.h"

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
#define AL (AX&0xff)
#define AH (AX>>8)

static int verbose=0;
static int diverr=0;
static int terminated=0;
static u16 cur_psp;
static const char *exe_path;

/* ---- tiny file system ---- */
typedef struct { const char *name; unsigned char *data; long size; } VFile;
static unsigned char drv_image[32];
static VFile vfiles[4]; static int nvfiles=0;
typedef struct { int used; VFile *f; long pos; } Handle;
static Handle handles[32];

/* ---- driver capture ---- */
static unsigned char *outbuf=0; static long outlen=0, outcap=0;
static unsigned char *rawbuf=0;
static int capture_raw=0;
static long drvcalls[5];
static void out_sample(u8 v, u8 raw){
  if(outlen>=outcap){ outcap=outcap?outcap*2:65536; outbuf=realloc(outbuf,outcap); rawbuf=realloc(rawbuf,outcap);}
  outbuf[outlen]=v; rawbuf[outlen]=raw; outlen++;
}

/* ---- MCB allocator ---- */
#define FIRST_MCB 0x0200
#define MEM_TOP 0x9FFF
static void mcb_set(u16 seg,u8 t,u16 owner,u16 size){ wr8(lin(seg,0),t); wr16(lin(seg,1),owner); wr16(lin(seg,3),size); }
static u8 mcb_t(u16 s){ return rd8(lin(s,0)); }
static u16 mcb_owner(u16 s){ return rd16(lin(s,1)); }
static u16 mcb_size(u16 s){ return rd16(lin(s,3)); }
static int mcb_ok(u16 s){ u8 t=mcb_t(s); return t=='M'||t=='Z'; }
static void mcb_coalesce(void){
  u16 s=FIRST_MCB; int guard=0;
  for(;;){
    if(!mcb_ok(s) || mcb_t(s)=='Z' || ++guard>4096) return;
    { u16 n=s+mcb_size(s)+1;
      if(!mcb_ok(n)) return;   /* chain damaged by the program: stop */
      if(mcb_owner(s)==0 && mcb_owner(n)==0){ mcb_set(s,mcb_t(n),0,mcb_size(s)+mcb_size(n)+1); continue; }
      s=n; }
  }
}
static int dos_alloc(u16 paras,u16 *seg,u16 *largest){
  u16 s=FIRST_MCB, best=0;
  mcb_coalesce();
  for(;;){
    if(mcb_owner(s)==0){
      if(mcb_size(s)>=paras){
        u16 sz=mcb_size(s); u8 t=mcb_t(s);
        if(sz>paras){ mcb_set(s+paras+1,t,0,sz-paras-1); mcb_set(s,'M',cur_psp,paras);} else mcb_set(s,t,cur_psp,paras);
        *seg=s+1; return 1;
      }
      if(mcb_size(s)>best) best=mcb_size(s);
    }
    if(mcb_t(s)=='Z') break;
    s=s+mcb_size(s)+1;
  }
  *largest=best; return 0;
}
static int dos_resize(u16 seg,u16 paras,u16 *largest){
  u16 m=seg-1, sz=mcb_size(m);
  mcb_coalesce();
  if(paras<=sz){
    if(paras<sz){ u8 t=mcb_t(m); mcb_set(m+paras+1,t,0,sz-paras-1); mcb_set(m,'M',mcb_owner(m),paras); mcb_coalesce(); }
    return 1;
  }
  if(mcb_t(m)!='Z'){ u16 n=m+sz+1;
    /* SBTALKER's heap overwrites the MCB that follows its block (it hands
       out memory one paragraph too far); treat a damaged header as free
       memory reaching to the top of conventional memory. */
    if(!mcb_ok(n)){ if(m+paras+1<MEM_TOP){ mcb_set(m+paras+1,'Z',0,MEM_TOP-(m+paras+1)); mcb_set(m,'M',mcb_owner(m),paras); return 1; } *largest=sz; return 0; }
    if(mcb_owner(n)==0){ u16 tot=sz+1+mcb_size(n); u8 t=mcb_t(n);
      if(tot>=paras){ if(tot>paras){ mcb_set(m+paras+1,t,0,tot-paras-1); mcb_set(m,'M',mcb_owner(m),paras);} else mcb_set(m,t,mcb_owner(m),paras); return 1; }
      *largest=tot; return 0; } }
  *largest=sz; return 0;
}

static void set_cf(int on){ /* adjust flags saved on stack by INT */
  u32 a=lin(SS,SP+4); u16 f=rd16(a); if(on) f|=1; else f&=~1; wr16(a,f);
}
static void set_zf(int on){ u32 a=lin(SS,SP+4); u16 f=rd16(a); if(on) f|=0x40; else f&=~0x40; wr16(a,f); }

static char *getstr(u16 s,u16 o){ static char b[256]; int i; for(i=0;i<255;i++){ b[i]=rd8(lin(s,o+i)); if(!b[i]) break;} b[255]=0; return b; }

static VFile *find_file(const char *n){
  int i; const char *p=strrchr(n,'\\'); if(p) n=p+1;
  for(i=0;i<nvfiles;i++){ const char *a=vfiles[i].name; const char *b=n;
    while(*a && *b && toupper((unsigned char)*a)==toupper((unsigned char)*b)){a++;b++;}
    if(!*a && !*b) return &vfiles[i]; }
  return 0;
}

static void int21(void){
  u8 ah=AH;
  if(verbose) fprintf(stderr,"INT21 AX=%04x BX=%04x CX=%04x DX=%04x DS=%04x ES=%04x\n",AX,BX,CX,DX,DS,ES);
  switch(ah){
    case 0x09: { u16 o=DX; char ch; while((ch=rd8(lin(DS,o++)))!='$') if(verbose) fputc(ch,stderr); } break;
    case 0x02: break;
    case 0x19: AX=(AX&0xff00)|2; break;
    case 0x25: wr16(AL*4,DX); wr16(AL*4+2,DS); break;
    case 0x35: BX=rd16(AL*4); ES=rd16(AL*4+2); break;
    case 0x30: AX=0x0005; BX=0; CX=0; break;
    case 0x31: { u16 l; dos_resize(cur_psp,DX,&l); terminated=1; halted=1; } break;
    case 0x4c: terminated=2; halted=1; if(verbose) fprintf(stderr,"program exit code %d\n",AL); break;
    case 0x3d: { VFile *f=find_file(getstr(DS,DX)); int h;
      if(verbose) fprintf(stderr,"open %s -> %p\n",getstr(DS,DX),(void*)f);
      if(!f){ AX=2; set_cf(1); break; }
      for(h=5;h<32;h++) if(!handles[h].used) break;
      handles[h].used=1; handles[h].f=f; handles[h].pos=0; AX=h; set_cf(0); } break;
    case 0x3e: if(BX<32) handles[BX].used=0; set_cf(0); break;
    case 0x3f: { Handle *h=&handles[BX<32?BX:0]; long n=CX, i;
      if(BX>=32||!h->used){ AX=6; set_cf(1); break; }
      if(h->pos+n>h->f->size) n=h->f->size-h->pos; if(n<0) n=0;
      for(i=0;i<n;i++) wr8(lin(DS,DX+i),h->f->data[h->pos+i]);
      h->pos+=n; AX=n; set_cf(0); } break;
    case 0x40: { if(BX==1||BX==2){ long i; for(i=0;i<CX;i++) if(verbose) fputc(rd8(lin(DS,DX+i)),stderr); AX=CX; set_cf(0);} else { AX=5; set_cf(1);} } break;
    case 0x42: { Handle *h=&handles[BX<32?BX:0]; long off=((long)CX<<16)|DX;
      if(BX>=32||!h->used){ AX=6; set_cf(1); break; }
      if(AL==0) h->pos=off; else if(AL==1) h->pos+=off; else h->pos=h->f->size+off;
      AX=h->pos&0xffff; DX=h->pos>>16; set_cf(0); } break;
    case 0x44: if(AL==0){ DX=(BX<3)?0x80d3:0x0002; set_cf(0);} else { AX=1; set_cf(1);} break;
    case 0x48: { u16 s,l=0; if(dos_alloc(BX,&s,&l)){ AX=s; set_cf(0);} else { AX=8; BX=l; set_cf(1);} } break;
    case 0x49: { u16 m=ES-1; mcb_set(m,mcb_t(m),0,mcb_size(m)); mcb_coalesce(); set_cf(0);} break;
    case 0x4a: { u16 l=0; if(dos_resize(ES,BX,&l)) set_cf(0); else { AX=8; BX=l; set_cf(1);} } break;
    case 0x4b: if(AL==3){ VFile *f=find_file(getstr(DS,DX)); u16 seg=rd16(lin(ES,BX)); long i;
        if(verbose) fprintf(stderr,"load overlay %s at %04x\n",getstr(DS,DX),seg);
        if(!f){ AX=2; set_cf(1); break; }
        for(i=0;i<f->size;i++) wr8(lin(seg,i),f->data[i]);
        set_cf(0); } else { AX=1; set_cf(1);} break;
    case 0x50: cur_psp=BX; break;
    case 0x51: case 0x62: BX=cur_psp; break;
    case 0x2a: CX=1990; DX=0x0519; AX=(AX&0xff00)|5; break;
    case 0x2c: CX=0; DX=0; break;
    default: fprintf(stderr,"unhandled INT21 AH=%02x\n",ah); set_cf(1); AX=1; break;
  }
}

int native_hook(void){
  u16 off=c.ip;
  if(off<0x400){
    int n=off/4;
    switch(n){
      case 0x21: int21(); break;
      case 0x2f: break; /* nothing else installed */
      case 0x16: if(AH==1||AH==0x11) set_zf(1); else if(AH==0||AH==0x10) AX=0x1c0d; break;
      case 0x10: case 0x1a: case 0x15: case 0x1c: case 0x08: case 0x28: break;
      case 0x00: diverr=1; halted=1; return 1;
      default: if(verbose) fprintf(stderr,"INT %02x AX=%04x ignored\n",n,AX); break;
    }
    c.ip=pop16(); CS=pop16(); c.fl=(pop16()&0x0fd5)|2;
    return 1;
  }
  if(off>=0x400 && off<0x414){
    int n=(off-0x400)/4;
    drvcalls[n]++;
    if(n==0){ out_sample(AL,AL); }
    if(verbose>1) fprintf(stderr,"DRV%d AX=%04x BX=%04x CX=%04x DS=%04x\n",n,AX,BX,CX,DS);
    c.ip=pop16(); CS=pop16();
    return 1;
  }
  /* other BIOS addresses: treat as iret */
  if(verbose) fprintf(stderr,"BIOS call to F000:%04x\n",off);
  c.ip=pop16(); CS=pop16(); c.fl=(pop16()&0x0fd5)|2;
  return 1;
}

static int hung;
static void run(long long limit){
  long long st=icount;
  halted=0; hung=0; diverr=0;
  while(!halted){ step(); if(limit && icount-st>limit){ hung=1; return; } }
}

static u16 blk_seg, blk_off;

static void call_far_hlt(u16 seg,u16 off){
  /* stack for client at 0x0100:0x0800, HLT at 0x0100:0x0000 */
  SS=0x0100; SP=0x0800; wr8(lin(0x0100,0),0xf4);
  push16(0x0100); push16(0x0000);
  CS=seg; c.ip=off; run(getenv("EMULIMIT")?atoll(getenv("EMULIMIT")):300000000LL);
}

static void load_exe(const char *path){
  FILE *fp=fopen(path,"rb"); long sz; unsigned char *d; u16 hdr,nrel,relofs,i; u16 load;
  u16 envseg,l;
  if(!fp){ perror(path); exit(1);} fseek(fp,0,SEEK_END); sz=ftell(fp); fseek(fp,0,SEEK_SET);
  d=malloc(sz); if(fread(d,1,sz,fp)!=(size_t)sz){exit(1);} fclose(fp);
  /* initial MCB: whole memory free */
  mcb_set(FIRST_MCB,'Z',0,MEM_TOP-FIRST_MCB);
  cur_psp=8;
  dos_alloc(0x10,&envseg,&l);
  { const char *env="PATH=C:\\"; int k; for(k=0;env[k];k++) wr8(lin(envseg,k),env[k]); wr8(lin(envseg,k),0); wr8(lin(envseg,k+1),0); wr16(lin(envseg,k+2),1);
    strcpy((char*)&mem[lin(envseg,k+4)],"C:\\SBTALKER.EXE"); }
  { u16 psp; long imgp=(((long)((d[4]|(d[5]<<8))-1)*512+(d[2]|(d[3]<<8)))-(d[8]|(d[9]<<8))*16+15)/16;
    u16 need=(u16)(imgp+0x10+(d[0xc]|(d[0xd]<<8))); if(!dos_alloc(need,&psp,&l)){fprintf(stderr,"alloc fail\n");exit(1);} cur_psp=psp;
    wr16(lin(envseg-1,1),psp); wr16(lin(psp-1,1),psp); }
  /* PSP */
  wr16(lin(cur_psp,0),0x20cd); wr16(lin(cur_psp,2),MEM_TOP); wr16(lin(cur_psp,0x2c),envseg);
  wr8(lin(cur_psp,0x80),0); wr8(lin(cur_psp,0x81),0x0d);
  hdr=d[8]|(d[9]<<8); nrel=d[6]|(d[7]<<8); relofs=d[0x18]|(d[0x19]<<8);
  load=cur_psp+0x10;
  { long imgsz=((long)((d[4]|(d[5]<<8))-1)*512+(d[2]|(d[3]<<8)))-hdr*16; long k;
    for(k=0;k<imgsz;k++) mem[lin(load,0)+k]=d[hdr*16+k]; }
  for(i=0;i<nrel;i++){ u16 o=d[relofs+4*i]|(d[relofs+4*i+1]<<8), s=d[relofs+4*i+2]|(d[relofs+4*i+3]<<8);
    u32 a=lin(load+s,o); wr16(a,rd16(a)+load); }
  SS=load+(d[0xe]|(d[0xf]<<8)); SP=d[0x10]|(d[0x11]<<8);
  CS=load+(d[0x16]|(d[0x17]<<8)); c.ip=d[0x14]|(d[0x15]<<8);
  DS=ES=cur_psp; c.fl=0x0202;
  free(d);
}

static void setup_ivt(void){
  int i; for(i=0;i<256;i++){ wr16(i*4,i*4); wr16(i*4+2,0xF000); }
}

/* --------------------------------------------------------------- */
static void put_pstr(u32 a,const char *s){ int n=strlen(s); int i; if(n>255)n=255; wr8(a,n); for(i=0;i<n;i++) wr8(a+1+i,s[i]); }
static void get_pstr(u32 a,char *out){ int n=rd8(a),i; for(i=0;i<n;i++) out[i]=rd8(a+1+i); out[n]=0; }

static void api_call(int fn){
  u16 eo=rd16(lin(blk_seg,blk_off+4)), es=rd16(lin(blk_seg,blk_off+6));
  AX=(AX&0xff00)|fn;
  call_far_hlt(es,eo);
}

static int boot(const char *exe){
  int i;
  memset(mem,0,MEMSIZE); memset(&c,0,sizeof c); memset(handles,0,sizeof handles);
  terminated=0; hung=0; diverr=0; halted=0;
  for(i=0;i<5;i++){ drv_image[i*5]=0xEA; drv_image[i*5+1]=(0x400+i*4)&0xff; drv_image[i*5+2]=(0x400+i*4)>>8; drv_image[i*5+3]=0x00; drv_image[i*5+4]=0xF0; }
  vfiles[0].name="StandDac.drv"; vfiles[0].data=drv_image; vfiles[0].size=25; nvfiles=1;
  setup_ivt();
  load_exe(exe);
  run(0);
  if(terminated!=1){ fprintf(stderr,"did not go resident\n"); return 0; }
  terminated=0;
  SS=0x0100; SP=0x0800; AX=0xfbfb; wr8(lin(0x0100,0),0xf4);
  push16(0x0202); push16(0x0100); push16(0x0000); CS=rd16(0x2f*4+2); c.ip=rd16(0x2f*4); run(0);
  if(AX!=0){ fprintf(stderr,"FBFB failed\n"); return 0; }
  blk_seg=ES; blk_off=BX;
  return 1;
}

static unsigned long hash_out(void){ unsigned long h=2166136261UL; long k; for(k=0;k<outlen;k++){ h^=outbuf[k]; h*=16777619UL; h&=0xffffffffUL; } return h; }
static int failed(void){ return hung||diverr||terminated==2; }

/*
 * Command language (one per line), shared with test/api_test.c:
 *   T text                 translate (start 1)         -> phonemes
 *   X start text           translate from 'start'      -> next|phonemes
 *   H tone vol pitch speed|phonemes  speak phonemes     -> nsamples ret hash
 *   W text                 speak text                  -> nsamples hash
 *   V gender tone vol pitch speed    set voice
 *   A word|phonemes        dictionary add
 *   R word                 dictionary remove
 *   C                      dictionary clear
 * A call that makes the original abort, hang or divide by zero prints FAIL
 * (with the samples produced so far for H/W) and the TSR is reloaded.
 */
int main(int argc,char **argv){
  char line[4096];
  exe_path=argc>1?argv[1]:"SBTALKER.EXE";
  if(getenv("EMUV")) verbose=atoi(getenv("EMUV"));
  if(!boot(exe_path)) return 1;
  while(fgets(line,sizeof line,stdin)){
    char *p=line; size_t L=strlen(p); int fail=0;
    while(L&&(p[L-1]=='\n'||p[L-1]=='\r')) p[--L]=0;
    if(!strncmp(p,"T ",2)||!strncmp(p,"X ",2)){
      char out[300]; int st=1; const char *t=p+2;
      if(p[0]=='X'){ st=atoi(p+2); t=strchr(p+2,' '); t=t?t+1:""; }
      put_pstr(lin(blk_seg,blk_off+0x20),t);
      wr16(lin(blk_seg,blk_off+0x22a),(u16)st);
      api_call(0);
      if(failed()){ printf("FAIL\n"); fail=1; }
      else { get_pstr(lin(blk_seg,blk_off+0x120),out);
        if(p[0]=='X') printf("%d|%s\n",(s16)AX,out); else printf("%s\n",out); }
    } else if(!strncmp(p,"H ",2)){
      int tn,vo,pt,sp; char *bar=strchr(p,'|');
      if(!bar) continue; sscanf(p+2,"%d %d %d %d",&tn,&vo,&pt,&sp);
      wr16(lin(blk_seg,blk_off+0x222),(u16)tn); wr16(lin(blk_seg,blk_off+0x224),(u16)vo);
      wr16(lin(blk_seg,blk_off+0x226),(u16)pt); wr16(lin(blk_seg,blk_off+0x228),(u16)sp);
      put_pstr(lin(blk_seg,blk_off+0x20),bar+1);
      outlen=0; api_call(8);
      if(failed()){ printf("%ld FAIL %08lx\n",outlen,hash_out()); fail=1; }
      else printf("%ld %d %08lx\n",outlen,(s16)AX,hash_out());
    } else if(!strncmp(p,"W ",2)){
      put_pstr(lin(blk_seg,blk_off+0x20),p+2);
      outlen=0; api_call(7);
      if(getenv("SBT_DUMP")){ FILE *o=fopen(getenv("SBT_DUMP"),"ab"); if(o){ fwrite(outbuf,1,outlen,o); fclose(o);} }
      if(failed()){ printf("%ld FAIL %08lx\n",outlen,hash_out()); fail=1; }
      else printf("%ld %08lx\n",outlen,hash_out());
    } else if(!strncmp(p,"V ",2)){
      int v[5]={0,0,5,5,5}; int k; sscanf(p+2,"%d %d %d %d %d",&v[0],&v[1],&v[2],&v[3],&v[4]);
      for(k=0;k<5;k++) wr16(lin(blk_seg,blk_off+0x220+2*k),(u16)v[k]);
      api_call(2); fail=failed();
    } else if(!strncmp(p,"A ",2)){
      char *bar=strchr(p,'|'); if(!bar) continue; *bar=0;
      put_pstr(lin(blk_seg,blk_off+0x20),p+2); put_pstr(lin(blk_seg,blk_off+0x120),bar+1);
      api_call(3); fail=failed();
    } else if(!strncmp(p,"R ",2)){ put_pstr(lin(blk_seg,blk_off+0x20),p+2); api_call(5); fail=failed(); }
    else if(!strcmp(p,"C")){ wr16(lin(blk_seg,blk_off+0x22c),1); api_call(4); wr16(lin(blk_seg,blk_off+0x22c),0); fail=failed(); }
    fflush(stdout);
    if(fail){ if(!boot(exe_path)) return 1; }
  }
  return 0;
}
