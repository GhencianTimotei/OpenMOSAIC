/*
 * Turns a VST 2 style plugin source into an OpenMOSAIC module. One wrapper file
 * per plugin, e.g. modules/density.cpp with the untouched source in modules/density/:
 *
 *   #define createEffectInstance create_density     // unique name per plugin
 *   #include "vst2/om_vst2.hpp"
 *   #include "density/Density.cpp"
 *   #include "density/DensityProc.cpp"
 *   OM_VST2_PLUGIN(create_density, "airwindows.density", "Density", "Drive")
 *
 * Parameter names and defaults are read from the plugin itself at startup.
 */
#ifndef OM_VST2_HPP
#define OM_VST2_HPP
#include "audioeffectx.h"

namespace om_vst2 {
typedef AudioEffect *(*factory_t)(audioMasterCallback);
struct Inst { AudioEffect *fx; const om_host_t *host; };

inline VstIntPtr master(AEffect *, VstInt32 op, VstInt32, VstIntPtr, void *, float) { return op == 1 ? kVstVersion : 0; }

inline int open(void *st, const om_host_t *h)
{
    Inst *s = (Inst *)st;
    s->host = h;
    s->fx = ((factory_t)om_self()->user)(master);
    if (!s->fx) return -1;
    s->fx->omHost = h;
    s->fx->setSampleRate(h->sample_rate);
    s->fx->setBlockSize((VstInt32)h->max_frames);
    s->fx->open();
    s->fx->resume();
    return 0;
}
inline void close(void *st) { Inst *s = (Inst *)st; if (s->fx) { s->fx->suspend(); s->fx->close(); delete s->fx; } }
inline void reset(void *st) { Inst *s = (Inst *)st; s->fx->suspend(); s->fx->resume(); }
inline void set(void *st, uint32_t i, float v) { ((Inst *)st)->fx->setParameter((VstInt32)i, v); }
inline void process(void *st, const float *const in[2], float *const out[2], uint32_t n)
{
    AudioEffect *fx = ((Inst *)st)->fx;
    float *i[2] = { const_cast<float *>(in[0]), const_cast<float *>(in[1]) }, *o[2] = { out[0], out[1] };
    fx->processReplacing(i, o, (VstInt32)n);
    if (fx->getAeffect()->numOutputs == 1) memcpy(out[1], out[0], n * sizeof(float));
}
inline void event(void *st, const om_event_t *e)
{
    VstMidiEvent m; VstEvents v;
    memset(&m, 0, sizeof m); memset(&v, 0, sizeof v);
    m.type = kVstMidiType; m.byteSize = sizeof m; m.deltaFrames = (VstInt32)e->frame;
    m.midiData[0] = (char)e->status; m.midiData[1] = (char)e->data1; m.midiData[2] = (char)e->data2;
    v.numEvents = 1; v.events[0] = (VstEvent *)&m;
    static_cast<AudioEffectX *>(((Inst *)st)->fx)->processEvents(&v);
}
inline void format(void *st, uint32_t i, float, char *text, size_t size)
{
    char v[64] = "", u[64] = "";
    AudioEffect *fx = ((Inst *)st)->fx;
    fx->getParameterDisplay((VstInt32)i, v); fx->getParameterLabel((VstInt32)i, u);
    snprintf(text, size, "%s%s%s", v, u[0] ? " " : "", u);
}
/* Ask a temporary instance for its parameters. */
inline void add(factory_t f, const char *id, const char *name, const char *cat)
{
    AudioEffect *fx = f(master);
    if (!fx) return;
    VstInt32 n = fx->getAeffect()->numParams;
    if (n >= 0 && n <= OM_PARAMS_MAX && fx->getAeffect()->numInputs <= 2 && fx->getAeffect()->numOutputs <= 2) {
        om_param_t *p = new om_param_t[(size_t)n + 1]();
        for (VstInt32 i = 0; i < n; i++) {
            char t[64] = ""; fx->getParameterName(i, t);
            size_t len = strlen(t) + 1; char *c = new char[len]; memcpy(c, t, len);
            p[i].name = c; p[i].unit = ""; p[i].min = 0; p[i].max = 1; p[i].def = fx->getParameter(i); p[i].type = OM_P_FLOAT;
        }
        om_module_t *m = new om_module_t();
        m->abi = OM_MODULE_ABI; m->id = id; m->name = name; m->category = cat;
        m->params = p; m->n_params = (uint32_t)n; m->state_size = sizeof(Inst);
        m->open = open; m->close = close; m->reset = reset; m->set = set; m->process = process;
        m->event = event; m->format = format; m->user = (const void *)f;
        om_module_add(m);
    }
    delete fx;
}
}
#define OM_VST2_PLUGIN(FACTORY, ID, NAME, CATEGORY) \
    static void FACTORY##_reg(void) { om_vst2::add(FACTORY, ID, NAME, CATEGORY); } OM_STARTUP(FACTORY##_reg)
#endif
