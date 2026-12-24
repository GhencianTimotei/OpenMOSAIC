/*
 * OpenMOSAIC — USB composite device glue.
 *
 * The descriptors (om_usb_desc.h) are those of stock, see there. The hardware
 * registration uses CherryUSB (shipped in the SDK: packages/third-party/
 * cherryusb) bound to the D13x USB device controller. That binding is gated
 * behind OM_USE_CHERRYUSB until the controller + iso-audio endpoints are
 * configured in menuconfig and verified on the device; the module always
 * compiles so the rest of the firmware can build and be host-tested.
 */
#include "om_usb.h"
#include "src/usb/om_usb_desc.h"
#include <string.h>

static om_usb_cfg_t g_cfg;
static om_midi_t    g_midi;

/* --- data-path services (called by the class callbacks below) ----------- */

/* Host->device MIDI bytes arrive here (bulk EP 0x03). */
void om_usb_on_midi_out(const uint8_t *usb_midi_pkts, size_t nbytes)
{
    for (size_t i = 0; i + 4 <= nbytes; i += 4) {
        const uint8_t *p = &usb_midi_pkts[i], cin = p[0] & 15;
        if (cin >= 8 && cin <= 14) { if (g_cfg.channel_msg) g_cfg.channel_msg(p[1], p[2], p[3]); }
        else om_midi_feed_usb(&g_midi, p);
    }
}

static volatile int g_om_usb_configured = 0;
int  om_usb_is_configured(void) { return g_om_usb_configured; }
void om_usb_set_configured(int on) { g_om_usb_configured = on; }

int om_usb_init(const om_usb_cfg_t *cfg)
{
    if (!cfg) return -1;
    g_cfg = *cfg;
    om_midi_init(&g_midi, cfg->midi_handler, cfg->midi_user);

    /* Touch the descriptors so they are linked in and parity-checkable. */
    (void)om_usb_descriptor;

#ifdef OM_USE_CHERRYUSB
    /* Next step: register om_usb_{device,config}_descriptor with CherryUSB,
     * attach UAC1 streaming (EP 0x02/0x82/0x81) and MIDI bulk (EP 0x03/0x83)
     * class callbacks to the FIFOs / om_usb_on_midi_out, and bind the
     * D13x usb device controller. Requires LPKG_USING_CHERRYUSB + DCD config. */
    return om_usb_cherryusb_register();
#else
    return 0;   /* descriptors + data-path wired; hardware bind pending */
#endif
}
