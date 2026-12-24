/* Impulse responses of speaker cabinets: a few built in, and OM_IR_USER places
 * for the player's own, one flash sector each. All are 48 kHz, mono, 16 bit and
 * OM_IR_LEN samples long; the app converts what the player loads.
 * Numbers: 0 .. OM_IR_BUILTIN - 1 built in, then the player's. They are saved in
 * presets, so never reorder the built-in ones. */
#ifndef OM_IR_H
#define OM_IR_H
#include <stdint.h>
#define OM_IR_LEN     2016                  /* 42 ms */
#define OM_IR_BUILTIN 8
#define OM_IR_USER    8
#define OM_IR_N       (OM_IR_BUILTIN + OM_IR_USER)
#define OM_IR_NAME    16
#define OM_IR_CHUNK   18                    /* samples in one message; OM_IR_LEN / 18 = 112 messages */

/* any thread, also audio */
const char *om_ir_name(int i);              /* 0 = empty place */
const int16_t *om_ir_data(int i, unsigned *n, float *gain);     /* 0 = empty; sample * gain = about as loud as without cabinet */
uint32_t om_ir_version(int i);              /* changes with the content */

/* control thread */
void om_ir_mount(void);                     /* reads the player's from flash; before the chain is loaded */
void om_ir_begin(void);                     /* a new one is coming, in any order of its pieces */
int  om_ir_chunk(unsigned k, const int16_t *s);
int  om_ir_commit(int user, const char *name);      /* 0 = saved, -1 = flash, -2 = pieces missing or silent */
int  om_ir_erase(int user);

typedef struct { const char *name; const int16_t *s; unsigned n; } om_ir_builtin_t;     /* om_irs.c, made by tools/make_irs.py */
extern const om_ir_builtin_t om_irs[OM_IR_BUILTIN];
#endif
