/* The on-screen interface, independent of the hardware: events in, pixels out. */
#ifndef OM_APP_H
#define OM_APP_H
#include <stdint.h>
#include "om_io.h"

#define OM_SCR_W 320            /* visible part of the panel */
#define OM_SCR_H 170

typedef struct {
    int usb, codec, play, rec, confirmed;
    uint32_t drops, late, seconds;
    float in_l, in_r, out;
    int bat, power;             /* percent or -1; external power connected */
    om_bt_state_t bt;
} om_sys_t;

void om_app_event(const om_input_ev_t *ev, uint32_t now_ms);
void om_app_midi(uint8_t status, uint8_t d1, uint8_t d2, uint32_t at_ms);    /* remote control, numbers in om_midi.h */
/* the same for an app (om_remote.c) */
int  om_app_load(int preset);            /* as om_preset_load */
int  om_app_duplicate(int pos);          /* 0 = ok, as om_engine_insert */
void om_app_tuner(int on);
void om_app_changed(uint32_t now_ms);    /* the chain or a setting was changed from outside */
const char *om_app_state(void);
void om_app_leds(uint8_t rgb[3][3], uint32_t now_ms);     /* what the LEDs above A, B, C should show */
void om_app_tick(uint32_t now_ms);       /* often: tells pairs of footswitches from single ones */
/* Draws if anything changed; returns 1 when the picture was redrawn. */
int  om_app_draw(uint16_t *px, int stride_px, const om_sys_t *sys, int force);
int  om_app_meters(uint16_t *px, int stride_px, const om_sys_t *sys);    /* first line that changed; the last is OM_METER_Y + 7 */
#define OM_METER_Y 149
void om_app_note(const char *text);     /* short message on the screen */
void om_app_touch(void);        /* something else changed the chain: redraw */
void om_app_request_dfu(void);  /* provided by the platform */
#endif
