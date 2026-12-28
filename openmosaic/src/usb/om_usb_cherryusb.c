/*
 * OpenMOSAIC — CherryUSB device registration for the D13x (aic DCD).
 * Compiled only when OM_USE_CHERRYUSB is defined (i.e. CherryUSB device +
 * the AIC controller are enabled in the build config).
 *
 * Registers the stock descriptors (one byte differs, see om_usb_desc.h) and binds the five composite
 * interfaces + endpoints: UAC1 audio (OUT 0x02 iso, feedback 0x82, IN 0x81)
 * and USB-MIDI (bulk OUT 0x03, IN 0x83). Audio passes through FIFOs to
 * and from the audio thread (src/io/om_audio.c); MIDI OUT bytes go to the
 * Nanocore control parser.
 */
#ifdef OM_USE_CHERRYUSB

#include <rtthread.h>
#include "aic_core.h"
#include "usbd_core.h"
#include "usbd_audio.h"
#include "om_usb.h"
#include "src/usb/om_usb_desc.h"
#include "om_usb_config.h"
#include "om_console.h"
#include "om_remote.h"
#include <rthw.h>
#include <string.h>

/* endpoint addresses (from the stock descriptors) */
#define EP_AUDIO_OUT   0x02   /* host -> device, iso            */
#define EP_AUDIO_FB    0x82   /* feedback, iso                  */
#define EP_AUDIO_IN    0x81   /* device -> host, iso            */
#define EP_MIDI_OUT    0x03   /* host -> device, bulk           */
#define EP_MIDI_IN     0x83   /* device -> host, bulk           */

#define AUDIO_OUT_MPS    196   /* wMaxPacketSize of EP 0x02 / 0x81 */
#define AUDIO_BUF_BYTES  512
#define MIDI_BUF_BYTES   64

static USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX uint8_t s_audio_out[AUDIO_BUF_BYTES];
static USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX uint8_t s_audio_in[AUDIO_BUF_BYTES];
static USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX uint8_t s_midi_out[MIDI_BUF_BYTES];
static volatile int s_out_open, s_in_open;    /* host selected alt 1 on IF1 / IF2 */

/* Two FIFOs between the USB interrupt and the audio thread, one writer and one
 * reader each. The computer's clock and the pedal's differ slightly: playback
 * is regulated by asking for a little more or less (feedback endpoint),
 * recording by sending 47 or 49 frames now and then. */
#define FIFO_FRAMES 1024                      /* power of two                */
#define TARGET      144                       /* frames kept waiting: 3 ms   */
typedef struct { int16_t d[FIFO_FRAMES * 2]; volatile uint32_t w, r; volatile int run; } fifo_t;
static fifo_t s_play, s_rec;
static volatile int s_starved;
static float  s_level = TARGET;               /* smoothed playback fill      */

/* Sample-rate feedback, UAC1 full speed: 10.14 fixed point samples per frame. */
#define FB_48K (48u << 14)
static USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX uint8_t s_fb[CONFIG_USB_ALIGN_SIZE] = {
    FB_48K & 0xff, (FB_48K >> 8) & 0xff, (FB_48K >> 16) & 0xff };

/* OM-DEBUG: stream anomalies as {tick ms, tag<<24 | value}; read with the shell. */
volatile uint32_t om_au_ev[64 * 2], om_au_n, om_au_out, om_au_in, om_au_fb, om_au_fbx;
static uint32_t s_fo, s_fi, s_ff;
static uint32_t s_drops; static volatile uint32_t s_fbv = FB_48K;
static void au_ev(uint32_t tag, uint32_t v)
{
    uint32_t n = om_au_n++ & 63;
    om_au_ev[2 * n] = rt_tick_get();
    om_au_ev[2 * n + 1] = (tag << 24) | (v & 0xffffff);
}
static uint32_t usb_frame(void) { return (*(volatile uint32_t *)0x10200208 >> 8) & 0x7ff; }
static void au_frame(uint32_t tag, uint32_t *last)
{
    uint32_t f = usb_frame(), d = (f - *last) & 0x7ff;
    uint32_t now = (uint32_t)aic_get_time_us();
    static uint32_t t_o, t_i;
    uint32_t *t = tag == 1 ? &t_o : &t_i;
    if (tag == 1 && d > 1 && d < 64) s_drops += d - 1;   /* larger = stream (re)start */
    if (d != 1) { au_ev(tag, d); if (tag == 1) { au_ev(7, now - *t); au_ev(6, (f - s_ff) & 0x7ff); au_ev(8, now - t_i); } }
    else if (now - *t > 1150 || now - *t < 850) au_ev(8 + tag, now - *t);
    *t = now;
    *last = f;
}

