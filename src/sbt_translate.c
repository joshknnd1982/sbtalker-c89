/*
 * SmoothTalker 3.5 English text to phoneme translator.
 *
 * Re-implementation of the MS-Pascal translator and the hand written
 * letter-to-sound rule engine contained in SBTALKER.EXE.  Strings are Pascal
 * strings (length byte followed by up to 255 characters) exactly as in the
 * original, because several behaviours depend on that representation.
 */
#include <string.h>
#include <setjmp.h>
#include "sbt_internal.h"

typedef unsigned char  u8;
typedef signed char    s8;
typedef short          s16;
typedef unsigned short u16;

#define DG(a)  (sbt_dgroup + (a))
#define RS(a)  (sbt_rules + ((a) - 0x2ea))

/* ------------------------------------------------------------------ */
/* Runtime helpers (MS Pascal run-time semantics)                     */
/* ------------------------------------------------------------------ */

static void rt_error(sbt_engine *E) { longjmp(E->jb, 1); }

/* Source tracking (no effect on the output): every character of the output
 * and overflow buffers carries the 1-based text position of the token that
 * produced it, so callers can relate phonemes, and samples, to the text. */
static unsigned short *tags_of(sbt_engine *E, const u8 *buf)
{
    if (buf == E->tag_out_buf) return E->tag_out;
    if (buf == E->ovf) return E->tag_ovf;
    return 0;
}

/* set membership, MSB-first bit order, set of (maxb+1) bytes */
static int in_set(const u8 *set, unsigned maxb, unsigned elem)
{
    unsigned i = (elem & 0xffff) >> 3;
    if (i > maxb) return 0;
    return (set[i] >> (7 - (elem & 7))) & 1;
}
#define INSET(addr, maxb, c) in_set(DG(addr), (maxb), (u8)(c))

/* copy a Pascal string limited to (size-1) characters */
static void ps_copy(u8 *dst, const u8 *src, unsigned size)
{
    unsigned n = src[0];
    if (n > size - 1) n = size - 1;
    dst[0] = (u8)n;
    memmove(dst + 1, src + 1, n);
}

static int ps_eq(const u8 *a, const u8 *b)
{
    unsigned i;
    if (a[0] != b[0]) return 0;
    for (i = 1; i <= a[0]; i++) if (a[i] != b[i]) return 0;
    return 1;
}

/* Insert n bytes 'src' into 'dst' at 'pos' */
static void ps_insert(sbt_engine *E, const u8 *src, unsigned n, u8 *dst,
                      unsigned maxlen, int pos)
{
    unsigned len = dst[0];
    unsigned short *tg = tags_of(E, dst), tag;
    unsigned i;
    if ((int)(len + n) > (int)maxlen || (int)(len + 1) < pos) rt_error(E);
    if (tg) {
        /* inserted characters belong to the current token, or (pitch digits
         * inserted by the intonation pass) to the character they precede */
        tag = E->tag_insert_before && pos <= (int)len ? tg[pos] : E->cur_tag;
        memmove(tg + pos + n, tg + pos, (size_t)(len - pos + 1) * sizeof *tg);
        for (i = 0; i < n; i++) tg[pos + i] = tag;
    }
    memmove(dst + pos + n, dst + pos, (size_t)(len - pos + 1));
    memmove(dst + pos, src, n);
    dst[0] = (u8)(len + n);
}

static void ps_delete(sbt_engine *E, u8 *s, int pos, int count)
{
    unsigned len = s[0];
    unsigned short *tg = tags_of(E, s);
    if ((u16)(pos + count - 1) > len) rt_error(E);
    s[0] = (u8)(len - count);
    if (tg) memmove(tg + pos, tg + pos + count, (size_t)(u8)(s[0] - pos + 1) * sizeof *tg);
    memmove(s + pos, s + pos + count, (size_t)(u8)(s[0] - pos + 1));
}

/* s := s + n bytes (concatenation with length check) */
static void ps_concat(sbt_engine *E, u8 *dst, unsigned maxlen, const u8 *src, unsigned n)
{
    if ((int)(dst[0] + n) > (int)maxlen) rt_error(E);
    memmove(dst + dst[0] + 1, src, n);
    dst[0] = (u8)(dst[0] + n);
}

/* Copy(src, start, count) (0x019f) */
static void ps_sub(u8 *dst, const u8 *src, int start, int count)
{
    int i;
    dst[0] = (u8)count;
    for (i = 1; i <= count; i++) dst[i] = src[start + i - 1];
}

/* A string passed by value from a constant of 'nbytes' bytes: the rest of
 * the 256-byte copy comes from DGROUP:1BC2. */
static const u8 *byval(sbt_engine *E, unsigned addr, unsigned nbytes)
{
    memcpy(E->tmp, DG(addr), nbytes);
    memcpy(E->tmp + nbytes, DG(0x1bc2), 256 - nbytes);
    return E->tmp;
}

/* ------------------------------------------------------------------ */
/* Frames of the nested Pascal procedures                             */
/* ------------------------------------------------------------------ */

typedef struct {                 /* 0x3d66 */
    const u8 *text;              /* [bp+0c] */
    u8 *out;                     /* [bp+08] */
    s16 pitch, speed, volume;    /* [bp-04] [bp-06] [bp-08] */
} FTrans;

typedef struct {                 /* 0x3cc9 */
    u8 mem[SBT_FRAME_SIZE];      /* num at [bp-200], word at [bp-100] */
} FToken;
#define NUM(T)  ((T)->mem)
#define WORD(T) ((T)->mem + 256)

typedef struct {
    sbt_engine *E;
    FTrans *tr;
    FToken *tk;
} Ctx;

#define CUR   (E->cur)
#define POS   (E->pos)
#define TEXT  (C->tr->text)
#define OUT   (C->tr->out)

