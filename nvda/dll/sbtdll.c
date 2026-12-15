/*
 * sbtdll.c - flat C interface to the sbtalker library for the NVDA driver.
 *
 * Built together with the library (all engine data is compiled in) into one
 * self-contained sbtalker.dll for 32-bit and for 64-bit NVDA; see
 * build_addon.bat.  All functions use the C calling convention so that the
 * same ctypes.CDLL code loads either build.
 *
 * sbd_speak() speaks a text of any length the way DOS clients drove the
 * original engine (in pieces of at most 255 characters, cut between
 * sentences or words), converts the engine's unsigned 8-bit samples to
 * 16-bit with a volume gain, optionally resamples, can drop the silence at
 * both ends, and reports index marks at the sample position where the token
 * that follows each mark starts.  Marks never change the text given to the
 * engine, so indexing does not change the audio.
 */
#include <stdlib.h>
#include <string.h>
#include "sbtalker.h"

#ifdef _WIN32
#define SBD_API __declspec(dllexport)
#else
#define SBD_API
#endif

#define SBD_VERSION 0x0101

#define SBD_TRIM_LEADING  0x01  /* drop silence before the first sound */
#define SBD_TRIM_TRAILING 0x02  /* drop silence after the last sound */

#define SBD_OK       0
#define SBD_ABORTED  1
#define SBD_FAILED   2          /* the original engine would have crashed on a piece */
#define SBD_ERR_ARG  3
#define SBD_ERR_MEM  4

/* within one 8-bit step of the zero line */
#define IS_SILENT(b) ((b) >= 127 && (b) <= 129)
#define OUT_SAMPLES 2048
#define MAX_PIECE 255

/* Receives audio (count > 0 samples, mark = -1) or an index mark
 * (count = 0, samples = NULL, mark = the value given in mark_vals).
 * Return non-zero to stop speaking. */
typedef int (*sbd_callback)(void *user, const short *samples, int count, int mark);

typedef struct {
    sbt_engine *e;
    volatile int abort;
} SBD;

typedef struct {
    SBD *h;
    sbd_callback cb;
    void *user;
    long gain;                  /* 0..256 */
    int trim_lead, trim_trail;
    int sounding, stop;
    /* resampler: output sample k is at input time k * step (16.16) */
    unsigned long step, frac;
    int have_prev;
    long prev;                  /* previous 16-bit input sample */
    /* silence held back until the next sound (or dropped at the end) */
    unsigned char *held;
    unsigned long nheld, heldcap;
    int *qmarks, nq, qcap;      /* marks that came during held silence */
    /* marks of the current piece */
    const int *moff, *mval;
    int nmarks, next;
    long piece_start;           /* text offset of the current piece */
    int nout;
    short out[OUT_SAMPLES];
} Ctx;

SBD_API int sbd_version(void) { return SBD_VERSION; }
SBD_API int sbd_sample_rate(void) { return SBT_SAMPLE_RATE; }

SBD_API const char *sbd_error_text(int err)
{
    switch (err) {
    case SBD_OK: return "no error";
    case SBD_ABORTED: return "aborted";
    case SBD_FAILED: return "the original engine would have crashed on this text";
    case SBD_ERR_ARG: return "invalid argument";
    case SBD_ERR_MEM: return "out of memory";
    default: return "error";
    }
}

/* The engine's phoneme string for the name of a letter or digit, or NULL. */
SBD_API const char *sbd_char_name(int c) { return sbt_char_name(c); }

SBD_API void *sbd_open(void)
{
    SBD *h = (SBD *)calloc(1, sizeof *h);
    if (!h) return 0;
    h->e = sbt_create();
    if (!h->e) { free(h); return 0; }
    return h;
}

SBD_API void sbd_close(void *hv)
{
    SBD *h = (SBD *)hv;
    if (!h) return;
    sbt_destroy(h->e);
    free(h);
}

/* May be called from another thread: stops sbd_speak at the next sample. */
SBD_API void sbd_abort(void *hv)
{
    SBD *h = (SBD *)hv;
    if (!h) return;
    h->abort = 1;
    sbt_abort(h->e, 1);
}

/* Extension (version 0x0101): speech tempo in percent, 25..600, for the
 * speech that follows; 100 (the default) is the engine's own timing.  See
 * sbt_set_tempo.  The NVDA driver does not use it; the Android driver does. */
