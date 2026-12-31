/* SPDX-License-Identifier: MIT
 * adapter.c: SmoothTalker 3.5 (SBTalker, Dr. Sbaitso) for the shared Speech Dispatcher module (sd_engine.c).
 * This licence covers the files in linux/ only, not the engine. */
#include <math.h>
#include <stdio.h>
#include "sbtdrv.h"
#include "sd_engine.h"

const char *const sdm_name = "sbtalker";
const int sdm_charset = SDM_UTF8;
const int sdm_max_chunk = 1000;
const int sdm_gap_ms = 120;
static void *h;

const SdmVoice *sdm_voices(int *n)
{
    static const SdmVoice v[] = { { "SmoothTalker", "en-US", "none", 'm' } };
    *n = 1;
    return v;
}
int sdm_rate(void) { return sbtd_sample_rate(h); }
int sdm_open(const char *dir, char *err, int size)
{
    (void)dir;
    h = sbtd_open();
    if (!h) { snprintf(err, (size_t)size, "SmoothTalker did not start"); return -1; }
    sbtd_config(h, SBTD_CFG_SAMPLE_RATE, 22050);     /* sound cards know this one */
    return 0;
}
int sdm_speak(const char *text, const SdmParams *p, const int *offs, const int *ids, int n)
{
    int a = 0, i, rc;
    sbtd_set_volume(h, p->volume);
    if ((rc = sbtd_begin(h, sdm_out, NULL)) != 0) return rc;
    sbtd_set(h, SBTD_PITCH, p->pitch / 10 > 9 ? 9 : p->pitch / 10);
    /* half to four times the engine's own speed, with its pitch kept */
    sbtd_set(h, SBTD_TEMPO, (int)(100 * pow(2, (p->rate - 50) / (p->rate > 50 ? 25.0 : 50.0)) + 0.5));
    for (i = 0; i < n && !rc; i++) {
        if (offs[i] > a) rc = sbtd_text(h, text + a, offs[i] - a);
        a = offs[i];
        if (!rc) rc = sbtd_mark(h, ids[i]);
    }
    if (!rc && text[a]) rc = sbtd_text(h, text + a, -1);
    i = sbtd_end(h);
    return rc < 0 ? rc : i;
}
void sdm_abort(void) { if (h) sbtd_abort(h); }
