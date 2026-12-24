/*
 * Speaker cabinet from an impulse response (om_ir.h), 42 ms, without delay.
 *
 * Partitioned convolution: the response is cut into pieces of one block (48),
 * each transformed once with 96 points. Per block one transform of the input,
 * a multiply-add over all pieces and one transform back. The last 48 of the 96
 * output samples are free of wrap-around because 48 + 48 <= 96.
 * Left and right travel as real and imaginary part of one signal; the response
 * is real, so they do not mix. While both are the same the spectrum is
 * symmetric, and only half of the products are needed.
 * Memory is ordered by frequency, then by piece: the sums stay in registers.
 */
#include <stdio.h>
#include "om_module.h"
#include "om_dsp.h"
#include "om_ir.h"

#define B 48
#define F 96
#define PARTS (OM_IR_LEN / B)
enum { IR, MIX, LOCUT, HICUT, LEVEL, N };
static const om_param_t P[N] = {
    { "IR", "", 1, OM_IR_N, 1, OM_P_INT }, { "Mix", "%", 0, 100, 100, OM_P_FLOAT },
    { "Low cut", "Hz", 20, 300, 20, OM_P_LOG }, { "High cut", "Hz", 1000, 20000, 20000, OM_P_LOG },
    { "Level", "dB", -24, 12, 0, OM_P_FLOAT },
};
typedef struct { float re, im; } cx_t;
typedef struct {
    const om_host_t *h; float sr;
    cx_t (*x)[PARTS], (*c)[PARTS];          /* [frequency][piece]: input spectra, the newest at `at`; response */
    cx_t buf[F];                            /* last 96 samples */
    int at, parts, stereo;                  /* parts in use; blocks until all spectra are symmetric again */
    int want, src, have, made; uint32_t ver;    /* response: wanted, being loaded, loaded (-1 = none), pieces done */
    float wet; om_smooth_t mix, lv; om_bq_t lo, hi; int lo_on, hi_on;
} st_t;

/* ---- 96 points --------------------------------------------------------------- */
static cx_t s_tw[F / 2]; static uint8_t s_rev[F];
static void tables(void)
{
    if (s_rev[1]) return;
    for (int i = 0; i < F / 2; i++) { s_tw[i].re = cosf(2 * OM_PI * (float)i / F); s_tw[i].im = -sinf(2 * OM_PI * (float)i / F); }
    for (int i = 0; i < F; i++) { int r = 0, n = i; for (int b = F / 2; b >= 3; b /= 2) { r += (n & 1) * b; n >>= 1; } s_rev[i] = (uint8_t)(r + n); }
}
/* in: order prepared by the caller through s_rev; steps of 3, 2, 4 and 4 */
static void fft(cx_t *restrict a)
{
    for (int i = 0; i < F; i += 3) {
        cx_t u = a[i], v = a[i + 1], w = a[i + 2];
        float sr = v.re + w.re, si = v.im + w.im, dr = 0.8660254038f * (v.im - w.im), di = 0.8660254038f * (w.re - v.re);
        float mr = u.re - 0.5f * sr, mi = u.im - 0.5f * si;
        a[i].re = u.re + sr; a[i].im = u.im + si; a[i + 1].re = mr + dr; a[i + 1].im = mi + di; a[i + 2].re = mr - dr; a[i + 2].im = mi - di;
    }
    for (int k = 0; k < 3; k++) {
        cx_t w = s_tw[k * (F / 6)];
        for (int i = k; i < F; i += 6) {
            float br = a[i + 3].re * w.re - a[i + 3].im * w.im, bi = a[i + 3].re * w.im + a[i + 3].im * w.re, ar = a[i].re, ai = a[i].im;
            a[i].re = ar + br; a[i].im = ai + bi; a[i + 3].re = ar - br; a[i + 3].im = ai - bi;
        }
    }
    for (int m = 6; m < F; m *= 4) {
        int st = F / (4 * m);
        for (int k = 0; k < m; k++) {
            cx_t w1 = s_tw[k * st], w2 = s_tw[2 * k * st];
            cx_t w3 = { w1.re * w2.re - w1.im * w2.im, w1.re * w2.im + w1.im * w2.re };
            for (int i = k; i < F; i += 4 * m) {
                cx_t *p = a + i, *q = p + m, *r = q + m, *s = r + m;
                float br = q->re * w2.re - q->im * w2.im, bi = q->re * w2.im + q->im * w2.re;
                float cr = r->re * w1.re - r->im * w1.im, ci = r->re * w1.im + r->im * w1.re;
                float dr = s->re * w3.re - s->im * w3.im, di = s->re * w3.im + s->im * w3.re;
                float er = p->re + br, ei = p->im + bi, fr = p->re - br, fi = p->im - bi;
                float gr = cr + dr, gi = ci + di, hr = ci - di, hi = dr - cr;      /* h = -j (c - d) */
                p->re = er + gr; p->im = ei + gi; r->re = er - gr; r->im = ei - gi;
                q->re = fr + hr; q->im = fi + hi; s->re = fr - hr; s->im = fi - hi;
            }
        }
    }
}

