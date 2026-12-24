/*
 * Neural Amp Modeler captures (om_nam.h), "A2 Lite", without delay.
 *
 * 23 layers. Each filters its input, three signals side by side, with 6 or 15
 * taps far apart, adds the pedal's input, bends the result (LeakyReLU), and adds
 * it to a common sum and, mixed, to its input; that goes to the next layer. A
 * 16 tap filter turns the sum into sound.
 * All in integers, because this processor multiplies two pairs of 16 bit numbers
 * per clock, but needs three clocks for one float. The filters take 16 bit, all
 * else has 32. Whole blocks of 48 per layer, two taps at a time: their weights
 * stay in registers.
 */
#include <stdio.h>
#include "om_module.h"
#include "om_dsp.h"
#include "om_nam.h"

#define B 48
#define L OM_NAM_LAYERS
enum { MODEL, INPUT, BLEND, LEVEL, N };
static const om_param_t P[N] = {
    { "Capture", "", 1, OM_NAM_USER, 1, OM_P_INT }, { "Input", "dB", -24, 24, 0, OM_P_FLOAT },
    { "Blend", "%", 0, 100, 100, OM_P_FLOAT }, { "Level", "dB", -24, 12, 0, OM_P_FLOAT },
};
typedef struct {
    uint32_t *h; int len, at, taps, step;   /* past input, two words per sample: (0, 1) (2, -); the first B again at the end */
    uint32_t w[8 * 9];                      /* two taps a, b: (a0, a1) (b0, b1) (a2, b2) for each output */
    uint32_t rest[2];                       /* past input in silence, which is not zero */
    int32_t bias[3]; uint32_t mix[6];       /* mix: weights in pairs, see nam_rest() */
    int32_t add[3]; int to_h[3];            /* - middle and rounding, then the shift */
    int to_skip, to_x;                      /* shifts */
} layer_t;
typedef struct {
    const om_host_t *host; uint32_t *mem;
    int32_t *work;                          /* 10 blocks for layer(): not every thread that loads has room on its stack */
    layer_t l[L];
    int32_t hh[(B + 15) * 3]; uint32_t hw[24];
    float first[3], scale, gain;
    int32_t offset[3];                      /* while loading: biases so far; the residual goes without them */
    int32_t x[3], sum[3];                   /* in silence: the residual while loading, and what reaches the head */
    int want, src, have, made; uint32_t ver;    /* as in cab_ir.c: wanted, being loaded, loaded (-1 = none), layers done */
    float wet, dcx, dcy; om_smooth_t in, mix, lv;
} st_t;

