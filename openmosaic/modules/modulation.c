/* Chorus, flanger, phaser, tremolo. Four modules sharing one source file. */
#include "om_module.h"
#include "om_dsp.h"
enum { RATE, DEPTH, FB, MIX, N };
typedef struct { float sr, depth, fb, last[2], ap[2][6]; om_smooth_t mix, dep; om_lfo_t lfo; om_line_t l[2]; const om_host_t *h; } st_t;
#define LEN 2048
static int open_line(void *p, const om_host_t *h)
{
    st_t *s = p; s->sr = h->sample_rate; s->h = h;
    for (int c = 0; c < 2; c++) { s->l[c].mask = LEN - 1; if (!(s->l[c].d = h->alloc(LEN * sizeof(float), OM_MEM_FAST))) return -1; }
    return 0;
}
static int  open_(void *p, const om_host_t *h) { st_t *s = p; s->sr = h->sample_rate; s->h = h; return 0; }
static void close_(void *p) { st_t *s = p; s->h->free(s->l[0].d); s->h->free(s->l[1].d); }
static void reset(void *p)
{
    st_t *s = p;
    for (int c = 0; c < 2; c++) { if (s->l[c].d) memset(s->l[c].d, 0, LEN * sizeof(float)); s->last[c] = 0; memset(s->ap[c], 0, sizeof s->ap[c]); }
    s->mix.v = s->mix.t; s->dep.v = s->dep.t;
}
static void set(void *p, uint32_t i, float v)
{
    st_t *s = p;
    switch (i) {
    case RATE: om_lfo_rate(&s->lfo, v, s->sr); break;
    case DEPTH: s->dep.t = v * 0.01f; break;
    case FB: s->fb = v * 0.01f; break;
    case MIX: s->mix.t = v * 0.01f; break;
    }
}
static void delay_mod(st_t *s, const float *const in[2], float *const out[2], uint32_t n, float base, float range)
{
    base *= s->sr * 0.001f; range *= s->sr * 0.001f;
    for (uint32_t i = 0; i < n; i++) {
        om_lfo_tick(&s->lfo);
        float m = om_smooth(&s->mix), d = om_smooth(&s->dep) * range, ph[2] = { s->lfo.s, s->lfo.c };  /* 90 degrees = wide */
        for (int c = 0; c < 2; c++) {
            om_line_put(&s->l[c], in[c][i] + s->fb * s->last[c]);
            float w = om_line_get(&s->l[c], base + d * (1.0f + ph[c]) + 1.0f);
            s->last[c] = w;
            out[c][i] = in[c][i] + m * (w - in[c][i]);
        }
    }
}
static void chorus(void *p, const float *const in[2], float *const out[2], uint32_t n) { delay_mod(p, in, out, n, 8.0f, 4.0f); }
static void flanger(void *p, const float *const in[2], float *const out[2], uint32_t n) { delay_mod(p, in, out, n, 0.4f, 2.5f); }
static void phaser(void *p, const float *const in[2], float *const out[2], uint32_t n)
{
    st_t *s = p;
    float k[2] = { 0, 0 };
    for (uint32_t i = 0; i < n; i++) {
        om_lfo_tick(&s->lfo);
        float m = om_smooth(&s->mix), d = om_smooth(&s->dep), ph[2] = { s->lfo.s, s->lfo.c };
        for (int c = 0; c < 2; c++) {
            if (!(i & 15)) {            /* 200 Hz .. 3 kHz sweep */
                float t = tanf(OM_PI * 780.0f * powf(3.9f, d * ph[c]) / s->sr);
                k[c] = (t - 1) / (t + 1);
            }
            float x = in[c][i] + s->fb * s->last[c];
            for (int a = 0; a < 6; a++) { float y = k[c] * x + s->ap[c][a]; s->ap[c][a] = x - k[c] * y + 1e-20f; x = y; }
            s->last[c] = x;
            out[c][i] = in[c][i] + m * (x - in[c][i]);
        }
    }
}
static void tremolo(void *p, const float *const in[2], float *const out[2], uint32_t n)
{
    st_t *s = p;
    for (uint32_t i = 0; i < n; i++) {
        om_lfo_tick(&s->lfo);
        float d = om_smooth(&s->dep), w = s->fb, a = s->lfo.s, b = a + w * (-2.0f * a);     /* width: opposite sides */
        out[0][i] = in[0][i] * (1 - d * 0.5f * (1 + a)); out[1][i] = in[1][i] * (1 - d * 0.5f * (1 + b));
    }
}
static const om_param_t PC[N] = { { "Rate", "Hz", 0.05f, 8, 0.8f, OM_P_LOG }, { "Depth", "%", 0, 100, 50 }, { "Feedback", "%", 0, 60, 0 }, { "Mix", "%", 0, 100, 50 } };
static const om_param_t PF[N] = { { "Rate", "Hz", 0.05f, 8, 0.25f, OM_P_LOG }, { "Depth", "%", 0, 100, 70 }, { "Feedback", "%", -90, 90, 60 }, { "Mix", "%", 0, 100, 50 } };
static const om_param_t PP[N] = { { "Rate", "Hz", 0.05f, 8, 0.5f, OM_P_LOG }, { "Depth", "%", 0, 100, 80 }, { "Feedback", "%", 0, 85, 30 }, { "Mix", "%", 0, 100, 50 } };
static const om_param_t PT[3] = { { "Rate", "Hz", 0.5f, 15, 5, OM_P_LOG }, { "Depth", "%", 0, 100, 60 }, { "Width", "%", 0, 100, 0 } };
static const om_module_t om_chorus  = { OM_MODULE_ABI, "om.chorus", "Chorus", "Modulation", PC, N, sizeof(st_t), open_line, close_, reset, set, chorus };
static const om_module_t om_flanger = { OM_MODULE_ABI, "om.flanger", "Flanger", "Modulation", PF, N, sizeof(st_t), open_line, close_, reset, set, flanger };
static const om_module_t om_phaser  = { OM_MODULE_ABI, "om.phaser", "Phaser", "Modulation", PP, N, sizeof(st_t), open_, 0, reset, set, phaser };
static const om_module_t om_tremolo = { OM_MODULE_ABI, "om.tremolo", "Tremolo", "Modulation", PT, 3, sizeof(st_t), open_, 0, reset, set, tremolo };
OM_REGISTER(om_chorus)
OM_REGISTER(om_flanger)
OM_REGISTER(om_phaser)
OM_REGISTER(om_tremolo)