/* ---- playback: host OUT -> FIFO -> audio thread -------------------------- */
static void audio_out_cb(uint8_t ep, uint32_t nbytes)
{
    (void)ep;
    const int16_t *pcm = (const int16_t *)s_audio_out;
    uint32_t n = nbytes / 4;
    om_au_out++; au_frame(1, &s_fo);
    if (s_starved) { s_starved = 0; s_drops++; au_ev(13, n); }   /* ran dry, and it was not the end */
    if (nbytes < 188 || nbytes > 196) au_ev(2, nbytes);
    if (s_play.w - s_play.r + n <= FIFO_FRAMES) {
        for (uint32_t i = 0; i < n; i++) {
            uint32_t k = (s_play.w + i) & (FIFO_FRAMES - 1);
            s_play.d[2 * k] = pcm[2 * i]; s_play.d[2 * k + 1] = pcm[2 * i + 1];
        }
        s_play.w += n;
    } else au_ev(12, n);
    if (s_out_open)
        usbd_ep_start_read(EP_AUDIO_OUT, s_audio_out, AUDIO_OUT_MPS);
}

int om_usb_audio_read(float *l, float *r, uint32_t n)
{
    uint32_t fill = s_play.w - s_play.r;
    if (!s_out_open) { s_play.r = s_play.w; s_play.run = 0; return 0; }
    if (!s_play.run) {
        if (fill < TARGET + n) return 0;
        s_play.run = 1; s_level = fill;
    }
    if (fill < n) { s_play.run = 0; s_starved = 1; return 0; }
    for (uint32_t i = 0; i < n; i++) {
        uint32_t k = (s_play.r + i) & (FIFO_FRAMES - 1);
        l[i] = s_play.d[2 * k] * (1.0f / 32768.0f); r[i] = s_play.d[2 * k + 1] * (1.0f / 32768.0f);
    }
    s_play.r += n;
    s_level += 0.01f * ((float)fill - s_level);
    float e = ((float)(TARGET + n / 2) - s_level) * (1.0f / 512.0f);
    e = e > 0.25f ? 0.25f : e < -0.25f ? -0.25f : e;
    s_fbv = (uint32_t)((48.0f + e) * 16384.0f);
    return 1;
}

/* ---- recording: audio thread -> FIFO -> device IN, one packet per frame --- */
void om_usb_audio_write(const float *l, const float *r, uint32_t n)
{
    if (!s_in_open || s_rec.w - s_rec.r + n > FIFO_FRAMES) return;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t k = (s_rec.w + i) & (FIFO_FRAMES - 1);
        float a = l[i], b = r[i];
        a = a > 1.0f ? 1.0f : a < -1.0f ? -1.0f : a; b = b > 1.0f ? 1.0f : b < -1.0f ? -1.0f : b;
        s_rec.d[2 * k] = (int16_t)(a * 32767.0f); s_rec.d[2 * k + 1] = (int16_t)(b * 32767.0f);
    }
    s_rec.w += n;
}

