/* Presets, and remembering everything across power-off. Call from the control
 * thread only. */
#ifndef OM_PRESET_H
#define OM_PRESET_H
#include <stdint.h>
#define OM_PRESETS  24                      /* 8 banks of A, B, C */
#define OM_NAME_LEN 16
extern volatile uint8_t om_foot_mode;       /* A, B, C: 0 = effects (STOMP), 1 = presets */
extern volatile uint8_t om_view;            /* main page: 0 = pedals, 1 = grid */

/* At start-up: the last chain and settings, or the default chain. safe = 1
 * ignores the saved chain (without deleting it), and so do two starts in a row
 * that never reached om_state_confirm(). 1 = restored, 0 = default, -1 = safe. */
int  om_state_restore(int safe);
void om_state_confirm(void);                /* the pedal runs properly */
int  om_state_flush(void);                  /* saves changes now, before switching off; 0 = ok */
int  om_state_tick(uint32_t now_ms);        /* saves changes shortly after they happen; -1 = just failed */

void om_state_by_midi(void);              /* a change is coming by MIDI: save it less eagerly */

const char *om_preset_name(int i);          /* 0 = empty place */
int  om_preset_save(int i, const char *name);   /* 0 = ok */
int  om_preset_load(int i);                 /* modules missing or not loadable, < 0 = failed */
int  om_preset_erase(int i);
/* A preset as it is stored, to back it up and to put it back. Neither touches the chain. */
const uint8_t *om_preset_read(int i, unsigned *len);     /* 0 = empty place; good until the next call here */
int  om_preset_write(int i, const uint8_t *d, unsigned len);     /* 0 = ok, -2 = not a preset */
int  om_preset_current(void);               /* -1 = none */
int  om_preset_modified(void);
int  om_preset_step(int dir);               /* next saved preset, -1 = none */
#endif