/* 0x11a0 */
static void next_char(Ctx *C)
{
    sbt_engine *E = C->E;
    if ((s16)TEXT[0] < POS) {
        CUR = 0;
    } else {
        CUR = TEXT[POS];
        if (CUR < 0x20) CUR = 0x20;
        if (INSET(0x1cdc, 0xf, CUR)) {
            CUR = (u8)(CUR - 0x20);
            E->caps = 0;
        }
    }
    POS++;
}

/* 0x109f: append phonemes to the output (or to the overflow buffer) */
static void add_phon(Ctx *C, const u8 *s)
{
    sbt_engine *E = C->E;
    u8 *out = OUT;
    unsigned L = out[0];
    if ((int)(s[0] + L) >= 0xf0 || E->ovf[0] != 0) {
        ps_insert(E, s + 1, s[0], E->ovf, 0xff, E->ovf[0] + 1);
        return;
    }
    if (L == 0) {
        unsigned i;
        ps_copy(out, s, 0x100);
        for (i = 1; i <= out[0]; i++) E->tag_out[i] = E->cur_tag;
        return;
    }
    if (ps_eq(s, DG(0x1cd8)) && out[L] == '\\') { ps_delete(E, out, L, 1); return; }
    if (ps_eq(s, DG(0x1cda)) && out[L] == '/')  { ps_delete(E, out, L, 1); return; }
    ps_insert(E, s + 1, s[0], out, 0xff, L + 1);
}

#define ADD(addr, n)  add_phon(C, byval(E, (addr), (n)))

/* a short local string passed by value */
static const u8 *byval_local(sbt_engine *E, const u8 *t, unsigned nbytes)
{
    memcpy(E->tmp, t, nbytes);
    memcpy(E->tmp + nbytes, DG(0x1bc2), 256 - nbytes);
    return E->tmp;
}

/* 0x1261: collect characters of set 'S' into 'dst' */
static void collect(Ctx *C, const u8 *S, u8 *dst)
{
    sbt_engine *E = C->E;
    int i = 0;
    dst[0] = 0;
    do {
        i++;
        ps_insert(E, DG(0x1ced), 1, dst, 0xff, i);
        dst[i] = CUR;
        if (in_set(DG(0x190), 0x1f, CUR) || in_set(DG(0x1cee), 0x0b, CUR))
            E->has_vowel = 1;
        next_char(C);
    } while (in_set(S, 0x1f, CUR) && i != 0x78);
}

/* sets passed by value to collect() */
static const u8 *set_digits(void) { return DG(0x170); }

/* 0x16ff */
static int all_zero(const u8 *s)
{
    int ok = 1, i = 1;
    while ((int)s[0] >= i && ok) {
        if (s[i] == '0') i++; else ok = 0;
    }
    return ok;
}

/* ------------------------------------------------------------------ */
/* Numbers                                                            */
/* ------------------------------------------------------------------ */

/* 0x1742: say the digit string 'd'
 *  mode 0: digit by digit, 1: cardinal, 2: ordinal, 3: leading-zero group */
static void say_number(Ctx *C, int mode, const u8 *d)
{
    sbt_engine *E = C->E;
    u8 tmp[256];
    int n, v;

    if (mode == 0) {
        int i, L = d[0];
        for (i = 1; i <= L; i++) ADD(0x128 + d[i] * 10, 10);
        return;
    }
    if (mode == 3) {
        u8 sub[256];
        ps_sub(sub, d, 2, d[0] - 1);
        if (all_zero(sub)) say_number(C, 1, d);
        else say_number(C, 0, d);
        return;
    }
    if (d[0] > 0x24) { say_number(C, 0, d); return; }
    n = d[0];
    if (n > 3) {
        if (!(E->money & 1) && !(E->grouped & 1) && n == 4 && CUR != '.' &&
            (d[2] != '0' || d[3] != '0')) {
            ps_copy(tmp, DG(0x1d5c), 3);
            tmp[1] = d[1]; tmp[2] = d[2];
            say_number(C, 1, tmp);
            if (d[3] == '0' && d[4] == '0' && d[1] != '0') {
                ADD(0x1d60, 12);
            } else {
                tmp[1] = d[3]; tmp[2] = d[4];
                say_number(C, 1, tmp);
            }
            return;
        }
        ps_sub(tmp, d, 1, ((n + 2) % 3) + 1);
        for (;;) {
            n -= tmp[0];
            if (!all_zero(tmp)) {
                say_number(C, 1, tmp);
                if (n == 3) {
                    ADD(0x1d6c, 12);
                } else {
                    ADD(0x3f8 + (n / 3) * 8, 8);
                    ADD(0x1d78, 10);
                }
            }
            ps_copy(tmp, DG(0x1d82), 4);
            {
                int k = d[0] - n;
                tmp[1] = d[k + 1]; tmp[2] = d[k + 2]; tmp[3] = d[k + 3];
            }
            if (E->ovf[0] > 0x96) return;
            if (n == 3) break;
        }
    }
    if (n == 3) {
        v = d[d[0] - 2] - '0';
        if (v != 0) {
            ADD(0x308 + v * 10, 10);
            ADD(0x1d86, 10);
        }
        n = 2;
    }
    if (n == 2) {
        int L = d[0];
        v = (s16)(d[L - 1] * 10 + d[L] - 0x210);
        if (v >= 20) {
            ADD(0x390 + (v / 10) * 12, 12);
            n = 1;
        } else if (v >= 10) {
            if (v >= 16) {
                ADD(0x2a4 + v * 10, 10);
                ADD(0x1d90, 6);
            } else {
                ADD(0x308 + v * 10, 10);
            }
            if (mode == 2) {
                u8 *o = OUT;
                if (o[o[0]] == 'v') o[o[0]] = 'f';
                ADD(0x1d96, 4);
            }
            n = 0;
        } else {
            n = 1;
        }
    }
    if (n == 1) {
        int L = d[0];
        v = d[L] - '0';
        if ((v != 0 || L == 1) || all_zero(d)) {
            if (mode == 2 && v <= 5) {
                ADD(0x2cc + v * 10, 10);
            } else {
                ADD(0x308 + v * 10, 10);
                if (mode == 2) ADD(0x1d9a, 4);
            }
        } else if (mode == 2) {
            u8 *o = OUT;
            unsigned ol = o[0];
            if (o[ol - 1] == 'I' && o[ol] == 'Y') ADD(0x1d9e, 4);
            ADD(0x1da2, 4);
        }
    }
}