static void send_in(void)
{
    int16_t *out = (int16_t *)s_audio_in;
    uint32_t fill = s_rec.w - s_rec.r, n = 48;
    if (!s_rec.run && fill >= TARGET) s_rec.run = 1;
    if (s_rec.run) n = fill > TARGET + 72 ? 49 : fill < TARGET - 72 ? 47 : 48;
    if (s_rec.run && fill < n) { s_rec.run = 0; n = 48; au_ev(3, fill); }
    for (uint32_t i = 0; i < n; i++) {
        uint32_t k = (s_rec.r + i) & (FIFO_FRAMES - 1);
        out[2 * i] = s_rec.run ? s_rec.d[2 * k] : 0; out[2 * i + 1] = s_rec.run ? s_rec.d[2 * k + 1] : 0;
    }
    if (s_rec.run) s_rec.r += n;
    usbd_ep_start_write(EP_AUDIO_IN, s_audio_in, n * 4);
}

static void audio_in_cb(uint8_t ep, uint32_t nbytes)
{
    (void)ep; (void)nbytes;
    om_au_in++; au_frame(4, &s_fi);
    if (s_in_open) send_in();
}

static void audio_fb_cb(uint8_t ep, uint32_t nbytes)
{
    (void)ep; (void)nbytes;
    { uint32_t f = usb_frame(), d = (f - s_ff) & 0x7ff; s_ff = f;
      om_au_fb++; if (d != 2) { om_au_fbx++; au_ev(10, d); } }   /* polled every 2 frames */
    s_fb[0] = s_fbv; s_fb[1] = s_fbv >> 8; s_fb[2] = s_fbv >> 16;
    if (s_out_open) usbd_ep_start_write(EP_AUDIO_FB, s_fb, 3);
}

static volatile uint8_t s_running, s_debug, s_debug_want;
static void serial_reset(void);
void om_usb_stop(void)
{
    if (!s_running) return;
    s_running = 0;
    s_out_open = s_in_open = 0;
    usbd_deinitialize();
}

void om_usb_get_stats(om_usb_stats_t *st)
{
    st->out_open = s_out_open;
    st->in_open  = s_in_open;
    st->drops    = s_drops;
}

/* ---- MIDI: host OUT -> Nanocore parser ---------------------------------- */
static void midi_out_cb(uint8_t ep, uint32_t nbytes)
{
    om_usb_on_midi_out(s_midi_out, nbytes);
    usbd_ep_start_read(EP_MIDI_OUT, s_midi_out, sizeof(s_midi_out));
}
static USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX uint8_t s_midi_in[MIDI_BUF_BYTES];
static volatile uint8_t s_midi_ready, s_midi_busy;
void om_remote_kick(void)
{
    rt_base_t l = rt_hw_interrupt_disable();
    if (s_midi_ready && !s_midi_busy && s_running) {
        /* 60, never a full packet: that would need an empty one after it */
        uint32_t n = om_remote_take(s_midi_in, 60, 0);
        if (n) s_midi_busy = usbd_ep_start_write(EP_MIDI_IN, s_midi_in, n) == 0;
    }
    rt_hw_interrupt_enable(l);
}
static void midi_reset(void) { s_midi_ready = s_midi_busy = 0; om_remote_reset(0); }
static void midi_in_cb(uint8_t ep, uint32_t nbytes) { (void)ep; (void)nbytes; s_midi_busy = 0; om_remote_kick(); }

/* ---- serial port for debugging (CDC) -------------------------------------- */
static USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX uint8_t s_ser_out[64], s_ser_in[64];
static volatile uint8_t s_ser_dtr, s_ser_open, s_ser_busy;      /* open follows dtr a little later */
static struct rt_semaphore s_debug_sem;
static uint8_t s_line[8] = { 0x00, 0xc2, 0x01, 0, 0, 0, 8 };        /* 115200 8N1, means nothing here */

