/*
 * OpenMOSAIC — Nanocore MIDI control protocol.
 *
 * MOSAIC's control plane is SysEx over USB-MIDI (manufacturer id 0x7D
 * "prototype"). Two sub-namespaces, recovered from the stock firmware:
 *   F0 7D 'N' 'C' <cmd> <args...> F7   — Nanocore commands (heartbeat = 0x70)
 *   F0 7D 'D' 'F' 'U' 01         F7    — enter DFU/bootloader
 * Ours; the stock firmware ignores it:
 *   F0 7D 'D' 'B' 'G' 01 / 00    F7    — USB serial port for debugging on / off
 *
 *   F0 7D 'O' 'M' <op> ...       F7    — remote control by an app, om_remote.h (USB only)
 *
 * This module reassembles SysEx from 4-byte USB-MIDI event packets and
 * dispatches recognised messages via a callback table.
 */
#ifndef OM_MIDI_H
#define OM_MIDI_H

#include <stdint.h>
#include <stddef.h>

#define OM_SYSEX_MAX   64

typedef enum {
    OM_MIDI_NONE = 0,
    OM_MIDI_HEARTBEAT,     /* NC 0x70            */
    OM_MIDI_ENTER_DFU,     /* DFU 01             */
    OM_MIDI_NC_CMD,        /* other NC <cmd>     */
    OM_MIDI_DEBUG,         /* DBG 00 / 01: payload[0] */
    OM_MIDI_REMOTE,        /* OM <op> ...: payload from op on */
    OM_MIDI_UNKNOWN_SYSEX,
} om_midi_event_t;

typedef struct {
    om_midi_event_t type;
    uint8_t  nc_cmd;                 /* valid for OM_MIDI_NC_CMD/HEARTBEAT */
    const uint8_t *payload;          /* bytes after the id/opcode          */
    uint8_t  payload_len;
} om_midi_msg_t;

/* App supplies this; called once per fully-decoded, recognised SysEx. */
typedef void (*om_midi_handler_t)(const om_midi_msg_t *m, void *user);

/* Notes, controllers, program changes ... from the byte stream. */
typedef void (*om_midi_channel_t)(uint8_t status, uint8_t d1, uint8_t d2);

typedef struct {
    uint8_t  buf[OM_SYSEX_MAX];
    uint8_t  len;
    uint8_t  in_sysex;
    uint8_t  status, data[2], n_data;   /* channel message being collected */
    uint8_t  wireless;                  /* 1 = ignore DFU, DBG and OM: anyone nearby could send them */
    om_midi_handler_t handler;
    om_midi_channel_t channel;          /* may be 0 */
    void    *user;
} om_midi_t;

void om_midi_init(om_midi_t *s, om_midi_handler_t h, void *user);

/* Feed one 4-byte USB-MIDI event packet (CIN in low nibble of byte 0). */
void om_midi_feed_usb(om_midi_t *s, const uint8_t pkt[4]);

/* Feed raw MIDI bytes (Bluetooth, tests). Knows running status. */
void om_midi_feed_raw(om_midi_t *s, const uint8_t *data, size_t n);
void om_midi_reset(om_midi_t *s);       /* forget half a message */

/* The same 4-byte packets inside something that may be no MIDI at all: takes
 * them only if every one makes sense. 1 = it was MIDI. */
int  om_midi_feed_packets(om_midi_t *s, const uint8_t *data, size_t n);

/* Controller numbers; 81-84 and program changes as in the stock firmware, its
 * others belong to fixed blocks. >= 64 = on or pressed. */
enum {
    OM_CC_VOLUME = 7,
    OM_CC_MODULE = 20,                  /* ... 35: module 1 ... 16 on / off       */
    OM_CC_EFFECTS = 36,                 /* all effects on / off                   */
    OM_CC_KNOB = 50, OM_CC_KNOBS = 30,  /* ... 79: setting 1 ... 30 of the module
                                         * whose place is the MIDI channel        */
    OM_CC_TUNER = 80, OM_CC_PRESET_DOWN, OM_CC_PRESET_UP, OM_CC_BANK_DOWN, OM_CC_BANK_UP,
    OM_CC_FOOT_A, OM_CC_FOOT_B, OM_CC_FOOT_C, OM_CC_TAP,
};
/* Remote control: controllers and program changes on their way to the control
 * thread (om_app_midi). Post from anywhere, also from interrupts. */
typedef struct { uint8_t status, d1, d2; uint32_t ms; } om_midi_ctl_t;
void om_midi_post(uint8_t status, uint8_t d1, uint8_t d2, uint32_t now_ms);
int  om_midi_take(om_midi_ctl_t *c);    /* 1 = got one */

#endif /* OM_MIDI_H */