/* ---- the processor's own instructions (P extension) ------------------------- */
#ifdef OM_HOST_TEST
static inline int32_t mac2(int32_t a, uint32_t x, uint32_t y) { return (int32_t)((int64_t)a + (int16_t)x * (int16_t)y + (int16_t)(x >> 16) * (int16_t)(y >> 16)); }
static inline int32_t macw(int32_t a, int32_t x, int32_t w) { int64_t r = a + (((int64_t)x * (int16_t)w) >> 16); return r > INT32_MAX ? INT32_MAX : r < INT32_MIN ? INT32_MIN : (int32_t)r; }
static inline int32_t macwt(int32_t a, int32_t x, uint32_t w) { return macw(a, x, (int32_t)w >> 16); }
static inline uint32_t low2(uint32_t hi, uint32_t lo) { return hi << 16 | (lo & 0xffff); }
static inline int32_t mulh(int32_t a, int32_t b) { return (int32_t)(((int64_t)a * b) >> 32); }
static inline int32_t near(float v) { return (int32_t)lrintf(v); }
#define PREFETCH(on) (void)0
#else
#define ASM static inline __attribute__((always_inline))
ASM int32_t mac2(int32_t a, uint32_t x, uint32_t y) { __asm__(".insn r 0x77, 1, 0x24, %0, %1, %2" : "+r"(a) : "r"(x), "r"(y)); return a; }    /* kmada */
ASM int32_t macw(int32_t a, int32_t x, int32_t w) { __asm__(".insn r 0x77, 1, 0x23, %0, %1, %2" : "+r"(a) : "r"(x), "r"(w)); return a; }      /* kmmawb */
ASM int32_t macwt(int32_t a, int32_t x, uint32_t w) { __asm__(".insn r 0x77, 1, 0x33, %0, %1, %2" : "+r"(a) : "r"(x), "r"(w)); return a; }    /* kmmawt: the upper half of w */
ASM uint32_t low2(uint32_t hi, uint32_t lo) { uint32_t r; __asm__(".insn r 0x77, 1, 0x07, %0, %1, %2" : "=r"(r) : "r"(hi), "r"(lo)); return r; }  /* pkbb16 */
ASM int32_t mulh(int32_t a, int32_t b) { int32_t r; __asm__("mulh %0, %1, %2" : "=r"(r) : "r"(a), "r"(b)); return r; }
ASM int32_t near(float v) { int32_t r; __asm__("fcvt.w.s %0, %1, rne" : "=r"(r) : "f"(v)); return r; }
/* Reading ahead by itself (mhint, 0x7c5) helps a lot here. Only during this module: the rest of the system never had it. */
#define PREFETCH(on) do { if (on) __asm__ volatile("csrs 0x7c5, %0" :: "r"(1u << 2 | 1u << 13)); else __asm__ volatile("csrc 0x7c5, %0" :: "r"(1u << 2 | 1u << 13)); } while (0)
#endif
static inline int32_t sat(int32_t v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : v; }

