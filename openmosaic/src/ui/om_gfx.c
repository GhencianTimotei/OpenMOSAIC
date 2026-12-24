#include <math.h>
#include <string.h>
#include "om_app.h"
#include "om_gfx.h"

static uint16_t *g_px; static int g_st;
void om_gfx_target(uint16_t *px, int stride) { g_px = px; g_st = stride; }

uint16_t om_mix(uint16_t a, uint16_t b, int t)
{
    int ar = a >> 11, ag = a >> 5 & 63, ab = a & 31;
    ar += ((b >> 11) - ar) * t >> 8; ag += ((b >> 5 & 63) - ag) * t >> 8; ab += ((b & 31) - ab) * t >> 8;
    return (uint16_t)(ar << 11 | ag << 5 | ab);
}
static inline void dot(int x, int y, uint16_t c, float a)
{
    if (a <= 0.004f || (unsigned)x >= OM_SCR_W || (unsigned)y >= OM_SCR_H) return;
    uint16_t *p = g_px + y * g_st + x;
    *p = a >= 0.996f ? c : om_mix(*p, c, (int)(a * 256.0f));
}
void om_rect(int x, int y, int w, int h, uint16_t c)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > OM_SCR_W) w = OM_SCR_W - x;
    if (y + h > OM_SCR_H) h = OM_SCR_H - y;
    for (int j = 0; j < h; j++) { uint16_t *p = g_px + (y + j) * g_st + x; for (int i = 0; i < w; i++) p[i] = c; }
}
/* distance from the edge of a rounded box, inside < 0; only near the corners */
static float edge(int i, int j, int w, int h, float r)
{
    float dx = fabsf((float)i + 0.5f - (float)w * 0.5f) - (float)w * 0.5f + r, dy = fabsf((float)j + 0.5f - (float)h * 0.5f) - (float)h * 0.5f + r;
    if (dx <= 0 || dy <= 0) return (dx > dy ? dx : dy) - r;
    return sqrtf(dx * dx + dy * dy) - r;
}
static float cover(float d) { return d <= -0.5f ? 1.0f : d >= 0.5f ? 0 : 0.5f - d; }
void om_rrect(int x, int y, int w, int h, float r, uint16_t c)
{
    if (w <= 0 || h <= 0) return;
    if (r > (float)w * 0.5f) r = (float)w * 0.5f;
    if (r > (float)h * 0.5f) r = (float)h * 0.5f;
    int k = (int)(r + 0.99f);
    om_rect(x, y + k, w, h - 2 * k, c); om_rect(x + k, y, w - 2 * k, k, c); om_rect(x + k, y + h - k, w - 2 * k, k, c);
    for (int j = 0; j < k; j++) for (int i = 0; i < k; i++) {
        float a = cover(edge(i, j, w, h, r));
        dot(x + i, y + j, c, a); dot(x + w - 1 - i, y + j, c, a); dot(x + i, y + h - 1 - j, c, a); dot(x + w - 1 - i, y + h - 1 - j, c, a);
    }
}
void om_ring(int x, int y, int w, int h, float r, float line, uint16_t c)
{
    int k = (int)(r + 1), l = (int)(line + 0.5f);
    om_rect(x + k, y, w - 2 * k, l, c); om_rect(x + k, y + h - l, w - 2 * k, l, c); om_rect(x, y + k, l, h - 2 * k, c); om_rect(x + w - l, y + k, l, h - 2 * k, c);
    for (int j = 0; j < k; j++) for (int i = 0; i < k; i++) {
        float d = edge(i, j, w, h, r), a = cover(d) - cover(d + line);
        dot(x + i, y + j, c, a); dot(x + w - 1 - i, y + j, c, a); dot(x + i, y + h - 1 - j, c, a); dot(x + w - 1 - i, y + h - 1 - j, c, a);
    }
}
void om_disc(float x, float y, float r, uint16_t c)
{
    for (int j = (int)(y - r - 1); j <= (int)(y + r + 1); j++) for (int i = (int)(x - r - 1); i <= (int)(x + r + 1); i++) {
        float dx = (float)i + 0.5f - x, dy = (float)j + 0.5f - y;
        dot(i, j, c, cover(sqrtf(dx * dx + dy * dy) - r));
    }
}