void om_usb_serial_kick(void)
{
    rt_base_t l = rt_hw_interrupt_disable();
    if (s_ser_open && !s_ser_busy && s_running) {
        /* 63, never a full packet: that would need an empty one after it */
        uint32_t n = om_console_take(s_ser_in, 63);
        if (n) s_ser_busy = usbd_ep_start_write(OM_CDC_IN, s_ser_in, n) == 0;
    }
    rt_hw_interrupt_enable(l);
}
static void serial_reset(void) { s_ser_dtr = s_ser_open = s_ser_busy = 0; }
static void ser_in_cb(uint8_t ep, uint32_t nbytes) { (void)ep; (void)nbytes; s_ser_busy = 0; om_usb_serial_kick(); }
static void ser_out_cb(uint8_t ep, uint32_t nbytes)
{
    (void)ep;
    om_console_input(s_ser_out, nbytes);
    usbd_ep_start_read(OM_CDC_OUT, s_ser_out, sizeof s_ser_out);
}
static int ser_request(struct usb_setup_packet *setup, uint8_t **data, uint32_t *len)
{
    switch (setup->bRequest) {
    case 0x20: if (setup->wLength >= 7) memcpy(s_line, *data, 7); return 0;     /* set line coding */
    case 0x21: memcpy(*data, s_line, 7); *len = 7; return 0;                    /* get line coding */
    case 0x22:                                                                  /* DTR = a program opened the port */
        s_ser_dtr = setup->wValue & 1;
        if (s_ser_dtr) rt_sem_release(&s_debug_sem); else s_ser_open = 0;
        return 0;
    case 0x23: return 0;                                                        /* break */
    }
    return -1;
}
static struct usbd_interface if_ser_ctl = { .class_interface_handler = ser_request }, if_ser_data;
static struct usbd_endpoint ep_ser_out = { .ep_addr = OM_CDC_OUT, .ep_cb = ser_out_cb };
static struct usbd_endpoint ep_ser_in  = { .ep_addr = OM_CDC_IN,  .ep_cb = ser_in_cb  };

static struct usbd_interface if_ac, if_as_out, if_as_in, if_midi_ac, if_midi_ms;

static struct usbd_endpoint ep_audio_out = { .ep_addr = EP_AUDIO_OUT, .ep_cb = audio_out_cb };
static struct usbd_endpoint ep_audio_fb  = { .ep_addr = EP_AUDIO_FB,  .ep_cb = audio_fb_cb  };
static struct usbd_endpoint ep_audio_in  = { .ep_addr = EP_AUDIO_IN,  .ep_cb = audio_in_cb  };
static struct usbd_endpoint ep_midi_out  = { .ep_addr = EP_MIDI_OUT,  .ep_cb = midi_out_cb  };
static struct usbd_endpoint ep_midi_in   = { .ep_addr = EP_MIDI_IN,   .ep_cb = midi_in_cb   };

/* Called by the stack on bus events; arm OUT reads once configured. */
void usbd_event_handler(uint8_t event)
{
    if (event == USBD_EVENT_RESET || event == USBD_EVENT_DISCONNECTED) { serial_reset(); midi_reset(); }
    if (event == USBD_EVENT_CONFIGURED) {
        om_usb_set_configured(1);
        s_midi_busy = 0; s_midi_ready = 1;
        usbd_ep_start_read(EP_MIDI_OUT,  s_midi_out,  sizeof(s_midi_out));
        if (s_debug) usbd_ep_start_read(OM_CDC_OUT, s_ser_out, sizeof s_ser_out);
    }
}

/* The iso endpoints only exist while the host has selected alt setting 1. */
void usbd_audio_open(uint8_t intf)
{
    au_ev(5, intf);
    if (intf == 1) {
        s_starved = 0;
        s_out_open = 1;
        usbd_ep_start_read(EP_AUDIO_OUT, s_audio_out, AUDIO_OUT_MPS);
        usbd_ep_start_write(EP_AUDIO_FB, s_fb, 3);
    } else if (intf == 2) {
        s_rec.r = s_rec.w;
        s_rec.run = 0;
        s_in_open = 1;
        send_in();
    }
}

