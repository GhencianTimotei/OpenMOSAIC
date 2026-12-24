/*
 * C++ modules. Derive from om::Plugin, describe the parameters, register:
 *
 *   struct Trem : om::Plugin {
 *       void  prepare(float sr, uint32_t maxFrames) override;
 *       void  param(uint32_t i, float v) override;
 *       void  process(const float *const *in, float *const *out, uint32_t n) override;
 *   };
 *   static const om_param_t params[] = { { "Rate", "Hz", 0.1f, 10, 4, OM_P_LOG } };
 *   OM_PLUGIN(Trem, "me.trem", "My Trem", "Modulation", params)
 *
 * No exceptions, no RTTI. `new` works in the constructor and in prepare();
 * big arrays belong on the heap (new), where they go to the external RAM (4 MB).
 */
#ifndef OM_PLUGIN_HPP
#define OM_PLUGIN_HPP
#include <new>
#include "om_module.h"

namespace om {
struct Plugin {
    const om_host_t *host = nullptr;
    virtual ~Plugin() {}
    virtual void prepare(float /*sampleRate*/, uint32_t /*maxFrames*/) {}
    virtual void reset() {}
    virtual void param(uint32_t /*index*/, float /*value*/) {}
    virtual void process(const float *const *in, float *const *out, uint32_t frames) = 0;
    virtual void midi(const om_event_t &) {}
};
/* The object lives in the engine's per-instance memory. */
template <class T> struct Glue {
    static T *self(void *st) { return static_cast<T *>(st); }
    static int  open(void *st, const om_host_t *h) { T *t = new (st) T(); t->host = h; t->prepare(h->sample_rate, h->max_frames); return 0; }
    static void close(void *st) { self(st)->~T(); }
    static void reset(void *st) { self(st)->reset(); }
    static void set(void *st, uint32_t i, float v) { self(st)->param(i, v); }
    static void process(void *st, const float *const in[2], float *const out[2], uint32_t n) { self(st)->process(in, out, n); }
    static void event(void *st, const om_event_t *e) { self(st)->midi(*e); }
};
}
#define OM_PLUGIN(T, ID, NAME, CATEGORY, PARAMS)                                            \
    static const om_module_t om_mod_##T = { OM_MODULE_ABI, ID, NAME, CATEGORY, PARAMS,      \
        sizeof(PARAMS) / sizeof(PARAMS[0]), sizeof(T), om::Glue<T>::open, om::Glue<T>::close, \
        om::Glue<T>::reset, om::Glue<T>::set, om::Glue<T>::process, om::Glue<T>::event, nullptr, nullptr }; \
    OM_REGISTER(om_mod_##T)
#endif