/* ---- the network ------------------------------------------------------------- */
__attribute__((noinline)) static void nam_two(int32_t *restrict o, const uint32_t *restrict x, const uint32_t *restrict y, const uint32_t *restrict w)
{
    const uint32_t a0 = w[0], b0 = w[1], c0 = w[2], a1 = w[3], b1 = w[4], c1 = w[5], a2 = w[6], b2 = w[7], c2 = w[8];
    const int32_t *e = o + 3 * B;
    for (; o != e; o += 3, x += 2, y += 2) {
        uint32_t u = x[0], v = y[0], t = low2(y[1], x[1]); int32_t p = o[0], q = o[1], r = o[2];
        p = mac2(p, u, a0); q = mac2(q, u, a1); r = mac2(r, u, a2);
        p = mac2(p, v, b0); q = mac2(q, v, b1); r = mac2(r, v, b2);
        p = mac2(p, t, c0); q = mac2(q, t, c1); r = mac2(r, t, c2);
        o[0] = p; o[1] = q; o[2] = r;
    }
}
__attribute__((noinline)) static void nam_rest(const layer_t *l, const int32_t *restrict z, const int32_t *restrict in, int32_t *restrict x, int32_t *restrict sk)
{
    const uint32_t *m = l->mix; const uint32_t g01 = m[0], g2a = m[1], ma = m[2], mb = m[3], mc = m[4], md = m[5]; const int ts = l->to_skip, tx = l->to_x;
    for (const int32_t *e = in + B; in != e; in++, z += 3, x += 3, sk += 3) {
        int32_t v = in[0], a = macw(z[0], v, (int32_t)g01), b = macwt(z[1], v, g01), c = macw(z[2], v, (int32_t)g2a);
        if (a < 0) a = mulh(a, 42949673);                               /* x 0.01 */
        if (b < 0) b = mulh(b, 42949673);
        if (c < 0) c = mulh(c, 42949673);
        sk[0] += a >> ts; sk[1] += b >> ts; sk[2] += c >> ts;
        int32_t p = macwt(0, a, g2a), q = macw(0, a, (int32_t)ma), r = macwt(0, a, ma);
        p = macw(p, b, (int32_t)mb); q = macwt(q, b, mb); r = macw(r, b, (int32_t)mc);
        p = macwt(p, c, mc); q = macw(q, c, (int32_t)md); r = macwt(r, c, md);
        x[0] += p >> tx; x[1] += q >> tx; x[2] += r >> tx;
    }
}
static const uint32_t *past(const layer_t *l, int back) { int p = l->at - back; return l->h + 2 * (p < 0 ? p + l->len : p); }
static void filter(const layer_t *l, int32_t *z)
{
    const int k = l->taps, d = l->step;
    for (int n = 0; n < B * 3; n += 3) { z[n] = l->bias[0]; z[n + 1] = l->bias[1]; z[n + 2] = l->bias[2]; }
    /* 15 taps: the last pair is the newest tap and one without weight */
    for (int t = 0; t < k; t += 2) nam_two(z, past(l, (k - 1 - t) * d), past(l, t + 1 < k ? (k - 2 - t) * d : 0), l->w + 9 * (t / 2));
}
static float head(const st_t *s, const int32_t *h)
{
    int32_t a = 0, b = 0;
    for (const uint32_t *w = s->hw, *e = w + 24; w != e; h += 6, w += 3) {
        uint32_t u = w[0], v = w[1], q = w[2];
        a = macw(a, h[0], (int32_t)u); b = macwt(b, h[1], u); a = macw(a, h[2], (int32_t)v); b = macwt(b, h[3], v); a = macw(a, h[4], (int32_t)q); b = macwt(b, h[5], q);
    }
    return (float)(a + b) * s->scale;       /* the constant part is taken out anyway */
}
static void run(st_t *s, const float *in, float *out)       /* in: at most +-2 */
{
    int32_t x[B * 3], z[B * 3], v[B], *sk = s->hh + 45;
    for (int n = 0; n < B; n++) {
        float a = in[n];
        v[n] = near(a * 536870912.0f); x[3 * n] = near(a * s->first[0]); x[3 * n + 1] = near(a * s->first[1]); x[3 * n + 2] = near(a * s->first[2]);
    }
    memmove(s->hh, s->hh + B * 3, 45 * sizeof *sk); memset(sk, 0, B * 3 * sizeof *sk);
    for (int i = 0; i < L; i++) {
        layer_t *l = &s->l[i]; const int32_t e0 = l->add[0], e1 = l->add[1], e2 = l->add[2]; const int s0 = l->to_h[0], s1 = l->to_h[1], s2 = l->to_h[2];
        uint32_t *h = l->h + 2 * l->at;
        for (int n = 0; n < B; n++) {
            int32_t a = sat((x[3 * n] + e0) >> s0), b = sat((x[3 * n + 1] + e1) >> s1);
            h[2 * n] = low2((uint32_t)b, (uint32_t)a); h[2 * n + 1] = (uint32_t)sat((x[3 * n + 2] + e2) >> s2);
        }
        if (!l->at) memcpy(l->h + 2 * l->len, h, B * 8);
        filter(l, z);
        nam_rest(l, z, v, x, sk);
        if ((l->at += B) >= l->len) l->at = 0;
    }
    for (int n = 0; n < B; n++) out[n] = head(s, s->hh + 3 * n);
}

