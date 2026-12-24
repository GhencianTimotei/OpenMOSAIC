/*
 * Parametric EQ: four bands with free frequency, gain and Q, the outer two
 * switchable to shelves, plus low cut and high cut (12 dB per octave).
 * Settings glide, so turning a knob while playing does not click. Bands at 0 dB
 * and cuts that are off are skipped: they cost nothing and change nothing.
 */
#include <stdio.h>
#include "om_module.h"
#include "om_dsp.h"

#define BANDS 4
enum { LOCUT, SHAPE1, F1, G1, Q1, F2, G2, Q2, F3, G3, Q3, SHAPE4, F4, G4, Q4, HICUT, LEVEL, N };
static const char *const LO[] = { "Bell", "Low shelf" }, *const HI[] = { "Bell", "High shelf" };
#define FREQ(n, d) { n, "Hz", 20, 20000, d, OM_P_LOG }
#define GAIN(n)    { n, "dB", -18, 18, 0, OM_P_FLOAT }
#define QUAL(n)    { n, "", 0.3f, 10, 1, OM_P_LOG }
static const om_param_t P[N] = {
    { "Low cut", "Hz", 20, 500, 20, OM_P_LOG },
    { "1 Shape", "", 0, 1, 1, OM_P_ENUM, LO }, FREQ("1 Freq", 80), GAIN("1 Gain"), QUAL("1 Q"),
    FREQ("2 Freq", 250), GAIN("2 Gain"), QUAL("2 Q"),
    FREQ("3 Freq", 800), GAIN("3 Gain"), QUAL("3 Q"),
    { "4 Shape", "", 0, 1, 1, OM_P_ENUM, HI }, FREQ("4 Freq", 3000), GAIN("4 Gain"), QUAL("4 Q"),
    { "High cut", "Hz", 1000, 20000, 20000, OM_P_LOG },
    { "Level", "dB", -24, 12, 0, OM_P_FLOAT },
};

/* A filter whose setting moves in a straight line across the block, not in
 * steps. Between two stable settings every point is stable too. */
typedef struct { float c[5], d[5]; int ramp; om_bq_t bq; } flt_t;
static void flt_set(flt_t *f, om_bqtype_t t, float hz, float q, float db, float sr, uint32_t n)
{
    float to[5];
    om_bq_set(&f->bq, t, hz, q, db, sr);
    memcpy(to, &f->bq.b0, sizeof to);           /* b0 b1 b2 a1 a2 */
    for (int i = 0; i < 5; i++) f->d[i] = (f->c[0] != 0 || f->c[1] != 0) ? (to[i] - f->c[i]) / (float)n : 0;
    memcpy(f->c, to, sizeof to);
    f->ramp = 1;
}
/* idle = as if flat; the next setting starts from there */
static void flt_clear(flt_t *f, int flat) { memset(f->c, 0, sizeof f->c); om_bq_clear(&f->bq); f->ramp = 0; if (flat) f->c[0] = 1; }
static void flt_run(flt_t *f, int ch, const float *in, float *out, uint32_t n)
{
    float b0 = f->c[0], b1 = f->c[1], b2 = f->c[2], a1 = f->c[3], a2 = f->c[4], z0 = f->bq.z[ch][0], z1 = f->bq.z[ch][1];
    const float *d = f->d;
    if (f->ramp) { float k = (float)n; b0 -= k * d[0]; b1 -= k * d[1]; b2 -= k * d[2]; a1 -= k * d[3]; a2 -= k * d[4]; }
    for (uint32_t i = 0; i < n; i++) {
        if (f->ramp) { b0 += d[0]; b1 += d[1]; b2 += d[2]; a1 += d[3]; a2 += d[4]; }
        float x = in[i], y = b0 * x + z0;
        z0 = b1 * x - a1 * y + z1 + 1e-20f;
        z1 = b2 * x - a2 * y;
        out[i] = y;
    }
    f->bq.z[ch][0] = z0; f->bq.z[ch][1] = z1;
}

typedef struct { float f, g, q, tf, tg, tq; int shelf, tshelf, moving, idle; flt_t fl; } band_t;      /* t.. = where it is going */
typedef struct { float f, tf; om_smooth_t mix; int moving, idle; flt_t fl; } cut_t;
typedef struct { float sr; int fresh; band_t b[BANDS]; cut_t lo, hi; om_smooth_t lv; } st_t;

static int open_(void *p, const om_host_t *h) { st_t *s = p; s->sr = h->sample_rate; s->fresh = 1; return 0; }
static void reset(void *p)
{
    st_t *s = p;
    for (int i = 0; i < BANDS; i++) om_bq_clear(&s->b[i].fl.bq);
    om_bq_clear(&s->lo.fl.bq); om_bq_clear(&s->hi.fl.bq);
}
static void set(void *p, uint32_t i, float v)
{
    st_t *s = p;
    static const uint8_t first[BANDS] = { F1, F2, F3, F4 };
    if (i == LOCUT)  { s->lo.mix.t = v > 20.01f; if (s->lo.mix.t > 0) s->lo.tf = v; s->lo.moving = 1; return; }
    if (i == HICUT)  { s->hi.mix.t = v < 19990.0f; if (s->hi.mix.t > 0) s->hi.tf = v; s->hi.moving = 1; return; }
    if (i == LEVEL)  { s->lv.t = om_db(v); return; }
    if (i == SHAPE1) { s->b[0].tshelf = v > 0.5f; s->b[0].moving = 1; return; }
    if (i == SHAPE4) { s->b[3].tshelf = v > 0.5f; s->b[3].moving = 1; return; }
    for (int k = 0; k < BANDS; k++)
        if (i >= first[k] && i < first[k] + 3u) {
            band_t *b = &s->b[k];
            if (i == first[k]) b->tf = logf(v); else if (i == first[k] + 1u) b->tg = fabsf(v) < 0.02f ? 0 : v; else b->tq = logf(v);
            b->moving = 1;
        }
}