/* 0x1db1: value of the trailing digits of s (0 if not all digits) */
static s16 parse_cents(const u8 *s)
{
    s16 mul = 1, res = 0;
    int i = s[0] + 1;
    do {
        u8 c;
        i--;
        c = s[i];
        if (INSET(0x1da6, 7, c)) {
            res = (s16)(res + (s16)(c - 0x30) * mul);
            mul = (s16)(mul * 10);
        }
    } while (i != 1 && INSET(0x1dae, 7, s[i]));
    if (!INSET(0x1db6, 7, s[i])) res = 0;
    return res;
}

/* 0x1ec7: read an integer; -1 if nothing collected */
static s16 read_int(Ctx *C, u8 *buf)
{
    s16 v = 0;
    int i, L;
    collect(C, set_digits(), buf);
    L = buf[0];
    for (i = 1; i <= L; i++) v = (s16)(v * 10 + buf[i] - 0x30);
    return L > 0 ? v : -1;
}

/* 0x1e4e */
static void say_2digit(Ctx *C, u8 *buf, s16 n)
{
    ps_copy(buf, DG(0x1dbe), 3);
    if (n >= 10) buf[1] = (u8)(n / 10 + 0x30);
    n = (s16)(n % 10);
    buf[2] = (u8)(n + 0x30);
    say_number(C, 1, buf);
}

/* 0x1f63 */
static void say_month(Ctx *C, s16 m)
{
    sbt_engine *E = C->E;
    switch (m) {
    case 1:  ADD(0x1dc2, 14); break;
    case 2:  ADD(0x1dd0, 14); break;
    case 3:  ADD(0x1dde, 8); break;
    case 4:  ADD(0x1de6, 8); break;
    case 5:  ADD(0x1dee, 4); break;
    case 6:  ADD(0x1df2, 6); break;
    case 7:  ADD(0x1df8, 8); break;
    case 8:  ADD(0x1e00, 8); break;
    case 9:  ADD(0x1e08, 12); break;
    case 10: ADD(0x1e14, 10); break;
    case 11: ADD(0x1e1e, 12); break;
    case 12: ADD(0x1e2a, 12); break;
    default: break;
    }
}

/* 0x21f1: dates (m/d/y, m-d-y) and times (h:m[:s]) */
static int date_time(Ctx *C)
{
    sbt_engine *E = C->E;
    u8 buf[256];
    u8 sep = '/';
    s16 savepos = POS, a, b, c;
    u8 savecur = CUR;

    a = read_int(C, buf);
    if (a < 0) goto fail;
    if (CUR == '-') sep = '-';
    if (CUR == sep) {
        next_char(C);
        b = read_int(C, buf);
        if (b < 0) goto fail;
        if (CUR != sep) goto fail;
        next_char(C);
        c = read_int(C, buf);
        if (c < 0) goto fail;
        if (c >= 0x76c) c = (s16)(c - 0x76c);
        if (a == 0 || a > 12 || b > 31 || c > 99) goto fail;
        say_month(C, a);
        say_2digit(C, buf, b);
        ps_copy(buf, DG(0x1e36), 3);
        say_number(C, 1, buf);
        say_2digit(C, buf, c);
        return 1;
    }
    if (CUR != ':') goto fail;
    next_char(C);
    b = read_int(C, buf);
    if (b < 0) goto fail;
    if (a > 24 || b > 59) goto fail;
    c = 0;
    if (CUR == ':') {
        next_char(C);
        c = read_int(C, buf);
        if (c < 0) goto fail;
    }
    say_2digit(C, buf, a);
    say_2digit(C, buf, b);
    if (c != 0) {
        ADD(0x1e3a, 6);
        say_2digit(C, buf, c);
        ADD(0x1e40, 10);
    }
    return 1;
fail:
    POS = savepos;
    CUR = savecur;
    return 0;
}

