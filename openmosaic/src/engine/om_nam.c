/* The library of captures, see om_nam.h. */
#include <math.h>
#include <string.h>
#include "om_engine.h"
#include "om_flash.h"
#include "om_nam.h"

#define MAGIC 0x314e4d4fu                   /* "OMN1" */
#define L OM_NAM_LAYERS
#define B 48
typedef char fits[sizeof(om_nam_t) == OM_FLASH_SECTOR ? 1 : -1];

static float *s_in;                         /* being received */
static uint8_t s_have[OM_NAM_PIECES];
static om_nam_t *s_user;                    /* copy in the big memory */
static volatile uint32_t s_ver[OM_NAM_USER];
static uint32_t s_count;

static uint32_t crc32(const void *d, unsigned n)
{
    const uint8_t *p = d; uint32_t c = ~0u;
    while (n--) { c ^= *p++; for (int k = 0; k < 8; k++) c = c >> 1 ^ (0xedb88320u & -(c & 1)); }
    return ~c;
}
static uint32_t sum(const om_nam_t *r) { return crc32(r->name, sizeof *r - 8); }
static uint32_t at(int i) { return OM_NAM_BASE + (uint32_t)i * OM_FLASH_SECTOR; }

/* ---- the network in floating point, to see what its signals are like ------- */
typedef struct { float lo[L][3], hi[L][3], out, skip, in; } top_t;    /* largest values */
typedef struct { float *h; int len, at; } ring_t;
typedef struct { ring_t r[L]; float hh[(B + 15) * 3]; float ph[6]; uint32_t seed; } trial_t;
static float top_of(float t, const float *v, int n) { for (int i = 0; i < n; i++) t = fmaxf(t, fabsf(v[i])); return t; }

static void trial_block(trial_t *t, const float *w, const float *in, float *out, top_t *m)
{
    float x[B * 3], z[B * 3], *sk = t->hh + 45;
    for (int n = 0; n < B; n++) for (int c = 0; c < 3; c++) x[3 * n + c] = in[n] * w[c];
    w += 3; m->in = top_of(m->in, in, B);
    memmove(t->hh, t->hh + B * 3, 45 * sizeof(float)); memset(sk, 0, B * 3 * sizeof(float));
    for (int i = 0; i < L; i++) {
        ring_t *r = &t->r[i]; int k = om_nam_taps(i), d = om_nam_step(i);
        const float *bias = w + 9 * k, *mix = bias + 3, *o = mix + 3, *ob = o + 9;
        for (int n = 0; n < B * 3; n++) { m->lo[i][n % 3] = fminf(m->lo[i][n % 3], x[n]); m->hi[i][n % 3] = fmaxf(m->hi[i][n % 3], x[n]); }
        memcpy(r->h + 3 * r->at, x, sizeof x);
        if (!r->at) memcpy(r->h + 3 * r->len, x, sizeof x);
        for (int n = 0; n < B; n++) for (int c = 0; c < 3; c++) z[3 * n + c] = bias[c] + mix[c] * in[n];
        for (int j = 0; j < k; j++) {
            int p = r->at - (k - 1 - j) * d; const float *h = r->h + 3 * (p < 0 ? p + r->len : p);
            for (int c = 0; c < 3; c++) {
                float a = w[(3 * c) * k + j], b = w[(3 * c + 1) * k + j], e = w[(3 * c + 2) * k + j];
                for (int n = 0; n < B * 3; n += 3) z[n + c] += a * h[n] + b * h[n + 1] + e * h[n + 2];
            }
        }
        if ((r->at += B) >= r->len) r->at = 0;
        for (int n = 0; n < B * 3; n++) { if (z[n] < 0) z[n] *= 0.01f; sk[n] += z[n]; }
        for (int n = 0; n < B * 3; n += 3) for (int c = 0; c < 3; c++) x[n + c] += ob[c] + o[3 * c] * z[n] + o[3 * c + 1] * z[n + 1] + o[3 * c + 2] * z[n + 2];
        m->out = top_of(m->out, x, B * 3);
        w += 9 * k + 18;
    }
    m->skip = top_of(m->skip, sk, B * 3);
    for (int n = 0; n < B; n++) {
        float a = w[48]; const float *h = t->hh + 3 * n;
        for (int j = 0; j < 16; j++) a += w[j] * h[3 * j] + w[16 + j] * h[3 * j + 1] + w[32 + j] * h[3 * j + 2];
        out[n] = a * w[49];
    }
}
/* Bass-like: tones with overtones and a little noise, at most 1 */
static float tone(trial_t *t, float hz)
{
    float s = 0;
    for (int i = 0; i < 6; i++) { s += sinf(t->ph[i]) / (float)(i + 1); t->ph[i] += 6.2831853f / 48000 * hz * (float)(i * i / 3 + i + 1); if (t->ph[i] > 6.2831853f) t->ph[i] -= 6.2831853f; }
    t->seed = t->seed * 1664525u + 1013904223u;
    return 0.42f * s + 0.03f * ((float)(t->seed >> 8) / 8388608.0f - 1);
}
/* First as loud as one plays, for the volume, then as loud as it gets, for the ranges.
 * In steps: with a full chain playing there is little time left for this. */
