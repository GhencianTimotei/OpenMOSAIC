/* Wrapper: this is all a VST 2 style plugin needs to run on the pedal. */
#define createEffectInstance create_warmth
#include "vst2/om_vst2.hpp"
#include "warmth/Warmth.cpp"
#include "warmth/WarmthProc.cpp"
OM_VST2_PLUGIN(create_warmth, "om.warmth", "Warmth (VST)", "Drive")
