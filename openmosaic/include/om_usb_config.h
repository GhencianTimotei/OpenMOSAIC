/* Puts the descriptors together: the stock ones, and with debugging on a serial
 * port (USB CDC) added behind them. Plain C, also used by the host test. */
#ifndef OM_USB_CONFIG_H
#define OM_USB_CONFIG_H
#include <stdint.h>
#include <string.h>

#define OM_CDC_IF     5         /* control; data is 6 */
#define OM_CDC_OUT    0x04
#define OM_CDC_IN     0x84
#define OM_USB_DEV_LEN 18
#define OM_USB_DESC_MAX 512

/* Returns the length. The controller has endpoints 0-4 only, and audio and MIDI
 * use three of the four "in" ones. So there is no notification endpoint, which
 * would only carry modem signals. */
static inline unsigned om_usb_config_build(uint8_t *out, const uint8_t *stock, unsigned stock_len, int serial)
{
    static const uint8_t cdc[] = {
        8, 0x0b, OM_CDC_IF, 2, 2, 2, 0, 0,              /* the two interfaces belong together */
        9, 4, OM_CDC_IF, 0, 0, 2, 2, 0, 0,              /* control */
        5, 0x24, 0x00, 0x10, 0x01,                      /* header, CDC 1.10 */
        5, 0x24, 0x01, 0x00, OM_CDC_IF + 1,             /* call management: none */
        4, 0x24, 0x02, 0x02,                            /* line coding and DTR */
        5, 0x24, 0x06, OM_CDC_IF, OM_CDC_IF + 1,        /* union */
        9, 4, OM_CDC_IF + 1, 0, 2, 0x0a, 0, 0, 0,       /* data */
        7, 5, OM_CDC_OUT, 2, 64, 0, 0,
        7, 5, OM_CDC_IN, 2, 64, 0, 0,
    };
    unsigned conf = stock[OM_USB_DEV_LEN + 2] | stock[OM_USB_DEV_LEN + 3] << 8, end = OM_USB_DEV_LEN + conf;
    if (!serial) { memcpy(out, stock, stock_len); return stock_len; }
    memcpy(out, stock, end);
    memcpy(out + end, cdc, sizeof cdc);
    memcpy(out + end + sizeof cdc, stock + end, stock_len - end);
    conf += sizeof cdc;
    out[12]++;                                          /* another version: computers remember the layout */
    out[OM_USB_DEV_LEN + 2] = (uint8_t)conf; out[OM_USB_DEV_LEN + 3] = (uint8_t)(conf >> 8);
    out[OM_USB_DEV_LEN + 4] += 2;                       /* interfaces */
    return stock_len + sizeof cdc;
}
#endif
