/* Level, balance, width, phase. Also the smallest C++ module to copy from. */
#include "om_plugin.hpp"
#include "om_dsp.h"
namespace {
enum { LEVEL, BALANCE, WIDTH, INVERT };
const om_param_t params[] = {
    { "Level", "dB", -60, 24, 0, OM_P_FLOAT }, { "Balance", "", -100, 100, 0, OM_P_INT },
    { "Width", "%", 0, 200, 100, OM_P_FLOAT }, { "Invert", "", 0, 1, 0, OM_P_BOOL },
};
struct Gain : om::Plugin {
    float v[4] = { 0, 0, 100, 0 };
    om_smooth_t l = { 1, 1 }, r = { 1, 1 }, w = { 1, 1 };
    void param(uint32_t i, float x) override
    {
        v[i] = x;
        float g = v[LEVEL] <= -59.9f ? 0 : om_db(v[LEVEL]), b = v[BALANCE] * 0.01f;
        if (v[INVERT] >= 0.5f) g = -g;
        l.t = g * (b > 0 ? 1 - b : 1); r.t = g * (b < 0 ? 1 + b : 1); w.t = v[WIDTH] * 0.01f;
    }
    void process(const float *const *in, float *const *out, uint32_t n) override
    {
        for (uint32_t i = 0; i < n; i++) {
            float m = 0.5f * (in[0][i] + in[1][i]), s = 0.5f * (in[0][i] - in[1][i]) * om_smooth(&w);
            out[0][i] = (m + s) * om_smooth(&l); out[1][i] = (m - s) * om_smooth(&r);
        }
    }
};
OM_PLUGIN(Gain, "om.gain", "Gain", "Tone", params)
}
