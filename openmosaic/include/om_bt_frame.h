/* Frames on the serial line to the Bluetooth chip:
 * A5, type, length (2), sequence (2), payload, CRC16 (2); all low byte first. */
#ifndef OM_BT_FRAME_H
#define OM_BT_FRAME_H
#include <stdint.h>
#include <string.h>

/* Type 4 updates the chip's own firmware: never send it, so it has no name here. */
enum { OM_BT_AUDIO = 1, OM_BT_MIDI = 2, OM_BT_MSG = 3, OM_BT_AUDIO_MONO = 5 };
#define OM_BT_MAX_PAYLOAD 4096

static inline uint16_t om_bt_crc(uint16_t c, uint8_t b)
{
    c ^= (uint16_t)(b << 8);
    for (int i = 0; i < 8; i++) c = (uint16_t)(c & 0x8000 ? c << 1 ^ 0x1021 : c << 1);
    return c;
}

/* MIDI or a short message. out needs n + 8 bytes; returns the frame size. */
static inline int om_bt_pack(uint8_t *out, uint8_t type, const uint8_t *data, int n)
{
    uint16_t c = 0xFFFF;
    out[0] = 0xA5; out[1] = type;
    out[2] = (uint8_t)n; out[3] = (uint8_t)(n >> 8);
    out[4] = out[5] = 0;
    memcpy(out + 6, data, n);
    for (int i = 0; i < n + 6; i++) c = om_bt_crc(c, out[i]);
    out[n + 6] = (uint8_t)c; out[n + 7] = (uint8_t)(c >> 8);
    return n + 8;
}
static inline int om_bt_msg(uint8_t *out, const uint8_t *data, int n) { return om_bt_pack(out, OM_BT_MSG, data, n); }

typedef struct {
    uint32_t pos;
    uint16_t len, crc, got_crc;
    uint8_t type, head[6];
    uint8_t data[OM_BT_MAX_PAYLOAD];
    uint32_t good, bad;                         /* frames with right / wrong CRC */
} om_bt_rx_t;

/* Feed one byte; 1 = a whole good frame is in type / len / data. */
static inline int om_bt_rx(om_bt_rx_t *r, uint8_t b)
{
    if (r->pos == 0) { if (b != 0xA5) return 0; r->crc = 0xFFFF; }
    if (r->pos < 6) {
        r->head[r->pos++] = b;
        r->crc = om_bt_crc(r->crc, b);
        if (r->pos == 6) {
            r->type = r->head[1];
            r->len = (uint16_t)(r->head[2] | r->head[3] << 8);
            if (r->len > OM_BT_MAX_PAYLOAD) r->pos = 0;
        }
        return 0;
    }
    uint32_t i = r->pos++ - 6;
    if (i < r->len) { r->data[i] = b; r->crc = om_bt_crc(r->crc, b); return 0; }
    if (i == r->len) { r->got_crc = b; return 0; }
    r->got_crc |= (uint16_t)(b << 8);
    r->pos = 0;
    if (r->got_crc != r->crc) { r->bad++; return 0; }
    r->good++;
    return 1;
}
#endif
