/*
 * The audio thread: every millisecond, guitar in -> modules -> output and USB.
 * The codec sets the pace; without one the system timer does, so the USB sound
 * card keeps working.
 */
#include <rtthread.h>
#include <math.h>
#include <string.h>
#include "aic_core.h"
#include "om_engine.h"
#include "om_io.h"
#include "om_tuner.h"
#include "om_usb.h"

#define N OM_AUDIO_FRAMES
volatile uint8_t om_usb_mode = OM_USB_MIX, om_in_mode = OM_IN_LEFT, om_volume = 100;
static volatile float s_pl, s_pr, s_po;
static volatile uint32_t s_blocks;
static volatile int s_codec;

static inline int32_t to32(float v) { return v >= 1.0f ? 0x7fffffff : v <= -1.0f ? -0x7fffffff : (int32_t)(v * 2147483520.0f); }
static float peak(const float *x, float p) { for (int i = 0; i < N; i++) { float a = fabsf(x[i]); if (a > p) p = a; } return p; }

static void audio_thread(void *arg)
{
    static float l[N], r[N], ul[N], ur[N], bl[N], br[N];
    rt_tick_t tick;
    float dl = 0, dr = 0, vol = 0;
    int warm = 0;
    (void)arg;
    s_codec = om_codec_start() == 0;
    tick = rt_tick_get();
    for (;;) {
        int32_t *in = RT_NULL, *out = RT_NULL;
        if (s_codec && om_codec_wait()) {
            rt_kprintf("[openmosaic] codec stopped, using the internal clock\n");
            om_codec_mute(1); s_codec = 0; tick = rt_tick_get();
        }
        if (s_codec) {
            om_codec_block(&in, &out);
            for (int i = 0; i < N; i++) { l[i] = in[2 * i] * (1.0f / 2147483648.0f); r[i] = in[2 * i + 1] * (1.0f / 2147483648.0f); }
        } else {
            rt_thread_delay_until(&tick, 1);
            memset(l, 0, sizeof l); memset(r, 0, sizeof r);
        }
        for (int i = 0; i < N; i++) {           /* 5 Hz high-pass: the codec adds a small DC offset */
            dl += 0.00065f * (l[i] - dl); dr += 0.00065f * (r[i] - dr);
            l[i] -= dl; r[i] -= dr;
        }
        s_pl = peak(l, s_pl); s_pr = peak(r, s_pr);
        switch (om_in_mode) {
        case OM_IN_LEFT:  memcpy(r, l, sizeof r); break;
        case OM_IN_RIGHT: memcpy(l, r, sizeof l); break;
        case OM_IN_SUM:   for (int i = 0; i < N; i++) l[i] = r[i] = l[i] + r[i]; break;
        case OM_IN_OFF:   memset(l, 0, sizeof l); memset(r, 0, sizeof r); break;
        default: break;
        }
        if (om_tuner_on) om_tuner_feed(l, r, N);
        int usb = om_usb_audio_read(ul, ur, N), fx = om_usb_mode == OM_USB_FX;
        if (usb && fx) for (int i = 0; i < N; i++) { l[i] += ul[i]; r[i] += ur[i]; }
        int bt = om_bt_audio_read(bl, br, N), bfx = om_bt_mode == OM_BT_FX;
        if (bt && bfx) for (int i = 0; i < N; i++) { l[i] += bl[i]; r[i] += br[i]; }
        om_engine_process(l, r, N);
        om_usb_audio_write(l, r, N);
        if (usb && !fx) for (int i = 0; i < N; i++) { l[i] += ul[i]; r[i] += ur[i]; }
        if (bt && !bfx) for (int i = 0; i < N; i++) { l[i] += bl[i]; r[i] += br[i]; }
        /* master volume, last of all: 100 = unchanged, 50 = -12 dB, no steps audible */
        float want = om_tuner_on ? 0 : om_volume * 0.01f; want *= want;
        for (int i = 0; i < N; i++) { vol += 0.002f * (want - vol); l[i] *= vol; r[i] *= vol; }
        if (want == 0 && vol < 1e-5f) vol = 0;
        s_po = peak(r, peak(l, s_po));
        if (s_codec) {
            for (int i = 0; i < N; i++) { out[2 * i] = to32(l[i]); out[2 * i + 1] = to32(r[i]); }
            om_codec_done(out);
            if (warm < 200 && ++warm == 200) om_codec_mute(0);     /* let the inputs settle first */
        }
        s_blocks++;
    }
}

void om_audio_get_stats(om_audio_stats_t *s)
{
    s->codec = s_codec; s->in_l = s_pl; s->in_r = s_pr; s->out = s_po;
    s->blocks = s_blocks; s->late = om_codec_late;
    s_pl = s_pr = s_po = 0;
}

void om_audio_start(void)
{
    /* above everything but interrupts; big stack for ported plugins */
    rt_thread_t t = rt_thread_create("om_audio", audio_thread, RT_NULL, 16384, 3, 10);
    if (t) rt_thread_startup(t);
}