enum { START = 10, HEAR = 60, LOUD = 190, END = 320 };      /* blocks */
static struct { trial_t *t; float *mem; top_t m; int k, place; float li, lo, ein, eout; char name[OM_NAM_NAME]; } s_job;

static void trial_end(void) { if (s_job.mem) om_port_free(s_job.mem); if (s_job.t) om_port_free(s_job.t); s_job.mem = 0; s_job.t = 0; }
static int trial_begin(void)
{
    size_t need = 0; trial_t *t;
    for (int i = 0; i < L; i++) need += (size_t)(((om_nam_taps(i) - 1) * om_nam_step(i) + B - 1) / B + 2) * B * 3 * sizeof(float);
    float *p = s_job.mem = om_port_alloc(need, OM_MEM_FAST); t = s_job.t = om_port_alloc(sizeof *t, OM_MEM_FAST);
    if (!p || !t) { trial_end(); return -1; }
    for (int i = 0; i < L; i++) { t->r[i].h = p; t->r[i].len = (((om_nam_taps(i) - 1) * om_nam_step(i) + B - 1) / B + 1) * B; p += (t->r[i].len + B) * 3; }
    memset(&s_job.m, 0, sizeof s_job.m); t->seed = 1; s_job.k = 0; s_job.li = s_job.lo = s_job.ein = s_job.eout = 0;
    return 0;
}
static void trial_step(const float *w)
{
    static const uint8_t hz[] = { 41, 55, 73, 98, 41, 196, 65, 110 };
    float in[B], out[B]; int k = s_job.k++;
    for (int n = 0; n < B; n++) in[n] = k < START ? 0 : (k < LOUD ? 0.2f : 1.0f) * tone(s_job.t, hz[k / 40]);
    trial_block(s_job.t, w, in, out, &s_job.m);
    for (int n = 0; n < B; n++) {               /* above about 150 Hz: closer to how loud it seems */
        s_job.li += 0.02f * (in[n] - s_job.li); s_job.lo += 0.02f * (out[n] - s_job.lo);
        if (k >= HEAR && k < LOUD) { float a = in[n] - s_job.li, b = out[n] - s_job.lo; s_job.ein += a * a; s_job.eout += b * b; }
    }
}

/* ---- to integers ------------------------------------------------------------ */
/* largest n with v * 2^n <= limit */
static int fit(float v, float limit, int most) { int n = most; while (n > -8 && ldexpf(v, n) > limit) n--; return n; }
static void put(int16_t *d, const float *s, int n, int q) { while (n--) *d++ = (int16_t)lrintf(ldexpf(*s++, q)); }
static float bs[L][3];                       /* biases, the middles taken in */
static int at_most(int a, int b) { return a < b ? a : b; }

