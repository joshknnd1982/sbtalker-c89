/*
 * Internal declarations for the SmoothTalker 3.5 re-implementation.
 * Comments of the form 0x1234 / DGROUP:1234 refer to the code offset or data
 * address in the original SBTALKER.EXE the code was derived from.
 */
#ifndef SBT_INTERNAL_H
#define SBT_INTERNAL_H

#include <setjmp.h>
#include <limits.h>
#include "sbtalker.h"

/* The engine emulates 8-bit and 16-bit two's complement arithmetic of the
 * original 8086 code using unsigned char and short. */
#if CHAR_BIT != 8 || USHRT_MAX != 0xffff
#error "sbtalker needs 8-bit chars and 16-bit shorts"
#endif

#define SBT_FRAME_SIZE 520
#define SBT_TEXT(e) ((e)->api_block + 0x20)
#define SBT_OUT(e)  ((e)->api_block + 0x120)

/* user exception dictionary node (binary search tree, as in the original) */
typedef struct sbt_dict_node {
    unsigned char word[256];         /* Pascal string */
    unsigned char phon[256];         /* Pascal string */
    struct sbt_dict_node *left, *right;
} sbt_dict_node;

struct sbt_engine {
    jmp_buf jb;
    /* the TSR's API block: header (+0x00), text buffer (+0x20) and output
     * buffer (+0x120).  The buffers are not cleared between calls, as in the
     * original.  The header is left zero here (the original's contains
     * load-address dependent pointers). */
    unsigned char api_block[0x220];
    unsigned char tmp[256];
    unsigned char frame[SBT_FRAME_SIZE];
    /* translator globals (original DGROUP offsets in comments) */
    unsigned char dict_on;           /* 0042 */
    sbt_dict_node *dict;             /* 0044 */
    unsigned char prev_tok;          /* 004a */
    unsigned char tok;               /* 004c */
    unsigned char numform;           /* 004e */
    unsigned char caps;              /* 0050 */
    unsigned char has_lower;         /* 0052 */
    unsigned char has_vowel;         /* 0054 */
    unsigned char money;             /* 0056 */
    unsigned char grouped;           /* 0058 */
    unsigned char quote;             /* 005a */
    unsigned char g5c;               /* 005c */
    short nest;                      /* 005e */
    unsigned char ovf[256];          /* 0060 */
    short pos;                       /* 0160 */
    unsigned char peek;              /* 0162 */
    unsigned char cur;               /* 0164 */
    short vsp;                       /* 0166 */
    unsigned char tone_set;          /* 0168 */
    unsigned char tone_cur;          /* 016a */
    unsigned char gender_set;        /* 016c */
    unsigned char gender_cur;        /* 016e */
    unsigned char rec[10][8];        /* 048c voice records */
    unsigned char syn_from_silence;  /* synthesizer DGROUP:0B94 */
    /* source tracking and abort (not part of the original) */
    const unsigned char *tag_out_buf;
    unsigned short tag_out[264], tag_ovf[264];
    unsigned short cur_tag;
    int tag_insert_before;
    volatile int abort_flag;
    int tempo;                       /* sbt_set_tempo; 0 means 100 */
};

int sbt_ps_less(const unsigned char *a, const unsigned char *b);
int sbt_translate_buf(sbt_engine *e, const unsigned char *text, unsigned char *out, int start);
void sbt_put_text(sbt_engine *e, const char *s);
/* progress hook: phoneme string character 'pos' starts at 'sample' */
typedef void (*sbt_charpos_fn)(void *user, int pos, unsigned long sample);
int sbt_synth_pstr(sbt_engine *e, const unsigned char *pbuf, int tone, int pitch,
                   int speed, int volume, sbt_sample_fn emit, void *user,
                   unsigned long *nsamples, sbt_charpos_fn prog, void *puser);

/* ---- synthesizer tables (sbt_synth_data.c) ---- */
extern const unsigned char  sbt_letter_hash[26];
extern const unsigned char  sbt_pair_names[118];
extern const unsigned char  sbt_char_codes[128];
extern const unsigned short sbt_timing[10];
extern const unsigned char  sbt_volume[2560];
extern const unsigned short sbt_diphone[2][2304];
extern const unsigned char  sbt_delta[256];
extern const unsigned char  sbt_bitlen[256];
extern const unsigned char  sbt_seglists[15344];
extern const unsigned char *const sbt_wave[6];   /* 86208 bytes in 16K chunks */
#define SBT_WAVE(off) (sbt_wave[(off) >> 14][(off) & 16383])

/* ---- translator tables (sbt_trans_data.c) ---- */
extern const unsigned char sbt_dgroup[8384];
extern const unsigned char sbt_rules[18610];

#endif
