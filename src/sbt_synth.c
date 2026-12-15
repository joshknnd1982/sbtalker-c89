/*
 * SmoothTalker 3.5 phoneme-to-speech synthesizer.
 *
 * This is a re-implementation of the hand-written 8086 synthesizer found in
 * SBTALKER.EXE.  It concatenates delta-coded, pitch-synchronous waveform
 * periods selected by a diphone table and adjusts timing, pitch and volume.
 * Every arithmetic step deliberately follows the 8-/16-bit semantics of the
 * original so that the produced sample stream is bit-identical.
 */
#include <string.h>
#include "sbt_internal.h"

typedef unsigned char  u8;
typedef signed char    s8;
typedef unsigned short u16;
typedef short          s16;

typedef struct {
    /* parameters */
    u16 pitch, speed, volume, tone;   /* a60 a62 a64 a66 */
    u16 tone_next;                    /* a68 */
    u16 vol_cur, vol_next;            /* a6a a6c */
    u16 ramp_fwd;                     /* a6e */
    u16 n, pos;                       /* a70 a72 */
    u16 ramp_back;                    /* a74 */
    u16 speed_cur, speed_next;        /* a76 a78 */
    s16 inton_cur, inton_next;        /* a7a a7c */
    s16 rate;                         /* a7e */
    s16 clock;                        /* a80 */
    u16 periods;                      /* a82 */
    u8  codes[264];                   /* 0x860.. (index 1..n) */
    u8  buf[256];                     /* 0x960 */
    u8  corr[256];                    /* 0xa84 */
    u8  last_raw;                     /* b84 */
    u8  seg_len;                      /* b85 */
    u8  per_len;                      /* b86 */
    u8  tmp;                          /* b87 */
    s8  stress_cur, stress_tgt, stress_next; /* b88 b89 b8a */
    u8  prev_code, cur_code;          /* b8b b8c */
    u8  unvoiced, no_join;            /* b8d b8e */
    u8  diff_prev;                    /* b8f */
    u8  last_out;                     /* b90 */
    u8  skip_trans, skip_trans_next;  /* b91 b92 */
    u8  sync_stress;                  /* b93 */
    u8  from_silence;                 /* b94 */
    int fault;                        /* 1: original would lock up/crash, 3: aborted */
    /* progress reporting and abort (not part of the original) */
    unsigned char cpos[264];          /* phoneme string index of each code */
    sbt_charpos_fn prog;
    void *puser;
    const volatile int *abortp;
    /* tempo extension (not part of the original): percent, 0 or 100 = off */
    int tempo, tacc, trep, in_rep;
    /* output */
    sbt_sample_fn emit;
    void *user;
    unsigned long count;
} Synth;

static void out(Synth *s, u8 v)
{
    if (s->fault) return;
    if (s->abortp && *s->abortp) { s->fault = 3; return; }
    s->count++;
    if (s->emit) s->emit(s->user, v);
}

/* Tempo extension (sbt_set_tempo; not part of the original).  Called once
 * for every period a segment loop is about to play.  Above 100 percent it
 * returns 1 for a share of 1 - 100/tempo of the periods, which the caller
 * then leaves out; below 100 it raises 'periods', so the caller plays the
 * period again.  Only a period of the original timeline earns repeats, and
 * a repeat (in_rep) does not run the engine's own timing clock in period():
 * otherwise the engine's slow steps would repeat the repeats without end.
 * Whole periods keep their length, so the pitch stays.  At 100 (or 0) it
 * does nothing and the output is the original's.  The segment loops set
 * trep to 0 when they start. */
static int tempo_skip(Synth *s)
{
    int t = s->tempo;
    s->in_rep = 0;
    if (t == 0 || t == 100) return 0;
    if (t > 100) {
        s->tacc += t - 100;
        if (s->tacc >= t) { s->tacc -= t; return 1; }
        return 0;
    }
    if (s->trep) { s->trep--; s->in_rep = 1; return 0; }  /* earns none */
    s->tacc += 100 - t;
    while (s->tacc >= t && s->periods < 0xff00) {
        s->tacc -= t;
        s->periods++;
        s->trep++;
    }
    return 0;
}

/* 0x523 */
static u16 timing_value(Synth *s, u16 *idx_out)
{
    s16 a = (s16)(s->speed_cur + (u16)s->inton_cur + (u16)s->rate);
    u16 i;
    if (a < 0) a = 0;
    i = (u16)a;
    if (i > 9) i = 9;
    if (idx_out) *idx_out = i;
    return sbt_timing[i];
}