/* ---- loading ---------------------------------------------------------------- */
static void piece(st_t *s, int k)
{
    unsigned n = 0; float g = 0;
    const int16_t *d = om_ir_data(s->src, &n, &g);
    cx_t t[F];
    memset(t, 0, sizeof t);
    for (unsigned i = 0; d && i < B; i++) { unsigned j = (unsigned)k * B + i; if (j < n) t[s_rev[i]].re = (float)d[j] * g * (1.0f / F); }
    fft(t);
    for (int i = 0; i <= F / 2; i++) s->c[i][k] = t[i];
}
static void start(st_t *s)
{
    unsigned n = 0; float g;
    s->src = s->want; s->ver = om_ir_version(s->src); s->have = -1; s->made = 0;
    s->parts = om_ir_data(s->src, &n, &g) ? (int)((n + B - 1) / B) : 0;
    if (s->parts > PARTS) s->parts = PARTS;
}
static int load(st_t *s, int k)             /* a few pieces at a time; 1 = done */
{
    while (k-- && s->made < s->parts) piece(s, s->made++);
    if (s->made < s->parts) return 0;
    if (s->ver != om_ir_version(s->src)) { start(s); return 0; }       /* replaced meanwhile */
    s->have = s->src;
    return 1;
}

static void close_(void *p) { st_t *s = p; s->h->free(s->x); s->h->free(s->c); }
static int open_(void *p, const om_host_t *h)
{
    st_t *s = p;
    s->h = h; s->sr = h->sample_rate; s->have = -1; s->want = 0;
    tables();
    s->x = h->alloc(F * sizeof *s->x, OM_MEM_FAST); s->c = h->alloc((F / 2 + 1) * sizeof *s->c, OM_MEM_FAST);
    return s->x && s->c ? 0 : -1;           /* close_ is called then and frees what is there */
}
static void reset(void *p)
{
    st_t *s = p;
    memset(s->x, 0, F * sizeof *s->x); memset(s->buf, 0, sizeof s->buf); s->stereo = 0;
    om_bq_clear(&s->lo); om_bq_clear(&s->hi); s->mix.v = s->mix.t; s->lv.v = s->lv.t;
    if (s->have < 0 && !s->made) { start(s); load(s, PARTS); }          /* new in the chain: not in the audio thread */
    s->wet = s->have >= 0;
}
static void set(void *p, uint32_t i, float v)
{
    st_t *s = p;
    switch (i) {
    case IR: s->want = (int)(v + 0.5f) - 1; break;
    case MIX: s->mix.t = v * 0.01f; break;
    case LOCUT: s->lo_on = v > 20.01f; om_bq_set(&s->lo, OM_HP, v, 0.7071f, 0, s->sr); break;
    case HICUT: s->hi_on = v < 19990; om_bq_set(&s->hi, OM_LP, v, 0.7071f, 0, s->sr); break;
    case LEVEL: s->lv.t = om_db(v); break;
    }
}

