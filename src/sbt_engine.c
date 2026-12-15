/* Engine instance management and user exception dictionary. */
#include <stdlib.h>
#include <string.h>
#include "sbt_internal.h"

static void free_tree(sbt_dict_node *n)
{
    if (!n) return;
    free_tree(n->left);
    free_tree(n->right);
    free(n);
}

void sbt_reset(sbt_engine *e)
{
    sbt_dict_node *d = e->dict;
    free_tree(d);
    memset(e, 0, sizeof *e);
    /* initial DGROUP values */
    e->dict_on = sbt_dgroup[0x42];
    memcpy(e->rec, sbt_dgroup + 0x48c, sizeof e->rec);
}

sbt_engine *sbt_create(void)
{
    sbt_engine *e = (sbt_engine *)calloc(1, sizeof *e);
    if (e) sbt_reset(e);
    return e;
}

void sbt_destroy(sbt_engine *e)
{
    if (!e) return;
    free_tree(e->dict);
    free(e);
}

/* run-time 054F:5615 - Pascal string 'a < b' */
int sbt_ps_less(const unsigned char *a, const unsigned char *b)
{
    int lt = a[0] < b[0];
    unsigned n = lt ? a[0] : b[0], i;
    for (i = 1; i <= n; i++) {
        if (a[i] != b[i]) return a[i] < b[i];
    }
    return lt;
}

/* ------------------------------------------------------------------ */
/* Voice settings (API function 2)                                    */
/* ------------------------------------------------------------------ */

void sbt_set_voice(sbt_engine *e, const sbt_voice *v)
{
    sbt_voice def;
    unsigned char *r = e->rec[0];
    if (!v) { sbt_voice_default(&def); v = &def; }
    e->tone_set = (unsigned char)v->tone;
    e->gender_set = (unsigned char)v->gender;
    e->vsp = 0;
    e->quote = 0;
    r[4] = (unsigned char)v->volume; r[5] = (unsigned char)((unsigned)v->volume >> 8);
    r[0] = (unsigned char)v->pitch;  r[1] = (unsigned char)((unsigned)v->pitch >> 8);
    r[2] = (unsigned char)v->speed;  r[3] = (unsigned char)((unsigned)v->speed >> 8);
    r[6] = (unsigned char)v->tone;
    r[7] = (unsigned char)v->gender;
    e->nest = 0;
}

/* ------------------------------------------------------------------ */
/* Exception dictionary (API functions 3, 4 and 5)                    */
/* ------------------------------------------------------------------ */

static void to_pstr(unsigned char *p, const char *s)
{
    size_t n = strlen(s);
    if (n > 255) n = 255;
    p[0] = (unsigned char)n;
    memcpy(p + 1, s, n);
}

static void upcase(unsigned char *p)
{
    unsigned i;
    for (i = 1; i <= p[0]; i++)
        if (p[i] >= 'a' && p[i] <= 'z') p[i] = (unsigned char)(p[i] - 0x20);
}

static int dict_insert(sbt_dict_node **pp, const unsigned char *phon, const unsigned char *word)
{
    sbt_dict_node *n = *pp;
    if (!n) {
        n = (sbt_dict_node *)calloc(1, sizeof *n);
        if (!n) return -1;
        memcpy(n->word, word, (size_t)word[0] + 1);
        memcpy(n->phon, phon, (size_t)phon[0] + 1);
        *pp = n;
        return 0;
    }
    if (sbt_ps_less(word, n->word)) return dict_insert(&n->left, phon, word);
    if (sbt_ps_less(n->word, word)) return dict_insert(&n->right, phon, word);
    memcpy(n->phon, phon, (size_t)phon[0] + 1);
    return 0;
}

int sbt_dict_add(sbt_engine *e, const char *word, const char *phonemes)
{
    /* the client passes the word at +0x20 and the phonemes at +0x120 */
    unsigned char *w = SBT_TEXT(e), *p = SBT_OUT(e);
    to_pstr(w, word);
    to_pstr(p, phonemes);
    if (w[0] == 0) return 0;
    upcase(w);
    return dict_insert(&e->dict, p, w);
}

/* in-order predecessor replacement, as 0112:0522 */
static void dict_pred(sbt_dict_node **pp, sbt_dict_node *q)
{
    sbt_dict_node *r = *pp;
    if (r->right) { dict_pred(&r->right, q); return; }
    memcpy(q->word, r->word, sizeof q->word);
    memcpy(q->phon, r->phon, sizeof q->phon);
    *pp = r->left;
    free(r);
}

static void dict_delete(sbt_dict_node **pp, const unsigned char *w)
{
    sbt_dict_node *q = *pp;
    if (!q) return;
    if (sbt_ps_less(w, q->word)) { dict_delete(&q->left, w); return; }
    if (sbt_ps_less(q->word, w)) { dict_delete(&q->right, w); return; }
    if (!q->right) { *pp = q->left; free(q); }
    else if (!q->left) { *pp = q->right; free(q); }
    else dict_pred(&q->left, q);
}