/* ---- text ---------------------------------------------------------------- */
static const om_glyph_t *glyph(const om_font_t *f, char ch) { unsigned k = (unsigned char)ch; return &f->g[k >= 32 && k < 127 ? k - 32 : '?' - 32]; }
int om_text_w(const om_font_t *f, const char *s) { int w = 0; for (; *s; s++) w += glyph(f, *s)->step; return w; }
static int put(const om_font_t *f, int x, int y, char ch, uint16_t c)
{
    const om_glyph_t *g = glyph(f, ch);
    const uint8_t *d = f->data + g->at;
    for (int k = 0, n = g->w * g->h; k < n; k++) {
        int a = k & 1 ? d[k >> 1] & 15 : d[k >> 1] >> 4;
        if (a) dot(x + g->x + k % g->w, y + g->y + k / g->w, c, (float)a / 15.0f);
    }
    return g->step;
}
int om_text(const om_font_t *f, int x, int y, const char *s, uint16_t c, int max)
{
    int x0 = x, cut = max > 0 && om_text_w(f, s) > max, end = x + max - (cut ? 2 * glyph(f, '.')->step : 0);
    for (; *s; s++) {
        if (cut && x + glyph(f, *s)->step > end) { x += put(f, x, y, '.', c); x += put(f, x, y, '.', c); break; }
        x += put(f, x, y, *s, c);
    }
    return x - x0;
}
void om_text_r(const om_font_t *f, int right, int y, const char *s, uint16_t c) { om_text(f, right - om_text_w(f, s), y, s, c, 0); }
void om_text_c(const om_font_t *f, int mid, int y, const char *s, uint16_t c, int max)
{
    int w = om_text_w(f, s);
    if (max > 0 && w > max) w = max;
    om_text(f, mid - w / 2, y, s, c, max);
}

/* ---- pictures ------------------------------------------------------------ */
void om_image(const om_image_t *m, int x, int y, int dim)
{
    uint16_t pal[256];
    int a = x < 0 ? -x : 0, b = x + m->w > OM_SCR_W ? OM_SCR_W - x : m->w;
    for (int i = 0; i < 256; i++) pal[i] = dim ? om_mix(m->pal[i], OM_FACE_BG, dim) : m->pal[i];
    for (int j = 0; j < m->h; j++) {
        if ((unsigned)(y + j) >= OM_SCR_H) continue;
        const uint8_t *s = m->px + j * m->w; uint16_t *p = g_px + (y + j) * g_st + x;
        for (int i = a; i < b; i++) p[i] = pal[s[i]];
    }
}
/* A black knob with a white pointer and a ring from `from` to the value. */
void om_knob(int x, int y, int r, float norm, float from, uint16_t ring, uint16_t bg)
{
    const float pi = 3.14159265f, R = (float)r, a0 = -0.75f * pi, sw = 1.5f * pi;
    float lo = a0 + sw * (norm < from ? norm : from), hi = a0 + sw * (norm < from ? from : norm), w = R * 0.16f, k = R * 0.72f, v = a0 + sw * norm, dx = sinf(v), dy = -cosf(v);
    uint16_t track = om_mix(bg, 0xffff, 40);
    if (w < 2.5f) w = 2.5f;
    om_disc((float)x + 0.5f, (float)y + 0.5f + R * 0.12f, k, om_mix(bg, 0, 150));
    for (int j = -r - 1; j <= r + 1; j++) for (int i = -r - 1; i <= r + 1; i++) {
        float d = sqrtf((float)(i * i + j * j)), g = (float)j / k;
        if (d > k + 1) {
            float a = cover(fabsf(d - (R - w * 0.5f)) - w * 0.5f);
            if (a <= 0) continue;
            float t = atan2f((float)i, (float)-j), s = (hi - t) * d, u = (t - lo) * d;
            if (fabsf(t) > 0.75f * pi) continue;
            dot(x + i, y + j, track, a);
            dot(x + i, y + j, ring, a * (hi - lo < 0.02f ? 0 : cover(-s) * cover(-u)));
        } else {                                    /* rim lit from above, the top the other way round */
            float a = cover(d - k);
            int m = (int)(110.0f - 80.0f * g), n = (int)(48.0f + 14.0f * g);
            dot(x + i, y + j, om_mix(0, 0xffff, m < 8 ? 8 : m), a);
            dot(x + i, y + j, om_mix(0, 0xffff, n), cover(d - k * 0.85f));
            float along = (float)i * dx + (float)j * dy, off = fabsf((float)i * dy - (float)j * dx);
            if (along > k * 0.2f && along < k * 0.95f) dot(x + i, y + j, 0xffff, cover(off - R * 0.075f - 0.3f));
        }
    }
}