/* 0x55a */
static void set_volume(Synth *s, s16 v)
{
    if (v < 0) v = 0;
    if (v >= 10) v = 9;
    s->vol_next = (u16)v;
}

/* Build a linear ramp of 'diff' over 'len' samples (the idiv/stosb loops). */
static s16 idiv8(Synth *s, s16 num, u8 den)
{
    /* 8086 'idiv r/m8': a zero divisor or a quotient that does not fit in
     * a signed byte raises a divide error in the original. */
    s16 d = (s8)den, q;
    if (d == 0) { s->fault = 1; return 0; }
    q = (s16)(num / d);
    if (q > 127 || q < -128) { s->fault = 1; return 0; }
    return q;
}

/* 0x7fe: emit one period of per_len samples.  Returns 0 normally, 1 if the
 * timing clock asked to drop this period and terminate the segment loop. */
static int period(Synth *s)
{
    u16 cx, i;
    /* in_rep and trep belong to the tempo extension and are 0 without it */
    if (!s->in_rep && ((s->from_silence & 1) || !(s->unvoiced & 1)
                       || (u16)(s->periods - s->trep) > 1)) {
        s->clock = (s16)(s->clock - 16);
        if (s->clock <= 0) {
            u16 idx;
            s->clock = (s16)(s->clock + timing_value(s, &idx));
            if (idx != 5) {
                if (idx < 5) s->periods++;
                else if (--s->periods == 0) return 1;
            }
        }
    }
    s->ramp_back = 0;
    s->ramp_fwd = 0;
    if (s->per_len == 0) { s->fault = 1; return 2; }
    if (!(s->unvoiced & 1)) {
        u8 cl = s->per_len;
        if (s->seg_len > cl) {
            u8 a = s->buf[s->seg_len - 1], b = s->buf[cl - 1];
            u8 al = (u8)(a - b);
            if (al) {
                s16 ax = (s16)((a < b ? 0xff00 : 0) | al);
                s16 bx = idiv8(s, ax, cl);
                int di = cl - 1;
                if (s->fault) return 2;
                /* a non-decreasing ramp never ends in the original */
                if ((ax >= 0 && bx + 1 <= 0) || (ax < 0 && bx - 1 >= 0)) { s->fault = 1; return 2; }
                cx = 0;
                if (ax >= 0) { bx++; do { if (di < 0) { s->fault = 1; return 2; } s->corr[di--] = (u8)ax; cx++; ax = (s16)(ax - bx); } while (ax >= 0); }
                else         { bx--; do { if (di < 0) { s->fault = 1; return 2; } s->corr[di--] = (u8)ax; cx++; ax = (s16)(ax - bx); } while (ax < 0); }
                s->ramp_back = cx;
            }
        }
    }
    if (!(s->no_join & 1)) {
        u8 a = s->last_raw, b = s->buf[0];
        u8 al = (u8)(a - b);
        if (al) {
            u16 ax = (u16)((a < b ? 0xff00 : 0) | al);
            u16 bx = (u16)idiv8(s, (s16)ax, s->per_len);
            int di = 0;
            if (s->fault) return 2;
            cx = 0;
            if (!(ax & 0x8000)) bx++; else bx--;
            if (bx == 0) { s->fault = 1; return 2; }
            for (;;) {
                if (di > 255) { s->fault = 1; return 2; }
                s->corr[di++] = (u8)ax;
                cx++;
                if (ax < bx) break;     /* sub ax,bx ; jnc */
                ax = (u16)(ax - bx);
            }
            s->ramp_fwd = cx;
        }
    }
    /* driver: begin period (al = per_len) */
    {
        const u8 *vt = sbt_volume + ((unsigned)(s->vol_cur & 0xff) << 8);
        u16 n = s->per_len;
        if (s->tone & 1) {
            u8 ah = s->diff_prev, al = 0;
            for (i = 0; i < n; i++) {
                u8 v = (u8)(s->buf[i] + s->corr[i]);
                al = (u8)(ah - v + 0x80);
                ah = v;
                al = vt[al];
                out(s, al);
            }
            s->diff_prev = ah;
            s->last_out = al;
        } else {
            u8 al = 0;
            for (i = 0; i < n; i++) {
                al = vt[(u8)(s->buf[i] + s->corr[i])];
                out(s, al);
            }
            s->last_out = al;
        }
        s->last_raw = (u8)(s->buf[(n - 1) & 0xff] + s->corr[(n - 1) & 0xff]);
    }
    /* driver: end period */
    if (s->ramp_back) {
        int di = s->per_len - 1;
        for (cx = s->ramp_back; cx; cx--) s->corr[di-- & 0xff] = 0;
    }
    if (s->ramp_fwd) {
        u16 words = (u16)((s->ramp_fwd + 1) >> 1);
        for (i = 0; i < words * 2; i++) s->corr[i & 0xff] = 0;
    }
    return 0;
}