SBD_API void sbd_set_tempo(void *hv, int percent)
{
    SBD *h = (SBD *)hv;
    if (h) sbt_set_tempo(h->e, percent);
}

/* Exception dictionary (word -> phoneme string); returns 0 or -1. */
SBD_API int sbd_dict_add(void *hv, const char *word, const char *phonemes)
{
    SBD *h = (SBD *)hv;
    if (!h || !word || !phonemes) return -1;
    return sbt_dict_add(h->e, word, phonemes);
}

SBD_API void sbd_dict_clear(void *hv)
{
    SBD *h = (SBD *)hv;
    if (h) sbt_dict_clear(h->e);
}

/* ------------------------------------------------------------------ */

static void out_flush(Ctx *c)
{
    if (c->nout && !c->stop && c->cb(c->user, c->out, c->nout, -1)) c->stop = 1;
    c->nout = 0;
}

static void out_put(Ctx *c, long v)
{
    if (v > 32767) v = 32767;
    if (v < -32768) v = -32768;
    c->out[c->nout++] = (short)v;
    if (c->nout == OUT_SAMPLES) out_flush(c);
}

/* one engine sample -> 16-bit, through the (linear) resampler */
static void out_sample(Ctx *c, unsigned char b)
{
    long v = ((long)b - 128) * c->gain;
    if (c->step == 0x10000UL) { out_put(c, v); return; }
    if (!c->have_prev) { c->prev = v; c->have_prev = 1; c->frac = 0; return; }
    /* emit the output samples that lie between prev and v */
    while (c->frac < 0x10000UL) {
        long s = c->prev + (long)(((v - c->prev) * (long)(c->frac >> 4)) / 4096L);
        out_put(c, s);
        c->frac += c->step;
    }
    c->frac -= 0x10000UL;
    c->prev = v;
}

static void send_mark_now(Ctx *c, int val)
{
    out_flush(c);
    if (c->stop) return;
    if (c->cb(c->user, 0, 0, val)) c->stop = 1;
}

static void send_mark(Ctx *c, int val)
{
    if (c->nheld == 0) { send_mark_now(c, val); return; }
    if (c->nq == c->qcap) {
        int nc = c->qcap ? c->qcap * 2 : 16;
        int *n = (int *)realloc(c->qmarks, nc * sizeof *n);
        if (!n) { send_mark_now(c, val); return; }
        c->qmarks = n;
        c->qcap = nc;
    }
    c->qmarks[c->nq++] = val;
}

/* Output (keep) or drop the held silence, then the marks that came in it. */
static void release_held(Ctx *c, int keep)
{
    unsigned long i;
    if (keep)
        for (i = 0; i < c->nheld && !c->stop; i++) out_sample(c, c->held[i]);
    c->nheld = 0;
    for (i = 0; i < (unsigned long)c->nq; i++) send_mark_now(c, c->qmarks[i]);
    c->nq = 0;
}

static void on_sample(void *u, unsigned char b)
{
    Ctx *c = (Ctx *)u;
    if (c->stop) return;
    if (IS_SILENT(b)) {
        if (!c->sounding && c->trim_lead) return;
        if (c->trim_trail) {
            if (c->nheld == c->heldcap) {
                unsigned long nc = c->heldcap ? c->heldcap * 2 : 4096;
                unsigned char *nb = (unsigned char *)realloc(c->held, nc);
                if (!nb) { release_held(c, 1); out_sample(c, b); return; }
                c->held = nb;
                c->heldcap = nc;
            }
            c->held[c->nheld++] = b;
            return;
        }
    } else if (c->nheld || c->nq) {
        release_held(c, 1);
    }
    c->sounding = 1;
    out_sample(c, b);
    if (c->stop) sbt_abort(c->h->e, 1);
}

/* marks whose offset is before text position 'textpos' (1-based in the
 * current piece) */
static void marks_before(Ctx *c, long textoff)
{
    while (c->next < c->nmarks && (long)c->moff[c->next] < textoff)
        send_mark(c, c->mval[c->next++]);
}

static void on_progress(void *u, int textpos)
{
    Ctx *c = (Ctx *)u;
    /* the token at textpos starts now: marks at or before it fire */
    marks_before(c, c->piece_start + textpos);
}

/* End of the next piece of text[start..len): at most MAX_PIECE bytes, cut
 * after a sentence end, else at a space, else hard. */
