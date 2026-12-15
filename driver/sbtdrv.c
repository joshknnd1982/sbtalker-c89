/*
 * sbtdrv.c - streaming driver on top of the sbtalker library; see sbtdrv.h.
 *
 * The speaking itself is done by sbd_speak of nvda/dll/sbtdll.c, the C front end
 * the NVDA add-on uses: it gives the engine the text in pieces of at most 255
 * characters as DOS programs did, turns the engine's 8-bit samples into 16-bit
 * ones with a gain, trims silence, resamples, and reports marks at the sample
 * where the word after them starts. This file collects an utterance (Unicode
 * text turned into ASCII, marks, settings) and hands it to sbd_speak.
 *
 * Plain C89.
 */
#include <stdlib.h>
#include <string.h>
#include "sbtalker.h"
#include "sbtdrv.h"

/* nvda/dll/sbtdll.c, built into the same library */
typedef int (*sbd_callback)(void *user, const short *samples, int count, int mark);
void *sbd_open(void);
void sbd_close(void *hv);
void sbd_abort(void *hv);
void sbd_set_tempo(void *hv, int percent);
int sbd_speak(void *hv, const char *text, int flags, int speed, int pitch, int volume, int tone,
              int gain, int out_rate, sbd_callback cb, void *user,
              const int *mark_offs, const int *mark_vals, int nmarks);
#define SBD_TRIM_LEADING  0x01
#define SBD_TRIM_TRAILING 0x02
#define SBD_ABORTED  1
#define SBD_ERR_ARG  3
#define SBD_ERR_MEM  4

#define SILENCE_BLOCK 1024

/* ---- text: UTF-8 in, the engine's ASCII out --------------------------------- */

typedef struct {
    char *p;
    int len, cap;
    int raw;            /* keep "<<" and ">>" */
    int oom;
} Buf;

static void buf_add(Buf *b, char c)
{
    if (b->len + 2 > b->cap) {
        int nc = b->cap ? b->cap * 2 : 256;
        char *np = (char *)realloc(b->p, (size_t)nc);
        if (np == NULL) {
            b->oom = 1;
            return;
        }
        b->p = np;
        b->cap = nc;
    }
    b->p[b->len++] = c;
    b->p[b->len] = 0;
}

/* One character of engine text. Blanks are joined and never start the text: the
   engine reads every extra blank as a pause. Unless raw, "<<" and ">>", which
   start and end the engine's commands, get a blank between them. */
static void put(Buf *b, char c)
{
    char last = b->len ? b->p[b->len - 1] : ' ';
    if (c == ' ') {
        if (last != ' ')
            buf_add(b, ' ');
        return;
    }
    if (!b->raw && (c == '<' || c == '>') && last == c)
        buf_add(b, ' ');
    buf_add(b, c);
}

static void put_str(Buf *b, const char *s)
{
    while (*s)
        put(b, *s++);
}

/* Code points that are not letters with accents, and what the engine reads for
   them (the same choices as the NVDA add-on's). */
static const struct {
    unsigned long cp;
    const char *s;
} SPECIAL[] = {
    {0x00a2, " cents "}, {0x00a3, " pounds "}, {0x00a5, " yen "}, {0x00a9, " copyright "},
    {0x00ab, "\""}, {0x00ae, " registered "}, {0x00b0, " degrees "}, {0x00b1, " plus or minus "},
    {0x00b2, "2"}, {0x00b3, "3"}, {0x00b7, " "}, {0x00b9, "1"}, {0x00bb, "\""},
    {0x00bc, " one quarter "}, {0x00bd, " one half "}, {0x00be, " three quarters "},
    {0x00c6, "AE"}, {0x00d7, " times "}, {0x00de, "Th"}, {0x00df, "ss"}, {0x00e6, "ae"},
    {0x00f7, " divided by "}, {0x00fe, "th"}, {0x0152, "OE"}, {0x0153, "oe"},
    {0x2010, "-"}, {0x2011, "-"}, {0x2012, "-"}, {0x2013, "-"}, {0x2014, " - "}, {0x2015, " - "},
    {0x2018, "'"}, {0x2019, "'"}, {0x201a, "'"}, {0x201b, "'"}, {0x201c, "\""}, {0x201d, "\""},
    {0x201e, "\""}, {0x201f, "\""}, {0x2022, " "}, {0x2023, " "}, {0x2026, "..."}, {0x2032, "'"},
    {0x2033, "\""}, {0x20ac, " euro "}, {0x2122, "TM"}, {0x2212, "-"}, {0xfb01, "fi"}, {0xfb02, "fl"}
};