void sbt_dict_remove(sbt_engine *e, const char *word)
{
    unsigned char *w = SBT_TEXT(e);
    to_pstr(w, word);
    if (w[0] == 0) return;
    upcase(w);
    dict_delete(&e->dict, w);
}

void sbt_dict_clear(sbt_engine *e)
{
    free_tree(e->dict);
    e->dict = 0;
}

/* ------------------------------------------------------------------ */
/* Speak text (API function 7)                                        */
/* ------------------------------------------------------------------ */

typedef struct {
    sbt_progress_fn fn;
    void *user;
    const unsigned short *segtag;      /* text position of each segment char */
    int seglen;
} Prog;

static void seg_progress(void *u, int pos, unsigned long sample)
{
    Prog *p = (Prog *)u;
    (void)sample;
    if (pos >= 0 && pos < p->seglen) p->fn(p->user, p->segtag[pos + 1]);
}

int sbt_speak_ex(sbt_engine *e, const char *text, sbt_sample_fn emit, void *user,
                 unsigned long *nsamples, sbt_progress_fn progress, void *puser)
{
    unsigned char out[260];             /* locals of 0112:3E9D */
    unsigned char seg[264];
    unsigned short segtag[264];
    int pos = 0, r = 0;
    unsigned long total = 0;
    Prog pr;

    memset(out, 0, sizeof out);
    memset(seg, 0, sizeof seg);
    memset(segtag, 0, sizeof segtag);
    pr.fn = progress; pr.user = puser; pr.segtag = segtag; pr.seglen = 0;
    sbt_put_text(e, text);
    for (;;) {
        int n, i, j;
        if (e->abort_flag) { r = SBT_ERR_ABORTED; break; }
        pos = sbt_translate_buf(e, SBT_TEXT(e), out, pos + 1);
        if (pos == -0x10000) { r = SBT_ERR_LOCKUP; break; }
        n = out[0];
        if (n == 0) break;
        j = 1;
        seg[0] = 0;
        for (i = 1; i <= n + 1; i++) {
            int flush = (i == n + 1);
            unsigned char c = flush ? 0 : out[i];
            if (flush || c == 'M' || c == 'F') {
                if (j != 1) {               /* 0112:3E14 */
                    const unsigned char *rec = e->rec[e->vsp];
                    unsigned long ns = 0;
                    pr.seglen = seg[0];
                    r = sbt_synth_pstr(e, seg, e->tone_set,
                                       (short)(rec[0] | ((unsigned)rec[1] << 8)),
                                       (short)(rec[2] | ((unsigned)rec[3] << 8)),
                                       (short)(rec[4] | ((unsigned)rec[5] << 8)),
                                       emit, user, &ns,
                                       progress ? seg_progress : 0, &pr);
                    total += ns;
                    if (r == SBT_ERR_LOCKUP || r == SBT_ERR_ABORTED) goto done;
                }
                j = 1;
                seg[0] = 0;
            } else {
                seg[j] = c;
                segtag[j] = e->tag_out[i];
                seg[0] = (unsigned char)j;
                j++;
            }
        }
    }
done:
    if (r == SBT_ERR_ABORTED) e->ovf[0] = 0;   /* do not leak into the next text */
    SBT_TEXT(e)[0] = 0;                 /* TSR clears both lengths afterwards */
    SBT_OUT(e)[0] = 0;
    if (nsamples) *nsamples = total;
    return (r == SBT_ERR_LOCKUP || r == SBT_ERR_ABORTED) ? r : 0;
}

int sbt_speak(sbt_engine *e, const char *text, sbt_sample_fn emit, void *user,
              unsigned long *nsamples)
{
    return sbt_speak_ex(e, text, emit, user, nsamples, 0, 0);
}

void sbt_abort(sbt_engine *e, int on)
{
    e->abort_flag = on;
}

void sbt_set_tempo(sbt_engine *e, int percent)
{
    if (percent < 25) percent = 25;
    if (percent > 600) percent = 600;
    e->tempo = percent;
}

/* The engine's own name for a letter or digit as a phoneme string
 * (DGROUP:00AA + c*6 for letters, DGROUP:0308 + d*10 for digits). */
const char *sbt_char_name(int c)
{
    static char buf[16];
    const unsigned char *p;
    if (c >= 'a' && c <= 'z') c -= 0x20;
    if (c >= 'A' && c <= 'Z') p = sbt_dgroup + 0xaa + c * 6;
    else if (c >= '0' && c <= '9') p = sbt_dgroup + 0x308 + (c - '0') * 10;
    else return 0;
    memcpy(buf, p + 1, p[0]);
    buf[p[0]] = 0;
    return buf;
}

void sbt_voice_default(sbt_voice *v)
{
    v->gender = 0;
    v->tone = 0;
    v->volume = 5;
    v->speed = 5;
    v->pitch = 5;
}
