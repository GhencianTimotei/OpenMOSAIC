/* USB layout with and without the serial port, and the SysEx commands. */
#include <stdio.h>
#include <string.h>
#include "om_midi.h"
#include "om_usb_config.h"
#include "../src/usb/om_usb_desc.h"
void test_audio_tick(void) {}
static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)
static void layout(int serial)
{
    static uint8_t d[OM_USB_DESC_MAX]; unsigned n = om_usb_config_build(d, om_usb_descriptor, sizeof om_usb_descriptor, serial), p = 18, e, eps = 0; uint32_t ifs = 0, seen = 0;
    CHECK(n <= sizeof d, "too long"); e = 18 + (d[20] | d[21] << 8);
    if (!serial) CHECK(n == sizeof om_usb_descriptor && !memcmp(d, om_usb_descriptor, n), "changed without debugging");
    for (; p < e; p += d[p]) {
        if (!d[p]) { CHECK(0, "length 0 at %u", p); return; }
        if (d[p + 1] == 4) ifs |= 1u << d[p + 2];
        if (d[p + 1] == 5) { uint32_t b = 1u << (d[p + 2] & 15) << (d[p + 2] & 0x80 ? 16 : 0); CHECK(!(seen & b), "endpoint %02x twice", d[p + 2]); seen |= b; eps++; CHECK((d[p + 2] & 15) >= 1 && (d[p + 2] & 15) <= 4, "endpoint %02x does not exist", d[p + 2]); }
    }
    CHECK(p == e, "configuration ends at %u, not %u", p, e); CHECK(ifs == (1u << d[22]) - 1, "interfaces %x, says %d", ifs, d[22]);
    CHECK(eps == (serial ? 7 : 5), "%u endpoints", eps); CHECK(d[p] == 4 && d[p + 1] == 3, "strings follow");
}
static int type, val;
static void h(const om_midi_msg_t *m, void *u) { (void)u; type = m->type; val = m->payload ? m->payload[0] : -1; }
static int sx(const char *b, int n) { om_midi_t s; om_midi_init(&s, h, 0); type = 0; val = -1; om_midi_feed_raw(&s, (const uint8_t *)b, (size_t)n); return type; }
static char got[256];
static void ch(uint8_t s, uint8_t a, uint8_t b) { char t[16]; snprintf(t, sizeof t, "%02x.%02x.%02x ", s, a, b); strncat(got, t, sizeof got - strlen(got) - 1); }
static const char *raw(om_midi_t *s, const char *b, int n) { got[0] = 0; om_midi_feed_raw(s, (const uint8_t *)b, (size_t)n); return got; }
static int pk(om_midi_t *s, const char *b, int n) { got[0] = 0; type = 0; return om_midi_feed_packets(s, (const uint8_t *)b, (size_t)n); }
#define IS(a, b) CHECK(!strcmp(a, b), "got '%s'", got)
static void wireless(void)
{
    om_midi_t s; om_midi_ctl_t c; om_midi_init(&s, h, 0); s.channel = ch; s.wireless = 1;
    IS(raw(&s, "\xb0\x14\x7f", 3), "b0.14.7f "); IS(raw(&s, "\x15\x00\xf8\x16\xfe\x01", 6), "b0.15.00 b0.16.01 ");      /* running status, clock in between */
    IS(raw(&s, "\xc2\x05\x06", 3), "c2.05.00 c2.06.00 "); IS(raw(&s, "\xe0\x01", 2), ""); IS(raw(&s, "\x02", 1), "e0.01.02 ");         /* split over frames */
    type = 0; IS(raw(&s, "\xf0\x7dNC\xf8\x70\xf7\x01\x02", 9), ""); CHECK(type == OM_MIDI_HEARTBEAT, "SysEx with clock"); IS(raw(&s, "\x90\x40\x7f", 3), "90.40.7f ");
    type = 0; IS(raw(&s, "\xf0\x7dNC\xb1\x14\x01", 7), "b1.14.01 "); CHECK(!type, "cut off SysEx");
    type = 0; raw(&s, "\xf0\x7d" "DFU\x01\xf7\xf0\x7d" "DBG\x01\xf7", 14); CHECK(!type, "update and debug must not work wirelessly");
    om_midi_reset(&s); IS(raw(&s, "\x14\x7f", 2), "");
    CHECK(pk(&s, "\x0b\xb0\x14\x7f\x0c\xc0\x03\x00", 8), "packets"); IS(got, "b0.14.7f c0.03.00 ");
    CHECK(pk(&s, "\x04\xf0\x7dN\x07" "C\x70\xf7", 8) && type == OM_MIDI_HEARTBEAT, "SysEx packets");
    CHECK(!pk(&s, "\x14\x01\x10\x00", 4) && !pk(&s, "\x13\x02\x01" "a", 4) && !pk(&s, "\x0b\x90\x14\x7f", 4) && !pk(&s, "\x02\x01\x00\x00", 4) && !pk(&s, "\x0b\xb0\x14\x7f\x14\x01\x00\x00", 8) && !pk(&s, "", 0) && !got[0], "chip messages are no MIDI");
    CHECK(!om_midi_take(&c), "empty"); for (int i = 0; i < 500; i++) om_midi_post(0xb0, 50, (uint8_t)(i & 127), 0);
    CHECK(om_midi_take(&c) && c.d2 == (499 & 127) && !om_midi_take(&c), "a sweep keeps its last position");
    om_midi_post(0xb0, 50, 1, 0); om_midi_post(0xc0, 2, 0, 0); om_midi_post(0xb0, 50, 9, 0); om_midi_post(0x90, 1, 1, 0);
    CHECK(om_midi_take(&c) && c.d2 == 1 && om_midi_take(&c) && c.status == 0xc0 && om_midi_take(&c) && c.d2 == 9 && !om_midi_take(&c), "order around a preset change");
    for (int i = 0; i < 200; i++) om_midi_post(0xb0, 20, 127, 0);
    int k = 0; while (om_midi_take(&c)) k++; CHECK(k == 64, "%d", k);
    uint32_t r = 1; for (int i = 0; i < 300000; i++) { r = r * 1664525u + 1013904223u; uint8_t b[8]; for (int j = 0; j < 8; j++) b[j] = (uint8_t)(r >> (j * 3 + 2)); if (r & 64) om_midi_feed_raw(&s, b, r >> 29); else om_midi_feed_packets(&s, b, 8); got[0] = 0; }
}
int main(void)
{
    wireless();
    layout(0); layout(1);
    CHECK(sx("\xf0\x7d" "DBG\x01\xf7", 7) == OM_MIDI_DEBUG && val == 1, "on"); CHECK(sx("\xf0\x7d" "DBG\x00\xf7", 7) == OM_MIDI_DEBUG && val == 0, "off");
    CHECK(sx("\xf0\x7d" "DBG\x02\xf7", 7) != OM_MIDI_DEBUG && sx("\xf0\x7d" "DBG\xf7", 6) != OM_MIDI_DEBUG && sx("\xf0\x7d" "DBG\x01\x01\xf7", 8) != OM_MIDI_DEBUG, "only exactly that");
    CHECK(sx("\xf0\x7d" "DFU\x01\xf7", 7) == OM_MIDI_ENTER_DFU, "DFU"); CHECK(sx("\xf0\x7dNC\x70\xf7", 6) == OM_MIDI_HEARTBEAT, "heartbeat"); CHECK(sx("\xf0\x7dNC\x00\xf7", 6) == OM_MIDI_NC_CMD, "NC 00");
    printf("usb %s\n", fails ? "FAILED" : "ok"); return fails != 0;
}