/* base letters of U+00C0..U+00FF; '?' entries are in SPECIAL or become a blank */
static const char LATIN1[] =
    "AAAAAA?CEEEEIIII" "DNOOOOO?OUUUUY??" "aaaaaa?ceeeeiiii" "dnooooo?ouuuuy?y";
/* base letters of U+0100..U+017F (Latin Extended-A) */
static const char LATINA[] =
    "AaAaAaCcCcCcCcDd" "DdEeEeEeEeEeGgGg" "GgGgHhHhIiIiIiIi" "IiIiJjKkkLlLlLlL"
    "lLlNnNnNnnNnOoOo" "OoOoRrRrRrSsSsSs" "SsTtTtTtUuUuUuUu" "UuUuWwYyYZzZzZzs";

static int is_blank(unsigned long cp)
{
    return cp < 0x20 || cp == 0x7f || cp == 0x85 || cp == 0xa0 || cp == 0x1680
        || (cp >= 0x2000 && cp <= 0x200a) || cp == 0x2028 || cp == 0x2029 || cp == 0x202f
        || cp == 0x205f || cp == 0x3000 || (cp >= 0x80 && cp < 0xa0);
}

static int is_nothing(unsigned long cp)
{
    return cp == 0xad || (cp >= 0x200b && cp <= 0x200d) || cp == 0x2060 || cp == 0xfeff;
}

static void put_code(Buf *b, unsigned long cp)
{
    size_t i;
    if (cp >= 0x20 && cp < 0x7f) {
        put(b, (char)cp);
        return;
    }
    if (is_nothing(cp))
        return;
    if (is_blank(cp)) {
        put(b, ' ');
        return;
    }
    for (i = 0; i < sizeof SPECIAL / sizeof SPECIAL[0]; i++) {
        if (SPECIAL[i].cp == cp) {
            put_str(b, SPECIAL[i].s);
            return;
        }
    }
    if (cp >= 0xc0 && cp <= 0xff && LATIN1[cp - 0xc0] != '?') {
        put(b, LATIN1[cp - 0xc0]);
        return;
    }
    if (cp >= 0x100 && cp <= 0x17f) {
        put(b, LATINA[cp - 0x100]);
        return;
    }
    if (cp >= 0xff01 && cp <= 0xff5e) {     /* full-width ASCII */
        put(b, (char)(cp - 0xfee0));
        return;
    }
    put(b, ' ');                            /* anything else the engine cannot read */
}

static void put_utf8(Buf *b, const char *s, int n)
{
    int i = 0, j, k;
    while (i < n) {
        unsigned c = (unsigned char)s[i];
        unsigned long cp;
        if (c < 0x80) {
            cp = c;
            k = 1;
        } else if ((c & 0xe0) == 0xc0) {
            cp = c & 0x1f;
            k = 2;
        } else if ((c & 0xf0) == 0xe0) {
            cp = c & 0x0f;
            k = 3;
        } else if ((c & 0xf8) == 0xf0) {
            cp = c & 0x07;
            k = 4;
        } else {
            put(b, ' ');
            i++;
            continue;
        }
        for (j = 1; j < k && i + j < n; j++) {
            unsigned d = (unsigned char)s[i + j];
            if ((d & 0xc0) != 0x80)
                break;
            cp = (cp << 6) | (d & 0x3f);
        }
        if (j < k) {                        /* broken sequence: a blank for its first byte */
            put(b, ' ');
            i++;
            continue;
        }
        i += k;
        put_code(b, cp);
    }
}