/* 0x23ed: a token starting with a digit */
static void number(Ctx *C)
{
    sbt_engine *E = C->E;
    u8 *num = NUM(C->tk), *word = WORD(C->tk);
    u8 buf[256], buf2[256];

    E->caps = 1;
    E->tok = 1;
    E->numform = 1;
    if (date_time(C)) return;
    collect(C, set_digits(), num);
    E->grouped = 0;
    while (CUR == ',' && (s16)TEXT[0] >= POS && INSET(0x170, 0x1f, TEXT[POS])) {
        E->grouped = 1;
        next_char(C);
        collect(C, set_digits(), buf2);
        ps_concat(E, num, 0xff, buf2 + 1, buf2[0]);
    }
    if (INSET(0x1e4a, 0xb, CUR)) {
        u8 set[32];
        memset(set, 0, sizeof set);
        memcpy(set, DG(0x1e56), 12);
        collect(C, set, word);
        E->peek = num[num[0]];
        if ((E->peek == '1' && ps_eq(word, DG(0x1e62))) ||
            (E->peek == '2' && (ps_eq(word, DG(0x1e66)) || ps_eq(word, DG(0x1e68)))) ||
            (E->peek == '3' && (ps_eq(word, DG(0x1e6c)) || ps_eq(word, DG(0x1e6e)))) ||
            (INSET(0x1e72, 7, E->peek) && ps_eq(word, DG(0x1e7a)))) {
            E->numform = 2;
        } else {
            POS = (s16)(POS - word[0]);
            CUR = word[1];
        }
        say_number(C, E->numform, num);
        goto tail;
    }
    if (CUR == '-' && num[0] > 2 && (s16)TEXT[0] >= POS && INSET(0x170, 0x1f, TEXT[POS]))
        E->numform = 3;
    if (E->prev_tok == 1 && CUR == '/') ADD(0x1e7e, 6);
    say_number(C, E->numform, num);
    while (CUR == '-' && (s16)TEXT[0] >= POS && INSET(0x170, 0x1f, TEXT[POS])) {
        next_char(C);
        ADD(0x1e84, 2);
        collect(C, set_digits(), num);
        if (num[0] > 2) E->numform = 3;
        else if (E->numform != 3) E->numform = 1;
        say_number(C, E->numform, num);
    }
    if (CUR == '/' && (s16)TEXT[0] >= POS && INSET(0x170, 0x1f, TEXT[POS])) {
        next_char(C);
        collect(C, set_digits(), buf);
        if (CUR == '/') {
            ADD(0x1e86, 2);
            say_number(C, E->numform, buf);
        } else if (ps_eq(buf, DG(0x1e88))) {
            ADD(0x1e8a, 4);
            if (ps_eq(num, DG(0x1e8e))) ADD(0x1e90, 2);
            else ADD(0x1e92, 4);
        } else {
            say_number(C, 2, buf);
            if (!ps_eq(num, DG(0x1e96))) {
                u8 *o = OUT;
                E->peek = o[o[0]];
                if (E->peek == 'd') ADD(0x1e98, 2);
                else ADD(0x1e9a, 2);
            }
        }
    }
    if (E->money & 1) {
        ADD(0x1e9c, 8);
        if (!ps_eq(num, DG(0x1ea4))) ADD(0x1ea6, 2);
    }
    if (CUR == '.' && (s16)TEXT[0] >= POS && INSET(0x170, 0x1f, TEXT[POS])) {
        next_char(C);
        collect(C, set_digits(), buf);
        if (E->money & 1) {
            s16 cents = parse_cents(buf);
            if (cents != 0) {
                ADD(0x1ea8, 6);
                say_number(C, 1, buf);
                ADD(0x1eae, 6);
                if (cents != 1) ADD(0x1eb4, 2);
            }
        } else {
            ADD(0x1eb6, 6);
            say_number(C, 0, buf);
        }
    }
tail:
    E->money = 0;
    if (CUR == '\'' && (s16)TEXT[0] >= POS && INSET(0x1ebc, 0xf, TEXT[POS])) {
        u8 *o;
        next_char(C);
        next_char(C);
        o = OUT;
        if (INSET(0x1ecc, 0xf, o[o[0]])) ADD(0x1edc, 4);
        ADD(0x1ee0, 2);
    }
}

/* ------------------------------------------------------------------ */
/* Letter-to-sound rules (segment 054F:0010)                          */
/* ------------------------------------------------------------------ */

#define RB(off)   (*RS(off))
#define SYM(b)    (*RS(0x49fe + (b)))
#define CLS(c)    (*RS(0x4a9c + (c)))
#define CLS2(b)   (*RS(0x4a3c + (b)))

/* 'in' points to a Pascal string inside a frame buffer, so that in[-1] and
 * the bytes past the string are the same neighbouring bytes as in the
 * original. */
static void lts_rules(u8 *in, u8 *out)
{
    u8 save = in[0];
    unsigned len = save;
    int si, sav8, after, dir, mark;
    u16 base, di, dx;
    unsigned outlen = 0;
    u8 al, last, c1;

    in[0] = ' ';
    in[len + 1] = ' ';
    si = 1;
    for (;;) {
        al = in[si++];
        if (al == ' ') break;
        dx = 0;
        while (al == '\'' || al == '.') {
            al = in[si++];
            if (al == ' ') goto done;
        }
        base = (u16)((RB(0x326 + 2 * al) | ((u16)RB(0x327 + 2 * al) << 8)) + 0x3fe);
        sav8 = si;
    next_rule:
        di = (u16)(base + dx);
        base = di;
        dx = RB(di);
        si = sav8;
        for (;;) {
            di++;
            al = in[si++];
            if (al != SYM(RB(di))) break;
        }
        if (RB(di) < 0x3e) goto next_rule;
        dir = -1;
        si--;
        after = si;
        si = sav8 - 2;
    context:
        mark = -1;
        for (;;) {
            int ok;
            di++;
            last = RB(di);
            if (last < 0x3e) {
                c1 = SYM(last);
                if (CLS(c1) & 0x80) {
                    /* special context symbol (0x13c) */
                    int matched = 0;
                    for (;;) {
                        u8 cl = in[si], ch = in[si + dir];
                        int again = 0;
                        switch (c1) {
                        case '#':
                            if (CLS(cl) & 0x10) {
                                matched++;
                                si += dir;
                                if (CLS(ch) & 0x10) {
                                    if (CLS2(RB(di + 1)) & 1) again = 1;
                                    else mark = di;
                                }
                            }
                            break;
                        case '^':
                            if (CLS(cl) & 1) { matched++; si += dir; }
                            else if (dir != 1 && ch == 'Q' && cl == 'U') { si += dir; matched++; si += dir; }
                            break;
                        case ':':
                            matched++;
                            if (CLS(cl) & 1) {
                                si += dir;
                                if (CLS(ch) & 1) mark = di;
                            }
                            break;
                        case '@':
                            if (cl == 'H') {
                                if (ch == 'C' || ch == 'S' || ch == 'T') { si -= 2; matched++; }
                            } else if (CLS(cl) & 4) { si--; matched++; }
                            break;
                        case '*':
                            if (CLS(cl) & 1) {
                                matched++; si += dir;
                                if (CLS(ch) & 1) mark = di;
                            } else if (dir != 1 && ch == 'Q' && cl == 'U') {
                                si += dir;
                                matched++; si += dir;
                                if (CLS(ch) & 1) mark = di;
                            }
                            break;
                        case '.':
                            if (CLS(cl) & 8) { matched++; si += dir; }
                            break;
                        case '$':
                            break;
                        case '%':
                            if (cl == 'E') {
                                int bx;
                                if (ch == 'D') bx = 2;
                                else if (ch == 'R') bx = (in[si + 2] == 'S') ? 3 : 2;
                                else if (ch == 'S') bx = 2;
                                else if (ch == 'L') { if (in[si + 2] != 'Y') break; bx = 3; }
                                else bx = 1;
                                if (in[si + bx] < 0x41) { matched++; si += bx; }
                            } else if (cl == 'I' && ch == 'N' && (in[si + 2] == 'G' || in[si + 2] == '\'')) {
                                matched++; si += 3;
                            }
                            break;
                        case '&':
                            if (cl == 'H') {
                                if (ch == 'C' || ch == 'S') { si -= 2; matched++; }
                            } else if (CLS(cl) & 2) { si--; matched++; }
                            break;
                        case '+':
                            if (CLS(cl) == 0x30) { matched++; si += dir; }
                            break;
                        case '!':
                            if (cl < 0x41) { matched++; }
                            else if (cl == 'S') { if (ch < 0x41) { si += 1; matched++; } }
                            else if (cl == 'L') { if (ch == 'Y') { si += 2; matched++; } }
                            else if (cl == 'M') {
                                if (ch == 'E' && in[si + 2] == 'N' && in[si + 3] == 'T') { si += 4; matched++; }
                            } else if (cl == 'N') {
                                if (ch == 'E' && in[si + 2] == 'S' && in[si + 3] == 'S') { si += 4; matched++; }
                            }
                            break;
                        case '-':
                            if (cl == 'Y') { matched++; si += dir; }
                            else if (cl == 'I' && ch == 'E') { matched++; si += 2 * dir; }
                            break;
                        default:
                            break;
                        }
                        if (!again) break;
                    }
                    ok = (matched & 0xff) != 0;
                } else {
                    ok = (in[si] == c1);
                    if (ok) si += dir;
                }
                if (!ok) {
                    if (mark == -1) goto next_rule;
                    mark = -1;
                    di = (u16)(di - 2);
                    continue;
                }
            }
            if ((int)di != mark) mark = -1;
            if (last >= 0x3e) break;
        }
        si = after;
        if (dir == -1) { dir = 1; goto context; }
        /* produce output */
        {
            u16 bx = di;
            for (;;) {
                u8 c;
                bx++;
                c = RB(bx);
                if (c >= 0x3e) break;
                outlen++;
                if (outlen < 263) out[outlen] = SYM(c);
            }
        }
        si = after;
    }
done:
    in[0] = save;
    out[0] = (u8)outlen;
}

