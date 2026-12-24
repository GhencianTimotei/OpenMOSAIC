/* Three-band EQ with sweepable mid. */
#include "om_module.h"
#include "om_dsp.h"
enum { LOW, MID, FREQ, HIGH, LEVEL, N };
static const om_param_t P[N] = {
    { "Low", "dB", -15, 15, 0, OM_P_FLOAT }, { "Mid", "dB", -15, 15, 0, OM_P_FLOAT }, { "Mid freq", "Hz", 200, 5000, 800, OM_P_LOG },
    { "High", "dB", -15, 15, 0, OM_P_FLOAT }, { "Level", "dB", -24, 12, 0, OM_P_FLOAT },
};
typedef struct { float sr, mid, freq; om_smooth_t lv; om_bq_t f[3]; } st_t;
static int  open_(void *p, const om_host_t *h) { st_t *s = p; s->sr = h->sample_rate; s->freq = 800; return 0; }
static void reset(void *p) { st_t *s = p; for (int i = 0; i < 3; i++) om_bq_clear(&s->f[i]); s->lv.v = s->lv.t; }
static void set(void *p, uint32_t i, float v)
{
    st_t *s = p;
    switch (i) {
    case LOW: om_bq_set(&s->f[0], OM_LSHELF, 120, 0.7f, v, s->sr); break;
    case HIGH: om_bq_set(&s->f[2], OM_HSHELF, 6000, 0.7f, v, s->sr); break;
    case LEVEL: s->lv.t = om_db(v); break;
    default: if (i == MID) s->mid = v; else s->freq = v; om_bq_set(&s->f[1], OM_PEAK, s->freq, 0.9f, s->mid, s->sr); break;
    }
}
static void process(void *p, const float *const in[2], float *const out[2], uint32_t n)
{
    st_t *s = p;
    for (uint32_t i = 0; i < n; i++) {
        float g = om_smooth(&s->lv);
        for (int c = 0; c < 2; c++)
            out[c][i] = g * om_bq(&s->f[2], c, om_bq(&s->f[1], c, om_bq(&s->f[0], c, in[c][i])));
    }
}
static const om_module_t om_eq = { OM_MODULE_ABI, "om.eq", "EQ", "Tone", P, N, sizeof(st_t), open_, 0, reset, set, process };
OM_REGISTER(om_eq)
