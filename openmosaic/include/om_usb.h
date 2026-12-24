/*
 * OpenMOSAIC — USB composite device (UAC1 audio in+out + USB-MIDI),
 * matching the stock MOSAIC descriptors (VID 33c3 PID 1302) so ToneCommand
 * and the OS enumerate it identically.
 *
 * Audio data path: the audio thread reads the host's playback and writes what
 * the host records, one block at a time.
 * MIDI OUT (host->device) bytes are fed to the Nanocore control parser.
 */
#ifndef OM_USB_H
#define OM_USB_H

#include <stdint.h>
#include <stddef.h>
#include "om_midi.h"

typedef struct {
    void (*channel_msg)(uint8_t status, uint8_t d1, uint8_t d2);   /* notes, CC ... (interrupt) */
    om_midi_handler_t midi_handler;
    void             *midi_user;
} om_usb_cfg_t;

/* Bring up the USB device with the stock descriptors and the given callbacks.
 * Returns 0 on success. (Hardware registration requires CherryUSB + the D13x
 * device controller; see om_usb.c.) */
int  om_usb_init(const om_usb_cfg_t *cfg);
void om_usb_stop(void);        /* disappear from the computer; only a restart brings it back */

/* A serial port with the shell and the log, next to audio and MIDI. Changing it
 * reconnects USB, which takes a moment. Off after every start. Any context. */
void om_usb_debug(int on);
int  om_usb_debug_on(void);

/* Number of audio frames per USB service interval (from the stock config:
 * iso mps 196 bytes @ 48 kHz). */
#define OM_USB_AUDIO_MPS   196

/* data-path hooks (om_usb.c) used by the CherryUSB glue */
void om_usb_on_midi_out(const uint8_t *usb_midi_pkts, size_t nbytes);
int  om_usb_audio_read(float *l, float *r, uint32_t frames);         /* 1 = got sound */
void om_usb_audio_write(const float *l, const float *r, uint32_t frames);
int  om_usb_cherryusb_register(void);
int  om_usb_is_configured(void);
void om_usb_set_configured(int on);

typedef struct {
    int      out_open, in_open;   /* host is streaming to / from the pedal */
    uint32_t drops;               /* playback packets that never arrived     */
} om_usb_stats_t;
void om_usb_get_stats(om_usb_stats_t *st);

#endif /* OM_USB_H */