int sbtd_engine_text(const char *utf8, int len, int raw, char *out, int size)
{
    Buf b;
    int n;
    if (utf8 == NULL || out == NULL || size <= 0)
        return -1;
    memset(&b, 0, sizeof b);
    b.raw = raw;
    put_utf8(&b, utf8, len < 0 ? (int)strlen(utf8) : len);
    if (b.oom) {
        free(b.p);
        return -1;
    }
    n = b.len;
    if (n > size - 1)
        n = size - 1;
    if (n > 0)
        memcpy(out, b.p, (size_t)n);
    out[n] = 0;
    free(b.p);
    return b.len;
}

/* ---- the driver -------------------------------------------------------------- */

typedef struct {
    void *sbd;
    int cfg[SBTD_NCFG];
    int par[SBTD_NPARAMS];
    volatile int gain;
    volatile int abort;
    SbtdCallback cb;
    void *user;
    int active, stopped, sound;
    Buf text;
    int *moff, *mval;
    int nmarks, mcap;
} Drv;

static const int PAR_MIN[SBTD_NPARAMS] = {0, 0, 0, 0, 25};
static const int PAR_MAX[SBTD_NPARAMS] = {9, 9, 9, 1, 600};
static const int PAR_DEF[SBTD_NPARAMS] = {5, 5, 5, 0, 100};

int sbtd_version(void) { return SBTD_VERSION; }
const char *sbtd_engine_version(void) { return "SmoothTalker 3.5"; }
int sbtd_num_languages(void) { return 1; }
const char *sbtd_language_name(int lang) { return lang == 0 ? "English" : ""; }
const char *sbtd_language_code(int lang) { return lang == 0 ? "en-US" : ""; }

int sbtd_sample_rate(void *h)
{
    Drv *d = (Drv *)h;
    return d != NULL && d->cfg[SBTD_CFG_SAMPLE_RATE] > 0 ? d->cfg[SBTD_CFG_SAMPLE_RATE] : SBT_SAMPLE_RATE;
}

void *sbtd_open(void)
{
    Drv *d = (Drv *)calloc(1, sizeof *d);
    int i;
    if (d == NULL)
        return NULL;
    d->sbd = sbd_open();
    if (d->sbd == NULL) {
        free(d);
        return NULL;
    }
    d->cfg[SBTD_CFG_TRIM_START] = 1;
    d->cfg[SBTD_CFG_END_PAUSE_MS] = 60;
    d->cfg[SBTD_CFG_RAW_COMMANDS] = 0;
    d->cfg[SBTD_CFG_SAMPLE_RATE] = 0;
    d->cfg[SBTD_CFG_LETTERS] = 1;
    for (i = 0; i < SBTD_NPARAMS; i++)
        d->par[i] = PAR_DEF[i];
    d->gain = 100;
    return d;
}

static void clear(Drv *d)
{
    d->text.len = 0;
    if (d->text.p != NULL)
        d->text.p[0] = 0;
    d->text.oom = 0;
    d->nmarks = 0;
}

void sbtd_close(void *h)
{
    Drv *d = (Drv *)h;
    if (d == NULL)
        return;
    sbd_close(d->sbd);
    free(d->text.p);
    free(d->moff);
    free(d->mval);
    free(d);
}

int sbtd_config(void *h, int key, int value)
{
    Drv *d = (Drv *)h;
    int ok;
    if (d == NULL || d->active || key < 0 || key >= SBTD_NCFG)
        return -1;
    switch (key) {
    case SBTD_CFG_END_PAUSE_MS: ok = value >= -1 && value <= 1000; break;
    case SBTD_CFG_SAMPLE_RATE: ok = value == 0 || (value >= 4000 && value <= 48000); break;
    default: ok = value == 0 || value == 1; break;
    }
    if (!ok)
        return -1;
    d->cfg[key] = value;
    return 0;
}

int sbtd_get_config(void *h, int key)
{
    Drv *d = (Drv *)h;
    return d != NULL && key >= 0 && key < SBTD_NCFG ? d->cfg[key] : -1;
}

