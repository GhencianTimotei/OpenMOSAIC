/*
 * Bluetooth chip on UART5, 3 Mbaud, PE.4/PE.5.
 * DMA writes everything it sends into a ring; a thread picks the frames out and
 * hands the sound to om_bt_stream.c, where the audio thread takes it.
 */
#include <rtthread.h>
#include <rtdevice.h>
#include <string.h>
#include "aic_core.h"
#include "aic_hal_clk.h"
#include "aic_hal_reset.h"
#include "aic_hal_uart.h"
#include "aic_dma_id.h"
#include "hal_dma.h"
#include "om_bt_frame.h"
#include "om_bt_stream.h"
#include "om_io.h"
#include "om_midi.h"
#include "om_remote.h"

#define PORT 5
#define BAUD 3000000
#define REG(o) (*(volatile uint32_t *)(UART5_BASE + (o)))
#define RING   16384                    /* 90 ms at full speed */
#define PERIOD (RING / 2)               /* each one costs a DMA descriptor; there are only 24, and the flash chip needs some */
#define DMA_CH_SINK(c) (*(volatile uint32_t *)((c)->base + 0x14))

volatile uint8_t om_bt_mode = OM_BT_OFF, om_bt_volume = 100;
static usart_handle_t s_uart;
static struct aic_dma_chan *s_dma;
static uint8_t *s_buf;
static uint32_t s_rd, s_seen;           /* read position; DMA position at the last look */
static om_bt_rx_t *s_rx;
static volatile int s_version = -1, s_on = -1, s_stop;
static volatile uint32_t s_count[6], s_last_audio;
static volatile uint8_t s_msg[8], s_msg_n;
static char s_name[24];
static om_midi_t s_midi;
static uint8_t s_last_midi[16], s_last_midi_n; static uint32_t s_midi_msgs;

static void send(const uint8_t *d, int n)
{
    uint8_t f[24];
    n = om_bt_msg(f, d, n);
    for (int i = 0; i < n; i++) hal_usart_putchar(s_uart, f[i]);
}

/* Answers to an app, as plain MIDI bytes. Measured with a Mac: 60 bytes every
 * 10 ms arrive complete, every 6 ms a few get lost. What the chip holds back, it
 * passes on only when more comes, especially after an app broke off; so while an
 * app is there, the pauses are filled with "active sensing". Not more often: a
 * filler every 10 ms stopped it altogether. */
#define TX_N       60
#define TX_MS      10
#define FILL_MS    30
static uint32_t s_tx_bytes, s_asks;
static volatile uint32_t s_app;         /* when the app was last heard, 0 = never */
static om_midi_handler_t s_sysex;
static void sysex(const om_midi_msg_t *m, void *user)
{
    if (m->type == OM_MIDI_REMOTE) s_app = m->payload_len > 1 && m->payload[0] == 0x03 && m->payload[1] == 2 ? 0 : rt_tick_get() | 1;   /* 03 02: goodbye */
    s_sysex(m, user);
}
static void send_midi(uint32_t now)
{
    static uint32_t last;
    uint8_t p[TX_N / 3 * 4], d[TX_N], f[TX_N + 8];
    int n = 0;
    if (now - last < TX_MS) return;
    unsigned got = om_remote_take(p, sizeof p, 1);
    for (unsigned i = 0; i < got; i += 4) for (int k = 0; k < (p[i] == 4 ? 3 : p[i] - 4); k++) d[n++] = p[i + 1 + k];
    if (!n) {
        if (!s_app || now - s_app > 3000 || now - last < FILL_MS) return;
        d[n++] = 0xFE;
    }
    last = now;
    n = om_bt_pack(f, OM_BT_MIDI, d, n);
    s_tx_bytes += (uint32_t)n;
    for (int i = 0; i < n; i++) hal_usart_putchar(s_uart, f[i]);
}

