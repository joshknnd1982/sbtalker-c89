/*
 * sbtdrv_test.c - checks of the streaming driver (driver/sbtdrv.c) on this computer.
 *
 *   make driver-test
 *
 * Prints one line per check and "N checks, M failed"; exits 1 if any failed.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sbtalker.h"
#include "sbtdrv.h"

static int g_checks, g_failed;

static void check(int ok, const char *what)
{
    g_checks++;
    if (!ok)
        g_failed++;
    printf("%s  %s\n", ok ? "ok    " : "FAILED", what);
}

/* ---- what the callback heard ---- */
typedef struct {
    short *s;
    long n, cap;
    long markat[64];
    int markid[64], nmarks;
    long stop_after;        /* > 0: stop once this many samples were heard */
    void *abort_h;          /* with stop_after: call sbtd_abort instead of returning 1 */
    int blocks;
} Heard;

static int on_audio(void *user, const short *samples, int count, int mark)
{
    Heard *h = (Heard *)user;
    if (count == 0) {
        if (h->nmarks < 64) {
            h->markat[h->nmarks] = h->n;
            h->markid[h->nmarks] = mark;
            h->nmarks++;
        }
        return 0;
    }
    h->blocks++;
    if (h->n + count > h->cap) {
        h->cap = (h->n + count) * 2;
        h->s = (short *)realloc(h->s, (size_t)h->cap * sizeof *h->s);
    }
    memcpy(h->s + h->n, samples, (size_t)count * sizeof *samples);
    h->n += count;
    if (h->stop_after > 0 && h->n >= h->stop_after) {
        if (h->abort_h != NULL) {
            sbtd_abort(h->abort_h);
            return 0;
        }
        return 1;
    }
    return 0;
}

static void forget(Heard *h)
{
    free(h->s);
    memset(h, 0, sizeof *h);
}

static int peak(const Heard *h)
{
    long i;
    int p = 0;
    for (i = 0; i < h->n; i++) {
        int v = h->s[i] < 0 ? -h->s[i] : h->s[i];
        if (v > p)
            p = v;
    }
    return p;
}

static int same(const Heard *a, const Heard *b)
{
    return a->n == b->n && (a->n == 0 || memcmp(a->s, b->s, (size_t)a->n * sizeof *a->s) == 0);
}

static int say(void *h, const char *text, Heard *out)
{
    memset(out, 0, sizeof *out);
    return sbtd_speak(h, text, on_audio, out);
}

/* the library's own samples for a short text, as the driver turns them into 16 bits */
static unsigned char *g_lib;
static long g_libn;
static void lib_sample(void *u, unsigned char s)
{
    (void)u;
    g_lib = (unsigned char *)realloc(g_lib, (size_t)g_libn + 1);
    g_lib[g_libn++] = s;
}

static void text_check(const char *in, int raw, const char *want)
{
    char out[256], what[512];
    int n = sbtd_engine_text(in, -1, raw, out, sizeof out);
    sprintf(what, "engine text of \"%s\" is \"%s\" (got \"%s\")", in, want, out);
    check(n == (int)strlen(want) && strcmp(out, want) == 0, what);
}

