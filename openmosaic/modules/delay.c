/* Stereo delay up to 2.7 s, free time or synced to the tapped tempo. */
#include "om_module.h"
#include "om_dsp.h"
enum { SYNC, TIME, FEEDBACK, TONE, PING, MIX, N };
static const char *const SYNCS[] = { "Off", "1/4", "1/8 dot", "1/8", "1/16" };
static const om_param_t P[N] = {
    { "Sync", "", 0, 4, 0, OM_P_ENUM, SYNCS }, { "Time", "ms", 20, 2000, 380, OM_P_LOG }, { "Feedback", "%", 0, 98, 35 },
    { "Tone", "Hz", 800, 12000, 4500, OM_P_LOG }, { "Ping-pong", "", 0, 1, 0, OM_P_BOOL }, { "Mix", "%", 0, 100, 30 },
};
#define LEN 131072
typedef struct { const om_host_t *h; int sync, ping; uint32_t fresh; float ms, cur, fb, k, z[2]; om_smooth_t mix; om_line_t l[2]; } st_t;
static int open_(void *p, const om_host_t *h)
{
    st_t *s = p; s->h = h;
    for (int c = 0; c < 2; c++) { s->l[c].mask = LEN - 1; if (!(s->l[c].d = h->alloc(LEN * sizeof(float), OM_MEM_BIG))) return -1; }
    return 0;
}
static void close_(void *p) { st_t *s = p; s->h->free(s->l[0].d); s->h->free(s->l[1].d); }
/* Clearing 1 MB takes longer than a block, so reads older than the reset are muted instead. */
static void reset(void *p) { st_t *s = p; s->z[0] = s->z[1] = 0; s->cur = 0; s->fresh = 0; s->mix.v = s->mix.t; }
static void set(void *p, uint32_t i, float v)
{
    st_t *s = p;
    switch (i) {
    case SYNC: s->sync = (int)(v + 0.5f); break;
    case TIME: s->ms = v; break;
    case FEEDBACK: s->fb = v * 0.01f; break;
    case TONE: s->k = 1 - expf(-2 * OM_PI * v / s->h->sample_rate); break;
    case PING: s->ping = v >= 0.5f; break;
    case MIX: s->mix.t = v * 0.01f; break;
    }
}
static void process(void *p, const float *const in[2], float *const out[2], uint32_t n)
{
    static const float beats[] = { 0, 1, 0.75f, 0.5f, 0.25f };
    st_t *s = p;
    float ms = s->sync ? beats[s->sync] * 60000.0f / s->h->tempo_bpm() : s->ms;
    float t = om_clamp(ms * 0.001f * s->h->sample_rate, 48, LEN - 4);
    if (s->cur == 0) s->cur = t;
    for (uint32_t i = 0; i < n; i++) {
        s->cur += 0.0004f * (t - s->cur);                    /* tape-like glide */
        float m = om_smooth(&s->mix), w[2];
        for (int c = 0; c < 2; c++) w[c] = om_lp(&s->z[c], s->fresh > s->cur + 2 ? om_line_get(&s->l[c], s->cur) : 0.0f, s->k);
        if (s->fresh < LEN) s->fresh++;
        if (s->ping) {
            om_line_put(&s->l[0], 0.5f * (in[0][i] + in[1][i]) + s->fb * w[1]); om_line_put(&s->l[1], w[0]);
        } else { om_line_put(&s->l[0], in[0][i] + s->fb * w[0]); om_line_put(&s->l[1], in[1][i] + s->fb * w[1]); }
        out[0][i] = in[0][i] + m * w[0]; out[1][i] = in[1][i] + m * w[1];
    }
}
static const om_module_t om_delay = { OM_MODULE_ABI, "om.delay", "Delay", "Time", P, N, sizeof(st_t), open_, close_, reset, set, process };
OM_REGISTER(om_delay)
