/* Speaker cabinet voicing with filters. No impulse responses. */
#include "om_module.h"
#include "om_dsp.h"
enum { CAB, MIC, LEVEL, N };
static const char *const CABS[] = { "1x12 Open", "2x12", "4x12" };
static const om_param_t P[N] = {
    { "Cabinet", "", 0, 2, 0, OM_P_ENUM, CABS }, { "Mic", "%", 0, 100, 40, OM_P_FLOAT }, { "Level", "dB", -24, 12, 0, OM_P_FLOAT },
};
typedef struct { int cab; float mic, sr; om_smooth_t lv; om_bq_t f[5]; } st_t;
static void design(st_t *s)
{
    static const struct { float hp, body, bodyg, pres, presg, lp; } C[] = {
        { 90, 140, 3, 2900, 5, 5200 }, { 80, 120, 4, 2600, 4, 4900 }, { 70, 105, 6, 2300, 3, 4400 } };
    float lp = C[s->cab].lp * (1.25f - 0.5f * s->mic);      /* mic towards the edge = darker */
    om_bq_set(&s->f[0], OM_HP, C[s->cab].hp, 0.9f, 0, s->sr);
    om_bq_set(&s->f[1], OM_PEAK, C[s->cab].body, 1.0f, C[s->cab].bodyg, s->sr);
    om_bq_set(&s->f[2], OM_PEAK, C[s->cab].pres, 1.2f, C[s->cab].presg, s->sr);
    om_bq_set(&s->f[3], OM_LP, lp, 0.54f, 0, s->sr);
    om_bq_set(&s->f[4], OM_LP, lp, 1.3f, 0, s->sr);
}
static int  open_(void *p, const om_host_t *h) { st_t *s = p; s->sr = h->sample_rate; design(s); return 0; }
static void reset(void *p) { st_t *s = p; for (int i = 0; i < 5; i++) om_bq_clear(&s->f[i]); s->lv.v = s->lv.t; }
static void set(void *p, uint32_t i, float v)
{
    st_t *s = p;
    if (i == LEVEL) { s->lv.t = om_db(v); return; }
    if (i == CAB) s->cab = (int)(v + 0.5f); else s->mic = v * 0.01f;
    design(s);
}
static void process(void *p, const float *const in[2], float *const out[2], uint32_t n)
{
    st_t *s = p;
    for (uint32_t i = 0; i < n; i++) {
        float g = om_smooth(&s->lv);
        for (int c = 0; c < 2; c++) {
            float x = in[c][i];
            for (int k = 0; k < 5; k++) x = om_bq(&s->f[k], c, x);
            out[c][i] = x * g;
        }
    }
}
static const om_module_t om_cab = { OM_MODULE_ABI, "om.cab", "Cabinet", "Amp", P, N, sizeof(st_t), open_, 0, reset, set, process };
OM_REGISTER(om_cab)
