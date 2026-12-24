#include "om_bt_stream.h"
#include "om_engine.h"
#include <math.h>
#include <string.h>

#define PI 3.14159265358979
#define TAPS   24
#define PHASES 128
#define RING   OM_BTS_RING
#define LOW    256                      /* below this it fades out and waits again */
#define HIGH   11025                    /* 250 ms: too far behind, skip ahead */
#define NOMINAL (44100.0 / 48000.0)
#define KP 1.4e-6f                      /* steering, about a minute to settle; the */
#define KI 2.0e-8f                      /* buffer has room, and faster would wobble */

static int16_t *s_ring;                 /* stereo */
static float (*s_fir)[TAPS];            /* PHASES + 1 rows */
static volatile uint32_t s_wr, s_rd, s_dropped, s_gaps;
static volatile int s_flush, s_playing, s_ppm;
static double s_pos;                    /* 0..1 between two input frames */
static float s_gain, s_lp, s_int;

static double bessel(double x) { double s = 1, t = 1; for (int k = 1; k < 25; k++) { t *= x / (2 * k) * (x / (2 * k)); s += t; } return s; }

int om_bts_init(void)
{
    if (s_ring) return 0;
    int16_t *ring = om_port_alloc(RING * 4, OM_MEM_BIG);
    s_fir = om_port_alloc(sizeof(float) * TAPS * (PHASES + 1), OM_MEM_FAST);
    if (!ring || !s_fir) { om_port_free(ring); om_port_free(s_fir); return -1; }
    for (int p = 0; p <= PHASES; p++) {         /* windowed sinc, cut at 20 kHz */
        double sum = 0;
        for (int i = 0; i < TAPS; i++) {
            double t = i - (TAPS / 2 - 1) - (double)p / PHASES, w = t / (TAPS / 2), fc = 20000.0 / 22050.0, h;
            h = fabs(t) < 1e-9 ? fc : sin(PI * fc * t) / (PI * t);
            h *= fabs(w) >= 1 ? 0 : bessel(7 * sqrt(1 - w * w)) / bessel(7);
            s_fir[p][i] = (float)h; sum += h;
        }
        for (int i = 0; i < TAPS; i++) s_fir[p][i] = (float)(s_fir[p][i] / sum);
    }
    s_ring = ring;
    return 0;
}

void om_bts_push(const uint8_t *p, uint32_t bytes, int mono)
{
    uint32_t w = s_wr, n = bytes / (mono ? 2 : 4);
    if (!s_ring) return;
    if (n > RING - TAPS - (w - s_rd)) { s_dropped += n; return; }
    for (uint32_t i = 0; i < n; i++, w++) {
        int16_t *o = s_ring + 2 * (w % RING);
        o[0] = (int16_t)(p[0] | p[1] << 8); p += 2;
        if (mono) o[1] = o[0]; else { o[1] = (int16_t)(p[0] | p[1] << 8); p += 2; }
    }
    __sync_synchronize();
    s_wr = w;
}
void om_bts_flush(void) { s_flush = 1; }

int om_bts_pull(float *l, float *r, int n)
{
    uint32_t rd = s_rd, level = s_wr - rd;
    float to = 1;
    int jump = 0;
    if (!s_ring) return 0;
    if (!s_playing) {
        if (s_flush) { s_flush = 0; s_rd = s_wr; return 0; }
        if (level < OM_BTS_TARGET) return 0;
        s_playing = 1; s_gain = 0; s_lp = 0;
    }
    if (s_flush || level < LOW || level > HIGH) { to = 0; jump = 1; }       /* fade this block out, then stop */

    float err = (float)level - OM_BTS_TARGET, dt = (float)n / 48000.0f, adj;
    s_lp += dt * 0.3f * (err - s_lp);           /* phone audio comes in lumps: average over 3 s */
    s_int += KI * dt * s_lp;
    s_int = s_int > 5e-4f ? 5e-4f : s_int < -5e-4f ? -5e-4f : s_int;
    adj = KP * s_lp + s_int;
    adj = adj > 1e-3f ? 1e-3f : adj < -1e-3f ? -1e-3f : adj;    /* at most 1.7 cents */
    s_ppm = (int)(adj * 1e6f);
    double step = NOMINAL * (1.0 + (double)adj), pos = s_pos;
    float slope = (to - s_gain) / (float)n, g = s_gain;

    for (int i = 0; i < n; i++) {
        float f = (float)pos * PHASES, a, b = 0, c = 0;
        int p = (int)f;
        const float *h0 = s_fir[p], *h1 = s_fir[p + 1];
        uint32_t at = rd % RING;
        f -= (float)p;
        if (at + TAPS <= RING) {
            const int16_t *x = s_ring + 2 * at;
            for (int k = 0; k < TAPS; k++) { a = h0[k] + f * (h1[k] - h0[k]); b += a * x[2 * k]; c += a * x[2 * k + 1]; }
        } else
            for (int k = 0; k < TAPS; k++) { const int16_t *x = s_ring + 2 * ((at + (uint32_t)k) % RING); a = h0[k] + f * (h1[k] - h0[k]); b += a * x[0]; c += a * x[1]; }
        g += slope;
        l[i] = b * g * (1.0f / 32768.0f); r[i] = c * g * (1.0f / 32768.0f);
        pos += step;
        if (pos >= 1) { pos -= 1; rd++; }
    }
    s_gain = to; s_pos = pos;
    if (jump) {
        s_playing = 0;
        if (s_flush || level < LOW) { if (!s_flush) s_gaps++; rd = s_wr; s_flush = 0; }
        else { s_dropped += s_wr - OM_BTS_TARGET - rd; rd = s_wr - OM_BTS_TARGET; }
    }
    s_rd = rd;
    return 1;
}

void om_bts_stats(om_bts_stats_t *s)
{
    *s = (om_bts_stats_t){ s_playing, (int)(s_wr - s_rd), s_ppm, s_wr, s_dropped, s_gaps };
}
