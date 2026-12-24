/* OpenMOSAIC — Nanocore MIDI control protocol implementation. */
#include "om_midi.h"
#include "om_engine.h"
#include <string.h>

#define SYSEX_START 0xF0
#define SYSEX_END   0xF7
#define MFR_PROTO   0x7D

void om_midi_init(om_midi_t *s, om_midi_handler_t h, void *user)
{
    memset(s, 0, sizeof(*s));
    s->handler = h;
    s->user    = user;
}

static void dispatch(om_midi_t *s)
{
    /* s->buf holds F0 ... (without trailing F7); s->len = count incl F0 */
    const uint8_t *b = s->buf;
    uint8_t n = s->len;
    if (!s->handler || n < 3 || b[0] != SYSEX_START || b[1] != MFR_PROTO)
        return;

    om_midi_msg_t m;
    memset(&m, 0, sizeof(m));

    /* DFU namespace: F0 7D 'D' 'F' 'U' <op> */
    if (s->wireless && (b[2] == 'D' || b[2] == 'O')) return;
    if (n >= 6 && b[2] == 'D' && b[3] == 'F' && b[4] == 'U') {
        if (b[5] == 0x01) { m.type = OM_MIDI_ENTER_DFU; s->handler(&m, s->user); return; }
    }
    /* Debugging: F0 7D 'D' 'B' 'G' <0 or 1>, exactly */
    if (n == 6 && b[2] == 'D' && b[3] == 'B' && b[4] == 'G' && b[5] <= 1) {
        m.type = OM_MIDI_DEBUG; m.payload = &b[5]; m.payload_len = 1;
        s->handler(&m, s->user);
        return;
    }
    /* Nanocore namespace: F0 7D 'N' 'C' <cmd> <args...> */
    if (n >= 5 && b[2] == 'N' && b[3] == 'C') {
        m.nc_cmd      = b[4];
        m.payload     = (n > 5) ? &b[5] : NULL;
        m.payload_len = (n > 5) ? (uint8_t)(n - 5) : 0;
        m.type = (b[4] == 0x70) ? OM_MIDI_HEARTBEAT : OM_MIDI_NC_CMD;
        s->handler(&m, s->user);
        return;
    }
    if (n >= 5 && b[2] == 'O' && b[3] == 'M') {
        m.type = OM_MIDI_REMOTE; m.payload = &b[4]; m.payload_len = (uint8_t)(n - 4);
        s->handler(&m, s->user);
        return;
    }
    m.type = OM_MIDI_UNKNOWN_SYSEX;
    m.payload = &b[2];
    m.payload_len = (uint8_t)(n - 2);
    s->handler(&m, s->user);
}

static void push(om_midi_t *s, uint8_t byte)
{
    if (byte >= 0xF8) return;              /* clock and such may come anywhere */
    if (byte == SYSEX_START) {
        s->in_sysex = 1; s->len = 0;
        if (s->len < OM_SYSEX_MAX) s->buf[s->len++] = byte;
        return;
    }
    if (!s->in_sysex) return;              /* ignore non-SysEx for now */
    if (byte == SYSEX_END) {
        dispatch(s);
        s->in_sysex = 0; s->len = 0;
        return;
    }
    if (byte & 0x80) {                     /* unexpected status: abort */
        s->in_sysex = 0; s->len = 0;
        return;
    }
    if (s->len < OM_SYSEX_MAX) s->buf[s->len++] = byte;
    else { s->in_sysex = 0; s->len = 0; } /* overflow: drop */
}

void om_midi_feed_raw(om_midi_t *s, const uint8_t *data, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        uint8_t b = data[i];
        if (b >= 0xF8) continue;
        if (b >= 0x80) { s->status = b < 0xF0 ? b : 0; s->n_data = 0; }
        if (s->in_sysex || b >= 0xF0) { push(s, b); continue; }
        if (b >= 0x80 || !s->status) continue;
        s->data[s->n_data++] = b;
        int one = (s->status & 0xE0) == 0xC0;       /* program change, channel pressure */
        if (s->n_data < 2 - one) continue;
        s->n_data = 0;                              /* the status stays: running status */
        if (s->channel) s->channel(s->status, s->data[0], one ? 0 : s->data[1]);
    }
}
void om_midi_reset(om_midi_t *s) { s->in_sysex = s->len = s->status = s->n_data = 0; }