/* 0x767: voiced segment */
static void voiced(Synth *s)
{
    s->trep = 0;
    for (;;) {
        s8 al = (s8)(s->stress_tgt - s->stress_cur);
        int sum;
        if (al) {
            if (al < 0) al = (s8)(-((-(int)al + 15) >> 4)); /* sar al,4 */
            else al = (s8)((al >> 4) + 1);
        }
        sum = (int)s->stress_cur + (int)al;
        s->stress_cur = (s8)(s->stress_cur + al);
        if (tempo_skip(s)) {            /* extension: the pitch glide goes on */
            if (--s->periods == 0) return;
            continue;
        }
        if (sum > 0) {
            u16 k, n;
            s->per_len = (u8)s->stress_cur;
            /* driver begin */
            n = s->per_len;
            for (k = 0; k < n; k++) out(s, s->last_out);
            /* driver end */
            s->per_len = s->seg_len;
        } else {
            u8 bl = s->seg_len;
            if (bl >= 0x4b) bl = (u8)(bl + (u8)s->stress_cur);
            s->per_len = bl;
        }
        if (period(s)) return;
        if (--s->periods == 0) return;
    }
}

/* 0x7cd: unvoiced segment */
static void unvoiced(Synth *s)
{
    s->tmp = (u8)(s->seg_len >> 3);
    s->per_len = (u8)(s->seg_len + s->tmp);
    s->trep = 0;
    for (;;) {
        s->per_len = (u8)(s->per_len - s->tmp);
        if (s->per_len < s->tmp) s->per_len = s->tmp;
        if (tempo_skip(s)) {            /* extension */
            if (--s->periods == 0) return;
            continue;
        }
        if (period(s)) return;
        if (--s->periods == 0) return;
    }
}

/* 0x738: pause */
static void silence(Synth *s)
{
    memset(s->buf, 0x80, 256);
    s->seg_len = 0x60;
    s->per_len = 0x60;
    s->no_join = 0;
    s->unvoiced = 1;
    s->trep = 0;
    for (;;) {
        if (tempo_skip(s)) {            /* extension */
            if (--s->periods == 0) return;
            continue;
        }
        if (period(s)) return;
        if (--s->periods == 0) return;
    }
}

/* 0x628: decode one waveform segment and play it.
 * A segment is a list of first-order deltas, Huffman-like coded: each code
 * byte (the top 8 bits of a bit window) selects a delta and its bit length;
 * length 16 escapes to a raw 8-bit delta. */
