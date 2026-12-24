/*
 * Band compressor (dynamic EQ): three bands with free frequency and Q. Each one
 * is turned down only while that band itself is louder than its threshold; the
 * rest of the sound stays as it is.
 *
 * One band-pass per band does both jobs: its level drives the compression, and
 * out = in + (gain - 1) * band. So what "Listen" plays is exactly what is
 * measured and turned down, and with gain 1 the sound is untouched.
 *
 * The level comes from the filter's three outputs: band^2 - low * high / Q^2 is
 * constant for a steady note, without the ripple of a rectifier. That is why
 * even fast settings do not distort low notes. Other notes add a ripple at the
 * distance to the band; a low-pass at the band's own frequency removes it.
 */
#include <stdio.h>
#include "om_module.h"
#include "om_dsp.h"

#define BANDS 3
#define SUB   8                         /* gain curve every 8 samples, ramped */
#define KNEE  6.0f
enum { FREQ, QUAL, THRESH, RATIO, PER };
enum { ATTACK = BANDS * PER, RELEASE, LISTEN, LEVEL, N };
static const char *const L[] = { "Off", "Band 1", "Band 2", "Band 3" };
#define BAND(n, f, r) { n " Freq", "Hz", 20, 16000, f, OM_P_LOG }, { n " Q", "", 0.3f, 10, 1, OM_P_LOG }, \
                      { n " Threshold", "dB", -60, 0, -30, OM_P_FLOAT }, { n " Ratio", ":1", 1, 20, r, OM_P_LOG }
static const om_param_t P[N] = {
    BAND("1", 100, 4), BAND("2", 400, 1), BAND("3", 2500, 1),
    { "Attack", "ms", 0.5f, 200, 10, OM_P_LOG }, { "Release", "ms", 20, 2000, 150, OM_P_LOG },
    { "Listen", "", 0, 3, 0, OM_P_ENUM, L }, { "Level", "dB", -24, 12, 0, OM_P_FLOAT },
};

typedef struct {
    float f, q, tf, tq;                 /* logarithms; t.. = where it is going */
    float thr, slope, gr, g;            /* gr = reduction in dB, g = as a factor */
    float c[4], d[4];                   /* filter: k, a1, a2, a3 and their ramps */
    float z[2][2], e[2], le;            /* filter state, level, its low-pass */
    int moving, idle;
} band_t;
typedef struct { float sr, att, rel; int fresh, want, cur; band_t b[BANDS]; om_smooth_t lv, mix; } st_t;

static int open_(void *p, const om_host_t *h)
{
    st_t *s = p;
    s->sr = h->sample_rate; s->fresh = 1;
    for (int i = 0; i < BANDS; i++) s->b[i].g = 1;
    return 0;
}
static void reset(void *p) { st_t *s = p; for (int i = 0; i < BANDS; i++) { band_t *b = &s->b[i]; memset(b->z, 0, sizeof b->z); b->e[0] = b->e[1] = 0; b->gr = 0; b->g = 1; } }
static void set(void *p, uint32_t i, float v)
{
    st_t *s = p;
    if (i < BANDS * PER) {
        band_t *b = &s->b[i / PER];
        switch (i % PER) {
        case FREQ:   b->tf = logf(v); b->moving = 1; break;
        case QUAL:   b->tq = logf(v); b->moving = 1; break;
        case THRESH: b->thr = v; break;
        default:     b->slope = v < 1.005f ? 0 : 1 - 1 / v; break;
        }
        return;
    }
    switch (i) {
    case ATTACK:  s->att = om_pole(v, s->sr / SUB); break;
    case RELEASE: s->rel = om_pole(v, s->sr / SUB); break;
    case LISTEN:  s->want = (int)(v + 0.5f); break;
    case LEVEL:   s->lv.t = om_db(v); break;
    }
}
static void format(void *p, uint32_t i, float v, char *t, size_t size)
{
    (void)p;
    if (i < BANDS * PER && i % PER == RATIO && v < 1.005f) snprintf(t, size, "Off");
}

static void tune(st_t *s, band_t *b, float k)
{
    float to[4], hz;
    if (!b->moving) { memset(b->d, 0, sizeof b->d); return; }
    b->f += k * (b->tf - b->f); b->q += k * (b->tq - b->q);
    if (fabsf(b->tf - b->f) + fabsf(b->tq - b->q) < 0.0005f) { b->f = b->tf; b->q = b->tq; b->moving = 0; }
    hz = expf(b->f);
    float g = tanf(OM_PI * hz / s->sr);
    to[0] = expf(-b->q); to[1] = 1 / (1 + g * (g + to[0])); to[2] = g * to[1]; to[3] = g * to[2];
    for (int i = 0; i < 4; i++) { if (b->c[1] == 0) b->c[i] = to[i]; b->d[i] = (to[i] - b->c[i]) * (1.0f / SUB); }
    b->le = 1 - expf(-2 * OM_PI * (hz < 2000 ? hz : 2000) / s->sr);
}

