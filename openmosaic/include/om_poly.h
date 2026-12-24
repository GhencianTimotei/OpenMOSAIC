/* One octave down and one octave up for any number of notes at once.
 * The sound is split into narrow bands, each a complex number whose angle is the phase of the partial in it.
 * Halving or doubling the angle shifts that partial by an octave; no pitch is searched, so chords just work.
 * Runs at an eighth of the sample rate. */
#ifndef OM_POLY_H
#define OM_POLY_H
#include "om_dsp.h"
#include <string.h>
#define OM_POLY_BANDS 56
#define OM_POLY_DIV 8
#define OM_POLY_ORDER 3
#define OM_POLY_BW 7.0f     /* Hz: half width of a band, + BQ * frequency. Wider answers faster, narrower tells close notes apart */
#define OM_POLY_BQ 0.06f
#define OM_POLY_SP 0.8f     /* distance between bands, in half widths */
#define OM_POLY_KD 0.1f
#define OM_POLY_RO 250      /* Hz: the sub gets rounder above */
#define OM_POLY_AL 1.0f
#define OM_POLY_SA 0.5f
typedef struct {
    int n, tick;
    om_bq_t in1, in2, up1, up2, dn1, dn2;
    float down, up;
    float pr[OM_POLY_BANDS], pi[OM_POLY_BANDS], g[OM_POLY_BANDS], wd[OM_POLY_BANDS], wu[OM_POLY_BANDS];
    float zr[OM_POLY_ORDER][OM_POLY_BANDS], zi[OM_POLY_ORDER][OM_POLY_BANDS];     /* filters in a row */
    float at[OM_POLY_BANDS];       /* centre, angle per step */
    float hr[OM_POLY_BANDS], hi[OM_POLY_BANDS], m[OM_POLY_BANDS];       /* half angle, size */
    float cr[OM_POLY_BANDS], ci[OM_POLY_BANDS], ur[OM_POLY_BANDS], ui[OM_POLY_BANDS];     /* centre's step, last angle */
    float lo[OM_POLY_BANDS], hi_[OM_POLY_BANDS], dev[OM_POLY_BANDS], w[OM_POLY_BANDS];    /* 1 / distance to the neighbours, distance heard, share */
    float kdev;
} om_poly_t;
static inline void om_poly_clear(om_poly_t *p)
{
    om_bq_t *f[] = { &p->in1, &p->in2, &p->up1, &p->up2, &p->dn1, &p->dn2 };
    for (int i = 0; i < 6; i++) om_bq_clear(f[i]);
    memset(p->zr, 0, sizeof p->zr); memset(p->zi, 0, sizeof p->zi);
    p->tick = 0; p->down = p->up = 0;
    for (int k = 0; k < OM_POLY_BANDS; k++) { p->hi[k] = p->m[k] = p->ui[k] = p->dev[k] = 0; p->hr[k] = p->ur[k] = 1; }
}
static inline void om_poly_init(om_poly_t *p, float sr)
{
    float fs = sr / OM_POLY_DIV, f = 32;
    om_bq_set(&p->in1, OM_LP, 1500, 0.54f, 0, sr); om_bq_set(&p->in2, OM_LP, 1500, 1.3f, 0, sr);
    om_bq_set(&p->up1, OM_LP, 1800, 0.54f, 0, sr); om_bq_set(&p->up2, OM_LP, 1800, 1.3f, 0, sr);
    om_bq_set(&p->dn1, OM_LP, 700, 0.54f, 0, sr); om_bq_set(&p->dn2, OM_LP, 700, 1.3f, 0, sr);
    for (p->n = 0; p->n < OM_POLY_BANDS && f < 900; p->n++) {
        int k = p->n; float b = OM_POLY_BW + OM_POLY_BQ * f, r = expf(-2 * OM_PI * b / fs), w = 2 * OM_PI * f / fs;
        p->pr[k] = r * cosf(w); p->pi[k] = r * sinf(w); p->g[k] = 1 - r;
        p->at[k] = w; p->cr[k] = cosf(w); p->ci[k] = sinf(w); p->lo[k] = p->hi_[k] = fs / (2 * OM_PI * OM_POLY_SP * b); if (k) p->lo[k] = p->hi_[k - 1];
        p->wd[k] = 1 / (1 + (f / OM_POLY_RO) * (f / OM_POLY_RO)); p->wu[k] = 1;
        f += OM_POLY_SP * b;
    }
    p->kdev = OM_POLY_KD;
    om_poly_clear(p);
}
static inline void om_poly_bands(om_poly_t *p, float x)
{
    int n = p->n; float down = 0, up = 0;
    for (int k = 0; k < n; k++) {
        float g = p->g[k], c = p->pr[k], s = p->pi[k], re = x + 1e-20f, im = 0;
        for (int o = 0; o < OM_POLY_ORDER; o++) {
            float a = p->zr[o][k], b = p->zi[o][k];
            p->zr[o][k] = re = c * a - s * b + g * re; p->zi[o][k] = im = s * a + c * b + g * im;
        }
        float m = sqrtf(re * re + im * im) + 1e-12f, q = 1 / m; re *= q; im *= q; p->m[k] = m;
        /* which frequency does this band hear? sin of the angle beyond the centre's own step */
        float er = p->ur[k] * p->cr[k] - p->ui[k] * p->ci[k], ei = p->ur[k] * p->ci[k] + p->ui[k] * p->cr[k];
        p->ur[k] = re; p->ui[k] = im;
        p->dev[k] += p->kdev * (im * er - re * ei - p->dev[k]);
        /* full share at its own centre, none at the next one: the shares of two neighbours add up to one */
        float dv = p->dev[k], sh = 1 - (dv > 0 ? dv * p->hi_[k] : -dv * p->lo[k]);
        p->w[k] = sh = sh > 0 ? sh : 0;
        up += sh * p->wu[k] * m * (re * re - im * im);
        /* half the angle: of the two roots, the one next to the last value */
        float hr, hi;
        if (re > 0) { hr = sqrtf(0.5f + 0.5f * re); hi = 0.5f * im / hr; } else { hi = sqrtf(0.5f - 0.5f * re); hr = 0.5f * im / hi; }
        if (hr * p->hr[k] + hi * p->hi[k] < 0) { hr = -hr; hi = -hi; }
        p->hr[k] = hr; p->hi[k] = hi;
    }
    /* neighbours hearing the same partial must not work against each other: the weaker one takes the sign of the stronger */
    for (int k = 0; k < n; k++) {
        int j = k > 0 && (k == n - 1 || p->w[k - 1] * p->m[k - 1] > p->w[k + 1] * p->m[k + 1]) ? k - 1 : k + 1;
        if (fabsf(p->at[k] + p->dev[k] - p->at[j] - p->dev[j]) < OM_POLY_SA / p->hi_[k] && p->w[k] * p->m[k] < OM_POLY_AL * p->w[j] * p->m[j] && p->hr[k] * p->hr[j] + p->hi[k] * p->hi[j] < 0) { p->hr[k] = -p->hr[k]; p->hi[k] = -p->hi[k]; }
        down += p->w[k] * p->wd[k] * p->m[k] * p->hr[k];
    }
    p->down = down; p->up = up;
}
static inline void om_poly(om_poly_t *p, float x, float *down, float *up)
{
    x = om_bq(&p->in2, 0, om_bq(&p->in1, 0, x));
    float d0 = p->down, u0 = p->up;
    if (p->tick-- == 0) { p->tick = OM_POLY_DIV - 1; om_poly_bands(p, x); d0 = p->down; u0 = p->up; }
    *down = om_bq(&p->dn2, 0, om_bq(&p->dn1, 0, d0)); *up = om_bq(&p->up2, 0, om_bq(&p->up1, 0, u0));
}
#endif
