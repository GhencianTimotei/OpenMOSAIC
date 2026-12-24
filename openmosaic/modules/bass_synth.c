/* Bass synth after the Electro-Harmonix Bass Micro Synthesizer, following its 1978
 * circuit (F. Hartery's drawing): the mixer sliders, the swept filter and the square's
 * low-pass use its component values. R/C names below are from it.
 * The voices are ours, made so that nothing is switched, triggered or reset when a note begins:
 * two filters give the phase of the string's fundamental, a short maximum gives its loudness.
 * Sub = half that phase, square = its clipped sine, both at the loudness of the string. Octave =
 * the string plus itself half a period ago. Trigger only starts the filter sweep, Attack its fade.
 * Poly makes sub and octave of every note in a chord; the square always follows one note.
 * Also ours: the ranges of Start, Stop and Rate, which the drawing does not give directly */
#include "om_module.h"
#include "om_dsp.h"
#include "om_os2.h"
#include "om_poly.h"
enum { INPUT, TRIGGER, BASS, SUB, OCT, SQUARE, ATTACK, RESO, START, STOP, RATE, LEVEL, POLY, N };
static const om_param_t P[N] = {
    { "Input", "dB", -12, 24, 6, OM_P_FLOAT }, { "Trigger", "", 0, 10, 7, OM_P_FLOAT },
    { "Bass", "%", 0, 100, 60, OM_P_FLOAT }, { "Sub octave", "%", 0, 100, 80, OM_P_FLOAT },
    { "Octave", "%", 0, 100, 0, OM_P_FLOAT }, { "Square", "%", 0, 100, 50, OM_P_FLOAT },
    { "Attack", "ms", 0, 1000, 0, OM_P_FLOAT }, { "Resonance", "%", 0, 100, 30, OM_P_FLOAT },
    { "Start freq", "Hz", 60, 12000, 4000, OM_P_LOG }, { "Stop freq", "Hz", 60, 12000, 400, OM_P_LOG },
    { "Rate", "ms", 20, 3000, 300, OM_P_LOG }, { "Level", "dB", -40, 12, -10, OM_P_FLOAT }, { "Poly", "", 0, 1, 0, OM_P_BOOL },
};
#define TRACK_LO 40.0f
#define TRACK_HI 300.0f
#define FADE_HI 0.004f       /* input level under which the voices begin to fade, and where they are gone */
#define FADE_LO 0.001f
#define PHASE 45.0f          /* Hz: far enough down that overtones hardly bend the phase */
#define BINS 40            /* ms the loudness looks back, at most */
#define HALF 1024          /* longest half period: 24 Hz */
typedef struct { float a, b; } svf_t;
typedef struct { float pos, neg, last; int armed; } swing_t;    /* finds one swing up and down = one period */
typedef struct {
    float sr, thr, ratio, k, start, stop, rate, attack;
    om_smooth_t in, v[4], level;
    om_bq_t hp, lp2; om_os2_t os;
    float kpk;
    swing_t pitch;
    uint32_t age, lost; float hz, last_hz;     /* pitch of the note */
    float line[HALF]; uint32_t w; float d0, d1, x01;        /* octave: string of the past; delay now, next, and the fade between */
    float pre; svf_t ph, det; float fd, fdt, fc, fct, mtop, q, qt, ha, hb, sm1, sm2;     /* phase of the fundamental, and half of it */
    float was, thud1, thud, bin[BINS], top, peak, e1, e2; int bn, bw;       /* loudness */
    float sq1;
    float fast, slow, kfast, kslow;                /* note starts */
    int hold_f, hold_a, open_f, open_a;
    float env, sweep, g, gt; int tick;
    float ksq1, kwas, kthud, ke, kdip, ksm, kxf;
    svf_t f; float f3;
    int poly; float mix; om_poly_t bank;        /* chords */
} st_t;
static float pole_hz(float hz, float sr) { return 1.0f - expf(-2.0f * OM_PI * hz / sr); }
static float fall(float ms, float sr) { return expf(-1000.0f / (ms * sr)); }
static int open_(void *p, const om_host_t *h)
{
    st_t *s = p; float sr = s->sr = h->sample_rate;
    om_bq_set(&s->hp, OM_HP, 18, 0.7f, 0, sr);
    om_bq_set(&s->lp2, OM_LP, TRACK_HI, 0.6f, 0, sr);
    s->ksq1 = pole_hz(1600, sr);                                                    /* C15 R34 R35 */
    s->ke = om_pole(0.5f, sr); s->kdip = fall(15, sr); s->kwas = om_pole(12, sr); s->kthud = pole_hz(700, sr); s->ksm = pole_hz(300, sr); s->kxf = 1000 / (8 * sr);
    s->kpk = fall(30, sr); s->kfast = fall(50, sr); s->kslow = om_pole(45, sr);
    om_poly_init(&s->bank, sr);
    s->start = s->stop = 400; s->rate = 1;
    return 0;
}
static void reset(void *p)
{
    st_t *s = p; om_bq_t *f[] = { &s->hp, &s->lp2 };
    for (int i = 0; i < 2; i++) om_bq_clear(f[i]);
    memset(&s->os, 0, sizeof s->os);
    s->in.v = s->in.t; s->level.v = s->level.t; for (int i = 0; i < 4; i++) s->v[i].v = s->v[i].t;
    s->pitch = (swing_t){ 0 }; s->f = s->ph = s->det = (svf_t){ 0, 0 }; s->f3 = 0;
    memset(s->line, 0, sizeof s->line); memset(s->bin, 0, sizeof s->bin); s->w = 0; s->bn = s->bw = 0;
    s->age = s->lost = 0; s->hz = s->last_hz = 55; s->fc = s->fct = PHASE; s->fd = s->fdt = TRACK_LO; s->q = s->qt = PHASE / 55; s->d0 = s->d1 = 0.5f * s->sr / 55; s->x01 = 1;
    s->was = s->thud1 = s->thud = s->pre = s->mtop = s->ha = s->sm1 = s->sm2 = s->top = s->peak = s->e1 = s->e2 = s->sq1 = 0; s->hb = 1;
    s->fast = s->slow = 0; s->hold_f = s->hold_a = s->open_f = s->open_a = s->tick = 0;
    om_poly_clear(&s->bank); s->mix = s->poly ? 1 : 0;
    s->env = 1; s->sweep = 1; s->g = s->gt = 0.02f;
}
/* a 100k linear slider loaded by its 13k mixer resistor */
static float slider(float percent) { float p = percent * 0.01f; return p / (1 + p * (1 - p) * 7.4f); }
static void set(void *p, uint32_t i, float v)
{
    st_t *s = p;
    switch (i) {
    case INPUT: s->in.t = om_db(v); break;
    case TRIGGER:                       /* 0 = never; higher = softer notes and smaller jumps count */
        s->thr = v < 0.05f ? 1e9f : om_db(-14 - 3.4f * v); s->ratio = 2.4f - 0.1f * v; break;
    case BASS: case SUB: case OCT: case SQUARE: s->v[i - BASS].t = slider(v); break;
    case ATTACK: s->attack = v < 1 ? 0 : 1000.0f / (v * s->sr); break;
    case RESO: { float r = v * 0.01f; s->k = 0.041f + 0.288f * (1 - r) / (1 + r * (1 - r) * 2.1f); break; }     /* R86-R88: Q 3 to 24 */
    case START: s->start = v; break;
    case STOP: s->stop = v; break;
    case RATE: s->rate = 8000.0f / (v * s->sr); break;      /* per 8 samples */
    case LEVEL: s->level.t = om_db(v); break;
    case POLY: s->poly = v >= 0.5f; break;
    }
}
/* true at the rising zero after a full swing */
static inline int period(swing_t *w, float t, float kpk)
{
    int hit = 0;
    w->pos = t > w->pos ? t : w->pos * kpk; w->neg = -t > w->neg ? -t : w->neg * kpk;
    if (t > 0.4f * w->pos) { if (!w->armed) w->armed = 1; }
    if (t < -0.4f * w->neg && w->armed == 1) w->armed = 2;
    if (w->armed == 2 && w->last < 0 && t >= 0) { w->armed = 0; hit = 1; }
    w->last = t;
    return hit;
}
static inline float past(const st_t *s, float d)
{
    uint32_t n = (uint32_t)d; float a = s->line[(s->w - 1 - n) & (HALF - 1)];
    return a + (d - (float)n) * (s->line[(s->w - 2 - n) & (HALF - 1)] - a);
}
static inline float knee(float x)       /* untouched up to 1.5, never above 3 */
{
    float a = fabsf(x);
    return a < 1.5f ? x : (x > 0 ? 1.5f : -1.5f) * (1 + om_tanh((a - 1.5f) * 0.6667f));
}
static void process(void *p, const float *const in[2], float *const out[2], uint32_t n)
{
    st_t *s = p;
    for (uint32_t i = 0; i < n; i++) {
        float x = om_bq(&s->hp, 0, 0.5f * (in[0][i] + in[1][i])) * om_smooth(&s->in), a = fabsf(x), u[2];

        /* note starts and ends */
        s->fast = a > s->fast ? s->fast + 0.2f * (a - s->fast) : s->fast * s->kfast + 1e-20f;
        s->slow += s->kslow * (s->fast - s->slow);
        int quiet = s->fast < 0.004f, ended = s->fast < 0.6f * s->slow;
        if (s->hold_f) s->hold_f--;
        if (s->hold_a) s->hold_a--;
        if (s->fast < 0.4f * s->thr) s->open_f = 0;
        if (quiet || ended) s->open_a = 0;
        if (s->fast > s->thr && (!s->open_f || (!s->hold_f && s->fast > s->ratio * s->slow))) { s->open_f = 1; s->sweep = 0; s->hold_f = (int)(0.07f * s->sr); }
        if (s->fast > 0.006f && !ended && (!s->open_a || (!s->hold_a && s->fast > 1.7f * s->slow))) { s->open_a = 1; s->hold_a = (int)(0.07f * s->sr); if (s->attack > 0) s->env = 0; }
        s->env = s->attack > 0 ? (s->env + s->attack < 1 ? s->env + s->attack : 1) : 1;

        /* pitch of the note; a new one counts once two periods agree */
        s->age++;
        float in_lv = s->e2 / (s->in.v + 1e-6f);
        if (in_lv > FADE_HI || in_lv < FADE_LO) s->lost++;      /* a fading note keeps its pitch */
        if (s->lost > (uint32_t)(0.06f * s->sr)) {      /* no steady pitch: listen low again */
            s->fdt = TRACK_LO; s->fct = PHASE; s->qt = PHASE / s->hz;
        }
        s->fd += 0.01f * (s->fdt - s->fd);
        float gd = OM_PI * s->fd / s->sr, bd = (s->det.a + gd * (x - s->det.b)) / (1 + gd * (gd + 1.6f)), low = s->det.b + gd * bd;
        s->det.a = 2 * bd - s->det.a + 1e-20f; s->det.b = 2 * low - s->det.b + 1e-20f;
        if (period(&s->pitch, om_bq(&s->lp2, 0, low), s->kpk)) {
            float hz = s->sr / (float)s->age; s->age = 0;
            if (hz > 25 && hz < 500 && s->e2 > FADE_HI * s->in.v && fabsf(hz - s->last_hz) < 0.1f * hz) {
                s->hz = fabsf(hz - s->hz) < 0.06f * s->hz ? s->hz + 0.2f * (hz - s->hz) : hz;
                s->lost = 0;
                s->fct = 0.7f * s->hz > PHASE ? 0.7f * s->hz : PHASE; s->qt = s->fct / s->hz;
                s->fdt = 0.6f * s->hz > TRACK_LO ? 0.6f * s->hz : TRACK_LO;
            }
            s->last_hz = hz;
        }

        /* loudness: highest peak of about one period, smoothed. Rises with the string, falls with it, no ripple */
        s->top = a > s->top ? a : s->top;
        if (++s->bn >= (int)(0.001f * s->sr)) {
            s->bn = 0; s->bin[s->bw] = s->top; s->top = a; s->bw = (s->bw + 1) % BINS;
        }
        if ((s->bn & 7) == 0) {
            int n = (int)(1000 / s->hz) + 2; float m = s->top; if (n > BINS) n = BINS;
            for (int k = 1; k <= n; k++) { float b = s->bin[(s->bw + BINS - k) % BINS]; if (b > m) m = b; }
            s->peak = m;
        }
        s->e1 += s->ke * (s->peak - s->e1) + 1e-20f; s->e2 += s->ke * (s->e1 - s->e2);

        /* phase of the fundamental, as cos and sin, from the two outputs of one filter */
        s->fc += 0.01f * (s->fct - s->fc); s->q += 0.01f * (s->qt - s->q);
        float gp = OM_PI * s->fc / s->sr;       /* tan(x) = x here */
        s->pre += 2 * gp * (x - s->pre) + 1e-20f;
        float bp0 = (s->ph.a + gp * (s->pre - s->ph.b)) / (1 + gp * (gp + 1.2f)), lp0 = s->ph.b + gp * bp0;
        s->ph.a = 2 * bp0 - s->ph.a + 1e-20f; s->ph.b = 2 * lp0 - s->ph.b + 1e-20f;
        float im = s->q * bp0, mag = sqrtf(lp0 * lp0 + im * im) + 1e-9f, c = lp0 / mag, sn = im / mag;
        /* where one note takes over from another the filter can pass near nothing and its phase jumps: dip there */
        s->mtop = mag > s->mtop ? mag : s->mtop * s->kdip + 1e-9f;
        float loud = mag > 0.6f * s->mtop ? s->e2 : s->e2 * (1 / 0.6f) * mag / s->mtop;

        /* the last bit of a dying note is mostly hum and noise: let the voices fade out before that */
        float faint = (s->e2 / (s->in.v + 1e-6f) - FADE_LO) / (FADE_HI - FADE_LO);
        loud *= om_clamp(faint, 0, 1);

        /* sub octave: half the phase. The square root has two signs; the one next to the last value keeps it whole */
        float ha, hb;
        if (c > 0) { ha = sqrtf(0.5f + 0.5f * c); hb = 0.5f * sn / ha; } else { hb = sqrtf(0.5f - 0.5f * c); ha = 0.5f * sn / hb; }
        if (ha * s->ha + hb * s->hb < 0) { ha = -ha; hb = -hb; }
        s->ha = ha; s->hb = hb;
        /* ha - hb: of all angles this one makes the first swing come soonest after the pluck */
        s->sm1 += s->ksm * (loud * 0.7071f * (ha - hb) - s->sm1) + 1e-20f; s->sm2 += s->ksm * (s->sm1 - s->sm2) + 1e-20f;
        /* No half-speed wave can be known at the very moment of the pluck, so the pluck itself opens the note: the
         * string, softened, while its loudness is rising above where it was a moment ago. */
        s->was += s->kwas * (s->e2 - s->was) + 1e-20f;
        float rise = s->e2 > s->was ? 1 - s->was / (s->e2 + 1e-9f) : 0;
        s->thud1 += s->kthud * (x - s->thud1) + 1e-20f; s->thud += s->kthud * (s->thud1 - s->thud) + 1e-20f;
        float sub = s->sm2 + 0.8f * rise * s->thud;

        /* octave: the string plus itself half a period ago. The played pitch and its odd overtones cancel, the
         * even ones, which are the note an octave up, stay as they are. A little of the doubled phase fills in
         * where the pickup hears no second harmonic. A new pitch fades in over 8 ms. */
        s->line[s->w++ & (HALF - 1)] = x;
        if (s->x01 >= 1) {
            float want = om_clamp(0.5f * s->sr / s->hz, 2, HALF - 4);
            s->d0 = s->d1; if (fabsf(want - s->d1) > 0.002f * want) { s->d1 = want; s->x01 = 0; }
        }
        float p0 = past(s, s->d0);
        if (s->x01 < 1) { s->x01 += s->kxf; if (s->x01 > 1) s->x01 = 1; p0 += s->x01 * (past(s, s->d1) - p0); }
        float oct = 0.9f * (x + p0) + 0.08f * loud * (c * c - sn * sn);

        /* square: the clipped sine of the phase, as loud as the string */
        om_os2_up(&s->os, 10.0f * sn, u);
        u[0] = om_tanh(u[0]); u[1] = om_tanh(u[1]);
        float sq = om_lp(&s->sq1, om_os2_down(&s->os, u), s->ksq1) * 0.4f * loud;

        /* Poly: sub and octave of every note by itself; slower to speak, so the pluck opens it here too */
        if (s->poly || s->mix > 0) {
            float down, up;
            if (s->mix <= 0) om_poly_clear(&s->bank);
            s->mix += s->poly ? 0.0005f : -0.0005f; s->mix = om_clamp(s->mix, 0, 1);
            om_poly(&s->bank, x, &down, &up);
            faint = om_clamp(faint, 0, 1);
            sub += s->mix * (3.2f * faint * down + 0.8f * rise * s->thud - sub);
            oct += s->mix * (2.2f * faint * up + 0.5f * rise * s->thud - oct);
        }

        /* mixer */
        float y = om_smooth(&s->v[0]) * x + om_smooth(&s->v[1]) * 1.3f * sub + om_smooth(&s->v[2]) * oct + om_smooth(&s->v[3]) * sq;

        if (s->tick-- == 0) {           /* C28 is charged by a constant current: straight line in Hz */
            s->tick = 7;
            s->sweep = s->sweep + s->rate < 1 ? s->sweep + s->rate : 1;
            s->gt = tanf(OM_PI * (s->start + (s->stop - s->start) * s->sweep) / s->sr);
        }
        s->g += 0.02f * (s->gt - s->g);
        /* A10-A12: resonant two-pole, softly limited when the resonance is high, then one pole at a third of its frequency */
        float g = s->g, hp = (y - (s->k + g) * s->f.a - s->f.b) / (1 + g * (g + s->k));
        hp = om_tanh(0.25f * hp) * 4.0f;
        float bp = s->f.a + g * hp, bs = om_tanh(0.12f * bp) * (1 / 0.12f), lp = s->f.b + g * bs;
        s->f.a = bp + g * hp + 1e-20f; s->f.b = lp + g * bs + 1e-20f;
        float g3 = 0.34f * g, d = (lp - s->f3) * g3 / (1 + g3);
        y = s->f3 + d; s->f3 = y + d + 1e-20f;

        out[0][i] = out[1][i] = knee(y * s->env * s->env) * om_smooth(&s->level);
    }
}
static const om_module_t om_bass_synth = { OM_MODULE_ABI, "om.basssynth", "Bass Synth", "Synth", P, N, sizeof(st_t), open_, 0, reset, set, process };
OM_REGISTER(om_bass_synth)