/* ------------------------------------------------------------------ */
/* Words                                                              */
/* ------------------------------------------------------------------ */

/* 0x0080: user exception dictionary lookup */
static const u8 *dict_lookup(sbt_engine *E, const u8 *w)
{
    sbt_dict_node *n = E->dict;
    if (!(w[0] < 0x21 && (E->dict_on & 1))) return 0;
    while (n) {
        u8 key[34];
        ps_copy(key, n->word, 0x21);   /* at most 32 characters compared */
        if (ps_eq(key, w)) return n->phon;
        if (sbt_ps_less(key, w)) n = n->right;
        else n = n->left;
    }
    return 0;
}

/* 0x12fc */
static void word(Ctx *C)
{
    sbt_engine *E = C->E;
    u8 *w = WORD(C->tk);
    int L, i;
    const u8 *dict;

    E->tok = 0;
    E->has_vowel = 0;
    {
        u8 set[32];
        memset(set, 0, sizeof set);
        memcpy(set, DG(0x1cfa), 12);
        collect(C, set, w);
    }
    L = w[0];
    if (ps_eq(w, DG(0x1d06))) E->has_vowel = 0;
    while (INSET(0x1d08, 5, w[L])) {
        CUR = w[L];
        ps_delete(E, w, L, 1);
        L--;
        POS--;
    }
    E->money = 0;
    dict = dict_lookup(E, w);
    if (dict) {
        u8 tmp[256];
        memcpy(tmp, dict, 34);
        memcpy(tmp + 34, DG(0x1bc2), 256 - 34);
        add_phon(C, tmp);
        return;
    }
    if (((L == 1 || !(E->has_lower & 1)) && (E->has_vowel & 1)) ||
        (L > 1 && !(E->caps & 1))) {
        u8 res[264];
        ps_insert(E, DG(0x1d0f), 5, w, 0xff, L + 1);
        if ((s16)TEXT[0] >= POS) {
            E->peek = TEXT[POS];
            if (INSET(0x1d14, 0xf, E->peek)) E->peek = (u8)(E->peek - 0x20);
            w[w[0] - 3] = E->peek;
        }
        memset(res, 0, sizeof res);
        lts_rules(w, res);
        add_phon(C, res);
        return;
    }
    for (i = 1; i <= L; i++) {
        u8 c = w[i];
        if (c == 'W') {
            ADD(0x1d28, 12);
        } else if (c == '.') {
            ADD(0x1d34, 2);
        } else if (c == '\'') {
            if (i + 1 == L && INSET(0x1d36, 0xf, w[i + 1])) {
                u8 *nm = NUM(C->tk);
                ps_copy(nm, DG(0xaa + w[i - 1] * 6), 5);
                if (INSET(0x1d46, 0xf, nm[nm[0]])) ADD(0x1d56, 4);
                ADD(0x1d5a, 2);
                return;
            }
        } else {
            ADD(0xaa + c * 6, 6);
        }
    }
}

/* ------------------------------------------------------------------ */
/* Voice commands "<<...>>"                                           */
/* ------------------------------------------------------------------ */

static u8 *voice_rec(sbt_engine *E) { return E->rec[E->vsp]; }
static void rec_set16(u8 *r, int off, s16 v) { r[off] = (u8)v; r[off + 1] = (u8)((u16)v >> 8); }
static s16 rec_get16(const u8 *r, int off) { return (s16)(r[off] | ((u16)r[off + 1] << 8)); }