static void play_segment(Synth *s, u16 w0, u16 w1, u16 w2)
{
    u16 bx = w0 & 0xff, cx = w1, ax;
    unsigned long base;
    u8 dl = 0x80, cl = 8, ch, code;
    int di = 0;
    u16 si;

    s->seg_len = (u8)(w2 >> 8);
    s->unvoiced = s->no_join = (u8)(((w2 & 0x80) >> 7) ^ 1);
    s->periods = 1;

    /* 32-bit shuffle from the original: segment = 0x13c8 + cx, offset = si */
    {
        int i, cf;
        cf = bx & 1; bx >>= 1;
        for (i = 0; i < 4; i++) {
            int ncf = cx & 1; cx = (u16)((cx >> 1) | ((unsigned)cf << 15)); cf = ncf;
            ncf = bx & 1; bx = (u16)((bx >> 1) | ((unsigned)cf << 15)); cf = ncf;
        }
        si = (u16)((bx << 4) | (bx >> 12));
    }
    base = (unsigned long)cx * 16UL;
#define RD(o) SBT_WAVE(base + (u16)(o))
    ax = (u16)(((u16)RD(si) << 8) | RD(si + 1)); si += 2;
    s->tmp = s->seg_len;
    code = (u8)(ax >> 8);
    for (;;) {
        ch = sbt_bitlen[code];
        if (ch == 0x10) {
            if (cl == 8) {
                dl = (u8)(dl + (u8)ax);
                s->buf[di] = dl;
                ax = (u16)(((u16)RD(si) << 8) | RD(si + 1)); si += 2;
            } else {
                u8 c0 = cl, c1 = (u8)(8 - cl);
                ax = (u16)(ax << c0);
                ax = (u16)((ax & 0xff00) | RD(si)); si++;
                ax = (u16)(ax << c1);
                dl = (u8)(dl + (u8)(ax >> 8));
                s->buf[di] = dl;
                ax = (u16)(ax << c0);
                ax = (u16)((ax & 0xff00) | RD(si)); si++;
                ax = (u16)(ax << c1);
                cl = c0;
            }
        } else {
            dl = (u8)(dl + sbt_delta[code]);
            s->buf[di] = dl;
            if (cl > ch) {
                ax = (u16)(ax << ch);
                cl = (u8)(cl - ch);
            } else {
                ax = (u16)(ax << cl);
                ch = (u8)(ch - cl);
                ax = (u16)((ax & 0xff00) | RD(si)); si++;
                cl = 8;
                if (ch) {
                    ax = (u16)(ax << ch);
                    cl = (u8)(cl - ch);
                }
            }
        }
        di++;
        code = (u8)(ax >> 8);
        if (--s->tmp == 0) break;
    }
#undef RD
    memset(s->buf + s->seg_len, 0x80, (size_t)(256 - s->seg_len));
    if (s->fault) return;
    if (s->unvoiced & 1) unvoiced(s);
    else voiced(s);
}

/* 0x613 */
static void play_list(Synth *s, u16 off)
{
    for (;;) {
        u16 w0 = (u16)(sbt_seglists[off] | ((u16)sbt_seglists[off + 1] << 8));
        u16 w1, w2;
        if (w0 >> 8) return;
        w1 = (u16)(sbt_seglists[off + 2] | ((u16)sbt_seglists[off + 3] << 8));
        w2 = (u16)(sbt_seglists[off + 4] | ((u16)sbt_seglists[off + 5] << 8));
        off = (u16)(off + 6);
        play_segment(s, w0, w1, w2);
        if (s->fault) return;
    }
}

/* 0x56d */
static void play_phoneme(Synth *s, u8 code)
{
    u16 idx, si;
    s->cur_code = code;
    idx = (u16)(s->prev_code * 0x30 + code);
    if (s->skip_trans != 1) {
        si = sbt_diphone[0][idx];
        if (si != 0xffff) {
            s->from_silence = (u8)(s->prev_code == 0);
            play_list(s, si);
            if (s->fault) return;
        }
    }
    s->stress_tgt = s->stress_next;
    if (s->sync_stress == 1) {
        s->stress_cur = s->stress_next;
        s->sync_stress = 0;
    }
    s->rate = (s16)(s8)(((s16)s->stress_next * 2) / 19);
    s->speed_cur = s->speed_next;
    s->inton_cur = s->inton_next;
    s->inton_next = 0;
    s->clock = (s16)timing_value(s, 0);
    s->vol_cur = s->vol_next;
    s->tone = s->tone_next;
    s->skip_trans = s->skip_trans_next;
    if (s->skip_trans_next != 1) {
        si = sbt_diphone[1][idx];
        if (si != 0xffff) {
            s->from_silence = (u8)(s->cur_code == 0);
            play_list(s, si);
        }
    }
    s->prev_code = s->cur_code;
}

static int clamp09(int v) { if (v < 0) v = 0; if (v > 9) v = 9; return v; }

/* Parse the phoneme string into internal codes (0x1a2..0x2f6).
 * Returns 0 on success, -1 for the special "UI" terminator, or the 1-based
 * position of the offending character. */
