/* Feed-forward compressor, stereo linked. */
#include "om_module.h"
#include "om_dsp.h"
enum { THRESH, RATIO, ATTACK, RELEASE, MAKEUP, N };
static const om_param_t P[N] = {
    { "Threshold", "dB", -50, 0, -24, OM_P_FLOAT }, { "Ratio", ":1", 1, 20, 4, OM_P_LOG },
    { "Attack", "ms", 0.5f, 100, 8, OM_P_LOG }, { "Release", "ms", 20, 1000, 150, OM_P_LOG },
    { "Makeup", "dB", 0, 24, 6, OM_P_FLOAT },
};
typedef struct { float sr, thr, slope, att, rel, env, gr, red; om_smooth_t mk; } st_t;
static int  open_(void *p, const om_host_t *h) { ((st_t *)p)->sr = h->sample_rate; return 0; }
static void reset(void *p) { st_t *s = p; s->env = 0; s->gr = 1; s->red = 0; s->mk.v = s->mk.t; }
static void set(void *p, uint32_t i, float v)
{
    st_t *s = p;
    switch (i) {
    case THRESH: s->thr = v; break;
    case RATIO: s->slope = 1.0f / v - 1.0f; break;
    case ATTACK: s->att = om_pole(v, s->sr); break;
    case RELEASE: s->rel = om_pole(v, s->sr); break;
    case MAKEUP: s->mk.t = om_db(v); break;
    }
}
static void process(void *p, const float *const in[2], float *const out[2], uint32_t n)
{
    st_t *s = p;
    float g0 = s->gr, g1, over;
    for (uint32_t i = 0; i < n; i++) {
        float a = fabsf(in[0][i]), b = fabsf(in[1][i]);
        if (b > a) a = b;
        om_lp(&s->env, a, a > s->env ? s->att : s->rel);
    }
    /* the gain curve once per block, ramped: no log/pow per sample */
    over = 20.0f * log10f(s->env + 1e-9f) - s->thr;
    s->red = over > 0 ? -over * s->slope : 0;
    g1 = over > 0 ? om_db(over * s->slope) : 1.0f;
    for (uint32_t i = 0; i < n; i++) {
        float g = (g0 + (g1 - g0) * (float)(i + 1) / (float)n) * om_smooth(&s->mk);
        out[0][i] = in[0][i] * g; out[1][i] = in[1][i] * g;
    }
    s->gr = g1;
}
static float reduction(const void *p) { return ((const st_t *)p)->red; }
static const om_module_t om_comp = { OM_MODULE_ABI, "om.comp", "Compressor", "Dynamics", P, N, sizeof(st_t), open_, 0, reset, set, process, .reduction = reduction };
OM_REGISTER(om_comp)