int sbtd_set(void *h, int param, int value)
{
    Drv *d = (Drv *)h;
    if (d == NULL || param < 0 || param >= SBTD_NPARAMS)
        return -1;
    if (value < PAR_MIN[param])
        value = PAR_MIN[param];
    if (value > PAR_MAX[param])
        value = PAR_MAX[param];
    d->par[param] = value;
    return 0;
}

int sbtd_get(void *h, int param)
{
    Drv *d = (Drv *)h;
    return d != NULL && param >= 0 && param < SBTD_NPARAMS ? d->par[param] : -1;
}

void sbtd_abort(void *h)
{
    Drv *d = (Drv *)h;
    if (d == NULL)
        return;
    d->abort = 1;
    sbd_abort(d->sbd);
}

void sbtd_set_volume(void *h, int percent)
{
    Drv *d = (Drv *)h;
    if (d == NULL)
        return;
    d->gain = percent < 0 ? 0 : percent > 100 ? 100 : percent;
}

int sbtd_begin(void *h, SbtdCallback cb, void *user)
{
    Drv *d = (Drv *)h;
    if (d == NULL || cb == NULL)
        return -1;
    clear(d);
    d->text.raw = d->cfg[SBTD_CFG_RAW_COMMANDS];
    d->cb = cb;
    d->user = user;
    d->abort = 0;
    d->stopped = 0;
    d->sound = 0;
    d->active = 1;
    return 0;
}

int sbtd_text(void *h, const char *utf8, int len)
{
    Drv *d = (Drv *)h;
    if (d == NULL || !d->active || utf8 == NULL)
        return -1;
    put_utf8(&d->text, utf8, len < 0 ? (int)strlen(utf8) : len);
    if (d->text.oom)
        return -3;
    return d->abort || d->stopped ? 1 : 0;
}

int sbtd_mark(void *h, int id)
{
    Drv *d = (Drv *)h;
    if (d == NULL || !d->active || id < 0)
        return -1;
    if (d->nmarks == d->mcap) {
        int nc = d->mcap ? d->mcap * 2 : 64;
        int *o = (int *)realloc(d->moff, (size_t)nc * sizeof *o), *v;
        if (o == NULL)
            return -3;
        d->moff = o;
        v = (int *)realloc(d->mval, (size_t)nc * sizeof *v);
        if (v == NULL)
            return -3;
        d->mval = v;
        d->mcap = nc;
    }
    d->moff[d->nmarks] = d->text.len;
    d->mval[d->nmarks] = id;
    d->nmarks++;
    return d->abort || d->stopped ? 1 : 0;
}

static int wrap(void *user, const short *samples, int count, int mark)
{
    Drv *d = (Drv *)user;
    if (d->abort || d->stopped) {
        d->stopped = 1;
        return 1;
    }
    if (count > 0)
        d->sound = 1;
    if (d->cb(d->user, samples, count, mark)) {
        d->stopped = 1;
        return 1;
    }
    return 0;
}

static int emit_silence(Drv *d, int ms)
{
    static const short zero[SILENCE_BLOCK] = {0};
    long n = (long)sbtd_sample_rate(d) * ms / 1000;
    while (n > 0) {
        int k = n > SILENCE_BLOCK ? SILENCE_BLOCK : (int)n;
        if (d->abort || d->stopped || d->cb(d->user, zero, k, -1)) {
            d->stopped = 1;
            return 1;
        }
        n -= k;
    }
    return 0;
}

/* Where an utterance is one letter, or "cap" or "capital" and one letter, the
   letter's name through the engine's raw phoneme escape <<~...>>, as the original
   spells. Returns the position of the letter, or -1. */