static int glide(float *v, float to, float k, float near)
{
    *v += k * (to - *v);
    if (fabsf(to - *v) > near) return 1;
    *v = to; return 0;
}
/* A new shape goes through 0 dB, where bell and shelf are the same. */
static void band_step(st_t *s, int i, float k, uint32_t n)
{
    band_t *b = &s->b[i];
    int swap = b->shelf != b->tshelf, m;
    if (!b->moving) { b->fl.ramp = 0; return; }
    float want = swap ? 0 : b->tg;              /* at most 0.8 dB per ms, unless just loaded */
    if (k < 1) want = om_clamp(want, b->g - 0.8f / k, b->g + 0.8f / k);
    m = glide(&b->g, want, k, 0.005f) || want != (swap ? 0 : b->tg);
    if (swap && !m) { b->shelf = b->tshelf; m = 1; }
    m |= swap;
    m |= glide(&b->f, b->tf, k, 0.0005f);
    m |= glide(&b->q, b->tq, k, 0.0005f);
    b->moving = m;
    b->idle = !m && b->g == 0;
    if (b->idle) flt_clear(&b->fl, 1);
    /* as a shelf the same Q range runs from gentle to a clear bump, 1 = plain */
    else flt_set(&b->fl, !b->shelf ? OM_PEAK : i ? OM_HSHELF : OM_LSHELF, expf(b->f), b->shelf ? 0.707f * expf(0.6f * b->q) : expf(b->q), b->g, s->sr, n);
}
static void cut_step(st_t *s, cut_t *c, om_bqtype_t t, float k, uint32_t n)
{
    int on = c->mix.t > 0;
    if (!c->moving) { c->fl.ramp = 0; return; }
    if (c->idle && on) c->f = c->tf;            /* was off: start right there */
    c->moving = glide(&c->f, c->tf, k, c->tf * 0.0005f);
    if (fabsf(c->mix.t - c->mix.v) > 1e-4f) c->moving = 1; else c->mix.v = c->mix.t;
    c->idle = !c->moving && !on;
    if (c->idle) flt_clear(&c->fl, 0); else flt_set(&c->fl, t, c->f, 0.7071f, 0, s->sr, n);
}
static void cut_run(cut_t *c, float *const out[2], uint32_t n)
{
    float w[2][OM_BLOCK_MAX];
    if (c->idle) return;
    for (int ch = 0; ch < 2; ch++) flt_run(&c->fl, ch, out[ch], w[ch], n);
    for (uint32_t i = 0; i < n; i++) {
        float m = om_smooth(&c->mix);
        out[0][i] += m * (w[0][i] - out[0][i]); out[1][i] += m * (w[1][i] - out[1][i]);
    }
}

static void process(void *p, const float *const in[2], float *const out[2], uint32_t n)
{
    st_t *s = p;
    float k = s->fresh ? 1.0f : om_pole(12, s->sr / (float)n);
    if (s->fresh) {                             /* loading a preset: no glide */
        s->fresh = 0;
        for (int i = 0; i < BANDS; i++) s->b[i].shelf = s->b[i].tshelf;
        s->lo.f = s->lo.tf; s->hi.f = s->hi.tf; s->lo.mix.v = s->lo.mix.t; s->hi.mix.v = s->hi.mix.t; s->lv.v = s->lv.t;
    }
    memcpy(out[0], in[0], n * sizeof(float)); memcpy(out[1], in[1], n * sizeof(float));
    cut_step(s, &s->lo, OM_HP, k, n); cut_run(&s->lo, out, n);
    for (int i = 0; i < BANDS; i++) {
        band_t *b = &s->b[i];
        band_step(s, i, k, n);
        if (!b->idle) for (int c = 0; c < 2; c++) flt_run(&b->fl, c, out[c], out[c], n);
    }
    cut_step(s, &s->hi, OM_LP, k, n); cut_run(&s->hi, out, n);
    if (fabsf(s->lv.t - s->lv.v) < 1e-5f) s->lv.v = s->lv.t;
    if (s->lv.v != 1.0f || s->lv.t != 1.0f)
        for (uint32_t j = 0; j < n; j++) { float g = om_smooth(&s->lv); out[0][j] *= g; out[1][j] *= g; }
}
static void format(void *p, uint32_t i, float v, char *t, size_t size)
{
    (void)p;
    if ((i == LOCUT && v <= 20.01f) || (i == HICUT && v >= 19990.0f)) snprintf(t, size, "Off");
}
static const om_module_t om_peq = { OM_MODULE_ABI, "om.peq", "Param EQ", "Tone", P, N, sizeof(st_t), open_, 0, reset, set, process, 0, format };
OM_REGISTER(om_peq)
