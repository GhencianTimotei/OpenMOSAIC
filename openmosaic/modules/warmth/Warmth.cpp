#ifndef WARMTH_H
#include "Warmth.h"
#endif
AudioEffect *createEffectInstance(audioMasterCallback audioMaster) { return new Warmth(audioMaster); }

Warmth::Warmth(audioMasterCallback audioMaster) : AudioEffectX(audioMaster, kNumPrograms, kNumParameters)
{
    A = 0.4f; B = 0.5f; C = 1.0f; D = 0.5f;
    iirL = iirR = 0.0; gain = -1.0;
    _canDo.insert("plugAsChannelInsert");
    _canDo.insert("x2in2out");
    setNumInputs(kNumInputs);
    setNumOutputs(kNumOutputs);
    setUniqueID(kUniqueId);
    canProcessReplacing();
}
Warmth::~Warmth() {}
void Warmth::setParameter(VstInt32 index, float value)
{
    switch (index) { case kParamA: A = value; break; case kParamB: B = value; break; case kParamC: C = value; break; case kParamD: D = value; break; }
}
float Warmth::getParameter(VstInt32 index)
{
    switch (index) { case kParamA: return A; case kParamB: return B; case kParamC: return C; case kParamD: return D; }
    return 0.0f;
}
void Warmth::getParameterName(VstInt32 index, char *text)
{
    switch (index) {
    case kParamA: vst_strncpy(text, "Drive", kVstMaxParamStrLen); break;
    case kParamB: vst_strncpy(text, "Tone", kVstMaxParamStrLen); break;
    case kParamC: vst_strncpy(text, "Dry/Wet", kVstMaxParamStrLen); break;
    case kParamD: vst_strncpy(text, "Volume", kVstMaxParamStrLen); break;
    }
}
void Warmth::getParameterDisplay(VstInt32 index, char *text) 
{
    if (index == kParamD) {                     /* -20 .. +20 dB */
        int t = (int)floorf((D * 40.0f - 20.0f) * 10.0f + 0.5f);
        snprintf(text, kVstMaxParamStrLen, "%s%d.%d", t < 0 ? "-" : "", abs(t) / 10, abs(t) % 10);
    } else float2string(getParameter(index), text, kVstMaxParamStrLen);
}
void Warmth::getParameterLabel(VstInt32 index, char *text) { vst_strncpy(text, index == kParamD ? "dB" : "", kVstMaxParamStrLen); }
VstInt32 Warmth::canDo(char *text) { return (_canDo.find(text) == _canDo.end()) ? -1 : 1; }
bool Warmth::getEffectName(char *name) { vst_strncpy(name, "Warmth", kVstMaxProductStrLen); return true; }
VstPlugCategory Warmth::getPlugCategory() { return kPlugCategEffect; }