static int lone_letter(const Buf *t)
{
    int a = 0, b = t->len, i;
    while (a < b && t->p[a] == ' ')
        a++;
    while (b > a && t->p[b - 1] == ' ')
        b--;
    if (b - a == 1) {
        i = a;
    } else if (b - a >= 5 && t->p[b - 2] == ' ') {
        char w[8];
        int n = b - 2 - a, k;
        if (n != 3 && n != 7)
            return -1;
        for (k = 0; k < n; k++)
            w[k] = (char)(t->p[a + k] | 0x20);
        w[n] = 0;
        if (strcmp(w, "cap") != 0 && strcmp(w, "capital") != 0)
            return -1;
        i = b - 1;
    } else {
        return -1;
    }
    return ((t->p[i] | 0x20) >= 'a' && (t->p[i] | 0x20) <= 'z') ? i : -1;
}

/* Speak what has been collected. */
static int flush(Drv *d)
{
    Buf *t = &d->text;
    char *spoken = t->p;
    char *named = NULL;
    int flags = 0, r, at, k;

    if (d->abort || d->stopped)
        return 1;
    if (t->len == 0 && d->nmarks == 0)
        return 0;
    if (t->p == NULL) {
        buf_add(t, ' ');        /* marks only: an empty string for the engine */
        if (t->oom)
            return -3;
        t->len = 0;
        t->p[0] = 0;
        spoken = t->p;
    }
    at = d->cfg[SBTD_CFG_LETTERS] ? lone_letter(t) : -1;
    if (at >= 0) {
        const char *name = sbt_char_name(t->p[at]);
        size_t nl = name != NULL ? strlen(name) : 0;
        if (nl > 0) {
            named = (char *)malloc((size_t)t->len + nl + 8);
            if (named == NULL)
                return -3;
            memcpy(named, t->p, (size_t)at);
            memcpy(named + at, "<<~", 3);
            memcpy(named + at + 3, name, nl);
            memcpy(named + at + 3 + nl, ">>", 2);
            strcpy(named + at + 5 + nl, t->p + at + 1);
            for (k = 0; k < d->nmarks; k++)
                if (d->moff[k] > at)
                    d->moff[k] += (int)nl + 4;
            spoken = named;
        }
    }
    if (d->cfg[SBTD_CFG_TRIM_START])
        flags |= SBD_TRIM_LEADING;
    if (d->cfg[SBTD_CFG_END_PAUSE_MS] >= 0)
        flags |= SBD_TRIM_TRAILING;
    sbd_set_tempo(d->sbd, d->par[SBTD_TEMPO]);
    r = sbd_speak(d->sbd, spoken, flags, d->par[SBTD_SPEED], d->par[SBTD_PITCH], d->par[SBTD_VOLUME],
                  d->par[SBTD_TONE], d->gain, d->cfg[SBTD_CFG_SAMPLE_RATE], wrap, d,
                  d->moff, d->mval, d->nmarks);
    free(named);
    clear(d);
    if (r == SBD_ABORTED || d->abort || d->stopped)
        return 1;
    if (r == SBD_ERR_MEM)
        return -3;
    if (r == SBD_ERR_ARG)
        return -1;
    return 0;                   /* SBD_FAILED: a piece was left out, the rest spoken */
}

int sbtd_silence(void *h, int ms)
{
    Drv *d = (Drv *)h;
    int r;
    if (d == NULL || !d->active || ms < 1 || ms > 60000)
        return -1;
    r = flush(d);
    return r != 0 ? r : emit_silence(d, ms);
}

int sbtd_end(void *h)
{
    Drv *d = (Drv *)h;
    int r;
    if (d == NULL || !d->active)
        return -1;
    r = flush(d);
    if (r == 0 && d->sound && d->cfg[SBTD_CFG_END_PAUSE_MS] > 0)
        r = emit_silence(d, d->cfg[SBTD_CFG_END_PAUSE_MS]);
    d->active = 0;
    clear(d);
    return r;
}

int sbtd_speak(void *h, const char *utf8, SbtdCallback cb, void *user)
{
    Drv *d = (Drv *)h;
    int r = sbtd_begin(h, cb, user);
    if (r != 0)
        return r;
    r = sbtd_text(h, utf8, -1);
    if (r == 0)
        return sbtd_end(h);
    d->active = 0;
    clear(d);
    return r;
}
