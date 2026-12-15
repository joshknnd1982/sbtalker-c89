/*
 * sbtdrv.h - streaming driver on top of the sbtalker library (SmoothTalker 3.5).
 *
 * The same interface as the drivers of Keynote Gold (kgdrv) and Infovox 230 Reborn
 * (ivxdrv), so that their Android app runs this engine too: text, settings and
 * marks go in piece by piece; audio and marks come back through one callback, in
 * the order they are heard. On top of the library (through nvda/dll/sbtdll.c, the
 * C front end of the NVDA add-on) this adds:
 *   - Unicode (UTF-8) text, turned into the plain ASCII the engine reads (accents
 *     dropped, typographic signs mapped), blanks joined, the engine's embedded
 *     commands (<<P7>> and the like) made harmless unless commands are allowed;
 *   - a text that is only one letter is said by the letter's name, as the
 *     original spells it (alone, "a" would be the word "a");
 *   - any number of marks, reported where the word after them starts;
 *   - a tempo beyond the engine's ten speeds (sbt_set_tempo);
 *   - a stop flag any thread may set, volume, trimming of the silence before the
 *     first sound and a short, fixed silence after the last one.
 *
 * Plain C89. Threading: one thread at a time per handle, except sbtd_abort and
 * sbtd_set_volume, which are safe from any thread. Handles are independent.
 */
#ifndef SBTDRV_H
#define SBTDRV_H

#ifdef __cplusplus
extern "C" {
#endif

#define SBTD_VERSION 0x0100

/* Receives 16-bit signed mono samples (count > 0, mark = -1) or a mark (count = 0,
   mark = the id given to sbtd_mark), in stream order. Return nonzero to stop. */
typedef int (*SbtdCallback)(void *user, const short *samples, int count, int mark);

/* voice settings (sbtd_set); they stay until changed */
enum {
    SBTD_SPEED,    /* the engine's speed step 0..9, default 5 */
    SBTD_PITCH,    /* the engine's pitch step 0..9, default 5 */
    SBTD_VOLUME,   /* the engine's own volume step 0..9, default 5 (6..9 distort) */
    SBTD_TONE,     /* 0 bass (default), 1 treble */
    SBTD_TEMPO,    /* percent, 25..600, default 100 (the engine's own timing) */
    SBTD_NPARAMS
};

/* configuration (sbtd_config), only between utterances */
enum {
    SBTD_CFG_TRIM_START,    /* 1 (default): drop the silence before the first sound */
    SBTD_CFG_END_PAUSE_MS,  /* silence after the last sound, 0..1000, default 60;
                               -1: keep the engine's own silence there */
    SBTD_CFG_RAW_COMMANDS,  /* 1: the engine's commands (<<...>>) in the text are
                               obeyed; 0 (default): they are read as text */
    SBTD_CFG_SAMPLE_RATE,   /* 0 (default): the engine's own 8475 Hz; or a rate of
                               4000..48000 to resample to (linear) */
    SBTD_CFG_LETTERS,       /* 1 (default): an utterance that is one letter, or "cap"
                               or "capital" and one letter, says the letter's name */
    SBTD_NCFG
};

int sbtd_version(void);
const char *sbtd_engine_version(void);         /* "SmoothTalker 3.5" */
int sbtd_sample_rate(void *h);                  /* the output rate; h may be NULL */

int sbtd_num_languages(void);                   /* 1 */
const char *sbtd_language_name(int lang);       /* "English" */
const char *sbtd_language_code(int lang);       /* "en-US" */

void *sbtd_open(void);
void sbtd_close(void *h);

int sbtd_config(void *h, int key, int value);   /* 0, or -1 for a bad key or value */
int sbtd_get_config(void *h, int key);

/* An utterance: sbtd_begin, then settings, text, marks and silences, then sbtd_end.
   The text is spoken in sbtd_end (it needs the whole sentence for its intonation)
   and before each sbtd_silence; audio and marks arrive through the callback during
   those calls. All return 0, 1 when stopped (by sbtd_abort or the callback), or a
   negative error: -1 bad argument, -3 out of memory. A piece of text on which the
   original engine would have hung is left out; the rest is spoken. */
int sbtd_begin(void *h, SbtdCallback cb, void *user);
int sbtd_set(void *h, int param, int value);    /* held to the range */
int sbtd_get(void *h, int param);
int sbtd_text(void *h, const char *utf8, int len);  /* len < 0: to the NUL */
int sbtd_mark(void *h, int id);                     /* id >= 0 */
int sbtd_silence(void *h, int ms);                  /* 1..60000 */
int sbtd_end(void *h);

/* begin, text, end in one call */
int sbtd_speak(void *h, const char *utf8, SbtdCallback cb, void *user);

/* stop the utterance in progress; any thread. The running call returns 1 soon. */
void sbtd_abort(void *h);
/* 0..100 (default 100); any thread; used from the next piece of speech on */
void sbtd_set_volume(void *h, int percent);

/* The ASCII text the driver gives the engine for a piece of UTF-8 text (raw: keep
   the engine's commands). out gets at most size - 1 bytes and a NUL; returns the
   full length, or -1 for bad arguments. For tests and for the curious. */
int sbtd_engine_text(const char *utf8, int len, int raw, char *out, int size);

#ifdef __cplusplus
}
#endif
#endif