static int port_open(void)
{
    struct dma_slave_config c = { .direction = DMA_DEV_TO_MEM, .src_addr = UART5_BASE, .src_addr_width = DMA_SLAVE_BUSWIDTH_1_BYTE,
                                  .src_maxburst = 1, .dst_maxburst = 1, .slave_id = DMA_ID_UART5 };
    s_rx = rt_calloc(1, sizeof *s_rx);
    s_buf = aicos_malloc_align(MEM_DEFAULT, RING, 64);
    if (!s_rx || !s_buf || om_bts_init()) return -1;
    hal_clk_set_freq(CLK_UART0 + PORT, 48000000);
    hal_clk_enable(CLK_UART0 + PORT);
    hal_reset_assert(RESET_UART0 + PORT);
    rt_thread_mdelay(10);
    hal_reset_deassert(RESET_UART0 + PORT);
    s_uart = hal_usart_initialize(PORT, NULL, NULL);
    if (hal_usart_config(s_uart, BAUD, USART_MODE_ASYNCHRONOUS, USART_PARITY_NONE, USART_STOP_BITS_1, USART_DATA_BITS_8, 0)) return -1;
    s_dma = hal_request_dma_chan();
    if (!s_dma) return -1;
    c.dst_addr = (unsigned long)s_buf;
    REG(0x88) = 0xE5;                           /* DMA request setup, as stock */
    hal_dma_chan_config(s_dma, &c);
    if (hal_dma_chan_prep_cyclic(s_dma, (unsigned long)s_buf, RING, PERIOD, DMA_DEV_TO_MEM)) return -1;
    REG(0xA4) |= 0x80;                          /* let the serial port drive the DMA */
    hal_dma_chan_start(s_dma);
    return 0;
}

static void seen_midi(const uint8_t *d, unsigned n)
{
    s_last_midi_n = (uint8_t)(n < sizeof s_last_midi ? n : sizeof s_last_midi);
    memcpy(s_last_midi, d, s_last_midi_n);
}

static void frame(void)
{
    const om_bt_rx_t *r = s_rx;
    s_count[r->type < 6 ? r->type : 0]++;
    if (r->type == OM_BT_AUDIO || r->type == OM_BT_AUDIO_MONO) {
        if (!r->len) return;
        s_last_audio = rt_tick_get();
        if (om_bt_mode != OM_BT_OFF) om_bts_push(r->data, r->len, r->type == OM_BT_AUDIO_MONO);
    } else if (r->type == OM_BT_MIDI) {
        seen_midi(r->data, r->len);
        om_midi_feed_raw(&s_midi, r->data, r->len);
    } else if (r->type == OM_BT_MSG && r->len) {
        if (om_midi_feed_packets(&s_midi, r->data, r->len)) { seen_midi(r->data, r->len); return; }
        if (r->data[0] == 0x13 && r->len >= 3) {
            int n = r->data[2] < sizeof s_name - 1 ? r->data[2] : (int)sizeof s_name - 1;
            if (n > r->len - 3) n = r->len - 3;
            memcpy(s_name, r->data + 3, n); s_name[n] = 0;
            s_version = r->data[1];
            return;
        }
        s_msg_n = r->len < 8 ? r->len : 8;
        for (int i = 0; i < s_msg_n; i++) s_msg[i] = r->data[i];
        if (r->data[0] == 0x14 && r->len > 1 && !r->data[1]) { om_midi_reset(&s_midi); om_remote_reset(1); }     /* phone gone */
        rt_kprintf("[openmosaic] bluetooth:");
        for (int i = 0; i < r->len && i < 16; i++) rt_kprintf(" %02x", r->data[i]);
        rt_kprintf("\n");
    }
}

/* Reads up to where the DMA was at the previous look: by then those bytes have
 * surely reached the memory. */
static void poll(void)
{
    uint32_t now = (DMA_CH_SINK(s_dma) - (uint32_t)s_buf) % RING, end = s_seen;
    s_seen = now;
    while (s_rd != end) {
        uint32_t stop = end > s_rd ? end : RING, a = s_rd & ~63u;
        aicos_dcache_invalid_range((unsigned long *)(s_buf + a), ((stop + 63) & ~63u) - a);
        for (; s_rd < stop; s_rd++) if (om_bt_rx(s_rx, s_buf[s_rd])) frame();
        if (s_rd == RING) s_rd = 0;
    }
}

/* As stock does: the chip starts together with the pedal, and stays off until it
 * is surely up. Switched off and on right after its start, it accepted
 * Bluetooth LE connections but never answered on them, until the next start. */
#define START_MS 4000
static void hold_off(void)
{
    uint32_t t0 = rt_tick_get(), last = 0;
    send((const uint8_t[]){ 0x03, 0x02 }, 2);           /* stereo */
    while (rt_tick_get() - t0 < START_MS) {
        poll();
        if (!last || rt_tick_get() - last >= 500) { last = rt_tick_get() | 1; send((const uint8_t[]){ 0x02, 0 }, 2); }
        rt_thread_mdelay(10);
    }
}