static int parse(Synth *s, const unsigned char *str, int len)
{
    int pos = 0, si = 0;
    u16 n = 0;
    for (;;) {
        u8 al;
        int k;
        pos++;
        for (k = n + 1; k < 264; k++) s->cpos[k] = (u8)si;
        if (pos > len) break;
        al = str[si++];
        if (al > 0x7e) return pos;
        if (al <= 0x20) { al = 0x20; goto single; }
        if (al < 0x41) goto single;
        if (al > 0x5a) {
            if (al != 0x6a) goto single;
            s->codes[++n] = 0x13;
            s->codes[++n] = 0x1c;
            continue;
        }
        if (al == 'B') { al = 'V'; goto single; }
        if (al == 'T') {
            if (str[si] == 'H' || str[si] == 'X') goto pair;
            al = 'W'; goto single;
        }
        if (al == 'S') {
            u8 d;
            if (str[si] == 'H') goto pair;
            pos++; d = str[si++];
            if (d > '9' || d < '0') return pos;
            al = (u8)(d - '0' + 0x41); goto single;
        }
        if (al == 'D') {
            if (str[si] == 'H' || str[si] == 'X') goto pair;
            if (str[si] < '0' || str[si] > '9') return pos;
            al = 'U'; goto single;
        }
        if (al == 'V') {
            u8 d;
            pos++; d = str[si++];
            if (d > '9' || d < '0') return pos;
            al = (u8)(d - '0' + 0x4b); goto single;
        }
        if (al == 'C') {
            if (str[si] != 'H') goto pair;
            s->codes[++n] = 0x0d;
            al = 'S'; goto pair;
        }
        if (al == 'W') {
            if (str[si] != 'H') goto pair;
            s->codes[++n] = 0x22;
            pos++; si++;
            al = 'w'; goto single;
        }
    pair:
        {
            u8 b1 = al, b2, h;
            h = sbt_letter_hash[b1 - 0x41];
            pos++;
            b2 = str[si++];
            if (b2 < 0x41 || b2 > 0x5a) return pos;
            h = (u8)(h + sbt_letter_hash[b2 - 0x41]);
            if (sbt_pair_names[2 * h] != b1 || sbt_pair_names[2 * h + 1] != b2) return pos;
            if (h == 26) return -1;
            al = sbt_char_codes[h];
            if (al == 0xff) return pos;
            s->codes[++n] = al;
            continue;
        }
    single:
        al = sbt_char_codes[al];
        if (al == 0xff) return pos;
        s->codes[++n] = al;
    }
    s->codes[++n] = 0;
    s->n = n;
    return 0;
}

/* Synthesize a phoneme string held in a 256-byte Pascal buffer (bytes after
 * the string are visible to the parser's look-ahead, as in the original).
 * Parameters are 16-bit words as passed to the original routine. */