/* While both sides are equal only the left is kept; L <-> L + jL */
static void turn(st_t *s, int stereo)
{
    cx_t *x = s->x[0];
    for (int i = 0; i < PARTS * F; i++) {
        float a = x[i].re, b = x[i].im;
        if (stereo) { x[i].re = a - b; x[i].im = a + b; } else { x[i].re = 0.5f * (a + b); x[i].im = 0.5f * (b - a); }
    }
}
/* sums of re*re, im*im, re*im, im*re: enough for a * c and for a * conj(c) */
typedef struct { float rr, ii, ri, ir; } sums_t;
static inline void sum(sums_t *t, const cx_t *restrict a, const cx_t *restrict c, int n)
{
    float rr = t->rr, ii = t->ii, ri = t->ri, ir = t->ir;
    for (; n >= 2; n -= 2, a += 2, c += 2) {
        float ar = a[0].re, ai = a[0].im, cr = c[0].re, ci = c[0].im, br = a[1].re, bi = a[1].im, dr = c[1].re, di = c[1].im;
        rr += ar * cr; ii += ai * ci; ri += ar * ci; ir += ai * cr;
        rr += br * dr; ii += bi * di; ri += br * di; ir += bi * dr;
    }
    if (n > 0) { rr += a->re * c->re; ii += a->im * c->im; ri += a->re * c->im; ir += a->im * c->re; }
    t->rr = rr; t->ii = ii; t->ri = ri; t->ir = ir;
}
static inline sums_t line(const st_t *s, int f, const cx_t *c)
{
    sums_t t = { 0, 0, 0, 0 };
    int n = PARTS - s->at;
    if (n > s->parts) n = s->parts;
    sum(&t, s->x[f] + s->at, c, n); sum(&t, s->x[f], c + n, s->parts - n);
    return t;
}
static void process(void *p, const float *const in[2], float *const out[2], uint32_t n)
{
    st_t *s = p;
    cx_t y[F], t[F];
    int ready = s->have == s->want && s->ver == om_ir_version(s->want), same;
    if (n != B) { memcpy(out[0], in[0], n * sizeof(float)); memcpy(out[1], in[1], n * sizeof(float)); return; }

    /* another response: fade out, load it in small pieces, fade in */
    float w0 = s->wet, w1 = ready ? 1 : 0;
    w1 = om_clamp(w1, w0 - 0.2f, w0 + 0.2f);
    if (!ready && w0 <= 0) { if (s->have >= 0 || !s->made || s->src != s->want) start(s); load(s, 3); }
    s->wet = w1;

    memmove(s->buf, s->buf + B, (F - B) * sizeof *s->buf);
    for (int i = 0; i < B; i++) { s->buf[F - B + i].re = in[0][i] + 1e-20f; s->buf[F - B + i].im = in[1][i] + 1e-20f; }
    same = !memcmp(in[0], in[1], n * sizeof(float));
    if (!same) { if (!s->stereo) turn(s, 1); s->stereo = PARTS + 3; } else if (s->stereo && !--s->stereo) turn(s, 0);

    s->at = s->at ? s->at - 1 : PARTS - 1;
    if (s->stereo) for (int i = 0; i < F; i++) t[s_rev[i]] = s->buf[i];
    else for (int i = 0; i < F; i++) { t[s_rev[i]].re = s->buf[i].re; t[s_rev[i]].im = 0; }
    fft(t);
    for (int i = 0; i < F; i++) s->x[i][s->at] = t[i];
    if (w0 > 0 || w1 > 0) {
        for (int i = 0; i <= F / 2; i++) {
            sums_t a = line(s, i, s->c[i]);
            y[i].re = a.rr - a.ii; y[i].im = a.ri + a.ir;
            if (!i || i == F / 2) continue;
            if (s->stereo) { a = line(s, F - i, s->c[i]); y[F - i].re = a.rr + a.ii; y[F - i].im = a.ir - a.ri; }
            else { y[F - i].re = y[i].re; y[F - i].im = -y[i].im; }
        }
        /* back: the forward transform of the conjugate, conjugated */
        for (int i = 0; i < F; i++) { t[s_rev[i]].re = y[i].re; t[s_rev[i]].im = -y[i].im; }
        fft(t); memcpy(y, t, sizeof y);
    } else memset(y, 0, sizeof y);
    for (int i = 0; i < B; i++) {
        float l = y[F - B + i].re, r = s->stereo ? -y[F - B + i].im : l, m = om_smooth(&s->mix), g = om_smooth(&s->lv);
        float w = w0 + (w1 - w0) * (float)(i + 1) / B;
        if (s->have >= 0 && !s->parts) { l = in[0][i]; r = in[1][i]; }                      /* empty place: as it came */
        if (s->lo_on) { l = om_bq(&s->lo, 0, l); r = om_bq(&s->lo, 1, r); }
        if (s->hi_on) { l = om_bq(&s->hi, 0, l); r = om_bq(&s->hi, 1, r); }
        out[0][i] = g * ((1 - m) * in[0][i] + m * w * l);
        out[1][i] = g * ((1 - m) * in[1][i] + m * w * r);
    }
}
static void format(void *p, uint32_t i, float v, char *t, size_t size)
{
    (void)p;
    if (i == IR) {
        const char *n = om_ir_name((int)(v + 0.5f) - 1);
        if (n) snprintf(t, size, "%s", n); else snprintf(t, size, "Empty %d", (int)(v + 0.5f) - OM_IR_BUILTIN);
    }
    if ((i == LOCUT && v <= 20.01f) || (i == HICUT && v >= 19990)) snprintf(t, size, "Off");
}
static const om_module_t om_cab_ir = { OM_MODULE_ABI, "om.ir", "Cab IR", "Amp", P, N, sizeof(st_t), open_, close_, reset, set, process, 0, format };
OM_REGISTER(om_cab_ir)