static void bt_thread(void *arg)
{
    uint32_t asked = 0;
    (void)arg;
    if (port_open()) { rt_kprintf("[openmosaic] bluetooth: start failed\n"); return; }
    hold_off();
    for (;;) {
        uint32_t now = rt_tick_get();
        poll();
        if (s_version < 0) {                    /* until it answers */
            /* If only the pedal restarted, the chip may still hold what an app did not take.
             * It works that off only as more comes: ask quickly then. */
            static uint32_t first;
            if (!first) first = now | 1;
            if (!asked || now - asked >= (now - first < 2500 ? 1000u : 20u)) { asked = now | 1; s_asks++; send((const uint8_t[]){ 0x12 }, 1); }
        } else {
            int on = om_bt_mode != OM_BT_OFF && !s_stop;
            if (s_on < 0) {
                rt_kprintf("[openmosaic] bluetooth chip \"%s\" version %d\n", s_name, s_version);
                send((const uint8_t[]){ 0x03, 0x02 }, 2);       /* again, in case it was not up yet */
                s_on = 0;
            }
            if (on != s_on) { send((const uint8_t[]){ 0x02, (uint8_t)on }, 2); s_on = on; om_bts_flush(); om_midi_reset(&s_midi); om_remote_reset(1); }
            if (s_on > 0) send_midi(now);
        }
        rt_thread_mdelay(s_on > 0 ? 2 : 10);
    }
}

static om_midi_channel_t s_channel;
static void channel(uint8_t st, uint8_t d1, uint8_t d2) { s_midi_msgs++; if (s_channel) s_channel(st, d1, d2); }

void om_bt_start(om_midi_handler_t h, om_midi_channel_t ch)
{
    s_sysex = h;
    om_midi_init(&s_midi, sysex, &s_midi);
    s_midi.wireless = 1; s_midi.channel = channel; s_channel = ch;
    rt_thread_t t = rt_thread_create("om_bt", bt_thread, RT_NULL, 3072, 6, 10);
    if (t) rt_thread_startup(t);
}
void om_bt_stop(void) { s_stop = 1; }

om_bt_state_t om_bt_state(void)
{
    if (s_version < 0) return OM_BT_NONE;
    if (s_on <= 0) return OM_BT_IS_OFF;
    if (s_count[OM_BT_AUDIO] + s_count[OM_BT_AUDIO_MONO] && rt_tick_get() - s_last_audio < 500) return OM_BT_PLAYING;
    return s_msg_n > 1 && s_msg[0] == 0x14 && s_msg[1] ? OM_BT_CONNECTED : OM_BT_WAITING;
}

int om_bt_audio_read(float *l, float *r, int n)
{
    static float vol;
    float want = om_bt_volume * 0.01f;
    if (s_on < 0 || !om_bts_pull(l, r, n)) return 0;
    want *= want;
    for (int i = 0; i < n; i++) { vol += 0.002f * (want - vol); l[i] *= vol; r[i] *= vol; }
    return 1;
}

void om_bt_print(void)
{
    static const char *const N[] = { "no chip", "off", "waiting", "connected", "playing" };
    om_bts_stats_t s;
    om_bts_stats(&s);
    rt_kprintf("bluetooth %s, mode %d volume %d, chip \"%s\" version %d\n", N[om_bt_state()], om_bt_mode, om_bt_volume, s_name, s_version);
    rt_kprintf("frames audio %d mono %d midi %d messages %d other %d bad %d, last message", s_count[1], s_count[5], s_count[2], s_count[3], s_count[0] + s_count[4], s_rx ? s_rx->bad : 0);
    for (int i = 0; i < s_msg_n; i++) rt_kprintf(" %02x", s_msg[i]);
    rt_kprintf("\nasked %d, sent %d bytes, midi messages %d, last bytes", s_asks, s_tx_bytes, s_midi_msgs);
    for (int i = 0; i < s_last_midi_n; i++) rt_kprintf(" %02x", s_last_midi[i]);
    rt_kprintf("\nsound %d, buffer %d of %d, steering %d ppm, samples %d, dropped %d, gaps %d\n", s.playing, s.level, OM_BTS_TARGET, s.ppm, s.frames, s.dropped, s.gaps);
}
