/*
 * sbtalker - a portable C89 re-implementation of the SmoothTalker 3.5
 * text-to-speech engine (First Byte, 1990) as shipped in SBTALKER.EXE.
 *
 * All engine data (letter-to-sound rules, number/letter vocabularies,
 * diphone tables and compressed waveforms) is embedded.  For identical
 * inputs and an identical sequence of calls the library produces exactly the
 * phoneme strings and the 8-bit sample stream that the original resident
 * driver produced.
 *
 * Output samples are unsigned 8-bit mono values (0x80 = silence): exactly the
 * bytes the original engine handed to its output driver, one per driver call.
 * The engine itself has no notion of time.  Creative's BLASTER.DRV (SBP 1.0)
 * buffers the samples and plays them by DMA with DSP time constant 0x8A,
 * i.e. 1000000 / (256 - 138) = 8474.6 Hz; SBT_SAMPLE_RATE is that rate
 * rounded to an integer.
 */
#define SBT_SAMPLE_RATE 8475
#ifndef SBTALKER_H
#define SBTALKER_H

#ifdef __cplusplus
extern "C" {
#endif

/* Returned where the original engine would hang, take a divide error or
 * abort with an MS-Pascal run-time error ("String Too Long").  These are only
 * reachable with contrived input; samples delivered before the failure point
 * are still identical to the original. */
#define SBT_ERR_LOCKUP (-2)

/* Returned when speaking was stopped with sbt_abort. */
#define SBT_ERR_ABORTED (-3)

/* Voice parameters, i.e. the words at +0x220..+0x228 of the TSR's API block.
 * Out-of-range values are clamped by the engine exactly as the original did. */
typedef struct sbt_voice {
    int gender;  /* 0 = male, 1 = female   (only selects the M/F marker)  */
    int tone;    /* 0 = bass, non-zero = treble                  (def. 0) */
    int volume;  /* 0..9                                         (def. 5) */
    int pitch;   /* 0..9                                         (def. 5) */
    int speed;   /* 0..9                                         (def. 5) */
} sbt_voice;

typedef struct sbt_engine sbt_engine;

/* Receives each output sample. */
typedef void (*sbt_sample_fn)(void *user, unsigned char sample);

void sbt_voice_default(sbt_voice *v);

/*
 * An engine holds the state the resident driver kept between calls: voice
 * settings and the "<<...>>" voice stack, the exception dictionary, the
 * translator's pending overflow, quotation state, etc.  Use one engine per
 * independent "speaker".  A new engine is in the state of a freshly loaded
 * SBTALKER.EXE.
 */
sbt_engine *sbt_create(void);
void sbt_destroy(sbt_engine *e);
void sbt_reset(sbt_engine *e);            /* back to the freshly loaded state */

/* API function 2: set the voice (also resets the voice stack and quote state). */
void sbt_set_voice(sbt_engine *e, const sbt_voice *v);

/*
 * API function 0: translate English text into a SmoothTalker phoneme string.
 *  text   at most 255 characters are used (the original's buffer size)
 *  start  1-based position of the first character to translate
 *  out    receives the phoneme string; must hold 256 bytes
 *  next   receives the position to pass as 'start' for the next call
 * The translator stops after roughly 240 phoneme characters; the excess is
 * kept in the engine and returned first by the next call.  Returns 0 or
 * SBT_ERR_LOCKUP.
 */
int sbt_translate(sbt_engine *e, const char *text, int start, char *out, int *next);

/*
 * API function 8: speak a phoneme string (at most 255 characters).
 * Returns 0, SBT_ERR_LOCKUP, or the 1-based position of the first character
 * the synthesizer rejected (nothing is spoken in that case).
 * *nsamples (optional) receives the number of samples emitted.
 */
int sbt_synthesize(sbt_engine *e, const char *phonemes, const sbt_voice *voice,
                   sbt_sample_fn emit, void *user, unsigned long *nsamples);

/*
 * API function 7: translate and speak a text of at most 255 characters,
 * using the engine's voice (see sbt_set_voice and the "<<...>>" commands).
 */
int sbt_speak(sbt_engine *e, const char *text, sbt_sample_fn emit, void *user,
              unsigned long *nsamples);

/*
 * Extensions (not part of the original API; they never change the output).
 *
 * sbt_speak_ex is sbt_speak with a progress callback: before the sound for
 * a token of the text starts, 'progress' receives the token's 1-based
 * position in the text.  Everything emitted before that call precedes it.
 * Positions normally increase; they can repeat.
 *
 * sbt_abort(e, 1) may be called from another thread: speaking stops at the
 * next sample and returns SBT_ERR_ABORTED (the translator's pending overflow
 * is discarded).  Call sbt_abort(e, 0) before speaking again.
 *
 * sbt_char_name returns the engine's own phoneme string for a letter or
 * digit (the name the original uses when it spells), or NULL.
 */
typedef void (*sbt_progress_fn)(void *user, int textpos);
int sbt_speak_ex(sbt_engine *e, const char *text, sbt_sample_fn emit, void *user,
                 unsigned long *nsamples, sbt_progress_fn progress, void *puser);
void sbt_abort(sbt_engine *e, int on);
const char *sbt_char_name(int c);

/*
 * sbt_set_tempo (extension) makes speech faster or slower than the ten speed
 * steps allow, in the engine's own way: whole pitch periods are left out
 * (percent above 100) or played twice (below 100), so the pitch stays.  It
 * acts on top of the speed step and the embedded speed commands.  100, the
 * value of a new engine, is the original timing and gives exactly the
 * original output.  Values are held to 25..600.
 */
void sbt_set_tempo(sbt_engine *e, int percent);

/*
 * Exception dictionary (API functions 3, 5 and 4).  Words are matched case
 * insensitively; only words of up to 32 characters are looked up.  Adding an
 * existing word replaces its pronunciation.  sbt_dict_add returns 0, or -1 if
 * memory is exhausted.
 */
int  sbt_dict_add(sbt_engine *e, const char *word, const char *phonemes);
void sbt_dict_remove(sbt_engine *e, const char *word);
void sbt_dict_clear(sbt_engine *e);

#ifdef __cplusplus
}
#endif

#endif
