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
const int sdm_cut_at_marks = 0;
const char *const sdm_names = "()\"*^";
const int sdm_has_pitch = 1;
const int sdm_has_range = 0;
static void *h;

const SdmVoice *sdm_voices(int *n)
{
    static const SdmVoice v[] = { { "SmoothTalker", "en-US", "none", 'm' } };
    *n = 1;
    return v;
}
static const char *const rates[] = { "8475", "22050" };   /* the engine's own, and one that every card knows */
enum { O_VOLUME, O_TREBLE, O_STEPS, O_RAW, O_RATE };
SdmOption sdm_options[] = {
    SDM_NUMBER("EngineVolume", "the engine's own volume step; above 5 it distorts", 0, 9, 5),
    SDM_YES_NO("Treble", "whether the engine's treble tone is on", 0),
    SDM_YES_NO("EngineSpeeds", "whether the rate uses the engine's own ten speeds, and not an even scale that goes faster", 0),
    SDM_YES_NO("EmbeddedCommands", "whether the engine's own commands in a text, such as <<P7>>, are obeyed", 0),
    SDM_WORDS("SampleRate", "the sound sent to the sound card, in samples a second", rates, 1, 1),
    SDM_END };
#define OPT(o) (sdm_options[o].value)
int sdm_rate(void) { return sbtd_sample_rate(h); }
int sdm_open(const char *dir, char *err, int size)
{
    (void)dir;
    h = sbtd_open();
    if (!h) { snprintf(err, (size_t)size, "SmoothTalker did not start"); return -1; }
    sbtd_config(h, SBTD_CFG_SAMPLE_RATE, 22050);     /* sound cards know this one */
    return 0;
}
void sdm_configure(void)
{
    sbtd_config(h, SBTD_CFG_SAMPLE_RATE, OPT(O_RATE) ? 22050 : 0);
    sbtd_config(h, SBTD_CFG_RAW_COMMANDS, OPT(O_RAW));
}
int sdm_speak(const char *text, const SdmParams *p, const int *offs, const int *ids, int n)
{
    int a = 0, i, rc;
    sbtd_set_volume(h, p->volume);
    if ((rc = sbtd_begin(h, sdm_out, NULL)) != 0) return rc;
    sbtd_set(h, SBTD_PITCH, p->pitch / 10 > 9 ? 9 : p->pitch / 10);
    /* half to four times the engine's own speed, with its pitch kept */
    sbtd_set(h, SBTD_VOLUME, OPT(O_VOLUME));
    sbtd_set(h, SBTD_TONE, OPT(O_TREBLE));
    sbtd_set(h, SBTD_SPEED, !OPT(O_STEPS) ? 5 : p->rate / 10 > 9 ? 9 : p->rate / 10);
    if (OPT(O_STEPS)) sbtd_set(h, SBTD_TEMPO, 100);
    else sbtd_set(h, SBTD_TEMPO, (int)(100 * pow(2, (p->rate - 50) / (p->rate > 50 ? 25.0 : 50.0)) + 0.5));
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
