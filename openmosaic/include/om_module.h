/*
 * OpenMOSAIC module interface (C and C++).
 *
 * A module is one self-contained effect, instrument or tool. It knows nothing
 * about the pedal: the engine gives it planar float audio, like a VST host does.
 * Any number of instances of the same module can run at once, because all state
 * lives in the block of memory the engine passes in.
 *
 * Put the source in modules/ (.c or .cpp) and add OM_REGISTER(my_module); the
 * build finds it and it appears in the pedal's menu. Ported plugins with several
 * files go in a subfolder, included from one wrapper file, see vst2/om_vst2.hpp.
 *
 * Threads: open/close run in a normal thread and may allocate. set, process,
 * reset and event run in the audio thread, never at the same time as each other:
 * no locks needed, but they must not allocate, block or print.
 */
#ifndef OM_MODULE_H
#define OM_MODULE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OM_MODULE_ABI   1
#define OM_BLOCK_MAX    48      /* most frames in one process() call (1 ms)  */
#define OM_PARAMS_MAX   64

typedef enum { OM_P_FLOAT, OM_P_LOG, OM_P_INT, OM_P_BOOL, OM_P_ENUM } om_ptype_t;

typedef struct {
    const char *name;           /* shown on the screen, 10 characters fit    */
    const char *unit;           /* "dB", "ms", "" ...                        */
    float       min, max, def;  /* real units, not 0..1                      */
    uint8_t     type;           /* om_ptype_t; LOG = knob is logarithmic     */
    const char *const *labels;  /* OM_P_ENUM: max - min + 1 strings          */
} om_param_t;

typedef enum { OM_MEM_FAST, OM_MEM_BIG } om_mem_t;   /* SRAM / 4 MB PSRAM    */

/* What the engine offers a module. Valid for the whole life of the instance. */
typedef struct om_host {
    float    sample_rate;
    uint32_t max_frames;
    void  *(*alloc)(size_t bytes, om_mem_t where);   /* zeroed; open() only  */
    void   (*free)(void *p);
    float  (*tempo_bpm)(void);
} om_host_t;

typedef struct { uint8_t status, data1, data2; uint32_t frame; } om_event_t;  /* MIDI */

typedef struct om_module {
    uint32_t    abi;            /* OM_MODULE_ABI                             */
    const char *id;             /* unique and permanent, "om.delay"          */
    const char *name;           /* "Delay"                                   */
    const char *category;       /* "Drive", "Time" ... groups the menu       */
    const om_param_t *params;
    uint32_t    n_params;
    size_t      state_size;     /* zeroed memory per instance (fast RAM)     */

    int  (*open)(void *st, const om_host_t *host);      /* 0 = ok            */
    void (*close)(void *st);
    void (*reset)(void *st);                            /* clear tails       */
    void (*set)(void *st, uint32_t param, float value); /* real units        */
    /* Stereo in, stereo out. in[] and out[] never overlap. */
    void (*process)(void *st, const float *const in[2], float *const out[2], uint32_t frames);
    /* optional */
    void (*event)(void *st, const om_event_t *ev);
    void (*format)(void *st, uint32_t param, float value, char *text, size_t size);
    const void *user;           /* for adapters; first look at om_self()     */
    /* Compressors and the like: how much they turn down right now, in dB (>= 0).
     * Called from another thread: only read something process() stored. */
    float (*reduction)(const void *st);
} om_module_t;

void om_module_add(const om_module_t *m);
const om_module_t *om_module_find(const char *id);
const om_module_t *om_module_at(unsigned i);
unsigned om_module_count(void);

/* The module being opened; lets one open() serve several modules (adapters). */
const om_module_t *om_self(void);

#ifdef __cplusplus
}
#endif

/* Runs once at startup, before the audio starts. */
#ifdef OM_HOST_TEST
#define OM_STARTUP(fn)   __attribute__((constructor)) static void fn##_ctor(void) { fn(); }
#else
#include <rtthread.h>
#define OM_STARTUP(fn)   static int fn##_init(void) { fn(); return 0; } INIT_APP_EXPORT(fn##_init);
#endif
#define OM_REGISTER(mod) static void mod##_register(void) { om_module_add(&mod); } OM_STARTUP(mod##_register)

#endif