static int synth_body(sbt_engine *e, Synth *s, const unsigned char *pbuf, int tone, int pitch,
                   int speed, int volume, sbt_sample_fn emit, void *user,
                   unsigned long *nsamples)
{
    unsigned char str[260];
    int len, r;

    {   /* keep the hooks across the reset */
        sbt_charpos_fn prog = s->prog;
        void *pu = s->puser;
        const volatile int *ap = s->abortp;
        int tempo = s->tempo;
        memset(s, 0, sizeof *s);
        s->prog = prog; s->puser = pu; s->abortp = ap; s->tempo = tempo;
    }
    /* the only synthesizer variable that survives between calls */
    s->from_silence = e->syn_from_silence;
    s->emit = emit; s->user = user;
    if (nsamples) *nsamples = 0;

    len = pbuf[0];
    memset(str, 0, sizeof str);
    memcpy(str, pbuf + 1, 259);        /* callers provide >= 260 bytes */

    s->pitch  = (u16)clamp09((short)pitch);
    s->speed  = (u16)clamp09((short)speed);
    s->volume = (u16)clamp09((short)volume);
    s->tone   = (u16)((tone & 0xff) ? 1 : 0);
    if (len == 0) return 0;

    r = parse(s, str, len);
    if (r == -1) return 0;
    if (r) return r;

    s->prev_code = 0;
    s->per_len = 0;
    s->skip_trans = 1; s->skip_trans_next = 0; s->sync_stress = 1;
    s->stress_tgt = s->stress_next = (s8)(u8)((5 - (int)s->pitch) * 10);
    s->rate = (s16)(s8)(((s16)s->stress_tgt * 2) / 19);
    s->inton_cur = 0; s->inton_next = 0;
    s->speed_cur = s->speed_next = s->speed;
    s->tone_next = s->tone;
    s->clock = (s16)timing_value(s, 0);
    s->diff_prev = 0x80; s->last_out = 0x80; s->last_raw = 0x80;
    set_volume(s, (s16)(s->volume + s->tone));
    s->unvoiced = 0;
    s->pos = 1;
    /* driver: init */
    for (;;) {
        u8 al;
        if (s->fault) break;
        al = s->codes[s->pos];
        if (s->prog) s->prog(s->puser, s->cpos[s->pos], s->count);
        if (al < 0x2c) {
            play_phoneme(s, al);
        } else if (al < 0x2e) {
            u8 bl = (u8)(s->codes[s->pos + 1] - 0x37);
            if (s->codes[s->pos + 1] > 0x37 || (s8)bl <= -10) bl = 0xfb;
            else s->pos++;
            if (al == 0x2c) bl = (u8)-bl;
            s->inton_next = (s16)(s8)bl;
        } else if (al < 0x38) {
            u8 v = (u8)((s8)((s16)((s16)(al - 0x2d) - (s16)s->pitch)) * 10);
            u8 nx = s->codes[s->pos + 1];
            u8 bl = (u8)(nx - 0x37);
            if (!(nx > 0x37) && !((s8)bl <= -10)) {
                s->pos++;
                v = (u8)(v + bl);
            }
            s->stress_next = (s8)v;
            if (s->prev_code == 0) s->stress_cur = (s8)v;
        } else if (al < 0x40) {
            if (al == 0x38) {
                if (s->stress_next >= -50) s->stress_next = (s8)(s->stress_next - 10);
            } else {
                if (s->stress_next <= 70) s->stress_next = (s8)(s->stress_next + 10);
            }
        } else if (al < 0x4a) {
            u16 ax = (u16)(al + s->speed);
            if (ax < 0x45) ax = 0; else ax = (u16)(ax - 0x45);
            if (ax > 9) ax = 9;
            s->speed_next = ax;
        } else if (al < 0x54) {
            set_volume(s, (s16)(al + s->tone_next + s->volume - 0x4f));
        } else if (al == 0x54) {
            u8 a, bl; u16 ax;
            s->skip_trans_next = 1;
            play_phoneme(s, 0);
            s->skip_trans_next = 0;
            a = (u8)-(u8)(s->codes[s->pos + 1] - 0x37);
            ax = (u16)(a * 10);
            s->pos++;
            {
                u8 nx = s->codes[s->pos + 1];
                bl = (u8)(nx - 0x37);
                if (!(nx > 0x37) && !((s8)bl <= -10)) {
                    s->pos++;
                    bl = (u8)-bl;
                    ax = (u16)((ax & 0xff00) | (u8)((u8)ax + bl));
                }
            }
            ax = (u16)((u8)ax * 0x45);
            ax = (u16)((ax >> 3) + ((ax >> 2) & 1));
            if (ax) {
                s->periods = ax;
                s->skip_trans = 0;
                silence(s);
                s->skip_trans = 1;
            }
        } else if (al < 0x57) {
            u16 v = (u16)(al & 1);
            if (v != s->tone_next) {
                s->tone_next = v;
                set_volume(s, (s16)(v * 2 - 1 + s->vol_next));
            }
        } else if (al == 0x57) {
            s->sync_stress = 1;
        }
        s->pos++;
        if (s->n < s->pos) break;
        if (s->n == s->pos) s->skip_trans_next = 1;
    }
    /* driver: end */
    if (nsamples) *nsamples = s->count;
    if (s->fault == 3) return SBT_ERR_ABORTED;
    return s->fault ? SBT_ERR_LOCKUP : 0;
}

int sbt_synth_pstr(sbt_engine *e, const unsigned char *pbuf, int tone, int pitch,
                   int speed, int volume, sbt_sample_fn emit, void *user,
                   unsigned long *nsamples, sbt_charpos_fn prog, void *puser)
{
    Synth st;
    int r;
    st.prog = prog;
    st.puser = puser;
    st.abortp = &e->abort_flag;
    st.tempo = e->tempo;
    r = synth_body(e, &st, pbuf, tone, pitch, speed, volume, emit, user, nsamples);
    e->syn_from_silence = st.from_silence;
    return r;
}

int sbt_synthesize(sbt_engine *e, const char *phonemes, const sbt_voice *voice,
                   sbt_sample_fn emit, void *user, unsigned long *nsamples)
{
    sbt_voice def;
    if (!voice) { sbt_voice_default(&def); voice = &def; }
    sbt_put_text(e, phonemes);
    return sbt_synth_pstr(e, SBT_TEXT(e), voice->tone, voice->pitch, voice->speed,
                          voice->volume, emit, user, nsamples, 0, 0);
}
