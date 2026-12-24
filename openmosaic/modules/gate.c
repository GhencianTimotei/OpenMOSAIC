/* Noise gate with 6 dB hysteresis and a short hold. */
#include "om_module.h"
#include "om_dsp.h"
enum { THRESH, RELEASE, N };
static const om_param_t P[N] = {
    { "Threshold", "dB", -90, -20, -60, OM_P_FLOAT }, { "Release", "ms", 10, 1000, 120, OM_P_LOG },
};
typedef struct { float sr, open_at, close_at, env, rel_env, gain, att, rel; int hold, hold_n; } st_t;
static int  open_(void *p, const om_host_t *h) { st_t *s = p; s->sr = h->sample_rate; s->att = om_pole(1, s->sr); s->rel_env = om_pole(15, s->sr); s->hold_n = (int)(s->sr * 0.03f); return 0; }
static void reset(void *p) { st_t *s = p; s->env = 0; s->gain = 0; s->hold = 0; }
static void set(void *p, uint32_t i, float v)
{
    st_t *s = p;
    if (i == THRESH) { s->open_at = om_db(v); s->close_at = om_db(v - 6); } else s->rel = om_pole(v, s->sr);
}
static void process(void *p, const float *const in[2], float *const out[2], uint32_t n)
{
    st_t *s = p;
    for (uint32_t i = 0; i < n; i++) {
        float a = fabsf(in[0][i]), b = fabsf(in[1][i]);
        if (b > a) a = b;
        if (a > s->env) s->env = a; else om_lp(&s->env, a, s->rel_env);
        if (s->env > s->open_at) s->hold = s->hold_n; else if (s->env < s->close_at && s->hold) s->hold--;
        float t = s->hold ? 1.0f : 0.0f;
        s->gain += (t > s->gain ? s->att : s->rel) * (t - s->gain) + 1e-20f;
        out[0][i] = in[0][i] * s->gain; out[1][i] = in[1][i] * s->gain;
    }
}
static float reduction(const void *p) { float g = ((const st_t *)p)->gain; return g > 0.001f ? -20.0f * log10f(g) : 60.0f; }
static const om_module_t om_gate = { OM_MODULE_ABI, "om.gate", "Gate", "Dynamics", P, N, sizeof(st_t), open_, 0, reset, set, process, .reduction = reduction };
OM_REGISTER(om_gate)
