#ifndef CPU_H
#define CPU_H
typedef unsigned char u8; typedef signed char s8;
typedef unsigned short u16; typedef short s16;
typedef unsigned int u32; typedef int s32;
#define MEMSIZE (0x110000)
typedef struct { u16 r[8]; u16 s[4]; u16 ip; u16 fl; } CPU;
extern unsigned char mem[MEMSIZE];
extern CPU c;
extern int halted;
extern unsigned char *covmap;
extern unsigned char *rdmap,*wrmap;
extern long long icount;
u8 rd8(u32 a); u16 rd16(u32 a); void wr8(u32 a,u8 v); void wr16(u32 a,u16 v);
u32 lin(u16 s,u16 o);
void push16(u16 v); u16 pop16(void);
void step(void);
void do_int(int n);
#endif