int om_midi_feed_packets(om_midi_t *s, const uint8_t *d, size_t n)
{
    int sx = s->in_sysex;
    if (!n || n & 3) return 0;
    for (size_t i = 0; i < n; i += 4) {
        uint8_t cin = d[i], b = d[i + 1];
        if (cin >= 8 && cin <= 14) { if (b >> 4 != cin || (d[i + 2] | d[i + 3]) & 0x80) return 0; }
        else if (cin == 4) { if (b != SYSEX_START && !sx) return 0; sx = 1; }
        else if (cin >= 5 && cin <= 7) {
            if (d[i + cin - 4] != SYSEX_END || (b != SYSEX_START && !sx)) return 0;
            sx = 0;
        }
        else if (cin != 15 || b < 0xF8) return 0;
    }
    for (size_t i = 0; i < n; i += 4) {
        if (d[i] < 8) om_midi_feed_usb(s, d + i);
        else if (d[i] < 15 && s->channel) s->channel(d[i + 1], d[i + 2], d[i + 3]);
    }
    return 1;
}

/* ---- remote control queue ------------------------------------------------ */
#define CTL_MAX 64
static om_midi_ctl_t s_ctl[CTL_MAX];
static uint32_t s_ctl_w, s_ctl_r;

void om_midi_post(uint8_t st, uint8_t d1, uint8_t d2, uint32_t ms)
{
    int cc = (st & 0xF0) == 0xB0;
    if (!cc && (st & 0xF0) != 0xC0) return;
    unsigned long l = om_port_lock();
    /* A turning knob: only its latest position matters, and it must not get lost. */
    if (cc && (d1 == OM_CC_VOLUME || (d1 >= OM_CC_KNOB && d1 < OM_CC_KNOB + OM_CC_KNOBS)))
        for (uint32_t i = s_ctl_w; i != s_ctl_r; i--) {
            om_midi_ctl_t *c = &s_ctl[(i - 1) % CTL_MAX];
            if ((c->status & 0xF0) == 0xC0) break;
            if (c->status == st && c->d1 == d1) { c->d2 = d2; om_port_unlock(l); return; }
        }
    if (s_ctl_w - s_ctl_r < CTL_MAX) s_ctl[s_ctl_w++ % CTL_MAX] = (om_midi_ctl_t){ st, d1, d2, ms };
    om_port_unlock(l);
}
int om_midi_take(om_midi_ctl_t *c)
{
    unsigned long l = om_port_lock();
    int got = s_ctl_w != s_ctl_r;
    if (got) *c = s_ctl[s_ctl_r++ % CTL_MAX];
    om_port_unlock(l);
    return got;
}

void om_midi_feed_usb(om_midi_t *s, const uint8_t pkt[4])
{
    /* USB-MIDI 1.0 event packet: byte0 = (cable<<4)|CIN. For SysEx the CIN
     * tells how many of the next 3 bytes are valid. */
    uint8_t cin = pkt[0] & 0x0F;
    switch (cin) {
    case 0x4:                       /* SysEx start or continue (3 bytes) */
        push(s, pkt[1]); push(s, pkt[2]); push(s, pkt[3]); break;
    case 0x5:                       /* single byte (SysEx end, 1 byte)   */
        push(s, pkt[1]); break;
    case 0x6:                       /* SysEx end, 2 bytes                */
        push(s, pkt[1]); push(s, pkt[2]); break;
    case 0x7:                       /* SysEx end, 3 bytes                */
        push(s, pkt[1]); push(s, pkt[2]); push(s, pkt[3]); break;
    default:
        /* Non-SysEx (notes, CC, ...) — not part of the control protocol. */
        break;
    }
}
