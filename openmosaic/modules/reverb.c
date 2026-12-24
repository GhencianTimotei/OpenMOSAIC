/* Reverb: 8-line feedback delay network with input diffusion and predelay. */
#include "om_module.h"
#include "om_dsp.h"
enum { DECAY, DAMP, PRE, MIX, N };
static const om_param_t P[N] = {
    { "Decay", "s", 0.2f, 12, 1.8f, OM_P_LOG }, { "Damping", "Hz", 800, 14000, 5000, OM_P_LOG },
    { "Pre-delay", "ms", 0, 150, 12 }, { "Mix", "%", 0, 100, 22 },
};
#define L 4096
#define PL 8192
static const uint16_t LEN[8] = { 1433, 1601, 1867, 2053, 2251, 2399, 2687, 2903 }, AP[4] = { 142, 379, 107, 277 };
typedef struct { const om_host_t *h; float *mem, *pre, *ap, z[8], g[8], k, rt, pd; uint32_t w; om_smooth_t mix; } st_t;
static int open_(void *p, const om_host_t *h)
{
    st_t *s = p; s->h = h;
    s->mem = h->alloc(8 * L * sizeof(float), OM_MEM_FAST); s->pre = h->alloc(PL * sizeof(float), OM_MEM_FAST); s->ap = h->alloc(4 * 512 * sizeof(float), OM_MEM_FAST);
    return s->mem && s->pre && s->ap ? 0 : -1;
}
static void close_(void *p) { st_t *s = p; s->h->free(s->mem); s->h->free(s->pre); s->h->free(s->ap); }
static void reset(void *p)
{
    st_t *s = p;
    memset(s->mem, 0, 8 * L * sizeof(float)); memset(s->pre, 0, PL * sizeof(float)); memset(s->ap, 0, 4 * 512 * sizeof(float));
    memset(s->z, 0, sizeof s->z); s->mix.v = s->mix.t;
}
static void set(void *p, uint32_t i, float v)
{
    st_t *s = p;
    switch (i) {
    case DECAY: for (int k = 0; k < 8; k++) s->g[k] = powf(10.0f, -3.0f * LEN[k] / (v * s->h->sample_rate)) * 0.35355f; break;
    case DAMP: s->k = 1 - expf(-2 * OM_PI * v / s->h->sample_rate); break;
    case PRE: s->pd = v * 0.001f * s->h->sample_rate; break;
    case MIX: s->mix.t = v * 0.01f; break;
    }
}
static void process(void *p, const float *const in[2], float *const out[2], uint32_t n)
{
    st_t *s = p;
    uint32_t pd = (uint32_t)s->pd;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t w = s->w++;
        s->pre[w & (PL - 1)] = 0.5f * (in[0][i] + in[1][i]);
        float x = s->pre[(w - pd) & (PL - 1)], v[8];
        for (int a = 0; a < 4; a++) {
            float *b = s->ap + a * 512, d = b[(w - AP[a]) & 511], y = d - 0.6f * x;
            b[w & 511] = x + 0.6f * y; x = y;
        }
        for (int k = 0; k < 8; k++) v[k] = om_lp(&s->z[k], s->mem[k * L + ((w - LEN[k]) & (L - 1))], s->k) * s->g[k];
        float m = om_smooth(&s->mix);
        out[0][i] = in[0][i] + m * (1.7f * (v[0] - v[2] + v[4] - v[6]) - 0);
        out[1][i] = in[1][i] + m * (1.7f * (v[1] - v[3] + v[5] - v[7]) - 0);
        /* 8x8 Hadamard mix; the 1/sqrt(8) is in g[] */
        for (int st = 4; st; st >>= 1)
            for (int a = 0; a < 8; a += 2 * st)
                for (int k = a; k < a + st; k++) { float q = v[k], r = v[k + st]; v[k] = q + r; v[k + st] = q - r; }
        for (int k = 0; k < 8; k++) s->mem[k * L + (w & (L - 1))] = v[k] + (k & 1 ? -x : x);
    }
}
static const om_module_t om_reverb = { OM_MODULE_ABI, "om.reverb", "Reverb", "Time", P, N, sizeof(st_t), open_, close_, reset, set, process };
OM_REGISTER(om_reverb)
