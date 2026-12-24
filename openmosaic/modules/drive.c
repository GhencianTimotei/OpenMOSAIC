/* Boost / overdrive / distortion / fuzz, 2x oversampled clipping. */
#include "om_module.h"
#include "om_dsp.h"
#include "om_os2.h"
enum { TYPE, GAIN, TONE, LEVEL, N };
static const char *const TYPES[] = { "Boost", "Overdrive", "Distortion", "Fuzz" };
static const om_param_t P[N] = {
    { "Type", "", 0, 3, 1, OM_P_ENUM, TYPES }, { "Gain", "dB", 0, 48, 20, OM_P_FLOAT },
    { "Tone", "Hz", 700, 10000, 3500, OM_P_LOG }, { "Level", "dB", -40, 6, -8, OM_P_FLOAT },
};
typedef struct { int type; float sr; om_smooth_t gain, level; om_bq_t hp, lp, dc; om_os2_t os[2]; } st_t;
static int  open_(void *p, const om_host_t *h) { st_t *s = p; s->sr = h->sample_rate; om_bq_set(&s->dc, OM_HP, 20, 0.7f, 0, s->sr); return 0; }
static void reset(void *p) { st_t *s = p; om_bq_clear(&s->hp); om_bq_clear(&s->lp); om_bq_clear(&s->dc); memset(s->os, 0, sizeof s->os); s->gain.v = s->gain.t; s->level.v = s->level.t; }
static void set(void *p, uint32_t i, float v)
{
    static const float hp[] = { 20, 480, 120, 60 };
    st_t *s = p;
    switch (i) {
    case TYPE: s->type = (int)(v + 0.5f); om_bq_set(&s->hp, OM_HP, hp[s->type & 3], 0.6f, 0, s->sr); break;
    case GAIN: s->gain.t = om_db(v); break;
    case TONE: om_bq_set(&s->lp, OM_LP, v, 0.7f, 0, s->sr); break;
    case LEVEL: s->level.t = om_db(v); break;
    }
}
static inline float clip(int type, float x)
{
    switch (type) {
    case 0: return 1.5f * om_tanh(x * 0.6667f);
    case 1: return om_tanh(x);
    case 2: return om_clamp(x * 1.4f, -1.0f, 1.0f) * 0.9f + 0.1f * om_tanh(x);
    default: x = om_tanh(x * 3.0f + 0.35f); return x > 0 ? x * 0.8f : x;
    }
}
static void process(void *p, const float *const in[2], float *const out[2], uint32_t n)
{
    st_t *s = p;
    for (uint32_t i = 0; i < n; i++) {
        float g = om_smooth(&s->gain), l = om_smooth(&s->level);
        for (int c = 0; c < 2; c++) {
            float x = in[c][i], u[2];
            /* overdrive keeps the clean bass, like the classic circuit */
            float d = om_bq(&s->hp, c, x), clean = s->type == 1 ? x : 0.0f;
            om_os2_up(&s->os[c], d * g, u);
            u[0] = clip(s->type, u[0]); u[1] = clip(s->type, u[1]);
            d = om_bq(&s->dc, c, om_os2_down(&s->os[c], u) + clean);
            out[c][i] = om_bq(&s->lp, c, d) * l;
        }
    }
}
static const om_module_t om_drive = { OM_MODULE_ABI, "om.drive", "Drive", "Drive", P, N, sizeof(st_t), open_, 0, reset, set, process };
OM_REGISTER(om_drive)
