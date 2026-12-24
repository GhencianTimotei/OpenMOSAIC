/*
 * OpenMOSAIC engine: an ordered list of module instances (nodes).
 * Same module as often as you like, in any order. The stock pedal's fixed
 * blocks are just the default list, see om_engine_load_default().
 *
 * Edits may come from any one control thread; the engine fades the output out
 * for the moment of the edit, so they do not click.
 */
#ifndef OM_ENGINE_H
#define OM_ENGINE_H

#include "om_module.h"

#define OM_NODES_MAX 16

typedef struct om_node {
    const om_module_t *mod;
    void    *state;
    float   *value;                         /* current settings, real units  */
    volatile uint8_t *dirty;
    volatile uint8_t  any_dirty;
    volatile uint8_t  enabled;
    uint8_t  overload;                      /* switched off to save the audio */
    float    mix;                           /* on/off crossfade              */
    uint32_t load_us_x16;                   /* smoothed time per block       */
    uint16_t uid;
    uint8_t  foot;                          /* footswitch: 0 none, 1-3 = A-C */
    volatile float peak[2];                 /* in, out since the last om_engine_meters() */
    float    in, out, red;                  /* meters: peaks (1 = full scale), reduction in dB */
    uint8_t  clip;                          /* in or out was above full scale lately */
    uint32_t clip_ms;
} om_node_t;

int  om_engine_init(float sample_rate);
void om_engine_load_default(void);
void om_engine_process(float *l, float *r, uint32_t frames);     /* in place  */

int  om_engine_count(void);
const om_node_t *om_engine_node(int pos);
int  om_engine_insert(const om_module_t *m, int pos);            /* 0 or < 0  */
/* Replaces the whole chain in one step. Returns how many modules were loaded. */
typedef struct { const om_module_t *mod; const float *value; uint32_t n; uint8_t enabled, foot; } om_node_cfg_t;
int  om_engine_load(const om_node_cfg_t *cfg, int n);
uint32_t om_engine_rev(void);                                    /* counts edits */
int  om_engine_remove(int pos);
int  om_engine_move(int from, int to);
void om_engine_enable(int pos, int on);
void om_engine_foot(int pos, int foot);
void om_engine_set(int pos, uint32_t param, float value);
float om_engine_get(int pos, uint32_t param);
void om_engine_text(int pos, uint32_t param, char *text, size_t size);
/* knob position 0..1 <-> real value, following the parameter's type */
float om_param_to_norm(const om_param_t *p, float value);
float om_param_from_norm(const om_param_t *p, float norm);
float om_param_step(const om_param_t *p, float value, int clicks);

void  om_engine_bypass(int on);
int   om_engine_bypassed(void);
void  om_engine_midi(uint8_t status, uint8_t d1, uint8_t d2);
void  om_engine_set_tempo(float bpm);
float om_engine_tempo(void);
int   om_engine_load_percent(void);
void  om_engine_meters(uint32_t now_ms);        /* control thread, about every 40 ms: updates the meters of all nodes */

/* provided by the platform (src/io/om_port.c, host/port_host.c) */
void *om_port_alloc(size_t bytes, om_mem_t where);
void  om_port_free(void *p);
unsigned long om_port_lock(void);
void  om_port_unlock(unsigned long s);
void  om_port_sleep_ms(int ms);
uint32_t om_port_us(void);

#endif