static size_t piece_end(const char *text, size_t start, size_t len)
{
    size_t lim = start + MAX_PIECE, i, sp = 0, se = 0;
    if (len <= lim) return len;
    for (i = start + 1; i < lim; i++) {
        if (text[i] == ' ') {
            char p = text[i - 1];
            sp = i;
            if (p == '.' || p == '!' || p == '?' || p == ';' || p == ':') se = i;
        }
    }
    if (se > start + MAX_PIECE / 3) return se;
    if (sp > start) return sp;
    return lim;
}

/*
 * Speak 'text' (8-bit; the engine reads ASCII).
 *  speed, pitch, volume: the engine's 0..9 steps (5 = default)
 *  tone: 0 bass, 1 treble
 *  gain: 0..100 percent applied to the engine's output
 *  out_rate: 0 for the engine's own rate (SBT_SAMPLE_RATE), or a rate to
 *            resample to (linear interpolation)
 *  flags: SBD_TRIM_LEADING / SBD_TRIM_TRAILING
 *  mark_offs[i]: byte offset in text before which index mark mark_vals[i]
 *  lies, ascending.  Every mark is reported exactly once unless stopped.
 * Returns SBD_OK, SBD_ABORTED, SBD_FAILED or an argument/memory error.
 */
SBD_API int sbd_speak(void *hv, const char *text, int flags, int speed, int pitch,
                      int volume, int tone, int gain, int out_rate,
                      sbd_callback cb, void *user,
                      const int *mark_offs, const int *mark_vals, int nmarks)
{
    SBD *h = (SBD *)hv;
    Ctx c;
    sbt_voice v;
    size_t len, start, end;
    char *piece;
    int rc = SBD_OK;

    if (!h || !text || !cb || nmarks < 0 || (nmarks && (!mark_offs || !mark_vals)))
        return SBD_ERR_ARG;
    piece = (char *)malloc(MAX_PIECE + 1);
    if (!piece) return SBD_ERR_MEM;

    memset(&c, 0, sizeof c);
    c.h = h;
    c.cb = cb;
    c.user = user;
    if (gain < 0) gain = 0;
    if (gain > 100) gain = 100;
    c.gain = (long)gain * 256 / 100;
    c.trim_lead = (flags & SBD_TRIM_LEADING) != 0;
    c.trim_trail = (flags & SBD_TRIM_TRAILING) != 0;
    if (out_rate <= 0 || out_rate == SBT_SAMPLE_RATE) c.step = 0x10000UL;
    else c.step = (unsigned long)(((double)SBT_SAMPLE_RATE / (double)out_rate) * 65536.0 + 0.5);
    if (c.step == 0) c.step = 1;
    c.moff = mark_offs;
    c.mval = mark_vals;
    c.nmarks = nmarks;

    v.gender = 0;
    v.tone = tone ? 1 : 0;
    v.volume = volume;
    v.pitch = pitch;
    v.speed = speed;

    h->abort = 0;
    sbt_abort(h->e, 0);
    len = strlen(text);
    start = 0;
    while (start < len && text[start] == ' ') start++;
    while (start < len && !c.stop && !h->abort) {
        int r;
        end = piece_end(text, start, len);
        memcpy(piece, text + start, end - start);
        piece[end - start] = 0;
        c.piece_start = (long)start;
        marks_before(&c, (long)start + 1);      /* marks up to the piece start */
        sbt_set_voice(h->e, &v);
        r = sbt_speak_ex(h->e, piece, on_sample, &c, 0, on_progress, &c);
        if (r == SBT_ERR_ABORTED) break;
        if (r == SBT_ERR_LOCKUP) rc = SBD_FAILED;   /* skip the piece, go on */
        marks_before(&c, (long)end);            /* marks inside, not reached */
        start = end;
        while (start < len && text[start] == ' ') start++;
    }
    if (!c.stop && !h->abort) {
        marks_before(&c, 0x7fffffffL);
        release_held(&c, !c.trim_trail);
        out_flush(&c);
    }
    if (c.stop || h->abort) rc = SBD_ABORTED;
    sbt_abort(h->e, 0);
    free(c.held);
    free(c.qmarks);
    free(piece);
    return rc;
}

/* Silence of 'ms' milliseconds at the output rate, as 16-bit samples. */
SBD_API int sbd_silence_samples(int ms, int out_rate)
{
    long r = out_rate > 0 ? out_rate : SBT_SAMPLE_RATE;
    if (ms < 0) ms = 0;
    return (int)(r * ms / 1000);
}