/* state variable filter; band[] gets the band-pass, returns the level squared */
static float filter(const band_t *b, float *z, float *lev, const float *in, float *band)
{
    float z0 = z[0], z1 = z[1], k = b->c[0], a1 = b->c[1], a2 = b->c[2], a3 = b->c[3], top = 0, l = *lev;
    for (int i = 0; i < SUB; i++) {
        k += b->d[0]; a1 += b->d[1]; a2 += b->d[2]; a3 += b->d[3];
        float x = in[i], v3 = x - z1, v1 = a1 * z0 + a2 * v3, v2 = z1 + a2 * z0 + a3 * v3, bp = k * v1;
        z0 = 2 * v1 - z0 + 1e-20f; z1 = 2 * v2 - z1;
        band[i] = bp;
        l += b->le * (bp * bp - k * k * v2 * (x - bp - v2) - l);
        if (l > top) top = l;
    }
    z[0] = z0; z[1] = z1; *lev = l;
    return top;
}

static void process(void *p, const float *const in[2], float *const out[2], uint32_t n)
{
    st_t *s = p;
    float glide = s->fresh ? 1 : om_pole(12, s->sr / SUB);
    if (s->fresh) { s->fresh = 0; s->lv.v = s->lv.t; }
    memcpy(out[0], in[0], n * sizeof(float)); memcpy(out[1], in[1], n * sizeof(float));
    for (uint32_t at = 0; at + SUB <= n; at += SUB) {
        float solo[2][SUB];
        float *o[2] = { out[0] + at, out[1] + at };
        if (s->want != s->cur) {                /* fade out of the old band first */
            s->mix.t = 0;
            if (s->mix.v < 0.001f) { s->mix.v = 0; s->cur = s->want; }
        } else s->mix.t = s->cur ? 1 : 0;
        for (int i = 0; i < BANDS; i++) {
            band_t *b = &s->b[i];
            int heard = s->cur == i + 1;
            float bp[2][SUB], e, r, over, want = 0, g, d;
            if (b->slope == 0 && b->gr == 0 && !heard) {
                if (!b->idle) { b->idle = 1; memset(b->z, 0, sizeof b->z); b->e[0] = b->e[1] = 0; }
                tune(s, b, 1); for (int j = 0; j < 4; j++) b->c[j] += SUB * b->d[j];
                continue;
            }
            b->idle = 0;
            tune(s, b, glide);
            e = filter(b, b->z[0], &b->e[0], o[0], bp[0]); r = filter(b, b->z[1], &b->e[1], o[1], bp[1]);
            for (int j = 0; j < 4; j++) b->c[j] += SUB * b->d[j];
            if (r > e) e = r;
            over = 10 * log10f(e + 1e-12f) - b->thr;
            if (over > KNEE / 2) want = over * b->slope;
            else if (over > -KNEE / 2) want = (over + KNEE / 2) * (over + KNEE / 2) / (2 * KNEE) * b->slope;
            b->gr += (want > b->gr ? s->att : s->rel) * (want - b->gr);
            if (want == 0 && b->gr < 0.001f) b->gr = 0;
            g = b->gr == 0 ? 1 : om_db(-b->gr);
            d = (g - b->g) * (1.0f / SUB);
            for (int j = 0; j < SUB; j++) {
                b->g += d;
                for (int c = 0; c < 2; c++) {
                    if (heard) solo[c][j] = b->g * bp[c][j];
                    o[c][j] += (b->g - 1) * bp[c][j];
                }
            }
            b->g = g;
        }
        if (s->cur) for (int j = 0; j < SUB; j++) { float m = om_smooth(&s->mix); for (int c = 0; c < 2; c++) o[c][j] += m * (solo[c][j] - o[c][j]); }
    }
    if (fabsf(s->lv.t - s->lv.v) < 1e-5f) s->lv.v = s->lv.t;
    if (s->lv.v != 1 || s->lv.t != 1) for (uint32_t j = 0; j < n; j++) { float g = om_smooth(&s->lv); out[0][j] *= g; out[1][j] *= g; }
}
/* the band that is turned down most */
static float reduction(const void *p) { const st_t *s = p; float r = 0; for (int i = 0; i < BANDS; i++) if (s->b[i].gr > r) r = s->b[i].gr; return r; }
static const om_module_t om_bandcomp = { OM_MODULE_ABI, "om.bandcomp", "Band Comp", "Dynamics", P, N, sizeof(st_t), open_, 0, reset, set, process, 0, format, .reduction = reduction };
OM_REGISTER(om_bandcomp)
