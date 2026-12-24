/* Pedal hardware: controls, guitar in/out, and the audio thread that ties
 * codec, engine and USB together. */
#ifndef OM_IO_H
#define OM_IO_H
#include <stdint.h>
#include "om_midi.h"

/* ---- controls, named as printed on the case ------------------------------ */
enum { OM_PUSH_MASTER, OM_PUSH_SELECT, OM_FS_A, OM_FS_B, OM_FS_C, OM_N_KEYS };
typedef enum { OM_EV_NONE, OM_EV_MASTER, OM_EV_SELECT, OM_EV_DOWN, OM_EV_CLICK, OM_EV_HOLD, OM_EV_UP } om_ev_t;
typedef struct { uint8_t type, key; int8_t turn; } om_input_ev_t;
void om_input_start(void);
int  om_input_get(om_input_ev_t *ev);           /* 1 = got one */
void om_input_inject(om_input_ev_t ev);
unsigned om_input_raw(void);

/* ---- codec -------------------------------------------------------------- */
#define OM_AUDIO_FRAMES 48
int  om_codec_start(void);                      /* 0 = running               */
/* Waits for the next block. Returns 0, or -1 when the codec stopped. */
int  om_codec_wait(void);
void om_codec_block(int32_t **in, int32_t **out);   /* interleaved stereo    */
void om_codec_done(int32_t *out);
void om_codec_mute(int on);
extern uint16_t om_codec_id;
extern volatile uint32_t om_codec_late;

/* ---- audio -------------------------------------------------------------- */
typedef enum { OM_USB_MIX, OM_USB_FX } om_usb_mode_t;   /* computer sound: after / through the effects */
typedef enum { OM_IN_LEFT, OM_IN_RIGHT, OM_IN_STEREO, OM_IN_SUM, OM_IN_OFF } om_in_mode_t;
void om_audio_start(void);
extern volatile uint8_t om_usb_mode, om_in_mode;
extern volatile uint8_t om_volume;              /* 0..100; output jack only, not the USB recording */
typedef struct { int codec; float in_l, in_r, out; uint32_t blocks, late; } om_audio_stats_t;
void om_audio_get_stats(om_audio_stats_t *s);   /* peaks since the last call */

/* ---- LEDs above A, B, C --------------------------------------------------- */
int  om_leds_show(const uint8_t rgb[3][3]);     /* 0 = ok */
void om_leds_off(void);

/* ---- Bluetooth chip ----------------------------------------------------- */
typedef enum { OM_BT_OFF, OM_BT_MIX, OM_BT_FX } om_bt_mode_t;   /* phone sound: none / after / through the effects */
typedef enum { OM_BT_NONE, OM_BT_IS_OFF, OM_BT_WAITING, OM_BT_CONNECTED, OM_BT_PLAYING } om_bt_state_t;
extern volatile uint8_t om_bt_mode, om_bt_volume;       /* volume 0..100 */
void om_bt_start(om_midi_handler_t sysex, om_midi_channel_t channel);     /* called from its thread */
void om_bt_stop(void);                          /* phone link off, for switching off */
int  om_bt_audio_read(float *l, float *r, int n);       /* 1 = got sound */
om_bt_state_t om_bt_state(void);
void om_bt_print(void);

/* ---- battery ------------------------------------------------------------- */
int om_battery_mv(void);                        /* 0 = unknown               */
int om_battery_percent(void);                   /* smoothed, -1 = unknown    */
int om_power_external(void);
int om_power_plugged_in(void);                  /* started only because a charger was connected */
int om_power_button(void);                      /* 1 = pressed */
void om_power_release(void);                    /* lets go of the supply: off, unless a charger is connected */
#endif
