/*
 * Drives the library with the command language of test/oracle (see the
 * comment above main() in test/oracle/dos.c) and prints results in the same
 * format, so the two outputs can be compared byte for byte.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sbtalker.h"

static unsigned long h, n;
static int lastpos;
static void prog(void *u, int p) { (void)u; lastpos = p; }

static void emit(void *u, unsigned char s)
{
    (void)u;
    h ^= s;
    h = (h * 16777619UL) & 0xffffffffUL;
    n++;
}

int main(void)
{
    char line[4096], out[300];
    int next, r;
    sbt_engine *e = sbt_create();
    if (!e) return 1;
    while (fgets(line, sizeof line, stdin)) {
        size_t L = strlen(line);
        int fail = 0;
        while (L && (line[L - 1] == '\n' || line[L - 1] == '\r')) line[--L] = 0;
        if (!strncmp(line, "T ", 2) || !strncmp(line, "X ", 2)) {
            int st = 1;
            const char *t = line + 2;
            if (line[0] == 'X') {
                st = atoi(line + 2);
                t = strchr(line + 2, ' ');
                t = t ? t + 1 : "";
            }
            r = sbt_translate(e, t, st, out, &next);
            if (r) { printf("FAIL\n"); fail = 1; }
            else if (line[0] == 'X') printf("%d|%s\n", next, out);
            else printf("%s\n", out);
        } else if (!strncmp(line, "H ", 2)) {
            sbt_voice v;
            char *bar = strchr(line, '|');
            if (!bar) continue;
            v.gender = 0;
            sscanf(line + 2, "%d %d %d %d", &v.tone, &v.volume, &v.pitch, &v.speed);
            h = 2166136261UL; n = 0;
            r = sbt_synthesize(e, bar + 1, &v, emit, 0, 0);
            if (r == SBT_ERR_LOCKUP) { printf("%lu FAIL %08lx\n", n, h); fail = 1; }
            else printf("%lu %d %08lx\n", n, r, h);
        } else if (!strncmp(line, "W ", 2)) {
            h = 2166136261UL; n = 0;
            if (getenv("SBT_PROGRESS")) r = sbt_speak_ex(e, line + 2, emit, 0, 0, prog, 0);
            else r = sbt_speak(e, line + 2, emit, 0, 0);
            if (r) { printf("%lu FAIL %08lx\n", n, h); fail = 1; }
            else printf("%lu %08lx\n", n, h);
        } else if (!strncmp(line, "V ", 2)) {
            sbt_voice v;
            sbt_voice_default(&v);
            sscanf(line + 2, "%d %d %d %d %d", &v.gender, &v.tone, &v.volume, &v.pitch, &v.speed);
            sbt_set_voice(e, &v);
        } else if (!strncmp(line, "A ", 2)) {
            char *bar = strchr(line, '|');
            if (!bar) continue;
            *bar = 0;
            sbt_dict_add(e, line + 2, bar + 1);
        } else if (!strncmp(line, "R ", 2)) {
            sbt_dict_remove(e, line + 2);
        } else if (!strcmp(line, "C")) {
            sbt_dict_clear(e);
        }
        fflush(stdout);
        if (fail) sbt_reset(e);
    }
    sbt_destroy(e);
    return 0;
}
