/*
 * sbtalk - command line front end for the sbtalker library.
 *
 *   sbtalk [options] [text...]       text from the arguments, or stdin
 *
 *   -o FILE     output file (default sbtalk.wav, "-" for stdout)
 *   -r RATE     sample rate written to the WAV header (default 8475, the
 *               rate of Creative's BLASTER.DRV)
 *   -R          write raw unsigned 8-bit samples instead of WAV
 *   -t          only print the phoneme translation
 *   -p          the text is a phoneme string: synthesize it directly
 *   -P n -S n -V n -T n -G n   pitch, speed, volume, tone, gender
 *   -d WORD=PHONEMES           add an exception dictionary entry
 *
 * Texts longer than 255 characters are split at spaces into chunks of at
 * most 255 characters, as DOS clients of SBTALKER had to do.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sbtalker.h"

typedef struct {
    unsigned char *data;
    unsigned long len, cap;
} Buf;

static void collect(void *user, unsigned char s)
{
    Buf *b = (Buf *)user;
    if (b->len == b->cap) {
        unsigned long ncap = b->cap ? b->cap * 2 : 65536UL;
        unsigned char *nd = (unsigned char *)realloc(b->data, (size_t)ncap);
        if (!nd) { fprintf(stderr, "sbtalk: out of memory\n"); exit(1); }
        b->data = nd;
        b->cap = ncap;
    }
    b->data[b->len++] = s;
}

static void put32(FILE *f, unsigned long v)
{
    fputc((int)(v & 0xff), f); fputc((int)((v >> 8) & 0xff), f);
    fputc((int)((v >> 16) & 0xff), f); fputc((int)((v >> 24) & 0xff), f);
}

static void put16(FILE *f, unsigned v)
{
    fputc((int)(v & 0xff), f); fputc((int)((v >> 8) & 0xff), f);
}

static void write_wav(FILE *f, const Buf *b, unsigned long rate)
{
    fwrite("RIFF", 1, 4, f); put32(f, 36 + b->len);
    fwrite("WAVEfmt ", 1, 8, f); put32(f, 16);
    put16(f, 1); put16(f, 1); put32(f, rate); put32(f, rate);
    put16(f, 1); put16(f, 8);
    fwrite("data", 1, 4, f); put32(f, b->len);
    if (b->len) fwrite(b->data, 1, (size_t)b->len, f);
}

static char *read_all(FILE *f)
{
    size_t cap = 4096, len = 0, n;
    char *s = (char *)malloc(cap);
    if (!s) return 0;
    while ((n = fread(s + len, 1, cap - len - 1, f)) > 0) {
        len += n;
        if (cap - len < 2) {
            char *ns = (char *)realloc(s, cap * 2);
            if (!ns) { free(s); return 0; }
            s = ns; cap *= 2;
        }
    }
    s[len] = 0;
    return s;
}

static void usage(void)
{
    fprintf(stderr,
        "usage: sbtalk [-o file] [-r rate] [-R] [-t] [-p] [-P n] [-S n] [-V n] [-T n] [-G n]\n"
        "              [-d WORD=PHONEMES] [text...]\n");
    exit(2);
}

int main(int argc, char **argv)
{
    const char *outname = "sbtalk.wav";
    unsigned long rate = SBT_SAMPLE_RATE;
    int raw = 0, only_translate = 0, phonemes = 0, i, rc = 0;
    sbt_voice v;
    sbt_engine *e;
    char *text = 0, *p;
    size_t tlen = 0;
    Buf buf = {0, 0, 0};

    e = sbt_create();
    if (!e) { fprintf(stderr, "sbtalk: out of memory\n"); return 1; }
    sbt_voice_default(&v);

    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (a[0] != '-' || a[1] == 0) break;
        if (!strcmp(a, "--")) { i++; break; }
        switch (a[1]) {
        case 'R': raw = 1; break;
        case 't': only_translate = 1; break;
        case 'p': phonemes = 1; break;
        case 'o': case 'r': case 'P': case 'S': case 'V': case 'T': case 'G': case 'd':
            if (i + 1 >= argc) usage();
            if (a[1] == 'o') outname = argv[++i];
            else if (a[1] == 'r') rate = strtoul(argv[++i], 0, 10);
            else if (a[1] == 'P') v.pitch = atoi(argv[++i]);
            else if (a[1] == 'S') v.speed = atoi(argv[++i]);
            else if (a[1] == 'V') v.volume = atoi(argv[++i]);
            else if (a[1] == 'T') v.tone = atoi(argv[++i]);
            else if (a[1] == 'G') v.gender = atoi(argv[++i]);
            else {
                char *eq, *arg = argv[++i];
                eq = strchr(arg, '=');
                if (!eq) usage();
                *eq = 0;
                sbt_dict_add(e, arg, eq + 1);
                *eq = '=';
            }
            break;
        default: usage();
        }
    }
    sbt_set_voice(e, &v);

    if (i < argc) {
        int k;
        for (k = i; k < argc; k++) tlen += strlen(argv[k]) + 1;
        text = (char *)malloc(tlen + 1);
        if (!text) return 1;
        text[0] = 0;
        for (k = i; k < argc; k++) {
            if (k > i) strcat(text, " ");
            strcat(text, argv[k]);
        }
    } else {
        text = read_all(stdin);
        if (!text) return 1;
    }
    for (p = text; *p; p++) if (*p == '\n' || *p == '\r' || *p == '\t') *p = ' ';

    p = text;
    while (*p) {
        char chunk[256], out[256];
        size_t n = strlen(p);
        if (n > 255) {
            n = 255;
            while (n > 0 && p[n] != ' ') n--;
            if (n == 0) n = 255;
        }
        memcpy(chunk, p, n);
        chunk[n] = 0;
        p += n;
        while (*p == ' ') p++;

        if (only_translate) {
            int pos = 0, r;
            do {
                r = sbt_translate(e, chunk, pos + 1, out, &pos);
                if (r) { fprintf(stderr, "sbtalk: translator failure\n"); rc = 1; break; }
                if (out[0]) puts(out);
            } while (out[0]);
        } else if (phonemes) {
            int r = sbt_synthesize(e, chunk, &v, collect, &buf, 0);
            if (r > 0) { fprintf(stderr, "sbtalk: bad phoneme at position %d\n", r); rc = 1; }
            else if (r < 0) { fprintf(stderr, "sbtalk: synthesizer failure\n"); rc = 1; }
        } else {
            if (sbt_speak(e, chunk, collect, &buf, 0)) {
                fprintf(stderr, "sbtalk: engine failure\n");
                rc = 1;
            }
        }
    }

    if (!only_translate) {
        FILE *f = strcmp(outname, "-") ? fopen(outname, "wb") : stdout;
        if (!f) { perror(outname); return 1; }
        if (raw) { if (buf.len) fwrite(buf.data, 1, (size_t)buf.len, f); }
        else write_wav(f, &buf, rate);
        if (f != stdout) fclose(f);
        fprintf(stderr, "sbtalk: %lu samples\n", buf.len);
    }
    free(buf.data);
    free(text);
    sbt_destroy(e);
    return rc;
}
