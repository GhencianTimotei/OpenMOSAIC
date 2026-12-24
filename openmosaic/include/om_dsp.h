/* Small DSP helpers for modules. Header only, C and C++. */
#ifndef OM_DSP_H
#define OM_DSP_H

#include <math.h>
#include <stdint.h>
#include <string.h>

#define OM_PI 3.14159265f

static inline float om_db(float db) { return powf(10.0f, db * 0.05f); }
static inline float om_clamp(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
/* rational tanh, exact at 0, reaches +-1 at +-3 */
static inline float om_tanh(float x)
{
    if (x > 3.0f) return 1.0f;
    if (x < -3.0f) return -1.0f;
    return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
}
/* one-pole coefficient for a time constant */
static inline float om_pole(float ms, float sr) { return ms <= 0 ? 1.0f : 1.0f - expf(-1000.0f / (ms * sr)); }
static inline float om_lp(float *z, float x, float k) { *z += k * (x - *z) + 1e-20f; return *z; }

/* gain that glides to its target, no zipper noise */
typedef struct { float v, t; } om_smooth_t;
static inline float om_smooth(om_smooth_t *s) { s->v += 0.004f * (s->t - s->v); return s->v; }

/* sine LFO, one update per sample (rotating vector) */
typedef struct { float s, c, w; } om_lfo_t;
static inline void om_lfo_rate(om_lfo_t *l, float hz, float sr) { l->w = 2.0f * OM_PI * hz / sr; if (l->s == 0 && l->c == 0) l->c = 1.0f; }
static inline void om_lfo_tick(om_lfo_t *l) { l->s += l->w * l->c; l->c -= l->w * l->s; }

/* biquad, transposed direct form II, one channel of state per z[] pair */
typedef struct { float b0, b1, b2, a1, a2, z[2][2]; } om_bq_t;
typedef enum { OM_LP, OM_HP, OM_BP, OM_PEAK, OM_LSHELF, OM_HSHELF } om_bqtype_t;
static inline void om_bq_set(om_bq_t *b, om_bqtype_t t, float f, float q, float db, float sr)
{
    float w = 2.0f * OM_PI * om_clamp(f, 10.0f, sr * 0.45f) / sr, cw = cosf(w), al = sinf(w) / (2.0f * q);
    float A = powf(10.0f, db / 40.0f), s = 2.0f * sqrtf(A) * al, b0, b1, b2, a0, a1, a2;
    a0 = 1 + al; a1 = -2 * cw; a2 = 1 - al;
    switch (t) {
    case OM_LP: b1 = 1 - cw; b0 = b2 = b1 * 0.5f; break;
    case OM_HP: b1 = -(1 + cw); b0 = b2 = -b1 * 0.5f; break;
    case OM_BP: b0 = al; b1 = 0; b2 = -al; break;
    case OM_PEAK: b0 = 1 + al * A; b1 = a1; b2 = 1 - al * A; a0 = 1 + al / A; a2 = 1 - al / A; break;
    case OM_LSHELF:
        b0 = A * ((A + 1) - (A - 1) * cw + s); b1 = 2 * A * ((A - 1) - (A + 1) * cw);
        b2 = A * ((A + 1) - (A - 1) * cw - s); a0 = (A + 1) + (A - 1) * cw + s;
        a1 = -2 * ((A - 1) + (A + 1) * cw); a2 = (A + 1) + (A - 1) * cw - s; break;
    default:
        b0 = A * ((A + 1) + (A - 1) * cw + s); b1 = -2 * A * ((A - 1) + (A + 1) * cw);
        b2 = A * ((A + 1) + (A - 1) * cw - s); a0 = (A + 1) - (A - 1) * cw + s;
        a1 = 2 * ((A - 1) - (A + 1) * cw); a2 = (A + 1) - (A - 1) * cw - s; break;
    }
    a0 = 1.0f / a0;
    b->b0 = b0 * a0; b->b1 = b1 * a0; b->b2 = b2 * a0; b->a1 = a1 * a0; b->a2 = a2 * a0;
}
static inline float om_bq(om_bq_t *b, int ch, float x)
{
    float *z = b->z[ch], y = b->b0 * x + z[0];
    z[0] = b->b1 * x - b->a1 * y + z[1] + 1e-20f;
    z[1] = b->b2 * x - b->a2 * y;
    return y;
}
static inline void om_bq_clear(om_bq_t *b) { memset(b->z, 0, sizeof b->z); }

/* delay line, power-of-two length, linear interpolation */
typedef struct { float *d; uint32_t mask, w; } om_line_t;
static inline void om_line_put(om_line_t *l, float x) { l->d[l->w++ & l->mask] = x; }
static inline float om_line_get(const om_line_t *l, float delay)   /* 1 = newest */
{
    uint32_t i = (uint32_t)delay; float f = delay - (float)i;
    float a = l->d[(l->w - i) & l->mask], b = l->d[(l->w - i - 1) & l->mask];
    return a + f * (b - a);
}

#endif