int main(void)
{
    void *h = sbtd_open();
    Heard a, b, c;
    char what[256];
    int r, i;
    long k;

    check(h != NULL, "the driver opens");
    if (h == NULL)
        return 1;
    check(sbtd_sample_rate(h) == 8475 && sbtd_num_languages() == 1 && strcmp(sbtd_language_code(0), "en-US") == 0,
          "8475 Hz, one language, en-US");

    /* text */
    text_check("Hello,   world.\n\tNext", 0, "Hello, world. Next");
    text_check("  leading and trailing  ", 0, "leading and trailing ");
    text_check("caf\xc3\xa9 na\xc3\xafve \xc3\x85ngstr\xc3\xb6m \xc5\x81\xc3\xb3" "d\xc5\xba", 0, "cafe naive Angstrom Lodz");
    text_check("\xe2\x80\x9cquoted\xe2\x80\x9d \xe2\x80\x98single\xe2\x80\x99 dash\xe2\x80\x94here \xe2\x80\xa6", 0,
               "\"quoted\" 'single' dash - here ...");
    text_check("\xe2\x82\xac" "5 and 20\xc2\xb0", 0, "euro 5 and 20 degrees ");
    text_check("Stra\xc3\x9f" "e \xc3\x86sir \xc5\x93uvre", 0, "Strasse AEsir oeuvre");
    text_check("<<P9>>high <<~HEH>> a<<b>>", 0, "< <P9> >high < <~HEH> > a< <b> >");
    text_check("<<P9>>high", 1, "<<P9>>high");
    text_check("\xe4\xbd\xa0\xe5\xa5\xbd hi \xf0\x9f\x98\x80 there", 0, "hi there");
    text_check("zero\xe2\x80\x8bwidth soft\xc2\xad" "hyphen", 0, "zerowidth softhyphen");
    text_check("bad \xff\xfe bytes \xc3", 0, "bad bytes ");
    text_check("\xef\xbc\xa1\xef\xbc\xa2 full width", 0, "AB full width");

    /* plain speech */
    r = say(h, "Hello, I am Doctor Sbaitso.", &a);
    check(r == 0 && a.n > 8475 && peak(&a) > 8000, "a sentence speaks");
    check(a.s[0] != 0 && (a.s[0] > 1 * 256 || a.s[0] < -1 * 256), "no silence before the first sound");
    for (k = a.n - 1; k >= 0 && a.s[k] == 0; k--)
        ;
    sprintf(what, "60 ms of silence after the last sound (%ld samples)", a.n - 1 - k);
    check(a.n - 1 - k == 8475L * 60 / 1000, what);

    /* the driver passes the engine's samples through unchanged */
    sbtd_config(h, SBTD_CFG_TRIM_START, 0);
    sbtd_config(h, SBTD_CFG_END_PAUSE_MS, -1);
    r = say(h, "Hello, I am Doctor Sbaitso.", &b);
    {
        sbt_engine *e = sbt_create();
        sbt_voice v;
        int ok = 1;
        sbt_voice_default(&v);
        sbt_set_voice(e, &v);
        g_libn = 0;
        sbt_speak(e, "Hello, I am Doctor Sbaitso.", lib_sample, NULL, NULL);
        ok = r == 0 && b.n == g_libn;
        for (k = 0; ok && k < b.n; k++)
            ok = b.s[k] == (short)(((int)g_lib[k] - 128) * 256);
        sprintf(what, "untrimmed, the audio is the library's own, sample for sample (%ld and %ld samples)", b.n, g_libn);
        check(ok, what);
        sbt_destroy(e);
    }
    forget(&b);
    sbtd_config(h, SBTD_CFG_TRIM_START, 1);
    sbtd_config(h, SBTD_CFG_END_PAUSE_MS, 60);

    /* marks */
    memset(&b, 0, sizeof b);
    r = sbtd_begin(h, on_audio, &b);
    sbtd_mark(h, 0);
    sbtd_text(h, "Hello, ", -1);
    sbtd_mark(h, 1);
    sbtd_text(h, "I ", -1);
    sbtd_mark(h, 2);
    sbtd_text(h, "am ", -1);
    sbtd_mark(h, 3);
    sbtd_text(h, "Doctor ", -1);
    sbtd_mark(h, 4);
    sbtd_text(h, "Sbaitso.", -1);
    sbtd_mark(h, 5);
    r = sbtd_end(h);
    {
        int ok = r == 0 && b.nmarks == 6;
        for (i = 0; ok && i < 6; i++)
            ok = b.markid[i] == i && (i == 0 || b.markat[i] > b.markat[i - 1]);
        sprintf(what, "6 marks, in order, at rising places (%d)", b.nmarks);
        check(ok, what);
        check(ok && b.markat[0] == 0 && b.markat[5] <= b.n && b.markat[5] > b.markat[4], "the first at the start, the last after the last word");
        check(same(&a, &b), "marks do not change the audio");
    }
    forget(&b);

    /* stop */
    memset(&b, 0, sizeof b);
    b.stop_after = 3000;
    r = sbtd_speak(h, "This is a long sentence that will be stopped by the listener before it ends.", on_audio, &b);
    check(r == 1 && b.n >= 3000 && b.n < 3000 + 4096, "the callback stops the speech");
    forget(&b);
    memset(&b, 0, sizeof b);
    b.stop_after = 3000;
    b.abort_h = h;
    r = sbtd_speak(h, "This is a long sentence that will be stopped by an abort before it ends.", on_audio, &b);
    sprintf(what, "sbtd_abort stops the speech at once (%ld samples)", b.n);
    check(r == 1 && b.n < 3000 + 4096, what);
    forget(&b);
    r = say(h, "Hello, I am Doctor Sbaitso.", &b);
    check(r == 0 && same(&a, &b), "after a stop the next speech is whole and the same");
    forget(&b);

    /* letters */
    r = say(h, "a", &b);
    sbtd_config(h, SBTD_CFG_RAW_COMMANDS, 1);
    say(h, "<<~EY>>", &c);
    sbtd_config(h, SBTD_CFG_RAW_COMMANDS, 0);
    check(r == 0 && b.n > 0 && same(&b, &c), "a lone letter a is said by its name, as <<~EY>> is");
    forget(&b);
    forget(&c);
    say(h, "a dog", &b);
    sbtd_config(h, SBTD_CFG_LETTERS, 0);
    say(h, "a", &c);
    check(c.n > 0 && b.n > 0, "the article a in a sentence and with letters off speaks");
    sbtd_config(h, SBTD_CFG_LETTERS, 1);
    forget(&b);
    forget(&c);
    say(h, "Cap Z", &b);
    say(h, "cap", &c);
    check(b.n > c.n + 1000, "cap and a letter: the letter's name after the word");
    forget(&b);
    forget(&c);

    /* commands are read as text unless allowed */
    say(h, "<<P9>>high", &b);
    sbtd_config(h, SBTD_CFG_RAW_COMMANDS, 1);
    say(h, "<<P9>>high", &c);
    sbtd_config(h, SBTD_CFG_RAW_COMMANDS, 0);
    check(b.n > c.n * 3 / 2, "embedded commands are read as text unless allowed");
    forget(&b);
    forget(&c);

    /* settings */
    sbtd_set_volume(h, 50);
    say(h, "Hello, I am Doctor Sbaitso.", &b);
    sbtd_set_volume(h, 100);
    sprintf(what, "volume 50 halves the level (%d and %d)", peak(&b), peak(&a));
    check(b.n == a.n && peak(&b) * 2 >= peak(&a) - 512 && peak(&b) * 2 <= peak(&a) + 512, what);
    forget(&b);
    sbtd_set(h, SBTD_TEMPO, 200);
    say(h, "Hello, I am Doctor Sbaitso.", &b);
    sbtd_set(h, SBTD_TEMPO, 100);
    sprintf(what, "tempo 200 about halves the length (%ld and %ld samples)", b.n, a.n);
    check(b.n > a.n * 4 / 10 && b.n < a.n * 6 / 10, what);
    forget(&b);
    sbtd_set(h, SBTD_TEMPO, 1000);
    check(sbtd_get(h, SBTD_TEMPO) == 600, "a tempo out of range is held to 600");
    sbtd_set(h, SBTD_TEMPO, 100);
    for (i = 0; i <= 9; i += 9) {
        sbtd_set(h, SBTD_SPEED, i);
        say(h, "Hello, I am Doctor Sbaitso.", &b);
        sprintf(what, "speed step %d speaks (%ld samples)", i, b.n);
        check(b.n > 0 && (i == 0 ? b.n > a.n : b.n < a.n), what);
        forget(&b);
    }
    sbtd_set(h, SBTD_SPEED, 5);
    sbtd_set(h, SBTD_PITCH, 8);
    say(h, "Hello, I am Doctor Sbaitso.", &b);
    sbtd_set(h, SBTD_PITCH, 5);
    check(b.n > 0 && !same(&a, &b), "the pitch step changes the voice");
    forget(&b);
    sbtd_set(h, SBTD_TONE, 1);
    say(h, "Hello, I am Doctor Sbaitso.", &b);
    sbtd_set(h, SBTD_TONE, 0);
    check(b.n > 0 && !same(&a, &b), "treble changes the voice");
    forget(&b);
    check(sbtd_config(h, SBTD_CFG_SAMPLE_RATE, 22050) == 0 && sbtd_sample_rate(h) == 22050, "the output rate can be 22050");
    say(h, "Hello, I am Doctor Sbaitso.", &b);
    sbtd_config(h, SBTD_CFG_SAMPLE_RATE, 0);
    sprintf(what, "at 22050 Hz there are 2.6 times as many samples (%ld and %ld)", b.n, a.n);
    check(b.n > a.n * 25 / 10 && b.n < a.n * 27 / 10, what);
    forget(&b);
    check(sbtd_config(h, SBTD_CFG_SAMPLE_RATE, 100) == -1 && sbtd_config(h, 99, 0) == -1, "bad configuration is refused");

    /* silence and odd input */
    memset(&b, 0, sizeof b);
    sbtd_begin(h, on_audio, &b);
    sbtd_text(h, "One.", -1);
    sbtd_silence(h, 500);
    sbtd_text(h, "Two.", -1);
    r = sbtd_end(h);
    check(r == 0 && b.n > 8475 / 2, "a silence inside an utterance");
    forget(&b);
    r = say(h, "", &b);
    check(r == 0 && b.n == 0, "no text: no audio, no error");
    forget(&b);
    r = say(h, "   \n\t  ", &b);
    check(r == 0 && b.n == 0, "blanks only: no audio");
    forget(&b);
    {
        char *big = (char *)malloc(5001);
        for (i = 0; i < 5000; i++)
            big[i] = "The quick brown fox jumps. "[i % 27];
        big[5000] = 0;
        r = say(h, big, &b);
        sprintf(what, "5000 characters speak (%.1f s)", b.n / 8475.0);
        check(r == 0 && b.n > 8475 * 100, what);
        forget(&b);
        for (i = 0; i < 5000; i++)
            big[i] = (char)('a' + i % 26);
        r = say(h, big, &b);
        check(r == 0 && b.n > 0, "5000 letters without a blank speak");
        forget(&b);
        free(big);
    }
    sbtd_close(h);
    forget(&a);
    free(g_lib);
    printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