/* 0x2bec */
static void command(Ctx *C)
{
    sbt_engine *E = C->E;
    u8 t[4];
    int ok;
    u8 *rec;

    ps_copy(t, DG(0x1ee2), 2);
    ok = (s16)TEXT[0] >= POS;
    if (ok) ok = INSET(0x1ee4, 0xf, TEXT[POS]);
    rec = voice_rec(E);
    while (ok) {
        next_char(C);
        switch (CUR) {
        case 'D':
            next_char(C);
            if (INSET(0x170, 0x1f, CUR)) {
                ps_copy(t, DG(0x1ef4), 3);
                t[2] = CUR;
                add_phon(C, byval_local(E, t, 4));
            }
            break;
        case 'M':
            if (E->gender_cur != 0) {
                E->g5c = 1; rec[7] = 0; E->gender_cur = 0;
                ADD(0x1ef8, 2);
            }
            break;
        case 'F':
            if (E->gender_cur != 1) {
                E->g5c = 1; rec[7] = 1; E->gender_cur = 1;
                ADD(0x1efa, 2);
            }
            break;
        case 'B':
            if (E->tone_cur != 0) {
                ADD(0x1efc, 2);
                E->tone_cur = 0; rec[6] = 0;
            }
            break;
        case 'T':
            if (E->tone_cur != 1) {
                ADD(0x1efe, 2);
                E->tone_cur = 1; rec[6] = 1;
            }
            break;
        case 'P':
            next_char(C);
            if (INSET(0x1f00, 7, CUR)) {
                t[1] = CUR;
                add_phon(C, byval_local(E, t, 4));
                C->tr->pitch = (s16)(CUR - 0x30);
                ADD(0x1f08, 2);
                rec_set16(rec, 0, C->tr->pitch);
            }
            break;
        case 'S':
            next_char(C);
            if (INSET(0x1f0a, 7, CUR)) {
                t[1] = CUR;
                ADD(0x1f12, 2);
                add_phon(C, byval_local(E, t, 4));
                C->tr->speed = (s16)(CUR - 0x30);
                rec_set16(rec, 2, C->tr->speed);
            }
            break;
        case 'V':
            next_char(C);
            if (INSET(0x1f14, 7, CUR)) {
                t[1] = CUR;
                ADD(0x1f1c, 2);
                add_phon(C, byval_local(E, t, 4));
                C->tr->volume = (s16)(CUR - 0x30);
                rec_set16(rec, 4, C->tr->volume);
            }
            break;
        case '0': case '1': case '2': case '3': case '4':
        case '5': case '6': case '7': case '8': case '9':
            t[1] = CUR;
            add_phon(C, byval_local(E, t, 4));
            C->tr->pitch = (s16)(CUR - 0x30);
            rec_set16(rec, 0, C->tr->pitch);
            ADD(0x1f1e, 2);
            break;
        default:
            break;
        }
        ok = (s16)TEXT[0] >= POS;
        if (ok) ok = INSET(0x1f20, 0xf, TEXT[POS]);
    }
}

/* ------------------------------------------------------------------ */
/* Punctuation and symbols                                            */
/* ------------------------------------------------------------------ */

/* 0x0b91: 1 unless the '.' at s[pos] does not end a sentence */
static int sentence_end(const u8 *s, int pos)
{
    int r = 1;
    if (!((int)s[0] > pos)) return r;
    if (s[pos] != '.') return r;
    if (INSET(0x1cb4, 0xf, s[pos + 1])) return 0;
    while ((int)s[0] > pos && INSET(0x1cc4, 5, s[pos + 1])) pos++;
    if ((int)s[0] >= pos + 1 && s[pos + 1] == ' ' &&
        (int)s[0] >= pos + 2 && s[pos + 2] > 0x20)
        r = 0;
    return r;
}

static int text_has(Ctx *C) { return (s16)TEXT[0] >= C->E->pos; }
static u8 text_at(Ctx *C)   { return TEXT[C->E->pos]; }