/* ---- loading, one layer at a time -------------------------------------------- */
static int32_t to(int16_t v, int from, int q) { return near(ldexpf(v, q - from)); }
static void silence(layer_t *l) { const uint32_t a = l->rest[0], b = l->rest[1]; uint32_t *h = l->h, *e = h + 2 * (l->len + B); for (; h != e; h += 2) { h[0] = a; h[1] = b; } l->at = 0; }
static void layer(st_t *s, const om_nam_t *m, int i)
{
    const int16_t *d = m->w; layer_t *l = &s->l[i];
    for (int j = 0; j < i; j++) d += 9 * om_nam_taps(j) + 18;
    const int k = l->taps, q = m->conv[i];
#define W(c, e, t) ((t) < k ? (uint16_t)d[(3 * (c) + (e)) * k + (t)] : 0u)
    for (int t = 0; t < k; t += 2) for (int c = 0; c < 3; c++) {
        uint32_t *w = l->w + 9 * (t / 2) + 3 * c;
        w[0] = W(c, 1, t) << 16 | W(c, 0, t); w[1] = W(c, 1, t + 1) << 16 | W(c, 0, t + 1); w[2] = W(c, 2, t + 1) << 16 | W(c, 2, t);
    }
    d += 9 * k;
    for (int c = 0; c < 3; c++) l->bias[c] = to(d[c], m->bias[i], q);
    const int16_t *g = d + 3, *o = d + 6;
#define TWO(hi, lo) low2((uint32_t)(hi), (uint32_t)(lo))
    l->mix[0] = TWO(g[1], g[0]); l->mix[1] = TWO(o[0], g[2]); l->mix[2] = TWO(o[6], o[3]); l->mix[3] = TWO(o[4], o[1]); l->mix[4] = TWO(o[2], o[7]); l->mix[5] = TWO(o[8], o[5]);
    for (int c = 0; c < 3; c++) { l->to_h[c] = m->x - m->hist[i][c]; l->add[c] = (1 << (l->to_h[c] - 1)) - near(ldexpf(m->mid[i][c], m->x - m->midq)) + s->offset[c]; s->offset[c] += to(d[15 + c], m->outb[i], m->x); }
    l->to_skip = q - m->skip; l->to_x = q + m->out[i] - 16 - m->x;
    /* the same steps as in run(), for silence */
    int32_t *x = s->work, *z = x + B * 3, *sk = z + B * 3, *v = sk + B * 3; memset(sk, 0, B * 4 * sizeof *sk);
    int32_t a[3]; for (int c = 0; c < 3; c++) a[c] = sat((s->x[c] + l->add[c]) >> l->to_h[c]);
    l->rest[0] = low2((uint32_t)a[1], (uint32_t)a[0]); l->rest[1] = (uint32_t)a[2];
    silence(l); filter(l, z);
    for (int n = 0; n < B * 3; n++) x[n] = s->x[n % 3];
    nam_rest(l, z, v, x, sk);
    for (int c = 0; c < 3; c++) { s->x[c] = x[c]; s->sum[c] += sk[c]; }
}
static void settle(st_t *s)                 /* as after a long silence */
{
    for (int i = 0; i < L; i++) silence(&s->l[i]);
    for (int i = 0; i < (B + 15) * 3; i++) s->hh[i] = s->sum[i % 3];
    s->dcx = head(s, s->hh); s->dcy = 0;
}
static void start(st_t *s) { s->src = s->want; s->ver = om_nam_version(s->src); s->have = -1; s->made = 0; memset(s->offset, 0, sizeof s->offset); memset(s->x, 0, sizeof s->x); memset(s->sum, 0, sizeof s->sum); }
static int load(st_t *s)                    /* 1 = done */
{
    const om_nam_t *m = om_nam_get(s->src);
    if (m && s->made < L) { layer(s, m, s->made++); return 0; }
    if (m) {
        const int16_t *d = m->w + OM_NAM_CONV + L * 18;
        for (int i = 0; i < 48; i += 2) s->hw[i / 2] = TWO(d[16 * ((i + 1) % 3) + (i + 1) / 3], d[16 * (i % 3) + i / 3]);
        for (int c = 0; c < 3; c++) s->first[c] = ldexpf(m->first[c], m->x);
        s->scale = ldexpf(m->scale, 16 - m->skip - m->head); s->gain = m->gain;
        for (int i = 0; i < (B + 15) * 3; i++) s->hh[i] = s->sum[i % 3];
        s->dcx = head(s, s->hh); s->dcy = 0;
    }
    if (s->ver != om_nam_version(s->src)) { start(s); return 0; }       /* replaced meanwhile */
    s->made = m ? L : 0; s->have = s->src;
    return 1;
}
static void close_(void *p) { st_t *s = p; s->host->free(s->mem); }
static int open_(void *p, const om_host_t *h)
{
    st_t *s = p; size_t n = 0;
    s->host = h; s->have = -1;
    for (int i = 0; i < L; i++) { layer_t *l = &s->l[i]; l->taps = om_nam_taps(i); l->step = om_nam_step(i); l->len = ((l->taps - 1) * l->step + B - 1) / B * B + B; n += (size_t)(l->len + B) * 8; }
    uint32_t *m = s->mem = h->alloc(n + B * 10 * 4, OM_MEM_FAST);
    if (!m) return -1;
    for (int i = 0; i < L; i++) { s->l[i].h = m; m += (s->l[i].len + B) * 2; }
    s->work = (int32_t *)m;
    return 0;
}
static void reset(void *p)
{
    st_t *s = p;
    s->in.v = s->in.t; s->mix.v = s->mix.t; s->lv.v = s->lv.t;
    if (s->have < 0 && !s->made) {          /* new in the chain: not in the audio thread */
        start(s); while (!load(s)) ;
        s->wet = 1;
    } else if (s->have >= 0 && s->made) settle(s);
}
static void set(void *p, uint32_t i, float v)
{
    st_t *s = p;
    switch (i) {
    case MODEL: s->want = (int)(v + 0.5f) - 1; break;
    case INPUT: s->in.t = om_db(v); break;
    case BLEND: s->mix.t = v * 0.01f; break;
    case LEVEL: s->lv.t = om_db(v); break;
    }
}
static void process(void *p, const float *const in[2], float *const out[2], uint32_t n)
{
    st_t *s = p; float x[B], y[B];
    if (n != B) { memcpy(out[0], in[0], n * sizeof(float)); memcpy(out[1], in[1], n * sizeof(float)); return; }
    /* another capture: fade out, load it, fade in */
    int ready = s->have == s->want && s->ver == om_nam_version(s->want), on = s->have >= 0 && s->made;
    float w0 = s->wet, w1 = om_clamp(ready ? 1 : 0, w0 - 0.2f, w0 + 0.2f);
    if (!ready && w0 <= 0) { if (s->have >= 0 || s->src != s->want) start(s); load(s); on = 0; }
    s->wet = w1;
    for (int i = 0; i < B; i++) x[i] = om_clamp(0.5f * (in[0][i] + in[1][i]) * om_smooth(&s->in), -1.99f, 1.99f);
    if (on) {
        PREFETCH(1); run(s, x, y); PREFETCH(0);
        for (int i = 0; i < B; i++) { s->dcy = y[i] - s->dcx + 0.999f * s->dcy; s->dcx = y[i]; y[i] = s->dcy * s->gain; }      /* without any constant part */
    }
    for (int i = 0; i < B; i++) {
        float m = om_smooth(&s->mix), g = om_smooth(&s->lv), w = w0 + (w1 - w0) * (float)(i + 1) / B;
        float l = on ? y[i] : in[0][i], r = on ? y[i] : in[1][i];                   /* empty place: as it came */
        if (s->have < 0) l = r = 0;
        out[0][i] = g * ((1 - m) * in[0][i] + m * w * l);
        out[1][i] = g * ((1 - m) * in[1][i] + m * w * r);
    }
}
static void format(void *p, uint32_t i, float v, char *t, size_t size)
{
    (void)p;
    if (i != MODEL) return;
    const char *n = om_nam_name((int)(v + 0.5f) - 1);
    if (n) snprintf(t, size, "%s", n); else snprintf(t, size, "Empty %d", (int)(v + 0.5f));
}
static const om_module_t om_nam = { OM_MODULE_ABI, "om.nam", "NAM", "Amp", P, N, sizeof(st_t), open_, close_, reset, set, process, 0, format };
OM_REGISTER(om_nam)