static int convert(const float *w, om_nam_t *r)
{
    const top_t m = s_job.m;
    r->gain = sqrtf(s_job.ein / s_job.eout);
    if (!(r->gain > 1e-4f && r->gain < 1e4f && m.out < 1e4f && m.skip < 1e5f)) return -2;
    /* twice the level seen is still exact, above it is limited */
    int x = fit(m.out * 4, 2.1e9f, 28), skip = fit(m.skip * 4, 2.1e9f, 28), again = 1;
    r->midq = (int8_t)fit(m.out, 126, 14);
    for (int turn = 0; again && turn < 16; turn++) {
        const float *p = w + 3; again = 0;
        for (int i = 0; i < L; i++) {
            int k = om_nam_taps(i), h[3], q;
            const float *bias = p + 9 * k, *mix = bias + 3, *o = mix + 3;
            float b[3] = { bias[0], bias[1], bias[2] }, abs[3][3] = { { 0 } }, most = 0;
            for (int s = 0; s < 3; s++) {
                r->mid[i][s] = (int8_t)lrintf(ldexpf((m.lo[i][s] + m.hi[i][s]) / 2, r->midq));
                float mid = ldexpf(r->mid[i][s], -r->midq);
                h[s] = at_most(fit(fmaxf(m.hi[i][s] - mid, mid - m.lo[i][s]) * 2, 32767, 26), x - 1); r->hist[i][s] = (int8_t)h[s];
                for (int c = 0; c < 3; c++) for (int j = 0; j < k; j++) { float v = p[(3 * c + s) * k + j]; b[c] += v * mid; abs[c][s] += fabsf(v); most = fmaxf(most, ldexpf(fabsf(v), -h[s])); }
            }
            for (q = fit(most, 32767, 30); ; q--) {       /* no sum may leave 32 bits */
                float worst = 0;
                for (int c = 0; c < 3; c++) { float s = 0; for (int e = 0; e < 3; e++) s += ldexpf(abs[c][e], q - h[e] + 15); worst = fmaxf(worst, s + ldexpf(fabsf(b[c]) + 2 * fabsf(mix[c]), q)); }
                if ((worst < 2.1e9f && ldexpf(top_of(0, mix, 3), q - 13) <= 32767) || q < 0) break;
            }
            r->conv[i] = (int8_t)q; r->mix[i] = (int8_t)(q - 13);
            r->bias[i] = (int8_t)fit(top_of(0, b, 3), 32767, 30); memcpy(bs[i], b, sizeof b);
            r->out[i] = (int8_t)fit(top_of(0, o, 9), 32767, 26); r->outb[i] = (int8_t)fit(top_of(0, o + 9, 3), 32767, 30);
            if (q < skip) skip = q;
            if (q + r->out[i] - 16 < x) { x = q + r->out[i] - 16; again = 1; }
            p += 9 * k + 18;
        }
    }
    if (again || x < 6 || skip < 6) return -2;
    r->x = (int8_t)x; r->skip = (int8_t)skip;
    memcpy(r->first, w, sizeof r->first);
    const float *p = w + 3; int16_t *d = r->w;
    for (int i = 0; i < L; i++) {
        int k = om_nam_taps(i);
        for (int j = 0; j < 9; j++) { put(d, p, k, r->conv[i] - r->hist[i][j % 3]); d += k; p += k; }
        put(d, bs[i], 3, r->bias[i]); put(d + 3, p + 3, 3, r->mix[i]); put(d + 6, p + 6, 9, r->out[i]); put(d + 15, p + 15, 3, r->outb[i]); d += 18; p += 18;
    }
    float s = 0; for (int i = 0; i < 48; i++) s += fabsf(p[i]);
    r->head = (int8_t)fit(top_of(0, p, 48), 32767, 26);
    while (r->head > -8 && ldexpf(s * m.skip * 2, skip + r->head - 16) > 2.1e9f) r->head--;
    put(d, p, 48, r->head); r->head_bias = p[48]; r->scale = p[49];
    return 0;
}

