/* Guitar amp: two tube-style stages, tone stack, power stage. Algorithmic,
 * not a model of the stock amps. Mono in (left+right), like a real amp. */
#include "om_module.h"
#include "om_dsp.h"
#include "om_os2.h"
enum { MODEL, GAIN, BASS, MID, TREBLE, LEVEL, N };
static const char *const MODELS[] = { "Clean", "Crunch", "Lead" };
static const om_param_t P[N] = {
    { "Model", "", 0, 2, 0, OM_P_ENUM, MODELS }, { "Gain", "", 0, 10, 4, OM_P_FLOAT },
    { "Bass", "dB", -12, 12, 0, OM_P_FLOAT }, { "Mid", "dB", -12, 12, 0, OM_P_FLOAT },
    { "Treble", "dB", -12, 12, 0, OM_P_FLOAT }, { "Level", "dB", -40, 12, -6, OM_P_FLOAT },
};
typedef struct {
    int model; float sr, knob, z1, k1, z2, k2;
    om_smooth_t g1, level; float g2, bias;
    om_bq_t in, mid1, bass, mid, treb; om_os2_t os;
} st_t;
static int  open_(void *p, const om_host_t *h)
{
    st_t *s = p; s->sr = h->sample_rate;
    s->k1 = 1 - expf(-2 * OM_PI * 25 / s->sr); s->k2 = 1 - expf(-2 * OM_PI * 30 / s->sr);
    return 0;
}
static void reset(void *p)
{
    st_t *s = p;
    om_bq_clear(&s->in); om_bq_clear(&s->mid1); om_bq_clear(&s->bass); om_bq_clear(&s->mid); om_bq_clear(&s->treb);
    memset(&s->os, 0, sizeof s->os); s->z1 = s->z2 = 0; s->g1.v = s->g1.t; s->level.v = s->level.t;
}
static void set(void *p, uint32_t i, float v)
{
    static const float base[] = { -6, 10, 22 }, second[] = { 1.0f, 2.2f, 5.0f }, cut[] = { 60, 110, 180 };
    st_t *s = p;
    switch (i) {
    case MODEL:
        s->model = (int)(v + 0.5f); s->g2 = second[s->model]; s->bias = s->model ? 0.18f : 0.08f;
        om_bq_set(&s->in, OM_HP, cut[s->model], 0.7f, 0, s->sr);
        om_bq_set(&s->mid1, OM_PEAK, s->model == 2 ? 900 : 650, 0.6f, s->model * 3.0f, s->sr);
        s->g1.t = om_db(base[s->model] + s->knob * 3.0f); break;
    case GAIN: s->knob = v; s->g1.t = om_db(base[s->model] + v * 3.0f); break;
    case BASS: om_bq_set(&s->bass, OM_LSHELF, 130, 0.7f, v, s->sr); break;
    case MID: om_bq_set(&s->mid, OM_PEAK, 700, 0.6f, v, s->sr); break;
    case TREBLE: om_bq_set(&s->treb, OM_HSHELF, 2800, 0.7f, v, s->sr); break;
    case LEVEL: s->level.t = om_db(v); break;
    }
}
static void process(void *p, const float *const in[2], float *const out[2], uint32_t n)
{
    st_t *s = p;
    float b = om_tanh(s->bias), trim = s->model == 0 ? 1.0f : 0.6f;
    for (uint32_t i = 0; i < n; i++) {
        float x = om_bq(&s->mid1, 0, om_bq(&s->in, 0, 0.5f * (in[0][i] + in[1][i]))) * om_smooth(&s->g1), u[2];
        om_os2_up(&s->os, x, u);
        for (int k = 0; k < 2; k++) {
            float y = om_tanh(u[k] + s->bias) - b;          /* asymmetric first stage */
            y -= om_lp(&s->z1, y, s->k1 * 0.5f);
            u[k] = om_tanh(y * s->g2);
        }
        x = om_os2_down(&s->os, u);
        x = om_bq(&s->treb, 0, om_bq(&s->mid, 0, om_bq(&s->bass, 0, x)));
        x -= om_lp(&s->z2, x, s->k2);
        out[0][i] = out[1][i] = 1.2f * om_tanh(x * trim) * om_smooth(&s->level);
    }
}
static const om_module_t om_amp = { OM_MODULE_ABI, "om.amp", "Amp", "Amp", P, N, sizeof(st_t), open_, 0, reset, set, process };
OM_REGISTER(om_amp)
