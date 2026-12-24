/* Bluetooth: frames on the serial line, and phone audio with a clock that is
 * off and arrives in uneven lumps. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "om_bt_frame.h"
#include "om_bt_stream.h"
void test_audio_tick(void) {}
static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

static double s_ph; static double s_hz; static int s_silent;
static void phone(int frames)
{
    static uint8_t b[4 * 4096];
    for (int i = 0; i < frames; i++) {
        int v = s_silent ? 0 : (int)lrint(16000 * sin(2 * M_PI * s_ph)), w = -v;
        s_ph += s_hz / 44100; s_ph -= floor(s_ph);
        b[4 * i] = (uint8_t)v; b[4 * i + 1] = (uint8_t)(v >> 8); b[4 * i + 2] = (uint8_t)w; b[4 * i + 3] = (uint8_t)(w >> 8);
    }
    om_bts_push(b, (uint32_t)frames * 4, 0);
}
static float L[48], R[48];
/* seconds of playing; returns the level of everything that is not the tone, in dB */
static double run(double secs, double ppm, double *amp, int *silent)
{
    double due = 0, next = 0, a = 0, b = 0, e = 0, hz = 0;
    int blocks = (int)(secs * 1000), k = 0;
    static double y[48000];
    if (silent) *silent = 0;
    for (int m = 0; m < blocks; m++) {
        due += 44.1 * (1 + ppm * 1e-6);
        if (m >= next) { int n = (int)due; if (n > 4096) n = 4096; phone(n); due -= n; next = m + 5 + rand() % 35; }
        int on = om_bts_pull(L, R, 48);
        if (silent && !on) (*silent)++;
        for (int i = 0; i < 48; i++) {
            if (on && fabsf(L[i] + R[i]) > 1e-4f) e = 1e9;       /* left and right are opposite */
            if (m >= blocks - 20) y[k++] = on ? L[i] : 0;
        }
    }
    /* best fitting sine over 20 ms: long enough for the noise, too short for the slow steering */
    double best = 1e9;
    for (int s = -400; s <= 400; s++) {
        double f = s_hz * (1 + ppm * 1e-6 + s * 1e-6), ss = 0, cc = 0, r = 0;
        for (int i = 0; i < k; i++) { ss += y[i] * sin(2 * M_PI * f / 48000 * i); cc += y[i] * cos(2 * M_PI * f / 48000 * i); }
        a = 2 * ss / k; b = 2 * cc / k;
        for (int i = 0; i < k; i++) { double d = y[i] - a * sin(2 * M_PI * f / 48000 * i) - b * cos(2 * M_PI * f / 48000 * i); r += d * d; }
        if (r < best) { best = r; hz = hypot(a, b); }
    }
    *amp = hz;
    return e > 1e8 ? 0 : 10 * log10(best / k / (hz * hz / 2) + 1e-20);
}

int main(void)
{
    om_bts_stats_t st;
    double amp; int quiet;
    { /* frames */
        uint16_t c = 0xffff; static om_bt_rx_t r; uint8_t f[64], d[] = { 0x13, 2, 3, 'a', 'b', 'c' }; int ok = 0, n;
        for (const char *p = "123456789"; *p; p++) c = om_bt_crc(c, (uint8_t)*p);
        CHECK(c == 0x29b1, "crc %04x", c);
        n = om_bt_msg(f, (const uint8_t[]){ 0x12 }, 1);
        CHECK(n == 9 && f[7] == 0xa4 && f[8] == 0x1b, "the frame the chip answered to");
        n = om_bt_msg(f, d, 6);
        for (int i = 0; i < 9; i++) om_bt_rx(&r, 0);
        for (int i = 0; i < n; i++) ok += om_bt_rx(&r, f[i]);
        f[7] ^= 1; for (int i = 0; i < n; i++) ok += om_bt_rx(&r, f[i]);
        CHECK(ok == 1 && r.bad == 1 && r.len == 6 && r.data[3] == 'a', "frames %d bad %d", ok, r.bad);
    }
    CHECK(!om_bts_init(), "init");
    static const struct { double hz, ppm, max; } T[] = { { 1000, 0, -70 }, { 1000, 150, -70 }, { 100, -150, -70 }, { 5000, 100, -65 }, { 10000, -200, -60 }, { 15000, 50, -55 } };
    for (unsigned i = 0; i < sizeof T / sizeof T[0]; i++) {
        om_bts_flush(); for (int k = 0; k < 9; k++) om_bts_pull(L, R, 48);
        om_bts_stats(&st); uint32_t g = st.gaps;
        s_hz = T[i].hz;
        double db = run(120, T[i].ppm, &amp, &quiet);
        om_bts_stats(&st);
        printf("bt %5.0f Hz, phone %+4.0f ppm: level %.3f, rest %.0f dB, buffer %d, steering %+d ppm, silent %d ms\n", T[i].hz, T[i].ppm, amp, db, st.level, st.ppm, quiet);
        CHECK(db < T[i].max, "not clean");
        CHECK(fabs(amp / (16000 / 32768.0) - 1) < 0.03, "level");
        CHECK(st.gaps == g && !st.dropped && quiet < 130, "gaps %d dropped %d", st.gaps - g, st.dropped);
        CHECK(abs(st.level - OM_BTS_TARGET) < 1500, "buffer drifts: %d", st.level);
    }
    /* phone stops and starts again: no clicks, one gap */
    om_bts_stats(&st); uint32_t g = st.gaps; float last = 0, step = 0; int on = 1;
    s_hz = 100;
    for (int m = 0; m < 2000; m++) {
        if ((m < 500 || m > 1000) && m % 20 == 0) phone(882);
        on = om_bts_pull(L, R, 48);
        for (int i = 0; i < 48; i++) { float v = on ? L[i] : 0; if (m > 120 && fabsf(v - last) > step) step = fabsf(v - last); last = v; }
    }
    om_bts_stats(&st);
    CHECK(on && st.gaps == g + 1, "restart: on %d gaps %d", on, st.gaps - g);
    CHECK(step < 0.03f, "click %.3f", step);
    /* a jam: everything comes at once, it must skip ahead instead of staying late */
    for (int i = 0; i < 4; i++) phone(3000);
    for (int m = 0; m < 300; m++) { if (m % 20 == 0) phone(882); om_bts_pull(L, R, 48); }
    om_bts_stats(&st); CHECK(st.level < 7000, "stays late: %d", st.level);
    printf("bt %s\n", fails ? "FAILED" : "ok");
    return fails != 0;
}