void usbd_audio_close(uint8_t intf)
{
    if (intf == 1)
        s_out_open = 0;
    else if (intf == 2)
        s_in_open = 0;
}

/* UAC1 class requests: feature units 2 (OUT) and 5 (IN), fixed 48 kHz. */
static struct audio_entity_info s_entities[] = {
    { .bEntityId = 2, .bDescriptorSubtype = AUDIO_CONTROL_FEATURE_UNIT, .ep = EP_AUDIO_OUT },
    { .bEntityId = 5, .bDescriptorSubtype = AUDIO_CONTROL_FEATURE_UNIT, .ep = EP_AUDIO_IN  },
};
#define N_ENTITIES (sizeof(s_entities) / sizeof(s_entities[0]))

uint32_t usbd_audio_get_sampling_freq(uint8_t ep) { (void)ep; return 48000; }

static int bring_up(void)
{
    static uint8_t desc[OM_USB_DESC_MAX];
    om_usb_config_build(desc, om_usb_descriptor, sizeof om_usb_descriptor, s_debug);
    usbd_desc_register(desc);
    usbd_add_interface(usbd_audio_init_intf(&if_ac, 0x0100, s_entities, N_ENTITIES));        /* IF0 AudioControl       */
    usbd_add_interface(usbd_audio_init_intf(&if_as_out, 0x0100, s_entities, N_ENTITIES));    /* IF1 AudioStreaming OUT */
    usbd_add_interface(usbd_audio_init_intf(&if_as_in, 0x0100, s_entities, N_ENTITIES));     /* IF2 AudioStreaming IN  */
    usbd_add_interface(&if_midi_ac);   /* IF3 MIDI AudioControl  */
    usbd_add_interface(&if_midi_ms);   /* IF4 MIDIStreaming      */
    usbd_add_endpoint(&ep_audio_out);
    usbd_add_endpoint(&ep_audio_fb);
    usbd_add_endpoint(&ep_audio_in);
    usbd_add_endpoint(&ep_midi_out);
    usbd_add_endpoint(&ep_midi_in);
    if (s_debug) {
        usbd_add_interface(&if_ser_ctl);              /* IF5 serial, control */
        usbd_add_interface(&if_ser_data);             /* IF6 serial, data    */
        usbd_add_endpoint(&ep_ser_out);
        usbd_add_endpoint(&ep_ser_in);
    }
    s_running = 1;
    return usbd_initialize();
}

/* The computer reads the layout only when a device appears. So: unplug (in
 * software), wait until it noticed, come back with the other one. */
static void debug_thread(void *arg)
{
    (void)arg;
    for (;;) {
        rt_sem_take(&s_debug_sem, RT_WAITING_FOREVER);
        if (s_ser_dtr && !s_ser_open) {         /* programs drop what arrives right after opening */
            rt_thread_mdelay(300);
            s_ser_open = s_ser_dtr;
            om_usb_serial_kick();
        }
        rt_thread_mdelay(100);                  /* let the MIDI message finish */
        if (s_debug == s_debug_want || !s_running) continue;
        rt_kprintf("[openmosaic] USB serial port %s\n", s_debug_want ? "on" : "off");
        s_out_open = s_in_open = 0;
        serial_reset(); midi_reset();
        usbd_deinitialize();
        rt_thread_mdelay(700);
        if (!s_running) continue;               /* switched off meanwhile */
        s_debug = s_debug_want;
        bring_up();
    }
}
void om_usb_debug(int on) { s_debug_want = on != 0; rt_sem_release(&s_debug_sem); }
int  om_usb_debug_on(void) { return s_debug; }

int om_usb_cherryusb_register(void)
{
    static rt_thread_t t;
    rt_sem_init(&s_debug_sem, "om_dbg", 0, RT_IPC_FLAG_FIFO);
    t = rt_thread_create("om_dbg", debug_thread, RT_NULL, 2048, 15, 10);
    if (t) rt_thread_startup(t);
    return bring_up();
}

#endif /* OM_USE_CHERRYUSB */
