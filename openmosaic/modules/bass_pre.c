/* Bass preamp in the style of the Aguilar Tone Hammer. From its manual: bass +-18 dB
 * at 40 Hz, treble +-18 dB at 4 kHz, mid +-17 dB from 180 Hz to 1 kHz, and a drive
 * that tightens the bass, smooths the treble and focuses the mids as it goes up.
 * The gain and clipping curves are our own, the manual gives none. */
#include "om_module.h"
#include "om_dsp.h"
#include "om_os2.h"
enum { GAIN, BASS, MID, FREQ, TREBLE, DRIVE_ON, DRIVE, VOLUME, N };
static const om_param_t P[N] = {
    { "Gain", "dB", 0, 36, 6, OM_P_FLOAT }, { "Bass", "dB", -18, 18, 0, OM_P_FLOAT },
    { "Mid", "dB", -17, 17, 0, OM_P_FLOAT }, { "Mid freq", "Hz", 180, 1000, 500, OM_P_LOG },
    { "Treble", "dB", -18, 18, 0, OM_P_FLOAT }, { "Drive on", "", 0, 1, 0, OM_P_BOOL },
    { "Drive", "", 0, 10, 4, OM_P_FLOAT }, { "Volume", "dB", -40, 12, -6, OM_P_FLOAT },
};
typedef struct {
    float sr, mid, freq, drive, clean; int on;
    om_smooth_t gain, dg, back, mix, vol;
    om_bq_t bass, midf, treb, tight, focus, smooth, dc; om_os2_t os;
} st_t;
static int open_(void *p, const om_host_t *h)
{
    st_t *s = p; s->sr = h->sample_rate; s->freq = 500;
    om_bq_set(&s->dc, OM_HP, 15, 0.7f, 0, s->sr);
    return 0;
}
static void reset(void *p)
{
    st_t *s = p; om_bq_t *f[] = { &s->bass, &s->midf, &s->treb, &s->tight, &s->focus, &s->smooth, &s->dc };
    for (int i = 0; i < 7; i++) om_bq_clear(f[i]);
    memset(&s->os, 0, sizeof s->os);
    s->gain.v = s->gain.t; s->dg.v = s->dg.t; s->back.v = s->back.t; s->mix.v = s->mix.t; s->vol.v = s->vol.t;
}
static void set(void *p, uint32_t i, float v)
{
    st_t *s = p;
    switch (i) {
    case GAIN: s->gain.t = om_db(v); break;
    /* shelves are placed so that the full amount is there at 40 Hz and 4 kHz */
    case BASS: om_bq_set(&s->bass, OM_LSHELF, 120, 0.6f, v, s->sr); break;
    case TREBLE: om_bq_set(&s->treb, OM_HSHELF, 1500, 0.6f, v, s->sr); break;
    case MID: case FREQ: if (i == MID) s->mid = v; else s->freq = v; om_bq_set(&s->midf, OM_PEAK, s->freq, 0.8f, s->mid, s->sr); break;
    case DRIVE_ON: s->mix.t = v > 0.5f; break;
    case DRIVE:
        s->dg.t = om_db(6 + 2.8f * v); s->back.t = om_db(-1 - 0.8f * v);      /* more drive, not just louder */
        om_bq_set(&s->tight, OM_HP, 22 + 4 * v, 0.6f, 0, s->sr);
        om_bq_set(&s->focus, OM_PEAK, 450 + 25 * v, 0.6f, 0.5f * v, s->sr);
        om_bq_set(&s->smooth, OM_LP, 9000 * powf(0.36f, v * 0.1f), 0.6f, 0, s->sr); break;
    case VOLUME: s->vol.t = om_db(v); break;
    }
}
static void process(void *p, const float *const in[2], float *const out[2], uint32_t n)
{
    st_t *s = p;
    const float bias = 0.2f, b0 = om_tanh(0.2f);
    for (uint32_t i = 0; i < n; i++) {
        float x = 0.5f * (in[0][i] + in[1][i]) * om_smooth(&s->gain), g = om_smooth(&s->dg), m = om_smooth(&s->mix), u[2];
        if (m > 0.0001f) {
            float d = om_bq(&s->focus, 0, om_bq(&s->tight, 0, x)) * g;
            om_os2_up(&s->os, d, u);
            for (int k = 0; k < 2; k++) u[k] = om_tanh(u[k] + bias) - b0;       /* asymmetric, tube-like */
            d = om_bq(&s->smooth, 0, om_bq(&s->dc, 0, om_os2_down(&s->os, u))) * om_smooth(&s->back);
            x += m * (d - x);
        }
        x = om_bq(&s->treb, 0, om_bq(&s->midf, 0, om_bq(&s->bass, 0, x)));
        out[0][i] = out[1][i] = 2.0f * om_tanh(0.5f * x) * om_smooth(&s->vol);  /* headroom of the output stage */
    }
}
static const om_module_t om_bass_pre = { OM_MODULE_ABI, "om.basspre", "Bass Pre", "Amp", P, N, sizeof(st_t), open_, 0, reset, set, process };
OM_REGISTER(om_bass_pre)