/* 0x30a1 */
static void punct(Ctx *C)
{
    sbt_engine *E = C->E;
    u8 *num = NUM(C->tk);
    u8 t[4];

    E->caps = 1;
    E->tok = 2;
    switch (CUR) {
    case '<':
        if (!text_has(C)) break;
        if (text_at(C) == '<') {
            next_char(C);
            if (TEXT[POS] == '~') {
                int done;
                next_char(C);
                ADD(0x1f30, 2);
                do {
                    CUR = TEXT[POS];
                    POS++;
                    done = (CUR == '>') || !((s16)TEXT[0] > POS);
                    if (!done) {
                        ps_copy(t, DG(0x1f32), 2);
                        t[1] = CUR;
                        add_phon(C, byval_local(E, t, 2));
                    }
                } while (!done);
                ADD(0x1f34, 2);
                next_char(C);
            } else {
                if (E->vsp < 9) {
                    memcpy(E->rec[E->vsp + 1], E->rec[E->vsp], 8);
                    E->vsp++;
                }
                command(C);
            }
        } else if (text_at(C) == '>') {
            ADD(0x1f36, 20);
            next_char(C);
        } else if (text_at(C) == '=') {
            ADD(0x1f4a, 28);
            next_char(C);
        } else if (text_at(C) == ' ') {
            ADD(0x1f66, 14);
        }
        break;
    case '^':
        ADD(0x1f74, 22);
        break;
    case '*':
        ADD(0x1f8a, 8);
        break;
    case '>':
        if (!text_has(C)) break;
        if (text_at(C) == '>') {
            next_char(C);
            if (E->vsp > 0) {
                u8 *r;
                E->vsp--;
                ps_copy(t, DG(0x1f92), 2);
                r = E->rec[E->vsp];
                t[1] = (u8)(rec_get16(r, 0) + 0x30);
                add_phon(C, byval_local(E, t, 2));
                C->tr->pitch = rec_get16(r, 0);
                ADD(0x1f94, 2);
                if (rec_get16(r, 4) != C->tr->volume) {
                    t[1] = (u8)(rec_get16(r, 4) + 0x30);
                    ADD(0x1f96, 2);
                    add_phon(C, byval_local(E, t, 2));
                    C->tr->volume = rec_get16(r, 4);
                }
                if (rec_get16(r, 2) != C->tr->speed) {
                    t[1] = (u8)(rec_get16(r, 2) + 0x30);
                    ADD(0x1f98, 2);
                    add_phon(C, byval_local(E, t, 2));
                    C->tr->speed = rec_get16(r, 2);
                }
                if (r[7] != E->gender_cur) {
                    E->gender_cur = r[7];
                    if (E->gender_cur == 0) ADD(0x1f9a, 2);
                    else ADD(0x1f9c, 2);
                    E->g5c = 1;
                }
                if (r[6] != E->tone_cur) {
                    E->tone_cur = r[6];
                    if (E->tone_cur == 0) ADD(0x1f9e, 2);
                    else ADD(0x1fa0, 2);
                }
            }
        } else if (text_at(C) == '=') {
            ADD(0x1fa2, 32);
            next_char(C);
        } else if (text_at(C) == ' ') {
            ADD(0x1fc2, 18);
        }
        break;
    case '@':
        ADD(0x1fd4, 4);
        break;
    case '#':
        ADD(0x1fd8, 8);
        break;
    case '$':
        E->money = 1;
        break;
    case '%':
        ADD(0x1fe0, 10);
        break;
    case '&':
        ADD(0x1fea, 4);
        break;
    case ')':
        ADD(0x1fee, 16);
        break;
    case ':':
        if (text_has(C) && text_at(C) == '=') {
            ADD(0x1ffe, 12);
            next_char(C);
        }
        break;
    case '(':
        if (text_has(C)) {
            if (INSET(0x170, 0x1f, text_at(C))) {
                next_char(C);
                collect(C, set_digits(), num);
                if (CUR == ')' && num[0] == 3) {
                    say_number(C, 3, num);
                } else {
                    ADD(0x200a, 16);
                    say_number(C, 1, num);
                    POS--;
                }
            } else {
                ADD(0x201a, 18);
            }
        } else {
            ADD(0x202c, 18);
        }
        break;
    case '-':
        if (E->prev_tok == 1) {
            if (E->numform == 2) ADD(0x203e, 6);
            else ADD(0x2044, 8);
        } else if (text_has(C)) {
            u8 set[32];
            u8 c = text_at(C);
            unsigned k;
            memset(set, 0, sizeof set);
            for (k = 0; k < 32; k++) set[k] = DG(0x170)[k];
            for (k = 0; k < 6; k++) set[k] |= DG(0x204c)[k];
            if (in_set(set, 0x1f, c)) {
                int flag = 1;
                if (POS > 2) flag = !INSET(0x2052, 0xf, TEXT[POS - 2]);
                if (flag) ADD(0x2062, 8);
            }
        }
        break;
    case '+':
        ADD(0x206a, 6);
        break;
    case '=':
        ADD(0x2070, 10);
        break;
    case ',':
        ADD(0x207a, 4);
        break;
    case '"':
        if (E->quote & 1) {
            ADD(0x207e, 4);
            ADD(0x2082, 10);
        } else {
            ADD(0x208c, 8);
            ADD(0x2094, 4);
        }
        E->quote ^= 1;
        break;
    case '.':
        if (sentence_end(TEXT, POS - 1)) {
            ADD(0x2098, 4);
        } else if (text_has(C) && INSET(0x170, 0x1f, text_at(C))) {
            next_char(C);
            collect(C, set_digits(), num);
            POS--;
            if (E->money & 1) {
                say_number(C, 1, num);
                ADD(0x209c, 6);
                if (!ps_eq(num, DG(0x20a2))) ADD(0x20a6, 2);
                E->money = 0;
            } else {
                ADD(0x20a8, 6);
                say_number(C, 0, num);
            }
        }
        break;
    default:
        ps_copy(t, DG(0x20ae), 2);
        t[1] = CUR;
        add_phon(C, byval_local(E, t, 2));
        break;
    }
    next_char(C);
}

/* 0x3cc9: one token */
static void token(Ctx *C)
{
    sbt_engine *E = C->E;
    E->prev_tok = E->tok;
    if (CUR == ' ') {
        E->caps = 1;
        next_char(C);
    }
    while (CUR == ' ') {
        E->cur_tag = (unsigned short)(POS - 1);
        ADD(0x20b0, 2);
        next_char(C);
    }
    E->cur_tag = (unsigned short)(POS - 1);
    if (INSET(0x20b2, 0xb, CUR)) word(C);
    else if (INSET(0x170, 0x1f, CUR)) number(C);
    else if (CUR == 0) E->tok = 3;
    else punct(C);
}

/* ------------------------------------------------------------------ */
/* Intonation pass (0x0d7f)                                           */
/* ------------------------------------------------------------------ */

typedef struct {
    u8 *out;
    s16 shift;      /* [bp-0c] */
    s16 i0;         /* [bp-10] */
    s16 pitch;      /* [bp-12] */
    s16 end;        /* [bp-16] */
    s8 tune[128];   /* [bp-7b+k] */
} FInton;

/* 0x0c4c */
static void set_pitch(sbt_engine *E, FInton *F, s16 v)
{
    u8 *out = F->out;
    u8 ch;
    v = (s16)(v + F->shift);
    if (v < 0) v = 0;
    if (v > 9) v = 9;
    if (F->pitch == v) return;
    ch = (u8)(v + 0x30);
    if (out[0] < 0xfe) {
        if (F->i0 > 1 && INSET(0x170, 0x1f, out[F->i0 - 1])) {
            int del = 1;
            if (F->i0 > 2 && INSET(0x1ccc, 0xb, out[F->i0 - 2])) del = 0;
            if (del) {
                ps_delete(E, out, F->i0 - 1, 1);
                F->i0--;
                F->end--;
            }
        }
        E->tag_insert_before = 1;
        ps_insert(E, &ch, 1, out, 0xff, F->i0);
        E->tag_insert_before = 0;
        F->i0++;
        F->end++;
    }
    F->pitch = v;
}