/* ---- the places --------------------------------------------------------------- */
void om_nam_mount(void)
{
    if (!s_user) s_user = om_port_alloc(OM_NAM_USER * sizeof *s_user, OM_MEM_BIG);
    if (!s_user) return;
    for (int i = 0; i < OM_NAM_USER; i++) {
        om_nam_t *r = &s_user[i];
        if (om_flash_read(at(i), r, sizeof *r) || r->magic != MAGIC || r->crc != sum(r)) memset(r, 0, sizeof *r);
        r->name[OM_NAM_NAME - 1] = 0;
        s_ver[i] = ++s_count;
    }
}
const om_nam_t *om_nam_get(int i) { return i >= 0 && i < OM_NAM_USER && s_user && s_user[i].magic ? &s_user[i] : 0; }
const char *om_nam_name(int i) { const om_nam_t *r = om_nam_get(i); return r ? r->name : 0; }
uint32_t om_nam_version(int i) { return i >= 0 && i < OM_NAM_USER ? s_ver[i] : 0; }

int om_nam_begin(void)
{
    if (s_job.t) return -1;                 /* still busy with the last one */
    if (!s_in) s_in = om_port_alloc(OM_NAM_PIECES * OM_NAM_CHUNK * sizeof(float), OM_MEM_BIG);
    memset(s_have, 0, sizeof s_have);
    return s_in ? 0 : -1;
}
int om_nam_chunk(unsigned k, const float *w)
{
    if (k >= OM_NAM_PIECES || !s_in || s_job.t) return -1;
    for (int i = 0; i < OM_NAM_CHUNK; i++) if (!(fabsf(w[i]) < 1000)) return -2;       /* also what is not a number */
    memcpy(s_in + k * OM_NAM_CHUNK, w, OM_NAM_CHUNK * sizeof *w); s_have[k] = 1;
    return 0;
}
int om_nam_commit(int i, const char *name)
{
    if (i < 0 || i >= OM_NAM_USER || !s_user || !s_in || s_job.t) return -1;
    for (unsigned k = 0; k < sizeof s_have; k++) if (!s_have[k]) return -2;
    s_job.place = i; memset(s_job.name, 0, sizeof s_job.name); strncpy(s_job.name, name[0] ? name : "NAM", OM_NAM_NAME - 1);
    return trial_begin();
}
static int finish(int i)
{
    om_nam_t *n = om_port_alloc(sizeof *n, OM_MEM_BIG), *r = &s_user[i];
    if (!n) return -1;
    int e = convert(s_in, n);
    if (!e) {
        memcpy(n->name, s_job.name, sizeof n->name);
        memset(n->rest, 0xff, sizeof n->rest);
        n->crc = sum(n); n->magic = MAGIC;
        r->magic = 0;
        /* the first word goes last: without it the sector counts as empty */
        if (om_flash_erase(at(i)) || om_flash_write(at(i) + 256, (uint8_t *)n + 256, sizeof *n - 256) || om_flash_write(at(i), n, 256) ||
            om_flash_read(at(i), r, sizeof *r) || memcmp(r, n, sizeof *r)) { memset(r, 0, sizeof *r); e = -1; }
        s_ver[i] = ++s_count;
    }
    om_port_free(n);
    return e;
}
int om_nam_work(unsigned ms)
{
    if (!s_job.t) return -1;
    for (uint32_t t = om_port_us(); s_job.k < END; ) { trial_step(s_in); if (om_port_us() - t >= ms * 1000) return 1; }
    trial_end();
    return finish(s_job.place);
}
int om_nam_erase(int i)
{
    if (!om_nam_get(i) || om_flash_erase(at(i))) return -1;
    memset(&s_user[i], 0, sizeof *s_user); s_ver[i] = ++s_count;
    return 0;
}