static void intonation(sbt_engine *E, u8 *out)
{
    FInton F;
    s16 j, nv, k;
    u8 term;

    if (out[0] == 0) return;
    memset(&F, 0, sizeof F);
    F.out = out;
    F.i0 = 1;
    F.pitch = 5;
    F.tune[1] = 5;
    for (;;) {
        nv = 0;
        j = (s16)(F.i0 - 1);
        for (;;) {
            int done;
            j++;
            done = !((s16)out[0] >= j);
            if (!done) {
                if (INSET(0x190, 0x1f, out[j])) { j++; nv++; }
                done = INSET(0x1b0, 0x1f, out[j]) && sentence_end(out, j);
            }
            if (done) break;
        }
        if ((s16)out[0] < j) term = ' ';
        else { term = out[j]; j++; }
        F.end = j;
        if (nv > 100) nv = 100;
        for (k = 1; k <= nv; k++) {
            s16 a = (s16)(nv / 2 + k * 4);
            F.tune[k] = (s8)(u8)(-(a / nv - 7));
        }
        if (nv > 0) {
            switch (term) {
            case '!':
                if (out[0] < 0xfc) {
                    for (k = 1; k <= nv; k++)
                        if (F.tune[k] < 8) F.tune[k] = (s8)(F.tune[k] + 2);
                    F.tune[nv] = 9;
                    if (nv > 2) F.tune[nv - 1] = 8;
                    F.tune[1] = 9;
                }
                break;
            case '.':
                F.tune[nv] = 0;
                if (nv > 2) F.tune[nv - 1] = 1;
                if (nv > 3) F.tune[nv - 2] = 2;
                break;
            case ';':
                F.tune[nv] = 2;
                break;
            case '?':
                F.tune[nv] = 9;
                if (nv > 1) F.tune[nv - 1] = 7;
                if ((s16)out[0] >= F.i0 + 1 && out[F.i0] == 'W' && out[F.i0 + 1] == 'H')
                    F.tune[1] = 9;
                break;
            default:
                break;
            }
        }
        F.shift = 0;
        k = 0;
        do {
            u8 c = out[F.i0];
            if (c == '#') {
                E->nest++;
                ps_delete(E, out, F.i0, 1);
                F.i0--; F.end--;
            } else if (c == '@') {
                if (E->nest > 0) E->nest--;
                ps_delete(E, out, F.i0, 1);
                F.i0--; F.end--;
            } else if (c == '/') {
                F.shift++;
                ps_delete(E, out, F.i0, 1);
                F.i0--; F.end--;
            } else if (c == '\\') {
                F.shift--;
                ps_delete(E, out, F.i0, 1);
                F.i0--; F.end--;
            } else if (INSET(0x190, 0x1f, c)) {
                k++;
                if (E->nest == 0 && k > 1) set_pitch(E, &F, F.tune[k]);
                F.i0++;
            }
            F.i0++;
        } while (F.i0 < F.end);
        if (!((s16)out[0] >= F.i0)) break;
    }
}

/* ------------------------------------------------------------------ */
/* 0x3d66: translate                                                  */
/* ------------------------------------------------------------------ */

/* Copy a C string into the TSR text buffer like a DOS client would: only the
 * length byte and the characters are written. */
void sbt_put_text(sbt_engine *e, const char *s)
{
    size_t n = strlen(s);
    if (n > 255) n = 255;
    SBT_TEXT(e)[0] = (u8)n;
    memcpy(SBT_TEXT(e) + 1, s, n);
}

/* Translate Pascal string 'text' into Pascal string 'out' starting at
 * 'start'; returns the next position, or SBT_ERR_LOCKUP - 0x10000. */
int sbt_translate_buf(sbt_engine *E, const u8 *text_p, u8 *out_p, int start)
{
    FTrans tr;
    FToken *tk = (FToken *)E->frame;
    Ctx ctx, *C = &ctx;
    u8 *rec;

    tr.text = text_p;
    tr.out = out_p;
    C->E = E; C->tr = &tr; C->tk = tk;

    if (setjmp(E->jb)) {
        out_p[0] = 0;
        return -0x10000;
    }

    E->pos = (s16)start;
    rec = E->rec[E->vsp];
    tr.volume = rec_get16(rec, 4);
    tr.pitch = rec_get16(rec, 0);
    tr.speed = rec_get16(rec, 2);
    rec[6] = E->tone_set;
    rec[7] = E->gender_set;
    E->tone_cur = E->tone_set;
    E->tag_out_buf = out_p;
    E->tag_insert_before = 0;
    ps_copy(out_p, E->ovf, 0x100);
    memcpy(E->tag_out, E->tag_ovf, sizeof E->tag_out);
    E->ovf[0] = 0;
    E->has_lower = 0;
    E->caps = 1;
    {
        int i;
        for (i = 1; i <= text_p[0]; i++)
            if (text_p[i] >= 'a' && text_p[i] <= 'z') E->has_lower = 1;
    }
    E->money = 0;
    E->tok = 3;
    E->gender_cur = E->gender_set;
    next_char(C);
    do {
        token(C);
    } while (E->tok != 3 && E->ovf[0] == 0);
    intonation(E, out_p);
    return (s16)(E->pos - 2);
}

int sbt_translate(sbt_engine *E, const char *text, int start, char *out_c, int *next)
{
    u8 *out_p = SBT_OUT(E);
    int r;
    sbt_put_text(E, text);
    r = sbt_translate_buf(E, SBT_TEXT(E), out_p, start);
    memcpy(out_c, out_p + 1, out_p[0]);
    out_c[out_p[0]] = 0;
    if (r == -0x10000) {
        if (next) *next = 0;
        return SBT_ERR_LOCKUP;
    }
    if (next) *next = r;
    return 0;
}
